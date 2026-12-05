/* SPDX-License-Identifier: MIT */
/* Scene-test source (architecture D25, gate 1): an RSP microbenchmark of a
 * baked static-sector path. Not part of any normal build:
 *
 *   make rom B64_SCENE_TEST_SOURCES=plat/n64/rspbench.c RSPBENCH_FRAME=F ...
 *
 * Code unit `rspbench`, run by plat/n64/rspbench-hook.c at the end of frame
 * F (0-based renders): the frame's visible sectors (the flood's, from
 * gotsector, cleared at the end of frame F - 1) are baked on the CPU into
 * chunks of plat/n64/rsp_bake.S (whole floors, ceilings and
 * wall parts; 16-bit offsets from a chunk origin) in the top of the tile
 * cache's texel arena (its tables are below it; the texels it held are
 * garbage afterwards: the scene should end a frame later; the cache's drop
 * is code unit mapload's, which this unit may not call), then:
 *   precision  every vertex through rsp_bake.S's check mode against the
 *              renderer's integer view transform (side, up, depth exact?)
 *              and, where it lies inside the view volume, against
 *              rsp_gpu.S's projection of the same view-space vertex
 *              (screen x, y in quarter pixels, depth z): counts and maxima;
 *   real       the chunks drawn (both cull modes), rsp_bakeclip.S on the
 *              clip list, the pieces projected by rsp_gpu.S's check
 *              command (its projection; their triangle setups are priced
 *              at the measured drawn-triangle cost),
 *              RSP clock counts per category and CPU wall time;
 *   synthetic  lists of only drawn, culled, rejected, near-clipped and
 *              band-cut triangles, and of vertices only;
 *   switches   wall time of rspq overlay switches between this overlay,
 *              rsp_gpu.S and rdpq's;
 *   fill       screen pixels of the drawn triangles (clipped to the
 *              screen) against the frame's own polygons.
 * Every result is a `rspbench:` log line. The texture is whatever the frame
 * left in TMEM (the triangles sample it; the bench does not look). The
 * host build compiles this to nothing. */
#ifdef N64
#include <libdragon.h>
#include <string.h>
#include "b64/gpu.h"
#include "b64/mem.h"
#include "b64/build.h"
#include "b64/tiles.h"
#include "b64/io.h"
#include "b64/limits.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/render/rintern.h"
#include "plat/n64/gpu.h"
#include "plat/n64/rspbench.h"
/* Every line flushed at once: the bench writes more than a frame's log ring. */
#define say(...) do { log_printf(__VA_ARGS__); log_flush(); } while(0)
DEFINE_RSP_UCODE(rsp_bake);
DEFINE_RSP_UCODE(rsp_bakeclip);
/* The overlays' images sit in this unit's read-only data (mapped, so not
 * DMA-able): registered from copies in RDRAM. */
static rsp_ucode_t bake_copy, clip_copy;
enum { CMD_VIEW, CMD_DRAW, CMD_STATS, CMD_STAMP, CMD_CLIP };
enum { F_N = 1, F_L = 2, F_R = 4, F_T = 8, F_B = 16, F_F = 32, F_B1 = 64, F_B2 = 128 };
enum { S_VERTS, S_TRIS, S_DRAWN, S_CULLED, S_REJECT, S_CLIPPED, S_6, S_CVERT, S_CDRAW, S_CCULL, S_CREJ, S_CCLIP, S_CTOTAL, S_CMDS };
#define MAXV 32u
#define CHECK_BYTES (24u*MAXV+4u*96u+160u+2u*MAXV)
#define REGION (896u*1024u)     /* at most; the arena's top */
typedef struct { int32_t x, y, z; int16_t s, t; int8_t shade; } bv_t;
typedef struct {
 uint8_t *data;          /* the chunk as rsp_bake.S reads it */
 const uint8_t *bright;  /* the colours of its lookup's 64 levels */
 int32_t ox, oy, oz, vis;
 uint16_t bytes;
 uint8_t nv, nt;
} chunk_t;
static uint32_t ovl_s, ovl_c;
static int32_t horizon_q2;
static uint8_t *mem; static uint32_t mem_used, mem_room;
static chunk_t *chunks; static uint32_t nchunks;
static bv_t cv[MAXV]; static uint8_t ctri[MAXV][3]; static uint32_t cnv, cnt;
static const uint8_t *cbright; static int32_t cvis; static int csect=-1;
static uint32_t baked_v, baked_t, too_large, split_flats, sectors_baked, polys_baked;
static void *carve(uint32_t bytes)
{
 void *p=mem+mem_used;
 mem_used+=(bytes+15u)&~15u;
 if(mem_used>mem_room)sys_error("rspbench: region of %lu bytes full",(unsigned long)mem_room);
 return p;
}
static uint32_t swap16(int32_t v) { return (uint32_t)v<<16|(uint32_t)v>>16; }
static void ucode_copy(const rsp_ucode_t *from,rsp_ucode_t *to)
{
 uint32_t code=(uint32_t)((uint8_t *)from->code_end-from->code),data=(uint32_t)((uint8_t *)from->data_end-from->data);
 uint32_t meta=(uint32_t)((uint8_t *)from->meta_end-from->meta);
 *to=*from;
 to->code=carve(code); memcpy(to->code,from->code,code); to->code_end=to->code+code;
 to->data=carve(data); memcpy(to->data,from->data,data); to->data_end=(uint8_t *)to->data+data;
 to->meta=carve(meta); memcpy(to->meta,from->meta,meta); to->meta_end=to->meta+meta;
 data_cache_hit_writeback(to->code,code); data_cache_hit_writeback(to->data,data); data_cache_hit_writeback(to->meta,meta);
}
static int32_t get16(const uint8_t *p) { return (int16_t)((uint16_t)p[0]<<8|p[1]); }
static uint32_t getu16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
static int32_t get32(const uint8_t *p) { return (int32_t)((uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]); }
static int32_t zof(const uint8_t *b) { return (int32_t)(getu16(b+48)<<16|getu16(b+32)); }
static void put16(uint8_t *p,int32_t v) { p[0]=(uint8_t)((uint32_t)v>>8); p[1]=(uint8_t)v; }
/* ---- the chunk builder */
static void chunk_close(void)
{
 chunk_t *c; uint8_t *d; uint32_t blocks,i,bytes;
 if(!cnv) { cnt=0; return; }
 c=&chunks[nchunks++];
 if(nchunks>2048u)sys_error("rspbench: chunks");
 blocks=(cnv+7u)/8u; bytes=(16u+blocks*112u+cnt*3u+7u)&~7u;
 d=carve(bytes); memset(d,0,bytes);
 c->data=d; c->bytes=(uint16_t)bytes; c->nv=(uint8_t)cnv; c->nt=(uint8_t)cnt;
 c->ox=cv[0].x; c->oy=cv[0].y; c->oz=cv[0].z; c->bright=cbright; c->vis=cvis;
 d[0]=(uint8_t)cnv; d[1]=(uint8_t)cnt;
 for(i=0;i<cnv;++i) {
  uint8_t *b=d+16u+(i>>3)*112u+(i&7u)*2u; int32_t z=cv[i].z-c->oz;
  put16(b,cv[i].x-c->ox); put16(b+16,cv[i].y-c->oy); put16(b+32,z); put16(b+48,z>>16);
  put16(b+64,cv[i].shade); put16(b+80,cv[i].s); put16(b+96,cv[i].t);
 }
 memcpy(d+16u+blocks*112u,ctri,cnt*3u);
 baked_v+=cnv; baked_t+=cnt;
 cnv=cnt=0;
}
static int fits(const bv_t *a,const bv_t *o)
{
 int32_t dx=a->x-o->x,dy=a->y-o->y;
 return dx>=-32767 && dx<=32767 && dy>=-32767 && dy<=32767;
}
/* A convex polygon of n vertices (front face by front: Q4 world units,
 * x, y x 16, z as is), wound so that its normal points to the front. */
static void add_poly(bv_t *p,int n,const int64_t front[3],int sect,const uint8_t *bright,int32_t vis,int dedupe)
{
 int64_t nx=0,ny=0,nz=0; int i,k; uint8_t idx[16];
 if(n>16) { ++too_large; return; }
 for(i=0;i<n;++i) {
  const bv_t *a=&p[i],*b=&p[(i+1)%n];
  int64_t ay=16*(int64_t)a->y,az=a->z,ax=16*(int64_t)a->x,by=16*(int64_t)b->y,bz=b->z,bx=16*(int64_t)b->x;
  nx+=(ay-by)*(az+bz); ny+=(az-bz)*(ax+bx); nz+=(ax-bx)*(ay+by);
 }
 if(!nx && !ny && !nz)return;
 if(nx*front[0]+ny*front[1]+nz*front[2]<0)
  for(i=0;i<n/2;++i) { bv_t t=p[i]; p[i]=p[n-1-i]; p[n-1-i]=t; }
 for(i=1;i<n;++i)if(!fits(&p[i],&p[0])) { ++too_large; return; }
 if(cnv && (sect!=csect || bright!=cbright || cnv+(uint32_t)n>MAXV || cnt+(uint32_t)n-2u>MAXV))chunk_close();
 if(cnv)for(i=0;i<n;++i)if(!fits(&p[i],&cv[0])) { chunk_close(); break; }
 csect=sect; cbright=bright; cvis=vis;
 for(i=0;i<n;++i) {
  for(k=0;dedupe && k<(int)cnv;++k)
   if(cv[k].x==p[i].x && cv[k].y==p[i].y && cv[k].z==p[i].z && cv[k].s==p[i].s && cv[k].t==p[i].t && cv[k].shade==p[i].shade)break;
  if(!dedupe || k==(int)cnv)cv[k=(int)cnv++]=p[i];
  idx[i]=(uint8_t)k;
 }
 for(i=1;i+1<n;++i) { ctri[cnt][0]=idx[0]; ctri[cnt][1]=idx[i]; ctri[cnt][2]=idx[i+1]; ++cnt; }
 ++polys_baked;
}
/* A floor or ceiling polygon wider than the offsets' range: halved along
 * its longer axis (the cut's points at integer positions, both halves
 * sharing them; their heights from the slope there), each half again
 * until it fits. */
static void add_flat(bv_t *p,int n,const int64_t front[3],int sect,int ceiling,const uint8_t *bright,int32_t vis,int depth)
{
 int32_t x0=p[0].x,x1=p[0].x,y0=p[0].y,y1=p[0].y,i,side;
 for(i=1;i<n;++i) { if(p[i].x<x0)x0=p[i].x; if(p[i].x>x1)x1=p[i].x; if(p[i].y<y0)y0=p[i].y; if(p[i].y>y1)y1=p[i].y; }
 if((x1-x0<=32767 && y1-y0<=32767) || depth>8) { add_poly(p,n,front,sect,bright,vis,1); return; }
 for(side=0;side<2;++side) {
  bv_t q[24]; int m=0; int vx=x1-x0>=y1-y0; int32_t cut=vx ? x0+(x1-x0)/2 : y0+(y1-y0)/2;
  for(i=0;i<n && m<22;++i) {
   const bv_t *a=&p[i],*b=&p[(i+1)%n];
   int32_t da=(vx ? a->x : a->y)-cut,db=(vx ? b->x : b->y)-cut;
   int ina=side ? da>=0 : da<=0,inb=side ? db>=0 : db<=0;
   if(ina)q[m++]=*a;
   if(ina!=inb && da!=0 && db!=0) {
    bv_t *o=&q[m++];
    if(vx) { o->x=cut; o->y=a->y+(int32_t)(((int64_t)(b->y-a->y)*(cut-a->x))/(b->x-a->x)); }
    else { o->y=cut; o->x=a->x+(int32_t)(((int64_t)(b->x-a->x)*(cut-a->y))/(b->y-a->y)); }
    o->z=ceiling ? getceilzofslope((int16_t)sect,o->x,o->y) : getflorzofslope((int16_t)sect,o->x,o->y);
    o->s=(int16_t)((o->x&255)*32); o->t=(int16_t)((o->y&255)*32); o->shade=a->shade;
   }
  }
  if(m>=3) { ++split_flats; add_flat(q,m,front,sect,ceiling,bright,vis,depth+1); }
 }
}
static void wall_quad(int sect,const walltype *a,const walltype *b,int32_t ta,int32_t tb,int32_t ba,int32_t bb,const int64_t front[3],int32_t vis)
{
 bv_t q[4]; int32_t dx=b->x-a->x,dy=b->y-a->y,len=0,i;
 if(ta>=ba && tb>=bb)return;
 while((int64_t)len*len<(int64_t)dx*dx+(int64_t)dy*dy && len<256)++len;
 q[0]=(bv_t){a->x,a->y,ta,0,0,a->shade}; q[1]=(bv_t){b->x,b->y,tb,(int16_t)(len*32),0,a->shade};
 q[2]=(bv_t){b->x,b->y,bb,(int16_t)(len*32),0,a->shade}; q[3]=(bv_t){a->x,a->y,ba,0,0,a->shade};
 for(i=0;i<4;++i) { int32_t h=(q[i].z-(i<2 ? (i ? tb : ta) : (i==2 ? tb : ta)))>>8; q[i].t=(int16_t)((h<0 ? 0 : h>255 ? 255 : h)*32); }
 add_poly(q,4,front,sect,b64_tiles_shade(a->pal),vis,0);
}
static void bake_sector(int sect)
{
 const sectortype *s=&sector[sect]; const b64_map_t *map=rf.map; int32_t vis=r_sector_vis(sect),w,k;
 for(k=0;k<2;++k) {
  int64_t front[3]={0,0,k ? 1 : -1}; uint32_t at,end,count,i;
  if((k ? s->ceilingstat : s->floorstat)&CSTAT_SECTOR_PARALLAX)continue;
  for(at=map->polyfirst[sect],end=map->polyfirst[sect+1];at<end;at+=count) {
   bv_t p[16];
   count=map->polywide ? ((const uint16_t *)(const void *)map->polys)[at] : map->polys[at];
   ++at;
   for(i=0;i<count && i<16;++i) {
    uint32_t idx=map->polywide ? ((const uint16_t *)(const void *)map->polys)[at+i] : map->polys[at+i];
    const walltype *wl=&wall[s->wallptr+(int32_t)idx];
    p[i].x=wl->x; p[i].y=wl->y;
    p[i].z=k ? getceilzofslope((int16_t)sect,wl->x,wl->y) : getflorzofslope((int16_t)sect,wl->x,wl->y);
    p[i].s=(int16_t)((wl->x&255)*32); p[i].t=(int16_t)((wl->y&255)*32); p[i].shade=k ? s->ceilingshade : s->floorshade;
   }
   add_flat(p,(int)(count<16u ? count : 16u),front,sect,k,b64_tiles_shade(k ? s->ceilingpal : s->floorpal),vis,0);
  }
 }
 for(w=s->wallptr;w<s->wallptr+s->wallnum;++w) {
  const walltype *a=&wall[w],*b=&wall[a->point2]; int64_t front[3]; int32_t ca,fa,cb,fb;
  int32_t nx=-(b->y-a->y),ny=b->x-a->x,l=(nx<0 ? -nx : nx)>(ny<0 ? -ny : ny) ? (nx<0 ? -nx : nx) : (ny<0 ? -ny : ny);
  if(!l)continue;
  { int32_t mx=(a->x+b->x)/2+nx*4/l,my=(a->y+b->y)/2+ny*4/l;
    int in=inside(mx,my,(int16_t)sect)==1;
    front[0]=in ? nx : -nx; front[1]=in ? ny : -ny; front[2]=0; }
  getzsofslope((int16_t)sect,a->x,a->y,&ca,&fa); getzsofslope((int16_t)sect,b->x,b->y,&cb,&fb);
  if(a->nextsector<0) { wall_quad(sect,a,b,ca,cb,fa,fb,front,vis); continue; }
  {
   const sectortype *n=&sector[a->nextsector]; int32_t nca,nfa,ncb,nfb;
   getzsofslope(a->nextsector,a->x,a->y,&nca,&nfa); getzsofslope(a->nextsector,b->x,b->y,&ncb,&nfb);
   if((nca>ca || ncb>cb) && !((s->ceilingstat&n->ceilingstat)&CSTAT_SECTOR_PARALLAX))wall_quad(sect,a,b,ca,cb,nca,ncb,front,vis);
   if((nfa<fa || nfb<fb) && !((s->floorstat&n->floorstat)&CSTAT_SECTOR_PARALLAX))wall_quad(sect,a,b,nfa,nfb,fa,fb,front,vis);
   if(a->cstat&CSTAT_WALL_MASKED)wall_quad(sect,a,b,ca>nca ? ca : nca,cb>ncb ? cb : ncb,fa<nfa ? fa : nfa,fb<nfb ? fb : nfb,front,vis);
  }
 }
 chunk_close();
 ++sectors_baked;
}
/* ---- the renderer's view transform of a world point */
static void view_of(int32_t x,int32_t y,int32_t z,int32_t *side,int32_t *up,int32_t *depth)
{
 int64_t X=(int64_t)(x-rf.view.x)*16,Y=(int64_t)(y-rf.view.y)*16;
 *depth=(int32_t)((rf.cosine*X+rf.sine*Y)>>14); *side=(int32_t)((rf.cosine*Y-rf.sine*X)>>14); *up=-(z-rf.view.z);
}
static void draw_chunk(const chunk_t *c,uint32_t mode,void *check)
{
 int64_t tx=(int64_t)(c->ox-rf.view.x)*16,ty=(int64_t)(c->oy-rf.view.y)*16;
 int64_t dn=rf.cosine*tx+rf.sine*ty,sn=rf.cosine*ty-rf.sine*tx,qd=dn>>14,qs=sn>>14;
 int32_t rd=(int32_t)(dn-(qd<<14)),rs=(int32_t)(sn-(qs<<14)),u0=rf.view.z-c->oz;
 rspq_write(ovl_s,CMD_DRAW,PhysicalAddr(c->data),(uint32_t)c->bytes|mode<<16,PhysicalAddr(c->bright),
            check ? PhysicalAddr(check) : 0u,swap16((int32_t)qd),swap16((int32_t)qs),(uint32_t)(rd>>4)<<16|(uint32_t)(rs>>4),swap16(u0),(uint32_t)(2*c->vis));
}
static void set_view(void)
{
 rspq_write(ovl_s,CMD_VIEW,(uint32_t)(uint16_t)horizon_q2,(uint32_t)rf.cosine<<16|(uint16_t)rf.sine,swap16(rf.far_q4+1),swap16(rf.fog_q4),(uint32_t)rf.fog_k);
}
static uint32_t *stats_buf, *stats_zero;
static void stats_read(uint32_t out[16])
{
 rspq_write(ovl_s,CMD_STATS,PhysicalAddr(stats_buf),PhysicalAddr(stats_zero));
 b64_gpu_rsp_wait();
 data_cache_hit_invalidate(stats_buf,64);
 memcpy(out,stats_buf,64);
}
/* ---- precision: every vertex of every chunk */
static b64_gpu_vertex_t *gbatch; static uint8_t *gresult; static int16_t (*gexpect)[3];
static uint32_t gn, gbytes, grec_at, grec_n, grec_band;
static int32_t grec_near;
static uint32_t cmp_n[3], cmp_max[3], cmp_vertices, xform_bad, xform_n;
static uint8_t *gbatch_bytes;
static void g_close_record(void)
{
 uint8_t *h=gbatch_bytes+grec_at;
 if(!grec_n)return;
 while(grec_n<3u) { memcpy(h+8u+20u*grec_n,h+8u+20u*(grec_n-1u),20); memcpy(gexpect[gn],gexpect[gn-1u],6); ++gn; ++grec_n; }
 ((uint32_t *)(void *)h)[0]=grec_n|grec_band<<16; ((uint32_t *)(void *)h)[1]=(uint32_t)grec_near;
 gbytes=(grec_at+8u+20u*grec_n+7u)&~7u; grec_n=0;
}
static void g_run(void)
{
 uint32_t i;
 g_close_record();
 if(!gbytes)return;
 data_cache_hit_writeback(gbatch_bytes,gbytes);
 rspq_write(b64_gpu_overlay,B64_RSP_GPU_CHECK,PhysicalAddr(gbatch_bytes),gbytes,PhysicalAddr(gresult),(uint32_t)(uint16_t)horizon_q2);
 b64_gpu_rsp_wait();
 data_cache_hit_invalidate(gresult,24u*64u);
 for(i=0;i<gn;++i) {
  int32_t got[3]={get16(gresult+24u*i),get16(gresult+24u*i+2u),get16(gresult+24u*i+4u)}; int f;
  ++cmp_vertices;
  for(f=0;f<3;++f) {
   uint32_t d=(uint32_t)(got[f]>gexpect[i][f] ? got[f]-gexpect[i][f] : gexpect[i][f]-got[f]);
   if(d) { ++cmp_n[f]; if(d>cmp_max[f])cmp_max[f]=d; }
  }
 }
 gn=gbytes=grec_at=grec_n=0;
}
static void g_add(int32_t side,int32_t up,int32_t depth,const uint8_t *vout)
{
 uint32_t band=depth<1024 ? 0u : depth<8192 ? 1u : 2u; uint8_t *v;
 if(grec_n && (band!=grec_band || grec_n==16u)) { g_close_record(); grec_at=gbytes; }
 if(!grec_n) {
  if(grec_at+8u+20u*16u>1024u) { g_run(); }
  grec_band=band; grec_near=depth;
 }
 if(depth<grec_near)grec_near=depth;
 v=gbatch_bytes+grec_at+8u+20u*grec_n;
 ((int32_t *)(void *)v)[0]=side; ((int32_t *)(void *)v)[1]=up; ((int32_t *)(void *)v)[2]=depth;
 memset(v+12,0,4); v[16]=v[17]=v[18]=v[19]=255;
 gexpect[gn][0]=(int16_t)get16(vout); gexpect[gn][1]=(int16_t)get16(vout+2); gexpect[gn][2]=(int16_t)get16(vout+4);
 ++gn; ++grec_n;
}
/* the expected class of each triangle and the fill of the drawable front faces */
static uint32_t exp_reject, exp_clip, exp_clip_band, exp_clip_near, exp_draw, exp_front, exp_side_ok;
static float fill_px;
static void precision(uint8_t *check)
{
 uint32_t k,i; int64_t cx=16*(int64_t)rf.view.x,cy=16*(int64_t)rf.view.y,cz=rf.view.z;
 for(k=0;k<nchunks;++k) {
  const chunk_t *c=&chunks[k]; const uint8_t *tri=c->data+16u+((c->nv+7u)/8u)*112u; uint32_t flags[MAXV];
  draw_chunk(c,1u,check);
  b64_gpu_rsp_wait();
  data_cache_hit_invalidate(check,CHECK_BYTES);
  for(i=0;i<c->nv;++i) {
   const uint8_t *b=c->data+16u+(i>>3)*112u+(i&7u)*2u,*r=check+24u*MAXV+(i>>3)*96u+(i&7u)*2u;
   int32_t x=c->ox+get16(b),y=c->oy+get16(b+16),z=c->oz+(int32_t)(getu16(b+48)<<16|getu16(b+32)),side,up,depth;
   int32_t rd=(int32_t)(getu16(r+16)<<16|getu16(r)),rs=(int32_t)(getu16(r+48)<<16|getu16(r+32)),ru=(int32_t)(getu16(r+80)<<16|getu16(r+64));
   view_of(x,y,z,&side,&up,&depth);
   ++xform_n; xform_bad+=rd!=depth || rs!=side || ru!=up;
   flags[i]=getu16(check+24u*i+6u);
   if(!(flags[i]&0x1F40u))g_add(side,up,depth,check+24u*i);
  }
  for(i=0;i<c->nt;++i) {
   uint32_t a=tri[3*i],b=tri[3*i+1],d=tri[3*i+2],and=flags[a]&flags[b]&flags[d],or=flags[a]|flags[b]|flags[d];
   if(and&0x1F40u) { ++exp_reject; continue; }
   if((or&0x1F00u) || ((or^and)&0xC000u)) { ++exp_clip; exp_clip_band+=!(or&0x1F00u); exp_clip_near+=(or&0x100u)!=0; continue; }
   ++exp_draw;
   {
    const uint8_t *p0=c->data+16u+(a>>3)*112u+(a&7u)*2u,*p1=c->data+16u+(b>>3)*112u+(b&7u)*2u,*p2=c->data+16u+(d>>3)*112u+(d&7u)*2u;
    int64_t z0=c->oz+zof(p0),z1=c->oz+zof(p1),z2=c->oz+zof(p2);
    int64_t x0=16*((int64_t)c->ox+get16(p0)),y0=16*((int64_t)c->oy+get16(p0+16));
    int64_t ux=16*(get16(p1)-get16(p0)),uy=16*(get16(p1+16)-get16(p0+16)),uz=z1-z0;
    int64_t vx=16*(get16(p2)-get16(p0)),vy=16*(get16(p2+16)-get16(p0+16)),vz=z2-z0;
    int64_t nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
    float sx[3],sy[3]; uint32_t j,ids[3]={a,b,d}; float sa;
    for(j=0;j<3;++j) { sx[j]=(float)get16(check+24u*ids[j])*0.25f; sy[j]=(float)get16(check+24u*ids[j]+2u)*0.25f; }
    sa=(sx[1]-sx[0])*(sy[2]-sy[0])-(sx[2]-sx[0])*(sy[1]-sy[0]);
    if(nx*(cx-x0)+ny*(cy-y0)+nz*(cz-z0)>0) { ++exp_front; exp_side_ok+=sa<0.0f; fill_px+=rspbench_area(sx,sy,3); }
    else exp_side_ok+=sa>0.0f;
   }
  }
 }
 g_run();
}
/* ---- runs */
static uint32_t *clip_list, *clip_out, *stamps, *cstats;
/* mode: rsp_bake.S's Draw mode (2: the triangle routine culls back faces
 * with v0 = 1; 20, 28: rsp_bake.S's own screen-space test first) */
static uint32_t run(const chunk_t *list,uint32_t n,uint32_t mode,uint32_t st[16])
{
 uint32_t t0,t1,k; uint32_t dummy[16];
 stats_read(dummy);
 set_view();
 rspq_write(ovl_s,CMD_CLIP,PhysicalAddr(clip_list));
 b64_gpu_rsp_wait();
 t0=TICKS_READ();
 for(k=0;k<n;++k)draw_chunk(&list[k],mode,NULL);
 rspq_flush();
 b64_gpu_rsp_wait();
 t1=TICKS_READ();
 rspq_write(ovl_s,CMD_CLIP,0u);
 stats_read(st);
 return (uint32_t)TICKS_TO_US((uint64_t)(t1-t0));
}
/* The clip list through rsp_bakeclip.S; its pieces' projection through
 * rsp_gpu.S's check command (as many 1 KiB batches as they fill, between two
 * clock stamps of this overlay: two overlay switches included). Returns the
 * clip cycles; *g the projection's cycles. */
static uint32_t clip_out_bytes, clip_pieces, clip_pverts, clip_ptris, clip_front_pieces;
static float clip_px;
static uint8_t *gres;
/* The pieces' view-space winding: the view transform reverses orientation
 * (side, up, depth from x, y, z has determinant -(c^2 + s^2)), so a front
 * face (camera on its normal's side in the world) has (v1 - v0) x (v2 - v0)
 * . v0 > 0 in view space; only front pieces' triangles are counted (a back
 * piece needs no setup: the clipper can drop it). */
static uint32_t run_clip(uint32_t *g_cycles)
{
 uint32_t at,end,cycles,first; uint8_t *o;
 data_cache_hit_writeback_invalidate(clip_out,16);
 rspq_write(ovl_c,0,PhysicalAddr(clip_list),PhysicalAddr(clip_out),PhysicalAddr(cstats));
 b64_gpu_rsp_wait();
 data_cache_hit_invalidate(cstats,32); data_cache_hit_invalidate(clip_out,128u*1024u);
 cycles=cstats[0]; clip_pieces=cstats[2]; clip_pverts=cstats[3];
 clip_out_bytes=clip_out[0]; clip_ptris=0; clip_front_pieces=0; clip_px=0.0f;
 o=(uint8_t *)clip_out+16;
 for(at=0,end=clip_out_bytes;at+8u<=end;) {
  uint32_t n=(uint32_t)get32(o+at)&255u; const b64_gpu_vertex_t *v=(const b64_gpu_vertex_t *)(const void *)(o+at+8u);
  float ax=(float)(v[1].side-v[0].side),ay=(float)(v[1].up-v[0].up),az=(float)(v[1].depth-v[0].depth);
  float bx=(float)(v[2].side-v[0].side),by=(float)(v[2].up-v[0].up),bz=(float)(v[2].depth-v[0].depth);
  float nx=ay*bz-az*by,ny=az*bx-ax*bz,nz=ax*by-ay*bx,dot=nx*(float)v[0].side+ny*(float)v[0].up+nz*(float)v[0].depth;
  if(n<3u || n>16u)break;
  if(dot>0.0f) { clip_ptris+=n-2u; ++clip_front_pieces; clip_px+=rspbench_view_area(v,(int)n); }
  at+=(8u+20u*n+7u)&~7u;
 }
 end=at;
 rspq_write(ovl_s,CMD_STAMP,PhysicalAddr(stamps));
 for(first=at=0;at<end;) {
  uint32_t size=(8u+20u*((uint32_t)get32(o+at)&255u)+7u)&~7u;
  if(at+size-first>1024u) {
   rspq_write(b64_gpu_overlay,B64_RSP_GPU_CHECK,PhysicalAddr(o+first),at-first,PhysicalAddr(gres),(uint32_t)(uint16_t)horizon_q2);
   first=at;
  }
  at+=size;
 }
 if(at>first)rspq_write(b64_gpu_overlay,B64_RSP_GPU_CHECK,PhysicalAddr(o+first),at-first,PhysicalAddr(gres),(uint32_t)(uint16_t)horizon_q2);
 rspq_write(ovl_s,CMD_STAMP,PhysicalAddr(stamps+2));
 b64_gpu_rsp_wait();
 data_cache_hit_invalidate(stamps,16);
 *g_cycles=(stamps[2]-stamps[0])&0xffffffu;
 return cycles;
}
static void log_run(const char *name,uint32_t us,const uint32_t *s,uint32_t nv,uint32_t nt,uint32_t nchunk)
{
 say("rspbench: %s chunks=%lu verts=%lu tris=%lu drawn=%lu culled=%lu rejected=%lu clipped=%lu cyc_total=%lu cyc_vert=%lu cyc_draw=%lu cyc_cull=%lu cyc_rej=%lu cyc_clip=%lu wall_us=%lu\n",
            name,(unsigned long)nchunk,(unsigned long)nv,(unsigned long)nt,(unsigned long)s[S_DRAWN],(unsigned long)s[S_CULLED],(unsigned long)s[S_REJECT],
            (unsigned long)s[S_CLIPPED],(unsigned long)s[S_CTOTAL],(unsigned long)s[S_CVERT],(unsigned long)s[S_CDRAW],(unsigned long)s[S_CCULL],
            (unsigned long)s[S_CREJ],(unsigned long)s[S_CCLIP],(unsigned long)us);
}
/* ---- synthetic lists: quads at view-space places (Q4), in chunks of 8 quads */
static void synth_point(bv_t *v,int32_t side,int32_t up,int32_t depth)
{
 int64_t X=((int64_t)rf.cosine*depth-(int64_t)rf.sine*side)/16384,Y=((int64_t)rf.sine*depth+(int64_t)rf.cosine*side)/16384;
 v->x=rf.view.x+(int32_t)(X/16); v->y=rf.view.y+(int32_t)(Y/16); v->z=rf.view.z-up; v->s=0; v->t=0; v->shade=8;
}
static uint32_t synth(int kind,uint32_t quads)
{
 uint32_t first=nchunks,q; const uint8_t *bright=b64_tiles_shade(0); int64_t toward[3];
 toward[0]=-(int64_t)rf.cosine; toward[1]=-(int64_t)rf.sine; toward[2]=0;
 csect=-1;
 for(q=0;q<quads;++q) {
  bv_t p[4]; int32_t gx=(int32_t)(q%24u),gy=(int32_t)((q/24u)%16u); int64_t f[3]={toward[0],toward[1],toward[2]};
  if(kind<=2) {   /* facing the camera at 300 units (band 1): drawn; reversed: culled; behind: rejected */
   int32_t d=kind==2 ? -300*16 : 300*16,s0=(gx-12)*16*20,u0=(gy-8)*16*14;
   synth_point(&p[0],s0,u0,d); synth_point(&p[1],s0+16*12,u0,d); synth_point(&p[2],s0+16*12,u0+16*12,d); synth_point(&p[3],s0,u0+16*12,d);
   if(kind==1) { f[0]=-f[0]; f[1]=-f[1]; }
  } else {        /* floor pieces 40 units below the eye: across the near plane (3), across 64 units (4) */
   int32_t s0=(gx-12)*16*(kind==3 ? 1 : 3),d0=kind==3 ? 4*16 : 60*16,d1=kind==3 ? 12*16 : 70*16,u=kind==3 ? -2*16 : -40*16;
   synth_point(&p[0],s0,u,d0); synth_point(&p[1],s0+16*2,u,d0); synth_point(&p[2],s0+16*2,u,d1); synth_point(&p[3],s0,u,d1);
   f[0]=f[1]=0; f[2]=-1;
  }
  if(!(q&7u))chunk_close();
  add_poly(p,4,f,-2-(int)(q/8u),bright,64,0);
 }
 chunk_close();
 return first;
}
static uint32_t synth_vertices(uint32_t chunks_n,uint32_t per)
{
 uint32_t first=nchunks,k,i; const uint8_t *bright=b64_tiles_shade(0);
 for(k=0;k<chunks_n;++k) {
  for(i=0;i<per;++i)synth_point(&cv[i],(int32_t)(i*16*7)-16*100,(int32_t)k*16-16*30,16*(200+(int32_t)i*5));
  cnv=per; cnt=0; cbright=bright; cvis=64; chunk_close();
 }
 return first;
}
/* ---- overlay switches: wall time of n pairs */
static uint32_t pairs(int a,int b,uint32_t n,uint8_t *gb,uint8_t *gr)
{
 uint32_t t0,t1,i;
 b64_gpu_rsp_wait();
 t0=TICKS_READ();
 for(i=0;i<n;++i) {
  int k,which[2]={a,b};
  for(k=0;k<2;++k)
   switch(which[k]) {
   case 0: rspq_write(ovl_s,CMD_STAMP,0u); break;
   case 1: rspq_write(b64_gpu_overlay,B64_RSP_GPU_CHECK,PhysicalAddr(gb),72u,PhysicalAddr(gr),(uint32_t)(uint16_t)horizon_q2); break;
   default: rdpq_set_prim_color(RGBA32(i&255u,0,0,255)); break;
   }
 }
 rspq_flush();
 b64_gpu_rsp_wait();
 t1=TICKS_READ();
 return (uint32_t)TICKS_TO_US((uint64_t)(t1-t0)*1000u);   /* ns */
}
static void bench(void)
{
 b64_mem_stats_t st; uint32_t k,s[16],sreal[2][16],us[2],cull,first_synth,nreal,i; uint8_t *check,*gb,*gr;
 uint32_t pv=0,pt=0;
 horizon_q2=rspbench_horizon_q2;
 b64_gpu_rsp_wait();
 b64_io_drain();
 b64_mem_stats(B64_MEM_tiles,&st);
 {
  b64_tile_stats_t ts;
  b64_tiles_stats(&ts);
  mem_room=ts.arena_bytes<REGION ? ts.arena_bytes&~15u : REGION;
  mem=st.base+((st.budget-mem_room)&~15u); mem_used=0;
  data_cache_hit_writeback_invalidate(mem,mem_room);
 }
 ucode_copy(&rsp_bake,&bake_copy); ucode_copy(&rsp_bakeclip,&clip_copy);
 ovl_s=rspq_overlay_register(&bake_copy); ovl_c=rspq_overlay_register(&clip_copy);
 say("rspbench: frame=%lu view x=%ld y=%ld z=%ld cos=%ld sin=%ld horizon_q2=%ld far_q4=%ld fog_q4=%ld fog_k=%ld special=%ld global_vis=%ld\n",
            (unsigned long)rspbench_frame,(long)rf.view.x,(long)rf.view.y,(long)rf.view.z,(long)rf.cosine,(long)rf.sine,(long)horizon_q2,
            (long)rf.far_q4,(long)rf.fog_q4,(long)rf.fog_k,(long)rf.special,(long)rf.view.visibility);
 chunks=carve(2048u*sizeof(chunk_t)); nchunks=0;
 check=carve(CHECK_BYTES+64u);
 gres=carve(24u*64u); stats_buf=carve(64); stats_zero=carve(64); memset(stats_zero,0,64); data_cache_hit_writeback(stats_zero,64); clip_list=UncachedAddr(carve(96u*1024u)); clip_out=carve(128u*1024u); stamps=carve(16); cstats=carve(32);
 gbatch_bytes=carve(1024); gresult=carve(24u*64u); gexpect=carve(64u*6u); gbatch=(b64_gpu_vertex_t *)(void *)gbatch_bytes;
 gb=carve(80); gr=carve(80);
 /* the visible sectors */
 for(k=0;k<(uint32_t)numsectors;++k)if(gotsector[k>>3]&(1u<<(k&7u)))bake_sector((int)k);
 nreal=nchunks;
 say("rspbench: baked sectors=%lu polys=%lu chunks=%lu verts=%lu tris=%lu too_large=%lu split_flat_pieces=%lu bytes=%lu today polys=%lu verts=%lu px=%lu\n",
            (unsigned long)sectors_baked,(unsigned long)polys_baked,(unsigned long)nchunks,(unsigned long)baked_v,(unsigned long)baked_t,
            (unsigned long)too_large,(unsigned long)split_flats,(unsigned long)mem_used,(unsigned long)rspbench_today_polys,(unsigned long)rspbench_today_verts,
            (unsigned long)rspbench_today_px);
 for(k=0;k<nchunks;++k) {
  data_cache_hit_writeback(chunks[k].data,chunks[k].bytes);
  data_cache_hit_writeback(chunks[k].bright,256);
  if((uintptr_t)chunks[k].bright&7u)sys_error("rspbench: shade table alignment");
 }
 /* the clock's rate: the RSP's count against the CPU's over a long run is in log_run (cyc_total / wall_us) */
 set_view();
 precision(check);
 say("rspbench: precision transform=%lu/%lu exact; projected vertices=%lu x=%lu/%lu y=%lu/%lu z=%lu/%lu (differing/max, quarter pixels, depth units)\n",
            (unsigned long)(xform_n-xform_bad),(unsigned long)xform_n,(unsigned long)cmp_vertices,(unsigned long)cmp_n[0],(unsigned long)cmp_max[0],
            (unsigned long)cmp_n[1],(unsigned long)cmp_max[1],(unsigned long)cmp_n[2],(unsigned long)cmp_max[2]);
 say("rspbench: expected rejected=%lu clipped=%lu (band edges only %lu, near plane %lu) drawable=%lu front=%lu winding_agrees=%lu fill_front_px=%lu\n",
            (unsigned long)exp_reject,(unsigned long)exp_clip,(unsigned long)exp_clip_band,(unsigned long)exp_clip_near,(unsigned long)exp_draw,(unsigned long)exp_front,
            (unsigned long)exp_side_ok,(unsigned long)fill_px);
 /* the real lists, drawn in a textured, shaded, depth-buffered mode */
 rdpq_sync_pipe(); rdpq_sync_tile();
 rdpq_set_mode_standard(); rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE); rdpq_mode_zbuf(true,true); rdpq_mode_persp(true);
 {
  static const uint32_t modes[4]={0u,2u,20u,28u};
  static const char *const names[4]={"real routine-cull0","real routine-cull1","real own-cull0","real own-cull1"};
  uint32_t m,best=2,err=~0u;
  for(m=0;m<4;++m) {
   uint32_t e;
   us[0]=run(chunks,nreal,modes[m],sreal[m&1u]);
   log_run(names[m],us[0],sreal[m&1u],baked_v,baked_t,nreal);
   e=sreal[m&1u][S_DRAWN]>exp_front ? sreal[m&1u][S_DRAWN]-exp_front : exp_front-sreal[m&1u][S_DRAWN];
   if(m>=2 && e<err) { err=e; best=m; }
  }
  cull=modes[best];
 }
 /* the chosen mode: the drawn triangles closest to the front faces counted on the CPU */
 us[0]=run(chunks,nreal,cull,s);
 log_run("real",us[0],s,baked_v,baked_t,nreal);
 {
  uint32_t gcyc,ccyc=run_clip(&gcyc);
  say("rspbench: real clip triangles=%lu clip_cycles=%lu pieces=%lu piece_verts=%lu out_bytes=%lu front_pieces=%lu front_piece_tris=%lu g_check_cycles=%lu clip_front_px=%lu mode=%lu\n",
             (unsigned long)cstats[1],(unsigned long)ccyc,(unsigned long)clip_pieces,(unsigned long)clip_pverts,(unsigned long)clip_out_bytes,
             (unsigned long)clip_front_pieces,(unsigned long)clip_ptris,(unsigned long)gcyc,(unsigned long)clip_px,(unsigned long)cull);
 }
 /* synthetic lists */
 {
  static const char *const names[7]={"synth drawn","synth culled","synth rejected","synth near-clip","synth band-cut","synth vertices32","synth vertices8"};
  int kind;
  for(kind=0;kind<7;++kind) {
   uint32_t n;
   pv=baked_v; pt=baked_t;
   first_synth=kind<5 ? synth(kind,256u) : synth_vertices(32u,kind==5 ? 32u : 8u);
   n=nchunks-first_synth;
   for(k=first_synth;k<nchunks;++k)data_cache_hit_writeback(chunks[k].data,chunks[k].bytes);
   us[0]=run(chunks+first_synth,n,cull,s);
   log_run(names[kind],us[0],s,baked_v-pv,baked_t-pt,n);
   if(kind==3 || kind==4) {
    uint32_t gcyc,ccyc=run_clip(&gcyc);
    say("rspbench: %s clip triangles=%lu clip_cycles=%lu pieces=%lu piece_verts=%lu front_pieces=%lu front_piece_tris=%lu g_check_cycles=%lu\n",
               names[kind],(unsigned long)cstats[1],(unsigned long)ccyc,(unsigned long)clip_pieces,(unsigned long)clip_pverts,
               (unsigned long)clip_front_pieces,(unsigned long)clip_ptris,(unsigned long)gcyc);
   }
  }
 }
 /* rsp_gpu.S's projection (check command): 40 batches of 11 quads, then of 3 polygons of 16 */
 {
  uint8_t *gbq=carve(1024u); uint32_t kind2,j,cyc[2],at;
  for(kind2=0;kind2<2u;++kind2) {
   uint32_t n=kind2 ? 16u : 4u,recs=kind2 ? 3u : 11u;
   for(at=0,j=0;j<recs;++j) {
    b64_gpu_vertex_t *v=(b64_gpu_vertex_t *)(void *)(gbq+at+8u);
    ((uint32_t *)(void *)(gbq+at))[0]=n|1u<<16; ((uint32_t *)(void *)(gbq+at))[1]=4800u;
    for(i=0;i<n;++i) { v[i].side=(int32_t)((i*37u+j*11u)%300u)*16-2400; v[i].up=(int32_t)((i*53u)%200u)*16-1600; v[i].depth=4800+(int32_t)i*16;
                       v[i].s=v[i].t=0; v[i].r=v[i].g=v[i].b=v[i].a=255; }
    at+=(8u+20u*n+7u)&~7u;
   }
   data_cache_hit_writeback(gbq,at);
   b64_gpu_rsp_wait();
   rspq_write(ovl_s,CMD_STAMP,PhysicalAddr(stamps));
   for(j=0;j<40u;++j)rspq_write(b64_gpu_overlay,B64_RSP_GPU_CHECK,PhysicalAddr(gbq),at,PhysicalAddr(gres),(uint32_t)(uint16_t)horizon_q2);
   rspq_write(ovl_s,CMD_STAMP,PhysicalAddr(stamps+2));
   b64_gpu_rsp_wait();
   data_cache_hit_invalidate(stamps,16);
   cyc[kind2]=(stamps[2]-stamps[0])&0xffffffu;
  }
  say("rspbench: existing projection (check) 440 quads cycles=%lu, 120 polygons of 16 cycles=%lu (two overlay switches each)\n",
             (unsigned long)cyc[0],(unsigned long)cyc[1]);
 }
 /* overlay switches: 500 pairs each, ns */
 {
  b64_gpu_vertex_t *v=(b64_gpu_vertex_t *)(void *)(gb+8); uint32_t ss,gg,rr,sg,sr,gr2;
  ((uint32_t *)(void *)gb)[0]=3u|1u<<16; ((uint32_t *)(void *)gb)[1]=4800u;
  for(i=0;i<3u;++i) { v[i].side=(int32_t)i*160; v[i].up=(int32_t)(i&1u)*160; v[i].depth=4800; v[i].s=v[i].t=0; v[i].r=v[i].g=v[i].b=v[i].a=255; }
  data_cache_hit_writeback(gb,80);
  ss=pairs(0,0,500u,gb,gr); gg=pairs(1,1,500u,gb,gr); rr=pairs(2,2,500u,gb,gr);
  sg=pairs(0,1,500u,gb,gr); sr=pairs(0,2,500u,gb,gr); gr2=pairs(1,2,500u,gb,gr);
  say("rspbench: switches ns per 1000 commands: s=%lu g=%lu r=%lu alternating s/g=%lu s/r=%lu g/r=%lu\n",
             (unsigned long)ss,(unsigned long)gg,(unsigned long)rr,(unsigned long)sg,(unsigned long)sr,(unsigned long)gr2);
 }
 rdpq_sync_pipe(); rdpq_sync_tile();
 b64_gpu_rsp_wait();
 say("rspbench: done region_bytes=%lu of %lu\n",(unsigned long)mem_used,(unsigned long)mem_room);
}
uint32_t b64_unit_rspbench(uint32_t argument)
{
 (void)argument;
 bench();
 return 0;
}
#else
typedef int b64_rspbench_cart_only;
#endif
