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
 * Underruns are read from the AI's own busy bit, not from the SDK's queue. */
#include <libdragon.h>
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
static int16_t *premix[PREMIX];
static volatile uint32_t ready,rd,wr;           /* premixed buffers queued */
static volatile int mixing,started,running,ticking;
static volatile uint32_t underruns,buffers,frames,late,late_ticking,collisions,restarts;
static uint32_t frames_n,pumped,pump_ticks;
/* Inside the SDK's AI handler, interrupts off. */
static void fill(short *buffer,size_t n)
{
 int16_t *cached=CachedAddr(buffer);
 /* The AI is idle when it asks for more after it started: the queue ran dry. */
 if(started && !(AI_STATUS&AI_BUSY))++underruns;
 if(ready) {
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
  b64_snd_mix(cached,(uint32_t)n); ++late; if(ticking)++late_ticking;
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
 sys_heap_boot_pool_end();
 if(!arena || !premix[PREMIX-1u])sys_error("pool audio overflow: arena of %lu bytes",(unsigned long)bytes);
 if(frames_n>B64_SND_MIX_MAX)sys_error("snd: AI buffer of %lu frames",(unsigned long)frames_n);
 pump_ticks=TICKS_FROM_US(1000);
 audio_set_buffer_callback(fill);
 /* The AI interrupt comes only while a DMA runs: queue the first ones. */
 audio_write_silence();
 log_printf("snd-out: cart rate=%d buffer_frames=%lu premix=%u arena=%lu\n",audio_get_frequency(),
  (unsigned long)frames_n,PREMIX,(unsigned long)bytes);
 return arena;
}
/* The engine's arena is laid out: b64_snd_mix may run from here on. */
void sys_snd_start(void) { running=1; }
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
   b64_snd_mix(premix[wr],frames_n); ++late; if(ticking)++late_ticking;
  } else {
   mixing=1; enable_interrupts();
   b64_snd_mix(premix[wr],frames_n);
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
void sys_snd_report(void)
{
 log_printf("snd-out: cart rate=%d buffers=%lu frames=%lu ai_underruns=%lu late=%lu late_ticking=%lu collisions=%lu "
  "restarts=%lu latency_max_frames=%lu\n",audio_get_frequency(),(unsigned long)buffers,(unsigned long)frames,
  (unsigned long)underruns,(unsigned long)late,(unsigned long)late_ticking,(unsigned long)collisions,(unsigned long)restarts,
  (unsigned long)((PREMIX+2u)*frames_n));
}
