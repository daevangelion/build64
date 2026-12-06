/* SPDX-License-Identifier: MIT */
/* Test builds only (plat/n64/rspbench.c): the resident part of the baked
 * static-sector RSP bench. The back end's batch hook counts the measured
 * frame's polygons and pixels, clears gotsector at the end of the frame
 * before (so that it then holds the measured frame's flood), and at the
 * end of frame RSPBENCH_FRAME runs the bench, code unit `rspbench` (it
 * does not fit the resident image row). */
#ifdef N64
#include <libdragon.h>
#include <string.h>
#include "b64/build.h"
#include "b64/code.h"
#include "b64/limits.h"
#include "plat/n64/gpu.h"
#include "plat/n64/rspbench.h"
#ifndef RSPBENCH_FRAME
#error RSPBENCH_FRAME (the frame to measure) is required
#endif
int32_t rspbench_horizon_q2;
uint32_t rspbench_frame, rspbench_running, rspbench_today_polys, rspbench_today_verts;
float rspbench_today_px;
float rspbench_area(const float *x,const float *y,int n)
{
 float ax[24],ay[24],bx[24],by[24],a=0.0f; int k,i,m;
 for(i=0;i<n && i<24;++i) { ax[i]=x[i]; ay[i]=y[i]; }
 n=i;
 for(k=0;k<4;++k) {
  m=0;
  for(i=0;i<n;++i) {
   int j=(i+1)%n; float pi,pj;
   pi=k==0 ? ax[i] : k==1 ? (float)B64_WIDTH-ax[i] : k==2 ? ay[i] : (float)B64_HEIGHT-ay[i];
   pj=k==0 ? ax[j] : k==1 ? (float)B64_WIDTH-ax[j] : k==2 ? ay[j] : (float)B64_HEIGHT-ay[j];
   if(pi>=0.0f && m<24) { bx[m]=ax[i]; by[m]=ay[i]; ++m; }
   if((pi>=0.0f)!=(pj>=0.0f) && m<24) { float t=pi/(pi-pj); bx[m]=ax[i]+t*(ax[j]-ax[i]); by[m]=ay[i]+t*(ay[j]-ay[i]); ++m; }
  }
  n=m;
  for(i=0;i<n;++i) { ax[i]=bx[i]; ay[i]=by[i]; }
  if(n<3)return 0.0f;
 }
 for(i=0;i<n;++i) { int j=(i+1)%n; a+=ax[i]*ay[j]-ax[j]*ay[i]; }
 return a<0.0f ? -0.5f*a : 0.5f*a;
}
float rspbench_view_area(const b64_gpu_vertex_t *v,int n)
{
 float x[16],y[16]; int i;
 for(i=0;i<n && i<16;++i) {
  float d=(float)v[i].depth;
  x[i]=160.0f+160.0f*(float)v[i].side/d; y[i]=(float)rspbench_horizon_q2*0.25f-153.6f*(float)v[i].up/d;
 }
 return rspbench_area(x,y,i);
}
static void hook(const void *batch,uint32_t bytes,int32_t horizon_q2)
{
 if(rspbench_running)return;
 rspbench_horizon_q2=horizon_q2;
 if(bytes) {
  const uint8_t *p=batch; uint32_t at=0;
  if(rspbench_frame!=RSPBENCH_FRAME)return;
  while(at+8u<=bytes) {
   uint32_t n=(uint32_t)p[at+3];
   if(!n) { at+=8u+8u*(uint32_t)p[at+1]; continue; }   /* RDP commands (rsp_gpu.S raw record) */
   if(n<3u || n>16u)break;
   rspbench_today_px+=rspbench_view_area((const b64_gpu_vertex_t *)(const void *)(p+at+8u),(int)n); ++rspbench_today_polys; rspbench_today_verts+=n;
   at+=(8u+20u*n+7u)&~7u;
  }
  return;
 }
 if(rspbench_frame+1u==RSPBENCH_FRAME && gotsector)memset(gotsector,0,(size_t)bitmap_size(numsectors));
 if(rspbench_frame==RSPBENCH_FRAME) { rspbench_running=1; code_run("rspbench",0); rspbench_running=0; }
 ++rspbench_frame;
}
static void __attribute__((constructor)) rspbench_install(void) { b64_gpu_batch_hook=hook; }
#else
typedef int b64_rspbench_hook_cart_only;
#endif
