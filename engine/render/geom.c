/* SPDX-License-Identifier: MIT */
/* Polygon clipping and submission (docs/design/render.md section 4). */
#include <string.h>
#include "engine/render/rintern.h"
#include "b64/mem.h"
#include "engine/core/sys.h"
#define NEAR_Q4 (B64_GPU_NEAR*16)
#define FAR_Q4 (B64_GPU_FAR*16)
#define GRID_Q8 (512*256)  /* a polygon spans at most this many texels */
/* What a polygon may span from its rebased origin (a whole period at or
 * below its least u or v): the back end's s, t are 1/32 texels in 16 bits. */
#define RANGE_Q8 (1023*256)
#define DEPTH_CUTS 8
#define BAND_SETS 32u  /* direct mapped by (shade, V, flat): a power of two */
#define STRIP_MAX 512u
#define STRIP_VERTS 2560u
#define NIL 0xffffu
typedef char attrs_are_5_and_10[CATTRS==5 && ATTRS==10 ? 1 : -1];  /* clip_n copies by hand */
/* A polygon's least and greatest depth, u and v: found in the pass that
 * makes its vertices and handed down the cuts with it (a cut polygon finds
 * its own). */
typedef struct { int32_t dlo, dhi, ulo, uhi, vlo, vhi; } ext_t;
/* The strips of the surface being drawn, ready for the back end, chained
 * per piece in the order they were cut; r_draw_end draws them piece by
 * piece. */
typedef struct { uint16_t first, next; uint8_t n, piece; } strip_t;
static strip_t *strips;            /* [STRIP_MAX], `render` row */
static b64_gpu_vertex_t *strip_v;  /* [STRIP_VERTS], `render` row */
static uint16_t head[256], tail[256];
static unsigned nstrips, nverts;
static int heads_clear;
/* The last material sent: surfaces sorted by tile often bind the same piece
 * one after the other, and the back end would only find nothing to load. */
static b64_gpu_material_t sent;
static int sent_valid;
/* The last bind: bound again (the sort puts a picture's surfaces in a row:
 * E4M5 tick 591's 302 sprites bind 246 times in 29 runs of one picture and
 * lookup) it needs neither the tile cache nor the comparison with `sent`:
 * its material is the one sent, or none when `ok` is 0. Exact within a
 * frame: a piece drawn this frame is never evicted and its colours are
 * kept per (tile, lookup) for the frame; a piece not resident stays so
 * until the next frame (it arrives then, or its read was refused), so its
 * stand-in is bound again (tilecache.c). rect: the piece's rectangle
 * (b64_tile_piece_t), NULL for the whole piece or a stand-in. */
static struct { int32_t picnum; unsigned piece, version, pal, flags; int ok, standin; const uint8_t *rect; } again;
/* the shift (b64_gpu_material_t) is compared with the flags: flags | shift << 8 */
#if B64_SW
#define BIND_FLAGS(m) ((unsigned)(m).flags|(unsigned)(m).shift<<8)
#define SENT_SHIFT(m) ((m).shift==sent.shift)
#else
#define BIND_FLAGS(m) ((m).flags)
#define SENT_SHIFT(m) 1
#endif
static int again_valid;
void r_material_reset(void) { sent_valid=again_valid=0; }
/* Depth band cuts (r_draw) of the last few (shade, V) pairs: the surfaces
 * of a frame alternate between a few of them. */
/* cut: the two band edges, the two clamp levels, DEPTH_CUTS levels and the
 * two of the fog */
#define BAND_CUTS (DEPTH_CUTS+6)
/* unit: the depth (Q4) of E, the cuts' k^2 * E; hard: a bit per cut that
 * is not one of those (band edges, clamps, fog) */
typedef struct { int32_t shade, vis, fog, unit; uint16_t hard; uint8_t valid, flat, n; int32_t cut[BAND_CUTS]; } bands_t;
typedef char bands_hard_bits[BAND_CUTS<=16 ? 1 : -1];
static bands_t *band_sets;  /* [BAND_SETS], `render` row */
/* The surface's one piece, bound by its first polygon drawn whole: -1 not
 * yet, 0 not drawn (a stand-in that would be a block), 1 bound. */
static int whole_bound=-1;
#ifdef B64_STANDIN_LOG
/* Diagnostic builds (make B64_STANDIN_LOG=1): runs of consecutive frames in
 * which one piece is drawn as its stand-in, logged when a run of at least
 * 8 frames ends (`standin-run:`) and by r_standin_flush at a scene's end. */
#include "engine/core/log.h"
#define STANDIN_SLOTS 64u
static struct { int32_t pic; uint32_t piece, first, last; } runs[STANDIN_SLOTS];
static void standin_end(unsigned k)
{
 if(runs[k].last-runs[k].first+1u>=8u)
  log_printf("standin-run: pic=%ld piece=%lu frames=%lu first_frame=%lu\n",(long)runs[k].pic-1,(unsigned long)runs[k].piece,
             (unsigned long)(runs[k].last-runs[k].first+1u),(unsigned long)runs[k].first);
 runs[k].pic=0; runs[k].piece=0;
}
static void standin_note(int32_t pic,unsigned piece)
{
 unsigned k,free=STANDIN_SLOTS,old=0;
 for(k=0;k<STANDIN_SLOTS;++k) {
  if(runs[k].pic && runs[k].last+1u<rf.frame)standin_end(k);
  if(runs[k].pic==pic+1 && runs[k].piece==piece) { runs[k].last=rf.frame; return; }
  if(!runs[k].pic && free==STANDIN_SLOTS)free=k;
  if(runs[k].first<runs[old].first)old=k;
 }
 if(free==STANDIN_SLOTS) { standin_end(old); free=old; }
 runs[free].pic=pic+1; runs[free].piece=piece; runs[free].first=runs[free].last=rf.frame;
}
void r_standin_flush(void)
{
 unsigned k;
 for(k=0;k<STANDIN_SLOTS;++k)if(runs[k].pic)standin_end(k);
}
#endif
void r_geom_boot(void)
{
 strips=b64_mem_alloc(B64_MEM_render,STRIP_MAX*sizeof(*strips));
 strip_v=b64_mem_alloc(B64_MEM_render,STRIP_VERTS*sizeof(*strip_v));
}
void r_bands_boot(void)
{
 band_sets=b64_mem_alloc(B64_MEM_render,BAND_SETS*sizeof(*band_sets));
 memset(band_sets,0,BAND_SETS*sizeof(*band_sets));
 r_cut=b64_mem_alloc(B64_MEM_render,2u*sizeof(*r_cut));
}
/* A rolled view (docs/design/render.md 9): side and up turned about the
 * screen centre before the view planes are taken, so the planes are the
 * rotated screen's edges; AZ keeps the world z (sprites are cut at it) and
 * the back end's side and up come back from the planes (to_back_end). Out
 * of the hot code: a view with tilt 0 never comes here. */
__attribute__((noinline,cold)) static void rolled(rvert_t *v,int32_t d,int32_t side)
{
 int64_t up=-(int64_t)v->a[AZ];
 int32_t s2=(int32_t)((rf.roll[0]*(int64_t)side+rf.roll[1]*up+rf.roll[2]*(int64_t)d)>>14);
 int32_t u2=(int32_t)((rf.roll[3]*(int64_t)side+rf.roll[4]*up+rf.roll[5]*(int64_t)d)>>14);
 int32_t wide=d+(d>>4)+16;
 v->a[AD]=d; v->a[AL]=wide+s2; v->a[AR]=wide-s2;
 v->a[AT]=(int32_t)(((int64_t)d*rf.ktop_q8)>>8)-u2+16;
 v->a[AB]=(int32_t)(((int64_t)d*rf.kbottom_q8)>>8)+u2+16;
}
/* A mirror's or a rolled view's vertex (rf.special): the plain view's code
 * has neither the flip nor the roll. */
__attribute__((noinline,cold)) static void special(rvert_t *v,int32_t d,int32_t side)
{
 int32_t wide=d+(d>>4)+16;
 side=(side^rf.flip)-rf.flip;   /* a mirror's view is drawn left-right flipped */
 if(rf.tilted) { rolled(v,d,side); return; }
 v->a[AD]=d; v->a[AL]=wide+side; v->a[AR]=wide-side;
 v->a[AT]=(int32_t)(((int64_t)d*rf.ktop_q8)>>8)+v->a[AZ]+16;
 v->a[AB]=(int32_t)(((int64_t)d*rf.kbottom_q8)>>8)-v->a[AZ]+16;
}
void r_view_vertex(rvert_t *v)
{
 int32_t x=v->a[AX],y=v->a[AY];
 int32_t d=(int32_t)((r_mul(rf.cosine,x)+r_mul(rf.sine,y))>>14),side=(int32_t)((r_mul(rf.cosine,y)-r_mul(rf.sine,x))>>14);
 int32_t wide=d+(d>>4)+16;
 if(rf.special) { special(v,d,side); return; }
 v->a[AD]=d; v->a[AL]=wide+side; v->a[AR]=wide-side;
 v->a[AT]=(int32_t)(r_mul(d,rf.ktop_q8)>>8)+v->a[AZ]+16;
 v->a[AB]=(int32_t)(r_mul(d,rf.kbottom_q8)>>8)-v->a[AZ]+16;
}
void r_view_pair(rvert_t *v,rvert_t *w)
{
 int32_t x=v->a[AX],y=v->a[AY];
 int32_t d=(int32_t)((r_mul(rf.cosine,x)+r_mul(rf.sine,y))>>14),side=(int32_t)((r_mul(rf.cosine,y)-r_mul(rf.sine,x))>>14);
 int32_t wide=d+(d>>4)+16,top=(int32_t)(r_mul(d,rf.ktop_q8)>>8)+16,bottom=(int32_t)(r_mul(d,rf.kbottom_q8)>>8)+16;
 if(rf.special) { special(v,d,side); special(w,d,side); return; }
 v->a[AD]=w->a[AD]=d; v->a[AL]=w->a[AL]=wide+side; v->a[AR]=w->a[AR]=wide-side;
 v->a[AT]=top+v->a[AZ]; v->a[AB]=bottom-v->a[AZ];
 w->a[AT]=top+w->a[AZ]; w->a[AB]=bottom-w->a[AZ];
}
/* One clipper for both vertex kinds: vertices are `attrs` int32 each.
 * The point of edge p-q where attribute `attr` equals `value`; the ends are
 * taken in a fixed order (by the first three attributes, a position) so
 * that two polygons sharing the edge get the same point. One division per
 * cut edge, then a multiply per attribute. */
static void cross(const int32_t *p,const int32_t *q,int attrs,int attr,int32_t value,int32_t *out)
{
 const int32_t *lo=p,*hi=q; int64_t num,den,part; int k;
 if(q[0]<p[0] || (q[0]==p[0] && (q[1]<p[1] || (q[1]==p[1] && q[2]<p[2])))) { lo=q; hi=p; }
 num=(int64_t)value-lo[attr]; den=(int64_t)hi[attr]-lo[attr];
 if(den<0) { num=-num; den=-den; }
 part=(num<<30)/den;
 for(k=0;k<attrs;++k)out[k]=lo[k]+(int32_t)((((int64_t)hi[k]-lo[k])*part+((int64_t)1<<29))>>30);
 out[attr]=value;
}
/* Keep the part of polygon `in` (n vertices) with attr >= value (keep_ge)
 * or <= value into `out`. Returns the vertex count of what is left, n when
 * nothing is cut (out untouched), 0 when nothing is left. */
static int clip_n(const int32_t *in,int n,int32_t *out,int attrs,int attr,int32_t value,int keep_ge)
{
 int i,inside=0,m=0;
 for(i=0;i<n;++i)inside+=keep_ge ? in[i*attrs+attr]>=value : in[i*attrs+attr]<=value;
 if(inside==n)return -1;
 if(!inside)return 0;
 for(i=0;i<n;++i) {
  const int32_t *p=&in[(i ? i-1 : n-1)*attrs],*q=&in[i*attrs];
  int pin=keep_ge ? p[attr]>=value : p[attr]<=value;
  int qin=keep_ge ? q[attr]>=value : q[attr]<=value;
  if(pin!=qin) {
   if(m==RPOLY_MAX)sys_error("render: clipped polygon exceeds %d vertices",RPOLY_MAX);
   cross(p,q,attrs,attr,value,&out[(m++)*attrs]);
  }
  if(qin) {
   if(m==RPOLY_MAX)sys_error("render: clipped polygon exceeds %d vertices",RPOLY_MAX);
   int32_t *o=&out[(m++)*attrs];
   /* attrs is CATTRS (5) or ATTRS (10): copied without a library call */
   o[0]=q[0]; o[1]=q[1]; o[2]=q[2]; o[3]=q[3]; o[4]=q[4];
   if(attrs>CATTRS) { o[5]=q[5]; o[6]=q[6]; o[7]=q[7]; o[8]=q[8]; o[9]=q[9]; }
  }
 }
 return m>=3 ? m : 0;
}
const rvert_t *r_clip_v(const rvert_t *in,int *n,rvert_t *out,int attr,int32_t value,int keep_ge)
{
 int m=clip_n(in[0].a,*n,out[0].a,ATTRS,attr,value,keep_ge);
 if(m<0)return in;
 *n=m;
 return m ? out : 0;
}
static const cpoly_t *cclip(const cpoly_t *in,cpoly_t *out,int attr,int32_t value,int keep_ge)
{
 int n=clip_n(in->v[0].a,in->n,out->v[0].a,CATTRS,attr,value,keep_ge);
 if(n<0)return in;
 out->n=n;
 return n ? out : 0;
}
/* The part of p with lo <= attr <= hi; x and y are scratch. */
static const cpoly_t *between(const cpoly_t *p,cpoly_t *x,cpoly_t *y,int attr,int32_t lo,int32_t hi)
{
 p=cclip(p,x,attr,lo,1);
 if(p)p=cclip(p,p==x ? y : x,attr,hi,0);
 return p;
}
static inline void ext_first(const cvert_t *c,ext_t *e)
{ e->dlo=e->dhi=c->a[CD]; e->ulo=e->uhi=c->a[CU]; e->vlo=e->vhi=c->a[CV]; }
static inline void ext_add(const cvert_t *c,ext_t *e)
{
 if(c->a[CD]<e->dlo)e->dlo=c->a[CD];
 if(c->a[CD]>e->dhi)e->dhi=c->a[CD];
 if(c->a[CU]<e->ulo)e->ulo=c->a[CU];
 if(c->a[CU]>e->uhi)e->uhi=c->a[CU];
 if(c->a[CV]<e->vlo)e->vlo=c->a[CV];
 if(c->a[CV]>e->vhi)e->vhi=c->a[CV];
}
static void extents(const cpoly_t *p,ext_t *e)
{
 int i;
 ext_first(&p->v[0],e);
 for(i=1;i<p->n;++i)ext_add(&p->v[i],e);
}
/* floor(x / period) * period; a shift for a power of two. */
static inline int32_t floor_to(int32_t x,int32_t period)
{ return !(period&(period-1)) ? x&-period : r_floor_div(x,period)*period; }
static int is_pow2(int32_t n) { return n>0 && !(n&(n-1)); }
static int wraps_t(const rsurf_t *s) { return s->repeat_t && s->tile.pieces==1 && is_pow2(s->tile.height); }
static int16_t short_of(int32_t v) { return (int16_t)(v>32767 ? 32767 : v<-32768 ? -32768 : v); }
void r_all_pieces(rsurf_t *s)
{
 unsigned word,pieces=s->tile.pieces<256u ? s->tile.pieces : 256u;
 /* whole words of ones, then the partial word; the words after it are
  * already zero (every caller has r_surf_clear'd the surface) */
 for(word=0;pieces;++word,pieces=pieces>32u ? pieces-32u : 0)s->mask[word]=pieces>=32u ? 0xffffffffu : (1u<<pieces)-1u;
}
static int has_piece(const rsurf_t *s,unsigned piece) { return piece<256u && (s->mask[piece>>5]&(1u<<(piece&31u))); }
uint8_t b64_render_sharp;
#ifdef B64_HWSHOT
/* Diagnostic builds (B64_HWSHOT=1, plat/n64/sys.c): the drawing variant of
 * the frames up to the next hardware picture: 0 as built, 1 lists without
 * point_shift, 2 no lists, 3 TEXTURES SMOOTH. */
uint8_t b64_hw_variant;
#endif
#if B64_TILE_VIEWS
/* A tile view's picture (render.c, sw-view.md 5.4) as piece `piece`'s
 * material: its rows, no palette. Out of the hot code. */
__attribute__((noinline,cold)) static void target_material(const rsurf_t *s,unsigned piece,unsigned rows,b64_gpu_material_t *m)
{
 m->texels=(const uint8_t *)(const void *)(r_target_pixels(s->picnum)+piece*B64_GPU_TARGET*B64_GPU_TARGET_ROWS);
 m->width=B64_GPU_TARGET; m->rows=(uint16_t)rows; m->format=B64_GPU_RGBA16;
 gotpic[s->picnum>>3]|=(uint8_t)(1u<<(s->picnum&7));
}
#endif
/* Bind piece `piece` of the surface (or its stand-in): 0 when the piece is
 * not to be drawn. Its rectangle is then again.rect. known: s->tile was
 * described this frame (every surface of the renderer's own; not the
 * lists', whose descriptions are kept across frames), so the tile cache
 * takes it instead of looking the tile up again. */
static int bind(const rsurf_t *s,unsigned piece,int known)
{
 b64_tile_piece_t got; b64_gpu_material_t m; unsigned rows_here; uint32_t began=r_item_ticks(); int ok=1;
 int cutout=s->pass==PASS_CUTOUT || (s->pass==PASS_BLEND && (s->tile.flags&B64_TILE_MASKED));
 memset(&m,0,sizeof(m));
 rows_here=s->tile.height-piece*s->tile.rows;
 if(rows_here>s->tile.rows)rows_here=s->tile.rows;
 m.flags=(uint8_t)(s->blend|(cutout ? B64_GPU_CUTOUT : 0)|(s->background ? B64_GPU_NO_DEPTH : 0)|(s->bias ? B64_GPU_DECAL : 0));
 /* TEXTURES SHARP: point sampled as a POINT tile is (no half-texel tile
  * offset, no edge colour; the cut-out's alpha compare stays). */
 if(!(s->tile.flags&B64_TILE_POINT) && !b64_render_sharp)m.flags|=B64_GPU_FILTER;
 if(s->repeat_s && is_pow2(s->tile.width))m.flags|=B64_GPU_WRAP_S;
 if(wraps_t(s))m.flags|=B64_GPU_WRAP_T;
#if B64_SW
 m.shift=s->shift;
#endif
 if(again_valid && s->picnum==again.picnum && piece==again.piece && s->tile.version==again.version && s->pal==again.pal &&
    BIND_FLAGS(m)==again.flags) {
#if (defined(B64_ST_LOG) || defined(B64_TCCHECK)) && defined(B64_HOST)
  { extern int32_t b64_gpu_diag_pic; b64_gpu_diag_pic=s->picnum; }
#endif
  if(again.standin)++rf.stats->standins;
#ifdef B64_STANDIN_LOG
  if(again.standin)standin_note(s->picnum,piece);
#endif
  rf.bind_ticks+=r_item_ticks()-began;
  return again.ok;
 }
#if B64_TILE_VIEWS
 if(s->tile.format==R_TILE_TARGET) {
  target_material(s,piece,rows_here,&m);
  again.standin=0; again.rect=NULL;
 } else
#endif
 if(known ? b64_tile_use_info(s->picnum,&s->tile,piece,s->pal,&got) : b64_tile_use(s->picnum,s->tile.version,piece,s->pal,&got)) {
#if (defined(B64_ST_LOG) || defined(B64_TCCHECK)) && defined(B64_HOST)
  { extern int32_t b64_gpu_diag_pic; b64_gpu_diag_pic=s->picnum; }
#endif
  m.texels=got.texels; m.tlut=got.tlut; m.edge=got.edge; m.width=s->tile.width; m.rows=(uint16_t)rows_here;
  m.format=s->tile.format;
  again.standin=0; again.rect=got.rect;
 } else {
  /* Stand-in (architecture 4.1): a flat colour from the tile's average.
   * A picture with holes would become a solid block: leave it out. */
  ++rf.stats->standins;
#ifdef B64_STANDIN_LOG
  standin_note(s->picnum,piece);
#endif
  if(cutout)ok=0;
  m.flat=s->tile.average;
  again.standin=1; again.rect=NULL;
 }
 if(ok && !(sent_valid && m.texels==sent.texels && m.tlut==sent.tlut && m.edge==sent.edge && m.width==sent.width &&
            m.rows==sent.rows && m.format==sent.format && m.flags==sent.flags && m.flat==sent.flat && SENT_SHIFT(m))) {
  b64_gpu_material(&m); sent=m; sent_valid=1;
 }
 again.picnum=s->picnum; again.piece=piece; again.version=s->tile.version; again.pal=s->pal; again.flags=BIND_FLAGS(m); again.ok=ok;
 again_valid=1;
 rf.bind_ticks+=r_item_ticks()-began;
 return ok;
}
#ifdef B64_BAKE
int r_bind(const rsurf_t *s,unsigned piece) { return bind(s,piece,0); }
int r_bound_standin(void) { return again.standin; }
#endif
#ifdef B64_BAKE_COOK
void (*r_bake_sink)(unsigned piece,const b64_gpu_vertex_t *v,unsigned n);
#endif
void r_draw_end(const rsurf_t *s)
{
 unsigned piece,i,start=0,pieces=s->tile.pieces<256u ? s->tile.pieces : 256u; uint16_t k;
 if(!heads_clear) { memset(head,0xff,sizeof(head)); heads_clear=1; }
#ifdef B64_BAKE_COOK
 if(r_bake_sink) {
  /* baking (engine/render/bake.c): the strips to the list, piece by piece */
  for(piece=0;piece<pieces;++piece) {
   for(k=head[piece];k!=NIL;k=strips[k].next)r_bake_sink(piece,&strip_v[strips[k].first],strips[k].n);
   head[piece]=NIL;
  }
  nstrips=nverts=0; whole_bound=-1;
  return;
 }
#endif
 /* From the piece bound last when it is this picture's: the same
  * picture's surfaces follow each other (sort), so a run of a picture of
  * two pieces binds 0 1, 1 0, 0 1 (one load each) instead of 0 1, 0 1.
  * Pieces cover their own rows: the order draws the same pixels. */
 if(again_valid && again.picnum==s->picnum && again.version==s->tile.version && again.piece<pieces)start=again.piece;
 for(i=0;i<pieces;++i) {
  piece=start+i<pieces ? start+i : start+i-pieces;
  if(head[piece]==NIL)continue;
  if(bind(s,piece,1))
   for(k=head[piece];k!=NIL;k=strips[k].next) { b64_gpu_poly(&strip_v[strips[k].first],strips[k].n); ++rf.polygons; }
  head[piece]=NIL;
 }
 nstrips=nverts=0; whole_bound=-1;
}
/* A back-end vertex: s, t from the piece's first texel; the colour of the
 * level at its depth (build-render.md 5.2, 5.4): the level is linear in
 * depth less half a level once the depth term passes it (the mean of 5.2's
 * floor), and its colour is the lookup's brightness of the nearest whole
 * level per channel (n64-tiles.md 3; at most half a level off at a vertex),
 * `bright` being the rows of the surface's lookup (lookup_of). */
static inline const uint8_t *lookup_of(const rsurf_t *s)
{
 static const uint8_t *rows; static unsigned pal=~0u;
 if(s->pal!=pal) { rows=b64_tiles_shade(s->pal); pal=s->pal; }
 return rows;
}
static inline __attribute__((always_inline)) const uint8_t *level_rgb(int64_t depth,const rsurf_t *s,const uint8_t *bright)
{
 int32_t term=(int32_t)((depth*s->vis)>>15)-128,level;
 level=(s->shade*256+(term>0 ? term : 0)+128)>>8;
 /* the reach's fog (rf.fog_q4): not on the sky */
 if(depth>rf.fog_q4 && !s->background)level=(s->shade*256+(term>0 ? term : 0)+128+(int32_t)(((depth-rf.fog_q4)*rf.fog_k)>>16))>>8;
 if(level<0)level=0;
 if(level>63)level=63;
 return bright+4*level;
}
/* `flat`: the colour of a surface with one shade (flat_depth), found once
 * per polygon; else NULL and the vertex's own. */
static inline __attribute__((always_inline)) void vertex(const cvert_t *c,const rsurf_t *s,int32_t ubase,int32_t vbase,
                                                          const uint8_t *bright,const uint8_t *flat,b64_gpu_vertex_t *o)
{
 const uint8_t *p=flat ? flat : level_rgb(c->a[CD],s,bright);
 o->side=c->a[CS]; o->up=c->a[CUP]; o->depth=c->a[CD];
 o->s=short_of((c->a[CU]-ubase)>>3); o->t=short_of((c->a[CV]-vbase)>>3);
 memcpy(&o->r,p,4);   /* R, G, B, 255 */
}
/* A polygon of a one-piece surface that needs no cut at piece rows: drawn
 * now, the piece bound by the surface's first such polygon. */
static void whole(const cpoly_t *c,const rsurf_t *s,int32_t ubase,int32_t vbase)
{
 b64_gpu_vertex_t out[RPOLY_MAX]; int i;
 const uint8_t *bright,*flat;
 if(!has_piece(s,0))return;
#ifdef B64_BAKE_COOK
 if(r_bake_sink) {
  for(i=0;i<c->n;++i)vertex(&c->v[i],s,ubase,vbase,lookup_of(s),NULL,&out[i]);
  r_bake_sink(0,out,(unsigned)c->n);
  return;
 }
#endif
 if(whole_bound<0)whole_bound=bind(s,0,1);
 if(!whole_bound)return;
 bright=lookup_of(s);
 flat=s->flat_depth ? level_rgb(s->depth_q4,s,bright) : NULL;
 for(i=0;i<c->n;++i)vertex(&c->v[i],s,ubase,vbase,bright,flat,&out[i]);
 b64_gpu_poly(out,(unsigned)c->n);
 ++rf.polygons;
}
static const bands_t *bands_of(const rsurf_t *s);
/* A quad's corners may lie QUAD_GUARD times the depth beyond the screen's
 * planes (4.1: AL = 17/16 d + side + 16 >= 0): the scissor drops the
 * pixels past the screen instead of a cut. 3: x within -490..810 and y
 * within 470 rows of the top and bottom edges (160 and 153.6 pixels per
 * unit of side / depth and up / depth), far inside the RDP's s11.2 rows
 * and the overlay's clamp (8,192 pixels). */
#define QUAD_GUARD 3
/* Whether four corners lie inside the view volume (its screen planes
 * QUAD_GUARD further out), within rows [vlo, vhi] (texels * 256) and
 * within one depth band (r_draw_quad). */
static inline __attribute__((always_inline)) int quad_fits(const rvert_t *v,const rsurf_t *s,int32_t vlo,int32_t vhi)
{
 int32_t dlo=v[0].a[AD],dhi=dlo; int i;
 for(i=0;i<4;++i) {
  const int32_t *a=v[i].a; int32_t g=-QUAD_GUARD*a[AD];
  if(a[AD]<B64_GPU_NEAR*16 || (a[AD]>rf.far_q4 && !s->background) || a[AL]<g || a[AR]<g || a[AT]<g || a[AB]<g ||
     a[AV]<vlo || a[AV]>vhi)return 0;
  if(a[AD]<dlo)dlo=a[AD];
  if(a[AD]>dhi)dhi=a[AD];
 }
 if(s->flat_depth) {
  /* a flat-shaded surface's only cuts are the bands' edges (bands_of) */
  if((dlo<B64_GPU_BAND1*16 && dhi>B64_GPU_BAND1*16) || (dlo<B64_GPU_BAND2*16 && dhi>B64_GPU_BAND2*16))return 0;
 } else {
  const bands_t *b=bands_of(s);
  for(i=0;i<b->n && b->cut[i]<=dlo;++i) {}
  /* Within the k*k*E cuts alone it is drawn whole when the colour stays
   * within E of the level all the same: the error between depths d0 and
   * d1 is E (sqrt d1 - sqrt d0)^2 / unit (render.md 4.3) and
   * (sqrt d1 - sqrt d0)^2 <= (d1 - d0)^2 / (4 d0): small or far sprites. */
  if(i<b->n && b->cut[i]<dhi) {
   for(;i<b->n && b->cut[i]<dhi;++i)if(b->hard>>i&1u)return 0;
   if((int64_t)(dhi-dlo)*(dhi-dlo)>(int64_t)4*dlo*b->unit)return 0;
  }
 }
 return 1;
}
/* The four corners to the back end with the piece bound, t from row vbase
 * (texels * 256). */
static inline __attribute__((always_inline)) void quad_put(const rvert_t *v,const rsurf_t *s,int32_t vbase)
{
 b64_gpu_vertex_t out[4]; const uint8_t *bright=lookup_of(s),*flat; int i;
 /* one shade (flat_depth): the level at its depth, found once */
 flat=s->flat_depth ? level_rgb(s->depth_q4,s,bright) : NULL;
 for(i=0;i<4;++i) {
  const int32_t *a=v[i].a;
  const uint8_t *p=flat ? flat : level_rgb(a[AD],s,bright);
  out[i].side=(a[AL]-a[AR])/2; out[i].up=-a[AZ]; out[i].depth=a[AD];
  out[i].s=short_of(a[AU]>>3); out[i].t=short_of((a[AV]-vbase)>>3);
  memcpy(&out[i].r,p,4);
 }
 b64_gpu_poly(out,4);
 ++rf.polygons;
}
/* The fraction (Q16) of the way from a to b that x is: r = 2^40 / (b - a). */
static inline int32_t quad_part(int32_t x,int32_t a,int32_t b,int64_t r)
{ return x==a ? 0 : x==b ? 65536 : (int32_t)(((int64_t)(x-a)*r)>>24); }
/* A sprite of several pieces inside the view volume and one band
 * (r_draw_quad): a quad per piece over its rectangle (n64-tiles.md 2:
 * the alpha compare drops every pixel outside it), not the long way's
 * cuts at the seams. A quad's edge on a seam the next piece's rectangle
 * also reaches spans the tile's width in both, so that the two share its
 * ends. A quad the band cuts is drawn the long way. 0 (nothing done) when
 * the corners are not the rectangle r_sprite_draw makes. */
__attribute__((noinline)) static int pieces_quad(const rvert_t *v,const rsurf_t *s)
{
 rvert_t q[4]; unsigned i,start=0,pieces=s->tile.pieces<256u ? s->tile.pieces : 256u; int k;
 int32_t u0=v[0].a[AU],u1=v[1].a[AU],v0=v[0].a[AV],v1=v[3].a[AV],w=s->tile.width,rows=s->tile.rows,height=s->tile.height;
 int32_t eu[3],ev[3]; int64_t ru,rv;
 if(u0==u1 || v0==v1 || v[1].a[AV]!=v0 || v[3].a[AU]!=u0 || v[2].a[AU]!=u1 || v[2].a[AV]!=v1)return 0;
 ru=((int64_t)1<<40)/(u1-u0); rv=((int64_t)1<<40)/(v1-v0);
 for(k=0;k<3;++k) { eu[k]=v[1].a[AX+k]-v[0].a[AX+k]; ev[k]=v[3].a[AX+k]-v[0].a[AX+k]; }
 /* from the piece bound last when it is this picture's (r_draw_end) */
 if(again_valid && again.picnum==s->picnum && again.version==s->tile.version && again.piece<pieces)start=again.piece;
 for(i=0;i<pieces;++i) {
  unsigned p=start+i<pieces ? start+i : start+i-pieces;
  int32_t top=(int32_t)p*rows,bottom=p+1u==pieces ? height : top+rows,x0=0,y0=top,x1=w,y1=bottom,t0,t1,b0,b1;
  if(!has_piece(s,p) || !bind(s,p,1))continue;
  if(again.rect) {
   const uint8_t *r=again.rect;
   x0=r[0]<<8|r[1]; y0=r[2]<<8|r[3]; x1=r[4]<<8|r[5]; y1=r[6]<<8|r[7];
   if(x0==x1)continue;
  }
  t0=b0=x0; t1=b1=x1;
  if(p && y0==top) { t0=0; t1=w; }
  if(p+1u<pieces && y1==bottom) { b0=0; b1=w; }
  for(k=0;k<4;++k) {
   /* corner k of the piece's quad on the side of v[k]: u0 at corners 0
    * and 3, v0 at 0 and 1 (lesser texel column and row: low, top) */
   int lowu=k==0 || k==3 ? u0<u1 : u1<u0,lowv=k<2 ? v0<v1 : v1<v0;
   int32_t tx=lowv ? (lowu ? t0 : t1) : (lowu ? b0 : b1),ty=lowv ? y0 : y1;
   int32_t fu=quad_part(tx*256,u0,u1,ru),fv=quad_part(ty*256,v0,v1,rv),j;
   for(j=0;j<3;++j)q[k].a[AX+j]=v[0].a[AX+j]+(int32_t)(((int64_t)eu[j]*fu+(int64_t)ev[j]*fv)>>16);
   q[k].a[AU]=tx*256; q[k].a[AV]=ty*256;
   r_view_vertex(&q[k]);
  }
  if(quad_fits(q,s,top*256,bottom*256))quad_put(q,s,top*256);
  else { r_draw_v(q,4,s); r_draw_end(s); }
 }
 return 1;
}
/* A sprite's rectangle (no repeat, unrolled view) as r_draw_v and
 * r_draw_end would draw it when it lies inside the view volume and within
 * one depth band: whole() of the same four vertices, without the passes
 * that find nothing to cut; of several pieces, pieces_quad. 0 when
 * something is to be cut (nothing done: the caller draws it the long
 * way). */
int r_draw_quad(const rvert_t *v,const rsurf_t *s)
{
 if(!quad_fits(v,s,0,s->tile.height*256))return 0;
 if(s->tile.pieces>1)return pieces_quad(v,s);
 if(bind(s,0,1))quad_put(v,s,0);
 return 1;
}
/* The point of edge p-q where v equals `value`: the fraction from the end
 * with the smaller v, so that every polygon sharing the edge gets the same
 * point. */
static void cut_v(const cvert_t *p,const cvert_t *q,int32_t value,cvert_t *out)
{
 const cvert_t *lo=p->a[CV]<q->a[CV] ? p : q,*hi=p->a[CV]<q->a[CV] ? q : p; int k;
 int64_t part=(((int64_t)value-lo->a[CV])<<30)/((int64_t)hi->a[CV]-lo->a[CV]),half=(int64_t)1<<29;
 for(k=0;k<CV;++k)out->a[k]=lo->a[k]+(int32_t)((((int64_t)hi->a[k]-lo->a[k])*part+half)>>30);
 out->a[CV]=value;
}
/* Rows [from, to] of the polygon, drawn with piece `piece` and texel row
 * `vbase` at t = 0. */
typedef struct { int32_t from, to, vbase; unsigned piece; } slab_t;
/* noinline: else gcc splits it (put.part.0), out of plat/n64/hot.ld's window. */
__attribute__((noinline)) static void put(const cvert_t *c,int n,const rsurf_t *s,const slab_t *b,int32_t ubase)
{
 strip_t *t; int i; const uint8_t *bright,*flat;
 if(n<3 || !has_piece(s,b->piece))return;
 if(nstrips==STRIP_MAX || nverts+(unsigned)n>STRIP_VERTS)r_draw_end(s);
 if(!heads_clear) { memset(head,0xff,sizeof(head)); heads_clear=1; }
 t=&strips[nstrips]; t->first=(uint16_t)nverts; t->n=(uint8_t)n; t->piece=(uint8_t)b->piece; t->next=NIL;
 if(head[b->piece]==NIL)head[b->piece]=(uint16_t)nstrips; else strips[tail[b->piece]].next=(uint16_t)nstrips;
 tail[b->piece]=(uint16_t)nstrips++;
 bright=lookup_of(s);
 flat=s->flat_depth ? level_rgb(s->depth_q4,s,bright) : NULL;
 for(i=0;i<n;++i)vertex(&c[i],s,ubase,b->vbase,bright,flat,&strip_v[nverts++]);
}
/* The polygon being cut into strips: its points on the current seam (the
 * previous slab's `to`) are kept for the next slab. */
typedef struct {
 const cvert_t *c;
 cvert_t points[2][RPOLY_MAX], *seam, *next;
 int n, have_seam;
 int32_t lo, hi, seam_at, ubase;
} rows_t;
static int crosses(const cvert_t *a,const cvert_t *z,int32_t value)
{ return (a->a[CV]<value && z->a[CV]>value) || (a->a[CV]>value && z->a[CV]<value); }
static void slab(rows_t *r,const rsurf_t *s,int32_t from,int32_t to,int32_t vbase,unsigned piece)
{
 cvert_t out[RPOLY_MAX],*swap; slab_t b; int e,m=0;
 if(to<=r->lo || from>=r->hi)return;
 b.from=from; b.to=to; b.vbase=vbase; b.piece=piece;
 if(from<=r->lo && to>=r->hi) { put(r->c,r->n,s,&b,r->ubase); return; }
 if(!r->have_seam || r->seam_at!=from)
  for(e=0;e<r->n;++e) {
   const cvert_t *a=&r->c[e],*z=&r->c[e+1<r->n ? e+1 : 0];
   if(crosses(a,z,from))cut_v(a,z,from,&r->seam[e]);
  }
 for(e=0;e<r->n;++e) {
   const cvert_t *a=&r->c[e],*z=&r->c[e+1<r->n ? e+1 : 0];
   int at_from=crosses(a,z,from),at_to=crosses(a,z,to);
   if(m+3>RPOLY_MAX)sys_error("render: a strip exceeds %d vertices",RPOLY_MAX);
   if(a->a[CV]>=from && a->a[CV]<=to)out[m++]=*a;
   if(at_to)cut_v(a,z,to,&r->next[e]);
   /* the edge's points in the order it runs */
   if(a->a[CV]<z->a[CV]) {
    if(at_from)out[m++]=r->seam[e];
    if(at_to)out[m++]=r->next[e];
   } else {
    if(at_to)out[m++]=r->next[e];
    if(at_from)out[m++]=r->seam[e];
   }
 }
 swap=r->seam; r->seam=r->next; r->next=swap;
 r->have_seam=1; r->seam_at=to;
 put(out,m,s,&b,r->ubase);
}
/* Rows: a tile that repeats and fits one piece wraps in the RDP; any other
 * is cut at its piece seams and each strip is drawn with its own piece.
 * The slabs ascend in v and touch: a seam's points on the polygon's edges
 * are found once and serve the strips on both sides of it. A one-piece
 * polygon that needs no cut is drawn whole, at once.
 * The cut paths are functions of their own (noinline): their scratch
 * polygons stay off the stack of the common path, whose frames then span
 * fewer D-cache sets (measured on the cart: stack lines were most of the
 * frame's fills and write-backs). */
__attribute__((noinline)) static void rows_cut(const cpoly_t *p,const rsurf_t *s,int32_t ubase,const ext_t *e)
{
 rows_t r; int32_t first=0,last=0,i,rows_q8=s->tile.rows*256,height_q8=s->tile.height*256; unsigned piece,pieces=s->tile.pieces;
 r.lo=e->vlo; r.hi=e->vhi;
 r.c=p->v; r.n=p->n; r.have_seam=0; r.seam_at=0; r.ubase=ubase;
 r.seam=r.points[0]; r.next=r.points[1];
 if(wraps_t(s)) {
  first=r_floor_div(r.lo,GRID_Q8); last=r_floor_div(r.hi-1,GRID_Q8);
  for(i=first;i<=last;++i) {
   int32_t from=i*GRID_Q8,low=from>r.lo ? from : r.lo;
   slab(&r,s,from,from+GRID_Q8,floor_to(low,height_q8),0);
  }
 } else if(s->repeat_t) {
  int32_t period=r_pow2_at_least(s->tile.height)*256;
  first=r_floor_div(r.lo,period); last=r_floor_div(r.hi-1,period);
  for(i=first;i<=last;++i)for(piece=0;piece<pieces;++piece) {
   int32_t from=i*period+(int32_t)piece*rows_q8;
   slab(&r,s,from,piece+1u==pieces ? (i+1)*period : from+rows_q8,from,piece);
  }
 } else for(piece=0;piece<pieces;++piece) {
  int32_t from=(int32_t)piece*rows_q8,to=piece+1u==pieces ? height_q8 : from+rows_q8;
  if(s->background) {  /* build-render.md 4.2: rows beyond the picture repeat its first and last row */
   if(!piece && r.lo<from)from=r.lo;
   if(piece+1u==pieces && r.hi>to)to=r.hi;
  }
  slab(&r,s,from,to,(int32_t)piece*rows_q8,piece);
 }
}
static void rows(const cpoly_t *p,const rsurf_t *s,int32_t ubase,const ext_t *e)
{
 int32_t height_q8=s->tile.height*256;
 if(wraps_t(s)) {
  int32_t vbase=floor_to(e->vlo,height_q8);
  if(e->vhi-vbase<=RANGE_Q8) { whole(p,s,ubase,vbase); return; }
 } else if(s->tile.pieces==1 && !s->repeat_t && (s->background || (e->vlo>=0 && e->vhi<=height_q8))) {
  whole(p,s,ubase,0);
  return;
 }
 rows_cut(p,s,ubase,e);
}
/* Columns: the RDP's coordinate range is 1024 texels, so a repeating
 * surface wider than that from its rebased origin is cut on a grid and each
 * cell rebased to a whole period. Only then (rows() alike for v): cut at
 * every 512-texel grid line a polygon crossed, CP03 tick 8 gave 526
 * polygons, now 405 (host; CPSL tick 528 483 -> 377, E3M8 tick 517 591 ->
 * 451); pictures differ only in texels of textured interiors. */
__attribute__((noinline)) static void columns_cut(const cpoly_t *p,const rsurf_t *s,int32_t first,int32_t last)
{
 cpoly_t x,y; const cpoly_t *q; int32_t i,period=s->tile.width*256;
 for(i=first;i<=last;++i) {
  q=between(p,&x,&y,CU,i*GRID_Q8,(i+1)*GRID_Q8);
  if(q) { ext_t f; extents(q,&f); rows(q,s,floor_to(f.ulo,period),&f); }
 }
}
static void columns(const cpoly_t *p,const rsurf_t *s,const ext_t *e)
{
 int32_t first,last,base;
 if(!s->repeat_s) { rows(p,s,0,e); return; }
 base=floor_to(e->ulo,s->tile.width*256);
 if(e->uhi-base<=RANGE_Q8) { rows(p,s,base,e); return; }
 first=r_floor_div(e->ulo,GRID_Q8); last=r_floor_div(e->uhi-1,GRID_Q8);
 columns_cut(p,s,first,last);
}
/* Depth bands (docs/design/render.md 4.3). The back end keeps depth in
 * three ranges and a polygon must lie in one: cuts at their edges. And
 * the RDP interpolates colour linearly on the screen while the level is
 * linear in depth: between depths d0 and d1 the two differ by at most
 * (sqrt d1 - sqrt d0)^2, so bands that end at k*k*E keep the error
 * within E, here two levels. Two more cuts where the level reaches its
 * clamps (with the half level of vertex()). The cuts depend on the shade
 * and V only (and the reach's fog: a cut where it starts and where it
 * takes the level to its clamp): kept per (shade, V, flat) in a
 * direct-mapped table (a frame has a few dozen of them; a search of eight
 * recent ones refetched and recomputed them, measured on the cart). Each
 * cut is marked hard but the k*k*E ones, which r_draw_quad may leave out.
 * A set is cut for one reach (r_bands_reach). */
static void band_add(bands_t *b,int32_t value,unsigned hard)
{
 int32_t *cut=b->cut; int j; unsigned below;
 for(j=b->n++;j>0 && cut[j-1]>value;--j)cut[j]=cut[j-1];
 cut[j]=value;
 below=(1u<<j)-1u;
 b->hard=(uint16_t)((b->hard&below)|((b->hard&~below)<<1)|(hard<<j));
}
__attribute__((noinline)) static const bands_t *bands_of(const rsurf_t *s)
{
 bands_t *b=&band_sets[((uint32_t)s->shade*5u+(uint32_t)s->vis*3u+(uint32_t)(s->vis>>6)+s->flat_depth)&(BAND_SETS-1u)];
 if(b->valid && b->shade==s->shade && b->vis==s->vis && b->flat==s->flat_depth && b->fog==rf.fog_q4)return b;
 b->cut[0]=B64_GPU_BAND1*16; b->cut[1]=B64_GPU_BAND2*16; b->n=2; b->hard=3u; b->unit=0;
 if(!s->flat_depth && s->vis>0) {
  int64_t unit=((int64_t)2*524288*16)/s->vis,clamp[2],value; int k;
  clamp[0]=s->shade<0 ? ((int64_t)(1-2*s->shade)*262144*16)/s->vis : 0;
  clamp[1]=s->shade<63 ? ((int64_t)(127-2*s->shade)*262144*16)/s->vis : 0;
  b->unit=(int32_t)unit;
  for(k=-1;k<=DEPTH_CUTS;++k) {
   value=k<1 ? clamp[k+1] : unit*k*k;
   if(value<=NEAR_Q4 || value>=FAR_Q4)continue;
   band_add(b,(int32_t)value,k<1 ? 1u : 0u);
  }
 }
 if(!s->flat_depth && rf.fog_q4<rf.far_q4) {
  /* x = 256 shade + V depth / 2^15 + fog_k (depth - fog) / 2^16 reaches
   * the clamp's 63 * 256 at depth (2^16 (16128 - 256 shade) + fog_k fog)
   * / (2 V + fog_k) (the depth term's -128 and vertex()'s +128 cancel) */
  int64_t value[2]; int k;
  value[0]=rf.fog_q4;
  value[1]=(((int64_t)16128-256*s->shade)*65536+(int64_t)rf.fog_k*rf.fog_q4)/((int64_t)2*(s->vis>0 ? s->vis : 0)+rf.fog_k);
  for(k=0;k<2;++k) {
   if(value[k]<=NEAR_Q4 || value[k]>=rf.far_q4 || (k && value[1]<=value[0]))continue;
   band_add(b,(int32_t)value[k],1u);
  }
 }
 b->shade=s->shade; b->vis=s->vis; b->flat=s->flat_depth; b->fog=rf.fog_q4; b->valid=1;
 return b;
}
/* The fog's cuts depend on the far plane too (fog_k): under the fog floor
 * fog_q4 stays while far_q4 moves, and a set kept from another reach
 * would cut where that reach's fog does (E3M1 frame 168: 89 such sets in
 * 168 frames, and which ones depended on the surfaces drawn before). A
 * new far plane makes every set again (reach_set). */
void r_bands_reach(void)
{
 static int32_t far=-1; uint32_t i;
 if(rf.far_q4==far)return;
 far=rf.far_q4;
 for(i=0;i<BAND_SETS;++i)band_sets[i].valid=0;
}
/* A rolled view's up from its planes: AB - AT = d (kbottom - ktop) + 2 up'. */
__attribute__((noinline,cold)) static int32_t rolled_up(const int32_t *a)
{
 return (a[AB]-a[AT]-(int32_t)(((int64_t)a[AD]*rf.kbottom_q8)>>8)+(int32_t)(((int64_t)a[AD]*rf.ktop_q8)>>8))/2;
}
static void to_back_end(const int32_t *a,cvert_t *o)
{
 o->a[CS]=(a[AL]-a[AR])/2; o->a[CUP]=-a[AZ]; o->a[CD]=a[AD]; o->a[CU]=a[AU]; o->a[CV]=a[AV];
}
/* In a rolled view, the back end's up of the n vertices from their planes
 * (to_back_end took the plain view's): one test per polygon, not per vertex. */
__attribute__((noinline,cold)) static void rolled_ups(const rvert_t *v,int n,cvert_t *o)
{
 int i;
 for(i=0;i<n;++i)o[i].a[CUP]=rolled_up(v[i].a);
}
/* A polygon inside the view volume across band edges, cut and drawn. */
__attribute__((noinline)) static void bands_cut(const cpoly_t *c,const rsurf_t *s,const ext_t *e,const bands_t *b)
{
 cpoly_t bx,by; const cpoly_t *q; int32_t lo=e->dlo,hi=e->dhi,cut[BAND_CUTS]; int n=b->n,i;
 /* The cuts are copied to the stack: the band sets share D-cache lines
  * with deeper frames (measured on the cart: refetched per band). */
 for(i=0;i<n;++i)cut[i]=b->cut[i];
 for(i=0;i<=n;++i) {
  int32_t from=i ? cut[i-1] : NEAR_Q4,to=i<n ? cut[i] : FAR_Q4;
  if(from>=hi)break;   /* the cuts ascend */
  if(to<=lo || from>=hi || from==to)continue;
  if(from<=lo && to>=hi) { columns(c,s,e); continue; }
  q=between(c,&bx,&by,CD,from,to);
  if(q) { ext_t f; extents(q,&f); columns(q,s,&f); }
 }
}
/* A polygon inside the view volume, cut into depth bands and drawn. Most
 * lie within one band: found without a cut. */
static void bands(const cpoly_t *c,const rsurf_t *s,const ext_t *e)
{
 const bands_t *b; int n,i;
 if(s->background) { columns(c,s,e); return; }
 b=bands_of(s); n=b->n;
 for(i=0;i<n && b->cut[i]<=e->dlo;++i) {}
 if(i==n || b->cut[i]>=e->dhi) { columns(c,s,e); return; }
 bands_cut(c,s,e,b);
}
/* The polygon's back-end vertices and their extents. */
static void to_back_end_all(const rvert_t *v,int n,cpoly_t *c,ext_t *e)
{
 int i;
 c->n=n;
 to_back_end(v[0].a,&c->v[0]); ext_first(&c->v[0],e);
 for(i=1;i<n;++i) { to_back_end(v[i].a,&c->v[i]); ext_add(&c->v[i],e); }
 if(rf.tilted)rolled_ups(v,n,c->v);
}
/* A mirror's or a rolled view's vertex for the back end (flats.c's
 * corners in such a view): to_back_end_all's values. */
__attribute__((noinline,cold)) void r_back_end(const rvert_t *v,cvert_t *o)
{
 to_back_end(v->a,o);
 if(rf.tilted)o->a[CUP]=rolled_up(v->a);
}
/* A polygon crossing the view volume: clipped to it, then drawn. Only by
 * the planes some vertex is outside of (`out`): what lies within a plane
 * stays within it when cut by the others (a cut point lies between two
 * points within it), so the others would cut nothing. The scratch is two
 * buffers (r_cut, from the `render` row: not the resident image's .bss,
 * which the game build fills), off the common path's stack; each cut
 * writes the one it does not read, so the polygon may come in either. */
rvert_t (*r_cut)[RPOLY_MAX];
typedef char planes_follow_al[AR==AL+1 && AT==AL+2 && AB==AL+3 ? 1 : -1];  /* clipped() steps AL + i */
__attribute__((noinline)) static void clipped(const rvert_t *p,int n,const rsurf_t *s,unsigned out)
{
 cpoly_t c; ext_t e; int i;
 if(out&1u)p=r_clip_v(p,&n,p==r_cut[0] ? r_cut[1] : r_cut[0],AD,NEAR_Q4,1);
 if(p && (out&2u))p=r_clip_v(p,&n,p==r_cut[0] ? r_cut[1] : r_cut[0],AD,rf.far_q4,0);
 for(i=0;p && i<4;++i)if(out&(4u<<i))p=r_clip_v(p,&n,p==r_cut[0] ? r_cut[1] : r_cut[0],AL+i,0,1);
 if(!p)return;
 to_back_end_all(p,n,&c,&e);
 bands(&c,s,&e);
}
void r_draw_v(const rvert_t *v,int n,const rsurf_t *s)
{
 cpoly_t c; ext_t e; int i; unsigned out=0,all=~0u;
 if(n<3)return;
 /* Most polygons lie inside the view volume: one pass finds them. One
  * with every vertex outside the same plane is wholly outside: nothing to
  * clip (measured on host counts of the worst campaign frames: half the
  * floor triangles and most clipped sprites, E4M5 tick 302). */
 for(i=0;i<n;++i) { unsigned o=r_outside(v[i].a,s); out|=o; all&=o; }
 if(all)return;
 if(out) { clipped(v,n,s,out); return; }
 to_back_end_all(v,n,&c,&e);
 bands(&c,s,&e);
}
void r_draw_out(const rvert_t *v,int n,const rsurf_t *s,unsigned out)
{
 cpoly_t c; ext_t e;
 if(out) { clipped(v,n,s,out); return; }
 to_back_end_all(v,n,&c,&e);
 bands(&c,s,&e);
}
void r_draw_c(const cpoly_t *c,const rsurf_t *s)
{
 ext_t e;
 extents(c,&e);
 bands(c,s,&e);
}
void r_piece_range(const b64_tile_t *tile,int repeat,int32_t v0,int32_t v1,uint32_t mask[8])
{
 int32_t period=(repeat ? r_pow2_at_least(tile->height) : tile->height),from,to,row; unsigned piece;
 mask[0]=mask[1]=mask[2]=mask[3]=mask[4]=mask[5]=mask[6]=mask[7]=0;
 /* every row of a one-piece tile is in piece 0 (most walls: the cook fits
  * repeating tiles to one piece) */
 if(tile->pieces==1u) { mask[0]=1u; return; }
 if(v1<=v0)v1=v0+1;
 from=v0>>8; to=(v1-1)>>8;
 if(!repeat) {
  if(from<0)from=0;
  if(to>=period)to=period-1;
 } else if(to-from>=period-1) { from=0; to=period-1; }
 for(row=from;row<=to;) {
  int32_t r=row%period; if(r<0)r+=period;
  piece=r>=tile->height ? tile->pieces-1u : (unsigned)r/tile->rows;
  mask[(piece>>5)&7u]|=1u<<(piece&31u);
  /* next row that can belong to another piece */
  row+=r>=tile->height ? period-r : (int32_t)tile->rows-(r%tile->rows);
 }
}
