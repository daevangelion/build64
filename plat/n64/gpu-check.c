/* SPDX-License-Identifier: MIT */
/* Scene-test source: the RSP projection (plat/n64/rsp_gpu.S) against the
 * CPU projection it replaced (plat/n64/gpu.c at 58d946c, single-precision
 * float), vertex by vertex, on the cart. Not part of any normal build:
 *
 *   B64_SCENE_TEST_SOURCES=plat/n64/gpu-check.c test/run/scene.sh --ares \
 *     test/scenes/m1-e1m1.route   (any scene that draws)
 *
 * Every batch the back end queues is first sent to the overlay's check
 * command (projected, the triangle routine's vertices written to RDRAM, no
 * triangles) and compared with the float path's x, y, z, w and 1/w. Every
 * 40th frame one cumulative line:
 *   gpu-check: frames=F vertices=V x=N/D y=N/D z=N/D w=N/D iw=N/D bad=B controls=C/1
 * N vertices differing in the field, D the largest difference (quarter
 * pixels for x, y; depth-buffer units for z; 16.16 units for w, 1/w); B
 * records that are not polygons. The control: the first batch once more
 * with the horizon 4 quarter pixels lower, which the comparison must see
 * as a y difference of at least 3 at every vertex not held at the screen
 * limits. The host build compiles this to nothing. */
#ifdef N64
#include <libdragon.h>
#include "b64/gpu.h"
#include "b64/limits.h"
#include "engine/core/log.h"
#include "plat/n64/gpu.h"
#define MAX_VERTS 52u   /* at least B64_RSP_GPU_BATCH / 20; 24 x 52 is whole cache lines */
static uint8_t result[MAX_VERTS*24u] __attribute__((aligned(16)));
static struct { uint32_t n, max; } field[5];
static uint32_t frames, vertices, bad, controls, control_tried;
static const struct { int32_t a; int64_t b; } band[3]={{4681,37449},{18139,898779},{32784,8396800}};
static inline int32_t floor_of(float x)
{
 float f; int32_t r;
 __asm__("floor.w.s %0,%1" : "=f"(f) : "f"(x));
 __asm__("mfc1 %0,%1" : "=r"(r) : "f"(f));
 return r;
}
/* The float path's values of one vertex (gpu.c at 58d946c, b64_gpu_poly). */
static void cpu_vertex(const b64_gpu_vertex_t *v,uint32_t nearest,unsigned k,int decal,int32_t horizon_q2,int32_t out[5])
{
 float near_q16=(float)nearest*65536.0f,reach=65536.0f/(float)nearest;
 float band_b=(float)band[k].b*(decal ? 16.0f*128.0f/127.0f : 16.0f),band_a=(float)band[k].a,horizon=(float)horizon_q2;
 float depth=(float)v->depth,inverse=1.0f/depth,x,y,z,w,inverse_w;
 x=(float)(B64_WIDTH*2)+(float)(B64_GPU_FOCAL_X*4)*(float)v->side*inverse;
 y=horizon-614.4f*(float)v->up*inverse;
 if(x<-32767.0f)x=-32767.0f;
 if(x>32767.0f)x=32767.0f;
 if(y<-32767.0f)y=-32767.0f;
 if(y>32767.0f)y=32767.0f;
 z=band_a-band_b*inverse;
 w=depth*reach; inverse_w=near_q16*inverse;
 if(z<0.0f)z=0.0f;
 if(z>32767.0f)z=32767.0f;
 if(w<65536.0f)w=65536.0f;
 out[0]=floor_of(x); out[1]=floor_of(y); out[2]=(int32_t)z; out[3]=(int32_t)w; out[4]=(int32_t)inverse_w;
}
static void rsp_check(const void *batch,uint32_t bytes,int32_t horizon_q2)
{
 rspq_write(b64_gpu_overlay,B64_RSP_GPU_CHECK,PhysicalAddr(batch),bytes,PhysicalAddr(result),(uint32_t)(uint16_t)horizon_q2);
 b64_gpu_rsp_wait();
 data_cache_hit_invalidate(result,sizeof(result));
}
static int32_t get16(const uint8_t *p) { return (int16_t)((uint16_t)p[0]<<8|p[1]); }
static int32_t get32(const uint8_t *p) { return (int32_t)((uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]); }
/* Compare the batch's vertices with `result` into the totals; with
 * `control`, count instead the vertices whose y moved by 3 or more and
 * return whether every one not held at the screen limits did. */
static int compare(const uint8_t *batch,uint32_t bytes,int32_t horizon_q2,int control)
{
 uint32_t at=0,r=0,moved=0,unheld=0;
 while(at<bytes) {
  uint32_t head=(uint32_t)get32(batch+at),nearest=(uint32_t)get32(batch+at+4),n=head&255u,i;
  const b64_gpu_vertex_t *v=(const b64_gpu_vertex_t *)(const void *)(batch+at+8);
  if(!n) { at+=8u+8u*((head>>16)&255u); continue; }   /* RDP commands (rsp_gpu.S raw record) */
  if(n<3 || n>B64_GPU_POLY_MAX || nearest<B64_GPU_NEAR*8u || r+n>MAX_VERTS) { ++bad; return 0; }
  for(i=0;i<n;++i,++r) {
   int32_t cpu[5],rsp[5]; unsigned f;
   cpu_vertex(&v[i],nearest,(head>>16)&3u,(head>>8)&1u,horizon_q2,cpu);
   rsp[0]=get16(result+24u*r); rsp[1]=get16(result+24u*r+2); rsp[2]=get16(result+24u*r+4);
   rsp[3]=get32(result+24u*r+16); rsp[4]=get32(result+24u*r+20);
   if(control) {
    if(cpu[1]>-32760 && cpu[1]<32760) { ++unheld; moved+=rsp[1]-cpu[1]>=3 || cpu[1]-rsp[1]>=3; }
    continue;
   }
   ++vertices;
   for(f=0;f<5;++f) {
    uint32_t d=(uint32_t)(rsp[f]>cpu[f] ? rsp[f]-cpu[f] : cpu[f]-rsp[f]);
    if(d) { ++field[f].n; if(d>field[f].max)field[f].max=d; }
   }
  }
  at+=(8u+20u*n+7u)&~7u;
 }
 return unheld && moved==unheld;
}
static void hook(const void *batch,uint32_t bytes,int32_t horizon_q2)
{
 if(!bytes) {
  if(++frames%40u==0u)
   log_printf("gpu-check: frames=%lu vertices=%lu x=%lu/%lu y=%lu/%lu z=%lu/%lu w=%lu/%lu iw=%lu/%lu bad=%lu controls=%lu/1\n",
              (unsigned long)frames,(unsigned long)vertices,(unsigned long)field[0].n,(unsigned long)field[0].max,
              (unsigned long)field[1].n,(unsigned long)field[1].max,(unsigned long)field[2].n,(unsigned long)field[2].max,
              (unsigned long)field[3].n,(unsigned long)field[3].max,(unsigned long)field[4].n,(unsigned long)field[4].max,
              (unsigned long)bad,(unsigned long)controls);
  return;
 }
 if(!control_tried) {
  control_tried=1;
  rsp_check(batch,bytes,horizon_q2+4);
  controls+=(uint32_t)compare(batch,bytes,horizon_q2,1);
 }
 rsp_check(batch,bytes,horizon_q2);
 compare(batch,bytes,horizon_q2,0);
}
static void __attribute__((constructor)) gpu_check_install(void) { b64_gpu_batch_hook=hook; }
#else
typedef int b64_gpu_check_cart_only;
#endif
