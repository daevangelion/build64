/* SPDX-License-Identifier: MIT */
/* Cutscene player (include/b64/snd.h eng_cut_*, docs/specs/sw-audio.md 7 and
 * 8.3): the pack's B64V section (id 39, tools/cook/n64_cuts.py), rows in
 * the game's animation order. A row's block holds the 256-colour palette
 * (big-endian RGBA5551), F + 1 offsets of the frames' streams from the
 * block's start, then the streams: RunSkipDump deltas, frame k drawn over
 * frame k - 1 (frame 0 over zeros).
 *
 * Time is the game's 1/120 s clock: 4 units per 30 Hz engine tick, from 0
 * at the start. Frame k is decoded, and cued, in the first tick whose clock
 * reaches t_k (frame 0 in eng_cut_start); every frame is decoded in order.
 * The block is read ahead through engine/io in pieces of up to 8 KiB into a
 * window of 128 KiB, or of what the arena leaves when that is less (the
 * stock 4 MiB table's smaller tile row, include/b64/pools-sw-stock.def),
 * as long as it holds the block's head and its largest frame's stream (one
 * read in flight); a frame due before its bytes are in is waited for at
 * once (counted `late`), so the schedule holds.
 *
 * Memory, from start to end: the tile cache's arena when the cache is
 * booted (a game's scenes; b64_tiles_borrow), else (a scene with no map,
 * whose tile row holds only the boot card) one allocation in the tile row,
 * kept for the next animation. Picture (8-bit), screen (320x240 RGBA5551),
 * palette, holds, offsets and the read window. */
#include <string.h>
#include "b64/snd.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/mem.h"
#include "b64/res.h"
#include "b64/gpu.h"
#include "b64/limits.h"
#include "engine/res/tileint.h"
#include "engine/cut/cut.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define ID_CUTS 39u
#define ROWS_MAX 16u
#define FRAMES_MAX 1024u
#define WINDOW (128u*1024u)
#define CHUNK 8192u
#define SCREEN_BYTES ((uint32_t)B64_WIDTH*B64_HEIGHT*2u)
#define PIC_MAX ((uint32_t)B64_WIDTH*B64_HEIGHT)
#define A16(n) (((n)+15u)&~15u)
/* The largest layout: picture, screen, palette, holds, offsets, window. */
#define MEMORY (PIC_MAX+SCREEN_BYTES+512u+A16(2u*FRAMES_MAX)+A16(4u*(FRAMES_MAX+1u))+WINDOW)
typedef struct {
 int on,borrowed,dirty;
 b64_file_t file;
 int32_t anim;
 uint32_t frames,width,height,scale,x0,y0,block,block_bytes,stream_end,window_bytes;
 uint8_t *pic,*window; uint16_t *screen,*pal,*hold; uint32_t *offs;
 /* Block offsets: window[0] holds byte `base`; bytes up to `fill` are in. */
 uint32_t base,fill;
 b64_io_req_t req; int inflight;
 uint32_t next,t_next,clock,total;
 uint32_t skip; void (*cue)(int32_t,void *); void *ctx;
 /* counters */
 uint32_t late,reads,read_bytes,presents,decode_us_max,convert_us_max,present_us_max;
} cut_t;
static cut_t C;
static uint8_t *own;
static uint8_t rows[A16(16u+16u*ROWS_MAX)] __attribute__((aligned(16)));
static uint32_t row_count,rows_read;
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8 | p[1]; }

/* A request served now: the queue ahead of it too, past the frame's read
 * budget (a short load); the mixer's reads keep being planned. */
static void wait_req(b64_io_req_t *r)
{
 while(r->state==B64_IO_QUEUED || r->state==B64_IO_ACTIVE) {
  if(b64_io_frame_bytes()>=B64_IO_FRAME)b64_io_frame();
  b64_io_pump(); b64_snd_pump();
 }
 if(r->state!=B64_IO_DONE)sys_error("cut: cart read failed rom=%lu",(unsigned long)r->offset);
}
static void submit(b64_io_req_t *r,void *dst,uint32_t rom,uint32_t bytes)
{
 int result;
 memset(r,0,sizeof(*r)); r->dst=dst; r->offset=rom; r->size=bytes;
 while((result=b64_io_submit(r))==B64_IO_SUBMIT_BUSY) {
  if(b64_io_frame_bytes()>=B64_IO_FRAME)b64_io_frame();
  b64_io_pump(); b64_snd_pump();
 }
 if(result)sys_error("cut: read rejected rom=%lu bytes=%lu",(unsigned long)rom,(unsigned long)bytes);
}
/* The section's header and rows, once: "B64V", version 2, rows A, 0; rows
 * of u16 width, height, period (1/120 s, 0 none), frames, u32 block offset,
 * u32 block bytes. */
static int read_rows(void)
{
 b64_io_req_t r; uint32_t n;
 if(rows_read)return row_count!=0;
 rows_read=1;
 if(!b64_pack_present() || !b64_pack_has(ID_CUTS))return 0;
 b64_pack_find(ID_CUTS,&C.file);
 if(C.file.size<16u)sys_error("cut: B64V header");
 n=C.file.size<sizeof(rows) ? A16(C.file.size) : (uint32_t)sizeof(rows);
 submit(&r,rows,b64_pack_rom(&C.file,0),n); wait_req(&r);
 if(memcmp(rows,"B64V",4) || b64_be32(rows+4)!=2u || b64_be32(rows+12) || !b64_be32(rows+8) ||
    b64_be32(rows+8)>ROWS_MAX || 16u+16u*b64_be32(rows+8)>C.file.size)
  sys_error("cut: B64V header");
 row_count=b64_be32(rows+8);
 return 1;
}
static const uint8_t *row_of(int32_t anim)
{
 if(!read_rows() || anim<0 || (uint32_t)anim>=row_count)return NULL;
 return rows+16u+16u*(uint32_t)anim;
}
int32_t eng_cut_frames(int32_t anim)
{
 const uint8_t *r=row_of(anim);
 return r ? (int32_t)be16(r+6) : -1;
}
int32_t eng_cut_period(int32_t anim)
{
 const uint8_t *r=row_of(anim);
 return r ? (int32_t)be16(r+4) : -1;
}

/* ---- the read window ---- */
static void poll(void)
{
 if(!C.inflight || C.req.state==B64_IO_QUEUED || C.req.state==B64_IO_ACTIVE)return;
 if(C.req.state!=B64_IO_DONE)sys_error("cut: cart read failed rom=%lu",(unsigned long)C.req.offset);
 C.fill+=C.req.size; C.inflight=0;
}
/* The next piece of the block after `fill`, when there is room: bytes
 * before the next frame's stream are given back first (the window moves on
 * by a multiple of 16). */
static void read_ahead(void)
{
 uint32_t room,n;
 if(C.inflight || C.fill>=C.stream_end)return;
 room=C.window_bytes-(C.fill-C.base);
 if(room<CHUNK) {
  uint32_t head=C.next<C.frames ? C.offs[C.next] : C.stream_end,shift=(head-C.base)&~15u;
  if(shift) { memmove(C.window,C.window+shift,C.fill-C.base-shift); C.base+=shift; room+=shift; }
 }
 n=C.stream_end-C.fill;
 if(n>CHUNK)n=CHUNK;
 if(n>room)n=room&~15u;
 if(!n)return;
 submit(&C.req,C.window+(C.fill-C.base),b64_pack_rom(&C.file,C.block+C.fill),n);
 C.inflight=1; ++C.reads; C.read_bytes+=n;
}

/* ---- RunSkipDump (src-anm): 0 c v run; 1..127 dump; 0x81..0xFF short
 * skip; 0x80 then a little-endian word: 0 stop, < 0x8000 skip, 0xC000|n
 * run of n, 0x8000|n dump of n. Bounds checked: a stream that draws past
 * the picture or ends without its stop code is fatal. ---- */
static void run_skip_dump(const uint8_t *s,uint32_t n,uint8_t *pic,uint32_t size,uint32_t frame)
{
 uint32_t i=0,d=0;
 for(;;) {
  uint32_t op,w,c;
  if(i>=n)break;
  op=s[i++];
  if(!op) {
   if(n-i<2u || s[i]>size-d)break;
   memset(pic+d,s[i+1],s[i]); d+=s[i]; i+=2;
  } else if(op<0x80u) {
   if(op>n-i || op>size-d)break;
   memcpy(pic+d,s+i,op); i+=op; d+=op;
  } else if(op>0x80u) {
   if((op&0x7fu)>size-d)break;
   d+=op&0x7fu;
  } else {
   if(n-i<2u)break;
   w=s[i]|(uint32_t)s[i+1]<<8; i+=2;
   if(!w)return;
   c=w&0x3fffu;
   if(w<0x8000u) { if(w>size-d)break; d+=w; }
   else if(w&0x4000u) { if(i>=n || c>size-d)break; memset(pic+d,s[i],c); d+=c; ++i; }
   else { if(c>n-i || c>size-d)break; memcpy(pic+d,s+i,c); i+=c; d+=c; }
  }
 }
 sys_error("cut: animation %ld frame %lu stream",(long)C.anim,(unsigned long)frame);
}
/* Frame `next` at its time: its stream waited for if it is not in yet. */
static void decode_next(void)
{
 uint32_t k=C.next,end=C.offs[k+1u],t;
 if(C.fill<end) {
  /* Frame 0 is read at the start (a short load); any later frame is late. */
  if(k)++C.late;
  do { read_ahead(); if(!C.inflight)sys_error("cut: window"); wait_req(&C.req); poll(); } while(C.fill<end);
 }
 t=sys_profile_ticks();
 run_skip_dump(C.window+(C.offs[k]-C.base),end-C.offs[k],C.pic,C.width*C.height,k);
 t=sys_profile_us(sys_profile_ticks()-t);
 if(t>C.decode_us_max)C.decode_us_max=t;
 C.t_next+=C.hold[k]; ++C.next; C.dirty=1;
 if(C.cue)C.cue((int32_t)k,C.ctx);
}
static void decode_due(void)
{
 while(C.on && C.next<C.frames && C.t_next<=C.clock)decode_next();
}
static void end(int skipped)
{
 if(C.inflight) { wait_req(&C.req); poll(); }
 log_printf("cut: end anim=%ld frames=%lu/%lu clock=%lu total=%lu skipped=%d late=%lu reads=%lu bytes=%lu "
  "presents=%lu decode_us_max=%lu convert_us_max=%lu present_us_max=%lu\n",(long)C.anim,(unsigned long)C.next,
  (unsigned long)C.frames,
  (unsigned long)C.clock,(unsigned long)C.total,skipped,(unsigned long)C.late,(unsigned long)C.reads,
  (unsigned long)C.read_bytes,(unsigned long)C.presents,(unsigned long)C.decode_us_max,(unsigned long)C.convert_us_max,
  (unsigned long)C.present_us_max);
 /* Black after the end. */
 memset(C.screen,0,SCREEN_BYTES); sys_present(C.screen);
 if(C.borrowed)b64_tiles_return();
 C.on=0; C.borrowed=0;
}

int32_t eng_cut_start(int32_t anim,const uint16_t *hold,uint32_t skip,const uint8_t *ramp,
                      void (*cue)(int32_t frame,void *ctx),void *ctx)
{
 const uint8_t *r=row_of(anim); uint8_t *p; uint32_t head,fixed,i,bytes,w,h,f,frame_max;
 if(!r)return -1;
 if(C.on)sys_error("cut: animation %ld started while %ld plays",(long)anim,(long)C.anim);
 if(b64_gpu_in_frame())sys_error("cut: start inside a frame");
 w=be16(r); h=be16(r+2); f=be16(r+6);
 if(!w || !h || w>B64_WIDTH || h>B64_HEIGHT || !f || f>FRAMES_MAX || (b64_be32(r+8)&15u) ||
    b64_be32(r+8)>C.file.size || b64_be32(r+12)>C.file.size-b64_be32(r+8) || (b64_be32(r+12)&15u))
  sys_error("cut: animation %ld row",(long)anim);
 /* Everything but the read window; the window takes the rest, up to
  * WINDOW. */
 fixed=A16(w*h)+SCREEN_BYTES+512u+A16(2u*f)+A16(4u*(f+1u));
 head=512u+4u*(f+1u);
 if(tiles_state()->booted) {
  p=b64_tiles_borrow(&bytes); C.borrowed=1;
 } else {
  if(!own)own=b64_mem_alloc(B64_MEM_tiles,MEMORY);
  p=own; bytes=MEMORY;
 }
 C.window_bytes=bytes<fixed ? 0u : bytes-fixed<WINDOW ? (bytes-fixed)&~15u : WINDOW;
 if(C.window_bytes<A16(head))
  sys_error("cut: arena %lu bytes, %lu needed",(unsigned long)bytes,(unsigned long)(fixed+A16(head)));
 C.anim=anim; C.frames=f; C.width=w; C.height=h;
 C.scale=2u*w<=B64_WIDTH && 2u*h<=B64_HEIGHT ? 2u : 1u;
 C.x0=(B64_WIDTH-w*C.scale)/2u; C.y0=(B64_HEIGHT-h*C.scale)/2u;
 C.block=b64_be32(r+8); C.block_bytes=b64_be32(r+12);
 C.screen=(uint16_t *)(void *)p; p+=SCREEN_BYTES;
 C.window=p; p+=C.window_bytes;
 C.pic=p; p+=A16(w*h);
 C.pal=(uint16_t *)(void *)p; p+=512u;
 C.hold=(uint16_t *)(void *)p; p+=A16(2u*f);
 C.offs=(uint32_t *)(void *)p;
 /* The palette and the offsets, read now into the window: the streams
  * after them stay there. */
 if(A16(head)>C.block_bytes)sys_error("cut: animation %ld block",(long)anim);
 C.base=0; C.fill=0; C.inflight=0;
 submit(&C.req,C.window,b64_pack_rom(&C.file,C.block),A16(head)); wait_req(&C.req);
 C.fill=A16(head);
 for(i=0;i<256u;++i) {
  uint32_t c=be16(C.window+2u*i);
  if(ramp)c=(uint32_t)(ramp[c>>11&31u]&31u)<<11 | (uint32_t)(ramp[c>>6&31u]&31u)<<6 | (uint32_t)(ramp[c>>1&31u]&31u)<<1 | (c&1u);
  C.pal[i]=(uint16_t)c;
 }
 C.total=0; frame_max=0;
 for(i=0;i<=f;++i) {
  C.offs[i]=b64_be32(C.window+512u+4u*i);
  if(i ? C.offs[i]<C.offs[i-1u]+3u || C.offs[i]-C.offs[i-1u]>WINDOW-16u : C.offs[0]!=head)
   sys_error("cut: animation %ld frame offsets",(long)anim);
  if(i && C.offs[i]-C.offs[i-1u]>frame_max)frame_max=C.offs[i]-C.offs[i-1u];
 }
 if(C.offs[f]>C.block_bytes)sys_error("cut: animation %ld frame offsets",(long)anim);
 /* A frame's stream is read whole into the window (16 bytes for the
  * window's 16-byte steps). */
 if(frame_max>C.window_bytes-16u)
  sys_error("cut: arena %lu bytes, %lu needed",(unsigned long)bytes,(unsigned long)(fixed+A16(frame_max)+16u));
 for(i=0;i<f;++i) { C.hold[i]=hold[i]; C.total+=hold[i]; }
 C.stream_end=A16(C.offs[f]);
 C.skip=skip; C.cue=cue; C.ctx=ctx;
 C.next=0; C.t_next=0; C.clock=0; C.dirty=0;
 C.late=C.reads=C.read_bytes=C.presents=C.decode_us_max=C.convert_us_max=C.present_us_max=0;
 memset(C.pic,0,w*h); memset(C.screen,0,SCREEN_BYTES);
 C.on=1;
 log_printf("cut: start anim=%ld frames=%lu size=%lux%lu scale=%lu total=%lu block=%lu skip=%04lx memory=%s window=%lu\n",
  (long)anim,(unsigned long)f,(unsigned long)w,(unsigned long)h,(unsigned long)C.scale,(unsigned long)C.total,
  (unsigned long)C.block_bytes,(unsigned long)skip,C.borrowed ? "tiles-arena" : "tile-row",
  (unsigned long)C.window_bytes);
 decode_due();
 read_ahead();
 return 0;
}
int32_t eng_cut_tick(uint32_t pressed)
{
 if(!C.on)return 0;
 if(pressed&C.skip) { end(1); return 0; }
 C.clock+=4u;
 poll();
 decode_due();
 if(C.clock>=C.total) { end(0); return 0; }
 poll(); read_ahead();
 return 1;
}
void eng_cut_stop(void) { if(C.on)end(1); }
/* Two screen pixels in one store: the first at the lower address. */
static inline uint32_t pair(uint16_t first,uint16_t second)
{
#if __BYTE_ORDER__==__ORDER_BIG_ENDIAN__
 return (uint32_t)first<<16 | second;
#else
 return (uint32_t)second<<16 | first;
#endif
}
void eng_cut_present(void)
{
 uint32_t y,x,t,u,width=C.width,scale=C.scale;
 const uint16_t *pal=C.pal;
 if(!C.on || !C.dirty)return;
 t=sys_profile_ticks();
 /* Locals: the stores below may alias the state as far as the compiler
  * knows, which would reload it for every pixel. */
 for(y=0;y<C.height;++y) {
  const uint8_t *s=C.pic+y*width; uint16_t *d=C.screen+(C.y0+y*scale)*B64_WIDTH+C.x0;
  if(((uintptr_t)d&3u))for(x=0;x<width*scale;++x)d[x]=pal[s[x/scale]];
  else if(scale==1u) {
   uint32_t *w=(uint32_t *)(void *)d;
   for(x=0;x+1u<width;x+=2u)w[x>>1]=pair(pal[s[x]],pal[s[x+1u]]);
   if(x<width)d[x]=pal[s[x]];
  } else {
   uint32_t *w=(uint32_t *)(void *)d;
   for(x=0;x<width;++x) { uint16_t c=pal[s[x]]; w[x]=pair(c,c); }
  }
  if(scale==2u)memcpy(d+B64_WIDTH,d,4u*width);
 }
 u=sys_profile_ticks();
 sys_present(C.screen);
 t=sys_profile_us(u-t); u=sys_profile_us(sys_profile_ticks()-u);
 if(t>C.convert_us_max)C.convert_us_max=t;
 if(u>C.present_us_max)C.present_us_max=u;
 ++C.presents; C.dirty=0;
}
/* The picture and its palette (big-endian words) define the screen: the
 * same bytes on host and cart. */
uint32_t b64_cut_test_crc(void)
{
 uint8_t p[512]; uint32_t i;
 if(!C.on)return 0;
 for(i=0;i<256u;++i) { p[2u*i]=(uint8_t)(C.pal[i]>>8); p[2u*i+1u]=(uint8_t)C.pal[i]; }
 return b64_crc32(b64_crc32(0,C.pic,C.width*C.height),p,512u);
}
uint32_t b64_cut_test_clock(void) { return C.clock; }
