/* SPDX-License-Identifier: MIT */
/* Parallax sky (docs/specs/build-render.md section 4): a background layer
 * without depth. The strip of 2^pskybits tiles is laid on a vertical
 * cylinder of radius 1024 around the viewer (4.2: "in world terms type 2
 * is a vertical cylinder": v = v0 - 128 * tan(elevation)), so the view's
 * own projection and shear draw it. Type 0 is linear on the screen: the
 * angle linear in the column (256 angle units at the screen edge) and the
 * texel row linear in the row (one per row of the original 200-row screen,
 * 1.2 of ours), so each tile is one rectangle at a constant depth across
 * the view axis. Type 1 (Shadow Warrior, sw-view.md 6) has type 2's
 * columns and type 0's rows: the cylinder's height is scaled by each
 * vertex's depth over the radius, so a texel row is 1.2 screen rows in
 * every column. A horizon scale below 1 (Shadow Warrior's 8192) puts the
 * sky's horizon row at M + (H - M) * scale (M the middle row, H the
 * world's): each vertex's height moves by that shift times its depth. */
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
{ return b64_render_animate(k->picnum+R_SKY_OFF(column),rf.view.clock); }
int r_sky_surface(int32_t sect,int ceiling,int column,rsurf_t *s)
{
 sky_t k; int32_t span=2048>>R_SKY_BITS,middle,turn;
 source(sect,ceiling,&k);
 if(!(k.stat&CSTAT_SECTOR_PARALLAX))return 0;
 /* Only columns within a quarter turn of the view axis can be on screen. */
 middle=column*span+span/2; turn=(middle-(rf.view.ang_q16>>16))&2047;
 if(turn>1024)turn=2048-turn;
 if(turn>512+span/2)return 0;
 r_surf_clear(s);
 s->picnum=column_tile(&k,column);
 r_got(s->picnum);
 if(!b64_tile_info(s->picnum,B64_TILE_SKY,&s->tile))return 0;
 s->pal=(unsigned)k.pal; s->shade=k.shade; s->pass=PASS_SKY; s->background=1; s->flat_depth=1;
 /* Unpanned, a column shows its tile once: clamped, so the filter does not
  * blend the tile's last column with its own first instead of the next
  * column's tile. */
 s->repeat_s=k.xpan ? REPEAT_WRAP : REPEAT_NONE;
 r_all_pieces(s);
 return 1;
}
#if B64_SW
/* Whether a parallaxed floor or ceiling shows a sky: not when its tile is
 * empty (sw-view.md 1: an opening shows no sky). */
int r_sky_shows(int32_t sect,int ceiling)
{
 sky_t k; b64_tile_t t;
 source(sect,ceiling,&k);
 return b64_tile_info(column_tile(&k,0),B64_TILE_SKY,&t);
}
/* Type 1 and the horizon scale (see the top): a vertex's height. */
__attribute__((noinline,cold)) static int32_t scaled_z(const int32_t *a,int32_t row,int32_t shift_q8)
{
 int64_t d=((int64_t)rf.cosine*a[AX]+(int64_t)rf.sine*a[AY])>>14;   /* depth, Q4 */
 int64_t z=rf.map->parallaxtype==1 ? (int64_t)row*128*d/RADIUS_Q4 : (int64_t)row*128;
 return (int32_t)(z+(int64_t)shift_q8*d/B64_GPU_FOCAL_Y_Q8);
}
/* A large sky (Shadow Warrior, n64-tiles.md 2: pieces of 4 or 8 rows of a
 * 512- or 1024-texel picture) is cut into strips a few pixels tall and
 * tens of pixels wide. Drawn in perspective with the depth changing along
 * them, the RDP placed their texels up to 8 pixels off (sideways, a
 * different amount in each strip: the night sky of $BULLET in shreds;
 * ares, SwRender 2026-12-06; the host's interpolation is exact). Each
 * polygon here lies at one depth instead: its corners are moved along
 * their rays to its nearest corner's depth (the same points on the
 * screen), so both back ends interpolate it linearly on the screen. The
 * texel column is then linear in the screen column within a polygon
 * rather than in the angle, so the steps follow the screen instead of
 * 64 angle units each: long near the view axis, short towards the edges,
 * each the longest (a multiple of 8 units) whose largest gap between the
 * two is at most a pixel (STEP8: by the step's first angle off the axis,
 * 16 units a row, -320 to 319; numerically, at every second unit of the
 * row); about 9 steps across the screen, as the 64-unit steps took. Past
 * the rows, 64 units, ending at -320. A polygon reaching the near plane is
 * left as it is (off the screen). */
static const uint8_t STEP8[40]={2,3,3,4,4,4,5,6,6,7,8,9,10,12,23,20,18,16,15,13,
                                12,11,10,9,8,8,7,7,6,6,5,5,4,4,4,3,3,3,2,2};
__attribute__((noinline,cold)) static void large_sky(const rsurf_t *s,const sky_t *k,int column,int32_t span,
                                                     int32_t v0,int32_t shift_q8,int32_t scaled)
{
 rpoly_t poly; int32_t sy=tilesiz[s->picnum].y,width_q8=s->tile.width*256,view=rf.view.ang_q16>>16,at,step,e;
 int32_t u0=k->xpan*256*s->tile.width/tilesiz[s->picnum].x;
 for(at=0;at<span;at+=step) {
  int32_t off=((column*span+at-view+1024)&2047)-1024,depth[4],nearest=0x7fffffff;
  step=off<-320 ? (-320-off<64 ? -320-off : 64) : off<320 ? 8*STEP8[(off+320)>>4] : 64;
  if(step>span-at)step=span-at;
  poly.n=4;
  for(e=0;e<4;++e) {
   int right=e==1 || e==2,low=e>=2; int32_t *a=poly.v[e].a;
   int32_t angle=column*span+at+(right ? step : 0),row=low ? ROWS_ABOVE : -ROWS_ABOVE;
   a[AX]=sintable[(angle+512)&2047]; a[AY]=sintable[angle&2047];
   a[AZ]=scaled ? scaled_z(a,row,shift_q8) : row*128;
   a[AU]=u0+(int32_t)(((int64_t)width_q8*(at+(right ? step : 0)))/span);
   a[AV]=r_tile_v(&s->tile,sy,(v0+row)*256);
   depth[e]=(int32_t)((r_mul(rf.cosine,a[AX])+r_mul(rf.sine,a[AY]))>>14);
   if(depth[e]<nearest)nearest=depth[e];
  }
  for(e=0;e<4;++e) {
   int32_t *a=poly.v[e].a;
   if(nearest>B64_GPU_NEAR*32) {
    a[AX]=(int32_t)((int64_t)a[AX]*nearest/depth[e]); a[AY]=(int32_t)((int64_t)a[AY]*nearest/depth[e]);
    a[AZ]=(int32_t)((int64_t)a[AZ]*nearest/depth[e]);
   }
   r_view_vertex(&poly.v[e]);
  }
  r_draw(&poly,s);
 }
}
#endif
void r_sky_draw(int32_t sect,int ceiling,int column,const rsurf_t *s)
{
 sky_t k; rpoly_t poly; int32_t span=2048>>R_SKY_BITS,steps=span>64 ? span/64 : 1,i,e;
 int32_t sy=tilesiz[s->picnum].y,period=r_pow2_at_least(sy),v0,width_q8=s->tile.width*256;
#if B64_SW
 int32_t shift_q8=0,scaled=rf.map->parallaxtype==1 || R_SKY_SCALE!=65536;
#endif
 source(sect,ceiling,&k);
#if B64_SW
 if(scaled)
  shift_q8=(int32_t)(((int64_t)(rf.horizon_q8-(rf.vp_h/2)*256)*(R_SKY_SCALE-65536))>>16);
#endif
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
#if B64_SW
   /* a texel row per 1.2 of our rows; the horizon scale moves the whole
    * strip, at depth RADIUS_Q4, by shift rows (Duke Nukem 3D, duke-view.md
    * 6.2: the rule sw-view.md 6 measured, here on type 0) */
   a[AZ]=row*128+(scaled ? (int32_t)((int64_t)shift_q8*RADIUS_Q4/B64_GPU_FOCAL_Y_Q8) : 0);
#else
   a[AZ]=row*128;                                                  /* a texel row per 1.2 of our rows */
#endif
   a[AU]=k.xpan*256*s->tile.width/tilesiz[s->picnum].x+(right ? width_q8 : 0);
   a[AV]=r_tile_v(&s->tile,sy,(v0+row)*256);
   r_view_vertex(&poly.v[e]);
  }
  r_draw(&poly,s);
  r_draw_end(s);
  return;
 }
#if B64_SW
 /* a large sky (a picture in pieces, not a point-sampled star field) */
 if(s->tile.pieces>1u && !(s->tile.flags&B64_TILE_POINT)) {
  large_sky(s,&k,column,span,v0,shift_q8,scaled);
  r_draw_end(s);
  return;
 }
#endif
 for(i=0;i<steps;++i) {
  poly.n=4;
  for(e=0;e<4;++e) {
   int right=e==1 || e==2,low=e>=2; int32_t *a=poly.v[e].a;
   int32_t angle=column*span+((i+right)*span)/steps,row=low ? ROWS_ABOVE : -ROWS_ABOVE;
   a[AX]=sintable[(angle+512)&2047]; a[AY]=sintable[angle&2047];   /* radius 1024 units, * 16 */
#if B64_SW
   a[AZ]=scaled ? scaled_z(a,row,shift_q8) : row*128;               /* 128 texels per unit of slope */
#else
   a[AZ]=row*128;                                                   /* 128 texels per unit of slope */
#endif
   a[AU]=k.xpan*256*s->tile.width/tilesiz[s->picnum].x+(int32_t)(((int64_t)width_q8*(i+right))/steps);
   a[AV]=r_tile_v(&s->tile,sy,(v0+row)*256);
   r_view_vertex(&poly.v[e]);
  }
  r_draw(&poly,s);
 }
 r_draw_end(s);
}
