/* SPDX-License-Identifier: MIT */
/* The 2D layer (eng_rotatesprite; docs/specs/blood-view.md 5.1 and 5.6):
 * a tile on Blood's 320x200 virtual screen, mapped to the 320x240 screen by
 * its layer and drawn over the finished 3D view in call order
 * (docs/design/render.md 6.3).
 *
 * On the Expansion Pak's 640x400 screen (architecture D27) the layer draws
 * on a 320x200 grid instead (b64_gpu_rows2d), each grid pixel 2x2 screen
 * pixels: every layer maps the virtual screen 1:1 (no 1.2 rows, no
 * HUD_BOTTOM or HUD_CENTRE move), as Blood drew it; the engine's own
 * 320x240 layout (B64_DRAW2D_PLACED) has its anchors' rows scaled by 5/6
 * to whole grid rows, its pictures still one grid pixel a texel.
 *
 * Unrotated pictures of CI4 and CI8 tiles (all but a few of a frame's) are
 * texture rectangles: each piece's rectangle is clipped here and kept in a
 * batch; the batch is drawn sorted by overlap layer (a picture comes after
 * every earlier one it overlaps), mode and material, so equal tiles share
 * one texture load and the order of overlapping pictures stays the call
 * order. The batch is drawn before any other picture, when it is full and
 * when the layer closes. Anything else (rotated, ramp formats, steps past
 * the RDP's range) is a quad per piece through the 3D back end at a
 * constant depth with no depth test, so the projection lands it on the
 * wanted pixels: column = 160 + 160 side / D, row = horizon - 153.6 up / D.
 * (In the engine's 320x240 pixels: a grid row of the 200-row grid is 1.2
 * of them.) Integer arithmetic only. */
#include <string.h>
#include "b64/eng.h"
#include "b64/build.h"
#include "b64/render.h"
#include "b64/tiles.h"
#include "b64/gpu.h"
#include "b64/limits.h"
#include "b64/ui.h"
#include "engine/core/sys.h"
#include "engine/render/rintern.h"
#define DEPTH_Q4 40960   /* 2,560 map units: side 256 per column, up 266.67 per row */
#define BATCH 255u       /* entries a batch holds: indices and layers fit a byte */
#define AHEAD 4u         /* multi-piece tiles a frame notes for prefetching */
#define MODE_FLAGS (B64_GPU_CUTOUT|B64_GPU_BLEND33|B64_GPU_BLEND66|B64_GPU_RECT_MASK)
/* A rectangle of the batch with its material. */
typedef struct {
 b64_gpu_rect_t r;
 const uint8_t *texels,*tlut;
 uint16_t width,rows;
 uint8_t format,flags,mat;
} entry_t;
/* A material's key: texels, palette, mode flags. */
typedef struct { const uint8_t *texels,*tlut; uint8_t flags; } matkey_t;
#define MATS_HASH 256u
/* What a picture number and lookup palette give within one frame and base
 * palette: the animated tile, its size and anchor, the cooked tile, and the
 * texels and palette of a one-piece tile once read (what b64_tile_use_now
 * returns again for the rest of the frame: a piece drawn this frame is
 * neither evicted nor its palette slot reused). HUD text draws a few glyphs
 * many times a frame, and every view draws the same status pictures. */
typedef struct {
 int32_t raw, pic;
 uint16_t pal; uint8_t base, state;   /* state: 0 empty, 1 drawable, 2 nothing to draw */
 int16_t w, h, xofs, yofs;
 b64_tile_t tile;
 const uint8_t *texels, *tlut;
} pmemo_t;
#define PMEMO 64u
#define PMEMO_PROBES 8u
static struct {
 int open, held; int32_t horizon_q8, clock; uint8_t base;
 /* The grid's rows (b64_gpu_rows2d: 240, or 200 on the 640x400 screen)
  * and the engine's 320x240 rows in 5 of its rows (ek: 5, or 6); the
  * view's viewport on the grid (b64_draw2d_view; the whole screen after
  * begin) and its extra rows past the virtual screen's 1.2 scale:
  * HUD_BOTTOM moves down by `low`, HUD_CENTRE by half of it (0 on the
  * 200-row grid). */
 int32_t rows, ek, vx, vy, vw, vh, low;
 /* SCREEN EDGE: per HUD layer (top, bottom, centre) the rows, on its
  * virtual screen, of the pictures at least half the view wide drawn so
  * far in this view (a status bar: what lies on it does not move across;
  * y1 < y0: none) */
 int16_t bar_y0[3], bar_y1[3];
 /* in the render items' scratch */
 entry_t *e; uint32_t *key; b64_gpu_rect_t *out; matkey_t *mk; uint8_t *mh; pmemo_t *pm;
 /* each entry's rectangle and overlap layer packed for the overlap scan,
  * which starts at the view's first entry (views never overlap) */
 struct box { int16_t x0, y0, x1, y1; } *box; uint8_t *layer;
 unsigned n,mats,ahead,view0;
 int32_t next[AHEAD];
 pmemo_t spare;   /* a picture the memo has no room for */
} d2;
/* A new batch: no entries, no materials. */
static void batch_reset(void)
{
 d2.n=d2.mats=d2.view0=0;
 memset(d2.mh,0,MATS_HASH);
}
/* A new frame or base palette set: the memo forgotten. */
static void memo_reset(void)
{
 memset(d2.pm,0,PMEMO*sizeof(*d2.pm));
}
/* The batch's arrays in the render items' scratch. */
static void carve(void)
{
 uint32_t bytes; uint8_t *p=r_items_scratch(&bytes);
 if(bytes<BATCH*(sizeof(entry_t)+sizeof(uint32_t)+sizeof(b64_gpu_rect_t)+sizeof(matkey_t)+sizeof(*d2.box)+1u)+
    MATS_HASH+PMEMO*sizeof(pmemo_t)+8u)
  sys_error("draw2d: scratch of %lu bytes",(unsigned long)bytes);
 d2.e=(entry_t *)(void *)p; d2.key=(uint32_t *)(void *)(d2.e+BATCH); d2.out=(b64_gpu_rect_t *)(void *)(d2.key+BATCH);
 d2.mk=(matkey_t *)(void *)(d2.out+BATCH); d2.box=(struct box *)(void *)(d2.mk+BATCH);
 d2.pm=(pmemo_t *)(void *)(((uintptr_t)(d2.box+BATCH)+7u)&~(uintptr_t)7u);
 d2.mh=(uint8_t *)(d2.pm+PMEMO); d2.layer=d2.mh+MATS_HASH;
}
static void bars_reset(void)
{
 unsigned k;
 for(k=0;k<3u;++k) { d2.bar_y0[k]=1; d2.bar_y1[k]=0; }
}
void b64_draw2d_begin(int32_t horizon_q8,int32_t clock)
{
 if(d2.open)sys_error("draw2d: begin twice");
 d2.open=1; d2.horizon_q8=horizon_q8; d2.clock=clock;
 if(!d2.held) { carve(); batch_reset(); memo_reset(); d2.ahead=0; d2.base=0; }
 d2.view0=d2.n;
 d2.rows=b64_gpu_rows2d();
 d2.ek=1200/d2.rows;
 d2.vx=d2.vy=0; d2.vw=B64_WIDTH; d2.vh=d2.rows; d2.low=d2.rows-200;
 bars_reset();
}
void b64_draw2d_view(uint32_t count,uint32_t index)
{
 if(!d2.open)sys_error("draw2d: view outside the layer");
 d2.view0=d2.n;
 bars_reset();
 if(count<=1u) { d2.vx=d2.vy=0; d2.vw=B64_WIDTH; d2.vh=d2.rows; d2.low=d2.rows-200; return; }
 b64_render_viewport(count,index,&d2.vx,&d2.vy,&d2.vw,&d2.vh);
 /* on the 200-row grid its rows by 5/6 (120 rows: 100) */
 d2.vy=d2.vy*5/d2.ek; d2.vh=d2.vh*5/d2.ek;
 /* a split view's virtual screen: its width, 100 rows (120 at 1.2) */
 d2.low=d2.vh-100;
}
/* Draw the batch: keys layer, mode, material, call index; insertion sort
 * (a frame holds tens of entries); one back-end call per run of a material. */
static void flush(void)
{
 unsigned i,k,n=d2.n;
 if(!n)return;
 b64_gpu_scissor(0,0,B64_WIDTH,B64_HEIGHT);
 for(i=0;i<n;++i) {
  uint32_t key=(uint32_t)d2.layer[i]<<24|(uint32_t)(d2.e[i].flags&MODE_FLAGS)<<16|(uint32_t)d2.e[i].mat<<8|i; unsigned j=i;
  while(j && d2.key[j-1u]>key) { d2.key[j]=d2.key[j-1u]; --j; }
  d2.key[j]=key;
 }
 for(k=0;k<n;) {
  const entry_t *a=&d2.e[d2.key[k]&255u]; b64_gpu_material_t m; unsigned c=0;
  while(k<n && d2.e[d2.key[k]&255u].mat==a->mat)d2.out[c++]=d2.e[d2.key[k++]&255u].r;
  memset(&m,0,sizeof(m));
  m.texels=a->texels; m.tlut=a->tlut; m.width=a->width; m.rows=a->rows; m.format=a->format; m.flags=a->flags;
  b64_gpu_rects(&m,d2.out,c);
 }
 batch_reset();
}
/* The tiles after each noted multi-piece picture (the next frames of its
 * animation: a weapon's) are requested for the coming frames, after the
 * layer's own reads. */
static void prefetch(void)
{
 unsigned i,k;
 for(i=0;i<d2.ahead;++i)for(k=1;k<=2;++k) {
  int32_t t=d2.next[i]+(int32_t)k; b64_tile_t tile;
  if(t<numtiles && b64_tile_info(t,B64_TILE_2D,&tile))b64_tile_prefetch(t,tile.version);
 }
}
void b64_draw2d_end(void)
{
 if(!d2.open)sys_error("draw2d: end without begin");
 d2.open=0;
 if(d2.held)return;
 flush();
 prefetch();
}
void b64_draw2d_flush(void) { flush(); }
uint8_t b64_draw2d_edge_x,b64_draw2d_edge_y;
/* SCREEN EDGE X and Y (render.md 6.3): edge_x/60 of the 320 columns off
 * the left and the right, at least B64_DRAW2D_MIN_X (the VI shows nothing
 * in the first and last few dots of a line), edge_y/60 of the 240 rows off
 * the top and the bottom; toward the screen's outer edges only. */
void b64_draw2d_inset(int32_t out[4])
{
 int32_t x=B64_WIDTH*b64_draw2d_edge_x/60,y=B64_HEIGHT*b64_draw2d_edge_y/60;
 if(x<B64_DRAW2D_MIN_X)x=B64_DRAW2D_MIN_X;
 out[0]=d2.vx ? 0 : x; out[1]=d2.vy ? 0 : y;
 out[2]=d2.vx+d2.vw<B64_WIDTH ? 0 : x; out[3]=d2.vy+d2.vh<d2.rows ? 0 : y;
}
int32_t b64_draw2d_left(void) { return d2.vx; }
/* The inset for the games' HUD pictures (the top, bottom and centred
 * layers; the view layer: weapon, flames, full-screen pictures, stays):
 * across by where the picture's centre lies, cx (16.16 from the view's
 * left), in the view's width: its left quarter moves right by the left
 * inset, its right quarter left by the right inset, so the corner groups
 * move whole; not across when it lies on a bar of its layer (wide, rows
 * y0..y1 of the layer's virtual screen; Shadow Warrior's status bar and
 * what it prints on it move together); down by the layer's anchor, the
 * top layer by the top inset, the bottom layer up by the bottom inset (by
 * 5/6 of it on the 200-row grid), the centred layer not. In grid pixels
 * into d[0], d[1]. */
static void game_inset(int32_t layer,int32_t cx,int32_t w,int32_t y0,int32_t y1,int32_t d[2])
{
 int32_t e[4],q=d2.vw<<14,k=layer-ENG_2D_HUD_TOP,ym=(y0+y1)/2;
 b64_draw2d_inset(e);
 if(2*w>=d2.vw) {
  if(d2.bar_y1[k]<d2.bar_y0[k]) { d2.bar_y0[k]=(int16_t)y0; d2.bar_y1[k]=(int16_t)y1; }
  else { if(y0<d2.bar_y0[k])d2.bar_y0[k]=(int16_t)y0; if(y1>d2.bar_y1[k])d2.bar_y1[k]=(int16_t)y1; }
 }
 d[0]=ym>=d2.bar_y0[k] && ym<=d2.bar_y1[k] ? 0 : cx<q ? e[0] : cx>3*q ? -e[2] : 0;
 d[1]=layer==ENG_2D_HUD_TOP ? e[1] : layer==ENG_2D_HUD_BOTTOM ? -e[3] : 0;
 d[1]=d[1]*5/d2.ek;
}
void r_draw2d_hold(int on)
{
 if(d2.open || !on==!d2.held)sys_error("draw2d: hold %d",on);
 if(on) { d2.held=1; carve(); batch_reset(); memo_reset(); d2.ahead=0; d2.base=0; return; }
 d2.held=0;
 flush();
 prefetch();
}
void r_draw2d_palette(unsigned palette)
{
 d2.base=(uint8_t)palette;
}
/* Virtual y (16.16, 320x200; a split view's 100 rows) to grid y (16.16)
 * by layer (5.6), from the viewport's top: on the 200-row grid 1:1. */
static int64_t screen_y(int32_t layer,int64_t y)
{
 int64_t top=(int64_t)d2.vy<<16;
 switch(layer) {
 case ENG_2D_VIEW: return top+y*(11-d2.ek)/5;
 case ENG_2D_HUD_BOTTOM: return top+y+((int64_t)d2.low<<16);
 case ENG_2D_HUD_CENTRE: return top+y+((int64_t)(d2.low/2)<<16);
 default: return top+y;
 }
}
static int32_t clamp(int32_t v,int32_t lo,int32_t hi) { return v<lo ? lo : v>hi ? hi : v; }
/* The first pixel whose centre is at or past a 16.16 screen edge. */
static int32_t pixel_of(int64_t edge) { return (int32_t)((edge+32767)>>16); }
/* A grid point (16.16 pixels) as a back-end vertex at depth D (the
 * projection's rows are the engine's 320x240: 1.2 of a 200-row grid's). */
static void vertex(b64_gpu_vertex_t *v,int32_t x,int32_t y,int32_t s,int32_t t,const uint8_t *rgb)
{
 v->side=(int32_t)(((int64_t)x-((int64_t)(B64_WIDTH/2)<<16))/256);
 v->up=(int32_t)((((int64_t)d2.horizon_q8<<8)-(int64_t)y*d2.ek/5)*25/6144);
 v->depth=DEPTH_Q4; v->s=(int16_t)s; v->t=(int16_t)t;
 memcpy(&v->r,rgb,4);   /* R, G, B, 255 */
}
typedef struct {
 int32_t layer,sx,sy,zoom,picnum,w,h,ax,ay,pal;
 int yflip;
 int32_t clip[4];       /* left, top, right, bottom: screen pixels */
 const uint8_t *rgb;
 uint8_t flags;
 const b64_tile_t *tile;
 pmemo_t *memo;         /* its memo entry (a one-piece tile's piece is kept there) */
} pic_t;
/* A piece's rectangle into the batch: its layer is one past the highest of
 * the earlier entries of its view it overlaps; its material, the one with
 * the same texels, palette and mode (an open hash of the batch's). */
static void append(const pic_t *p,const b64_tile_piece_t *got,const b64_gpu_rect_t *r,int32_t rows)
{
 entry_t *e; unsigned i,layer=0,mat,h; struct box *b;
 if(d2.n==BATCH)flush();
 for(i=d2.view0;i<d2.n;++i) {
  const struct box *o=&d2.box[i];
  if(o->x0<r->x1 && r->x0<o->x1 && o->y0<r->y1 && r->y0<o->y1 && d2.layer[i]>=layer)layer=d2.layer[i]+1u;
 }
 h=(((uint32_t)(uintptr_t)got->texels^(uint32_t)(uintptr_t)got->tlut*7u^p->flags)*0x9e3779b1u)>>24;
 for(;;h=(h+1u)&(MATS_HASH-1u)) {
  const matkey_t *k;
  if(!d2.mh[h]) {
   mat=d2.mats++; d2.mh[h]=(uint8_t)(mat+1u);
   d2.mk[mat].texels=got->texels; d2.mk[mat].tlut=got->tlut; d2.mk[mat].flags=p->flags;
   break;
  }
  mat=d2.mh[h]-1u; k=&d2.mk[mat];
  if(k->texels==got->texels && k->tlut==got->tlut && k->flags==p->flags)break;
 }
 e=&d2.e[d2.n];
 e->r=*r;
 e->texels=got->texels; e->tlut=got->tlut; e->width=p->tile->width; e->rows=(uint16_t)rows;
 e->format=p->tile->format; e->flags=p->flags;
 b=&d2.box[d2.n]; b->x0=r->x0; b->y0=r->y0; b->x1=r->x1; b->y1=r->y1; d2.layer[d2.n]=(uint8_t)layer;
 e->mat=(uint8_t)mat;
 ++d2.n;
}
/* The fast path: 0 when the picture needs the general one (nothing read
 * or drawn then). Columns and rows are the pixels whose centres the
 * picture covers; s and t are taken at those centres. A step (texels per
 * pixel) is exact here to 2^-20 and kept by the RDP to 2^-10, the start to
 * 2^-5. With an exact step the start rounded down picks every texel the
 * exact coordinates pick. Otherwise (scaled axes, the view layer's rows)
 * the start is the first 2^-5 at which the RDP's coordinate falls in the
 * exact one's texel at each of the n pixels (the intersection of the n
 * intervals); should there be none, the start that halves the drift. */
static int32_t start_of(int64_t at20,int64_t step20,int64_t step10,int32_t n)
{
 int64_t step=step10<<10,lo=INT64_MIN,hi=INT64_MAX,e=at20,off=0,s5; int32_t k;
 if(step==step20)return (int32_t)(at20>>15);
 for(k=0;k<n;++k,e+=step20,off+=step) {
  int64_t texel=e>>20<<20;
  if(texel-off>lo)lo=texel-off;
  if(texel+(1<<20)-off<hi)hi=texel+(1<<20)-off;
 }
 s5=(lo+32767)>>15;
 if(s5<<15<hi)return (int32_t)s5;
 return (int32_t)((at20+(step20-step)*(n-1)/2+(1<<14))>>15);
}
static int rects(const pic_t *p,int32_t dy)
{
 const b64_tile_t *tile=p->tile;
 int64_t x0=(int64_t)p->sx-(int64_t)p->ax*p->zoom,x1=x0+(int64_t)p->w*p->zoom;
 int64_t ds20,dt20,ds10,dt10;
 int32_t xa,xb,s; unsigned piece;
 if(tile->format!=B64_GPU_CI8 && tile->format!=B64_GPU_CI4)return 0;
 if(x0< -((int64_t)4096<<16) || x1>((int64_t)4096<<16))return 0;
 ds20=tile->width==p->w && p->zoom==65536 ? 1<<20 : ((int64_t)tile->width<<36)/((int64_t)p->w*p->zoom);
 dt20=tile->height==p->h && p->zoom==65536 ? 1<<20 : ((int64_t)tile->height<<36)/((int64_t)p->h*p->zoom);
 if(p->layer==ENG_2D_VIEW)dt20=dt20*5/(11-d2.ek);
 ds10=(ds20+512)>>10; dt10=(dt20+512)>>10;
 if(ds10>32767 || dt10>32767)return 0;
 xa=pixel_of(x0); xb=pixel_of(x1);
 if(xa<p->clip[0])xa=p->clip[0];
 if(xb>p->clip[2])xb=p->clip[2];
 s=xa<xb ? start_of((((int64_t)xa<<16)+32768-x0)*ds20>>16,ds20,ds10,xb-xa) : 0;
 if(s>32767 || s< -32768)return 0;
 for(piece=0;piece<tile->pieces;++piece) {
  b64_tile_piece_t got; b64_gpu_rect_t r; int32_t c0=(int32_t)(piece*tile->rows),c1=c0+tile->rows,ya,yb,t;
  int64_t edge[2],top,bottom; unsigned k;
  if(c1>tile->height)c1=tile->height;
  /* No stand-in here: a piece the frame can still read is read now
   * (weapon frames on their first frame, docs/design/tile-cache.md 3). */
  if(p->memo->texels) { got.texels=p->memo->texels; got.tlut=p->memo->tlut; }
  else {
   if(!b64_tile_use_now(p->picnum,tile->version,piece,(unsigned)p->pal&255u,&got))continue;
   if(tile->pieces==1u) { p->memo->texels=got.texels; p->memo->tlut=got.tlut; }
  }
  for(k=0;k<2;++k) {
   /* Source rows of the piece (16.16), as drawn: a y-flip mirrors them. */
   int64_t row=tile->height==p->h ? (int64_t)(k ? c1 : c0)<<16 : ((int64_t)(k ? c1 : c0)*p->h<<16)/tile->height;
   int64_t gy=p->yflip ? ((int64_t)p->h<<16)-row : row;
   edge[k]=screen_y(p->layer,(int64_t)p->sy+((gy-((int64_t)p->ay<<16))*p->zoom>>16))+dy;
  }
  top=p->yflip ? edge[1] : edge[0]; bottom=p->yflip ? edge[0] : edge[1];
  ya=pixel_of(top); yb=pixel_of(bottom);
  if(ya<p->clip[1])ya=p->clip[1];
  if(yb>p->clip[3])yb=p->clip[3];
  if(xa>=xb || ya>=yb)continue;
  t=p->yflip ? start_of(((int64_t)(c1-c0)<<20)-((((int64_t)ya<<16)+32768-top)*dt20>>16),-dt20,-dt10,yb-ya)
             : start_of((((int64_t)ya<<16)+32768-top)*dt20>>16,dt20,dt10,yb-ya);
  r.x0=(int16_t)xa; r.x1=(int16_t)xb; r.y0=(int16_t)ya; r.y1=(int16_t)yb;
  r.s=(int16_t)s; r.t=(int16_t)t; r.dsdx=(int16_t)ds10; r.dtdy=(int16_t)(p->yflip ? -dt10 : dt10);
  r.r=p->rgb[0]; r.g=p->rgb[1]; r.b=p->rgb[2]; r.a=255;
  append(p,&got,&r,c1-c0);
 }
 return 1;
}
/* Only the tagged, unrotated CI sprites use these presentations. Scale
 * around the normal image's centre, even for a corner or offset anchor.
 * The outline uses the same mask displaced by one 2D grid pixel; each
 * stamp is clipped by rects() before it can touch its neighbour's view. */
__attribute__((noinline,cold)) static int crosshair_rects(pic_t *p)
{
 /* Cold colours: the MIPS small-data section is pinned for hot state.
  * Eight bytes there can push the following BSS past its 8 KiB boundary. */
 static const uint8_t ink[8] __attribute__((section(".rodata.crosshair")))={0,0,0,255,255,255,255,255};
 unsigned style=b64_ui.options.crosshair, size=b64_ui.options.crosshair_size;
 int32_t x,y,sx,delta;
 if(size && p->zoom<=INT32_MAX/2) {
  delta=size==1u ? p->zoom/2 : p->zoom;
  p->sx-=(int32_t)((int64_t)(p->w-2*p->ax)*delta/2);
  p->sy-=(int32_t)((int64_t)(p->h-2*p->ay)*delta/2);
  p->zoom+=delta;
 }
 if(style<2u)return rects(p,0);
 if(p->tile->format!=B64_GPU_CI4 && p->tile->format!=B64_GPU_CI8)return 0;
 p->flags|=B64_GPU_RECT_MASK;
 if(style==3u) {
  p->flags&=(uint8_t)~B64_GPU_BLEND50;
  p->rgb=ink; sx=p->sx;
  for(y=-1;y<=1;++y)for(x=-1;x<=1;++x)if(x || y) {
   p->sx=sx+x*65536;
   (void)rects(p,y*65536);
  }
  p->sx=sx;
 }
 p->rgb=ink+4;
 return rects(p,0);
}
/* The general path: a quad per piece through the 3D back end. A few times
 * a frame at most (rotated pictures): out of the hot code, made for size. */
__attribute__((noinline,cold)) static void quads(const pic_t *p,int32_t angle)
{
 const b64_tile_t *tile=p->tile; b64_gpu_material_t m; b64_gpu_vertex_t q[4];
 int32_t c=sintable[(angle+512)&2047],s=sintable[angle&2047]; unsigned piece;
 memset(&m,0,sizeof(m));
 m.flags=(uint8_t)(p->flags|B64_GPU_NO_DEPTH);
 m.width=tile->width; m.format=tile->format;
 /* the clip's grid rows in the engine's, outward */
 b64_gpu_scissor(p->clip[0],p->clip[1]*d2.ek/5,p->clip[2],(p->clip[3]*d2.ek+4)/5);
 for(piece=0;piece<tile->pieces;++piece) {
  b64_tile_piece_t got; int32_t c0=(int32_t)(piece*tile->rows),c1=c0+tile->rows,v[2],corner;
  if(c1>tile->height)c1=tile->height;
  if(!b64_tile_use_now(p->picnum,tile->version,piece,(unsigned)p->pal&255u,&got))continue;
  m.texels=got.texels; m.tlut=got.tlut; m.rows=(uint16_t)(c1-c0);
  b64_gpu_material(&m);
  v[0]=(int32_t)(((int64_t)c0*p->h<<16)/tile->height); v[1]=(int32_t)(((int64_t)c1*p->h<<16)/tile->height);
  for(corner=0;corner<4;++corner) {
   int32_t gx=(corner==1 || corner==2 ? p->w : 0)<<16,row=v[corner<2 ? 0 : 1],gy=p->yflip ? (p->h<<16)-row : row;
   int64_t dx=(int64_t)gx-((int64_t)p->ax<<16),dy=(int64_t)gy-((int64_t)p->ay<<16);
   /* (sx, sy) + zoom R(angle) (gx - ax, gy - ay); R turns (1, 0) to (cos, sin). */
   int32_t px=p->sx+(int32_t)(((dx*c-dy*s)>>14)*p->zoom>>16),py=p->sy+(int32_t)(((dx*s+dy*c)>>14)*p->zoom>>16);
   vertex(&q[corner],px,(int32_t)screen_y(p->layer,py),corner==1 || corner==2 ? tile->width*32 : 0,corner<2 ? 0 : (c1-c0)*32,p->rgb);
  }
  b64_gpu_poly(q,4);
 }
 b64_gpu_scissor(0,0,B64_WIDTH,B64_HEIGHT);
}
/* The memo's entry of picture `raw` under lookup `pal` and the batch's base
 * palette, filled on first use in the frame (state 2: nothing to draw). */
static pmemo_t *memo_of(int32_t raw,unsigned pal)
{
 uint32_t h=(((uint32_t)raw*0x9e3779b1u)^(pal<<8)^d2.base)*0x85ebca6bu>>26,k;
 pmemo_t *m=NULL; int32_t pic;
 for(k=0;k<PMEMO_PROBES;++k,h=(h+1u)&(PMEMO-1u)) {
  pmemo_t *e=&d2.pm[h];
  if(!e->state) { m=e; break; }
  if(e->raw==raw && e->pal==pal && e->base==d2.base)return e;
 }
 if(!m)m=&d2.spare;
 m->raw=raw; m->pal=(uint16_t)pal; m->base=d2.base; m->state=2; m->texels=m->tlut=NULL;
#if B64_SW
 m->pic=pic=b64_render_animate(raw,d2.clock);
 /* the full-resolution picture also when the half-resolution set is bound
  * (n64-tiles.md 6) */
 if(pic<0 || pic>=numtiles || !b64_tile_info(pic,B64_TILE_2D,&m->tile))return m;
 m->w=tilesiz[pic].x; m->h=tilesiz[pic].y; m->xofs=picanm[pic].xofs; m->yofs=picanm[pic].yofs;
#else
 pic=b64_render_animate(raw,d2.clock);
 if(pic<0 || pic>=numtiles || !b64_tile_info(pic,0,&m->tile))return m;
 m->pic=pic; m->w=tilesiz[pic].x; m->h=tilesiz[pic].y; m->xofs=picanm[pic].xofs; m->yofs=picanm[pic].yofs;
#endif
 if(m->w>0 && m->h>0 && m->tile.height)m->state=1;
 return m;
}
void eng_rotatesprite(int32_t layer,int32_t sx,int32_t sy,int32_t zoom,int32_t angle,int32_t picnum,int32_t shade,
                      int32_t pal,int32_t stat,int32_t cx1,int32_t cy1,int32_t cx2,int32_t cy2)
{
 pic_t p; pmemo_t *m; unsigned i; int placed=layer&B64_DRAW2D_PLACED,half=layer&ENG_2D_BLEND50;
 if(!d2.open)sys_error("eng_rotatesprite outside game_draw_2d");
 layer&=~(B64_DRAW2D_PLACED|ENG_2D_BLEND50);
 if(layer<ENG_2D_VIEW || layer>ENG_2D_HUD_CENTRE)sys_error("eng_rotatesprite: layer %ld",(long)layer);
 /* the engine's 320x240 layout (whole rows) on the 200-row grid: the
  * anchor's row by 5/6, down to a whole row (stacked lines keep their
  * spacing through b64_draw2d_rows), the clip's rows likewise */
 if(placed && layer!=ENG_2D_VIEW) { sy=(sy>>16)*5/d2.ek*65536; cy1=cy1*5/d2.ek; cy2=(cy2+1)*5/d2.ek-1; }
 m=memo_of(picnum,(unsigned)pal&255u);
 r_got(m->pic);
 if(m->state!=1u || !zoom)return;
 /* the games' HUD layers move in; the view layer and the half-blended
  * crosshair (ENG_2D_BLEND50, the view's own centre, sw-view.md 11,
  * blood-view.md 5.5) stay on whatever layer they come */
 if(!placed && !half && layer!=ENG_2D_VIEW) {
  /* the picture's width and rows on the layer's virtual screen */
  int32_t d[2],w=(int32_t)((int64_t)m->w*zoom>>16),h=(int32_t)((int64_t)m->h*zoom>>16);
  int32_t y0=(sy>>16)-(stat&16 ? 0 : (int32_t)((int64_t)(m->h/2+m->yofs)*zoom>>16));
  game_inset(layer,sx+(stat&16 ? m->w/2 : -m->xofs)*zoom,w,y0,y0+h,d);
  sx+=d[0]<<16; sy+=d[1]<<16; cx1+=d[0]; cx2+=d[0]; cy1+=d[1]; cy2+=d[1];
 }
 picnum=m->pic; p.w=m->w; p.h=m->h;
 /* x moves to the viewport (as screen_y does y) */
 p.layer=layer; p.sx=sx+(d2.vx<<16); p.sy=sy; p.zoom=zoom; p.picnum=picnum; p.pal=pal; p.tile=&m->tile; p.memo=m;
 p.yflip=!!(stat&4);
 /* 5.1: the anchor, in source pixels from the top-left. */
 if(stat&16) { p.ax=0; p.ay=0; }
 else { p.ax=p.w/2+m->xofs; p.ay=p.h/2+m->yofs; }
 if(p.yflip)p.ay=p.h-p.ay;
 /* The clip rectangle (inclusive, 320x200) mapped like the picture, inside
  * the viewport. */
 p.clip[0]=clamp(cx1+d2.vx,d2.vx,d2.vx+d2.vw); p.clip[2]=clamp(cx2+1+d2.vx,d2.vx,d2.vx+d2.vw);
 p.clip[1]=clamp((int32_t)(screen_y(layer,(int64_t)cy1<<16)>>16),d2.vy,d2.vy+d2.vh);
 p.clip[3]=clamp((int32_t)((screen_y(layer,(int64_t)(cy2+1)<<16)+65535)>>16),d2.vy,d2.vy+d2.vh);
 if(p.clip[0]>=p.clip[2] || p.clip[1]>=p.clip[3])return;
 p.rgb=b64_tiles_shade((unsigned)pal&255u)+4*clamp(shade,0,63);   /* the lookup's brightness of the level (n64-tiles.md 3) */
 p.flags=0;
 if(half)p.flags|=B64_GPU_BLEND50;
 else if(stat&1)p.flags|=stat&32 ? B64_GPU_BLEND66 : B64_GPU_BLEND33;
 if((m->tile.flags&B64_TILE_MASKED) && !(stat&64))p.flags|=B64_GPU_CUTOUT;
 /* A multi-piece picture is an animation frame worth reading ahead of. */
 if(m->tile.pieces>1) {
  for(i=0;i<d2.ahead && d2.next[i]!=picnum;++i) { }
  if(i==d2.ahead && d2.ahead<AHEAD)d2.next[d2.ahead++]=picnum;
 }
 if(!(angle&2047) && zoom>0) {
  if(half && (b64_ui.options.crosshair>=2 || b64_ui.options.crosshair_size)) {
   if(crosshair_rects(&p))return;
   /* RECT_MASK shares the polygon-only DECAL bit. The tagged crosshair
    * fits the CI rect path; never pass the alias to the general path. */
   p.flags=(uint8_t)((p.flags&~B64_GPU_RECT_MASK)|B64_GPU_BLEND50);
   p.rgb=b64_tiles_shade((unsigned)pal&255u)+4*clamp(shade,0,63);
  } else if(rects(&p,0))return;
 }
 flush();
 quads(&p,angle);
}
