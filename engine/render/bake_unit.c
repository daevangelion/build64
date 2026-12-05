/* SPDX-License-Identifier: MIT */
/* B64_BAKE=1 (the default; engine/render/bake.c): code unit `bake` of
 * the static sectors' cooked lists, loaded with the map and kept for it:
 * the lists' reads from the map's lists section (docs/formats/n64-pack.md
 * 7), their decodes in place and checks at the frames' ends within a
 * budget, the cache's allocation, the draw overlay's images (copied out at
 * the first map). In the cook's host build (B64_BAKE_COOK, BAKE_COOK=1;
 * tools/cook/n64_lists.py) also the bake: every sector rule B allows baked
 * at the map's load and written out. Its state is resident
 * (engine/render/bakeint.h). */
#include <string.h>
#include "engine/render/bakeint.h"
#include "b64/pack.h"
#include "engine/core/sys.h"
#include "engine/core/race.h"
#include "engine/core/log.h"
#ifdef B64_BAKE
static rec_t *rec_at(int32_t s) { return (rec_t *)(void *)(bk.cache+(uint32_t)(bk.rec_of[s]-1u)*UNIT); }
/* ---- the cache: 16-byte units used as a ring, next fit: `n` units at
 * the ring's position, the lists lying there evicted unless drawn within
 * the last `age` frames (age >= 1: never lists drawn this frame, which
 * the RSP may still read) or a read or decode there; then the position
 * moves past the blocking lists and tries again (8 times); -1: no room
 * this frame. A try looks at the lists lying in the window only (the
 * resident lists are kept in address order). */
static int32_t units_evict(uint32_t n,uint32_t age)
{
 uint32_t tries,i,j;
 for(tries=0;tries<8u;++tries) {
  uint32_t lo,hi,block=0;
  if(bk.ring+n>bk.units)bk.ring=0;
  lo=bk.ring; hi=lo+n;
  for(i=0;i<FETCH_MAX;++i) {
   const fetch_t *f=&bk.fetch[i];
   if(f->sect>=0 && f->unit<hi && f->unit+f->room/UNIT>lo && f->unit+f->room/UNIT>block)block=f->unit+f->room/UNIT;
  }
  j=bake_resident_find(lo);
  if(j>0u)--j;   /* the list before may reach into the window */
  for(i=j;i<bk.nresident && bk.res_lo[i]<hi;++i) {
   const rec_t *r=rec_at(bk.resident[i]); uint32_t a=r->first_unit,e=a+r->units;
   if(a<hi && e>lo && rf.frame-r->stamp<age && e>block)block=e;
  }
  if(block) { bk.ring=block; continue; }
  for(i=j;i<bk.nresident && bk.res_lo[i]<hi;) {
   rec_t *r=rec_at(bk.resident[i]);
   if((uint32_t)r->first_unit+r->units>lo) { bake_drop(r); ++bk.f.evictions; }   /* the next moves into i */
   else ++i;
  }
  bk.ring=hi;
  return (int32_t)lo;
 }
 return -1;
}
static fetch_t *fetching(int32_t s)
{
 uint32_t i;
 for(i=0;i<FETCH_MAX;++i)if(bk.fetch[i].sect==s)return &bk.fetch[i];
 return NULL;
}
static int startable(int32_t s)
{
 return s>=0 && (bk.state[s]&ST_BAKE) && !(bk.state[s]&(ST_DYNAMIC|ST_FAIL)) && !bk.rec_of[s] && !fetching(s);
}
#ifdef B64_HOST
/* The records between the host's byte order and the cart's: the record's
 * own fields (swap_rec), its tables (swap_tables: the record in the
 * host's order). */
static void sw16(void *p) { uint8_t *b=p,t=b[0]; b[0]=b[1]; b[1]=t; }
static void sw32(void *p) { uint8_t *b=p,t=b[0]; b[0]=b[3]; b[3]=t; t=b[1]; b[1]=b[2]; b[2]=t; }
static void sw_box(bbox_t *b) { sw16(&b->x0); sw16(&b->y0); sw16(&b->x1); sw16(&b->y1); sw32(&b->z0); sw32(&b->z1); }
static void swap_rec(rec_t *r)
{
 sw32(&r->stamp); sw32(&r->ghash); sw32(&r->mhash); sw32(&r->ox); sw32(&r->oy); sw32(&r->oz); sw_box(&r->b);
 sw16(&r->sect); sw16(&r->first_unit); sw16(&r->units); sw16(&r->nwalls); sw16(&r->nchunks); sw16(&r->chunk_units);
}
static void swap_tables(rec_t *r)
{
 bkey_t *q=keys_of(r); bgroup_t *g=groups_of(r); uint16_t *cs=csize_of(r); uint32_t i;
 for(i=0;i<r->nkeys;++i) {
  sw16(&q[i].rep); sw16(&q[i].picnum); sw32(&q[i].live); sw16(&q[i].cstat); sw_box(&q[i].b); sw16(&q[i].surfaces);
  sw16(&q[i].polys); sw16(&q[i].soff); sw16(&q[i].toff); sw16(&q[i].pic); sw16(&q[i].shade); sw32(&q[i].seen);
 }
 for(i=0;i<r->ngroups;++i) {
  sw16(&g[i].nchunks); sw16(&g[i].first); sw16(&g[i].csize); sw16(&g[i].tile.width); sw16(&g[i].tile.height);
  sw16(&g[i].tile.rows); sw16(&g[i].tile.pieces); sw16(&g[i].tile.average);
  sw16(&g[i].smin); sw16(&g[i].smax); sw16(&g[i].tmin); sw16(&g[i].tmax);
 }
 for(i=0;i<r->nchunks;++i)sw16(&cs[i]);
}
#endif
#if defined(B64_BAKE_COOK) && defined(B64_HOST)
/* ==== The cook's bake (host only, BAKE_COOK=1; tools/cook/n64_lists.py).
 * Which sectors: the rule-B table of the cooked maps (generated into the
 * build by tools/cook/n64_lists.py --ruleb-header). */
#include <stdio.h>
#include <stdlib.h>
typedef struct { int32_t sectors, walls, x, y, at; } bake_ruleb_t;
#include "bake_ruleb.h"
#define KEYS_MAX 48u
#define GROUPS_MAX 96u
#define STAGE_BYTES (20u*1024u)
#define CHUNKS_MAX 512u
#define POLYS_MAX 256u     /* staged polygons: a triangle is 40 bytes of the staging's 10 KiB */
/* The bake in progress: the sector, its origin, the strips staged so far
 * (the staging's upper half), the key and front of the surface being cut,
 * where it is (phase, the next flat or wall, the next staged polygon of the
 * sorted order), its counts so far. */
typedef struct {
 int32_t sect, ox, oy, oz;
 uint8_t *polys; uint32_t poly_bytes, poly_room;
 int key, failed; int64_t front[3];
 uint32_t phase, at, gend, npolys, nchunks, cbytes;
 int32_t w; int nkeys, ngroups; uint8_t flatkey[2], pad[2];
} bake_build_t;
static struct {
 bkey_t wkeys[KEYS_MAX]; bgroup_t wgroups[GROUPS_MAX];
 uint32_t order[POLYS_MAX];   /* the staged polygons, key << 22 | piece << 14 | offset, sorted */
 uint16_t sizes[CHUNKS_MAX];  /* the chunks' sizes */
 bake_build_t build;
 uint8_t stage[STAGE_BYTES] __attribute__((aligned(16)));
 uint32_t baked, failed;
} ck;
#define bb (ck.build)
typedef struct { int16_t x, y; int32_t z; int16_t s, t; } pv_t;   /* 12 bytes */
typedef struct { uint8_t n, key; uint16_t piece; } ph_t;
enum { PH_FLATS, PH_WALLS, PH_SORT, PH_GROUPS, PH_FINISH };
/* geom.c's sink: a strip of the surface being baked (side, up = x, y in map
 * units x 16 relative to the origin, depth = z relative to it), its
 * corners at whole map units, wound so that its normal points to its front
 * (a wall's front is horizontal, a flat's vertical: the one component of
 * Newell's normal that the test reads). */
static void sink(unsigned piece,const b64_gpu_vertex_t *v,unsigned n)
{
 ph_t *h; pv_t *p; unsigned i; int64_t d=0;
 if(n<3 || bb.failed)return;
 if(bb.poly_bytes+sizeof(ph_t)+n*sizeof(pv_t)>bb.poly_room || bb.npolys==POLYS_MAX) { bb.failed=1; return; }
 h=(ph_t *)(void *)(bb.polys+bb.poly_bytes); p=(pv_t *)(void *)(h+1);
 for(i=0;i<n;++i) {
  int32_t x=(v[i].side+8)>>4,y=(v[i].up+8)>>4;
  if(x<-32767 || x>32767 || y<-32767 || y>32767) { bb.failed=1; return; }
  p[i].x=(int16_t)x; p[i].y=(int16_t)y; p[i].z=v[i].depth; p[i].s=v[i].s; p[i].t=v[i].t;
 }
 /* Newell's normal in (16 x, 16 y, z), dotted with the front: the
  * front's own components first; the others only to drop a polygon
  * whose normal is zero */
 {
  int64_t nx=0,ny=0,nz=0; int planar=bb.front[2]!=0;
  for(i=0;i<n;++i) {
   const pv_t *a=&p[i],*b=&p[i+1u<n ? i+1u : 0u];
   if(planar)nz+=(int64_t)(16*(a->x-b->x))*(16*(a->y+b->y));
   else { int64_t az=a->z,bz=b->z; nx+=(int64_t)(16*(a->y-b->y))*(az+bz); ny+=(az-bz)*(int64_t)(16*(a->x+b->x)); }
  }
  if(!nx && !ny && !nz) {
   for(i=0;i<n;++i) {
    const pv_t *a=&p[i],*b=&p[i+1u<n ? i+1u : 0u];
    int64_t az=a->z,bz=b->z;
    if(planar) { nx+=(int64_t)(16*(a->y-b->y))*(az+bz); ny+=(az-bz)*(int64_t)(16*(a->x+b->x)); }
    else nz+=(int64_t)(16*(a->x-b->x))*(16*(a->y+b->y));
   }
   if(!nx && !ny && !nz)return;
  }
  d=nx*bb.front[0]+ny*bb.front[1]+nz*bb.front[2];
 }
 if(d<0)
  for(i=0;i<n/2u;++i) { pv_t t=p[i]; p[i]=p[n-1u-i]; p[n-1u-i]=t; }
 h->n=(uint8_t)n; h->key=(uint8_t)bb.key; h->piece=(uint16_t)piece;
 bb.poly_bytes+=(uint32_t)(sizeof(ph_t)+n*sizeof(pv_t));
 ++bb.npolys;
}
static int key_find(int nkeys,int16_t rep,int16_t picnum,uint32_t live,uint16_t cstat,int ceiling)
{
 int k;
 for(k=0;k<nkeys;++k) {
  const bkey_t *q=&ck.wkeys[k];
  if(q->rep>=0 && rep>=0 && q->picnum==picnum && q->live==live && q->cstat==cstat)return k;
 }
 if(nkeys==(int)KEYS_MAX)return -1;
 {
  bkey_t *q=&ck.wkeys[nkeys];
  memset(q,0,sizeof(*q));
  q->rep=rep; q->picnum=picnum; q->live=live; q->cstat=cstat; q->ceiling=(uint8_t)ceiling;
  q->anim=picnum>=0 && picnum<numtiles && picanm[picnum].num && (picanm[picnum].sf&PICANM_ANIMTYPE_MASK);
  q->b.x0=q->b.y0=32767; q->b.x1=q->b.y1=-32767; q->b.z0=INT32_MAX; q->b.z1=INT32_MIN;
 }
 return nkeys;
}
static int same(const pv_t *a,const pv_t *b) { return a->x==b->x && a->y==b->y && a->z==b->z && a->s==b->s && a->t==b->t; }
static uint32_t slot_of(const pv_t *a)
{
 uint32_t h=(uint32_t)(uint16_t)a->x*0x9e37u^(uint32_t)(uint16_t)a->y*0x85ebu^(uint32_t)a->z*0xc2b3u^(uint32_t)(uint16_t)a->s*0x27d5u^(uint16_t)a->t;
 return (h^h>>7^h>>15)&63u;
}
/* A chunk of the group's polygons (the sorted order's [*at, end)) from *at
 * on: as many as fit 32 vertices (shared ones once) and 32 triangles.
 * Returns its bytes (0: none left). */
static uint32_t chunk_make(uint8_t *out,uint32_t room,uint32_t *at,uint32_t end,bgroup_t *g,bkey_t *q)
{
 pv_t v[BAKE_MAXV]; uint8_t tri[BAKE_MAXV][3],slot[64]; uint32_t nv=0,nt=0,blocks,bytes,i;
 memset(slot,0xff,sizeof(slot));
 while(*at<end) {
  const ph_t *h=(const ph_t *)(const void *)(bb.polys+(ck.order[*at]&0x3fffu)); const pv_t *p=(const pv_t *)(const void *)(h+1);
  uint8_t idx[BAKE_MAXV+2u]; uint32_t k,j,nv0=nv;
  if(nt+h->n-2u>BAKE_MAXV)break;
  /* its corners, shared ones once; the chunk is closed before it when
   * they do not fit */
  for(k=0;k<h->n;++k) {
   uint32_t s=slot_of(&p[k]);
   while(slot[s]!=0xff && !same(&v[slot[s]],&p[k]))s=(s+1u)&63u;
   if(slot[s]==0xff) {
    if(nv==BAKE_MAXV)break;
    slot[s]=(uint8_t)nv; v[nv++]=p[k];
   }
   idx[k]=slot[s];
  }
  if(k<h->n) { nv=nv0; break; }
  for(j=nv0;j<nv;++j) {
   const pv_t *a=&v[j];
   if(a->x<q->b.x0)q->b.x0=a->x;
   if(a->x>q->b.x1)q->b.x1=a->x;
   if(a->y<q->b.y0)q->b.y0=a->y;
   if(a->y>q->b.y1)q->b.y1=a->y;
   if(a->z<q->b.z0)q->b.z0=a->z;
   if(a->z>q->b.z1)q->b.z1=a->z;
   if(a->s<g->smin)g->smin=a->s;
   if(a->s>g->smax)g->smax=a->s;
   if(a->t<g->tmin)g->tmin=a->t;
   if(a->t>g->tmax)g->tmax=a->t;
  }
  for(k=1;k+1u<h->n;++k) { tri[nt][0]=idx[0]; tri[nt][1]=idx[k]; tri[nt][2]=idx[k+1u]; ++nt; }
  ++q->polys;
  ++*at;
 }
 if(!nv)return 0;
 blocks=(nv+7u)/8u; bytes=(16u+blocks*BAKE_BLOCK+nt*3u+15u)&~15u;
 if(bytes>room) { bb.failed=1; return 0; }
 memset(out,0,bytes);
 out[0]=(uint8_t)nv; out[1]=(uint8_t)nt;
 for(i=0;i<nv;++i) {
  uint8_t *b=out+16u+(i>>3)*BAKE_BLOCK+(i&7u)*2u; uint32_t z=(uint32_t)v[i].z;
  b[0]=(uint8_t)((uint16_t)v[i].x>>8); b[1]=(uint8_t)v[i].x;
  b[16]=(uint8_t)((uint16_t)v[i].y>>8); b[17]=(uint8_t)v[i].y;
  b[32]=(uint8_t)(z>>8); b[33]=(uint8_t)z; b[48]=(uint8_t)(z>>24); b[49]=(uint8_t)(z>>16);
  /* shade row 0: the sub-list's live shade is the draw's */
  b[80]=(uint8_t)((uint16_t)v[i].s>>8); b[81]=(uint8_t)v[i].s;
  b[96]=(uint8_t)((uint16_t)v[i].t>>8); b[97]=(uint8_t)v[i].t;
 }
 memcpy(out+16u+blocks*BAKE_BLOCK,tri,nt*3u);
 return bytes;
}
/* A surface's front: walls are seen from the right of A -> B (build-render.md
 * 1.3), floors from above, ceilings from below (z grows down). Its polygons
 * are cut as today's path cuts them in texture space (no depth bands). */
static void surface(rsurf_t *s,rwall_t *p,int ceiling,int key)
{
 cpoly_t c;
 bb.key=key;
 s->background=1;
 r_bake_sink=sink;
 if(p) {
  bb.front[0]=-(int64_t)(p->by-p->ay); bb.front[1]=p->bx-p->ax; bb.front[2]=0;
  r_wall_world(p,s,&c,bb.ox,bb.oy,bb.oz);
  r_draw_c(&c,s); r_draw_end(s);
 } else {
  bb.front[0]=bb.front[1]=0; bb.front[2]=ceiling ? 1 : -1;
  r_flat_bake(bb.sect,ceiling,s,bb.ox,bb.oy,bb.oz);
 }
 r_bake_sink=NULL;
}
static int bakeable(const rsurf_t *s)
{
 return s->pass==PASS_OPAQUE && !(s->tile.flags&B64_TILE_POINT) && s->tile.format!=B64_TILE_EMPTY && s->tile.pieces>0 &&
        s->tile.pieces<=256u;
}
static void fail(void)
{
 bk.state[bb.sect]|=ST_FAIL; ++ck.failed;
 bb.sect=-1;
}
static uint8_t *wallkeys(void) { return ck.stage; }   /* per wall: key, parts (below the chunks until copied) */
static uint8_t *chunks_out(void) { return ck.stage+((2u*(uint32_t)sector[bb.sect].wallnum+15u)&~15u); }
static void job_start(int32_t sect)
{
 const sectortype *sec=&sector[sect]; int32_t w,x0=INT32_MAX,y0=INT32_MAX,x1=INT32_MIN,y1=INT32_MIN;
 bb.sect=sect;
 for(w=sec->wallptr;w<sec->wallptr+sec->wallnum;++w) {
  if(wall[w].x<x0)x0=wall[w].x;
  if(wall[w].x>x1)x1=wall[w].x;
  if(wall[w].y<y0)y0=wall[w].y;
  if(wall[w].y>y1)y1=wall[w].y;
 }
 if(sec->wallnum<3 || sec->wallnum>255 || (int64_t)x1-x0>65000 || (int64_t)y1-y0>65000) { fail(); return; }
 bb.ox=x0+(x1-x0)/2; bb.oy=y0+(y1-y0)/2; bb.oz=sec->floorz; bb.failed=0;
 bb.polys=ck.stage+STAGE_BYTES/2u; bb.poly_bytes=0; bb.poly_room=STAGE_BYTES/2u; bb.npolys=0;
 bb.phase=PH_FLATS; bb.w=0; bb.at=bb.gend=0; bb.nchunks=bb.cbytes=0;
 bb.nkeys=bb.ngroups=0; bb.flatkey[0]=bb.flatkey[1]=0xff;
}
/* Step: floor (w 0) or ceiling (w 1). */
static void step_flat(int k)
{
 const sectortype *sec=&sector[bb.sect]; rsurf_t s; int key;
 if((k ? sec->ceilingstat : sec->floorstat)&CSTAT_SECTOR_PARALLAX)return;
 if(r_bake_linked(bb.sect,k))return;
 if(!r_flat_surface(bb.sect,k,&s,1) || !bakeable(&s))return;
 key=key_find(bb.nkeys,(int16_t)(-1-k),k ? sec->ceilingpicnum : sec->floorpicnum,live_flat(sec,k),
              (uint16_t)((k ? sec->ceilingstat : sec->floorstat)&FLAT_UV),k);
 if(key<0)return;
 if(key==bb.nkeys)++bb.nkeys;
 ++ck.wkeys[key].surfaces;
 surface(&s,NULL,k,key);
 bb.flatkey[k]=(uint8_t)key;
}
/* Step: wall w's parts. */
static void step_wall(int32_t w)
{
 static const int parts[3]={PART_SOLID,PART_UPPER,PART_LOWER};
 const walltype *a=&wall[w]; uint32_t i2=(uint32_t)(w-sector[bb.sect].wallptr); unsigned done=0,absent=0;
 int key=-1,part; uint8_t *wk=wallkeys(); rsurf_t s; rwall_t p;
 wk[2u*i2]=0xff; wk[2u*i2+1u]=0;
 if(r_bake_mirror(w))return;
 for(part=0;part<3;++part) {
  if(a->nextsector<0 ? part!=0 : part==0)continue;
  if(part && !(bk.state[a->nextsector]&ST_STILL))continue;
  if(parts[part]==PART_LOWER && (a->cstat&CSTAT_WALL_BOTTOM_SWAP))continue;
  if(!r_wall_surface(bb.sect,w,parts[part],&s,&p,1)) {
   if(r_wall_absent(bb.sect,w,parts[part]))absent|=1u<<parts[part];
   continue;
  }
  if(!bakeable(&s))continue;
  if(key<0) {
   key=key_find(bb.nkeys,(int16_t)w,a->picnum,live_wall(a),(uint16_t)(a->cstat&WALL_UV),0);
   if(key<0)break;
   if(key==bb.nkeys)++bb.nkeys;
  }
  ++ck.wkeys[key].surfaces;
  surface(&s,&p,0,key);
  done|=1u<<parts[part];
 }
 if(done)wk[2u*i2]=(uint8_t)key;
 wk[2u*i2+1u]=(uint8_t)(done|absent<<4);
}
/* Step: the staged polygons ordered by key, then piece, then as staged
 * (offsets grow as staged: the values are distinct, any sort is stable). */
static void step_sort(void)
{
 uint32_t at,n=0,gap,i,j;
 for(at=0;at<bb.poly_bytes;) {
  const ph_t *h=(const ph_t *)(const void *)(bb.polys+at);
  ck.order[n++]=(uint32_t)h->key<<22|(uint32_t)(h->piece&255u)<<14|at;
  at+=(uint32_t)(sizeof(ph_t)+h->n*sizeof(pv_t));
 }
 for(gap=n/2u;gap;gap=gap==2u ? 1u : gap*5u/11u)
  for(i=gap;i<n;++i) {
   uint32_t t=ck.order[i];
   for(j=i;j>=gap && ck.order[j-gap]>t;j-=gap)ck.order[j]=ck.order[j-gap];
   ck.order[j]=t;
  }
 bb.npolys=n; bb.at=0;
}
/* Step: one chunk of a sub-list (a key's polygons of one piece, the
 * sorted order's [.., gend)); a new sub-list at its first. */
static void step_group(void)
{
 uint32_t bytes; uint8_t *out=chunks_out(); bgroup_t *g;
 if(bb.at>=bb.gend) {
  uint32_t top=ck.order[bb.at]>>14;
  for(bb.gend=bb.at+1u;bb.gend<bb.npolys && ck.order[bb.gend]>>14==top;++bb.gend) {}
  if(bb.ngroups==(int)GROUPS_MAX) { bb.failed=1; return; }
  g=&ck.wgroups[bb.ngroups++];
  memset(g,0,sizeof(*g));
  g->key=(uint8_t)(top>>8); g->piece=(uint8_t)top; g->first=(uint16_t)bb.nchunks; g->csize=(uint16_t)(bb.cbytes/16u);
  g->smin=g->tmin=32767; g->smax=g->tmax=-32768;
 }
 g=&ck.wgroups[bb.ngroups-1];
 bytes=chunk_make(out+bb.cbytes,(uint32_t)(bb.polys-(out+bb.cbytes)),&bb.at,bb.gend,g,&ck.wkeys[g->key]);
 if(!bytes) { bb.at=bb.gend; return; }   /* a polygon of more than 32 triangles: left out, as all after it */
 if(bb.nchunks==CHUNKS_MAX) { bb.failed=1; return; }
 ck.sizes[bb.nchunks++]=(uint16_t)bytes; bb.cbytes+=bytes; ++g->nchunks;
}
/* Step: the lists into the cache and the record, with the hashes the cart
 * checks. */
static void step_finish(void)
{
 const sectortype *sec=&sector[bb.sect]; uint32_t i,rbytes,units,nchunks=bb.nchunks,cbytes=bb.cbytes; int32_t u,sect=bb.sect;
 int k,nkeys=bb.nkeys,ngroups=bb.ngroups; rec_t *r; uint32_t g_hash,m_hash; uint8_t *out=chunks_out();
 if(!nchunks) { fail(); return; }
 for(i=0;i<(uint32_t)ngroups;++i) {
  bgroup_t *g=&ck.wgroups[i]; const bkey_t *q=&ck.wkeys[g->key];
  if(!b64_tile_info(b64_render_animate(q->picnum,rf.view.clock),1,&g->tile)) { fail(); return; }
  g->wrap_s=!(g->tile.width&(g->tile.width-1u));
  g->wrap_t=g->tile.pieces==1u && !(g->tile.height&(g->tile.height-1u));
 }
 rbytes=(uint32_t)(sizeof(rec_t)+(uint32_t)nkeys*sizeof(bkey_t)+(uint32_t)ngroups*sizeof(bgroup_t)+2u*(uint32_t)sec->wallnum+1u+2u*nchunks);
 units=(cbytes+rbytes+UNIT-1u)/UNIT;
 if(units>bk.units/4u || (u=units_evict(units,1u))<0) { fail(); return; }
 bake_units_mark((uint32_t)u,units,1);
 B64_RACE_WRITE(bk.cache+(uint32_t)u*UNIT,units*UNIT,"list bake");
 memset(bk.cache+(uint32_t)u*UNIT,0,units*UNIT);   /* the padding too: the cook's output is the same every time */
 memcpy(bk.cache+(uint32_t)u*UNIT,out,cbytes);
 r=(rec_t *)(void *)(bk.cache+(uint32_t)u*UNIT+cbytes);
 memset(r,0,sizeof(*r));
 r->sect=(uint16_t)sect; r->first_unit=(uint16_t)u; r->units=(uint16_t)units; r->nwalls=(uint16_t)sec->wallnum;
 r->nkeys=(uint8_t)nkeys; r->ngroups=(uint8_t)ngroups; r->flatkey[0]=bb.flatkey[0]; r->flatkey[1]=bb.flatkey[1];
 r->nchunks=(uint16_t)nchunks; r->chunk_units=(uint16_t)(cbytes/UNIT);
 r->ox=bb.ox; r->oy=bb.oy; r->oz=bb.oz; r->stamp=rf.frame;
 r->b=ck.wkeys[0].b;
 for(k=1;k<nkeys;++k) {
  const bbox_t *kb=&ck.wkeys[k].b;
  if(kb->x0<r->b.x0)r->b.x0=kb->x0;
  if(kb->x1>r->b.x1)r->b.x1=kb->x1;
  if(kb->y0<r->b.y0)r->b.y0=kb->y0;
  if(kb->y1>r->b.y1)r->b.y1=kb->y1;
  if(kb->z0<r->b.z0)r->b.z0=kb->z0;
  if(kb->z1>r->b.z1)r->b.z1=kb->z1;
 }
 memcpy(keys_of(r),ck.wkeys,(uint32_t)nkeys*sizeof(bkey_t));
 memcpy(groups_of(r),ck.wgroups,(uint32_t)ngroups*sizeof(bgroup_t));
 memcpy(wallkey_of(r),wallkeys(),2u*(uint32_t)sec->wallnum);
 memcpy(csize_of(r),ck.sizes,2u*nchunks);
 (void)bake_hashes(r,&g_hash,&m_hash); r->ghash=g_hash; r->mhash=m_hash;
 bk.rec_of[sect]=(uint16_t)((uint32_t)u+cbytes/UNIT+1u);   /* the record's unit + 1 */
 bake_resident_add(r);
 if(bake_check(r)) { bake_drop(r); fail(); return; }
 ++ck.baked;
 bb.sect=-1;
}
/* One step of the job (bb.sect >= 0). */
static void step(void)
{
 const sectortype *sec=&sector[bb.sect];
 switch(bb.phase) {
 case PH_FLATS:
  step_flat(bb.w);
  if(++bb.w==2) { bb.phase=PH_WALLS; bb.w=sec->wallptr; }
  break;
 case PH_WALLS:
  step_wall(bb.w);
  if(++bb.w==sec->wallptr+sec->wallnum) {
   if(bb.failed || !bb.nkeys)break;
   bb.phase=PH_SORT;
  }
  break;
 case PH_SORT: step_sort(); bb.phase=bb.npolys ? PH_GROUPS : PH_FINISH; break;
 case PH_GROUPS: step_group(); if(bb.at>=bb.npolys)bb.phase=PH_FINISH; break;
 default: step_finish(); break;
 }
 if(bb.sect>=0 && (bb.failed || (bb.phase==PH_WALLS && bb.w==sec->wallptr+sec->wallnum && !bb.nkeys)))fail();
}
/* The map's rule-B table (0 when this build has none for it). */
static int map_bits(void)
{
 uint32_t k,b,n=(uint32_t)numsectors; const b64_map_t *m=rf.map;
 for(k=0;k<sizeof(bake_ruleb)/sizeof(bake_ruleb[0]);++k)
  if(bake_ruleb[k].sectors==numsectors && bake_ruleb[k].walls==numwalls && bake_ruleb[k].x==m->startx && bake_ruleb[k].y==m->starty)break;
 if(k==sizeof(bake_ruleb)/sizeof(bake_ruleb[0]))return 0;
 for(b=0;b<n;++b)bk.state[b]=(uint8_t)((bake_ruleb_bits[bake_ruleb[k].at+(int32_t)(b>>2)]>>((b&3u)*2u))&3u);
 return 1;
}
/* At the map's load (B64_BAKE_DUMP=FILE): the map (`BKM1`, sectors, walls,
 * start x, y), then every sector rule B allows, baked: `BKS1`, sector,
 * bytes, chunk units (host order), then its allocation (chunks, record,
 * tables) with the records in the cart's byte order (big endian); then
 * dropped. tools/cook/n64_lists.py makes the map's lists section of it.
 * 0 without B64_BAKE_DUMP (the build then draws as any other). */
static int cook_map(void)
{
 const char *path=getenv("B64_BAKE_DUMP"); FILE *f; int32_t s; uint32_t bytes=0;
 static uint8_t copy[UNITS/4u*UNIT] __attribute__((aligned(16)));
 if(!path)return 0;
 if(!map_bits())sys_error("bakecook: no rule-B table for this map (sectors=%ld walls=%ld)",(long)numsectors,(long)numwalls);
 if(!(f=fopen(path,"wb")))sys_error("bakecook: cannot write %s",path);
 {
  int32_t head[5]={0x314d4b42,numsectors,numwalls,rf.map->startx,rf.map->starty};
  fwrite(head,sizeof(head),1,f);
 }
 ck.baked=ck.failed=0;
 for(s=0;s<numsectors;++s) {
  rec_t *r;
  if(!startable(s))continue;
  job_start(s);
  while(bb.sect>=0)step();
  if(!bk.rec_of[s])continue;
  r=rec_at(s);
  {
   uint32_t head[4]={0x31534b42u,(uint32_t)s,(uint32_t)r->units*UNIT,r->chunk_units},cu=r->chunk_units;
   rec_t *c=(rec_t *)(void *)(copy+cu*UNIT);
   memcpy(copy,bk.cache+(uint32_t)r->first_unit*UNIT,head[2]);
   swap_tables(c); swap_rec(c);
   fwrite(head,sizeof(head),1,f); fwrite(copy,head[2],1,f);
   bytes+=head[2];
  }
  bake_drop(r);
 }
 if(fclose(f))sys_error("bakecook: write %s",path);
 log_printf("bakecook: sectors=%ld rule_b=%lu baked=%lu failed=%lu bytes=%lu\n",(long)numsectors,(unsigned long)(ck.baked+ck.failed),
            (unsigned long)ck.baked,(unsigned long)ck.failed,(unsigned long)bytes);
 log_flush();
 memset(bk.state,0,(uint32_t)numsectors);
 return 1;
}
#endif
/* ==== Cooked lists: the map's lists section (n64-pack.md 7) has a 16-byte
 * header ("B64L", version 1, sectors, walls), per sector the offset of its
 * stream in the section and its stored bytes << 16 | room / 16 (0: no
 * lists), then the streams (the pack's LZ, n64-pack.md 4) in flood order;
 * a stream's raw bytes are a 16-byte prefix (chunk units, sector) and the
 * sector's allocation, its records in the cart's byte order. */
static uint32_t be32p(const uint8_t *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static int cooked(int32_t s) { return bk.ldir && bk.ldir[2*s]; }
/* At the map's start: its directory into the lists row (bk.ldir) and the
 * sectors it lists marked, or none (the cache is empty: its units are the
 * scratch). */
static void lists_map(void)
{
 uint32_t id=BAKE_LISTS_ID(rf.map->section),n=(uint32_t)numsectors,at,bytes,i,listed=0; b64_file_t f; uint8_t *b=bk.cache;
 bk.ldir=NULL;
 if(rf.map->section<256u || !b64_pack_has(id)) { log_printf("bake: no lists section for this map: today's path\n"); return; }
 b64_pack_find(id,&f);
 if(f.stored!=f.size || f.size<16u+8u*n) { log_printf("bake: lists section %lu refused\n",(unsigned long)id); return; }
 b64_pack_load_part(&f,0,b,16);
 if(memcmp(b,"B64L",4) || be32p(b+4)!=1u || be32p(b+8)!=n || be32p(b+12)!=(uint32_t)numwalls) {
  log_printf("bake: lists section %lu is not this map's\n",(unsigned long)id); return;
 }
 bk.ldir=bk.ldir_area;
 for(at=0;at<8u*n;at+=bytes) {
  bytes=8u*n-at; if(bytes>bk.units*UNIT/2u)bytes=bk.units*UNIT/2u;
  b64_pack_load_part(&f,16u+at,b,(bytes+15u)&~15u);
  for(i=0;i<bytes;i+=4u)bk.ldir[(at+i)/4u]=be32p(b+i);
 }
 for(i=0;i<n;++i)
  if(bk.ldir[2*i]) {
   uint32_t off=bk.ldir[2*i],stored=bk.ldir[2*i+1]>>16;
   if((off&15u) || off+((stored+15u)&~15u)>((f.size+15u)&~15u) || !stored) { bk.ldir[2*i]=0; continue; }
   bk.state[i]=ST_BAKE; ++listed;
  }
 bk.lists_rom=b64_pack_rom(&f,0);
 log_printf("bake: lists section %lu: %lu of %lu sectors listed; cache %lu B (%lu B of lists, %lu B of sector tables), budget %lu us\n",
            (unsigned long)id,(unsigned long)listed,(unsigned long)n,(unsigned long)BAKE_CACHE_BYTES,(unsigned long)(bk.units*UNIT),
            (unsigned long)(BAKE_CACHE_BYTES-BAKE_TABLE_BYTES-bk.units*UNIT),
            (unsigned long)B64_BAKE_BUDGET_US);
}
/* ---- the frame's end's steps, each estimated before it starts */
/* The estimate: the measured rate and an eighth more. */
static uint32_t est_us(int k,uint32_t units) { return (uint32_t)(((uint64_t)bk.rate[k]*units*9u/8u+255u)>>8); }
static void measured(int k,uint32_t units,uint32_t us)
{
 uint32_t r;
 ++bk.f.steps;
 if(us>bk.f.kind_us[k])bk.f.kind_us[k]=us;
 if(!units)return;   /* nothing to learn the rate from */
 r=(uint32_t)(((uint64_t)us<<8)/units);
 if(r>bk.rate[k])bk.rate[k]=r; else bk.rate[k]-=(bk.rate[k]-r)>>3;
}
/* The sector's read into cache units: 1 started, 0 not now (no request
 * slot or no room), -1 it has no usable lists. */
static int fetch_start(int32_t s,int ahead)
{
 uint32_t i,stored=bk.ldir[2*s+1]>>16,room=(bk.ldir[2*s+1]&0xffffu)*16u,n=room/UNIT,reads=0; int32_t u; fetch_t *f=NULL;
 for(i=0;i<FETCH_MAX;++i) {
  if(bk.fetch[i].sect<0) { if(!f)f=&bk.fetch[i]; }
  else if(bk.fetch[i].phase==FS_READ && bk.fetch[i].req.state!=B64_IO_DONE && bk.fetch[i].req.state!=B64_IO_FAILED)++reads;
 }
 if(!f || reads>=READS_MAX)return 0;
 if(n>bk.units/4u || n<2u) { bk.ldir[2*s]=0; return -1; }
 if((u=units_evict(n,ahead ? AHEAD_AGE : 1u))<0)return 0;
 bake_units_mark((uint32_t)u,n,1);
 memset(&f->req,0,sizeof(f->req));
 f->req.dst=bk.cache+(uint32_t)u*UNIT+room-((stored+15u)&~15u);
 f->req.offset=bk.lists_rom+bk.ldir[2*s]; f->req.size=(stored+15u)&~15u;
 if(b64_io_submit(&f->req)) { bake_units_mark((uint32_t)u,n,0); return 0; }
 f->sect=s; f->unit=(uint32_t)u; f->room=room; f->stored=stored; f->ahead=(uint32_t)ahead; f->seq=bk.seq++; f->phase=FS_READ;
 ++bk.f.fetches; bk.f.load_bytes+=f->req.size;
 return 1;
}
/* A read that cannot be used: its units freed, the sector today's way. */
static void fetch_drop(fetch_t *f,int bad)
{
 bake_units_mark(f->unit,f->room/UNIT,0); bk.ldir[2*f->sect]=0; bk.state[f->sect]|=ST_FAIL;
 if(bad)++bk.f.unfit_cooked;
 f->sect=-1;
}
/* Decode, up to `left` us by the estimate (~0u: whole), in parts of at
 * most PART_US (the decode's cost per byte varies with the stream: a part
 * that runs long cannot run far past the budget): 1 a part done, 0 not
 * started (no time). */
#define PART_US 250u
static int step_decode(fetch_t *f,uint32_t left)
{
 uint8_t *buf=bk.cache+f->unit*UNIT; uint32_t t,until,out0,crc,cu; int rc; rec_t *r;
 B64_RACE_WRITE(buf,f->room,"list decode");
 if(f->phase==FS_READ) {
  f->raw=be32p(f->req.dst+4);
  if(b64_lz_begin(&f->lz,buf,f->room,f->stored,f->raw,&crc)) { fetch_drop(f,1); return 1; }
  f->phase=FS_DECODE;
 }
 out0=f->lz.out;
 if(left==~0u || est_us(K_DECODE,f->raw-out0)<=left)until=UINT32_MAX;
 else {
  uint32_t fit=bk.rate[K_DECODE] ? (uint32_t)(((uint64_t)left<<11)/(bk.rate[K_DECODE]*9u)) : f->raw;
  if(fit<512u) { ++bk.f.refused; return 0; }
  until=out0+fit;
 }
 if(left!=~0u && bk.rate[K_DECODE]) {
  uint32_t part=(uint32_t)(((uint64_t)PART_US<<11)/(bk.rate[K_DECODE]*9u));
  if(part<512u)part=512u;
  if(until-out0>part)until=out0+part;
 }
 t=sys_profile_ticks(); rc=b64_lz_run(&f->lz,until); t=sys_profile_ticks()-t;
 bk.f.decode_ticks+=t; if(t>bk.f.decode_max)bk.f.decode_max=t;
 measured(K_DECODE,f->lz.out-out0,sys_profile_us(t));
 if(rc==1)return 1;
 if(rc) { fetch_drop(f,1); return 1; }
 cu=be32p(buf);
 r=(rec_t *)(void *)(buf+UNIT+cu*UNIT);
#ifdef B64_HOST
 if(UNIT+cu*UNIT+sizeof(rec_t)<=f->raw) { swap_rec(r); if(r->chunk_units==cu && r->units==f->raw/UNIT-1u)swap_tables(r); }
#endif
 if((f->raw&15u) || f->raw<2u*UNIT || be32p(buf+4)!=(uint32_t)f->sect || UNIT+cu*UNIT+sizeof(rec_t)>f->raw ||
    r->sect!=(uint16_t)f->sect || r->nwalls!=(uint16_t)sector[f->sect].wallnum || r->chunk_units!=cu || r->units!=f->raw/UNIT-1u) {
  fetch_drop(f,1); return 1;
 }
 f->phase=FS_CHECK;
 return 1;
}
/* The decoded lists checked against the world and installed: 1 done, 0
 * not started (no time). */
static int step_check(fetch_t *f,uint32_t left)
{
 uint8_t *buf=bk.cache+f->unit*UNIT; uint32_t n=f->room/UNIT,raw=f->raw,cu=be32p(buf),i,t,walls=(uint32_t)sector[f->sect].wallnum;
 int32_t s=f->sect; rec_t *r=(rec_t *)(void *)(buf+UNIT+cu*UNIT); bkey_t *q=keys_of(r);
 if(left!=~0u && est_us(K_CHECK,walls)>left) { ++bk.f.refused; return 0; }
 t=sys_profile_ticks();
 f->sect=-1;
 bake_units_mark(f->unit,1,0);                           /* the prefix */
 bake_units_mark(f->unit+raw/UNIT,n-raw/UNIT,0);         /* the room past the lists */
 r->first_unit=(uint16_t)(f->unit+1u); r->stamp=rf.frame;
 for(i=0;i<r->nkeys;++i) { q[i].fresh=0; q[i].off=0; }
 bk.rec_of[s]=(uint16_t)(f->unit+1u+cu+1u);
 bake_resident_add(r);
 if(bake_check(r)) { bake_drop(r); bk.ldir[2*s]=0; bk.state[s]|=ST_FAIL; ++bk.f.unfit_cooked; }
 else {
  bake_gpu_publish(buf+UNIT,cu*UNIT);
  ++bk.f.loads;
  if(f->ahead)++bk.f.ahead;
 }
 measured(K_CHECK,walls,sys_profile_us(sys_profile_ticks()-t));
 return 1;
}
/* The oldest read that ended (or is being decoded), NULL: none. */
static fetch_t *next_done(void)
{
 fetch_t *best=NULL; uint32_t i;
 for(i=0;i<FETCH_MAX;++i) {
  fetch_t *f=&bk.fetch[i];
  if(f->sect<0)continue;
  if(f->phase==FS_READ) {
   if(f->req.state==B64_IO_FAILED) { fetch_drop(f,0); continue; }
   if(f->req.state!=B64_IO_DONE)continue;
  }
  if(!best || f->seq-best->seq>0x80000000u)best=f;
 }
 return best;
}
/* A read started as a step: 1 started or nothing to do for it, 0 not
 * started (no time, no slot or no room). */
static int step_start(int32_t s,int ahead,uint32_t left)
{
 uint32_t t; int k;
 if(left!=~0u && est_us(K_START,1)>left) { ++bk.f.refused; return 0; }
 t=sys_profile_ticks();
 k=fetch_start(s,ahead);
 measured(K_START,1,sys_profile_us(sys_profile_ticks()-t));
 return k!=0;
}
/* A sector next to the main view's listed ones (through a two-sided
 * wall) without lists: AHEAD_SCAN listed sectors a frame, in turn; only
 * while the cache has an eighth free or the lists at the ring's position
 * were not drawn for AHEAD_AGE frames. */
#define AHEAD_SCAN 16u
static int32_t ahead_find(void)
{
 uint32_t i;
 if(!bk.nentries)return -1;
 if(bk.used_units+bk.units/8u>bk.units) {
  i=bake_resident_find(bk.ring);
  if(i==bk.nresident)i=0;
  if(!bk.nresident || rf.frame-rec_at(bk.resident[i])->stamp<AHEAD_AGE)return -1;
 }
 for(i=0;i<AHEAD_SCAN && i<bk.nentries;++i) {
  const rec_t *r; const sectortype *sec; int32_t w;
  if(bk.ahead_at>=bk.nentries)bk.ahead_at=0;
  r=bk.entries[bk.ahead_at++].rec; sec=&sector[r->sect];
  for(w=sec->wallptr;w<sec->wallptr+sec->wallnum;++w)if(startable(wall[w].nextsector) && cooked(wall[w].nextsector))return wall[w].nextsector;
 }
 return -1;
}
/* The frame's end (r_bake_work, from t0 on): the reads of this frame's
 * waiting sectors, nearest first; the decodes and checks of the lists
 * read, oldest first; reads ahead. A step starts only when its estimate
 * ends within the budget; a step refused with all the time this frame's
 * end had left (the budget less the kick and the unit's call, `whole`)
 * has its estimate lowered, so a wrong estimate cannot stop the work for
 * good: measured against the full budget, a frame end whose kick waited
 * more than a sixteenth of it (TEXTURES SHARP on cp03, the RSP busier)
 * never lowered an inflated decode estimate and read no lists again. */
static void work(uint32_t t0)
{
 uint32_t qi,budget=B64_BAKE_BUDGET_US,left,whole; int full=0;
#define LEFT() (left=sys_profile_us(sys_profile_ticks()-t0), left=left>=budget ? 0u : budget-left)
 LEFT(); whole=left-left/16u;
 for(qi=0;qi<bk.nqueue && !full;++qi) {
  int32_t s=bk.queue[qi];
  if(!startable(s) || !cooked(s))continue;
  LEFT();
  if(!step_start(s,0,left))full=1;
 }
 bk.nqueue=0;
 for(;;) {
  fetch_t *f=next_done(); int did;
  if(!f)break;
  LEFT();
  did=f->phase==FS_CHECK ? step_check(f,left) : step_decode(f,left);
  if(!did) {
   if(left>=whole)bk.rate[f->phase==FS_CHECK ? K_CHECK : K_DECODE]-=bk.rate[f->phase==FS_CHECK ? K_CHECK : K_DECODE]>>3;
   return;
  }
 }
 if(full)return;
 for(;;) {
  int32_t s; uint32_t t;
  LEFT();
  if(est_us(K_AHEAD,1)>left) { ++bk.f.refused; if(left>=whole)bk.rate[K_AHEAD]-=bk.rate[K_AHEAD]>>3; return; }
  t=sys_profile_ticks(); s=ahead_find(); measured(K_AHEAD,1,sys_profile_us(sys_profile_ticks()-t));
  if(s<0)return;
  LEFT();
  if(!step_start(s,1,left))return;
 }
#undef LEFT
}
/* Behind the loading screen: the sector's lists read, decoded and checked
 * at once. */
static rec_t *load_now(int32_t sect)
{
 fetch_t *f;
 if(!startable(sect) || !cooked(sect) || fetch_start(sect,0)!=1)return NULL;
 f=fetching(sect);
 b64_io_drain();
 if(f->req.state!=B64_IO_DONE) { fetch_drop(f,0); return NULL; }
 while(f->sect>=0 && f->phase!=FS_CHECK)(void)step_decode(f,~0u);
 if(f->sect>=0)(void)step_check(f,~0u);
 return bk.rec_of[sect] ? rec_at(sect) : NULL;
}
#ifdef B64_BAKE_LOG
#ifndef B64_BAKE_LOG_FROM
#define B64_BAKE_LOG_FROM 0
#endif
#ifdef N64
uint32_t b64_gpu_rsp_cycles(void);
#else
static uint32_t b64_gpu_rsp_cycles(void) { return 0; }
#endif
/* The frame's line (after its end: its time is not the frame's): draw time
 * (to GPU done), CPU time (to the end of submission), the RSP's cycles in
 * rsp_bakedraw.S and rsp_gpu.S (RDP clock, 62.5 MHz; overlay switches and
 * rdpq's own commands not included), counts; the lists'. */
static void frame_log(const b64_render_stats_t *s)
{
 uint32_t o[16],gcyc,from=B64_BAKE_LOG_FROM;
 bake_gpu_stats(o);
 gcyc=b64_gpu_rsp_cycles();
 if(rf.frame<from)return;
 log_printf("bakeframe: frame=%lu done_us=%lu cpu_us=%lu build_us=%lu collect_us=%lu submit_us=%lu rsp_bake_cyc=%lu rsp_gpu_cyc=%lu "
            "sectors=%lu items=%lu polygons=%lu triangles=%lu uploads=%lu standins=%lu reach=%ld fog=%ld sprite_far=%ld "
            "tile_bytes=%lu tile_misses=%lu",
            (unsigned long)rf.frame,(unsigned long)s->gpu.done_us,(unsigned long)s->gpu.submit_us,(unsigned long)s->build_us,
            (unsigned long)s->collect_us,(unsigned long)s->submit_us,(unsigned long)o[12],(unsigned long)gcyc,(unsigned long)s->sectors,
            (unsigned long)s->items,(unsigned long)s->gpu.polygons,(unsigned long)s->gpu.triangles,(unsigned long)s->gpu.texture_uploads,
            (unsigned long)s->standins,(long)(rf.far_q4>>4),(long)(rf.fog_q4>>4),(long)rf.sprite_far,
            (unsigned long)s->tiles.request_bytes,(unsigned long)s->tiles.misses);
 log_printf(" baked=%lu sector_us=%lu check_us=%lu place_us=%lu draw_us=%lu keys=%lu fallback=%lu culled=%lu waiting=%lu bake_us=%lu "
            "dirty=%lu failed=%lu evictions=%lu resident=%lu lists=%lu draws=%lu groups=%lu runs=%lu ahead=%lu steps=%lu refused=%lu "
            "decode_step_us=%lu check_step_us=%lu start_step_us=%lu ahead_step_us=%lu seen_us=%lu live_slow=%lu "
            "loads=%lu fetches=%lu load_bytes=%lu decode_us=%lu decode_max_us=%lu unfit_cooked=%lu io_frame_bytes=%lu "
            "b_tris=%lu b_drawn=%lu b_culled=%lu b_rej=%lu b_clip=%lu b_vcyc=%lu\n",
            (unsigned long)bk.f.sectors,(unsigned long)sys_profile_us(bk.f.sector_ticks),(unsigned long)sys_profile_us(bk.f.check_ticks),
            (unsigned long)sys_profile_us(bk.f.place_ticks),(unsigned long)sys_profile_us(bk.f.draw_ticks),(unsigned long)bk.f.drawn_keys,
            (unsigned long)bk.f.fallback_keys,(unsigned long)bk.f.culled_keys,(unsigned long)bk.f.waiting,
            (unsigned long)sys_profile_us(bk.bake_ticks),(unsigned long)bk.f.dirty,(unsigned long)bk.f.failed,(unsigned long)bk.f.evictions,
            (unsigned long)(bk.used_units*UNIT),(unsigned long)bk.nresident,(unsigned long)bk.f.draws,(unsigned long)bk.f.groups,
            (unsigned long)bk.f.runs,(unsigned long)bk.f.ahead,(unsigned long)bk.f.steps,(unsigned long)bk.f.refused,
            (unsigned long)bk.f.kind_us[K_DECODE],(unsigned long)bk.f.kind_us[K_CHECK],(unsigned long)bk.f.kind_us[K_START],
            (unsigned long)bk.f.kind_us[K_AHEAD],(unsigned long)sys_profile_us(bk.f.seen_ticks),(unsigned long)bk.f.live_slow,
            (unsigned long)bk.f.loads,(unsigned long)bk.f.fetches,(unsigned long)bk.f.load_bytes,(unsigned long)sys_profile_us(bk.f.decode_ticks),
            (unsigned long)sys_profile_us(bk.f.decode_max),(unsigned long)bk.f.unfit_cooked,(unsigned long)b64_io_frame_bytes(),
            (unsigned long)o[1],(unsigned long)o[2],(unsigned long)o[3],(unsigned long)o[4],(unsigned long)o[5],(unsigned long)o[7]);
 log_flush();
}
#endif
uint32_t b64_unit_bake(uint32_t argument)
{
 bake_op_t *a=(bake_op_t *)(uintptr_t)argument;
 switch(a->op) {
 case BAKE_OP_MAP:
  {
   static const uint32_t start[KINDS]={30u,512u,64u,25600u};   /* us x 256: per byte, wall, list scanned, look ahead */
   uint32_t i;
   if(!bk.ucode_ready) { bake_gpu_unit_init(bk.ucode,UCODE_BYTES); bk.ucode_ready=1; }
   for(i=0;i<FETCH_MAX;++i)bk.fetch[i].sect=-1;
   for(i=0;i<KINDS;++i)if(!bk.rate[i])bk.rate[i]=start[i];
  }
#if defined(B64_BAKE_COOK) && defined(B64_HOST)
  if(cook_map())return 0;
#endif
  lists_map();
  return bk.ldir!=NULL;
 case BAKE_OP_LOAD: a->rec=load_now(a->sect); return 0;
 case BAKE_OP_WORK: work(a->t0); return 0;
#ifdef B64_BAKE_LOG
 case BAKE_OP_LOG: frame_log(a->stats); return 0;
#endif
 default: sys_error("bake: op %lu",(unsigned long)a->op);
 }
 return 0;
}
#else
typedef int b64_render_bake_unit_off;
#endif
