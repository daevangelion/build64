/* SPDX-License-Identifier: MIT */
/* Test builds only (B64_BAKE=1; engine/render/bake.h): the host model of
 * plat/n64/rsp_bakedraw.S. Per vertex the overlay's integer view transform
 * (exact: the renderer's own), its plane flags and its shade level (with
 * its saturations); per triangle its reject, clip (dropped) and back-face
 * tests; the drawn triangles through the host back end (b64_gpu_poly),
 * which projects and fills them as it does every polygon. Mode bit 32
 * (point sampled) needs nothing here: the host takes s, t at pixel
 * centres, where the overlay's point_shift moves the RDP's. */
#include <string.h>
#include "engine/render/bakeint.h"
#include "b64/gpu.h"
#include "engine/core/race.h"
#ifdef B64_RACECHECK
void b64_race_name(const void *p,uint32_t bytes,const char *what);   /* plat/host/gpu.c */
#endif
#ifdef B64_TCCHECK
extern int b64_tc_lists;   /* plat/host/gpu.c: the triangles drawn now are the lists' */
#endif
enum { F_N = 1, F_L = 2, F_R = 4, F_T = 8, F_B = 16, F_F = 32, F_B1 = 64, F_B2 = 128 };
static bake_view_t view;
static uint32_t st[16];
void bake_gpu_publish(const void *p,uint32_t bytes) { (void)p; (void)bytes; }
void bake_gpu_kick(void) {}
void bake_gpu_unit_init(uint8_t *dst,uint32_t room) { (void)dst; (void)room; }
void bake_gpu_view(const bake_view_t *v) { view=*v; }
void bake_gpu_stats(uint32_t out[16]) { memcpy(out,st,sizeof(st)); memset(st,0,sizeof(st)); }
static int32_t h16(const uint8_t *p) { return (int16_t)(uint16_t)((uint32_t)p[0]<<8|p[1]); }
static int32_t sat16(int64_t v) { return v>32767 ? 32767 : v<-32768 ? -32768 : (int32_t)v; }
void bake_gpu_draw(const bake_draw_t *d)
{
 const uint8_t *c=d->chunk; uint32_t nv=c[0],nt=c[1],i; const uint8_t *tri=c+16u+((nv+7u)/8u)*BAKE_BLOCK;
 b64_gpu_vertex_t v[BAKE_MAXV]; unsigned flags[BAKE_MAXV]; double x[BAKE_MAXV],y[BAKE_MAXV];
#ifdef B64_RACECHECK
 b64_race_name(d->chunk,d->bytes,"list chunk");
 b64_race_name(d->bright,256u,"list colours");
#endif
 for(i=0;i<nv;++i) {
  const uint8_t *b=c+16u+(i>>3)*BAKE_BLOCK+(i&7u)*2u;
  int32_t ox=h16(b),oy=h16(b+16),z=(int32_t)((uint32_t)(uint16_t)h16(b+48)<<16|(uint32_t)(uint16_t)h16(b+32));
  int32_t depth=d->qd+(int32_t)(((int64_t)d->rd16+(int64_t)view.cosine*ox+(int64_t)view.sine*oy)>>10);
  int32_t side=d->qs+(int32_t)(((int64_t)d->rs16+(int64_t)view.cosine*oy-(int64_t)view.sine*ox)>>10);
  int32_t up=d->u0-z,lv,vx,t2;
  unsigned f=0;
  if(depth<128)f|=F_N;
  if((int64_t)side+8*(int64_t)depth<0)f|=F_L;
  if(8*(int64_t)depth-side<0)f|=F_R;
  if(8*(int64_t)depth-up<0)f|=F_T;
  if((int64_t)up+8*(int64_t)depth<0)f|=F_B;
  if((int64_t)depth-((int64_t)view.far_q4+1)>=0)f|=F_F;
  if(depth>=1024)f|=F_B1;
  if(depth>=8192)f|=F_B2;
  flags[i]=f;
  /* the level: (256 shade + max(0, depth 2V / 2^16 - 128) + 128 + max(0, (depth - fog) k / 2^16)) / 256 */
  lv=sat16(((int64_t)depth*d->vis)>>16);
  vx=sat16(256*(int64_t)sat16((int64_t)h16(b+64)+d->shade));
  t2=sat16((((int64_t)depth-view.fog_q4)*(int16_t)view.fog_k)>>16);
  lv=sat16((int64_t)lv-128);
  if(lv<0)lv=0;
  if(t2<0)t2=0;
  lv=sat16((int64_t)lv+vx); lv=sat16((int64_t)lv+128); lv=sat16((int64_t)lv+t2);
  lv=(int32_t)(((int64_t)lv*256)>>16);
  if(lv<0)lv=0;
  if(lv>63)lv=63;
  v[i].side=side; v[i].up=up; v[i].depth=depth;
  v[i].s=(int16_t)sat16((int64_t)h16(b+80)+d->soff); v[i].t=(int16_t)sat16((int64_t)h16(b+96)+d->toff);
  memcpy(&v[i].r,d->bright+4*lv,4);
  x[i]=depth>0 ? 640.0*(double)side/(double)depth : 0.0;
  y[i]=depth>0 ? -614.4*(double)up/(double)depth : 0.0;
 }
 st[0]+=nv; st[1]+=nt; ++st[13];
 for(i=0;i<nt;++i) {
  uint32_t a=tri[3*i],b=tri[3*i+1],e=tri[3*i+2]; unsigned and=flags[a]&flags[b]&flags[e],or=flags[a]|flags[b]|flags[e];
  double area;
  if(and&(F_N|F_L|F_R|F_T|F_B|F_F)) { ++st[4]; continue; }
  if((or&(F_N|F_L|F_R|F_T|F_B)) || ((or^and)&(F_B1|F_B2))) { ++st[5]; continue; }
  area=(x[b]-x[a])*(y[e]-y[a])-(x[e]-x[a])*(y[b]-y[a]);
  if(d->mode&8u)area=-area;
  if(area<=0.0) { ++st[3]; continue; }
  {
   b64_gpu_vertex_t t[3]; t[0]=v[a]; t[1]=v[b]; t[2]=v[e];
#ifdef B64_TCCHECK
   b64_tc_lists=1; b64_gpu_poly(t,3); b64_tc_lists=0;
#else
   b64_gpu_poly(t,3);
#endif
   ++st[2];
  }
 }
}
