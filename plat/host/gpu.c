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
enum { W=B64_WIDTH, H=B64_HEIGHT };
static uint16_t pixels[W*H];
/* Host diagnostic storage, not part of the modelled cart memory. */
static float depth[W*H];
static b64_gpu_view_t view;
static b64_gpu_material_t material;
static b64_gpu_counts_t counts;
static const uint8_t *loaded_texels,*loaded_tlut,*loaded_edge;
static int in_frame,clip_left,clip_top,clip_right=W,clip_bottom=H;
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
 vp_shift=-1; frame_horizon_q8=v->horizon_q8;
 clip_left=0; clip_top=0; clip_right=W; clip_bottom=H;
 loaded_texels=loaded_tlut=loaded_edge=NULL; memset(&material,0,sizeof(material));
 for(i=0;i<W*H;++i) { pixels[i]=v->clear; depth[i]=0.0f; }
}
static int is_ramp(const b64_gpu_material_t *m) { return m->format==B64_GPU_I4 || m->format==B64_GPU_IA4; }
/* CI8 filtered with an edge colour: TLUT entry 255 is that word. */
static const uint8_t *edge_of(const b64_gpu_material_t *m)
{ return m->format==B64_GPU_CI8 && (m->flags&B64_GPU_FILTER) ? m->edge : NULL; }
void b64_gpu_material(const b64_gpu_material_t *m)
{
 const uint8_t *edge=edge_of(m);
 if(!in_frame)sys_error("gpu: material outside a frame");
 material=*m; ++counts.materials;
 if(m->texels && m->texels!=loaded_texels) {
  unsigned pitch=m->format==B64_GPU_CI8 ? (m->width+7u)&~7u : (((m->width+1u)>>1)+7u)&~7u;
  /* A palette format keeps half of TMEM for the palette. */
  if(pitch*m->rows>(is_ramp(m) ? 4096u : 2048u) || !m->rows)sys_error("gpu: piece of %ux%u exceeds TMEM",m->width,m->rows);
  loaded_texels=m->texels; ++counts.texture_uploads; counts.upload_bytes+=pitch*m->rows;
 }
 if(m->texels && !is_ramp(m) && (m->tlut!=loaded_tlut || (loaded_edge && !edge))) {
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
 unsigned pos=(unsigned)(py*W+px),rgb[3],k;
 for(k=0;k<3;++k)rgb[k]=(((colour>>(24-8*k))&255u)*s8[k]+128u)>>8;
 if(material.flags&(B64_GPU_BLEND33|B64_GPU_BLEND66)) {
  unsigned old=pixels[pos],n=material.flags&B64_GPU_BLEND33 ? 1 : 2;
  for(k=0;k<3;++k) {
   unsigned o5=(old>>(11-5*k))&31u,o8=o5<<3|o5>>2;
   rgb[k]=(rgb[k]*n+o8*(3-n)+1)/3;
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
 if(maxx<0 || minx>W || maxy<0 || miny>H)return;
 x0=minx<clip_left ? clip_left : (int)minx; x1=maxx>clip_right-1 ? clip_right-1 : (int)maxx;
 y0=miny<clip_top ? clip_top : (int)miny; y1=maxy>clip_bottom-1 ? clip_bottom-1 : (int)maxy;
 for(py=y0;py<=y1;++py)for(px=x0;px<=x1;++px) {
  double x=px+.5,y=py+.5,w0=edge(b,c,x,y)/area,w1=edge(c,a,x,y)/area,w2=1-w0-w1,iz,z,zb;
  uint32_t colour; unsigned pos=(unsigned)(py*W+px),s8[3];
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
void b64_gpu_poly(const b64_gpu_vertex_t *in,unsigned count)
{
 point_t p[B64_GPU_POLY_MAX]; unsigned i;
 if(!in_frame || count<3 || count>B64_GPU_POLY_MAX)sys_error("gpu: polygon of %u vertices",count);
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
 clip_left=left; clip_top=top; clip_right=right; clip_bottom=bottom;
}
void b64_gpu_viewport(int x0,int y0,int shift,int32_t horizon_q8)
{
 if(!in_frame || shift>1 || x0<0 || y0<0 || x0>=W || y0>=H)sys_error("gpu: viewport %d %d %d",x0,y0,shift);
 if(shift<0) { vp_shift=-1; view.horizon_q8=frame_horizon_q8; return; }
 vp_shift=shift; vp_kx=x0+(160>>shift)-160;
 view.horizon_q8=y0*256+(horizon_q8>>shift);
}
/* As the RDP's TEXTURE_RECTANGLE in 1-cycle mode: the start s, t at the
 * first pixel, the steps added per pixel, point sampled. */
void b64_gpu_rects(const b64_gpu_material_t *m,const b64_gpu_rect_t *r,unsigned count)
{
 unsigned i;
 if(!in_frame || !m->texels || (m->format!=B64_GPU_CI8 && m->format!=B64_GPU_CI4) ||
    (m->flags&~(B64_GPU_CUTOUT|B64_GPU_BLEND33|B64_GPU_BLEND66|B64_GPU_NO_DEPTH)))
  sys_error("gpu: rectangles of format %u flags %u",m->format,m->flags);
 if(!count)return;
 b64_gpu_material(m);
 material.flags|=B64_GPU_NO_DEPTH;
 for(i=0;i<count;++i,++r) {
  unsigned s8[3]; int px,py;
  if(r->x0<0 || r->y0<0 || r->x1>W || r->y1>H || r->x0>=r->x1 || r->y0>=r->y1)
   sys_error("gpu: rectangle %d %d %d %d",r->x0,r->y0,r->x1,r->y1);
  s8[0]=r->r; s8[1]=r->g; s8[2]=r->b;
  for(py=r->y0;py<r->y1;++py) {
   int32_t t=32*r->t+(py-r->y0)*r->dtdy;
   if(py<clip_top || py>=clip_bottom)continue;
   for(px=r->x0;px<r->x1;++px) {
    int32_t s=32*r->s+(px-r->x0)*r->dsdx; uint32_t colour;
    if(px<clip_left || px>=clip_right)continue;
    colour=texel(s/1024.0,t/1024.0);
    if((material.flags&B64_GPU_CUTOUT) && (colour&255u)<128u)continue;
    put(px,py,colour,s8,0.0f);
   }
  }
 }
 counts.command_bytes+=16u*count;
}
void b64_gpu_clear_depth(void)
{
 unsigned i;
 if(!in_frame)sys_error("gpu: depth clear outside a frame");
 for(i=0;i<W*H;++i)depth[i]=0.0f;
}
/* As the RDP's blender over the frame buffer: (C a + frame (255 - a)) / 255
 * per channel, the old 5 bits shown as 8, then the same dither as a triangle. */
void b64_gpu_tint(const uint8_t rgba[4],int left,int top,int right,int bottom)
{
 static const unsigned char magic[16]={0,6,1,7,4,2,5,3,3,5,2,4,7,1,6,0};
 unsigned a=rgba[3],k; int x,y;
 if(!in_frame)sys_error("gpu: tint outside a frame");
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
 in_frame=0; vp_shift=-1; sys_present(pixels);
 if(out)*out=counts;
}
/* 1 between b64_gpu_frame_begin and b64_gpu_frame_end (engine/save may not
 * take the tile arena then: b64_tiles_borrow). */
int b64_gpu_in_frame(void) { return in_frame; }
