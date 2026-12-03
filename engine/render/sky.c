/* SPDX-License-Identifier: MIT */
/* Parallax sky (docs/specs/build-render.md section 4): a background layer
 * without depth. The strip of 2^pskybits tiles is laid on a vertical
 * cylinder of radius 1024 around the viewer (4.2: "in world terms type 2
 * is a vertical cylinder": v = v0 - 128 * tan(elevation)), so the view's
 * own projection and shear draw it. Type 0 is linear on the screen: the
 * angle linear in the column (256 angle units at the screen edge) and the
 * texel row linear in the row (one per row of the original 200-row screen,
 * 1.2 of ours), so each tile is one rectangle at a constant depth across
 * the view axis. Type 1 (one map) is drawn as type 2. */
#include "engine/render/rintern.h"
#define ROWS_ABOVE 700   /* cylinder extent in texel rows either side of the horizon row */
#define RADIUS_Q4 16384  /* 1024 map units * 16: the cylinder, and type 0's distance along the view axis */
typedef struct { int32_t stat,picnum,pal,shade,xpan,ypan; } sky_t;
static void source(int32_t sect,int ceiling,sky_t *k)
{
 const sectortype *s=&sector[sect];
 k->stat=ceiling ? s->ceilingstat : s->floorstat;
 k->picnum=ceiling ? s->ceilingpicnum : s->floorpicnum;
 k->pal=ceiling ? s->ceilingpal : s->floorpal;
 k->shade=ceiling ? s->ceilingshade : s->floorshade;
 k->xpan=ceiling ? s->ceilingxpanning : s->floorxpanning;
 k->ypan=ceiling ? s->ceilingypanning : s->floorypanning;
}
static int32_t column_tile(const sky_t *k,int column)
{ return b64_render_animate(k->picnum+rf.map->pskyoff[column&15],rf.view.clock); }
int r_sky_surface(int32_t sect,int ceiling,int column,rsurf_t *s)
{
 sky_t k; int32_t span=2048>>rf.map->pskybits,middle,turn;
 source(sect,ceiling,&k);
 if(!(k.stat&CSTAT_SECTOR_PARALLAX))return 0;
 /* Only columns within a quarter turn of the view axis can be on screen. */
 middle=column*span+span/2; turn=(middle-(rf.view.ang_q16>>16))&2047;
 if(turn>1024)turn=2048-turn;
 if(turn>512+span/2)return 0;
 r_surf_clear(s);
 s->picnum=column_tile(&k,column);
 if(!b64_tile_info(s->picnum,1,&s->tile))return 0;
 s->pal=(unsigned)k.pal; s->shade=k.shade; s->pass=PASS_SKY; s->background=1; s->flat_depth=1;
 /* Unpanned, a column shows its tile once: clamped, so the filter does not
  * blend the tile's last column with its own first instead of the next
  * column's tile. */
 s->repeat_s=k.xpan ? REPEAT_WRAP : REPEAT_NONE;
 r_all_pieces(s);
 return 1;
}
void r_sky_draw(int32_t sect,int ceiling,int column,const rsurf_t *s)
{
 sky_t k; rpoly_t poly; int32_t span=2048>>rf.map->pskybits,steps=span>64 ? span/64 : 1,i,e;
 int32_t sy=tilesiz[s->picnum].y,period=r_pow2_at_least(sy),v0,width_q8=s->tile.width*256;
 source(sect,ceiling,&k);
 /* 4.2: the horizon shows row tilesizy/2 + ypanning * P(tilesizy)/256,
  * rows repeating with period P(tilesizy): ypanning 255 on a 400-row sky
  * is row 198, not 710 (CP02 and CP03: clamped to the last row, the sky
  * was one dark colour where the oracle shows the moon and clouds). */
 v0=(sy/2+(k.ypan*period)/256)%period;
 if(rf.map->parallaxtype==0) {
  /* Angle offset of the tile's left edge from the view axis, Q16, in
   * [-1024, 1024) units; a unit is 1/256 of the distance sideways at the
   * screen edge (column 0 or 320 is 256 units off the axis). */
  int32_t left=(int32_t)(((uint32_t)(column*span)<<16)-(uint32_t)rf.view.ang_q16+(1024u<<16))&0x7ffffff;
  left-=1024<<16;
  poly.n=4;
  for(e=0;e<4;++e) {
   int right=e==1 || e==2,low=e>=2; int32_t *a=poly.v[e].a;
   int32_t side=(left+(right ? span<<16 : 0))>>10,row=low ? ROWS_ABOVE : -ROWS_ABOVE; /* RADIUS_Q4 * offset / 256 */
   a[AX]=(int32_t)(((int64_t)RADIUS_Q4*rf.cosine-(int64_t)side*rf.sine)>>14);
   a[AY]=(int32_t)(((int64_t)RADIUS_Q4*rf.sine+(int64_t)side*rf.cosine)>>14);
   a[AZ]=row*128;                                                  /* a texel row per 1.2 of our rows */
   a[AU]=k.xpan*256*s->tile.width/tilesiz[s->picnum].x+(right ? width_q8 : 0);
   a[AV]=r_tile_v(&s->tile,sy,(v0+row)*256);
   r_view_vertex(&poly.v[e]);
  }
  r_draw(&poly,s);
  r_draw_end(s);
  return;
 }
 for(i=0;i<steps;++i) {
  poly.n=4;
  for(e=0;e<4;++e) {
   int right=e==1 || e==2,low=e>=2; int32_t *a=poly.v[e].a;
   int32_t angle=column*span+((i+right)*span)/steps,row=low ? ROWS_ABOVE : -ROWS_ABOVE;
   a[AX]=sintable[(angle+512)&2047]; a[AY]=sintable[angle&2047];   /* radius 1024 units, * 16 */
   a[AZ]=row*128;                                                   /* 128 texels per unit of slope */
   a[AU]=k.xpan*256*s->tile.width/tilesiz[s->picnum].x+(int32_t)(((int64_t)width_q8*(i+right))/steps);
   a[AV]=r_tile_v(&s->tile,sy,(v0+row)*256);
   r_view_vertex(&poly.v[e]);
  }
  r_draw(&poly,s);
 }
 r_draw_end(s);
}
