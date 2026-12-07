/* SPDX-License-Identifier: MIT */
/* Map scenes (docs/architecture.md section 9): load the scene's map from
 * the pack, draw the world from the route's posed cameras once per tick,
 * report the counts of section 7 per pose, take the pictures. In a build
 * that links a game (make B64_GAME=NAME, not the synthetic test game) the
 * game starts the map and its sprite pass edits every view's sprites with
 * the pose's camera, so a posed picture shows what the player sees there
 * (torch flames and the other effect sprites of blood-view.md 2.7, the
 * picture chosen for the angle): the pack then holds the map as the map
 * file has it (no snapshot, n64-map.md 4), which the game's start turns
 * into the world at tick 0. */
#include <string.h>
#include "b64/route.h"
#include "b64/game.h"
#include "b64/pack.h"
#include "b64/map.h"
#include "b64/tiles.h"
#include "b64/render.h"
#include "b64/build.h"
#include "b64/mem.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "build_id.h"
#include "engine/res/glue.h"
#include "game_select.h" /* B64_GAME_NAME, B64_GAME_IS_TEST */
extern void game_init(void) __attribute__((weak));
extern void game_map_start(const game_map_t *map) __attribute__((weak));
extern void game_view(int32_t player,int32_t layout,game_view_t *out) __attribute__((weak));
extern int32_t game_view_sprites(spritetype *tsprite,int32_t count,int32_t capacity,const game_view_t *view) __attribute__((weak));
/* A scene-test source's checks against the loaded map's stores (map scenes,
 * before the first frame, after the game's map start in a game build;
 * B64_SCENE_TEST_SOURCES). */
extern void b64_scene_test_map(void) __attribute__((weak));
/* Its set-up before the tile cache boots (a declaration of its own:
 * b64_rate_boot, then b64_rate_set). */
extern void b64_scene_test_boot(void) __attribute__((weak));
/* A scene-test source's game view of pose N (map scenes without a game, on
 * the host and the cart; engine/test/scene-tvcam.c): NULL none. It takes
 * the place of the host's B64_SCENE_GAMEVIEW file. */
extern const game_view_t *b64_scene_test_view(uint32_t pose) __attribute__((weak));
static struct {
 uint32_t index,frames,triangles,uploads,read,frame_us,submit_us,build_us,commands,worst_tick;
 uint32_t hits,misses,evictions,bytes,denied,standins,dropped,working;
} pose;
static struct { uint32_t frame_us,tick,pose,submit_us,build_us; } worst;
static int with_game;
static game_view_t game_frame; /* the game's view of the frame (clock, visibility, its own state) */
#ifdef B64_HOST
/* Host posed scenes without a game: the game's view of each pose read from
 * the file B64_SCENE_GAMEVIEW names (test/run/sw-pics.py makes it from a
 * picture fixture's .view file and tick-0 snapshot, docs/specs/sw-view.md
 * 9), so the renderer's overlap view, overrides and tile views are posed as
 * the oracle's game computed them. Lines: `pose N`, then any of
 * `over SIDE SECT X Y Z`, `moved S` (one per sector), `surf SECT CEILING
 * VIEWS PICNUM SET CLEAR`, `tile TILE X Y Z ANG_Q16 HORIZ_Q16 SECT`; and
 * Duke Nukem 3D's (duke-view.md 13): `mirror K`, `fov F_Q16`, `sky BITS
 * SCALE O0 .. O7`, `pan SECT CEILING VIEWS XPAN YPAN` (an override with
 * GAME_SURFACE_PAN only), `palette P` (the view's base palette). */
#include <stdio.h>
#include <stdlib.h>
#define GV_POSES 32
#define GV_MOVED 64
#define GV_SURFS 64
static struct {
 int loaded;
 game_view_t v[GV_POSES];
 int32_t palette[GV_POSES];
 int16_t moved[GV_POSES][GV_MOVED];
 game_surface_t surfs[GV_POSES][GV_SURFS];
} gv;
static void gameview_load(void)
{
 const char *path=getenv("B64_SCENE_GAMEVIEW"); FILE *f; char line[256]; int p=-1; long a[10];
 gv.loaded=1;
 if(!path || !*path)return;
 if(!(f=fopen(path,"r")))sys_error("scene: game view file %s",path);
 while(fgets(line,sizeof(line),f)) {
  game_view_t *v=p>=0 ? &gv.v[p] : NULL;
  if(sscanf(line,"pose %ld",&a[0])==1) {
   if(a[0]<0 || a[0]>=GV_POSES)sys_error("scene: game view pose %ld",a[0]);
   p=(int)a[0];
  } else if(!v) continue;
#if B64_SW
  else if(sscanf(line,"over %ld %ld %ld %ld %ld",&a[0],&a[1],&a[2],&a[3],&a[4])==5) {
   v->over_side=(int32_t)a[0]; v->over_sect=(int32_t)a[1]; v->over_x=(int32_t)a[2]; v->over_y=(int32_t)a[3];
   v->over_z=(int32_t)a[4]; v->over_sects=gv.moved[p];
  } else if(sscanf(line,"moved %ld",&a[0])==1 && v->over_count<GV_MOVED) gv.moved[p][v->over_count++]=(int16_t)a[0];
  else if(sscanf(line,"surf %ld %ld %ld %ld %ld %ld",&a[0],&a[1],&a[2],&a[3],&a[4],&a[5])==6 && v->surf_count<GV_SURFS) {
   game_surface_t *s=&gv.surfs[p][v->surf_count++];
   s->sector=(int16_t)a[0]; s->ceiling=(uint8_t)a[1]; s->views=(uint8_t)a[2]; s->picnum=(int16_t)a[3];
   s->stat_set=(uint16_t)a[4]; s->stat_clear=(uint16_t)a[5]; v->surfs=gv.surfs[p];
  }
  else if(sscanf(line,"pan %ld %ld %ld %ld %ld",&a[0],&a[1],&a[2],&a[3],&a[4])==5 && v->surf_count<GV_SURFS) {
   game_surface_t *s=&gv.surfs[p][v->surf_count++];
   s->sector=(int16_t)a[0]; s->ceiling=(uint8_t)a[1]; s->views=(uint8_t)(a[2]|GAME_SURFACE_PAN); s->picnum=-1;
   s->xpan=(int16_t)a[3]; s->ypan=(int16_t)a[4]; v->surfs=gv.surfs[p];
  }
  else if(sscanf(line,"mirror %ld",&a[0])==1) v->mirror=(int32_t)a[0];
  else if(sscanf(line,"fov %ld",&a[0])==1) v->fov_q16=(int32_t)a[0];
  else if(sscanf(line,"sky %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld",&a[0],&a[1],&a[2],&a[3],&a[4],&a[5],&a[6],&a[7],&a[8],
                 &a[9])==10) {
   int k;
   v->sky_bits=(int32_t)a[0]; v->sky_scale=(int32_t)a[1];
   for(k=0;k<8;++k)v->sky_off[k]=(int16_t)a[2+k];
  }
  else if(sscanf(line,"palette %ld",&a[0])==1) gv.palette[p]=(int32_t)a[0];
#endif
#if B64_TILE_VIEWS
  else if(sscanf(line,"tile %ld %ld %ld %ld %ld %ld %ld",&a[0],&a[1],&a[2],&a[3],&a[4],&a[5],&a[6])==7 &&
            v->tile_count<GAME_TILE_VIEWS) {
   game_tile_view_t *t=&v->tiles[v->tile_count++];
   t->tile=(int32_t)a[0]; t->x=(int32_t)a[1]; t->y=(int32_t)a[2]; t->z=(int32_t)a[3];
   t->ang_q16=(int32_t)a[4]; t->horiz_q16=(int32_t)a[5]; t->sect=(int32_t)a[6];
  }
#endif
 }
 fclose(f);
 log_printf("scene3d: game views from %s\n",path);
}
#endif
static int32_t sprites_hook(spritetype *tsprite,int32_t count,int32_t capacity,const b64_view_t *view,uint32_t index)
{
 game_view_t v=game_frame;
 (void)index;
 v.x=view->x; v.y=view->y; v.z=view->z; v.ang_q16=view->ang_q16; v.horiz_q16=view->horiz_q16; v.sect=view->sect;
 v.pass=view->pass;
 return game_view_sprites(tsprite,count,capacity,&v);
}
void b64_scene_load(const char *map)
{
 with_game=B64_GAME_NAME[0] && !B64_GAME_IS_TEST && game_init && game_map_start && game_view && game_view_sprites;
 if(with_game) {
  game_map_t records; b64_render_hooks_t hooks;
  b64_game_loading(1);
  if(b64_scene_test_boot)b64_scene_test_boot();
  b64_game_boot();
  game_init();
  b64_game_map(map,&records);
  b64_render_map();
  b64_game_map_start(&records,game_map_start);
  b64_game_loading(0);
  hooks.sprites=sprites_hook; hooks.overlay=NULL;
  b64_render_set_hooks(&hooks);
  if(b64_scene_test_map)b64_scene_test_map();
  log_printf("scene3d: game %s started map %s; posed views through its sprite pass\n",B64_GAME_NAME,map);
  memset(&pose,0,sizeof(pose)); memset(&worst,0,sizeof(worst));
  return;
 }
 b64_pack_mount();
 if(!b64_pack_present())sys_error("scene: map %s needs a pack and this ROM has none",map);
 b64_tables_bind();
 if(b64_scene_test_boot)b64_scene_test_boot();
 b64_tiles_boot();
 /* The game chooses the sprite list discipline before the first map; a map
  * scene without a game uses the engine's default. */
 build_set_spritelists(BUILD_LISTS_HEAD);
 (void)b64_map_load(map);
 b64_render_map();
 if(b64_scene_test_map)b64_scene_test_map();
 memset(&pose,0,sizeof(pose)); memset(&worst,0,sizeof(worst));
}
static uint32_t larger(uint32_t a,uint32_t b) { return a>b ? a : b; }
void b64_scene_frame(const b64_route_t *route,uint32_t tick)
{
 const b64_map_t *map=b64_map_current(); b64_render_stats_t s; b64_view_t view; b64_pose_t p,next;
 uint32_t index=0,end=route->ticks;
 memset(&p,0,sizeof(p));
 if(route->poses) {
  while(index+1<route->poses) { b64_route_pose(route,index+1,&next); if(next.tick>tick)break; ++index; }
  b64_route_pose(route,index,&p);
  if(index+1<route->poses) { b64_route_pose(route,index+1,&next); end=next.tick; }
 } else {
  /* No pose: the map's own start position, level view. */
  p.x=map->startx; p.y=map->starty; p.z=map->startz; p.ang_q16=(map->startang&2047)<<16;
  p.horiz_q16=100<<16; p.sect=map->startsect;
 }
 view.x=p.x; view.y=p.y; view.z=p.z; view.ang_q16=p.ang_q16; view.horiz_q16=p.horiz_q16; view.sect=p.sect;
 b64_render_sharp=(uint8_t)(p.flags>>1&1u);   /* route.h pose flag 2: TEXTURES SHARP */
 view.visibility=map->visibility; view.clock=0; view.tilt=0; view.palette=0;
 view.tint_r=view.tint_g=view.tint_b=view.tint_a=0;
 view.game=NULL; view.pass=GAME_VIEW_MAIN;
 if(!with_game && b64_scene_test_view)view.game=b64_scene_test_view(index);
#ifdef B64_HOST
 else if(!with_game) {
  if(!gv.loaded)gameview_load();
  if(index<GV_POSES) { view.game=&gv.v[index]; view.palette=gv.palette[index]; }
 }
#endif
 if(with_game) {
  /* The game's frame state (no game tick runs: the world at tick 0, as
   * the oracle's posed pictures); the camera is the pose's. */
  memset(&game_frame,0,sizeof(game_frame));
  game_view(0,GAME_LAYOUT_FULL,&game_frame);
  view.visibility=game_frame.visibility; view.clock=game_frame.clock;
  view.game=&game_frame;
 }
 if(pose.index!=index || !pose.frames) { memset(&pose,0,sizeof(pose)); pose.index=index; }
 b64_render_frame(&view,&s);
 ++pose.frames;
 pose.triangles=larger(pose.triangles,s.gpu.triangles); pose.uploads=larger(pose.uploads,s.gpu.texture_uploads);
 pose.read=larger(pose.read,s.tiles.request_bytes); pose.commands=larger(pose.commands,s.gpu.command_bytes);
 pose.submit_us=larger(pose.submit_us,s.gpu.submit_us); pose.build_us=larger(pose.build_us,s.build_us);
 if(s.gpu.done_us>=pose.frame_us) { pose.frame_us=s.gpu.done_us; pose.worst_tick=tick; }
 pose.hits+=s.tiles.hits; pose.misses+=s.tiles.misses; pose.evictions+=s.tiles.evictions;
 pose.bytes+=s.tiles.request_bytes; pose.denied+=s.tiles.denied; pose.dropped+=s.dropped_items;
 pose.standins+=s.standins ? 1u : 0u;
 if(s.tiles.frame_bytes>pose.working)pose.working=s.tiles.frame_bytes;
 if(s.gpu.done_us>=worst.frame_us) {
  worst.frame_us=s.gpu.done_us; worst.tick=tick; worst.pose=index; worst.submit_us=s.gpu.submit_us; worst.build_us=s.build_us;
 }
 if(tick+1!=end)return;
 /* The pose's last frame, and the largest value of each count over the pose. */
 log_printf("pose: index=%lu frames=%lu sectors=%lu walls=%lu sprites=%lu items=%lu polygons=%lu triangles=%lu "
  "vertices=%lu uploads=%lu palettes=%lu upload_bytes=%lu command_bytes=%lu standins=%lu frame_us=%lu submit_us=%lu build_us=%lu\n",
  (unsigned long)index,(unsigned long)pose.frames,(unsigned long)s.sectors,(unsigned long)s.walls,(unsigned long)s.sprites,
  (unsigned long)s.items,(unsigned long)s.gpu.polygons,(unsigned long)s.gpu.triangles,(unsigned long)s.gpu.vertices,
  (unsigned long)s.gpu.texture_uploads,(unsigned long)s.gpu.palette_uploads,(unsigned long)s.gpu.upload_bytes,
  (unsigned long)s.gpu.command_bytes,(unsigned long)s.standins,(unsigned long)s.gpu.done_us,(unsigned long)s.gpu.submit_us,
  (unsigned long)s.build_us);
 log_printf("pose-max: index=%lu triangles=%lu uploads=%lu command_bytes=%lu read_bytes=%lu frame_us=%lu at_tick=%lu "
  "submit_us=%lu build_us=%lu standin_frames=%lu dropped=%lu\n",
  (unsigned long)index,(unsigned long)pose.triangles,(unsigned long)pose.uploads,(unsigned long)pose.commands,
  (unsigned long)pose.read,(unsigned long)pose.frame_us,(unsigned long)pose.worst_tick,(unsigned long)pose.submit_us,
  (unsigned long)pose.build_us,(unsigned long)pose.standins,(unsigned long)pose.dropped);
 log_printf("pose-cache: index=%lu hits=%lu misses=%lu evictions=%lu denied=%lu read_bytes=%lu working_bytes=%lu resident_bytes=%lu "
  "resident_pieces=%lu arena=%lu flood_steps=%lu flood_us=%lu collect_us=%lu sort_us=%lu draw_us=%lu "
  "surface_us=%lu bind_us=%lu geometry_us=%lu poly_us=%lu material_us=%lu\n",
  (unsigned long)index,(unsigned long)pose.hits,(unsigned long)pose.misses,(unsigned long)pose.evictions,
  (unsigned long)pose.denied,(unsigned long)pose.bytes,(unsigned long)pose.working,(unsigned long)s.tiles.resident_bytes,
  (unsigned long)s.tiles.resident_pieces,(unsigned long)s.tiles.arena_bytes,(unsigned long)s.flood_steps,
  (unsigned long)s.flood_us,(unsigned long)s.collect_us,(unsigned long)s.sort_us,(unsigned long)s.submit_us,
  (unsigned long)s.surface_us,(unsigned long)s.bind_us,(unsigned long)s.geometry_us,
  (unsigned long)s.gpu.poly_us,(unsigned long)s.gpu.material_us);
 log_flush();
 if((p.flags&1u) && sys_shot_index(index)<0)sys_error("scene: picture of pose %lu failed",(unsigned long)index);
 if(tick+1==route->ticks) {
  log_printf("scene3d: poses=%lu worst_frame_us=%lu pose=%lu tick=%lu submit_us=%lu build_us=%lu cache_reads=%lu cache_bytes=%lu "
   "cache_misses=%lu cache_evictions=%lu map_pool=%lu cache_borrows=%lu\n",
   (unsigned long)(route->poses ? route->poses : 1u),(unsigned long)worst.frame_us,(unsigned long)worst.pose,
   (unsigned long)worst.tick,(unsigned long)worst.submit_us,(unsigned long)worst.build_us,
   (unsigned long)s.tiles.total_requests,(unsigned long)s.tiles.total_bytes,(unsigned long)s.tiles.total_misses,
   (unsigned long)s.tiles.total_evictions,(unsigned long)map->pool_bytes,(unsigned long)s.tiles.borrows);
  /* engine/world's guards (build.h): clip scratch use, API domain faults,
   * texels sampled outside a tile. A test build fails on a clip overflow. */
  log_printf("scene3d-world: clipline_peak=%lu clipline_overflows=%lu domain_faults=%lu texel_outside=%lu\n",
   (unsigned long)build_clipline_peak(),(unsigned long)build_clipline_overflows(),
   (unsigned long)build_domain_faults(),(unsigned long)build_texel_outside());
  log_flush();
#if B64_TEST
  if(build_clipline_overflows())sys_error("scene: clip scratch overflowed %lu times",(unsigned long)build_clipline_overflows());
#endif
 }
}
