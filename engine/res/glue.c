/* SPDX-License-Identifier: MIT */
/* The engine side of the game link: the boot of what a game needs, the map
 * records handed to game_map_start, map storage, tile hints, and the music
 * and message entry points of later milestones. */
#include <string.h>
#include "b64/eng.h"
#include "b64/game.h"
#include "b64/map.h"
#include "b64/pack.h"
#include "b64/tiles.h"
#include "b64/build.h"
#include "b64/mem.h"
#include "b64/code.h"
#include "b64/net.h"
#include "b64/render.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/code/boot.h"
#include "engine/res/glue.h"
#include "engine/res/mapload.h"
static int loading,starting;
/* Map-start hints are advisory (D17: the engine decides residency): they
 * are read in the game's order while the bytes they read stay within half
 * the arena; the rest are ignored and read on their first draw, leaving
 * the other half for what play asks for. Kept tiles are not hints. */
static uint32_t hint_base,keep_base,hint_budget,hints_ignored;
/* The map load's step-aside (docs/design/codefit.md): split and bake have
 * no caller from b64_game_map to the end of b64_game_map_start, so their
 * frames go to mapload, the game's closure and its transient units. */
static const char *const aside_units[]={"split",
#ifdef B64_BAKE
 "bake"
#endif
};
/* The frames the front end loads on top of a loaded map (engine/ui/ui.c):
 * a single player's menus, front and save; in a match (unit split) or
 * online (unit net) front, or save alone while a match's settings record
 * is written (the settings swap). A single player's save or load runs the
 * game's save unit (game_decl_t.save_unit, docs/architecture.md 6) beside
 * save with front unloaded: save + the larger of front and it. A match or
 * the online client never runs it (eng_code_run: fatal). */
#if B64_SW && defined(B64_HOST)
uint32_t b64_plant_save_pages;
#endif
static uint32_t pause_need(void)
{
 uint32_t front=code_pages("front"),save=code_pages("save");
#if B64_SW
 const char *unit=b64_game_decl()->save_unit; uint32_t own=0;
 if(unit) {
  if(code_is_engine(unit))sys_error("game: save unit %s is an engine unit",unit);
  own=code_pages(unit);   /* (an unknown name is fatal here) */
 }
#ifdef B64_HOST
 if(b64_plant_save_pages) {
  if(!unit)sys_error("--plant-save-unit: the game declares no save unit");
  own=b64_plant_save_pages;
 }
#endif
 if(code_is_loaded("split") || code_is_loaded("net"))return front>save ? front : save;
 return save+(own>front ? own : front);
#else
 if(code_is_loaded("split") || code_is_loaded("net"))return front>save ? front : save;
 return front+save;
#endif
}
/* Both boots: code unit `init` (engine/res/init_glue.c, engine/code/init.c). */
void b64_tables_bind(void) { (void)code_run("init",INIT_OP_TABLES_BIND); }
/* The game's declaration (game_declare) first: it is read before game_init. */
void b64_game_boot(void) { b64_rate_boot(); (void)code_run("init",INIT_OP_GAME_BOOT); }
void b64_game_loading(int on) { loading=on; }
#if B64_SW
/* game_decl_t.play_units (docs/architecture.md 6): each a game unit loaded
 * once the game's map start has named its closure. */
void b64_play_units_check(const char *map)
{
 const char *p=b64_game_decl()->play_units; char name[32];
 if(!p)return;
 while(*p) {
  uint32_t n=0;
  while(*p==' ')++p;
  while(p[n] && p[n]!=' ')++n;
  if(!n)break;
  if(n>=sizeof(name))sys_error("game: play unit name of %lu characters",(unsigned long)n);
  memcpy(name,p,n); name[n]=0; p+=n;
  if(code_is_engine(name))sys_error("game: play unit %s is an engine unit",name);
  if(!code_is_loaded(name))sys_error("game: play unit %s not in map %s's closure",name,map);
 }
}
#endif
void b64_game_map_start(const game_map_t *map,void (*start)(const game_map_t *))
{
 b64_tile_stats_t before,after; uint32_t t0=sys_time_us();
 b64_tiles_stats(&before);
 hint_base=before.preload_bytes; keep_base=before.keep_bytes; hint_budget=before.arena_bytes/2u; hints_ignored=0;
 code_loading_begin();
 starting=1; start(map); starting=0;
#if B64_SW
 b64_play_units_check(map->name);
#endif
 code_aside_end();
 b64_render_map_units();
 code_loading_end();
 code_map_log(map->name,pause_need());
 /* The game's tile hints of its map start (eng_tile_hint: preloads): an
  * ignored or refused one is read on its first draw instead, and that
  * frame leaves it out. */
 b64_tiles_stats(&after);
 log_printf("game: map %s start us=%lu hints=%lu ignored=%lu refused=%lu refused_bytes=%lu hint_bytes=%lu keeps=%lu "
  "keep_refused=%lu keep_bytes=%lu arena_used=%lu of %lu\n",map->name,(unsigned long)(sys_time_us()-t0),
  (unsigned long)(after.preloads-before.preloads+hints_ignored),(unsigned long)hints_ignored,
  (unsigned long)(after.preload_refused-before.preload_refused),
  (unsigned long)(after.preload_refused_bytes-before.preload_refused_bytes),
  (unsigned long)(after.preload_bytes-before.preload_bytes),(unsigned long)(after.keeps-before.keeps),
  (unsigned long)(after.keep_refused-before.keep_refused),(unsigned long)after.keep_bytes,(unsigned long)after.resident_bytes,
  (unsigned long)after.arena_bytes);
}
void eng_code_units(const char *const *names,uint32_t count)
{
 if(!starting)sys_error("eng_code_units outside game_map_start");
#if B64_SW
 {
  /* the game's save unit is never kept during play (docs/architecture.md 6) */
  const char *unit=b64_game_decl()->save_unit; uint32_t i;
  for(i=0;unit && i<count;++i)if(!strcmp(names[i],unit))sys_error("eng_code_units: %s is the game's save unit",unit);
 }
#endif
 code_closure(names,count,ENG_CODE_FRAMES_FREE);
}
uint32_t eng_code_run(const char *unit,uint32_t arg)
{
 if(code_is_engine(unit))sys_error("eng_code_run: code unit %s is the engine's, not a game unit",unit);
#if B64_SW
 /* The game's save unit runs in a single player's save or load only: a
  * match's or the online client's pause need does not count it
  * (docs/architecture.md 6). */
 if(b64_game_decl()->save_unit && !strcmp(unit,b64_game_decl()->save_unit) &&
    (code_is_loaded("split") || code_is_loaded("net")))
  sys_error("eng_code_run: the game's save unit %s in a match or online",unit);
#endif
 return code_run(unit,arg);
}
void b64_game_map(const char *name,game_map_t *out)
{
 /* Code unit `mapload` (engine/res/mapload_glue.c). The map's code-frame
  * peak starts here: its load, then its b64_game_map_start; split and bake
  * step aside until that start ends. */
 code_loading_begin(); code_aside(aside_units,sizeof(aside_units)/sizeof(aside_units[0])); code_loading_end();
 code_map_begin();
 mapload_call.name=name; mapload_call.out=out;
 (void)code_run("mapload",MAPLOAD_OP_GAME_MAP);
}
void *eng_map_alloc(uint32_t bytes) { return b64_map_alloc(bytes); }
/* During play the renderer requests a tile when it draws it, so a hint
 * outside loading state reads nothing. */
void eng_tile_hint(int32_t tile)
{
 b64_tile_stats_t s;
 if(!loading)return;
 if(starting) {
  b64_tiles_stats(&s);
  if(s.preload_bytes-hint_base-(s.keep_bytes-keep_base)>=hint_budget) { ++hints_ignored; return; }
 }
 (void)b64_tile_preload(tile);
}
void eng_tile_keep(int32_t tile)
{
 if(!starting)sys_error("eng_tile_keep outside game_map_start");
 (void)b64_tile_keep(tile);
}
/* voxel.dat's table, from the pack's model section (n64-models.md). */
int32_t eng_tile_model(int32_t tile) { return b64_tiles_model_of(tile); }
void eng_music_play(int32_t episode,int32_t level)
{
#ifdef B64_HOST
 if(b64_qw_capture)b64_qw_capture->music(episode,level);   /* the online server's engine state (net-qw.md 4.6) */
#endif
 log_printf("game: music play episode=%ld level=%ld (music is M4)\n",(long)episode,(long)level);
}
void eng_music_stop(void)
{
#ifdef B64_HOST
 if(b64_qw_capture)b64_qw_capture->music(-1,-1);
#endif
 log_printf("game: music stop (music is M4)\n");
}
