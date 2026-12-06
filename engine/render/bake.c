/* SPDX-License-Identifier: MIT */
/* B64_BAKE=1 (the default; architecture D25; B64_BAKE=0 opts out): the
 * static sectors' surfaces drawn from lists the cook made, through the
 * draw overlay (plat/n64/rsp_bakedraw.S; the host models it,
 * plat/host/gpu-bake.c). The lists' reads and decodes and the overlay's
 * images are code unit `bake` (engine/render/bake_unit.c), loaded with the
 * map and kept for it; in the cook's host build (B64_BAKE_COOK) the unit
 * also bakes them (tools/cook/n64_lists.py).
 *
 * - Which sectors: those the map's lists section has lists for
 *   (docs/formats/n64-pack.md 7: the cook's conservative rule B, no motion
 *   field in the map data), less any sector whose lists are later found
 *   not to fit: one frame in 8 a listed sector (every frame with
 *   BAKE_FULLCHECK=1; hashes_due), and every list as it is read, has a
 *   hash of its heights and slopes, its points and its neighbours' heights
 *   compared with the cook's (a difference: today's path for good, as for
 *   a change of the texture fields the lists hold: picture, flags,
 *   repeats, stats, a key's walls no longer alike). Shade, palette,
 *   panning and the animated picture are read live per key; a key whose
 *   picture or tile no longer fits its lists is drawn today's way. Nothing
 *   is baked on the cart: a sector without usable lists is drawn today's
 *   way.
 * - What (the cook's bake): floors and ceilings (not parallaxed, not
 *   linked), one-sided walls, the upper and lower parts of two-sided walls
 *   whose next sector's heights never move (rule B), opaque and filtered;
 *   not masked or 1-way parts, mirrors, swapped bottoms. Each surface is
 *   cut as today's path cuts it in texture space (geom.c through a sink:
 *   texture ranges and piece rows; no depth bands) in world terms relative
 *   to the sector's origin, its polygons wound to face their front,
 *   grouped by key (the fields read live) and piece into chunks of at most
 *   32 vertices and 32 triangles.
 * - Where: a cache of BAKE_CACHE KiB (default 128, tables included): the
 *   `lists` row: 16-byte units used as a ring, next fit, evicting lists
 *   not drawn this frame.
 * - When: a listed sector the flood reaches with no lists in the cache
 *   waits (drawn today's way) and is queued; at the frame's end, after the
 *   last view's submission (the RSP drawing meanwhile), within
 *   B64_BAKE_BUDGET_US (BAKE_BUDGET=N, default 1,000) of CPU, in steps
 *   whose cost is estimated from those measured before (none started
 *   that the estimate says would end past the budget; a decode split to
 *   fit): the reads of the sectors that waited (nearest first), the
 *   decodes and checks of the lists read (oldest first), then reads ahead:
 *   sectors next to the listed ones through two-sided walls, while the
 *   cache has room or holds a sector not drawn for AHEAD_AGE frames.
 *   Behind the loading screen every sector the warm-up flood reaches is
 *   read whole.
 * - Drawing: per view, each listed sector's keys whose bounds lie past the
 *   near plane, within one depth band and within the overlay's guard band
 *   (no triangle needs a clip) draw from the lists, among the view's
 *   opaque items in the items' sort order (a piece shared with them is
 *   loaded once); the rest of the sector's surfaces go through today's
 *   path (r_bake_wall_skip, r_bake_flat_skip). A key wholly past the
 *   reach is not drawn. Mirror and rolled views use today's path
 *   throughout. */
#include <string.h>
#include "engine/render/rintern.h"
#include "engine/render/bake.h"
#include "b64/mem.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#if defined(B64_BAKE) || defined(B64_BAKE_LOG)
#ifdef B64_BAKE
#include "engine/render/bakeint.h"
#define BAND1_Q4 (B64_GPU_BAND1*16)
#define BAND2_Q4 (B64_GPU_BAND2*16)
/* The overlay's fog coefficient and 2 V are signed halves. A steeper fog
 * (the reach under 2,048 units past the fog start) is given to it as none
 * and keys reaching past the fog start draw today's way; a sector whose
 * 2 V does not fit draws today's way. */
#define HALF_MAX 32767
uint8_t *r_bake_region;
bake_state_t bk;
static uint32_t mix(uint32_t h,uint32_t v) { return (h^v)*16777619u; }
/* The record's sector's geometry (its heights and slopes, its points, the
 * heights of the neighbours its lists' upper and lower parts took) and the
 * texture fields the lists hold (wall flags and repeats, flat stats), in
 * one pass over the walls; 1 when every wall of a key still reads as the
 * key's wall (picture and live fields), else 0. */
int bake_hashes(rec_t *r,uint32_t *g,uint32_t *m)
{
 const sectortype *s=&sector[r->sect]; const uint8_t *wk=wallkey_of(r); const bkey_t *q=keys_of(r);
 const walltype *a=&wall[s->wallptr],*end=a+s->wallnum; uint32_t gh=2166136261u,mh=2166136261u; int alike=1;
 gh=mix(gh,(uint32_t)s->ceilingz); gh=mix(gh,(uint32_t)s->floorz);
 gh=mix(gh,(uint32_t)(uint16_t)s->ceilingheinum<<16|(uint16_t)s->floorheinum);
 gh=mix(gh,(uint32_t)(s->ceilingstat&CSTAT_SECTOR_SLOPE)<<16|(s->floorstat&CSTAT_SECTOR_SLOPE));
 mh=mix(mh,(uint32_t)(s->ceilingstat&FLAT_UV)<<16|(s->floorstat&FLAT_UV));
 for(;a<end;++a,wk+=2) {
  gh=mix(gh,(uint32_t)a->x^(uint32_t)a->y<<16^(uint32_t)a->y>>16);
  if(wk[1]&((1u<<PART_UPPER|1u<<PART_LOWER)*0x11u)) {
   const sectortype *n=&sector[a->nextsector];
   gh=mix(gh,(uint32_t)n->ceilingz^(uint32_t)n->floorz<<1);
   gh=mix(gh,(uint32_t)(uint16_t)n->ceilingheinum<<16|(uint16_t)n->floorheinum);
   gh=mix(gh,(uint32_t)((n->ceilingstat|n->floorstat<<4)&0x33u));
  }
  mh=mix(mh,((uint32_t)(a->cstat&WALL_UV)<<16|(uint32_t)a->xrepeat<<8|a->yrepeat)^(uint32_t)(uint16_t)a->nextsector<<20);
  if(wk[0]!=0xff) {
   const walltype *rep=&wall[q[wk[0]].rep];
   if(a!=rep && (live_wall(a)!=live_wall(rep) || a->picnum!=rep->picnum))alike=0;
  }
 }
 *g=gh; *m=mh;
 return alike;
}
void bake_units_mark(uint32_t at,uint32_t n,int used)
{
 uint32_t i=at,end=at+n;
 if(used)bk.used_units+=n; else bk.used_units-=n;
 while(i<end) {
  uint32_t k=i&31u,c=32u-k<end-i ? 32u-k : end-i,bits=(c==32u ? ~0u : ((1u<<c)-1u))<<k;
  if(used)bk.map[i>>5]|=bits; else bk.map[i>>5]&=~bits;
  i+=c;
 }
}
void bake_resident_add(const rec_t *r)
{
 uint32_t i=bake_resident_find(r->first_unit);
 if(bk.nresident==RESIDENT_MAX)sys_error("bake: more than %u lists resident",RESIDENT_MAX);
 memmove(&bk.resident[i+1u],&bk.resident[i],(bk.nresident-i)*2u);
 memmove(&bk.res_lo[i+1u],&bk.res_lo[i],(bk.nresident-i)*2u);
 bk.resident[i]=(int16_t)r->sect; bk.res_lo[i]=r->first_unit; ++bk.nresident;
}
void bake_drop(rec_t *r)
{
 uint32_t i=bake_resident_find(r->first_unit);
 if(i<bk.nresident && bk.res_lo[i]==r->first_unit) {
  --bk.nresident;
  memmove(&bk.resident[i],&bk.resident[i+1u],(bk.nresident-i)*2u);
  memmove(&bk.res_lo[i],&bk.res_lo[i+1u],(bk.nresident-i)*2u);
 }
 bk.rec_of[r->sect]=0;
 bake_units_mark(r->first_unit,r->units,0);
}
static rec_t *rec_get(int32_t sect)
{ return bk.rec_of[sect] ? (rec_t *)(void *)(bk.cache+(uint32_t)(bk.rec_of[sect]-1u)*UNIT) : NULL; }
/* The key's bounds: drawn from the lists (1), not drawn at all (2: wholly
 * past the reach), or today's path (0: the near plane, a band edge or the
 * overlay's guard band crossed: a triangle would need a clip). */
static int key_place(const bbox_t *q,const entry_t *e)
{
 int32_t c=rf.cosine,s=rf.sine,rd=e->rdrs>>16,rs=e->rdrs&0xffff,i,dmin=INT32_MAX,dmax=INT32_MIN,lmin=INT32_MAX,rmin=INT32_MAX,d8min=INT32_MAX;
 for(i=0;i<4;++i) {
  /* |c|, |s| <= 2^14 and |x|, |y| < 2^15: the sums fit 32 bits (the
   * overlay's arithmetic, exact) */
  int32_t x=i&1 ? q->x1 : q->x0,y=i&2 ? q->y1 : q->y0;
  int32_t d=e->qd+((rd+c*x+s*y)>>10);
  int32_t sd=e->qs+((rs+c*y-s*x)>>10);
  if(d<dmin)dmin=d;
  if(d>dmax)dmax=d;
  if(sd+8*d<lmin)lmin=sd+8*d;
  if(8*d-sd<rmin)rmin=8*d-sd;
  if(8*d<d8min)d8min=8*d;
 }
 if(dmin>rf.far_q4)return 2;
 if(dmin<B64_GPU_NEAR*16 || lmin<0 || rmin<0)return 0;
 if(d8min-(e->u0-q->z0)<0 || (e->u0-q->z1)+d8min<0)return 0;
 if((dmin<BAND1_Q4)!=(dmax<BAND1_Q4) || (dmin<BAND2_Q4)!=(dmax<BAND2_Q4))return 0;
 if(rf.fog_k>HALF_MAX && dmax>rf.fog_q4)return 0;
 return 1;
}
static int32_t wrap_to(int32_t d,uint32_t period)
{
 int32_t p=(int32_t)period,m=d%p;
 if(m<0)m+=p;
 if(m>=p/2)m-=p;
 return m;
}
#if B64_SW
/* Whether today's tile t still fits a group's lists: the tile as baked, or
 * (the half-resolution set, n64-tiles.md 6) its halved surface version,
 * one wrapping piece each way, each side the baked one or half of it. The
 * group's tile is the one last drawn and pad[0] its shifts (s in bits 0-3,
 * t in 4-7, as b64_gpu_material_t.shift) against the baked size. The new
 * shifts, or -1. */
static int list_fit(const b64_tile_t *t,const bgroup_t *g)
{
 uint32_t w=(uint32_t)g->tile.width<<(g->pad[0]&15u),h=(uint32_t)g->tile.height<<(g->pad[0]>>4);
 if(t->width==w && t->height==h)
  return !g->pad[0] && (t->format!=g->tile.format || t->rows!=g->tile.rows || t->pieces!=g->tile.pieces ||
                        ((t->flags^g->tile.flags)&B64_TILE_WRAPS)) ? -1 : 0;
 if(!(t->flags&g->tile.flags&B64_TILE_WRAPS) || t->pieces!=1u || g->tile.pieces!=1u ||
    (w!=t->width && w!=2u*t->width) || (h!=t->height && h!=2u*t->height))return -1;
 return (w!=t->width ? 1 : 0)|(h!=t->height ? 16 : 0);
}
#endif
/* The key's live values this frame: picture (animated), shade, palette and
 * the panning's texture offsets (texels x 32, a whole period off on a
 * wrapping axis; none possible on a clamped one or across piece rows); 0
 * when its lists no longer fit them (the key is then drawn today's way). */
static int key_live(rec_t *r,bkey_t *q)
{
 const sectortype *sec=&sector[r->sect]; uint32_t live; int32_t base,dx,dy,du,dv,i; b64_tile_t t;
 bgroup_t *g=groups_of(r);
#if B64_SW
 int shift=0; b64_tile_t now;
#endif
 if(q->off)return 0;
 if(q->rep>=0) { const walltype *w=&wall[q->rep]; live=live_wall(w); base=w->picnum; }
 else { live=live_flat(sec,q->ceiling); base=q->ceiling ? sec->ceilingpicnum : sec->floorpicnum; }
 if(base!=q->picnum) { q->off=1; return 0; }
#if B64_SW
 /* picanm read live (sw-sim.md 5.1): a game's write after the bake counts */
 i=b64_render_animate(base,rf.view.clock);
#else
 i=q->anim ? b64_render_animate(base,rf.view.clock) : base;
#endif
 if(q->fresh && i==q->pic && live==q->seen)return 1;
 q->fresh=0;
 ++bk.f.live_slow;
 q->pic=(int16_t)i;
 q->shade=(int8_t)(live>>24); q->pal=(uint8_t)(live>>16);
 if(!b64_tile_info(q->pic,1,&t)) { q->off=1; return 0; }
#if B64_SW
 /* the shifts of the key's groups (all the same picture); the panning's
  * offsets below are in the baked tile's texels, which the shifts address */
 now=t;
 for(i=0;i<r->ngroups;++i)if(&keys_of(r)[g[i].key]==q) {
  if((shift=list_fit(&now,&g[i]))<0) { q->off=1; return 0; }
  break;
 }
 t.width=(uint16_t)(t.width<<(shift&15)); t.height=(uint16_t)(t.height<<(shift>>4));
#endif
 dx=(int32_t)((live>>8)&255u)-(int32_t)((q->live>>8)&255u); dy=(int32_t)(live&255u)-(int32_t)(q->live&255u);
 du=dv=0;
 if(dx || dy) {
  /* walls.c u_of, v_of; flats.c texture(): the panning's terms alone */
  int32_t us=tilesiz[q->pic].x,vs=tilesiz[q->pic].y,period=1,k=0;
  while(period<vs) { period<<=1; ++k; }
  if(q->rep>=0) {
   du=dx*256; dv=(q->cstat&CSTAT_WALL_YFLIP ? -1 : 1)*dy*period;
   if((int32_t)t.width!=us && us>0)du=(int32_t)(((int64_t)du*t.width)/us);
   if(t.flags&B64_TILE_WRAPS) { if((int32_t)t.height!=period)dv=(int32_t)r_div_pow2((int64_t)dv*t.height,k); }
   else if((int32_t)t.height!=vs && vs>0)dv=(int32_t)(((int64_t)dv*t.height)/vs);
  } else {
   int32_t up=2,vp=2,rows=vs;
   while((up<<1)<=us)up<<=1;
   while((vp<<1)<=vs)vp<<=1;
   du=dx*up; dv=dy*vp;
   if(t.flags&B64_TILE_WRAPS)rows=period;
   if((int32_t)t.width!=us && us>0)du=(int32_t)(((int64_t)du*t.width)/us);
   if((int32_t)t.height!=rows && rows>0)dv=(int32_t)(((int64_t)dv*t.height)/rows);
  }
 }
 q->soff=0; q->toff=0;
 for(i=0;i<r->ngroups;++i) {
  bgroup_t *gi=&g[i]; int32_t so,to;
  if(&keys_of(r)[gi->key]!=q)continue;
#if B64_SW
  if(list_fit(&now,gi)!=shift) { q->off=1; return 0; }
  gi->tile=now; gi->pad[0]=(uint8_t)shift;
#else
  if(t.format!=gi->tile.format || t.width!=gi->tile.width || t.height!=gi->tile.height || t.rows!=gi->tile.rows ||
     t.pieces!=gi->tile.pieces || ((t.flags^gi->tile.flags)&B64_TILE_WRAPS)) { q->off=1; return 0; }
  gi->tile=t;
#endif
  if((du && !gi->wrap_s) || (dv && !gi->wrap_t))return 0;
  so=du ? wrap_to(du>>3,(uint32_t)t.width*32u) : 0;
  to=dv ? wrap_to(dv>>3,(uint32_t)t.height*32u) : 0;
  if(gi->smin+so<-32768 || gi->smax+so>32767 || gi->tmin+to<-32768 || gi->tmax+to>32767)return 0;
  q->soff=(int16_t)so; q->toff=(int16_t)to;
 }
 q->seen=live; q->fresh=1;
 return 1;
}
/* The sector's lists against the world: 0 they fit; 1 its geometry
 * changed; 2 they no longer fit its texture fields (flags, repeats, stats,
 * keys alike). Either way today's path for good. */
static int hashes_check(rec_t *r)
{
 uint32_t g,m; int alike=bake_hashes(r,&g,&m);
 if(g!=r->ghash)return 1;
 if(m!=r->mhash || !alike)return 2;
 return 0;
}
/* As a list is read: the hashes, and each key's picture as its lists hold
 * it (live values are read when a key is drawn). */
int bake_check(rec_t *r)
{
 const sectortype *sec=&sector[r->sect]; int32_t i,c=hashes_check(r); const bkey_t *q=keys_of(r);
 for(i=0;!c && i<r->nkeys;++i)
  if(q[i].picnum!=(q[i].rep>=0 ? wall[q[i].rep].picnum : q[i].ceiling ? sec->ceilingpicnum : sec->floorpicnum))c=2;
 return c;
}
/* Whether a listed sector's hashes are compared this frame. B64_BAKE_FULLCHECK
 * (BAKE_FULLCHECK=1): every frame. Else a sector listed the frame before
 * has them compared one frame in 8 (its phase: sector number plus frame),
 * so a change to a sector the map data calls static is drawn from the old
 * lists for at most 8 frames (render only); any other sector every time. */
static int hashes_due(const rec_t *r)
{
#ifdef B64_BAKE_FULLCHECK
 (void)r;
 return 1;
#else
 return (((uint32_t)r->sect+rf.frame)&7u)==0 || rf.frame-r->stamp>1u;
#endif
}
void r_bake_map(void)
{
 uint32_t n=(uint32_t)numsectors,sb=(n+15u)&~15u,rb=(2u*n+15u)&~15u,lb=(8u*n+15u)&~15u; uint8_t *t;
 /* reads of cooked lists into the cache end before it is cleared */
 if(bk.on)b64_io_drain();
 bk.on=0; bk.map_pending=0; bk.cur=NULL; bk.nentries=0; bk.nqueue=0; bk.nresident=0; bk.ring=0; bk.ahead_at=0;
 if(!r_bake_region || !rf.map)return;
 /* the region: the overlay's images (kept from the first map), the
  * tables, the lists' units, and at its end the map's per-sector tables */
 if(sb+rb+lb>(UNITS/2u)*UNIT)sys_error("bake: %lu sectors' tables leave too few list units",(unsigned long)n);
 bk.units=UNITS-(sb+rb+lb)/UNIT;
 t=r_bake_region+BAKE_CACHE_BYTES-(sb+rb+lb);
 bk.state=t; bk.rec_of=(uint16_t *)(void *)(t+sb); bk.ldir_area=(uint32_t *)(void *)(t+sb+rb);
 memset(bk.state,0,n); memset(bk.rec_of,0,2u*n);
 t=r_bake_region;
 bk.ucode=t; t+=UCODE_BYTES;
 bk.entries=(entry_t *)(void *)t; t+=ENTRIES*sizeof(entry_t);
 bk.draws=(bake_item_t *)(void *)t; t+=DRAWS_MAX*sizeof(bake_item_t);
 bk.fetch=(fetch_t *)(void *)t; t+=FETCH_MAX*sizeof(fetch_t);
 bk.map=(uint32_t *)(void *)t; t+=(UNITS+31u)/32u*4u;
 bk.resident=(int16_t *)(void *)t; t+=RESIDENT_MAX*2u;
 bk.res_lo=(uint16_t *)(void *)t; t+=RESIDENT_MAX*2u;
 bk.queue=(int16_t *)(void *)t; t+=QUEUE_MAX*2u;
 if(t>r_bake_region+BAKE_TABLE_BYTES)sys_error("bake: tables of %lu bytes",(unsigned long)(t-r_bake_region));
 bk.cache=r_bake_region+BAKE_TABLE_BYTES;
 memset(bk.map,0,(UNITS+31u)/32u*4u); bk.used_units=0;
 /* Inside a game map load unit bake stands aside (code_aside): its map op
  * runs when it is back, at the end of the game's map start. */
 bk.map_pending=1;
 if(!code_aside_active())r_bake_map_unit();
}
void r_bake_map_unit(void)
{
 bake_op_t op;
 if(!bk.map_pending)return;
 bk.map_pending=0;
 if(!code_is_loaded("bake")) { b64_io_drain(); code_loading_begin(); code_load("bake"); code_loading_end(); }
 op.op=BAKE_OP_MAP; op.sect=0; op.rec=NULL;
 bk.on=(int)code_call("bake",(uint32_t)(uintptr_t)&op);
}
void r_bake_frame(int counts)
{
 if(counts) { memset(&bk.f,0,sizeof(bk.f)); bk.bake_ticks=0; bk.npublished=0; bk.nqueue=0; }
 bk.nentries=0; bk.cur=NULL;
}
uint32_t r_bake_count(void) { return bk.nentries; }
void r_bake_truncate(uint32_t n) { if(n<bk.nentries)bk.nentries=n; }
static const uint8_t *published(const uint8_t *bright)
{
 uint32_t i;
 for(i=0;i<bk.npublished;++i)if(bk.published[i]==bright)return bright;
 bake_gpu_publish(bright,256);
 if(bk.npublished<8u)bk.published[bk.npublished++]=bright;
 return bright;
}
#ifdef B64_BAKE_LOG
#define LOG_TICKS(v) uint32_t v=sys_profile_ticks()
#define LOG_ADD(field,v) (bk.f.field+=sys_profile_ticks()-(v))
#else
#define LOG_TICKS(v) (void)0
#define LOG_ADD(field,v) (void)0
#endif
/* A sector without lists in the cache: read now behind the loading screen
 * (warming: 1 when it has lists then), else queued for the frame's end,
 * nearest first (the flood's order), and drawn today's way meanwhile. */
static int wait_or_load(int32_t sect,int warming)
{
 uint32_t i;
 if(warming) {
  bake_op_t op; uint32_t t0=sys_profile_ticks();
  op.op=BAKE_OP_LOAD; op.sect=sect; op.rec=NULL;
  (void)code_call("bake",(uint32_t)(uintptr_t)&op);
  bk.bake_ticks+=sys_profile_ticks()-t0;
  return op.rec!=NULL;
 }
 ++bk.f.waiting;
 if(bk.nqueue==QUEUE_MAX)return 0;
 for(i=0;i<bk.nqueue;++i)if(bk.queue[i]==sect)return 0;
 bk.queue[bk.nqueue++]=(int16_t)sect;
 return 0;
}
/* Lists that no longer fit: dropped, today's path for good. */
static void unfit(rec_t *r,int c)
{
 uint8_t *st=&bk.state[r->sect]; int32_t sect=r->sect;
 bake_drop(r);
 if(c==1) {
  *st|=ST_DYNAMIC; ++bk.f.dirty;
  log_printf("bake: sector %ld geometry changed at frame %lu: today's path from now on\n",(long)sect,(unsigned long)rf.frame);
  return;
 }
 *st|=ST_FAIL; ++bk.f.failed;
}
static int sector_entry(int32_t sect,unsigned near,int warming,uint32_t *surfaces,uint32_t *polygons)
{
 rec_t *r; entry_t *e; bkey_t *q; uint8_t *st; int32_t k,vis,whole; uint32_t n=0,pl=0;
 bk.cur=NULL;
 if(!bk.on || rf.special || bk.nentries==ENTRIES)return 0;
 st=&bk.state[sect];
 if(!(*st&ST_BAKE) || (*st&(ST_DYNAMIC|ST_FAIL)))return 0;
 vis=r_sector_vis(sect);
 if(vis<0 || vis>HALF_MAX/2)return 0;
 r=rec_get(sect);
 if(r && hashes_due(r)) {
  int c;
  LOG_TICKS(tc); c=hashes_check(r); LOG_ADD(check_ticks,tc);
  if(c) { unfit(r,c); r=NULL; if(*st&ST_DYNAMIC)return 0; }
 }
 if(!r) {
  if(!wait_or_load(sect,warming))return 0;
  r=rec_get(sect);
 }
 e=&bk.entries[bk.nentries];
 {
  int64_t tx=(int64_t)(r->ox-rf.view.x)*16,ty=(int64_t)(r->oy-rf.view.y)*16;
  int64_t dn=rf.cosine*tx+rf.sine*ty,sn=rf.cosine*ty-rf.sine*tx,qd=dn>>14,qs=sn>>14;
  e->qd=(int32_t)qd; e->qs=(int32_t)qs;
  e->rdrs=(int32_t)((uint32_t)((dn-(qd<<14))>>4)<<16|(uint32_t)((sn-(qs<<14))>>4));
  e->u0=rf.view.z-r->oz; e->vis2=2*vis;
 }
 q=keys_of(r);
 e->draw=e->skip=0;
 {
 LOG_TICKS(tp);
 /* the keys today's path would draw anything of: a wall the flood saw, a
  * floor or ceiling facing the camera (render.c, flats.c r_flat_surface);
  * the others are left out of both paths */
 {
  const sectortype *sec=&sector[sect]; const uint8_t *wk=wallkey_of(r),*ws=r_bake_wall_seen(); uint64_t seen=0; int32_t i;
  for(i=0;i<sec->wallnum;++i) {
   int32_t w=sec->wallptr+i;
   if(wk[2*i]!=0xff && (ws[w>>3]>>(w&7)&1))seen|=(uint64_t)1<<wk[2*i];
  }
  for(i=0;i<2;++i)
   if(r->flatkey[i]!=0xff) {
    int32_t z=i ? (sec->ceilingstat&CSTAT_SECTOR_SLOPE ? getceilzofslope((int16_t)sect,rf.view.x,rf.view.y) : sec->ceilingz)
                : (sec->floorstat&CSTAT_SECTOR_SLOPE ? getflorzofslope((int16_t)sect,rf.view.x,rf.view.y) : sec->floorz);
    if(i ? rf.view.z>z : rf.view.z<z)seen|=(uint64_t)1<<r->flatkey[i];
   }
  e->skip=~seen;
 }
 LOG_ADD(seen_ticks,tp);
 /* the sector's bounds placed whole: its keys' answer unless it is 0 */
 whole=key_place(&r->b,e);
 if(!whole)whole=-1;
 for(k=0;k<r->nkeys;++k) {
  int place;
  if(e->skip>>k&1u)continue;
  place=whole>=0 ? whole : key_place(&q[k].b,e);
  if(place)e->skip|=(uint64_t)1<<k;
  if(place==1)e->draw|=(uint64_t)1<<k;
  else if(place==2)++bk.f.culled_keys;
  else ++bk.f.fallback_keys;
 }
 LOG_ADD(place_ticks,tp);
 }
 /* the live values of the keys drawn from the lists (the others are not
  * read this frame); a key whose lists no longer fit them is drawn
  * today's way */
 {
  LOG_TICKS(tc);
  for(k=0;k<r->nkeys;++k) {
   if(!(e->draw>>k&1u))continue;
   if(!key_live(r,&q[k])) {
    e->draw&=~((uint64_t)1<<k); e->skip&=~((uint64_t)1<<k); ++bk.f.fallback_keys;
    continue;
   }
   r_got(q[k].pic);
   n+=q[k].surfaces; pl+=q[k].polys; ++bk.f.drawn_keys;
  }
  LOG_ADD(check_ticks,tc);
 }
 e->rec=r; e->near=(uint8_t)near;
 ++bk.nentries; ++bk.f.sectors;
 r->stamp=rf.frame;
 /* their pieces asked for now, nearest sectors first (render.c's ask and
  * its cache of pieces asked for this collection) */
 {
  const bgroup_t *g=groups_of(r); uint32_t i;
  for(i=0;i<r->ngroups;++i) {
   const bkey_t *kq=&q[g[i].key];
   if(!(e->draw>>g[i].key&1u))continue;
   if(warming)(void)b64_tile_preload(kq->pic);
   else r_bake_ask(kq->pic,g[i].tile.version,g[i].piece,kq->pal);
  }
 }
 bk.cur=e; *surfaces=n; *polygons=pl;
 return 1;
}
int r_bake_sector(int32_t sect,unsigned near,int warming,uint32_t *surfaces,uint32_t *polygons)
{
 int got;
 LOG_TICKS(t0);
 got=sector_entry(sect,near,warming,surfaces,polygons);
 LOG_ADD(sector_ticks,t0);
 return got;
}
void r_bake_work(void)
{
 bake_op_t op; uint32_t t0;
 if(!bk.on)return;
 t0=sys_profile_ticks();
 bake_gpu_kick();
 op.op=BAKE_OP_WORK; op.sect=0; op.rec=NULL; op.t0=t0;
 (void)code_call("bake",(uint32_t)(uintptr_t)&op);
 bk.bake_ticks+=sys_profile_ticks()-t0;
}
unsigned r_bake_wall_skip(int32_t w)
{
 const entry_t *e=bk.cur; rec_t *r; const uint8_t *wk; uint32_t i;
 if(!e)return 0;
 r=e->rec;
 i=(uint32_t)(w-sector[r->sect].wallptr); wk=wallkey_of(r);
 if(wk[2u*i]==0xff || !(e->skip>>wk[2u*i]&1u))return wk[2u*i+1u]>>4;
 return (wk[2u*i+1u]&15u)|wk[2u*i+1u]>>4;
}
int r_bake_flat_skip(int ceiling)
{
 const entry_t *e=bk.cur;
 if(!e || e->rec->flatkey[ceiling]==0xff)return 0;
 return (int)(e->skip>>e->rec->flatkey[ceiling]&1u);
}
void r_bake_give_up(unsigned keep)
{
 uint32_t i,n=0;
 for(i=0;i<bk.nentries;++i)if(bk.entries[i].near<=keep)bk.entries[n++]=bk.entries[i];
 bk.nentries=n; bk.cur=NULL;
}
/* The draws' surface: what bind() reads (render.c r_bind), the rest clear. */
static rsurf_t ds;
/* The view's sub-lists in the items' order (render.c r_bake_key: the key
 * today's path gives the surface), drawn among the items so that a piece
 * shared with them is loaded once. */
uint32_t r_bake_begin(uint32_t first,uint32_t end)
{
 bake_view_t v; uint32_t i,n=0,gap;
 bk.ndraws=bk.next=0;
 for(i=first;i<end;++i) {
  const entry_t *e=&bk.entries[i]; rec_t *r=e->rec; const bkey_t *q=keys_of(r); const bgroup_t *g=groups_of(r); uint32_t k;
  for(k=0;k<r->ngroups && n<DRAWS_MAX;++k) {
   const bkey_t *kq=&q[g[k].key]; rsurf_t s;
   if(!(e->draw>>g[k].key&1u))continue;
   s.tile=g[k].tile; s.picnum=kq->pic; s.pal=kq->pal; s.pass=PASS_OPAQUE;
   bk.draws[n].key=r_bake_key(kq->rep<0,&s,g[k].piece);
   bk.draws[n].entry=(uint16_t)i; bk.draws[n].group=(uint16_t)k; ++n;
  }
  for(k=0;k<r->nkeys;++k)if(e->draw>>k&1u)rf.polygons+=q[k].polys;
 }
 if(!n)return ~0u;
 for(gap=n/2;gap;gap=gap==2 ? 1 : gap*5/11) {
  uint32_t j;
  for(i=gap;i<n;++i) {
   bake_item_t t=bk.draws[i];
   for(j=i;j>=gap && bk.draws[j-gap].key>t.key;j-=gap)bk.draws[j]=bk.draws[j-gap];
   bk.draws[j]=t;
  }
 }
 bk.ndraws=n;
 v.horizon_q2=rf.horizon_q8>>6; v.cosine=rf.cosine; v.sine=rf.sine; v.far_q4=rf.far_q4; v.fog_q4=rf.fog_q4; v.fog_k=rf.fog_k;
 if(rf.fog_k>HALF_MAX)v.fog_k=0;
 if(rf.vp_shift<0) { v.xk_q16=-5*65536; v.yk_q16=314573; v.xoff_q2=640; }
 else {
  /* the viewport (b64_gpu_viewport): x = x0 + (160 + 160 side / depth) >> shift */
  v.xk_q16=-(5*65536)>>rf.vp_shift; v.yk_q16=314573>>rf.vp_shift;
  v.xoff_q2=4*rf.vp_x0+(640>>rf.vp_shift);
  v.horizon_q2=rf.vp_y0*4+((rf.horizon_q8>>6)>>rf.vp_shift);
 }
 bake_gpu_view(&v);
 r_surf_clear(&ds);
 ds.pass=PASS_OPAQUE; ds.repeat_s=ds.repeat_t=REPEAT_WRAP;
 return bk.draws[0].key;
}
uint32_t r_bake_until(uint32_t key)
{
 bake_draw_t d; uint32_t i,mode;
 LOG_TICKS(t0);
 /* TEXTURES SHARP: point sampled (listed tiles are never POINT tiles):
  * the overlay moves s, t to pixel centres (rsp_bakedraw.S point_shift) */
 mode=b64_render_sharp ? 28u|32u : 28u;
#ifdef B64_HWSHOT
 if(b64_hw_variant==1)mode=28u;
#endif
 for(i=bk.next;i<bk.ndraws && bk.draws[i].key<=key;++i) {
  const entry_t *e=&bk.entries[bk.draws[i].entry]; rec_t *r=e->rec; const bgroup_t *gk=&groups_of(r)[bk.draws[i].group];
  const bkey_t *kq=&keys_of(r)[gk->key]; const uint16_t *cs=csize_of(r); const uint8_t *ch=chunks_of(r); uint32_t c,off;
  ds.tile=gk->tile; ds.picnum=kq->pic; ds.pal=kq->pal;
#if B64_SW
  ds.shift=gk->pad[0];   /* the lists' coordinates on a halved tile (list_fit) */
#endif
  if(!r_bind(&ds,gk->piece))continue;
  /* a stand-in (the piece not resident): untextured triangles under its
   * flat colour (rsp_bakedraw.S tri_flat) */
  d.mode=r_bound_standin() ? mode|64u : mode;
  d.qd=e->qd; d.qs=e->qs; d.rd16=e->rdrs>>16; d.rs16=e->rdrs&0xffff; d.u0=e->u0; d.vis=e->vis2;
  d.bright=published(b64_tiles_shade(kq->pal)); d.shade=kq->shade; d.soff=kq->soff; d.toff=kq->toff;
  for(c=0,off=(uint32_t)gk->csize*16u;c<gk->nchunks;++c) {
   d.chunk=ch+off; d.bytes=cs[gk->first+c];
   bake_gpu_draw(&d);
   off+=d.bytes; ++bk.f.draws;
  }
  ++bk.f.groups;
 }
 if(i>bk.next)++bk.f.runs;
 bk.next=i;
 LOG_ADD(draw_ticks,t0);
 return i<bk.ndraws ? bk.draws[i].key : ~0u;
}
#endif
#ifdef B64_BAKE_LOG
#ifdef B64_BAKE
void r_bake_log(const b64_render_stats_t *s)
{
 bake_op_t op;
 op.op=BAKE_OP_LOG; op.sect=0; op.rec=NULL; op.stats=s;
 if(code_is_loaded("bake"))(void)code_call("bake",(uint32_t)(uintptr_t)&op);
}
#else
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
 * rdpq's own commands not included), counts. */
void r_bake_log(const b64_render_stats_t *s)
{
 uint32_t gcyc=b64_gpu_rsp_cycles(); static volatile uint32_t from=B64_BAKE_LOG_FROM;
 if(rf.frame<from)return;
 log_printf("bakeframe: frame=%lu done_us=%lu cpu_us=%lu build_us=%lu collect_us=%lu submit_us=%lu rsp_bake_cyc=%lu rsp_gpu_cyc=%lu "
            "sectors=%lu items=%lu polygons=%lu triangles=%lu uploads=%lu standins=%lu reach=%ld fog=%ld sprite_far=%ld "
            "tile_bytes=%lu tile_misses=%lu\n",
            (unsigned long)rf.frame,(unsigned long)s->gpu.done_us,(unsigned long)s->gpu.submit_us,(unsigned long)s->build_us,
            (unsigned long)s->collect_us,(unsigned long)s->submit_us,0ul,(unsigned long)gcyc,(unsigned long)s->sectors,
            (unsigned long)s->items,(unsigned long)s->gpu.polygons,(unsigned long)s->gpu.triangles,(unsigned long)s->gpu.texture_uploads,
            (unsigned long)s->standins,(long)(rf.far_q4>>4),(long)(rf.fog_q4>>4),(long)rf.sprite_far,
            (unsigned long)s->tiles.request_bytes,(unsigned long)s->tiles.misses);
 log_flush();
}
#endif
#endif
#else
typedef int b64_render_bake_off;
#endif
