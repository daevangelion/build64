/* SPDX-License-Identifier: MIT */
/* Cart back end of include/b64/gpu.h. The renderer's polygons (view-space
 * vertices, already clipped and cut) go to a batch in RDRAM; one command
 * per batch has our RSP overlay (plat/n64/rsp_gpu.S) project every vertex
 * with integer arithmetic and run libdragon's triangle setup on each
 * triangle of the fan. No view transform or clipping runs on the RSP, and
 * not tiny3d's: its 16.16 clip space cannot hold a view from 8 to 22,000
 * map units (docs/design/render.md 6.2, measured). Texture and palette
 * loads, flat colours and the 2D layer's rectangles are raw RDP commands
 * in the same ring as the polygons (records the overlay sends on as they
 * are), so a material costs neither a command of its own nor a switch of
 * the RDP's buffer (the load words ported from MIT tr64 fee7054
 * plat/n64/gpu.c); render modes change only at pass boundaries, the
 * filter where a point-sampled tile meets a filtered one, through rdpq.
 *
 * Screen scale (architecture D27, Expansion Pak modes): the engine draws in
 * 320x240 pixels whatever the screen; a frame whose surface is 640 wide
 * (sx 1: x doubled) or 400 high (sy 1: y times 5/3, b64_gpu_rows) has the
 * RSP project at that size (the scale bits of each batch's horizon word)
 * and the scissors, tints, viewports and horizon here moved to it. The 2D
 * layer's rectangles are in its own grid (b64_gpu_rows2d): 320x240, or on
 * the 400-row screen Blood's 320x200 at two pixels a grid pixel each way.
 * With the Pak's three frame buffers (b64_gpu_async) frame_end does not
 * wait for the RDP: the RDP's end shows the buffer (rdpq_detach_cb), and
 * b64_gpu_finish waits for it before the next frame and before memory
 * the frame reads is reused. */
#include <libdragon.h>
#include <rspq_constants.h>
#include <string.h>
#include "b64/gpu.h"
#include "b64/mem.h"
#include "b64/limits.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "plat/n64/heap.h"
#include "plat/n64/gpu.h"
#include "build_id.h"   /* B64_TEST */
#define MODE_MASK (B64_GPU_CUTOUT|B64_GPU_BLEND33|B64_GPU_BLEND66|B64_GPU_NO_DEPTH)
/* The blender's surface share (fog alpha) of a blend mode: BLEND33 1/3,
 * BLEND66 2/3, both (BLEND50) 1/2. */
static inline int blend_alpha(int mode)
{ return (mode&B64_GPU_BLEND50)==B64_GPU_BLEND50 ? 128 : mode&B64_GPU_BLEND33 ? 85 : 170; }
/* The batch ring: polygon records (rsp_gpu.S) stored uncached, 8 bytes a
 * store, and queued a batch at a time. Written through the D-cache, the
 * ring took half of it from the frame's other data (measured on E1M1 pose
 * 0: the copy cost 2.7 ms and the other stages 1.8 ms more). The RSP
 * reports how far it has read (the progress word, uncached), so the CPU
 * reuses only what it has read; a batch never wraps. Anything sent to
 * the RSP another way (rdpq) is preceded by flush(). */
#define RING_BYTES 4096u
DEFINE_RSP_UCODE(rsp_gpu);
/* The clock read per polygon and material for poly_us and material_us:
 * measurement builds only (B64_TEST=1); a shipping build reports them 0. */
static inline uint32_t item_ticks(void) { return B64_TEST ? TICKS_READ() : 0u; }
void (*b64_gpu_batch_hook)(const void *batch,uint32_t bytes,int32_t horizon_q2);
uint32_t b64_gpu_overlay;
int b64_gpu_async;
extern void sys_gpu_present(surface_t *surface);
static struct {
 uint8_t *ring;
 volatile uint32_t *progress;
 surface_t *surface;
 b64_gpu_counts_t count;
 b64_gpu_material_t material;
 const uint8_t *texels,*tlut8,*tlut4[16],*ramp,*edge8;
 uint32_t start,tile_word,poly_ticks,material_ticks;
 uint32_t written,batch,read;   /* ring bytes: written, queued, read by the RSP (modulo 2^32) */
 volatile uint64_t *raw;        /* the open raw record's head (raw_open) */
 uint32_t raw_words;            /* the words it has room for */
 int32_t horizon_q2;
 uint16_t texture_rows;
 int16_t scissor[4];   /* the RDP's scissor as last set (rdpq_attach: the whole screen) */
 /* in_frame: 0 outside a frame, 1 in one, 2 in one with a viewport that
  * moves the polygons (b64_gpu_viewport; one test on b64_gpu_poly's path),
  * 3 drawing into a render target (b64_gpu_target: the view scaled) */
 int mode,filter,half_pixel,initialized,in_frame;
 /* b64_gpu_viewport: side' = (side >> vp_shift) + depth vp_kx / 160, up'
  * = up >> vp_shift; the frame's own horizon. */
 int vp_shift; int32_t vp_kx,frame_horizon_q2;
 /* The frame's screen scale (sx, sy: 0 or 1) and a frame drawn but not
  * yet waited for (b64_gpu_async). */
 int sx,sy,pending;
} gpu;
static volatile int shown;
/* One RDP command word: one 8-byte store to the uncached ring (two 4-byte
 * stores cost two bus writes). */
static void word(volatile uint64_t **p,uint32_t a,uint32_t b) { **p=(uint64_t)a<<32|b; ++*p; }
/* rdpq_init's transform stack (the fork's src/rdpq/rdpq_xform.c: 16
 * matrices, 640 B of .bss, set to the identity) serves only rdpq_xform_*
 * and rdpq_tex_blit's allow_xform, which this cart never calls. Linked
 * with --wrap __rdpq_xform_init (plat/n64/module.mk) the init does
 * nothing and the linker drops the stack; a transform call would find no
 * stack (a NULL pointer, as after rdpq_close). */
void __wrap___rdpq_xform_init(void) { }
void b64_gpu_init(void)
{
 if(gpu.initialized)return;
 sys_heap_boot_pool_begin(B64_MEM_gpu);
 rdpq_init();
#ifdef B64_RDPQ_DEBUG
 /* Diagnostic builds only (make B64_RDPQ_DEBUG=1; the validator does not
  * fit the shipping image row): libdragon's RDP command validator. */
 rdpq_debug_start();
#endif
 gpu.ring=malloc_uncached(RING_BYTES);
 gpu.progress=malloc_uncached(16);
 if(!gpu.ring || !gpu.progress)sys_error("gpu: workspace allocation");
 sys_heap_boot_pool_end();
 *gpu.progress=0;
 b64_gpu_overlay=rspq_overlay_register(&rsp_gpu);
 rspq_write(b64_gpu_overlay,B64_RSP_GPU_INIT,PhysicalAddr(gpu.progress));
 gpu.initialized=1;
}
int b64_gpu_wide(void) { return gpu.sx; }
__attribute__((noinline)) int32_t b64_gpu_rows(int32_t v) { return gpu.sy ? (v*5+(v<0 ? -1 : 1))/3 : v; }
int b64_gpu_rows2d(void) { return gpu.sy ? 200 : B64_HEIGHT; }
/* Async frames (the Pak's frame buffers): the RDP's SYNC_FULL callback,
 * in its interrupt, shows the finished buffer; b64_gpu_rsp_wait has the
 * RDP done, the interrupt follows. */
static void show_async(void *surface) { sys_gpu_present(surface); shown=1; }
void b64_gpu_finish(void)
{
 if(!gpu.pending)return;
 b64_gpu_rsp_wait();
 while(!shown) { }
 gpu.pending=0;
}
/* Queue the open batch. Before any other command reaches the RSP: commands
 * run in order, so materials, modes and scissors stay between the
 * polygons they were set for. */
static void flush(void)
{
 uint32_t bytes=gpu.written-gpu.batch; uint8_t *at;
 if(!bytes)return;
 at=gpu.ring+(gpu.batch&(RING_BYTES-1u));
 if(b64_gpu_batch_hook)b64_gpu_batch_hook(at,bytes,gpu.horizon_q2);
 /* rdpq_write: the command writes RDP commands (rdpq.h, for blocks) */
 rdpq_write(-1,b64_gpu_overlay,B64_RSP_GPU_POLYS,PhysicalAddr(at),bytes,gpu.written,
            (uint32_t)(uint16_t)gpu.horizon_q2|(uint32_t)gpu.sx<<16|(uint32_t)gpu.sy<<17);
 gpu.batch=gpu.written;
}
#ifdef B64_BAKE
/* Test builds (engine/render/bake.c): the open batch queued before a baked
 * list's commands, which must follow every polygon drawn before them. */
void b64_gpu_flush(void) { flush(); }
#endif
#ifdef B64_BAKE_LOG
/* Measurement builds: rsp_gpu.S's cycles (RDP clock, 62.5 MHz) since the
 * last call, read after the frame (rsp_gpu.S B64_RSP_CLOCK). */
uint32_t b64_gpu_rsp_cycles(void)
{
 static uint32_t buf[4] __attribute__((aligned(16)));
 volatile uint32_t *out=UncachedAddr(buf);
 data_cache_hit_writeback_invalidate(buf,sizeof(buf));
 out[1]=0;
 rspq_write(b64_gpu_overlay,B64_RSP_GPU_CLOCK,PhysicalAddr(buf));
 b64_gpu_rsp_wait();
 return out[1];
}
#endif
/* The RSP goes idle by reading SP_STATUS for SIG_MORE and then halting
 * itself (rsp_queue.inc, RSPQCmd_WaitNewInput); rspq_flush sets SIG_MORE
 * and clears the halt in one write. A flush landing between that read and
 * the halt leaves the RSP halted with SIG_MORE set and the new commands
 * unread; libdragon writes the flush twice, 10 CPU cycles apart, against
 * it, but stock ares runs the RSP after each CPU slice in recompiled blocks
 * and a block ends at the read's branch, so both writes can land in the
 * window (measured, RspHang: SwCook's menu variant, sp_status 0x7003 at
 * the 200 ms rspq_syncpoint_wait timeout, every run). The CPU sets SIG_MORE
 * only together with clearing the halt, so a halted RSP with SIG_MORE set
 * is that state and nothing else: flush again. Every CPU wait for the RSP
 * here calls this. */
uint32_t b64_gpu_rsp_kicks;
static void kick(void)
{
 if((*SP_STATUS&(SP_STATUS_HALTED|SP_STATUS_SIG_MORE))==(SP_STATUS_HALTED|SP_STATUS_SIG_MORE)) { rspq_flush(); ++b64_gpu_rsp_kicks; }
}
/* Until the RSP has reached `sync` (flushed) and halted, kicking. */
void b64_gpu_rsp_sync(rspq_syncpoint_t sync)
{
 uint32_t began=TICKS_READ();
 while(!rspq_syncpoint_check(sync) || !(*SP_STATUS&SP_STATUS_HALTED)) {
  kick();
  if(TICKS_READ()-began>TICKS_FROM_MS(500))
   sys_error("gpu: RSP wait timed out (sp_status %08lx dp_status %08lx)",(unsigned long)*SP_STATUS,(unsigned long)*DP_STATUS);
 }
}
/* rspq_wait that cannot be stranded: b64_gpu_rsp_sync on a syncpoint of
 * its own, then rspq_wait (rdpq's fence, the RDP back on its dynamic
 * buffer, a syncpoint), whose flush then finds the RSP halted, outside the
 * window, and whose 200 ms poll writes nothing. */
void b64_gpu_rsp_wait(void)
{
 rspq_syncpoint_t sync=rspq_syncpoint_new();
 rspq_flush();
 b64_gpu_rsp_sync(sync);
 rspq_wait();
}
/* Room for a record of `bytes` at the ring's write position. */
static volatile uint64_t *room(uint32_t bytes)
{
 uint32_t at=gpu.written&(RING_BYTES-1u),open=gpu.written-gpu.batch;
 /* the open batch would exceed the RSP's buffer or run past the ring's end */
 if(open+bytes>B64_RSP_GPU_BATCH || (gpu.batch&(RING_BYTES-1u))+open+bytes>RING_BYTES)flush();
 if(at+bytes>RING_BYTES) { gpu.written+=RING_BYTES-at; gpu.batch=gpu.written; at=0; }
 if(gpu.written+bytes-gpu.read>RING_BYTES) {
  gpu.read=*gpu.progress;
  if(gpu.written+bytes-gpu.read>RING_BYTES) {
   rspq_flush();   /* the RSP may be waiting for input */
   do { kick(); gpu.read=*gpu.progress; } while(gpu.written+bytes-gpu.read>RING_BYTES);
  }
 }
 gpu.written+=bytes;
 return (volatile uint64_t *)(void *)(gpu.ring+at);
}
/* A raw record (rsp_gpu.S: vertex count 0, then RDP commands the overlay
 * sends on as they are) with room for `words` commands, written through
 * the pointer returned; raw_close ends it where that pointer has got to
 * and gives the rest of the room back. At most RAW_WORDS: a record fits
 * an empty batch. */
#define RAW_WORDS ((B64_RSP_GPU_BATCH-8u)/8u)
static volatile uint64_t *raw_open(uint32_t words)
{
 gpu.raw=room(8u+8u*words); gpu.raw_words=words;
 return gpu.raw+1;
}
static void raw_close(volatile uint64_t *end)
{
 uint32_t words=(uint32_t)(end-(gpu.raw+1));
 if(words>gpu.raw_words)sys_error("gpu: raw record of %lu words",(unsigned long)words);
 *gpu.raw=(uint64_t)(words<<16)<<32;
 gpu.written-=8u*(gpu.raw_words-words); gpu.count.command_bytes+=8u+8u*words;
}
/* What the combiner does with a material: */
enum { KIND_INDEXED, KIND_FLAT, KIND_RAMP, KIND_RAMP_ALPHA, KIND_RECT, KIND_DIRECT };
static int kind_of(const b64_gpu_material_t *m)
{
 if(!m->texels)return KIND_FLAT;
 if(m->format==B64_GPU_I4)return KIND_RAMP;
#if B64_TILE_VIEWS
 if(m->format==B64_GPU_RGBA16)return KIND_DIRECT;
#endif
 return m->format==B64_GPU_IA4 ? KIND_RAMP_ALPHA : KIND_INDEXED;
}
/* A few times a frame (pass changes): kept out of the hot code (plat/n64/hot.ld). */
__attribute__((noinline,cold)) static void set_mode(int mode,int kind,int filter)
{
 flush();
 rdpq_sync_pipe();
 rdpq_set_mode_standard();
 rdpq_mode_begin();
 rdpq_mode_persp(true); rdpq_mode_filter(filter ? FILTER_BILINEAR : FILTER_POINT);
 rdpq_mode_tlut(kind==KIND_INDEXED ? TLUT_RGBA16 : TLUT_NONE);
 /* The 16-bit frame buffer keeps 5 bits per channel: the magic-square
  * dither keeps the mean colour (truncation lost about a tenth of it). */
 rdpq_mode_antialias(AA_NONE); rdpq_mode_dithering(DITHER_SQUARE_NONE);
 switch(kind) {
 case KIND_FLAT: rdpq_mode_combiner(RDPQ_COMBINER1((PRIM,0,SHADE,0),(0,0,0,1))); break;
 /* The ramp (D12): lo + (hi - lo) * intensity, lo in PRIM and hi in ENV, then times the shade. */
 case KIND_RAMP: rdpq_mode_combiner(RDPQ_COMBINER2((ENV,PRIM,TEX0,PRIM),(0,0,0,1),(COMBINED,0,SHADE,0),(0,0,0,COMBINED))); break;
 case KIND_RAMP_ALPHA: rdpq_mode_combiner(RDPQ_COMBINER2((ENV,PRIM,TEX0,PRIM),(0,0,0,TEX0),(COMBINED,0,SHADE,0),(0,0,0,COMBINED))); break;
 default: rdpq_mode_combiner(RDPQ_COMBINER1((TEX0,0,SHADE,0),(0,0,0,TEX0)));
 }
 rdpq_mode_zbuf(!(mode&B64_GPU_NO_DEPTH),!(mode&(B64_GPU_NO_DEPTH|B64_GPU_BLEND33|B64_GPU_BLEND66)));
 /* Half opaque or more: filtered cut-outs keep the outline point sampling draws. */
 rdpq_mode_alphacompare(mode&B64_GPU_CUTOUT ? 128 : 0);
 if(mode&(B64_GPU_BLEND33|B64_GPU_BLEND66)) {
  /* build-render.md 5.3: 1/3 or 2/3 of the surface over what is behind (both: 1/2). */
  rdpq_set_fog_color(RGBA32(0,0,0,blend_alpha(mode)));
  rdpq_mode_blender(RDPQ_BLENDER((IN_RGB,FOG_ALPHA,MEMORY_RGB,INV_MUX_ALPHA)));
 } else rdpq_mode_blender(0);
 rdpq_mode_end();
 gpu.mode=mode|kind<<8; gpu.filter=filter;
}
void b64_gpu_frame_begin(const b64_gpu_view_t *view)
{
 unsigned r=(view->clear>>11)&31u,g=(view->clear>>6)&31u,b=(view->clear>>1)&31u;
 if(!gpu.initialized || gpu.in_frame)sys_error("gpu: frame begin");
 b64_gpu_finish();
 gpu.surface=display_get();
 gpu.sx=gpu.surface->width>B64_WIDTH; gpu.sy=gpu.surface->height==400;
 gpu.start=sys_time_us();
 memset(&gpu.count,0,sizeof(gpu.count)); memset(&gpu.material,0,sizeof(gpu.material));
 memset(gpu.tlut4,0,sizeof(gpu.tlut4));
 gpu.texels=gpu.tlut8=gpu.ramp=gpu.edge8=NULL; gpu.mode=-1; gpu.tile_word=0; gpu.half_pixel=0; gpu.in_frame=1;
 gpu.horizon_q2=gpu.frame_horizon_q2=b64_gpu_rows(view->horizon_q8>>6);
 rdpq_attach(gpu.surface,display_get_zbuf());
 gpu.scissor[0]=gpu.scissor[1]=0; gpu.scissor[2]=B64_WIDTH; gpu.scissor[3]=B64_HEIGHT;
 rdpq_set_mode_standard();
 rdpq_clear(RGBA32(r<<3|r>>2,g<<3|g>>2,b<<3|b>>2,255)); rdpq_clear_z(0xfffc);
}
static unsigned log2_of(unsigned n) { unsigned k=0; while((1u<<k)<n)++k; return k; }
/* RGBA32 of a big-endian RGBA5551 word. */
static uint32_t rgba32_of(const uint8_t *p)
{
 unsigned c=(unsigned)p[0]<<8|p[1],r=(c>>11)&31u,g=(c>>6)&31u,b=(c>>1)&31u;
 return (uint32_t)(r<<3|r>>2)<<24|(uint32_t)(g<<3|g>>2)<<16|(uint32_t)(b<<3|b>>2)<<8|255u;
}
static void texture(const b64_gpu_material_t *m,int filter)
{
#if B64_TILE_VIEWS
 unsigned ci8=m->format==B64_GPU_CI8,ramp=m->format==B64_GPU_I4 || m->format==B64_GPU_IA4,direct=m->format==B64_GPU_RGBA16;
#else
 unsigned ci8=m->format==B64_GPU_CI8,ramp=m->format==B64_GPU_I4 || m->format==B64_GPU_IA4,direct=0;
#endif
 unsigned pitch=direct ? 2u*m->width : ci8 ? (m->width+7u)&~7u : (((m->width+1u)>>1)+7u)&~7u;
 unsigned bytes=pitch*m->rows,words=pitch/8u,slot=0,expect,half=filter ? 2u : 0u;
 uint32_t tile,key,format; volatile uint64_t *p,*begin;
 const uint8_t *edge=ci8 && filter ? m->edge : NULL;
 int load_texels=m->texels!=gpu.texels || m->rows!=gpu.texture_rows,load_tlut=0,load_ramp=0,load_edge=0,loads;
 /* A palette format keeps the upper half of TMEM for the palette. */
 if(!bytes || bytes>(ramp || direct ? 4096u : 2048u))sys_error("gpu: piece of %ux%u exceeds TMEM",m->width,m->rows);
 if(ramp) { load_ramp=m->tlut!=gpu.ramp; format=m->format==B64_GPU_I4 ? FMT_I4 : FMT_IA4; }
 else if(direct)format=FMT_RGBA16;
 else if(ci8) {
  /* Entry 255 holds a filtered cut-out's edge colour (n64-tiles.md 3); any
   * other CI8 material gets the lookup's own back with the whole palette. */
  load_tlut=m->tlut!=gpu.tlut8 || (gpu.edge8 && !edge);
  load_edge=edge && (load_tlut || edge!=gpu.edge8);
  format=FMT_CI8;
 }
 else { slot=(unsigned)(((uintptr_t)m->tlut>>5)&15u); load_tlut=m->tlut!=gpu.tlut4[slot]; format=FMT_CI4; }
 /* Render tile 0: format, line, palette slot, wrap (mask) or clamp per axis. */
 tile=(m->flags&B64_GPU_WRAP_T ? log2_of(m->rows)<<14 : 1u<<19)|(m->flags&B64_GPU_WRAP_S ? log2_of(m->width)<<4 : 1u<<9)|slot<<20;
#if B64_SW
 /* shift t (bits 10-13), shift s (0-3): b64_gpu_material_t.shift */
 tile|=(uint32_t)(m->shift>>4)<<10|(uint32_t)(m->shift&15u);
#endif
 key=tile|(uint32_t)filter<<31;   /* the tile size depends on the filter */
 if(!load_texels && !load_tlut && !load_ramp && !load_edge && key==gpu.tile_word)return;
 /* syncs 16, palette load 32, edge colour 32, ramp colours 16, texel load
  * 40, a SYNC_TILE before each load after the first, render tile 16. Every
  * load goes through tile 7 and leaves it busy until the RDP has done it:
  * the next SET_TILE 7 waits for it (libdragon's validator, rdpq_debug:
  * "tile 7 might be busy, SYNC_TILE is missing" before the texel load that
  * follows a palette load). */
 loads=load_tlut+load_edge+load_texels;
 expect=16u+(load_tlut ? 32u : 0u)+(load_edge ? 32u : 0u)+(load_ramp ? 16u : 0u)+(load_texels ? 40u : 0u)+16u+
        (loads>1 ? 8u*(uint32_t)(loads-1) : 0u);
 loads=0;
 p=raw_open(expect/8u); begin=p;
 word(&p,0xe7000000u,0); word(&p,0xe8000000u,0);
 if(load_tlut) {
  unsigned entries=ci8 ? 256u : 16u;
  ++loads;
  word(&p,0xfd000000u|(uint32_t)FMT_RGBA16<<19|(entries-1u),PhysicalAddr(m->tlut));
  word(&p,0xf5000000u|(uint32_t)FMT_I4<<19|(256u+16u*slot),7u<<24);
  word(&p,0xe6000000u,0); word(&p,0xf0000000u,7u<<24|(entries-1u)<<14);
  if(ci8) { gpu.tlut8=m->tlut; gpu.edge8=NULL; memset(gpu.tlut4,0,sizeof(gpu.tlut4)); }
  else { gpu.tlut4[slot]=m->tlut; gpu.tlut8=gpu.edge8=NULL; }
  ++gpu.count.palette_uploads;
 }
 if(load_edge) {
  /* One entry, quadrupled, at TLUT entry 255 (TMEM word 256 + 255). */
  if(loads++)word(&p,0xe8000000u,0);
  word(&p,0xfd000000u|(uint32_t)FMT_RGBA16<<19,PhysicalAddr(edge));
  word(&p,0xf5000000u|(uint32_t)FMT_I4<<19|511u,7u<<24);
  word(&p,0xe6000000u,0); word(&p,0xf0000000u,7u<<24);
  gpu.edge8=edge; ++gpu.count.palette_uploads;
 }
 if(load_ramp) {
  word(&p,0xfa000000u,rgba32_of(m->tlut)); word(&p,0xfb000000u,rgba32_of(m->tlut+2));   /* PRIM = lo, ENV = hi */
  gpu.ramp=m->tlut;
 }
 if(load_texels) {
  /* The piece as 16-bit texels; rows are stored at the TMEM pitch. One
   * LOAD_BLOCK (the load tile's line field 0: LOAD_BLOCK would skip that
   * many words per row) when its line counter (dxt per 64-bit word, a new
   * row at each 2048) stays right: it gains e = dxt x words - 2048 per row
   * and puts the odd rows' word swap early once rows x e reaches dxt (a
   * 320-byte row: dxt 52, e 32, wrong from row 2 on; any power-of-two
   * word count: e 0). Otherwise LOAD_TILE of pitch/2 x rows texels, line =
   * words (slower on the RDP, so only where needed). */
  unsigned dxt=(2048u+words-1u)/words;
  if(loads++)word(&p,0xe8000000u,0);
  if((uint32_t)m->rows*(dxt*words-2048u)>=dxt) {
   word(&p,0xfd000000u|(uint32_t)FMT_RGBA16<<19|(pitch/2u-1u),PhysicalAddr(m->texels));
   word(&p,0xf5000000u|(uint32_t)FMT_RGBA16<<19|words<<9,7u<<24);
   word(&p,0xe6000000u,0);
   word(&p,0xf4000000u,7u<<24|(pitch/2u-1u)<<14|(m->rows-1u)<<2);
  } else {
   word(&p,0xfd000000u|(uint32_t)FMT_RGBA16<<19,PhysicalAddr(m->texels));
   word(&p,0xf5000000u|(uint32_t)FMT_RGBA16<<19,7u<<24);
   word(&p,0xe6000000u,0);
   word(&p,0xf3000000u,7u<<24|(bytes/2u-1u)<<12|dxt);
  }
  word(&p,0xe7000000u,0);
  /* Texels past 2 KiB overwrite the palettes. */
  if(bytes>2048u) { gpu.tlut8=gpu.edge8=NULL; memset(gpu.tlut4,0,sizeof(gpu.tlut4)); }
  gpu.texels=m->texels; gpu.texture_rows=m->rows; ++gpu.count.texture_uploads; gpu.count.upload_bytes+=bytes;
 }
 word(&p,0xf5000000u|format<<19|words<<9,tile);
 /* Filtered, the tile starts half a texel in (10.2: 2), so texel centres
  * fall on half texels as point sampling has them; clamping stops at the
  * edge texels' centres. */
 word(&p,0xf2000000u|half<<12|half,((m->width-1u)*4u+half)<<12|((m->rows-1u)*4u+half));
 gpu.tile_word=key;
 if(8u*(uint32_t)(p-begin)!=expect)sys_error("gpu: texture record size");
 raw_close(p);
}
void b64_gpu_material(const b64_gpu_material_t *m)
{
 int mode=m->flags&MODE_MASK,kind=kind_of(m),filter=kind!=KIND_FLAT && (m->flags&B64_GPU_FILTER); uint32_t began=item_ticks();
 if(!gpu.in_frame)sys_error("gpu: material outside a frame");
 ++gpu.count.materials;
 if(gpu.mode!=(mode|kind<<8))set_mode(mode,kind,filter);
 else if(kind!=KIND_FLAT && filter!=gpu.filter) {
  flush(); rdpq_sync_pipe(); rdpq_mode_filter(filter ? FILTER_BILINEAR : FILTER_POINT); gpu.filter=filter;
 }
 if(kind==KIND_FLAT) {
  unsigned r=(m->flat>>11)&31u,g=(m->flat>>6)&31u,b=(m->flat>>1)&31u;
  volatile uint64_t *p=raw_open(2);
  /* SYNC_PIPE, SET_PRIM_COLOR (no LOD terms) */
  word(&p,0xe7000000u,0); word(&p,0xfa000000u,(uint32_t)(r<<3|r>>2)<<24|(uint32_t)(g<<3|g>>2)<<16|(uint32_t)(b<<3|b>>2)<<8|255u);
  raw_close(p);
  gpu.ramp=NULL;   /* PRIM no longer holds a ramp end */
 } else texture(m,filter);
 /* Point sampled: s, t taken at pixel centres as the host does (point_poly). */
 gpu.half_pixel=kind!=KIND_FLAT && !filter;
 gpu.material=*m;
 gpu.material_ticks+=item_ticks()-began;
}
/* floor(x) for |x| <= 32767: the FPU's FLOOR.W.S (as truncation corrected
 * for negative fractions, one instruction). */
static inline int32_t floor_of(float x)
{
 float f; int32_t r;
 __asm__("floor.w.s %0,%1" : "=f"(f) : "f"(x));
 __asm__("mfc1 %0,%1" : "=r"(r) : "f"(f));
 return r;
}
static void point_poly(const b64_gpu_vertex_t *in,unsigned count);
/* The polygon moved into the viewport (b64_gpu_viewport), then queued as
 * any other; or b64_gpu_poly's checks failed. */
__attribute__((noinline,cold)) static void moved_poly(const b64_gpu_vertex_t *in,unsigned count)
{
 b64_gpu_vertex_t v[B64_GPU_POLY_MAX]; unsigned i;
 int state=gpu.in_frame;
 if(state<2 || count<3 || count>B64_GPU_POLY_MAX)sys_error("gpu: polygon of %u vertices",count);
 for(i=0;i<count;++i) {
  v[i]=in[i];
#if B64_TILE_VIEWS
  if(state==3) {
   /* the target (b64_gpu_target): column / 5 = 160 + 160 side' / depth
    * with side' = (side - 4 depth) / 5; row * 4 / 15 with up' = 4 up / 15
    * and the horizon scaled alike */
   v[i].side=(int32_t)(((int64_t)in[i].side-4*(int64_t)(uint32_t)in[i].depth)/5);
   v[i].up=(int32_t)((int64_t)in[i].up*4/15);
  } else
#endif
  {
   v[i].side=(in[i].side>>gpu.vp_shift)+(int32_t)(((int64_t)(uint32_t)in[i].depth*gpu.vp_kx)/160);
   v[i].up=in[i].up>>gpu.vp_shift;
  }
 }
 gpu.in_frame=1; b64_gpu_poly(v,count); gpu.in_frame=state;
}
typedef char vertex_is_5_words[sizeof(b64_gpu_vertex_t)==20 ? 1 : -1];   /* rsp_gpu.S's record */
void b64_gpu_poly(const b64_gpu_vertex_t *in,unsigned count)
{
 uint32_t nearest=in[0].depth,i,words,began=item_ticks(); const uint32_t *from=(const uint32_t *)(const void *)in; unsigned k;
 volatile uint64_t *p;
 if(gpu.in_frame!=1 || count<3 || count>B64_GPU_POLY_MAX) { moved_poly(in,count); return; }
 if(gpu.half_pixel) { gpu.half_pixel=0; point_poly(in,count); gpu.half_pixel=1; return; }
 for(i=1;i<count;++i)if((uint32_t)in[i].depth<nearest)nearest=in[i].depth;
 if(nearest<B64_GPU_NEAR*8u)sys_error("gpu: vertex at depth %lu",(unsigned long)nearest>>4);
 k=nearest<B64_GPU_BAND1*16u ? 0 : nearest<B64_GPU_BAND2*16u ? 1 : 2;
 /* The record of rsp_gpu.S: count, decal, flat (a material with no texels,
  * a stand-in's colour: untextured triangles) and band; the nearest depth;
  * the vertices as they are; padding to 8 bytes. */
 words=5u*count;
 p=room((8u+4u*words+7u)&~7u);
 *p++=(uint64_t)(count|(gpu.material.flags&B64_GPU_DECAL ? 256u : 0u)|(gpu.material.texels ? 0u : 512u)|k<<16)<<32|nearest;
 for(i=0;i+1u<words;i+=2u)*p++=(uint64_t)from[i]<<32|from[i+1u];
 if(words&1u)*p=(uint64_t)from[words-1u]<<32;
 ++gpu.count.polygons; gpu.count.triangles+=count-2u; gpu.count.vertices+=count;
 gpu.count.command_bytes+=28u*count+8u*(count-2u);
 gpu.poly_ticks+=item_ticks()-began;
}
/* The RDP takes a pixel's s, t at its corner, the host (plat/host/gpu.c)
 * at its centre; point sampled, a 1:1 quad (the 2D layer's text) then
 * lands on texel edges and some rows round to the neighbour. So s, t move
 * by half a pixel in x and y: the affine gradient of the fan's largest
 * triangle in screen space (exact for the 2D layer's constant depth, a
 * fraction of a texel elsewhere). Not the first triangle's: a cut puts
 * corners on an edge, and three corners nearly in a line have a gradient
 * of rounding (BB1's distant grass: a move past the 16-bit s, t, every
 * corner held at one limit, one texel column across the floor). The move
 * is cut so that no corner passes the s10.5 range: a corner held at a
 * limit would change the polygon's gradient. Filtered materials keep
 * their half-texel tile rule only (texture()). */
__attribute__((noinline,cold)) static void point_poly(const b64_gpu_vertex_t *in,unsigned count)
{
 b64_gpu_vertex_t v[B64_GPU_POLY_MAX]; float x[B64_GPU_POLY_MAX],y[B64_GPU_POLY_MAX],area=0.0f,ds,dt; unsigned i,b=1;
 for(i=0;i<count;++i) {
  float inverse=1.0f/(float)(uint32_t)in[i].depth;
  /* in the screen's own pixels: half of one of them (D27 Pak modes; 153.6
   * times 5/3 on the 400-row screen) */
  x[i]=(float)(B64_GPU_FOCAL_X*(1+gpu.sx))*(float)in[i].side*inverse; y[i]=(gpu.sy ? -256.0f : -153.6f)*(float)in[i].up*inverse;
 }
 for(i=1;i+1u<count;++i) {
  float a=(x[i]-x[0])*(y[i+1u]-y[0])-(x[i+1u]-x[0])*(y[i]-y[0]);
  if(__builtin_fabsf(a)>__builtin_fabsf(area)) { area=a; b=i; }
 }
 memcpy(v,in,count*sizeof(*v));
 if(area>1e-3f || area<-1e-3f) {
  float s1=(float)(in[b].s-in[0].s),s2=(float)(in[b+1u].s-in[0].s),t1=(float)(in[b].t-in[0].t),t2=(float)(in[b+1u].t-in[0].t);
  float x1=x[b]-x[0],x2=x[b+1u]-x[0],y1=y[b]-y[0],y2=y[b+1u]-y[0];
  int32_t slo=in[0].s,shi=slo,tlo=in[0].t,thi=tlo;
  for(i=1;i<count;++i) {
   if(in[i].s<slo)slo=in[i].s;
   if(in[i].s>shi)shi=in[i].s;
   if(in[i].t<tlo)tlo=in[i].t;
   if(in[i].t>thi)thi=in[i].t;
  }
  /* half of (d/dx + d/dy), in the vertices' 1/32 texels */
  ds=0.5f*((s1*y2-s2*y1)+(x1*s2-x2*s1))/area;
  dt=0.5f*((t1*y2-t2*y1)+(x1*t2-x2*t1))/area;
  if(ds>(float)(32767-shi))ds=(float)(32767-shi);
  if(ds<(float)(-32768-slo))ds=(float)(-32768-slo);
  if(dt>(float)(32767-thi))dt=(float)(32767-thi);
  if(dt<(float)(-32768-tlo))dt=(float)(-32768-tlo);
  for(i=0;i<count;++i) {
   v[i].s=(int16_t)floor_of((float)v[i].s+ds+0.5f);
   v[i].t=(int16_t)floor_of((float)v[i].t+dt+0.5f);
  }
 }
 b64_gpu_poly(v,count);
}
#if B64_TILE_VIEWS
/* A scissor inside a render target (b64_gpu_target): the screen's columns
 * and rows scaled to the target's. Out of the hot code. */
__attribute__((noinline,cold)) static void target_scissor(int *left,int *top,int *right,int *bottom)
{ *left/=5; *right=(*right+4)/5; *top=*top*4/15; *bottom=(*bottom*4+14)/15; }
#endif
/* SET_SCISSOR of [left, right) x [top, bottom) in the engine's pixels, on
 * the screen's own rows and columns (10.2 corners; the SDK macro's checks
 * are the callers'). */
static void scissor(int left,int top,int right,int bottom)
{
 __rdpq_set_scissor((uint32_t)left<<(14+gpu.sx)|(uint32_t)b64_gpu_rows(top)<<2,(uint32_t)right<<(14+gpu.sx)|(uint32_t)b64_gpu_rows(bottom)<<2);
}
void b64_gpu_scissor(int left,int top,int right,int bottom)
{
 if(!gpu.in_frame || left<0 || top<0 || right>B64_WIDTH || bottom>B64_HEIGHT || left>right || top>bottom)
  sys_error("gpu: scissor %d %d %d %d",left,top,right,bottom);
#if B64_TILE_VIEWS
 if(gpu.in_frame==3)target_scissor(&left,&top,&right,&bottom);
#endif
 /* the 2D layer sets each call's clip and the whole screen after it,
  * mostly the whole screen both times: nothing to send */
 if(left==gpu.scissor[0] && top==gpu.scissor[1] && right==gpu.scissor[2] && bottom==gpu.scissor[3])return;
 flush();
 scissor(left,top,right,bottom);
 gpu.scissor[0]=(int16_t)left; gpu.scissor[1]=(int16_t)top; gpu.scissor[2]=(int16_t)right; gpu.scissor[3]=(int16_t)bottom;
}
/* The 2D layer's mode (a pass change, out of the hot code; set_mode's
 * body is not shared so that the render window keeps its layout): no
 * perspective (texture rectangles take none), point sampled, the
 * palette's texel times PRIM (the rectangle's colour), no depth; cut-out
 * and blend as set_mode. */
__attribute__((noinline,cold)) static void set_rect_mode(int mode)
{
 flush();
 rdpq_sync_pipe();
 rdpq_set_mode_standard();
 rdpq_mode_begin();
 rdpq_mode_persp(false); rdpq_mode_filter(FILTER_POINT); rdpq_mode_tlut(TLUT_RGBA16);
 rdpq_mode_antialias(AA_NONE); rdpq_mode_dithering(DITHER_SQUARE_NONE);
 rdpq_mode_combiner(mode&B64_GPU_RECT_MASK ? RDPQ_COMBINER1((0,0,0,PRIM),(0,0,0,TEX0)) :
                    RDPQ_COMBINER1((TEX0,0,PRIM,0),(0,0,0,TEX0)));
 rdpq_mode_zbuf(false,false);
 rdpq_mode_alphacompare(mode&B64_GPU_CUTOUT ? 128 : 0);
 if(mode&(B64_GPU_BLEND33|B64_GPU_BLEND66)) {
  rdpq_set_fog_color(RGBA32(0,0,0,blend_alpha(mode)));
  rdpq_mode_blender(RDPQ_BLENDER((IN_RGB,FOG_ALPHA,MEMORY_RGB,INV_MUX_ALPHA)));
 } else rdpq_mode_blender(0);
 rdpq_mode_end();
 gpu.mode=mode|KIND_RECT<<8; gpu.filter=0;
}
/* Texture rectangles as raw RDP commands after the material's loads:
 * SET_PRIM_COLOR where the colour changes (no pipe sync needed), then
 * TEXTURE_RECTANGLE (10.2 corners, tile 0, s10.5 start, s5.10 steps; on a
 * 640-wide screen x doubled, on the 400-row one y: the corners doubled and
 * the steps halved, and the start a quarter grid pixel's step back (s -
 * dsdx/128), so that a grid pixel's two screen pixels sample a quarter
 * step either side of its own sample and take its texel; from s itself
 * the second would sample half a step on, the next texel from draw2d's
 * pixel-centre starts, and every picture would show one screen pixel
 * left and up of its grid. The rectangles are in the 2D grid,
 * b64_gpu_rows2d), RECT_RUN rectangles a record.
 * The loads are b64_gpu_material's, told that its mode is set (the rect
 * mode is restored after it): texture() keeps its one caller, so the
 * render window's code is laid out as without rectangles. */
#define RECT_RUN (RAW_WORDS/3u)
void b64_gpu_rects(const b64_gpu_material_t *m,const b64_gpu_rect_t *r,unsigned count)
{
 int mode=(m->flags&(MODE_MASK|B64_GPU_RECT_MASK))|B64_GPU_NO_DEPTH;
 volatile uint64_t *p=NULL; uint32_t colour=0,began; unsigned i;
 if(!gpu.in_frame || gpu.in_frame==3 || !m->texels || (m->format!=B64_GPU_CI8 && m->format!=B64_GPU_CI4) ||
    (m->flags&(B64_GPU_WRAP_S|B64_GPU_WRAP_T|B64_GPU_FILTER)))
  sys_error("gpu: rectangles of format %u flags %u",m->format,m->flags);
 if(!count)return;
 if(gpu.mode!=(mode|KIND_RECT<<8))set_rect_mode(mode);
 gpu.mode=(m->flags&MODE_MASK)|KIND_INDEXED<<8;
 b64_gpu_material(m);
 gpu.material.flags&=(uint8_t)~B64_GPU_RECT_MASK; /* not a polygon depth bias */
 gpu.mode=mode|KIND_RECT<<8;
 gpu.ramp=NULL;   /* PRIM no longer holds a ramp end */
 began=item_ticks();
 for(i=0;i<count;++i,++r) {
  uint32_t c=(uint32_t)r->r<<24|(uint32_t)r->g<<16|(uint32_t)r->b<<8|255u;
  if(r->x0<0 || r->y0<0 || r->x1>B64_WIDTH || r->y1>b64_gpu_rows2d() || r->x0>=r->x1 || r->y0>=r->y1)
   sys_error("gpu: rectangle %d %d %d %d",r->x0,r->y0,r->x1,r->y1);
  if(!(i%RECT_RUN)) {
   if(p)raw_close(p);
   p=raw_open(3u*(count-i<RECT_RUN ? count-i : RECT_RUN));
  }
  if(!i || c!=colour) { word(&p,0xfa000000u,c); colour=c; }
  word(&p,0xe4000000u|(uint32_t)r->x1<<(14+gpu.sx)|(uint32_t)r->y1<<(2+gpu.sy),(uint32_t)r->x0<<(14+gpu.sx)|(uint32_t)r->y0<<(2+gpu.sy));
  word(&p,(uint32_t)(uint16_t)(r->s-(gpu.sx ? r->dsdx>>7 : 0))<<16|(uint16_t)(r->t-(gpu.sy ? r->dtdy>>7 : 0)),
       (uint32_t)(uint16_t)(r->dsdx>>gpu.sx)<<16|(uint16_t)(r->dtdy>>gpu.sy));
 }
 raw_close(p);
 gpu.material_ticks+=item_ticks()-began;
}
void b64_gpu_clear_depth(void)
{
 if(!gpu.in_frame)sys_error("gpu: depth clear outside a frame");
 flush();
 /* within the scissor as set (a split view's viewport: the whole screen's
  * scissor here let the rest of that view draw over its neighbours) */
 rdpq_clear_z(0xfffc);
 gpu.mode=-1;
}
__attribute__((noinline,cold)) void b64_gpu_viewport(int x0,int y0,int shift,int32_t horizon_q8)
{
 if(!gpu.in_frame || gpu.in_frame==3 || shift>1 || x0<0 || y0<0 || x0>=B64_WIDTH || y0>=B64_HEIGHT)
  sys_error("gpu: viewport %d %d %d",x0,y0,shift);
 flush();
 if(shift<0) { gpu.in_frame=1; gpu.horizon_q2=gpu.frame_horizon_q2; return; }
 gpu.in_frame=2; gpu.vp_shift=shift; gpu.vp_kx=x0+(160>>shift)-160;
 gpu.horizon_q2=b64_gpu_rows(y0*4+((horizon_q8>>6)>>shift));
}
#if B64_TILE_VIEWS
/* Render to texture: the target attached with the first 8 KiB of the
 * screen's depth buffer as its own (the RDP takes a Z image of the colour
 * image's width), cleared; at the end the screen again (rdpq_detach: a
 * SYNC_FULL, so the picture is in RDRAM before it is loaded as a texture)
 * and its depth cleared. */
__attribute__((noinline,cold)) void b64_gpu_target(uint16_t *pixels,int32_t horizon_q8)
{
 if(!gpu.in_frame || gpu.in_frame==2 || !pixels==(gpu.in_frame!=3) || ((uintptr_t)pixels&63u))
  sys_error("gpu: target %p in state %d",(void *)pixels,gpu.in_frame);
 flush();
 rdpq_sync_pipe();
 if(pixels) {
  surface_t colour=surface_make(pixels,FMT_RGBA16,B64_GPU_TARGET,B64_GPU_TARGET,2u*B64_GPU_TARGET);
  surface_t z=surface_make(display_get_zbuf()->buffer,FMT_RGBA16,B64_GPU_TARGET,B64_GPU_TARGET,2u*B64_GPU_TARGET);
  rdpq_attach(&colour,&z);
  rdpq_set_mode_standard();
  rdpq_clear(RGBA32(0,0,0,255)); rdpq_clear_z(0xfffc);
  gpu.in_frame=3; gpu.horizon_q2=(int32_t)(((int64_t)(horizon_q8>>6)*4)/15);
  gpu.scissor[0]=gpu.scissor[1]=0; gpu.scissor[2]=gpu.scissor[3]=B64_GPU_TARGET;
 } else {
  rdpq_detach();
  gpu.in_frame=1; gpu.horizon_q2=gpu.frame_horizon_q2;
  gpu.scissor[0]=gpu.scissor[1]=0; gpu.scissor[2]=B64_WIDTH; gpu.scissor[3]=B64_HEIGHT;
  rdpq_set_mode_standard();
  rdpq_clear_z(0xfffc);
 }
 gpu.mode=-1; gpu.texels=NULL; gpu.tile_word=0;
}
#endif
/* A few times a frame at most (the screen tints): out of the hot code. The
 * combiner gives PRIM's colour and alpha, the blender mixes them over the
 * frame buffer; the next material sets its own mode again. */
__attribute__((noinline,cold)) void b64_gpu_tint(const uint8_t rgba[4],int left,int top,int right,int bottom)
{
 if(!gpu.in_frame)sys_error("gpu: tint outside a frame");
 if(gpu.in_frame==3)sys_error("gpu: tint into a target");
 if(left<0 || top<0 || right>B64_WIDTH || bottom>B64_HEIGHT || left>=right || top>=bottom)
  sys_error("gpu: tint %d %d %d %d",left,top,right,bottom);
 if(!rgba[3])return;
 flush();
 rdpq_sync_pipe();
 scissor(0,0,B64_WIDTH,B64_HEIGHT);
 gpu.scissor[0]=gpu.scissor[1]=0; gpu.scissor[2]=B64_WIDTH; gpu.scissor[3]=B64_HEIGHT;
 rdpq_set_mode_standard();
 rdpq_mode_begin();
 rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
 rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
 rdpq_mode_dithering(DITHER_SQUARE_NONE);
 rdpq_mode_end();
 rdpq_set_prim_color(RGBA32(rgba[0],rgba[1],rgba[2],rgba[3]));
 rdpq_fill_rectangle(left<<gpu.sx,b64_gpu_rows(top),right<<gpu.sx,b64_gpu_rows(bottom));
 gpu.mode=-1; gpu.ramp=NULL;   /* PRIM no longer holds a ramp end */
 ++gpu.count.tints; gpu.count.command_bytes+=32u;
}
void b64_gpu_frame_end(b64_gpu_counts_t *out)
{
 if(!gpu.in_frame)sys_error("gpu: frame end without begin");
 if(gpu.in_frame==3)sys_error("gpu: frame end inside a target");
 flush();
 if(b64_gpu_batch_hook)b64_gpu_batch_hook(NULL,0,gpu.horizon_q2);
 gpu.count.poly_us=(uint32_t)TICKS_TO_US((uint64_t)gpu.poly_ticks);
 gpu.count.material_us=(uint32_t)TICKS_TO_US((uint64_t)gpu.material_ticks);
 gpu.poly_ticks=gpu.material_ticks=0;
 /* The Pak's buffers: the RDP's end shows this one (show_async); the next
  * frame or b64_gpu_finish waits for it, and done_us is the submission's
  * end. */
 if(b64_gpu_async) { shown=0; gpu.pending=1; rdpq_detach_cb(show_async,gpu.surface); rspq_flush(); }
 else rdpq_detach();
 gpu.count.submit_us=sys_time_us()-gpu.start;
 if(!b64_gpu_async)b64_gpu_rsp_wait();
 gpu.count.done_us=sys_time_us()-gpu.start;
 gpu.in_frame=0;
 if(!b64_gpu_async)sys_gpu_present(gpu.surface);
 if(out)*out=gpu.count;
}
/* 1 between b64_gpu_frame_begin and b64_gpu_frame_end (b64_gpu_finish: the
 * RDP done with the frame). */
int b64_gpu_in_frame(void) { return gpu.in_frame; }
