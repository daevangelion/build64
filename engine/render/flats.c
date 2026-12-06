/* SPDX-License-Identifier: MIT */
/* Floors and ceilings (docs/specs/build-render.md sections 1.2, 1.3, 3):
 * convex polygons over the sector's wall points (the cook's, or made from
 * the live points where the game moved them: flatlive.c), lifted to the
 * live heights, textured from the map plane. */
#include "engine/render/rintern.h"
#include "b64/mem.h"
typedef struct {
 int32_t stat,picnum,heinum,xpan,ypan;
 int32_t ax,ay,dx,dy;       /* first wall and its direction */
 uint32_t length_q8;        /* its length */
 uint32_t stretch_q16;      /* sqrt(1 + (heinum/4096)^2) for an aligned slope */
 int32_t usize,vsize;       /* source tile size */
 /* set by the draw: P(usize), P(vsize); the source rows the cooked
  * height covers, and log2 of it when that is a power of two, else -1;
  * log2 of usize when that is a power of two, else -1; the divisions by
  * length_q8, usize and rows a corner's u and v take (r_recip_div) */
 int32_t uperiod,vperiod,rows,rows_k,usize_k;
 r_recip_t length_r,usize_r,rows_r;
} flat_t;
static uint32_t root64(uint64_t n)
{
 uint64_t r=0,bit;
 if(!n)return 0;
 bit=(uint64_t)1<<((63-__builtin_clzll(n))&~1);   /* the largest power of 4 <= n */
 while(bit) {
  if(n>=r+bit) { n-=r+bit; r=(r>>1)+bit; } else r>>=1;
  bit>>=2;
 }
 return (uint32_t)r;
}
/* The largest k with 2^k <= n, at least 1 (build-render.md section 0). */
static int32_t period_of(int32_t n) { int32_t k=1; while((2<<k)<=n)++k; return 1<<k; }
static int describe(int32_t sect,int ceiling,flat_t *f)
{
 const sectortype *s=&sector[sect];
 f->stat=ceiling ? s->ceilingstat : s->floorstat;
 f->picnum=b64_render_animate(ceiling ? s->ceilingpicnum : s->floorpicnum,rf.view.clock);
 f->heinum=f->stat&CSTAT_SECTOR_SLOPE ? (ceiling ? s->ceilingheinum : s->floorheinum) : 0;
 f->xpan=ceiling ? s->ceilingxpanning : s->floorxpanning;
 f->ypan=ceiling ? s->ceilingypanning : s->floorypanning;
 if(f->picnum<0 || f->picnum>=numtiles)return 0;
 f->usize=tilesiz[f->picnum].x; f->vsize=tilesiz[f->picnum].y;
 return 1;
}
/* The last floor or ceiling r_flat_surface described (sect -1: none):
 * submit draws it next (r_flat_draw), without describing it again. */
static flat_t kept;
static int32_t kept_sect=-1;
static int kept_ceiling;
#if B64_SW
/* Stat bits 7 and 8 (rf.map->flatstat): 1 masked (texel 255 transparent),
 * 2 translucent, 3 the other translucency level (build-render.md 3.2;
 * r_blend). Shadow Warrior's table takes 0.29 of one index's colour and
 * 0.71 of the other's (least-squares fit of transluc.bin); level 3 is the
 * one that shows the surface at 0.29: the water (tile 780, code 3) of the
 * oracle's pic/bullet/water-above shows the pool floor through it. */
__attribute__((noinline,cold)) static void flat_blend(rsurf_t *s,int32_t stat)
{
 switch((stat>>7)&3) {
 case 1: if(s->tile.flags&B64_TILE_MASKED)s->pass=PASS_CUTOUT; break;
 default: s->pass=PASS_BLEND; s->blend=r_blend(((stat>>7)&3)==3); break;
 }
}
#endif
int r_flat_surface(int32_t sect,int ceiling,rsurf_t *s,int listed)
{
 flat_t *f=&kept; int32_t z;
 kept_sect=-1;
 if(!describe(sect,ceiling,f) || (f->stat&CSTAT_SECTOR_PARALLAX))return 0;
 /* build-render.md 1.3: a floor is seen from above, a ceiling from below
  * (listed: tested when the frame's items were listed) */
 if(!listed) {
  z=ceiling ? getceilzofslope((int16_t)sect,rf.view.x,rf.view.y) : getflorzofslope((int16_t)sect,rf.view.x,rf.view.y);
  if(ceiling ? rf.view.z<=z : rf.view.z>=z)return 0;
 }
 r_got(f->picnum);
 r_surf_clear(s);
 if(!b64_tile_info(f->picnum,1,&s->tile))return 0;
 s->picnum=f->picnum; s->pal=ceiling ? sector[sect].ceilingpal : sector[sect].floorpal;
 s->pass=PASS_OPAQUE; s->repeat_s=s->repeat_t=REPEAT_WRAP;
#if B64_SW
 if((f->stat&0x180) && rf.map->flatstat)flat_blend(s,f->stat);
#endif
 r_all_pieces(s);
 if(!listed)return 1;   /* the collection takes the key and pieces only */
 s->shade=ceiling ? sector[sect].ceilingshade : sector[sect].floorshade;
 s->vis=r_sector_vis(sect);
 kept_sect=sect; kept_ceiling=ceiling;
 return 1;
}
/* build-render.md 3.1, in cooked texels * 256. */
static void texture(const flat_t *f,const b64_tile_t *tile,int32_t x,int32_t y,int32_t *u,int32_t *v)
{
 int64_t a,b,t; int shift=f->stat&8 ? 5 : 4;
 if(!(f->stat&64)) { a=(int64_t)x<<shift; b=-((int64_t)y<<shift); }
 else if(!f->length_q8)a=b=0;
 else {
  int32_t rx=x-f->ax,ry=y-f->ay;
  a=r_recip_div(&f->length_r,((r_mul(rx,f->dx)+r_mul(ry,f->dy))<<8)<<shift);
  b=r_recip_div(&f->length_r,((r_mul(ry,f->dx)-r_mul(rx,f->dy))<<8)<<shift);
  if(f->stat&CSTAT_SECTOR_SLOPE)b=(b*f->stretch_q16)>>16;
 }
 if(f->stat&4) { t=a; a=b; b=t; }
 if(f->stat&16)a=-a;
 if(f->stat&32)b=-b;
 a+=r_mul(f->xpan,f->uperiod); b+=r_mul(f->ypan,f->vperiod);
 if(tile->width!=f->usize)a=f->usize_k>=0 ? r_div_pow2(a*tile->width,f->usize_k) : r_recip_div(&f->usize_r,a*tile->width);
 if(tile->height!=f->rows)b=f->rows_k>=0 ? r_div_pow2(b*tile->height,f->rows_k) : r_recip_div(&f->rows_r,b*tile->height);
 *u=(int32_t)a; *v=(int32_t)b;
}
/* Heights over the sector: its z, or the slope through the first wall
 * (build-world.md, Slopes: getflorzofslope's integers, with the terms of
 * the sector found once instead of at every corner, the division by the
 * length too: r_recip_div, scale's quotient). */
typedef struct { int32_t z0, wx, wy, dx, dy, length, heinum; r_recip_t length_r; } heights_t;
static void heights_of(const flat_t *f,int32_t sect,int ceiling,heights_t *h)
{
 const sectortype *sec=&sector[sect]; const walltype *w=&wall[sec->wallptr],*b=&wall[w->point2];
 h->z0=ceiling ? sec->ceilingz : sec->floorz;
 h->length=0;
 if(!(f->stat&CSTAT_SECTOR_SLOPE))return;
 h->wx=w->x; h->wy=w->y; h->heinum=f->heinum;
 h->dx=(int32_t)((uint32_t)b->x-(uint32_t)w->x); h->dy=(int32_t)((uint32_t)b->y-(uint32_t)w->y);
 h->length=(int32_t)((uint32_t)ksqrt((uint32_t)h->dx*(uint32_t)h->dx+(uint32_t)h->dy*(uint32_t)h->dy)<<5);
 if(h->length)r_recip(&h->length_r,(uint64_t)h->length);
}
static inline int32_t height_at(const heights_t *h,int32_t x,int32_t y)
{
 int32_t j;
 if(!h->length)return h->z0;
 /* dmulscale3 */
 j=(int32_t)((r_mul(h->dx,(int32_t)((uint32_t)y-(uint32_t)h->wy))+r_mul((int32_t)(0u-(uint32_t)h->dy),(int32_t)((uint32_t)x-(uint32_t)h->wx)))>>3);
 return (int32_t)((uint32_t)h->z0+(uint32_t)(int32_t)r_recip_div(&h->length_r,r_mul(h->heinum,j)));
}
/* Corners of the sector being drawn, each made once for its polygons (a
 * corner is shared by several of them): the back end's vertex (sideways
 * offset, height, depth; u and v once a polygon using it is drawn) and
 * the planes it is outside of. A polygon wholly outside one plane is not
 * drawn (most of a wide view's floor polygons: 621 of 960 at CP03 tick
 * 5); one inside every plane goes to the back end as its corners are
 * (r_draw_c), and only a polygon to clip has its corners made again with
 * every attribute (r_draw_out). Two more planes are the columns the
 * sector was seen through (render.c: the hull of its flood spans, a
 * column wider each side): a floor shows nowhere else, every other
 * column being covered by the nearer walls the flood passed (CPBB03 tick
 * 4: 45 of 272 polygons left out, CP05 tick 421 21 of 151). */
#define CORNERS 512
#define LEFT_OF_SPAN 64u
#define RIGHT_OF_SPAN 128u
static cvert_t *corner;  /* [CORNERS], `render` row (as many bytes as 256 corners of every attribute) */
void r_flats_boot(void)
{
 corner=b64_mem_alloc(B64_MEM_render,CORNERS*sizeof(*corner));
}
/* The draw's view of the flat: the columns' planes as 160 side against
 * k depth (k = column - 160), heights, the sector's first wall. */
typedef struct { const flat_t *f; const rsurf_t *s; heights_t h; int64_t kleft, kright; int32_t first; int ceiling; } draw_t;
static inline unsigned span_planes(const draw_t *d,int32_t side,int32_t depth)
{
 int64_t x=(int64_t)B64_GPU_FOCAL_X*side;
 return (x<d->kleft*depth ? LEFT_OF_SPAN : 0u)|(x>d->kright*depth ? RIGHT_OF_SPAN : 0u);
}
/* Every attribute of a corner, for the clipper (r_view_vertex: a mirror's
 * or a rolled view's too). */
static void corner_at(const draw_t *d,uint32_t index,rvert_t *out)
{
 const walltype *w=&wall[d->first+(int32_t)index]; int32_t *a=out->a;
 a[AX]=(w->x-rf.view.x)*16; a[AY]=(w->y-rf.view.y)*16; a[AZ]=height_at(&d->h,w->x,w->y)-rf.view.z;
 r_view_vertex(out);
 texture(d->f,&d->s->tile,w->x,w->y,&a[AU],&a[AV]);
}
/* The back-end corner and its planes in a mirror's or a rolled view. */
__attribute__((noinline,cold)) static unsigned corner_special(const draw_t *d,uint32_t index,cvert_t *o)
{
 rvert_t v;
 corner_at(d,index,&v);
 r_back_end(&v,o);
 return r_outside(v.a,d->s);
}
/* The corner's back-end vertex but u, v (r_view_vertex's terms, as
 * to_back_end takes them) and its planes. */
static inline unsigned corner_back(const draw_t *d,uint32_t index,cvert_t *o)
{
 const walltype *w; int32_t x,y,z,depth,side,wide,top,bottom;
 if(rf.special)return corner_special(d,index,o);
 w=&wall[d->first+(int32_t)index];
 x=(w->x-rf.view.x)*16; y=(w->y-rf.view.y)*16; z=height_at(&d->h,w->x,w->y)-rf.view.z;
 depth=(int32_t)((r_mul(rf.cosine,x)+r_mul(rf.sine,y))>>14); side=(int32_t)((r_mul(rf.cosine,y)-r_mul(rf.sine,x))>>14);
 wide=depth+(depth>>4)+16;
 top=(int32_t)(r_mul(depth,rf.ktop_q8)>>8)+z+16; bottom=(int32_t)(r_mul(depth,rf.kbottom_q8)>>8)-z+16;
 o->a[CS]=side; o->a[CUP]=-z; o->a[CD]=depth;
 return (depth<B64_GPU_NEAR*16 ? 1u : 0u)|(depth>rf.far_q4 ? 2u : 0u)|(wide+side<0 ? 4u : 0u)|(wide-side<0 ? 8u : 0u)|
        (top<0 ? 16u : 0u)|(bottom<0 ? 32u : 0u)|span_planes(d,side,depth);
}
static void corner_uv(const draw_t *d,uint32_t index,cvert_t *o)
{
 const walltype *w=&wall[d->first+(int32_t)index];
 texture(d->f,&d->s->tile,w->x,w->y,&o->a[CU],&o->a[CV]);
}
/* Every attribute of a made corner, for the clipper: r_view_vertex's
 * values from its back-end vertex (the plain view only). */
static void corner_full(const draw_t *d,uint32_t index,const cvert_t *c,rvert_t *out)
{
 const walltype *w=&wall[d->first+(int32_t)index]; int32_t *a=out->a,depth=c->a[CD],wide=depth+(depth>>4)+16;
 a[AX]=(w->x-rf.view.x)*16; a[AY]=(w->y-rf.view.y)*16; a[AZ]=-c->a[CUP]; a[AU]=c->a[CU]; a[AV]=c->a[CV];
 a[AD]=depth; a[AL]=wide+c->a[CS]; a[AR]=wide-c->a[CS];
 a[AT]=(int32_t)(r_mul(depth,rf.ktop_q8)>>8)+a[AZ]+16; a[AB]=(int32_t)(r_mul(depth,rf.kbottom_q8)>>8)-a[AZ]+16;
}
/* The terms texture() takes for the flat described in f: the first wall's
 * plane (relative alignment) and the stretch of a sloped one, the periods,
 * the cooked size's scales and the divisions they take. Shared by the draw
 * and the cook's bake (r_flat_bake), so the lists hold the u, v the draw
 * gives: until M8 M64Render the bake left the divisions unset and every
 * relatively aligned flat (stat bit 6, most sloped ones) was baked with
 * the last drawn flat's (E1M1's coffin lid 9: one colour from the lists,
 * textured when drawn today's way from on top of it). */
static void flat_setup(flat_t *f,int32_t sect,const rsurf_t *s)
{
 f->length_q8=f->stretch_q16=0;
 if(f->stat&64) {
  const walltype *w=&wall[sector[sect].wallptr],*b=&wall[w->point2];
  f->ax=w->x; f->ay=w->y; f->dx=b->x-w->x; f->dy=b->y-w->y;
  f->length_q8=root64(((uint64_t)((int64_t)f->dx*f->dx+(int64_t)f->dy*f->dy))<<16);
  if(f->stat&CSTAT_SECTOR_SLOPE)f->stretch_q16=root64(((uint64_t)(4096*4096)+(uint64_t)((int64_t)f->heinum*f->heinum))<<8);
 }
 f->uperiod=period_of(f->usize); f->vperiod=period_of(f->vsize); f->rows=f->vsize; f->rows_k=-1;
 /* a power-of-two row count or source width (most floors): the scale to
  * the cooked size is a shift (the division's rounding, r_div_pow2) */
 if(s->tile.flags&B64_TILE_WRAPS)for(f->rows=1,f->rows_k=0;f->rows<f->vsize;f->rows<<=1)++f->rows_k;
 else if(f->vsize>0 && !(f->vsize&(f->vsize-1)))for(f->rows_k=0;(1<<f->rows_k)<f->vsize;)++f->rows_k;
 f->usize_k=-1;
 if(f->usize>0 && !(f->usize&(f->usize-1)))for(f->usize_k=0;(1<<f->usize_k)<f->usize;)++f->usize_k;
 if(f->length_q8)r_recip(&f->length_r,f->length_q8);
 if(f->usize_k<0 && f->usize>0 && s->tile.width!=f->usize)r_recip(&f->usize_r,(uint64_t)f->usize);
 if(f->rows_k<0 && f->rows>0 && s->tile.height!=f->rows)r_recip(&f->rows_r,(uint64_t)f->rows);
}
void r_flat_draw(int32_t sect,int ceiling,const rsurf_t *s,uint16_t columns)
{
 flat_t *f=&kept; draw_t d; const b64_map_t *map=rf.map; uint32_t at,end,count,k,n; rpolys_t list;
 const uint8_t *p8; const uint16_t *p16;
 uint8_t planes[CORNERS]; uint32_t textured[CORNERS/32];
 if((sect!=kept_sect || ceiling!=kept_ceiling) && !describe(sect,ceiling,f))return;
 kept_sect=-1;
 flat_setup(f,sect,s);
 r_flat_polys(sect,&list);
 p8=list.base; p16=(const uint16_t *)(const void *)list.base;
 d.f=f; d.s=s; d.ceiling=ceiling; d.first=sector[sect].wallptr;
 heights_of(f,sect,ceiling,&d.h);
 /* columns: lo / 2 << 8 | ceil(hi / 2) of the hull (render.c), 0xffff
  * none (every column: a mirror's or a rolled view) */
 if(columns==0xffffu || rf.special) { d.kleft=-((int64_t)1<<40); d.kright=(int64_t)1<<40; }
 else { d.kleft=(int32_t)(columns>>8)*2-1-160; d.kright=(int32_t)(columns&255u)*2+1-160; }
 n=(uint32_t)sector[sect].wallnum;
 if(n>CORNERS)n=CORNERS;
 for(k=0;k<n;++k)planes[k]=(uint8_t)corner_back(&d,k,&corner[k]);
 for(k=0;k<CORNERS/32;++k)textured[k]=0;
 /* the loader checked every count (3..B64_MAP_POLY_MAX) and wall number;
  * flatcut.c makes them so */
 for(at=list.at,end=list.end;at<end;at+=count) {
  unsigned out=0,all=~0u; cpoly_t c;
  count=map->polywide ? p16[at] : p8[at];
  ++at;
  for(k=0;k<count;++k) {
   uint32_t index=map->polywide ? p16[at+k] : p8[at+k];
   unsigned o;
   if(index<n)o=planes[index];
   else { o=corner_back(&d,index,&c.v[k]); corner_uv(&d,index,&c.v[k]); }
   out|=o; all&=o;
  }
  if(all)continue;
  out&=~(LEFT_OF_SPAN|RIGHT_OF_SPAN);
  for(k=0;k<count;++k) {
   uint32_t index=map->polywide ? p16[at+k] : p8[at+k];
   if(index>=n)continue;
   if(!(textured[index>>5]&(1u<<(index&31)))) { corner_uv(&d,index,&corner[index]); textured[index>>5]|=1u<<(index&31); }
   c.v[k]=corner[index];
  }
  if(out) {
   rvert_t poly[B64_MAP_POLY_MAX];
  for(k=0;k<count;++k) {
   uint32_t index=map->polywide ? p16[at+k] : p8[at+k];
    if(index<n && !rf.special)corner_full(&d,index,&c.v[k],&poly[k]); else corner_at(&d,index,&poly[k]);
  }
   r_draw_out(poly,(int)count,s,out);
   continue;
  }
  c.n=(int)count;
  r_draw_c(&c,s);
 }
 r_draw_end(s);
}
#ifdef B64_BAKE_COOK
/* The cook's bake (engine/render/bake_unit.c): every polygon of the flat r_flat_surface
 * just described (listed), its corners in world terms (x, y in map units
 * x 16 and z relative to the origin in place of side, up and depth; u, v
 * as r_flat_draw takes them), through r_draw_c and r_draw_end (the bake's
 * sink takes the strips). */
__attribute__((noinline,cold)) void r_flat_bake(int32_t sect,int ceiling,const rsurf_t *s,int32_t ox,int32_t oy,int32_t oz)
{
 flat_t *f=&kept; heights_t h; const b64_map_t *map=rf.map; uint32_t at,end,count,k;
 const uint8_t *p8=map->polys; const uint16_t *p16=(const uint16_t *)(const void *)map->polys;
 int32_t first=sector[sect].wallptr;
 if((sect!=kept_sect || ceiling!=kept_ceiling) && !describe(sect,ceiling,f))return;
 kept_sect=-1;
 flat_setup(f,sect,s);
 heights_of(f,sect,ceiling,&h);
 for(at=map->polyfirst[sect],end=map->polyfirst[sect+1];at<end;at+=count) {
  cpoly_t c;
  count=map->polywide ? p16[at] : p8[at];
  ++at;
  for(k=0;k<count;++k) {
   const walltype *w=&wall[first+(int32_t)(map->polywide ? p16[at+k] : p8[at+k])]; int32_t *a=c.v[k].a;
   a[CS]=(w->x-ox)*16; a[CUP]=(w->y-oy)*16; a[CD]=height_at(&h,w->x,w->y)-oz;
   texture(f,&s->tile,w->x,w->y,&a[CU],&a[CV]);
  }
  c.n=(int)count;
  r_draw_c(&c,s);
 }
 r_draw_end(s);
}
#endif
