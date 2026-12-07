/* SPDX-License-Identifier: MIT */
/* Host back end of include/b64/gpu.h: a software rasteriser that consumes
 * the same submissions as the cart and imitates what the RDP does with
 * them: perspective-correct texels, point sampled or through the RDP's
 * three-texel filter (TLUT before the filter, wrap or clamp per axis),
 * colour interpolated linearly on the screen, the combiner's texel times
 * colour, a depth buffer, alpha compare, the two blend levels, the
 * magic-square dither into 5 bits per channel. The interpolation follows
 * tr64 fee7054 plat/host/raster.c. */
#include <string.h>
#include "b64/gpu.h"
#include "b64/limits.h"
#include "engine/core/sys.h"
#include "engine/core/race.h"
#if defined(B64_ST_LOG) || defined(B64_TCCHECK)
#include <stdio.h>
#include "engine/core/log.h"
/* The last bound picture (geom.c bind), the camera's sector and pose (x,
 * y, z, angle, horiz: a route's `pose`; render.c). */
int32_t b64_gpu_diag_pic=-1,b64_gpu_diag_sect=-1,b64_gpu_diag_pose[5];
#endif
#ifdef B64_ST_LOG
/* Diagnostic builds (make B64_ST_LOG=1, host): per frame the widest s and
 * t span of one primitive and the largest depth ratio (far / near vertex:
 * the RDP's normalised 1/w of the far vertex is 2^15 / ratio), in 1/32
 * texels as sent; a primitive with a coordinate at the 16-bit limit (the
 * S10.5 range, +-1024 texels) or a ratio over 4096 is counted and the
 * frame logged (`st-frame:`) with the last bound picture
 * (b64_gpu_diag_pic, geom.c) and the camera's sector (b64_gpu_diag_sect). */
static struct { int32_t sspan,tspan,smin,smax,tmin,tmax,pic_s,pic_r; uint32_t ratio,sat,deep,polys; } st;
void b64_gpu_diag_vertices(const b64_gpu_vertex_t *in,unsigned count)
{
 int32_t s0=in[0].s,s1=in[0].s,t0=in[0].t,t1=in[0].t; uint32_t d0=in[0].depth,d1=in[0].depth,r; unsigned i; int sat=0;
 for(i=0;i<count;++i) {
  if(in[i].s<s0)s0=in[i].s;
  if(in[i].s>s1)s1=in[i].s;
  if(in[i].t<t0)t0=in[i].t;
  if(in[i].t>t1)t1=in[i].t;
  if((uint32_t)in[i].depth<d0)d0=in[i].depth;
  if((uint32_t)in[i].depth>d1)d1=in[i].depth;
  sat|=in[i].s==32767 || in[i].s==-32768 || in[i].t==32767 || in[i].t==-32768;
 }
 ++st.polys;
 if(s1-s0>st.sspan) { st.sspan=s1-s0; st.pic_s=b64_gpu_diag_pic; }
 if(t1-t0>st.tspan) { st.tspan=t1-t0; st.pic_s=b64_gpu_diag_pic; }
 if(s0<st.smin)st.smin=s0;
 if(s1>st.smax)st.smax=s1;
 if(t0<st.tmin)st.tmin=t0;
 if(t1>st.tmax)st.tmax=t1;
 r=d0 ? d1/d0 : 0xffffffffu;
 if(r>st.ratio) { st.ratio=r; st.pic_r=b64_gpu_diag_pic; }
 st.sat+=(unsigned)sat; st.deep+=r>4096u;
}
static void st_frame(void)
{
 static uint32_t frame;
 if(st.sat || st.deep || frame%30u==0u)
  log_printf("st-frame: frame=%lu sect=%ld polys=%lu sspan=%ld tspan=%ld s=%ld..%ld t=%ld..%ld span_pic=%ld ratio=%lu ratio_pic=%ld "
             "saturated=%lu deep=%lu\n",(unsigned long)frame,(long)b64_gpu_diag_sect,(unsigned long)st.polys,(long)st.sspan,
             (long)st.tspan,(long)st.smin,(long)st.smax,(long)st.tmin,(long)st.tmax,(long)st.pic_s,(unsigned long)st.ratio,
             (long)st.pic_r,(unsigned long)st.sat,(unsigned long)st.deep);
 ++frame;
 memset(&st,0,sizeof(st)); st.smin=st.tmin=32767; st.smax=st.tmax=-32768;
}
#endif
enum { W=B64_WIDTH, H=B64_HEIGHT };
static uint16_t screen[W*H];
/* Host diagnostic storage, not part of the modelled cart memory. */
static float screen_depth[W*H];
/* What is drawn into: the screen, or a render target (b64_gpu_target:
 * native-order RGBA5551, its own depth) of bw x bh pixels. */
static uint16_t *pixels=screen;
static float *depth=screen_depth;
#if B64_TILE_VIEWS
static float target_depth[B64_GPU_TARGET*B64_GPU_TARGET];
#endif
static int bw=W,bh=H,target;
static b64_gpu_view_t view;
static b64_gpu_material_t material;
static b64_gpu_counts_t counts;
static const uint8_t *loaded_texels,*loaded_tlut,*loaded_edge;
static int in_frame,clip_left,clip_top,clip_right=W,clip_bottom=H;
#ifdef B64_RACECHECK
/* engine/core/race.h: the memory this frame's draws name (texels, palettes,
 * edge colours; plat/host/gpu-bake.c: lists and their colours), checked
 * against every write the engine reports until the frame ends. */
#include "engine/core/log.h"
#define RACE_RANGES 16384u
static struct { const uint8_t *at; uint32_t bytes; const char *what; } race[RACE_RANGES];
static uint32_t races,race_hits;
void b64_race_name(const void *p,uint32_t bytes,const char *what)
{
 if(!p || !bytes || !in_frame)return;
 if(races && race[races-1u].at==p && race[races-1u].bytes==bytes)return;
 if(races==RACE_RANGES)sys_error("race: more than %lu ranges in a frame",(unsigned long)RACE_RANGES);
 race[races].at=p; race[races].bytes=bytes; race[races].what=what; ++races;
}
void b64_race_write(const void *p,uint32_t bytes,const char *what)
{
 const uint8_t *a=p; uint32_t i;
 if(!in_frame)return;
 for(i=0;i<races;++i)
  if(a<race[i].at+race[i].bytes && race[i].at<a+bytes) {
   if(race_hits++<32u)
    log_printf("race: %s writes %p+%lu over %s %p+%lu, named by draw %lu of this frame\n",what,p,(unsigned long)bytes,
               race[i].what,(const void *)race[i].at,(unsigned long)race[i].bytes,(unsigned long)i);
   return;
  }
}
#endif
/* b64_gpu_viewport: the viewport's shift and x offset (-1: none), the
 * frame's own horizon. */
static int vp_shift=-1; static int32_t vp_kx,frame_horizon_q8;
typedef struct { double x,y,iz,zb,s,t,c[3]; } point_t;
static double edge(const point_t *a,const point_t *b,double x,double y)
{ return (b->x-a->x)*(y-a->y)-(b->y-a->y)*(x-a->x); }
void b64_gpu_init(void) { }
void b64_gpu_frame_begin(const b64_gpu_view_t *v)
{
 unsigned i;
 if(in_frame)sys_error("gpu: frame already begun");
 view=*v; in_frame=1; memset(&counts,0,sizeof(counts));
#ifdef B64_RACECHECK
 races=0;
#endif
 vp_shift=-1; frame_horizon_q8=v->horizon_q8;
 clip_left=0; clip_top=0; clip_right=W; clip_bottom=H;
 loaded_texels=loaded_tlut=loaded_edge=NULL; memset(&material,0,sizeof(material));
 pixels=screen; depth=screen_depth; bw=W; bh=H; target=0;
 for(i=0;i<W*H;++i) { pixels[i]=v->clear; depth[i]=0.0f; }
}
static int is_ramp(const b64_gpu_material_t *m) { return m->format==B64_GPU_I4 || m->format==B64_GPU_IA4; }
/* Bytes per texel row as loaded into TMEM. */
static unsigned pitch_of(const b64_gpu_material_t *m)
{
 if(m->format==B64_GPU_RGBA16)return 2u*m->width;
 return m->format==B64_GPU_CI8 ? (m->width+7u)&~7u : (((m->width+1u)>>1)+7u)&~7u;
}
/* CI8 filtered with an edge colour: TLUT entry 255 is that word. */
static const uint8_t *edge_of(const b64_gpu_material_t *m)
{ return m->format==B64_GPU_CI8 && (m->flags&B64_GPU_FILTER) ? m->edge : NULL; }
void b64_gpu_material(const b64_gpu_material_t *m)
{
 const uint8_t *edge=edge_of(m);
 if(!in_frame)sys_error("gpu: material outside a frame");
 material=*m; ++counts.materials;
#ifdef B64_RACECHECK
 if(m->texels) {
  unsigned pitch=pitch_of(m);
  b64_race_name(m->texels,pitch*m->rows,"texels");
  if(m->format!=B64_GPU_RGBA16)b64_race_name(m->tlut,is_ramp(m) ? 4u : m->format==B64_GPU_CI8 ? 512u : 32u,"palette");
  b64_race_name(edge,2u,"edge colour");
 }
#endif
 if(m->texels && m->texels!=loaded_texels) {
  unsigned pitch=pitch_of(m);
  /* A palette format keeps half of TMEM for the palette. */
  if(pitch*m->rows>(is_ramp(m) || m->format==B64_GPU_RGBA16 ? 4096u : 2048u) || !m->rows)
   sys_error("gpu: piece of %ux%u exceeds TMEM",m->width,m->rows);
  loaded_texels=m->texels; ++counts.texture_uploads; counts.upload_bytes+=pitch*m->rows;
 }
 if(m->texels && !is_ramp(m) && m->format!=B64_GPU_RGBA16 && (m->tlut!=loaded_tlut || (loaded_edge && !edge))) {
  loaded_tlut=m->tlut; loaded_edge=NULL; ++counts.palette_uploads;
 }
 if(m->texels && edge && edge!=loaded_edge) { loaded_edge=edge; ++counts.palette_uploads; }
}
static unsigned expand5(unsigned c5) { return c5<<3|c5>>2; }
/* A texel of the piece as the texture unit gives it: CI through the TLUT
 * (8-bit R, G, B), I4 and IA4 as intensity in R, G, B; alpha 0 or 255. */
static void fetch(unsigned s,unsigned t,int out[4])
{
 unsigned index,k,c; const uint8_t *p,*edge;
 if(material.format==B64_GPU_RGBA16) {
  c=((const uint16_t *)(const void *)material.texels)[t*material.width+s];
  for(k=0;k<3;++k)out[k]=(int)expand5((c>>(11-5*k))&31u);
  out[3]=c&1u ? 255 : 0;
  return;
 }
 if(material.format==B64_GPU_CI8)index=material.texels[t*((material.width+7u)&~7u)+s];
 else {
  unsigned b=material.texels[t*((((material.width+1u)>>1)+7u)&~7u)+(s>>1)];
  index=(s&1) ? b&15u : b>>4;
 }
 if(is_ramp(&material)) {
  /* Intensity bit-replicated to 8 bits (IA4: 3 bits and an alpha bit). */
  if(material.format==B64_GPU_I4) { out[0]=(int)(index*17u); out[3]=255; }
  else { unsigned i3=index>>1; out[0]=(int)(i3<<5|i3<<2|i3>>1); out[3]=index&1u ? 255 : 0; }
  out[1]=out[2]=out[0];
  return;
 }
 edge=edge_of(&material);
 p=edge && index==255u ? edge : material.tlut+2u*index;
 c=(unsigned)p[0]<<8|p[1];
 for(k=0;k<3;++k)out[k]=(int)expand5((c>>(11-5*k))&31u);
 out[3]=c&1u ? 255 : 0;
}
/* One axis of the texture unit: coordinate c (1/32 texel, less half a texel
 * when filtering) to the texel, its neighbour and the fraction. A wrapping
 * axis (a power of two) wraps both; a clamped one stops at the edge texel
 * with no fraction. */
static void axis(int32_t c,unsigned size,int wrap,unsigned *i0,unsigned *i1,int *frac)
{
 if(wrap) {
  int32_t q=(c>>5)%(int32_t)size;
  if(q<0)q+=(int32_t)size;
  *i0=(unsigned)q; *i1=(*i0+1u)%size; *frac=c&31;
  return;
 }
 if(c<0)c=0;
 if(c>(int32_t)(size-1u)*32)c=(int32_t)(size-1u)*32;
 *i0=(unsigned)c>>5; *i1=*i0+1u<size ? *i0+1u : *i0; *frac=c&31;
}
/* floor(v * 32), held within the RDP's coordinate range and then some. */
static int32_t fixed5(double v)
{
 int32_t i;
 v*=32.0;
 if(v<-1048576.0)v=-1048576.0;
 if(v>1048576.0)v=1048576.0;
 i=(int32_t)v;
 return i-(v<(double)i);
}
/* 8-bit R, G, B of the texture colour at (s, t) (texels) in bits 24-31,
 * 16-23, 8-15; its alpha in bits 0-7. Filtered, the RDP mixes three of the
 * four texels around the point: the top-left triangle (s0, t0), (s1, t0),
 * (s0, t1) when the fractions sum below one texel, else (s1, t1), (s0, t1),
 * (s1, t0); 5-bit fractions, rounded. */
static uint32_t texel(double s,double t)
{
 int filter=(material.flags&B64_GPU_FILTER)!=0,half=filter ? 16 : 0,fs,ft,k,a[4],b[4],c[4],out[4];
 unsigned s0,s1,t0,t1; uint32_t colour;
#if B64_SW
 /* the RDP tile's shifts (b64_gpu_material_t.shift) */
 s/=(double)(1u<<(material.shift&15u)); t/=(double)(1u<<(material.shift>>4));
#endif
 axis(fixed5(s)-half,material.width,(material.flags&B64_GPU_WRAP_S)!=0,&s0,&s1,&fs);
 axis(fixed5(t)-half,material.rows,(material.flags&B64_GPU_WRAP_T)!=0,&t0,&t1,&ft);
 fetch(s0,t0,out);
 if(filter && (fs || ft)) {
  fetch(s1,t0,b); fetch(s0,t1,c);
  if(fs+ft<32)for(k=0;k<4;++k)out[k]+=(fs*(b[k]-out[k])+ft*(c[k]-out[k])+16)>>5;
  else {
   fetch(s1,t1,a);
   for(k=0;k<4;++k)out[k]=a[k]+(((32-fs)*(c[k]-a[k])+(32-ft)*(b[k]-a[k])+16)>>5);
  }
 }
 if(is_ramp(&material)) {
  /* The combiner's lo + ((hi - lo) * intensity + 128) / 256. */
  unsigned lo=(unsigned)material.tlut[0]<<8|material.tlut[1],hi=(unsigned)material.tlut[2]<<8|material.tlut[3];
  int i8=out[0];
  for(k=0;k<3;++k) {
   int x=(int)expand5((lo>>(11-5*k))&31u),y=(int)expand5((hi>>(11-5*k))&31u);
   out[k]=x+(((y-x)*i8+128)>>8);
  }
  if(material.format==B64_GPU_I4)out[3]=255;
 }
 for(colour=(uint32_t)out[3],k=0;k<3;++k)colour|=(uint32_t)out[k]<<(24-8*k);
 return colour;
}
/* A fragment's texel colour (or the flat colour) times s8 (the combiner's
 * (texel * colour + 128) / 256), blended, dithered and written. */
static void put(int px,int py,uint32_t colour,const unsigned s8[3],float zb)
{
 unsigned pos=(unsigned)(py*bw+px),rgb[3],k;
 for(k=0;k<3;++k)rgb[k]=(((colour>>(24-8*k))&255u)*s8[k]+128u)>>8;
 if(material.flags&(B64_GPU_BLEND33|B64_GPU_BLEND66)) {
  /* n/d of the surface: 1/3, 2/3, or both flags (BLEND50) 1/2 */
  unsigned old=pixels[pos],b=material.flags&B64_GPU_BLEND50,n=b==B64_GPU_BLEND33 ? 1 : b==B64_GPU_BLEND66 ? 2 : 1,
           d=b==B64_GPU_BLEND50 ? 2 : 3;
  for(k=0;k<3;++k) {
   unsigned o5=(old>>(11-5*k))&31u,o8=o5<<3|o5>>2;
   rgb[k]=(rgb[k]*n+o8*(d-n)+d/2)/d;
  }
 } else if(!(material.flags&B64_GPU_NO_DEPTH))depth[pos]=zb;
 { /* The RDP's magic-square dither: a channel's dropped 3 bits round it up
    * where they exceed the pixel's threshold, so 5 bits keep its mean. */
  static const unsigned char magic[16]={0,6,1,7,4,2,5,3,3,5,2,4,7,1,6,0};
  unsigned d=magic[(py&3)<<2|(px&3)];
  for(k=0;k<3;++k)if((rgb[k]&7u)>d)rgb[k]=rgb[k]>247u ? 255u : (rgb[k]&0xf8u)+8u;
 }
 pixels[pos]=(uint16_t)((rgb[0]>>3)<<11|(rgb[1]>>3)<<6|(rgb[2]>>3)<<1|1u);
}
static void triangle(const point_t *a,const point_t *b,const point_t *c)
{
 const point_t *v[3]={a,b,c}; double area=edge(a,b,c->x,c->y),minx,maxx,miny,maxy; int px,py,x0,x1,y0,y1,k;
 if(area==0)return;
 minx=maxx=a->x; miny=maxy=a->y;
 for(k=1;k<3;++k) {
  if(v[k]->x<minx)minx=v[k]->x;
  if(v[k]->x>maxx)maxx=v[k]->x;
  if(v[k]->y<miny)miny=v[k]->y;
  if(v[k]->y>maxy)maxy=v[k]->y;
 }
 if(maxx<0 || minx>bw || maxy<0 || miny>bh)return;
 x0=minx<clip_left ? clip_left : (int)minx; x1=maxx>clip_right-1 ? clip_right-1 : (int)maxx;
 y0=miny<clip_top ? clip_top : (int)miny; y1=maxy>clip_bottom-1 ? clip_bottom-1 : (int)maxy;
 for(py=y0;py<=y1;++py)for(px=x0;px<=x1;++px) {
  double x=px+.5,y=py+.5,w0=edge(b,c,x,y)/area,w1=edge(c,a,x,y)/area,w2=1-w0-w1,iz,z,zb;
  uint32_t colour; unsigned pos=(unsigned)(py*bw+px),s8[3];
  if(w0<0 || w1<0 || w2<0)continue;
  iz=w0*a->iz+w1*b->iz+w2*c->iz;
  if(iz<=0)continue;
  zb=w0*a->zb+w1*b->zb+w2*c->zb;
  if(!(material.flags&B64_GPU_NO_DEPTH) && (float)zb<=depth[pos])continue;
  z=1/iz;
  if(material.texels) {
   double s=(w0*a->s*a->iz+w1*b->s*b->iz+w2*c->s*c->iz)*z,t=(w0*a->t*a->iz+w1*b->t*b->iz+w2*c->t*c->iz)*z;
   colour=texel(s,t);
   /* The RDP's alpha compare at 128: at least half opaque. */
   if((material.flags&B64_GPU_CUTOUT) && (colour&255u)<128u)continue;
  } else {
   unsigned f=material.flat;
   colour=expand5((f>>11)&31u)<<24|expand5((f>>6)&31u)<<16|expand5((f>>1)&31u)<<8|255u;
  }
  for(k=0;k<3;++k) {
   double shade=w0*a->c[k]+w1*b->c[k]+w2*c->c[k];
   /* The combiner: (texel * colour + 128) / 256, the colour's whole part. */
   s8[k]=shade<0 ? 0u : shade>255 ? 255u : (unsigned)shade;
  }
  put(px,py,colour,s8,(float)zb);
 }
}
#ifdef B64_TCCHECK
/* Diagnostic host builds (make B64_TCCHECK=1; test/run/tc-check.py): the
 * s, t each textured triangle hands the RDP on the cart, modelled from the
 * submission and checked. The cart moves a point-sampled material's s, t
 * to pixel centres (TEXTURES SHARP): today's path as plat/n64/gpu.c
 * point_poly (single precision, one move for the whole polygon from its
 * largest triangle), the lists (b64_tc_lists, set by plat/host/gpu-bake.c)
 * as rsp_bakedraw.S point_shift (per triangle: 16-bit lane differences,
 * the 32-bit sums, 2^31 / area, the move held in 16 bits); both cut the
 * move to keep every corner within the s10.5 range.
 * Positions as rsp_gpu.S and rsp_bakedraw.S project them (quarter pixels,
 * floored). Per triangle (each of the fan, or the list's), flagged:
 *   range: a vertex's s or t sent at the s10.5 limit, -32768 or 32767 (a
 *          rebase leaves at most 1023 texels, 32736: only a sum held in
 *          16 bits reaches it), or moved past it (held there);
 *   span:  s or t spanning more than 32767 within the triangle (the
 *          triangle setup's edge differences are 16-bit, rsp_rdpq_tri.inc);
 *   flat:  seen (more than TC_AREA pixels, at least a pixel across: twice
 *          the area over the longest edge, and on the screen) and its
 *          affine (s, t) over the screen of rank under 2: s or t the same
 *          at its three corners while the other spans a texel or more
 *          (one texel row or column across it), or the smaller singular
 *          value under a tenth of the submitted s, t's (a move that lost
 *          an axis the polygon has). (Far floors at a grazing angle are
 *          legitimately anisotropic: CP06's horizon, 166 texels a row
 *          down and 0.06 a pixel across, a singular value ratio of 1/12,000.)
 * Counted per path (today's, the lists'). The first TC_LOG flagged
 * triangles that are seen are logged (`tc-bad:`), the totals (`tc-total:`)
 * every 30 frames and after each frame that flagged one. */
#define TC_AREA 4.0
#define TC_LOG 40u
/* The screen modelled (B64_TCSCALE, architecture D27): x doubled at 640
 * wide, y times 5/3 at 400 high, as plat/n64/gpu.c's screen scale. */
#ifndef B64_TCSCALE
#define B64_TCSCALE 0
#endif
#define TC_SX (B64_TCSCALE>=1 ? 2.0 : 1.0)
#define TC_SY (B64_TCSCALE==2 ? 5.0/3.0 : 1.0)
int b64_tc_lists;
static struct { uint32_t frame,tris[2],range[2],span[2],flat[2],seen_range[2],move_max[2],logged,bad; } tc;
static int32_t tc_sat16(int64_t v) { return v>32767 ? 32767 : v<-32768 ? -32768 : (int32_t)v; }
static int64_t tc_sat32(int64_t v) { return v>INT32_MAX ? INT32_MAX : v<INT32_MIN ? INT32_MIN : v; }
static double tc_floor(double v) { double i=(double)(int64_t)v; return i-(v<i); }
/* v's s, t plus the move (1/32 texels), held in 16 bits: held[k] when a sum
 * left the s10.5 range. */
static void tc_move(b64_gpu_vertex_t *v,uint8_t *held,unsigned count,double ms,double mt)
{
 unsigned k;
 for(k=0;k<count;++k) {
  double s=tc_floor(v[k].s+ms+0.5),t=tc_floor(v[k].t+mt+0.5);
  held[k]=s<-32768.0 || s>32767.0 || t<-32768.0 || t>32767.0;
  v[k].s=(int16_t)tc_sat16((int64_t)s); v[k].t=(int16_t)tc_sat16((int64_t)t);
 }
}
/* The cart's point_poly: the gradient (pixels) of the fan's largest
 * triangle, half of (d/dx + d/dy), cut to keep the corners in range. */
static void tc_point_poly(b64_gpu_vertex_t *v,uint8_t *held,unsigned count)
{
 float x[B64_GPU_POLY_MAX],y[B64_GPU_POLY_MAX],area=0.0f,ds,dt; unsigned i,b=1; int32_t slo,shi,tlo,thi;
 for(i=0;i<count;++i) {
  float inverse=1.0f/(float)(uint32_t)v[i].depth;
  x[i]=(float)(B64_GPU_FOCAL_X*TC_SX)*(float)v[i].side*inverse; y[i]=-153.6f*(float)TC_SY*(float)v[i].up*inverse;
 }
 for(i=1;i+1u<count;++i) {
  float a=(x[i]-x[0])*(y[i+1u]-y[0])-(x[i+1u]-x[0])*(y[i]-y[0]);
  if((a<0 ? -a : a)>(area<0 ? -area : area)) { area=a; b=i; }
 }
 if(!(area>1e-3f || area<-1e-3f))return;
 {
  float s1=(float)(v[b].s-v[0].s),s2=(float)(v[b+1u].s-v[0].s),t1=(float)(v[b].t-v[0].t),t2=(float)(v[b+1u].t-v[0].t);
  float x1=x[b]-x[0],x2=x[b+1u]-x[0],y1=y[b]-y[0],y2=y[b+1u]-y[0];
  ds=0.5f*((s1*y2-s2*y1)+(x1*s2-x2*s1))/area;
  dt=0.5f*((t1*y2-t2*y1)+(x1*t2-x2*t1))/area;
 }
 slo=shi=v[0].s; tlo=thi=v[0].t;
 for(i=1;i<count;++i) {
  if(v[i].s<slo)slo=v[i].s;
  if(v[i].s>shi)shi=v[i].s;
  if(v[i].t<tlo)tlo=v[i].t;
  if(v[i].t>thi)thi=v[i].t;
 }
 if(ds>(float)(32767-shi))ds=(float)(32767-shi);
 if(ds<(float)(-32768-slo))ds=(float)(-32768-slo);
 if(dt>(float)(32767-thi))dt=(float)(32767-thi);
 if(dt<(float)(-32768-tlo))dt=(float)(-32768-tlo);
 tc_move(v,held,count,ds,dt);
}
/* The lists' point_shift on one triangle, x, y in quarter pixels; the
 * move held in 16 bits, then cut to keep the corners in range. */
static void tc_point_shift(b64_gpu_vertex_t *v,uint8_t *held,const int32_t *qx,const int32_t *qy)
{
 int32_t ax=tc_sat16((int64_t)qx[1]-qx[0]),ay=tc_sat16((int64_t)qy[1]-qy[0]),bx=tc_sat16((int64_t)qx[2]-qx[0]);
 int32_t by=tc_sat16((int64_t)qy[2]-qy[0]),e=tc_sat16((int64_t)by-bx),f=tc_sat16(-(int64_t)tc_sat16((int64_t)ay-ax));
 int32_t as=tc_sat16((int64_t)v[1].s-v[0].s),bs=tc_sat16((int64_t)v[2].s-v[0].s);
 int32_t at=tc_sat16((int64_t)v[1].t-v[0].t),bt=tc_sat16((int64_t)v[2].t-v[0].t);
 int32_t area=(int32_t)(uint32_t)((int64_t)ax*e+(int64_t)bx*f);
 int32_t ns=(int32_t)(uint32_t)((int64_t)as*e+(int64_t)bs*f),nt=(int32_t)(uint32_t)((int64_t)at*e+(int64_t)bt*f);
 int64_t r=area ? tc_sat32(((int64_t)1<<31)/area) : INT32_MAX;
 int32_t ms=tc_sat16(tc_sat32(((int64_t)ns*r)>>16)>>14),mt=tc_sat16(tc_sat32(((int64_t)nt*r)>>16)>>14);
 int32_t slo=v[0].s,shi=slo,tlo=v[0].t,thi=tlo; unsigned k;
 for(k=1;k<3;++k) {
  if(v[k].s<slo)slo=v[k].s;
  if(v[k].s>shi)shi=v[k].s;
  if(v[k].t<tlo)tlo=v[k].t;
  if(v[k].t>thi)thi=v[k].t;
 }
 if(ms>tc_sat16(32767-(int64_t)shi))ms=tc_sat16(32767-(int64_t)shi);
 if(ms<tc_sat16(-32768-(int64_t)slo))ms=tc_sat16(-32768-(int64_t)slo);
 if(mt>tc_sat16(32767-(int64_t)thi))mt=tc_sat16(32767-(int64_t)thi);
 if(mt<tc_sat16(-32768-(int64_t)tlo))mt=tc_sat16(-32768-(int64_t)tlo);
 tc_move(v,held,3,ms,mt);
}
/* The affine (s, t) over the screen (pixels) of a triangle: ds/dx, ds/dy,
 * dt/dx, dt/dy; its area in pixels (0: none). */
static double tc_jac(const double *x,const double *y,const double *s,const double *t,double *j)
{
 double ax=x[1]-x[0],ay=y[1]-y[0],bx=x[2]-x[0],by=y[2]-y[0],area=ax*by-bx*ay;
 double as=s[1]-s[0],bs=s[2]-s[0],at=t[1]-t[0],bt=t[2]-t[0];
 if(area==0)return 0;
 j[0]=(as*by-bs*ay)/area; j[1]=(bs*ax-as*bx)/area; j[2]=(at*by-bt*ay)/area; j[3]=(bt*ax-at*bx)/area;
 return area<0 ? -area/2 : area/2;
}
/* The smaller singular value squared within a factor 2 (det^2 / the sum of
 * squares), and that sum (the larger's square within a factor 2). */
static double tc_low2(const double *j,double *q)
{ double det=j[0]*j[3]-j[1]*j[2]; *q=j[0]*j[0]+j[1]*j[1]+j[2]*j[2]+j[3]*j[3]; return *q>0 ? det*det/ *q : 0; }
/* The longest edge's square (pixels). */
static double tc_edge2(const double *x,const double *y)
{
 double m=0; unsigned k;
 for(k=0;k<3;++k) {
  double dx=x[(k+1u)%3u]-x[k],dy=y[(k+1u)%3u]-y[k],e=dx*dx+dy*dy;
  if(e>m)m=e;
 }
 return m;
}
static void tc_poly(const b64_gpu_vertex_t *in,unsigned count)
{
 b64_gpu_vertex_t v[B64_GPU_POLY_MAX],moved[B64_GPU_POLY_MAX]; int32_t qx[B64_GPU_POLY_MAX],qy[B64_GPU_POLY_MAX];
 uint8_t held[B64_GPU_POLY_MAX];
 unsigned i,k,n; int point=!(material.flags&B64_GPU_FILTER),lists=b64_tc_lists;
 if(!material.texels)return;
 memset(held,0,sizeof(held));
 for(i=0;i<count;++i) {
  double depth;
  v[i]=in[i];
  if(vp_shift>=0) {
   v[i].side=(in[i].side>>vp_shift)+(int32_t)(((int64_t)(uint32_t)in[i].depth*vp_kx)/160);
   v[i].up=in[i].up>>vp_shift;
  }
  depth=(double)(uint32_t)v[i].depth;
  qx[i]=tc_sat16((int64_t)tc_floor(TC_SX*(640.0+640.0*v[i].side/depth)));
  qy[i]=tc_sat16((int64_t)tc_floor(TC_SY*(view.horizon_q8/64.0-614.4*v[i].up/depth)));
  moved[i]=v[i];
 }
 if(point && !lists)tc_point_poly(moved,held,count);
 for(n=1;n+1<count;++n) {
  unsigned idx[3]={0,n,n+1}; b64_gpu_vertex_t t[3]; int32_t tx[3],ty[3],lo_s=32767,hi_s=-32768,lo_t=32767,hi_t=-32768;
  double x[3],y[3],s[3],tt[3],s0[3],t0[3],j[4],j0[4],area,q,q0,low,low0; int range=0,span,flat=0,seen;
  uint32_t move=0; uint8_t h[3];
  for(k=0;k<3;++k) { t[k]=moved[idx[k]]; tx[k]=qx[idx[k]]; ty[k]=qy[idx[k]]; h[k]=held[idx[k]]; }
  if(point && lists)tc_point_shift(t,h,tx,ty);
  for(k=0;k<3;++k) {
   int32_t ms=t[k].s-v[idx[k]].s,mt=t[k].t-v[idx[k]].t;
   if((uint32_t)(ms<0 ? -ms : ms)>move)move=(uint32_t)(ms<0 ? -ms : ms);
   if((uint32_t)(mt<0 ? -mt : mt)>move)move=(uint32_t)(mt<0 ? -mt : mt);
   range|=h[k] || v[idx[k]].s==32767 || v[idx[k]].s==-32768 || v[idx[k]].t==32767 || v[idx[k]].t==-32768;
   if(t[k].s<lo_s)lo_s=t[k].s;
   if(t[k].s>hi_s)hi_s=t[k].s;
   if(t[k].t<lo_t)lo_t=t[k].t;
   if(t[k].t>hi_t)hi_t=t[k].t;
   x[k]=tx[k]/4.0; y[k]=ty[k]/4.0; s[k]=t[k].s/32.0; tt[k]=t[k].t/32.0; s0[k]=v[idx[k]].s/32.0; t0[k]=v[idx[k]].t/32.0;
  }
  span=hi_s-lo_s>32767 || hi_t-lo_t>32767;
  area=tc_jac(x,y,s,tt,j);
  seen=area>TC_AREA && 4.0*area*area>=tc_edge2(x,y) && (x[0]>0 || x[1]>0 || x[2]>0) && (x[0]<W*TC_SX || x[1]<W*TC_SX || x[2]<W*TC_SX) &&
       (y[0]>0 || y[1]>0 || y[2]>0) && (y[0]<H*TC_SY || y[1]<H*TC_SY || y[2]<H*TC_SY);
  if(seen) {
   if(move>tc.move_max[lists])tc.move_max[lists]=move;
   tc_jac(x,y,s0,t0,j0);
   low=tc_low2(j,&q); low0=tc_low2(j0,&q0);
   flat=low*100.0<low0 || (hi_s==lo_s && hi_t-lo_t>=32) || (hi_t==lo_t && hi_s-lo_s>=32);
  }
  ++tc.tris[lists]; tc.range[lists]+=(uint32_t)range; tc.span[lists]+=(uint32_t)span; tc.flat[lists]+=(uint32_t)flat;
  tc.seen_range[lists]+=(uint32_t)(range && seen);
  if(!(range|span|flat))continue;
  ++tc.bad;
  if(seen && tc.logged++<TC_LOG) {
   /* the engine's log takes no floating point: the host's own formatting */
   char line[B64_LOG_LINE_MAX];
   snprintf(line,sizeof(line),"tc-bad: frame=%lu pose=%ld,%ld,%ld,%ld,%ld,%ld pic=%ld path=%s point=%d%s%s%s fan=%u/%u area=%.1f "
            "s=%d,%d,%d t=%d,%d,%d sent_s=%d,%d,%d sent_t=%d,%d,%d x=%.2f,%.2f,%.2f y=%.2f,%.2f,%.2f depth=%ld,%ld,%ld "
            "j=%.4g,%.4g,%.4g,%.4g\n",(unsigned long)tc.frame,(long)b64_gpu_diag_pose[0],(long)b64_gpu_diag_pose[1],
            (long)b64_gpu_diag_pose[2],(long)b64_gpu_diag_pose[3],(long)b64_gpu_diag_pose[4],(long)b64_gpu_diag_sect,
            (long)b64_gpu_diag_pic,lists ? "lists" : "cpu",point,
            range ? " range" : "",span ? " span" : "",flat ? " flat" : "",n,count-2u,area,t[0].s,t[1].s,t[2].s,t[0].t,t[1].t,t[2].t,
            v[idx[0]].s,v[idx[1]].s,v[idx[2]].s,v[idx[0]].t,v[idx[1]].t,v[idx[2]].t,x[0],x[1],x[2],y[0],y[1],y[2],
            (long)(v[idx[0]].depth>>4),(long)(v[idx[1]].depth>>4),(long)(v[idx[2]].depth>>4),j[0],j[1],j[2],j[3]);
   log_printf("%s",line);
  }
 }
}
static void tc_frame(void)
{
 if(tc.bad || tc.frame%30u==0u)
  log_printf("tc-total: frames=%lu cpu tris=%lu range=%lu seen_range=%lu span=%lu flat=%lu seen_move=%lu lists tris=%lu range=%lu "
             "seen_range=%lu span=%lu flat=%lu seen_move=%lu\n",(unsigned long)tc.frame+1u,(unsigned long)tc.tris[0],(unsigned long)tc.range[0],
             (unsigned long)tc.seen_range[0],(unsigned long)tc.span[0],(unsigned long)tc.flat[0],(unsigned long)tc.move_max[0],
             (unsigned long)tc.tris[1],(unsigned long)tc.range[1],(unsigned long)tc.seen_range[1],(unsigned long)tc.span[1],
             (unsigned long)tc.flat[1],(unsigned long)tc.move_max[1]);
 tc.bad=0; ++tc.frame;
}
#endif
void b64_gpu_poly(const b64_gpu_vertex_t *in,unsigned count)
{
 point_t p[B64_GPU_POLY_MAX]; unsigned i;
 if(!in_frame || count<3 || count>B64_GPU_POLY_MAX)sys_error("gpu: polygon of %u vertices",count);
#ifdef B64_ST_LOG
 b64_gpu_diag_vertices(in,count);
#endif
#ifdef B64_TCCHECK
 tc_poly(in,count);
#endif
 for(i=0;i<count;++i) {
  double right=in[i].side/16.0,ahead=in[i].depth/16.0,up=in[i].up/16.0;
  if(vp_shift>=0) {
   /* as the cart: the vertex moved into the viewport */
   right=((in[i].side>>vp_shift)+(int32_t)(((int64_t)(uint32_t)in[i].depth*vp_kx)/160))/16.0;
   up=(in[i].up>>vp_shift)/16.0;
  }
  /* The renderer clips to the view volume; a vertex at or behind the eye
   * is a defect upstream, not something to hide here. */
  if(ahead<B64_GPU_NEAR*0.5)sys_error("gpu: vertex %u at depth %ld",i,(long)ahead);
  /* The depth compared is that of a decal 1/128 nearer; the projection is not moved. */
  p[i].iz=1.0/ahead; p[i].zb=material.flags&B64_GPU_DECAL ? p[i].iz*128.0/127.0 : p[i].iz;
  p[i].x=W/2+B64_GPU_FOCAL_X*right/ahead;
  p[i].y=view.horizon_q8/256.0-(B64_GPU_FOCAL_Y_Q8/256.0)*up/ahead;
  if(target) { p[i].x/=5.0; p[i].y=p[i].y*4.0/15.0; }   /* the whole view scaled into the target */
  p[i].s=in[i].s/32.0; p[i].t=in[i].t/32.0;
  p[i].c[0]=in[i].r; p[i].c[1]=in[i].g; p[i].c[2]=in[i].b;
 }
 for(i=1;i+1<count;++i)triangle(&p[0],&p[i],&p[i+1]);
 ++counts.polygons; counts.triangles+=count-2; counts.vertices+=count;
 counts.command_bytes+=20u*(count-2)+16u*count;
}
void b64_gpu_scissor(int left,int top,int right,int bottom)
{
 if(!in_frame || left<0 || top<0 || right>W || bottom>H || left>right || top>bottom)
  sys_error("gpu: scissor %d %d %d %d",left,top,right,bottom);
 if(target) { left/=5; right=(right+4)/5; top=top*4/15; bottom=(bottom*4+14)/15; }
 clip_left=left; clip_top=top; clip_right=right; clip_bottom=bottom;
}
void b64_gpu_viewport(int x0,int y0,int shift,int32_t horizon_q8)
{
 if(!in_frame || target || shift>1 || x0<0 || y0<0 || x0>=W || y0>=H)sys_error("gpu: viewport %d %d %d",x0,y0,shift);
 if(shift<0) { vp_shift=-1; view.horizon_q8=frame_horizon_q8; return; }
 vp_shift=shift; vp_kx=x0+(160>>shift)-160;
 view.horizon_q8=y0*256+(horizon_q8>>shift);
}
/* As the RDP's TEXTURE_RECTANGLE in 1-cycle mode: the start s, t at the
 * first pixel, the steps added per pixel, point sampled. */
void b64_gpu_rects(const b64_gpu_material_t *m,const b64_gpu_rect_t *r,unsigned count)
{
 unsigned i; int mask=(m->flags&B64_GPU_RECT_MASK)!=0;
 if(!in_frame || target || !m->texels || (m->format!=B64_GPU_CI8 && m->format!=B64_GPU_CI4) ||
    (m->flags&~(B64_GPU_CUTOUT|B64_GPU_BLEND33|B64_GPU_BLEND66|B64_GPU_NO_DEPTH|B64_GPU_RECT_MASK)))
  sys_error("gpu: rectangles of format %u flags %u",m->format,m->flags);
 if(!count)return;
 b64_gpu_material(m);
 material.flags=(uint8_t)((material.flags&~B64_GPU_RECT_MASK)|B64_GPU_NO_DEPTH);
 for(i=0;i<count;++i,++r) {
  unsigned s8[3]; int px,py;
  uint32_t rgb=(uint32_t)r->r<<24|(uint32_t)r->g<<16|(uint32_t)r->b<<8;
  if(r->x0<0 || r->y0<0 || r->x1>W || r->y1>H || r->x0>=r->x1 || r->y0>=r->y1)
   sys_error("gpu: rectangle %d %d %d %d",r->x0,r->y0,r->x1,r->y1);
  s8[0]=mask ? 256u : r->r; s8[1]=mask ? 256u : r->g; s8[2]=mask ? 256u : r->b;
  for(py=r->y0;py<r->y1;++py) {
   int32_t t=32*r->t+(py-r->y0)*r->dtdy;
   if(py<clip_top || py>=clip_bottom)continue;
   for(px=r->x0;px<r->x1;++px) {
    int32_t s=32*r->s+(px-r->x0)*r->dsdx; uint32_t colour;
    if(px<clip_left || px>=clip_right)continue;
    colour=texel(s/1024.0,t/1024.0);
    if((material.flags&B64_GPU_CUTOUT) && (colour&255u)<128u)continue;
    put(px,py,mask ? rgb : colour,s8,0.0f);
   }
  }
 }
 counts.command_bytes+=16u*count;
}
void b64_gpu_clear_depth(void)
{
 unsigned i;
 if(!in_frame)sys_error("gpu: depth clear outside a frame");
 for(i=0;i<(unsigned)(bw*bh);++i)depth[i]=0.0f;
}
#if B64_TILE_VIEWS
void b64_gpu_target(uint16_t *to,int32_t horizon_q8)
{
 unsigned i;
 if(!in_frame || vp_shift>=0 || !to==!target)sys_error("gpu: target %s",to ? "begun twice" : "ended without begin");
 if(to) {
  pixels=to; depth=target_depth; bw=bh=B64_GPU_TARGET; target=1; view.horizon_q8=horizon_q8;
  for(i=0;i<(unsigned)(bw*bh);++i) { pixels[i]=1u; depth[i]=0.0f; }
 } else {
  pixels=screen; depth=screen_depth; bw=W; bh=H; target=0; view.horizon_q8=frame_horizon_q8;
  for(i=0;i<W*H;++i)depth[i]=0.0f;
 }
 clip_left=0; clip_top=0; clip_right=bw; clip_bottom=bh;
 loaded_texels=NULL;
}
#endif
/* As the RDP's blender over the frame buffer: (C a + frame (255 - a)) / 255
 * per channel, the old 5 bits shown as 8, then the same dither as a triangle. */
void b64_gpu_tint(const uint8_t rgba[4],int left,int top,int right,int bottom)
{
 static const unsigned char magic[16]={0,6,1,7,4,2,5,3,3,5,2,4,7,1,6,0};
 unsigned a=rgba[3],k; int x,y;
 if(!in_frame)sys_error("gpu: tint outside a frame");
 if(target)sys_error("gpu: tint into a target");
 if(left<0 || top<0 || right>W || bottom>H || left>=right || top>=bottom)sys_error("gpu: tint %d %d %d %d",left,top,right,bottom);
 if(!a)return;
 ++counts.tints; counts.command_bytes+=32u;
 for(y=top;y<bottom;++y)for(x=left;x<right;++x) {
  unsigned pos=(unsigned)(y*W+x),old=pixels[pos],rgb[3],d=magic[(y&3)<<2|(x&3)];
  for(k=0;k<3;++k) {
   unsigned o8=expand5((old>>(11-5*k))&31u);
   rgb[k]=(rgba[k]*a+o8*(255u-a)+127u)/255u;
   if((rgb[k]&7u)>d)rgb[k]=rgb[k]>247u ? 255u : (rgb[k]&0xf8u)+8u;
  }
  pixels[pos]=(uint16_t)((rgb[0]>>3)<<11|(rgb[1]>>3)<<6|(rgb[2]>>3)<<1|1u);
 }
}
void b64_gpu_frame_end(b64_gpu_counts_t *out)
{
 if(!in_frame)sys_error("gpu: frame end without begin");
 if(target)sys_error("gpu: frame end inside a target");
#ifdef B64_ST_LOG
 st_frame();
#endif
#ifdef B64_TCCHECK
 tc_frame();
#endif
#ifdef B64_RACECHECK
 if(race_hits)sys_error("race: %lu writes into memory this frame's draws name",(unsigned long)race_hits);
#endif
 in_frame=0; vp_shift=-1; sys_present(pixels);
 if(out)*out=counts;
}
/* 1 between b64_gpu_frame_begin and b64_gpu_frame_end (engine/save may not
 * take the tile arena then: b64_tiles_borrow). */
int b64_gpu_in_frame(void) { return in_frame; }
void b64_gpu_finish(void) { }
int b64_gpu_rows2d(void) { return B64_HEIGHT; }
