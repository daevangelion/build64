/* SPDX-License-Identifier: MIT */
/* Scene-test source: one save and its load in the middle of a play scene,
 * the front end's way (engine/ui/ui.c save_snapshot and load_slot), host
 * and cart; the regression test of a save over the largest copy without
 * the free-record rule (test/run/save-late.py, `make save-late`). Not part
 * of any normal build:
 *
 *   B64_GAME=blood B64_PACK=<pack> \
 *   B64_SCENE_TEST_SOURCES="engine/test/scene-saveload.c [engine/test/save-slow.c]" \
 *   test/run/scene.sh --host|--ares test/scenes/save-late-e4m7.route
 *
 * After game tick AT, before the next: the largest save of the map's
 * campaign session in the M8 sweep (n64-save.md 3.1: E2M2 2700, E4M7 1800),
 * else 1800; on the host $B64_SAVELOAD_AT if set.
 *   save  the stream S by game_save into the tile cache's arena; the free
 *         records scanned (b64_save_free_scan); game_new(E, SKILL), E the
 *         map's episode in the game's level table, and the map loaded and
 *         started (the base B); B streamed XOR into S; the free records'
 *         difference cleared (b64_save_free_apply); encoded after S with
 *         all the arena's room as capacity (a payload over the store's
 *         largest is measured, then refused as ui.c refuses it); B XOR
 *         again and game_load of the result (the game goes on from it, as
 *         after a save in the front end); written to slot 0 in ui.c's
 *         8 ms budgets until committed;
 *   load  slot 0 read and decoded; game_new and the map as for the save;
 *         B XOR into the difference; refused unless B's and S's CRCs are
 *         the saved ones; game_load.
 * Line: saves: saveload tick=T map=M stream=N freed=F payload=P max=X
 *       live=H saved=H loaded=H result=R write_us=W pumps=K
 * live, the state hash before the save; saved, after it (the game's
 * state with its free records as the base's); loaded, after the load; R
 * ok, too-large (the payload over the store's largest: nothing written,
 * the game goes on from the saved state), or the first step that failed;
 * W the write's time from its start to its commit, K the pumps that
 * returned busy (0 0 without a write).
 * On the host $B64_SAVELOAD=plain does nothing (the reference run) and
 * =nofree leaves the free records as they are (the save before the rule). */
#ifdef B64_HOST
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
#define SKILL 4            /* the campaign sessions' (test/run/campaign.py SESSION) */
static const struct { const char *map; uint32_t tick; } AT[] = { { "e2m2", 2700u }, { "e4m7", 1800u } };
#define SLOT 0u
#define BUDGET_US 8000u    /* ui.c WRITE_BUDGET_US */
static uint32_t ticks, at, write_us, pumps;
static int mode;           /* 0 save and load, 1 plain, 2 no free-record rule */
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
static void be32w(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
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
static void hex(char out[17], uint64_t v)
{
 int i;
 for (i = 15; i >= 0; --i) { out[i] = "0123456789abcdef"[v & 15u]; v >>= 4; }
 out[16] = 0;
}
/* The save; returns the result word. */
static const char *save(const char *map, int32_t episode, uint8_t info[B64_SAVE_INFO_BYTES], uint32_t *stream,
                        int32_t *freed, int32_t *coded)
{
 uint32_t arena_bytes, max = b64_save_payload_max(), room, n, base_crc, crc;
 uint8_t *arena, *payload, *work; int r;
 arena = b64_tiles_borrow(&arena_bytes);
 if (arena_bytes < B64_SAVE_CODEC_WORK + pad16(max) + 16u) { b64_tiles_return(); return "arena"; }
 room = arena_bytes - B64_SAVE_CODEC_WORK - pad16(max);
 work = arena + arena_bytes - B64_SAVE_CODEC_WORK;
 n = *stream = game_save(arena, room);
 if (n > room) { b64_tiles_return(); return "room"; }
 (void)b64_save_free_scan(n, work);
 save_unit(0);   /* as ui.c: the game's transient units get the frames */
 game_new(episode, SKILL);
 b64_play_load(map);
 base_crc = xor_base(arena, n);
 save_unit(1);
 *freed = mode == 2 ? 0 : b64_save_free_apply(arena, n, work);
 payload = arena + pad16(n);
 *coded = b64_save_encode(arena, n, payload, arena_bytes - B64_SAVE_CODEC_WORK - pad16(n), work);
 if (xor_base(arena, n) != base_crc) sys_error("saves: the base changed during a save");
 crc = b64_crc32(0, arena, n);
 if (game_load(arena, n)) sys_error("saves: game_load refused the stream it saved");
 if (*coded < 0 || (uint32_t)*coded > max) { b64_tiles_return(); return "too-large"; }
 memset(info, 0, B64_SAVE_INFO_BYTES);
 memcpy(info, map, strlen(map));
 be32w(info + 20, ticks); be32w(info + 24, n); be32w(info + 28, base_crc); be32w(info + 32, crc);
 if (b64_save_write_begin(SLOT, info, payload, (uint32_t)*coded)) { b64_tiles_return(); return "write-begin"; }
 write_us = sys_time_us();
 while ((r = b64_save_pump(BUDGET_US)) > 0) ++pumps;
 write_us = sys_time_us() - write_us;
 b64_tiles_return();
 return r ? "write" : NULL;
}
/* The load of slot 0 (ui.c load_slot); NULL when the game runs it. */
static const char *load(const char *map, int32_t episode, const uint8_t info[B64_SAVE_INFO_BYTES])
{
 uint32_t arena_bytes, max = b64_save_payload_max(), n = be32(info + 24);
 uint8_t *arena, *payload; int32_t got, raw; b64_save_slot_t s[B64_SAVE_SLOTS];
 b64_save_slots(s);
 if (s[SLOT].state != B64_SAVE_OK || memcmp(s[SLOT].info, info, B64_SAVE_INFO_BYTES)) return "slot";
 arena = b64_tiles_borrow(&arena_bytes);
 if (arena_bytes < pad16(max) + pad16(n)) { b64_tiles_return(); return "arena"; }
 payload = arena + arena_bytes - pad16(max);
 got = b64_save_read(SLOT, payload, pad16(max));
 raw = got < 0 ? -1 : b64_save_decode(payload, (uint32_t)got, arena, arena_bytes - pad16(max));
 if (raw != (int32_t)n) { b64_tiles_return(); return got < 0 ? "read" : "decode"; }
 save_unit(0);
 game_new(episode, SKILL);
 b64_play_load(map);
 if (xor_base(arena, n) != be32(info + 28) || b64_crc32(0, arena, n) != be32(info + 32)) sys_error("saves: load crc");
 if (game_load(arena, n)) sys_error("saves: game_load refused the saved stream");
 b64_tiles_return();
 return NULL;
}
static void point(void)
{
 uint8_t info[B64_SAVE_INFO_BYTES]; uint32_t n = 0, max; int32_t freed = 0, coded = -1, episode; const char *r;
 char map[16], live[17], saved[17], loaded[17] = "-";
 if (!game_save || !game_load) sys_error("saves: the game lacks the save services");
 strncpy(map, b64_play_map(), sizeof(map) - 1u); map[sizeof(map) - 1u] = 0;
 episode = episode_of(map);
 hex(live, game_state_hash());
 save_unit(1);
 (void)b64_save_mount();
 max = b64_save_payload_max();
 r = save(map, episode, info, &n, &freed, &coded);
 hex(saved, game_state_hash());
 if (!r) {
  save_unit(1);
  r = load(map, episode, info);
  if (!r) hex(loaded, game_state_hash());
 }
 save_unit(0);
 b64_io_drain();
 b64_play_warm();
 log_printf("saves: saveload tick=%lu map=%s stream=%lu freed=%ld payload=%ld max=%lu live=%s saved=%s loaded=%s result=%s "
            "write_us=%lu pumps=%lu\n",
            (unsigned long)ticks, map, (unsigned long)n, (long)freed, (long)coded, (unsigned long)max, live, saved, loaded,
            r ? r : "ok", (unsigned long)write_us, (unsigned long)pumps);
 log_flush();
}
void b64_pcprof_tick(int done)
{
 if (done) { ++ticks; return; }
 if (!at) {
  unsigned i;
  at = 1800u;
  for (i = 0; i < sizeof(AT) / sizeof(AT[0]); ++i) if (!strcmp(b64_play_map(), AT[i].map)) at = AT[i].tick;
#ifdef B64_HOST
  {
   const char *v = getenv("B64_SAVELOAD_AT"), *m = getenv("B64_SAVELOAD");
   if (v && *v) at = (uint32_t)strtoul(v, NULL, 10);
   if (m && !strcmp(m, "plain")) mode = 1;
   else if (m && !strcmp(m, "nofree")) mode = 2;
   else if (m && *m) sys_error("saves: B64_SAVELOAD is plain or nofree");
  }
#endif
 }
 if (ticks == at && mode != 1) point();
}
