/* SPDX-License-Identifier: MIT */
/* Wall parts (docs/specs/build-render.md sections 1.4, 2 and 7.1). */
#include "engine/render/rintern.h"
#include "b64/mem.h"
#define KEPT 512u
typedef rwall_t part_t;
static int32_t imin(int32_t a,int32_t b) { return a<b ? a : b; }
static int32_t imax(int32_t a,int32_t b) { return a>b ? a : b; }
int32_t r_sector_vis(int32_t sect)
{
 int32_t field=sector[sect].visibility;
 return field ? (rf.view.visibility*((field+16)&255))/16 : rf.view.visibility;
}
/* The heights at a wall's ends in its own sector (c, f) and the next one
 * (nc, nf). The collection describes a wall's parts one after the other
 * (cur) and keeps the heights of each wall it adds an item for (kept, by
 * the item: r_wall_keep); the submission describes the item's part from
 * them (r_wall_kept) instead of asking the world again (slopes take a
 * root each; a 128-slot cache by wall index missed most walls of a wide
 * view: CP03 tick 5, 710 own and 535 next height pairs a frame for 513
 * walls). The world does not change within a frame. */
typedef struct { int32_t index; int32_t next; int32_t c[2], f[2], nc[2], nf[2]; } heights_t;
static heights_t cur;
static heights_t *kept;     /* [KEPT], `render` row */
static uint32_t nkept;
static const heights_t *use;
/* The next sector's heights at the A end of wall `chained`, carried from
 * the B end of the wall before it (-1: none). */
static int32_t chained=-1, chained_c, chained_f;
void r_walls_boot(void)
{
 kept=b64_mem_alloc(B64_MEM_render,KEPT*sizeof(*kept));
 r_walls_frame();
}
void r_walls_frame(void)
{
 nkept=0; cur.index=-1; use=0; chained=-1;
}
uint16_t r_wall_keep(void)
{
 if(nkept && kept[nkept-1u].index==cur.index && kept[nkept-1u].next==cur.next)return (uint16_t)(nkept-1u);
 if(nkept==KEPT || cur.index<0)return 0xffffu;
 kept[nkept]=cur;
 return (uint16_t)nkept++;
}
void r_wall_kept(uint16_t h)
{
 use=h<nkept ? &kept[h] : 0;
}
/* `sect` is the wall's own sector. A sector's walls are described in
 * order, so the wall before this one (its point2 is this wall) has found
 * the heights at this one's A end: its B end's, the next sector's too
 * when both walls face the same one (getzsofslope is a function of the
 * sector and the point; the world does not change within a frame). */
static const heights_t *ends(int32_t sect,int32_t index,int next)
{
 const walltype *w=&wall[index],*b=&wall[w->point2]; heights_t *h=&cur;
 if(use && use->index==index && (use->next || !next))return use;
 if(h->index!=index) {
  if(h->index>=0 && wall[h->index].point2==index) {
   chained=h->next && wall[h->index].nextsector==w->nextsector ? index : -1;
   chained_c=h->nc[1]; chained_f=h->nf[1];
   h->c[0]=h->c[1]; h->f[0]=h->f[1];
  } else {
   chained=-1;
   getzsofslope((int16_t)sect,w->x,w->y,&h->c[0],&h->f[0]);
  }
  getzsofslope((int16_t)sect,b->x,b->y,&h->c[1],&h->f[1]);
  h->index=index; h->next=0;
 }
 if(next && !h->next) {
  if(chained==index) { h->nc[0]=chained_c; h->nf[0]=chained_f; }
  else getzsofslope(w->nextsector,w->x,w->y,&h->nc[0],&h->nf[0]);
  getzsofslope(w->nextsector,b->x,b->y,&h->nc[1],&h->nf[1]);
  h->next=1;
 }
 return h;
}
/* noinline: its own section, placed by plat/n64/hot.ld. */
__attribute__((noinline)) static int describe(int32_t sect,int32_t index,int kind,part_t *p)
{
 const walltype *w=&wall[index],*b=&wall[w->point2]; const sectortype *s=&sector[sect],*n=0;
 const heights_t *h; const int32_t *c,*f,*nc,*nf; int32_t g[2]; int e;
 p->w=p->src=w; p->ax=w->x; p->ay=w->y; p->bx=b->x; p->by=b->y; p->t0=0; p->t1=65536;
 if(kind==PART_SOLID) {
  if(w->nextsector>=0)return 0;
  h=ends(sect,index,0);
 } else {
  if(w->nextsector<0)return 0;
  n=&sector[w->nextsector];
  /* the parts a wall's flags or its sectors' parallax rule out, before
   * any height is computed (most two-sided walls have neither a masked
   * nor a one-way part) */
  switch(kind) {
  case PART_UPPER: if((s->ceilingstat&CSTAT_SECTOR_PARALLAX) && (n->ceilingstat&CSTAT_SECTOR_PARALLAX))return 0; break;
  case PART_LOWER: if((s->floorstat&CSTAT_SECTOR_PARALLAX) && (n->floorstat&CSTAT_SECTOR_PARALLAX))return 0; break;
  case PART_MASKED: if((w->cstat&(CSTAT_WALL_MASKED|CSTAT_WALL_1WAY))!=CSTAT_WALL_MASKED)return 0; break;
  default: if(!(w->cstat&CSTAT_WALL_1WAY))return 0; break;
  }
  h=ends(sect,index,1);
 }
 c=h->c; f=h->f; nc=h->nc; nf=h->nf;
 for(e=0;e<2;++e)switch(kind) {
 case PART_SOLID: p->top[e]=c[e]; p->bottom[e]=f[e]; g[e]=f[e]-c[e]; break;
 case PART_UPPER: p->top[e]=c[e]; p->bottom[e]=imin(nc[e],f[e]); g[e]=nc[e]-c[e]; break;
 case PART_LOWER: p->top[e]=imax(nf[e],c[e]); p->bottom[e]=f[e]; g[e]=f[e]-nf[e]; break;
 default: p->top[e]=imax(c[e],nc[e]); p->bottom[e]=imin(f[e],nf[e]); g[e]=p->bottom[e]-p->top[e]; break;
 }
 if(g[0]<=0 && g[1]<=0)return 0;
 if(g[0]<=0)p->t0=(int32_t)(((int64_t)-g[0]<<16)/((int64_t)g[1]-g[0]));
 if(g[1]<=0)p->t1=(int32_t)(((int64_t)g[0]<<16)/((int64_t)g[0]-g[1]));
 /* build-render.md 1.4, 2.2, 2.3 */
 switch(kind) {
 case PART_SOLID:
  p->picnum=w->picnum; p->zref=w->cstat&CSTAT_WALL_ALIGN_BOTTOM ? s->floorz : s->ceilingz; break;
 case PART_UPPER:
  p->picnum=w->picnum; p->zref=w->cstat&CSTAT_WALL_ALIGN_BOTTOM ? s->ceilingz : n->ceilingz; break;
 case PART_LOWER:
  if((w->cstat&CSTAT_WALL_BOTTOM_SWAP) && w->nextwall>=0)p->src=&wall[w->nextwall];
  p->picnum=p->src->picnum; p->zref=p->src->cstat&CSTAT_WALL_ALIGN_BOTTOM ? s->ceilingz : n->floorz; break;
 case PART_MASKED:
  p->picnum=w->overpicnum;
  p->zref=w->cstat&CSTAT_WALL_ALIGN_BOTTOM ? imin(s->floorz,n->floorz) : imax(s->ceilingz,n->ceilingz); break;
 default:
  p->picnum=w->overpicnum; p->zref=w->cstat&CSTAT_WALL_ALIGN_BOTTOM ? s->ceilingz : n->ceilingz; break;
 }
 p->picnum=b64_render_animate(p->picnum,rf.view.clock);
 if(p->picnum<0 || p->picnum>=numtiles)return 0;
 return 1;
}
/* v (cooked texels * 256) of height z: build-render.md 2.1. */
static int32_t v_of(const part_t *p,const b64_tile_t *tile,int32_t z)
{
 int32_t v=p->ysign*((((z-p->zref)*(int32_t)p->w->yrepeat)>>3)+(int32_t)p->src->ypanning*p->period);
 /* r_tile_v with the part's own P(tilesizy) */
 if(!(tile->flags&B64_TILE_WRAPS))return r_tile_v(tile,tilesiz[p->picnum].y,v);
 return tile->height==p->period ? v : (int32_t)r_div_pow2((int64_t)v*tile->height,p->period_k);
}
static int32_t u_of(const part_t *p,const b64_tile_t *tile,int32_t t)
{
 int32_t along=p->w->cstat&CSTAT_WALL_XFLIP ? 65536-t : t,source=tilesiz[p->picnum].x;
 int32_t u=(int32_t)p->src->xpanning*256+(int32_t)(((int64_t)p->w->xrepeat*along)>>5);
 return tile->width==source ? u : (int32_t)(((int64_t)u*tile->width)/source);
}
static int32_t along_of(int32_t a,int32_t b,int32_t t) { return a+(int32_t)(((int64_t)(b-a)*t)>>16); }
int r_wall_surface(int32_t sect,int32_t index,int part,rsurf_t *s,part_t *p,int listed)
{
 int32_t lo=0,hi=0,v; int e,k;
 if(!describe(sect,index,part,p))return 0;
 r_surf_clear(s);
 if(!b64_tile_info(p->picnum,1,&s->tile))return 0;
 s->picnum=p->picnum; s->pal=p->src->pal;
 s->repeat_s=s->repeat_t=REPEAT_WRAP; s->pass=PASS_OPAQUE;
 if(part==PART_MASKED) {
  s->pass=PASS_CUTOUT;
  if(p->w->cstat&CSTAT_WALL_TRANSLUCENT) {
   /* build-render.md 5.3: the plain level is the more transparent one. */
   s->pass=PASS_BLEND; s->blend=p->w->cstat&CSTAT_WALL_TRANS_FLIP ? B64_GPU_BLEND66 : B64_GPU_BLEND33;
  }
 }
 /* The collection takes the item's key and pieces only: a one-piece
  * tile's piece needs no heights' v (the draw finds them). */
 if(!listed && s->tile.pieces==1u) { s->mask[0]=1u; return 1; }
 s->shade=p->src->shade; s->vis=r_sector_vis(sect);
 p->ysign=p->src->cstat&CSTAT_WALL_YFLIP ? -1 : 1;
 for(p->period=1,p->period_k=0;p->period<tilesiz[p->picnum].y;p->period<<=1)++p->period_k;
 for(e=0;e<2;++e)for(k=0;k<2;++k) {
  int32_t t=e ? p->t1 : p->t0;
  p->z[e][k]=along_of(k ? p->bottom[0] : p->top[0],k ? p->bottom[1] : p->top[1],t);
  p->v[e][k]=v=v_of(p,&s->tile,p->z[e][k]);
  if((!e && !k) || v<lo)lo=v;
  if((!e && !k) || v>hi)hi=v;
 }
 r_piece_range(&s->tile,1,lo,hi,s->mask);
 return 1;
}
void r_wall_draw(const part_t *p,const rsurf_t *s)
{
 rvert_t v[4]; int e;   /* four corners, not a whole rpoly_t: a short stack frame */
 /* A top, B top, B bottom, A bottom: each end's position and u once. */
 for(e=0;e<2;++e) {
  int32_t t=e ? p->t1 : p->t0,*top=v[e].a,*bottom=v[3-e].a;
  top[AX]=bottom[AX]=(p->ax-rf.view.x)*16+(int32_t)(((int64_t)(p->bx-p->ax)*t)>>12);
  top[AY]=bottom[AY]=(p->ay-rf.view.y)*16+(int32_t)(((int64_t)(p->by-p->ay)*t)>>12);
  top[AZ]=p->z[e][0]-rf.view.z; bottom[AZ]=p->z[e][1]-rf.view.z;
  top[AU]=bottom[AU]=u_of(p,&s->tile,t);
  top[AV]=p->v[e][0]; bottom[AV]=p->v[e][1];
  r_view_pair(&v[e],&v[3-e]);
 }
 r_draw_v(v,4,s);
 r_draw_end(s);
}
#ifdef B64_BAKE_COOK
/* The cook's bake (engine/render/bake_unit.c): the part's four corners as r_wall_draw
 * makes them, in world terms: x, y (map units x 16) and z relative to the
 * origin in place of side, up and depth, u and v as drawn. */
__attribute__((noinline,cold)) void r_wall_world(const part_t *p,const rsurf_t *s,cpoly_t *c,int32_t ox,int32_t oy,int32_t oz)
{
 int e;
 c->n=4;
 for(e=0;e<2;++e) {
  int32_t t=e ? p->t1 : p->t0,*top=c->v[e].a,*bottom=c->v[3-e].a;
  top[CS]=bottom[CS]=(p->ax-ox)*16+(int32_t)(((int64_t)(p->bx-p->ax)*t)>>12);
  top[CUP]=bottom[CUP]=(p->ay-oy)*16+(int32_t)(((int64_t)(p->by-p->ay)*t)>>12);
  top[CD]=p->z[e][0]-oz; bottom[CD]=p->z[e][1]-oz;
  top[CU]=bottom[CU]=u_of(p,&s->tile,t);
  top[CV]=p->v[e][0]; bottom[CV]=p->v[e][1];
 }
}
/* Baking: the part has no surface for the sector's and its neighbour's
 * heights and stats (describe's refusals but the picture's range). */
__attribute__((noinline,cold)) int r_wall_absent(int32_t sect,int32_t index,int part)
{
 part_t p; int32_t pic;
 if(describe(sect,index,part,&p))return 0;
 pic=b64_render_animate(wall[index].picnum,rf.view.clock);
 return pic>=0 && pic<numtiles;
}
#endif
/* Whether sector `sect` is seen into through two-sided wall `index`
 * (build-render.md 1.4 and 4.1): not through a 1-way wall; otherwise where
 * the opening is higher than nothing at either end. Two parallaxed
 * ceilings (floors) do not narrow the view. */
int r_wall_open(int32_t sect,int32_t index)
{
 const walltype *w=&wall[index],*b=&wall[w->point2]; const sectortype *s=&sector[sect],*n;
 int32_t c,f,nc,nf; int e,sky_top,sky_bottom;
 if(w->nextsector<0 || (w->cstat&CSTAT_WALL_1WAY))return 0;
 n=&sector[w->nextsector];
 sky_top=(s->ceilingstat&CSTAT_SECTOR_PARALLAX) && (n->ceilingstat&CSTAT_SECTOR_PARALLAX);
 sky_bottom=(s->floorstat&CSTAT_SECTOR_PARALLAX) && (n->floorstat&CSTAT_SECTOR_PARALLAX);
 if(sky_top || sky_bottom)return 1;
 /* Most openings are open at the first end: two heights, not four. */
 for(e=0;e<2;++e) {
  const walltype *at=e ? b : w;
  getzsofslope((int16_t)sect,at->x,at->y,&c,&f);
  getzsofslope(w->nextsector,at->x,at->y,&nc,&nf);
  if(imax(c,nc)<imin(f,nf))return 1;
 }
 return 0;
}
