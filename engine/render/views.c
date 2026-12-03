/* SPDX-License-Identifier: MIT */
/* Code unit `split` (docs/architecture.md D23, engine/render/split.h): its
 * entry, and the split-screen frame: 2 views (320x120 halves, the
 * governor's budget shared) or 3-4 (160x120 quarters, the full view at
 * half scale, the budget shared, the reach 4,096-8,192 with fog), each
 * through the resident renderer's whole pipeline into its viewport with
 * its own governor state, base palette, 2D layer and tint
 * (engine/render/rintern.h). */
#include <string.h>
#include "b64/render.h"
#include "b64/tiles.h"
#include "b64/gpu.h"
#include "engine/core/sys.h"
#include "engine/render/rintern.h"
#include "engine/render/split.h"
static void stats_add(b64_render_stats_t *a,const b64_render_stats_t *b)
{
 a->sectors+=b->sectors; a->walls+=b->walls; a->sprites+=b->sprites; a->sprites_culled+=b->sprites_culled;
 a->portals+=b->portals; a->flood_steps+=b->flood_steps; a->items+=b->items; a->dropped_items+=b->dropped_items;
 a->standins+=b->standins; a->held+=b->held; a->vanished+=b->vanished; a->vanished_anim+=b->vanished_anim;
 a->build_us+=b->build_us; a->flood_us+=b->flood_us; a->collect_us+=b->collect_us;
 a->sort_us+=b->sort_us; a->submit_us+=b->submit_us; a->surface_us+=b->surface_us; a->bind_us+=b->bind_us;
 a->geometry_us+=b->geometry_us; a->overlay_us+=b->overlay_us;
 a->effects_dropped+=b->effects_dropped; if(b->effects_px>a->effects_px)a->effects_px=b->effects_px;
}
/* View k's governor state in (save 0) or out (save 1): its scalars and
 * its histograms' bins (R_GOV_HIST_WORDS: all of them with 2 views, the
 * first R_GOV_QBINS with 3 and 4, the rest zero). */
static void view_state(uint32_t k,int save)
{
 const r_gov_t *g=&r_gov; r_view_gov_t *v=&r_split.views[k];
 uint32_t n=r_split.count>2u ? R_GOV_QBINS : R_GOV_BINS,bytes=n*sizeof(uint32_t);
 uint32_t *h=r_split.hists+2u*n*k;
 if(save) {
  v->reach=*g->reach; v->sprite=*g->sprite; v->us=*g->us; v->polys=*g->polys; v->surfaces=*g->surfaces;
  v->last_start=*g->last_start;
  memcpy(h,g->hist,bytes); memcpy(h+n,g->sprites,bytes);
  return;
 }
 *g->reach=v->reach; *g->sprite=v->sprite; *g->us=v->us; *g->polys=v->polys; *g->surfaces=v->surfaces;
 *g->last_start=v->last_start;
 memcpy(g->hist,h,bytes); memcpy(g->sprites,h+n,bytes);
 if(n<R_GOV_BINS) { memset(g->hist+n,0,(R_GOV_BINS-n)*sizeof(uint32_t)); memset(g->sprites+n,0,(R_GOV_BINS-n)*sizeof(uint32_t)); }
}
/* The views of a frame share one frame budget. The frame's cost is
 * modelled as a fixed part (the frame's setup, the views' 2D layers, its
 * end) plus each view's estimate past the one-view model's fixed part
 * (r_gov.base_us); before a view is drawn, its limits are what the
 * frame's limits leave after the other views' estimates (share(): this
 * frame's for the views drawn, the last frame's for the rest), and the
 * governor (engine/render/render.c) cuts its reach in the next frame or
 * within this one. 2 views: the one-view limits (the frame's target 33.3
 * ms), fixed part fitted on 14,223 frames of the 17 maps' 2-view routes
 * (median 6,807 us; LS 6,693 + 1.022 x the views' sum, rms 2.5 ms), the
 * reach down to SPLIT2_MIN, fogged over its last quarter below 22,000.
 * 3 and 4 views: B64_RENDER_QUARTER_REACH while the frame has time,
 * down to B64_RENDER_QUARTER_MIN, fogged over its last quarter, widened
 * back a quarter a frame (rooms return in at most 4 frames under budget);
 * a quarter view's own count model (SPLIT4_W_*, us per sector, surface,
 * polygon and sprite culled), least squares over 19,496 frames of the 17
 * maps' 4-view routes at the governor's reaches and at 8,192 throughout:
 * fixed part 13,314 us, rms 2.9 ms, the frame over it by up to 3.7 ms in
 * nine frames of ten
 * (the one-view weights, 188/96/43: rms 3.7, 5.0; by map the median
 * error is -4.6 ms on e3m8 .. +3.5 on bb6); the frame's target 40 ms
 * (with a 4-player tick of 7-14 ms, 15-20 fps), SPLIT4_EXT_US that less
 * 3.7 ms, SPLIT4_LOW_US 3 ms under it, SPLIT4_HIGH_US (distant sprites
 * go too) 6.7 ms over the target as for one view. */
#define SPLIT2_FIXED_US 6800u
#define SPLIT2_HIGH_US 40000u
#define SPLIT2_EXT_US 30700u
#define SPLIT2_LOW_US 27700u
#define SPLIT2_MIN 8192
#define SPLIT4_FIXED_US 13300u
#define SPLIT4_HIGH_US 46700u
#define SPLIT4_EXT_US 36300u
#define SPLIT4_LOW_US 33300u
#define SPLIT4_GROW 2u
#define SPLIT4_W_SECTOR 93u
#define SPLIT4_W_SURFACE 57u
#define SPLIT4_W_POLYGON 86u
#define SPLIT4_W_CULLED 11u
/* The limits for `views` views a frame: at a map start or a new count of
 * views the governor and every view's state reset: 1 the constants; 2
 * and 3-4 as above, the budget's share set per view by share(). */
static void view_limits(uint32_t views)
{
 const r_limits_t *one=r_gov.single; r_limits_t *lim=r_gov.lim; uint32_t k;
 if(r_split.map==rf.map && r_split.count==views)return;
 r_split.map=rf.map; r_split.count=views;
 *lim=*one;
 lim->views=views;
 if(views==2u)lim->min=lim->sprite_min=SPLIT2_MIN;
 if(views>2u) {
  lim->min=lim->sprite_min=B64_RENDER_QUARTER_MIN; lim->cap=lim->start=B64_RENDER_QUARTER_REACH;
  lim->fog_floor=0; lim->grow=SPLIT4_GROW;
  lim->w[0]=SPLIT4_W_SECTOR; lim->w[1]=SPLIT4_W_SURFACE; lim->w[2]=SPLIT4_W_POLYGON; lim->w[3]=SPLIT4_W_CULLED;
 }
 r_reach_reset();
 if(views>1u)for(k=0;k<views;++k)view_state(k,1);
}
/* What a frame limit leaves a view (one-view model units: with base_us)
 * after the fixed part and the other views' `other`. */
static uint32_t left(uint32_t frame,uint32_t fixed,uint32_t other)
{
 return r_gov.base_us+(frame>fixed+other ? frame-fixed-other : 0u);
}
static void share(uint32_t k,uint32_t count)
{
 r_limits_t *lim=r_gov.lim; uint32_t j,us,base=r_gov.base_us,other=0;
 for(j=0;j<count;++j)if(j!=k && (us=r_split.views[j].us)>base)other+=us-base;
 if(count==2u) { lim->high=left(SPLIT2_HIGH_US,SPLIT2_FIXED_US,other); lim->ext=left(SPLIT2_EXT_US,SPLIT2_FIXED_US,other); lim->low=left(SPLIT2_LOW_US,SPLIT2_FIXED_US,other); }
 else { lim->high=left(SPLIT4_HIGH_US,SPLIT4_FIXED_US,other); lim->ext=left(SPLIT4_EXT_US,SPLIT4_FIXED_US,other); lim->low=left(SPLIT4_LOW_US,SPLIT4_FIXED_US,other); }
}
static unsigned view_palette(const b64_view_t *v) { return v->palette<0 ? 0u : (unsigned)v->palette; }
uint32_t split_frame(const split_frame_t *a)
{
 b64_gpu_view_t gv; b64_render_stats_t vs; uint32_t k,polygons=0; int32_t x0,y0,w,h; const uint8_t *base;
 int32_t full;
 /* a map start or a new split: every view from the reset state */
 view_limits(a->count);
 /* a view under this reach is counted short (the play line) */
 full=r_gov.lim->cap<r_gov.single->min ? r_gov.lim->cap : r_gov.single->min;
 memset(a->stats,0,sizeof(*a->stats));
 b64_tiles_frame(rf.frame);
 r_hold_frame();
 gv.horizon_q8=(B64_HEIGHT/2)*256; gv.clear=1;
 b64_gpu_frame_begin(&gv);
 for(k=0;k<a->count;++k) {
  b64_render_viewport(a->count,k,&x0,&y0,&w,&h);
  rf.vp_x0=x0; rf.vp_y0=y0; rf.vp_shift=a->count==2u ? 0 : 1; rf.vp_h=a->count==2u ? 120 : B64_HEIGHT; rf.view_index=k;
  share(k,a->count);
  view_state(k,0);
  b64_render_frame(&a->views[k],&vs);
  polygons+=rf.polygons;
  view_state(k,1);
  stats_add(a->stats,&vs);
  if(*r_gov.reach<full)++a->stats->short_views;
 }
 rf.polygons=polygons;
 rf.vp_x0=rf.vp_y0=0; rf.vp_shift=-1; rf.vp_h=B64_HEIGHT; rf.view_index=0;
 /* The views' 2D layers in one batch on the screen's projection (each
  * view's under its base palette: its tiles' colours), then each view's
  * base palette rectangle and tint over its viewport: with the 2D code
  * run back to back and the views' equal tiles loaded once, bb1 4 views
  * took 3.2 ms a view drawn after each world. */
 b64_gpu_viewport(0,0,-1,0);
 r_draw2d_hold(1);
 for(k=0;k<a->count;++k) {
  unsigned pal=view_palette(&a->views[k]);
  (void)b64_tiles_base(pal); r_draw2d_palette(pal); r_split_overlay(k,a->stats);
 }
 r_draw2d_hold(0);
 for(k=0;k<a->count;++k) {
  const b64_view_t *v=&a->views[k]; uint8_t tint[4];
  b64_render_viewport(a->count,k,&x0,&y0,&w,&h);
  base=b64_tiles_base(view_palette(v));
  tint[0]=v->tint_r; tint[1]=v->tint_g; tint[2]=v->tint_b; tint[3]=v->tint_a;
  if(base[3])b64_gpu_tint(base,x0,y0,x0+w,y0+h);
  if(tint[3])b64_gpu_tint(tint,x0,y0,x0+w,y0+h);
 }
 b64_gpu_scissor(0,0,B64_WIDTH,B64_HEIGHT);
 (void)b64_tiles_base(0);
 r_material_reset();
 /* The frame ends in resident code (b64_render_views): what lies over
  * every view is the front end's menus, drawn by its own code unit. */
 return 0;
}
/* Back to one view: the constants and the reset governor. */
void split_single(void)
{
 if(r_gov.lim->views!=1u)view_limits(1u);
 r_split.map=NULL; r_split.count=0;
}
uint32_t b64_unit_split(uint32_t argument)
{
 void *a=(void *)(uintptr_t)argument;
 switch(*(const uint32_t *)a) {
 case SPLIT_FRAME: return split_frame(a);
 case SPLIT_SINGLE: split_single(); return 0;
 case SPLIT_MATCH: split_match(a); return 0;
 case SPLIT_PADS: split_pads(a); return 0;
 case SPLIT_ROUTE: { const split_route_t *r=a; return (uint32_t)split_route(r->route,r->match); }
 default: sys_error("split: op %lu",(unsigned long)*(const uint32_t *)a);
 }
 return 0;
}
