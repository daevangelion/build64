/* SPDX-License-Identifier: MIT */
/* Scene-test source: saves in the middle of a play scene, host and cart,
 * the front end's way (engine/ui/ui.c save_snapshot and write_step), with
 * every failure-path value logged. Not part of any normal build:
 *
 *   B64_GAME=blood B64_PACK=<pack> \
 *   B64_SCENE_TEST_SOURCES="engine/test/scene-saves.c [engine/test/save-slow.c]" \
 *   test/run/scene.sh --host|--ares <play scene route, e.g. a campaign session>
 *
 * After every EVERY-th game tick (300; on the host $B64_SAVES_EVERY) and
 * after tick LAST (2999, a campaign session's last but one), before the
 * next tick, a save to slot 0, and at LAST also one to slot 1 (so the
 * first point is the early save the later ones replace): the tile
 * cache's arena lent; the stream S by game_save into it; the free sprite
 * slots found (b64_save_free_scan); game_new(E, SKILL), E the map's
 * episode in the game's level table (0 when not listed), and the scene's
 * map loaded and started (the base B); B streamed XOR into S; the code
 * unit `save` loaded; the free slots' difference cleared
 * (b64_save_free_apply); the difference encoded after S with all the
 * arena's room as its capacity (a payload over the store's largest is
 * measured, then refused as ui.c refuses it); B XOR again and game_load
 * of the result; the payload written (b64_save_write_begin, then
 * b64_save_pump in ui.c's 8 ms budgets); the unit unloaded and the arena
 * given back. The medium is the harness's fresh one (an erased cart).
 * Lines:
 *   saves: point tick=T slot=S map=M episode=E arena=A room=R stream=N
 *          freed=F changed=C payload=P max=X fits=0|1
 *   saves: write tick=T slot=S begin=0|-1 result=0|-1 pumps=K write_us=W
 * the code pool's `code: frames` line before the arena is lent and after
 * the encode, and the store's and the medium's own `save:` lines. On the
 * host, $B64_SAVES_DUMP names a directory for each point's difference as
 * encoded (free-slot rule applied), MAP-TICK.d. */
#ifdef B64_HOST
#include <stdio.h>
#include <stdlib.h>
#endif
#include <string.h>
#include "b64/game.h"
#include "b64/save.h"
#include "b64/code.h"
#include "b64/res.h"
#include "b64/tiles.h"
#include "b64/io.h"
#include "engine/test/pcprof.h"
#include "engine/test/play.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
extern uint32_t game_save(uint8_t *buffer, uint32_t capacity) __attribute__((weak));
extern int game_load(const uint8_t *buffer, uint32_t bytes) __attribute__((weak));
extern uint32_t game_save_sink(void (*sink)(const uint8_t *bytes, uint32_t count, void *ctx), void *ctx)
 __attribute__((weak));
extern void game_new(int32_t episode, int32_t skill) __attribute__((weak));
extern int32_t game_episode_count(void) __attribute__((weak));
extern int32_t game_level_count(int32_t e) __attribute__((weak));
extern const char *game_level_map(int32_t e, int32_t l) __attribute__((weak));
#define SKILL 4            /* the campaign sessions' (test/run/campaign.py SESSION) */
#define EVERY 300u
#define LAST 2999u
#define BUDGET_US 8000u    /* ui.c WRITE_BUDGET_US */
static uint32_t ticks, every;
static int mounted;
typedef struct { uint8_t *buffer; uint32_t bytes, at, crc; } xor_t;
static void xor_sink(const uint8_t *bytes, uint32_t count, void *context)
{
 xor_t *x = context; uint32_t i;
 x->crc = b64_crc32(x->crc, bytes, count);
 for (i = 0; i < count && x->at + i < x->bytes; ++i) x->buffer[x->at + i] ^= bytes[i];
 x->at += count;
}
static uint32_t xor_base(uint8_t *buffer, uint32_t bytes)
{
 xor_t x; x.buffer = buffer; x.bytes = bytes; x.at = 0; x.crc = 0;
 (void)game_save_sink(xor_sink, &x);
 return x.crc;
}
static uint32_t pad16(uint32_t n) { return (n + 15u) & ~15u; }
static void save_unit(int on)
{
 code_loading_begin();
 b64_io_drain();
 if (on && !code_is_loaded("save")) code_load("save");
 if (!on && code_is_loaded("save")) code_unload("save");
 code_loading_end();
}
/* The map's episode in the game's level table, case-blind; 0 if absent. */
static int32_t episode_of(const char *map)
{
 int32_t e, l;
 for (e = 0; e < game_episode_count(); ++e)
  for (l = 0; l < game_level_count(e); ++l) {
   const char *m = game_level_map(e, l); uint32_t i = 0;
   if (!m) continue;
   while (m[i] && map[i] && (m[i] | 32) == (map[i] | 32)) ++i;
   if (!m[i] && !map[i]) return e;
  }
 return 0;
}
static void dump(const char *map, const uint8_t *bytes, uint32_t n)
{
#ifdef B64_HOST
 const char *d = getenv("B64_SAVES_DUMP"); char path[512]; FILE *f;
 if (!d || !*d) return;
 snprintf(path, sizeof(path), "%s/%s-%05lu.d", d, map, (unsigned long)ticks);
 if (!(f = fopen(path, "wb")) || fwrite(bytes, 1, n, f) != n || fclose(f)) sys_error("saves: cannot write %s", path);
#else
 (void)map; (void)bytes; (void)n;
#endif
}
static void point(uint32_t slot)
{
 uint32_t arena_bytes, max, room, n, base_crc, i, changed = 0, pumps = 0, t0;
 uint8_t *arena, *payload, *work, info[B64_SAVE_INFO_BYTES];
 int32_t coded, episode, freed; int begin = -1, r = -1, fits; char map[16];
 if (!game_save || !game_load || !game_save_sink || !game_new || !game_episode_count || !game_level_count || !game_level_map)
  sys_error("saves: the game lacks the save services");
 strncpy(map, b64_play_map(), sizeof(map) - 1u); map[sizeof(map) - 1u] = 0;
 episode = episode_of(map);
 save_unit(1);
 if (!mounted) { mounted = 1; (void)b64_save_mount(); }
 max = b64_save_payload_max();
 code_log();
 arena = b64_tiles_borrow(&arena_bytes);
 room = arena_bytes >= B64_SAVE_CODEC_WORK + pad16(max) ? arena_bytes - B64_SAVE_CODEC_WORK - pad16(max) : 0u;
 work = arena + arena_bytes - B64_SAVE_CODEC_WORK;
 n = game_save(arena, room);
 if (n > room) {
  log_printf("saves: point tick=%lu slot=%lu map=%s arena=%lu room=%lu stream=%lu over the room\n", (unsigned long)ticks,
             (unsigned long)slot, map, (unsigned long)arena_bytes, (unsigned long)room, (unsigned long)n);
  save_unit(0);
  b64_tiles_return();
  return;
 }
 (void)b64_save_free_scan(n, work);
 save_unit(0);   /* as ui.c: the game's transient units get the frames */
 game_new(episode, SKILL);
 b64_play_load(map);
 base_crc = xor_base(arena, n);
 save_unit(1);
 freed = b64_save_free_apply(arena, n, work);
 for (i = 0; i < n; ++i) changed += arena[i] != 0;
 dump(map, arena, n);
 payload = arena + pad16(n);
 coded = b64_save_encode(arena, n, payload, arena_bytes - B64_SAVE_CODEC_WORK - pad16(n), work);
 if (xor_base(arena, n) != base_crc) sys_error("saves: the base changed during a save");
 if (game_load(arena, n)) sys_error("saves: game_load refused the stream it saved");
 fits = coded >= 0 && (uint32_t)coded <= max;
 log_printf("saves: point tick=%lu slot=%lu map=%s episode=%ld arena=%lu room=%lu stream=%lu freed=%ld changed=%lu payload=%ld max=%lu fits=%d\n",
            (unsigned long)ticks, (unsigned long)slot, map, (long)episode, (unsigned long)arena_bytes, (unsigned long)room,
            (unsigned long)n, (long)freed, (unsigned long)changed, (long)coded, (unsigned long)max, fits);
 code_log();
 memset(info, 0, sizeof(info));
 memcpy(info, map, strlen(map));
 info[20] = (uint8_t)(ticks >> 24); info[21] = (uint8_t)(ticks >> 16); info[22] = (uint8_t)(ticks >> 8); info[23] = (uint8_t)ticks;
 t0 = sys_time_us();
 if (fits) begin = b64_save_write_begin(slot, info, payload, (uint32_t)coded);
 if (!begin) while ((r = b64_save_pump(BUDGET_US)) > 0) ++pumps;
 log_printf("saves: write tick=%lu slot=%lu begin=%d result=%d pumps=%lu write_us=%lu\n", (unsigned long)ticks,
            (unsigned long)slot, begin, r, (unsigned long)pumps, (unsigned long)(sys_time_us() - t0));
 save_unit(0);
 b64_tiles_return();
 b64_io_drain();
 b64_play_warm();
 log_flush();
}
void b64_pcprof_tick(int done)
{
 if (done) { ++ticks; return; }
 if (!every) {
  every = EVERY;
#ifdef B64_HOST
  { const char *v = getenv("B64_SAVES_EVERY"); if (v && *v) every = (uint32_t)strtoul(v, NULL, 10); }
#endif
 }
 if (ticks == LAST) { point(0); point(1); }
 else if (ticks && !(ticks % every)) point(0);
}
