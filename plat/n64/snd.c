/* SPDX-License-Identifier: MIT */
/* Cart audio output (engine/snd/snd_sys.h). The AI ring, a premix ring and
 * the engine arena are boot allocations in the audio pool (after MIT tr64
 * fee7054 plat/n64/audio.c).
 *
 * The frame loop mixes ahead into PREMIX buffers (sys_snd_pump, interrupts
 * on). The AI interrupt (SDK audio_set_buffer_callback) hands the AI the
 * oldest premixed buffer: an 896-byte copy. Only when the frame loop has
 * fallen behind by the whole premix ring plus the AI's two buffers (a tick
 * longer than about 80 ms: loading, the play scenes' state hash) does the
 * interrupt mix the buffer itself, so the output never stops; those buffers
 * are counted (`late`), because mixing with interrupts off delays the VI.
 * The engine's state is shared under sys_snd_lock (interrupts off), and the
 * interrupt never mixes while the frame loop is mixing.
 * Underruns are read from the AI's own busy bit, not from the SDK's queue.
 *
 * B64_SND_RSP (plat/n64/module.mk): the frame loop plans each premixed
 * buffer (b64_snd_plan) and the RSP decodes and mixes it (rsp_snd.S, a
 * high-priority rspq command, so it does not wait behind the frame's
 * graphics); the RSP writes the job's sequence number to `sys_snd_done`
 * when the buffer is in RDRAM, and the interrupt waits for it before the
 * copy (and engine/snd/snd.c reads over no slot while one waits). A
 * frame loop that finds the ring empty plans the next buffer with
 * interrupts off and queues it too. Buffers the interrupt mixes itself
 * (the ring empty in a long tick) stay on the CPU: the executors are
 * bit-exact, and the decoder states are in RDRAM, so either may mix the
 * next buffer. The microcode is a ROM file (rsp_snd.b64rsp),
 * loaded into the audio pool at boot. B64_SND_RSP=2 also mixes every RSP
 * buffer on the CPU from the same job and decoder states and compares
 * the samples and the states (snd-rsp-check: line). */
#include <libdragon.h>
#include <rspq_constants.h>
#include <malloc.h>
#include <string.h>
#include "engine/snd/snd_sys.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "plat/n64/heap.h"
#define AI_STATUS (*(volatile uint32_t *)0xa450000cu)
#define AI_BUSY (1u<<30)
#define OUTPUT_RATE 11025
#define PREMIX 2u
#ifndef B64_SND_RSP
#define B64_SND_RSP 0
#endif
/* 3: the check against a faulty RSP decoder (plat/n64/module.mk). */
#if B64_SND_RSP==3
#undef B64_SND_RSP
#define B64_SND_RSP 2
#endif
static int16_t *premix[PREMIX];
static volatile uint32_t ready,rd,wr;           /* premixed buffers queued */
static volatile int mixing,started,running,ticking;
static volatile uint32_t underruns,buffers,frames,late,late_ticking,collisions,restarts;
static uint32_t frames_n,pumped,pump_ticks;
#if B64_SND_RSP
#define RSP_FRAMES 224u   /* rsp_snd.S NMAX */
extern pi_addr_t rompak_search_ext(const char *ext,size_t *size);
static rsp_ucode_t ucode;
static uint32_t overlay;
static b64_snd_job_t *job[PREMIX];
static uint32_t seq[PREMIX];                    /* 0: mixed on the CPU */
/* snd_sys.h: the RSP's last sequence (uncached) and the last queued. */
volatile uint32_t *sys_snd_done;
uint32_t sys_snd_planned;
static b64_snd_dec_t *dec; static uint32_t dec_bytes;
static uint32_t rsp_buffers,cpu_buffers,rsp_waited,rsp_wait_us,rsp_wait_us_max,job_bytes_max;
#if B64_SND_RSP==2
static b64_snd_dec_t *dec_before,*dec_rsp;
static int16_t *check_out;
static uint32_t check_buffers,check_bad,check_bad_samples,check_bad_states,check_max_err,check_first;
static uint64_t check_signal,check_error;
#endif
/* The RSP has written the buffer of `s`: wait (bounded) and see it. */
static void mix_wait(uint32_t s)
{
 uint32_t began=TICKS_READ(),us;
 if((int32_t)(*sys_snd_done-s)>=0)return;
 ++rsp_waited;
 while((int32_t)(*sys_snd_done-s)<0) {
  /* plat/n64/gpu.c kick(): a halted RSP with SIG_MORE set has unread commands. */
  if((*SP_STATUS&(SP_STATUS_HALTED|SP_STATUS_SIG_MORE))==(SP_STATUS_HALTED|SP_STATUS_SIG_MORE))
   *SP_STATUS=SP_WSTATUS_SET_SIG_MORE|SP_WSTATUS_CLEAR_HALT|SP_WSTATUS_CLEAR_BROKE;
  if(TICKS_READ()-began>TICKS_FROM_MS(200))sys_error("snd: RSP mix %lu timed out",(unsigned long)s);
 }
 us=TICKS_TO_US(TICKS_READ()-began); rsp_wait_us+=us; if(us>rsp_wait_us_max)rsp_wait_us_max=us;
}
/* A CPU mix in an RSP build: the decoder states as the RSP left them, and
 * back to RDRAM for its next job. */
static void cpu_mix(int16_t *out,uint32_t n)
{
 data_cache_hit_invalidate(dec,dec_bytes);
 b64_snd_mix(out,n);
 data_cache_hit_writeback_invalidate(dec,dec_bytes);
 ++cpu_buffers;
}
#if B64_SND_RSP==2
/* The same job on the CPU from the states the RSP started from: samples
 * and final states must be equal. */
static void check(const b64_snd_job_t *j,const int16_t *out,uint32_t n)
{
 uint32_t i,bad=0;
 data_cache_hit_invalidate(dec,dec_bytes);
 memcpy(dec_rsp,dec,dec_bytes);
 memcpy(dec,dec_before,dec_bytes);
 b64_snd_exec(j,check_out);
 for(i=0;i<2u*n;++i) {
  int32_t a=out[i],b=check_out[i],e=a-b;
  check_signal+=(uint64_t)((int64_t)b*b); check_error+=(uint64_t)((int64_t)e*e);
  if(e) { ++bad; if((uint32_t)(e<0 ? -e : e)>check_max_err)check_max_err=(uint32_t)(e<0 ? -e : e); }
 }
 ++check_buffers;
 if(bad) { if(!check_bad)check_first=check_buffers; ++check_bad; check_bad_samples+=bad; }
 if(!b64_snd_decoders_equal(dec,dec_rsp))++check_bad_states;
 /* The RSP's states go on. */
 memcpy(dec,dec_rsp,dec_bytes);
 data_cache_hit_writeback_invalidate(dec,dec_bytes);
}
#endif
/* Plan the buffer and queue it on the RSP (frame loop, interrupts on). */
static void rsp_submit(uint32_t slot)
{
 b64_snd_job_t *j=job[slot];
 j->seq=++sys_snd_planned;
 (void)b64_snd_plan(j,frames_n);
 if(j->bytes>job_bytes_max)job_bytes_max=j->bytes;
 data_cache_hit_writeback(j,j->bytes);
 /* No line of the buffer may be written back over the RSP's samples. */
 data_cache_hit_invalidate(premix[slot],frames_n*4u);
#if B64_SND_RSP==2
 data_cache_hit_invalidate(dec,dec_bytes);
 memcpy(dec_before,dec,dec_bytes);
#endif
 rspq_highpri_begin();
 rspq_write(overlay,0,frames_n,PhysicalAddr(j),PhysicalAddr(premix[slot]),PhysicalAddr(sys_snd_done));
 rspq_highpri_end();
 seq[slot]=j->seq; ++rsp_buffers;
#if B64_SND_RSP==2
 mix_wait(j->seq);
 data_cache_hit_invalidate(premix[slot],frames_n*4u);
 check(j,premix[slot],frames_n);
#endif
}
#endif
/* Inside the SDK's AI handler, interrupts off. */
static void fill(short *buffer,size_t n)
{
 int16_t *cached=CachedAddr(buffer);
 /* The AI is idle when it asks for more after it started: the queue ran dry. */
 if(started && !(AI_STATUS&AI_BUSY))++underruns;
 if(ready) {
#if B64_SND_RSP
  if(seq[rd]) { mix_wait(seq[rd]); data_cache_hit_invalidate(premix[rd],(uint32_t)n*4u); }
#endif
  memcpy(cached,premix[rd],(uint32_t)n*4u);
  rd=(rd+1u)%PREMIX; --ready;
 } else if(!running) {
  memset(cached,0,(uint32_t)n*4u);
 } else if(mixing) {
  /* The frame loop is mid-mix with a buffer queued that this interrupt
   * should have taken (it cannot happen: two interrupts 20 ms apart within
   * one mix). Its voices cannot be touched; a gap. */
  memset(cached,0,(uint32_t)n*4u); ++collisions; ++underruns;
 } else {
  /* The frame loop is behind by the whole ring: mix here. */
#if B64_SND_RSP
  cpu_mix(cached,(uint32_t)n); ++late; if(ticking)++late_ticking;
#else
  b64_snd_mix(cached,(uint32_t)n); ++late; if(ticking)++late_ticking;
#endif
 }
 data_cache_hit_writeback_invalidate(cached,(uint32_t)n*4u);
 ++buffers; frames+=(uint32_t)n; started=1;
}
void *sys_snd_boot(uint32_t bytes)
{
 void *arena; uint32_t i;
 sys_heap_boot_pool_begin(B64_MEM_audio);
 /* Three buffers of 224 frames (20.3 ms); the AI holds two of them. */
 audio_init(OUTPUT_RATE,AUDIO_INIT_LATENCY_MS(60));
 frames_n=(uint32_t)audio_get_buffer_length();
 for(i=0;i<PREMIX;++i)premix[i]=memalign(16,frames_n*4u);
 arena=memalign(16,bytes);
#if B64_SND_RSP
 {
  /* plat/n64/rsp-blob.py: "B64R", text and data sizes, 0; text and data,
   * each padded to 16. */
  size_t size=0; pi_addr_t rom=rompak_search_ext(".b64rsp",&size);
  uint32_t *blob=memalign(16,(size+15u)&~15u);
  for(i=0;i<PREMIX;++i)job[i]=memalign(16,B64_SND_JOB_BYTES);
  sys_snd_done=memalign(16,16);
#if B64_SND_RSP==2
  check_out=memalign(16,frames_n*4u);
#endif
  if(!rom || !blob || !sys_snd_done || !job[PREMIX-1u])sys_error("snd: RSP mixer");
  data_cache_hit_writeback_invalidate(blob,(size+15u)&~15u);
  dma_read(blob,rom,(size+15u)&~15u);
  if(blob[0]!=0x42363452u || 16u+((blob[1]+15u)&~15u)+blob[2]>size)sys_error("snd: RSP microcode");
  ucode.code=(uint8_t *)(blob+4); ucode.code_end=ucode.code+blob[1];
  ucode.data=ucode.code+((blob[1]+15u)&~15u); ucode.data_end=ucode.data+blob[2]; ucode.name="rsp_snd";
  data_cache_hit_writeback_invalidate((void *)sys_snd_done,16);
  sys_snd_done=UncachedAddr(sys_snd_done); *sys_snd_done=0;
 }
#endif
 sys_heap_boot_pool_end();
 if(!arena || !premix[PREMIX-1u])sys_error("pool audio overflow: arena of %lu bytes",(unsigned long)bytes);
 if(frames_n>B64_SND_MIX_MAX)sys_error("snd: AI buffer of %lu frames",(unsigned long)frames_n);
#if B64_SND_RSP
 if(frames_n>RSP_FRAMES)sys_error("snd: AI buffer of %lu frames",(unsigned long)frames_n);
 /* The RSP queue (its buffers belong to the GPU row, as rdpq_init's). */
 sys_heap_boot_pool_begin(B64_MEM_gpu);
 rspq_init();
 sys_heap_boot_pool_end();
 overlay=rspq_overlay_register(&ucode);
#endif
 pump_ticks=TICKS_FROM_US(1000);
 audio_set_buffer_callback(fill);
 /* The AI interrupt comes only while a DMA runs: queue the first ones. */
 audio_write_silence();
 log_printf("snd-out: cart rate=%d buffer_frames=%lu premix=%u arena=%lu\n",audio_get_frequency(),
  (unsigned long)frames_n,PREMIX,(unsigned long)bytes);
 return arena;
}
/* The engine's arena is laid out: b64_snd_mix may run from here on. */
void sys_snd_start(void)
{
#if B64_SND_RSP
 uint32_t count;
 dec=b64_snd_decoders(&count); dec_bytes=count*(uint32_t)sizeof(*dec);
 data_cache_hit_writeback_invalidate(dec,dec_bytes);
#if B64_SND_RSP==2
 sys_heap_boot_pool_begin(B64_MEM_audio);
 dec_before=memalign(16,dec_bytes); dec_rsp=memalign(16,dec_bytes);
 sys_heap_boot_pool_end();
 if(!dec_before || !dec_rsp)sys_error("pool audio overflow: RSP check");
#endif
#endif
 running=1;
}
void sys_snd_lock(void) { disable_interrupts(); }
void sys_snd_unlock(void) { enable_interrupts(); }
/* The nominal rate: the DAC's actual rate differs by about 0.01 % (a pitch
 * error far below hearing), and the nominal one gives the stored effects
 * and the music (11,025 Hz) the exact step 1, and a 22,050 Hz sample step 2. */
uint32_t sys_snd_rate(void) { return OUTPUT_RATE; }
/* Late buffers once the frame loop ticks (before: the scene's loading). */
void sys_snd_tick(void) { ticking=1; }
/* Refill the premix ring; restart a stopped AI. */
static void __attribute__((noinline)) refill(void)
{
 /* With a premixed buffer waiting, mix the next with interrupts on (the VI
  * keeps its timing; the next AI interrupt takes the waiting one). With the
  * ring empty the frame loop is late: the next interrupt may come at any
  * moment and needs this buffer, so it is mixed with interrupts off, as
  * the interrupt itself would. */
 while(ready<PREMIX) {
  disable_interrupts();
  if(!ready) {
#if B64_SND_RSP
   /* Late: planned with interrupts off (only the planning, not the mix);
    * an interrupt that needs the buffer before the RSP is done waits for
    * it. */
   rsp_submit(wr); ++late; if(ticking)++late_ticking;
#else
   b64_snd_mix(premix[wr],frames_n); ++late; if(ticking)++late_ticking;
#endif
  } else {
   mixing=1; enable_interrupts();
#if B64_SND_RSP
   rsp_submit(wr);
#else
   b64_snd_mix(premix[wr],frames_n);
#endif
   disable_interrupts(); mixing=0;
  }
  wr=(wr+1u)%PREMIX; ++ready;
  enable_interrupts();
 }
 /* If interrupts were off for longer than the AI's queue (40 ms), the AI
  * stopped and no interrupt will come: count it and restart. */
 if(started && !(AI_STATUS&AI_BUSY)) {
  disable_interrupts();
  if(!(AI_STATUS&AI_BUSY)) { ++underruns; ++restarts; audio_write_silence(); }
  enable_interrupts();
 }
}
/* Called from the frame loop's idle wait and from the renderer's loops,
 * hundreds of times a frame: the ring (20 ms buffers) is looked at once a
 * millisecond. The early return touches two cache lines of code: the
 * renderer evicts the rest between calls. */
int sys_snd_pump(void)
{
 uint32_t now=TICKS_READ();
 if(!running || now-pumped<pump_ticks)return 0;
 pumped=now;
 refill();
 return 1;
}
void sys_snd_counters(uint32_t out[4]) { out[0]=underruns; out[1]=late; out[2]=restarts; out[3]=collisions; }
#if !B64_SND_RSP
/* Every buffer mixed at once: nothing queued. */
uint32_t sys_snd_planned;
volatile uint32_t *sys_snd_done=&sys_snd_planned;
#endif
void sys_snd_report(void)
{
 log_printf("snd-out: cart rate=%d buffers=%lu frames=%lu ai_underruns=%lu late=%lu late_ticking=%lu collisions=%lu "
  "restarts=%lu latency_max_frames=%lu\n",audio_get_frequency(),(unsigned long)buffers,(unsigned long)frames,
  (unsigned long)underruns,(unsigned long)late,(unsigned long)late_ticking,(unsigned long)collisions,(unsigned long)restarts,
  (unsigned long)((PREMIX+2u)*frames_n));
#if B64_SND_RSP
 /* waited: buffers the CPU found unfinished (the check: every buffer, from
  * just after its command, so wait_us / waited is the RSP's time per buffer). */
 log_printf("snd-rsp: buffers=%lu cpu=%lu waited=%lu wait_us=%lu wait_us_max=%lu job_bytes_max=%lu\n",
  (unsigned long)rsp_buffers,(unsigned long)cpu_buffers,(unsigned long)rsp_waited,(unsigned long)rsp_wait_us,
  (unsigned long)rsp_wait_us_max,(unsigned long)job_bytes_max);
#if B64_SND_RSP==2
 log_printf("snd-rsp-check: buffers=%lu bad_buffers=%lu bad_samples=%lu bad_states=%lu max_err=%lu first_bad=%lu "
  "signal=%llu error=%llu\n",(unsigned long)check_buffers,(unsigned long)check_bad,(unsigned long)check_bad_samples,
  (unsigned long)check_bad_states,(unsigned long)check_max_err,(unsigned long)check_first,
  (unsigned long long)check_signal,(unsigned long long)check_error);
#endif
#endif
}
