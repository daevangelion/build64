/* SPDX-License-Identifier: MIT */
/* Scene-test source: the tile tables and the drawn-tile bits of
 * docs/specs/sw-sim.md 5 against a real pack and a game's map start. Not
 * part of any normal build (engine/render/test/tiletables.route):
 *
 *   B64_GAME=blood B64_PACK=<e1m1 pack, --game --lists>
 *   B64_SCENE_TEST_SOURCES=engine/render/test/tiletables.c
 *   test/run/scene.sh --host engine/render/test/tiletables.route
 *
 * It declares 6,144 tile numbers before the tile cache boots (Shadow
 * Warrior's table, above the set's count) and leaves one line in the
 * engine log, which the scene observes. Checks:
 *   1. tables: numtiles is the declared count, the entries past the set's
 *      are 0 x 0 with no animation, the rest the cooked table;
 *   2. gotpic: after a frame the bits of the start sector's floor, of a
 *      floor drawn with a 0 x 0 tile and with tile 6000 (past the set), of
 *      a sprite with a 0 x 0 tile and of the 2D layer's pictures (a 0 x 0
 *      one too) are set; a tile nothing draws has none;
 *   3. live picanm: a cooked list's floor key whose picture is static at
 *      the bake draws the next frame once the game gives the picture an
 *      animation, and the base again once the type is cleared (sf 0); an
 *      animated tile drawn on a surface shows its base once its sf is 0;
 *   4. save records: after writes to picanm the save's records restore the
 *      table over the cooked one; a restore without them (the control)
 *      leaves the cooked table; a record out of range is refused with the
 *      table untouched.
 * Without this source the log line is absent and the scene fails. */
#include <string.h>
#include "b64/build.h"
#include "b64/tiles.h"
#include "b64/render.h"
#include "b64/map.h"
#include "b64/eng.h"
#include "b64/io.h"
#include "b64/save.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/render/rintern.h"
#ifdef B64_BAKE
#include "engine/render/bakeint.h"
#endif
#define NUMBERS 6144u
#define PAST 6000
static unsigned checks, failed;
static int32_t turn;   /* added to the start angle (Build angle units) */
static void check(int ok, const char *what)
{
 ++checks;
 if (!ok) { ++failed; log_printf("tiletables: FAIL %s\n", what); }
}
static int got(int32_t t) { return t >= 0 && t < numtiles && (gotpic[t >> 3] >> (t & 7) & 1); }
static void clear_got(void) { memset(gotpic, 0, ((uint32_t)numtiles + 7u) / 8u); }
static b64_view_t start_view(int32_t clock)
{
 const b64_map_t *m = b64_map_current(); b64_view_t v;
 memset(&v, 0, sizeof(v));
 /* at eye height above the start sector's floor: the floor is seen */
 v.x = m->startx; v.y = m->starty; v.z = getflorzofslope((int16_t)m->startsect, m->startx, m->starty) - (40 << 8);
 v.ang_q16 = ((m->startang + turn) & 2047) << 16;
 v.horiz_q16 = 100 << 16; v.sect = m->startsect; v.visibility = m->visibility; v.clock = clock;
 return v;
}
static void frame(int32_t clock)
{
 b64_view_t v = start_view(clock); b64_render_stats_t s;
 b64_io_frame(); b64_render_frame(&v, &s);
}
static int same(const picanm_t *a, const picanm_t *b)
{ return a->num == b->num && a->xofs == b->xofs && a->yofs == b->yofs && a->sf == b->sf && a->extra == b->extra; }
/* A tile number below the set's count with size 0 x 0 (-1: none). */
static int32_t empty_tile(uint32_t count)
{
 uint32_t t;
 for (t = 1; t < count; ++t) if (!tilesiz[t].x && !tilesiz[t].y && !picanm[t].num) return (int32_t)t;
 return -1;
}
static int32_t d2_tiles[2];
static void draw_2d(void)
{
 eng_rotatesprite(ENG_2D_HUD_TOP, 40 << 16, 40 << 16, 65536, 0, d2_tiles[0], 0, 0, 16, 0, 0, 319, 199);
 eng_rotatesprite(ENG_2D_HUD_TOP, 80 << 16, 40 << 16, 65536, 0, d2_tiles[1], 0, 0, 16, 0, 0, 319, 199);
}
static uint32_t tables(uint8_t *arena, uint32_t bytes)
{
 uint32_t count = 0, t, bad = 0, first = 0; const picanm_t *cooked = b64_tiles_cooked(arena, bytes, &count);
 check(cooked != NULL, "the cooked table reads");
 if (!cooked) return 0;
 check((uint32_t)numtiles == NUMBERS && count < NUMBERS, "numtiles is the declared count, above the set's");
 for (t = 0; t < (uint32_t)numtiles; ++t) {
  static const picanm_t none;
  if (t < count ? !same(&picanm[t], &cooked[t]) : (tilesiz[t].x || tilesiz[t].y || !same(&picanm[t], &none)))
   if (!bad++) first = t;
 }
 if (bad) log_printf("tiletables: %lu entries differ, first %lu (count %lu)\n", (unsigned long)bad, (unsigned long)first, (unsigned long)count);
 check(!bad, "the tables: the cooked entries, 0 x 0 with no animation past them");
 check(!b64_tiles_anims_changed(), "the bound table is the cooked one");
 return count;
}
static void drawn_bits(uint32_t count)
{
 const b64_map_t *m = b64_map_current(); sectortype *sec = &sector[m->startsect];
 int32_t empty = empty_tile(count), floor = sec->floorpicnum, i, spr = -1, unseen = -1; b64_gpu_counts_t c;
 spritetype keep;
 b64_tile_t info;
 check(empty >= 0, "the set has a 0 x 0 tile");
 frame(0); clear_got(); frame(0);
 check(got(b64_render_animate(floor, 0)), "the start sector's floor");
 check(!got(PAST) && !got(empty), "tiles nothing draws have no bit");
 /* a floor drawn with a 0 x 0 tile, then with a tile past the set's */
 sec->floorpicnum = (int16_t)empty; clear_got(); frame(0);
 check(got(empty), "a floor of a 0 x 0 tile");
 sec->floorpicnum = PAST; clear_got(); frame(0);
 check(got(PAST), "a floor of a tile past the set");
 sec->floorpicnum = (int16_t)floor;
 /* a facing sprite in front of the camera, of a stored tile nothing else draws */
 for (i = (int32_t)count - 1; i > 0 && unseen < 0; --i)
  if (tilesiz[i].x >= 16 && tilesiz[i].y >= 16 && b64_tile_info(i, 0, &info) && !got(i) && !picanm[i].num) unseen = i;
 for (i = 0; i < numsectors && spr < 0; ++i) spr = headspritesect[i];
 check(spr >= 0 && unseen > 0, "a sprite to move and a tile for it");
 if (spr >= 0 && unseen > 0) {
  keep = sprite[spr];
  sprite[spr].x = m->startx + (sintable[(m->startang + 512) & 2047] >> 6);
  sprite[spr].y = m->starty + (sintable[m->startang & 2047] >> 6);
  sprite[spr].z = getflorzofslope((int16_t)m->startsect, sprite[spr].x, sprite[spr].y);
  sprite[spr].cstat = 0; sprite[spr].picnum = (int16_t)unseen;
  sprite[spr].xrepeat = sprite[spr].yrepeat = 64;
  changespritesect((int16_t)spr, (int16_t)m->startsect);
  clear_got(); frame(0);
  check(got(unseen), "a sprite's tile");
  changespritesect((int16_t)spr, keep.sectnum);
  sprite[spr] = keep;
 }
 /* the 2D layer: a 0 x 0 picture and the floor's */
 d2_tiles[0] = empty; d2_tiles[1] = floor; clear_got();
 b64_io_frame(); b64_render_frame_2d(0, draw_2d, &c);
 check(got(empty) && got(b64_render_animate(floor, 0)), "the 2D layer's pictures");
}
#ifdef B64_BAKE
/* A drawn cooked floor key whose picture P is static, P + 1 below the set's
 * count, P on nothing in the drawn sectors that is drawn today's way (flats
 * of sectors without lists, walls without a key, masked parts, sprites) and
 * P + 1 not drawn: -1 none. */
static int32_t baked_static_floor(uint32_t count)
{
 int32_t s, w, k;
 for (s = 0; s < numsectors; ++s) {
  rec_t *r; bkey_t *q; int32_t p, t, clash = 0;
  if (!(gotsector[s >> 3] >> (s & 7) & 1) || !bk.rec_of || !bk.rec_of[s] || (bk.state[s] & ST_FAIL)) continue;
  r = (rec_t *)(void *)(bk.cache + (uint32_t)(bk.rec_of[s] - 1u) * UNIT);
  if (r->flatkey[0] == 0xff) continue;
  q = &keys_of(r)[r->flatkey[0]];
  p = q->picnum;
  if (!q->fresh || q->off || p != sector[s].floorpicnum || p + 1 >= (int32_t)count || picanm[p].num ||
      (picanm[p].sf & PICANM_ANIMTYPE_MASK) || got(p + 1) || !got(p)) continue;
  for (t = 0; t < numsectors && !clash; ++t) {
   const sectortype *o = &sector[t]; int listed; const uint8_t *wk = NULL;
   if (!(gotsector[t >> 3] >> (t & 7) & 1)) continue;
   listed = bk.rec_of[t] && !(bk.state[t] & ST_FAIL);
   if (listed) wk = wallkey_of((rec_t *)(void *)(bk.cache + (uint32_t)(bk.rec_of[t] - 1u) * UNIT));
   if (!listed && (o->floorpicnum == p || o->ceilingpicnum == p)) clash = 1;
   for (w = o->wallptr; w < o->wallptr + o->wallnum; ++w)
    if (wall[w].overpicnum == p || (wall[w].picnum == p && (!wk || wk[2 * (w - o->wallptr)] == 0xff))) clash = 1;
   for (k = headspritesect[t]; k >= 0; k = nextspritesect[k]) if (sprite[k].picnum == p) clash = 1;
  }
  if (!clash) return p;
 }
 return -1;
}
#endif
static void live_picanm(uint32_t count)
{
 int32_t i, animated = -1; picanm_t keep;
#ifdef B64_BAKE
 int32_t p = -1;
 /* the first of 8 views from the start position that shows one */
 for (turn = 0; turn < 2048 && p < 0; turn += 256) {
  for (i = 0; i < 8; ++i) frame(1);   /* the view's lists read */
  memset(gotsector, 0, ((uint32_t)numsectors + 7u) / 8u); clear_got(); frame(1);
  p = baked_static_floor(count);
 }
 turn -= 256;
 check(p >= 0, "a cooked floor key with a static picture");
 if (p >= 0) {
  keep = picanm[p];
  picanm[p].num = 1; picanm[p].sf = (uint8_t)((picanm[p].sf & ~PICANM_ANIMSPEED_MASK) | PICANM_ANIMTYPE_FWD);
  clear_got(); frame(1);
  check(got(p + 1) && !got(p), "a cooked key's picture animated after the bake draws its next frame");
  picanm[p].sf = 0;
  clear_got(); frame(1);
  check(got(p) && !got(p + 1), "the animation cleared (sf 0): the base again");
  picanm[p] = keep;
 }
 turn = 0;
#endif
 /* an animated tile drawn on the start sector's floor: sf 0 stops it */
 for (i = 1; i + 1 < (int32_t)count && animated < 0; ++i)
  if (picanm[i].num && (picanm[i].sf & PICANM_ANIMTYPE_MASK) == PICANM_ANIMTYPE_FWD && b64_render_animate(i, 1 << (picanm[i].sf & 15)) != i)
   animated = i;
 check(animated > 0, "an animated tile");
 if (animated > 0) {
  sectortype *sec = &sector[b64_map_current()->startsect]; int16_t floor = sec->floorpicnum;
  int32_t clock = 1 << (picanm[animated].sf & 15), shown = b64_render_animate(animated, clock);
  sec->floorpicnum = (int16_t)animated; clear_got(); frame(clock);
  check(got(shown) && !got(animated), "the animated floor draws its frame");
  keep = picanm[animated]; picanm[animated].sf = 0;
  clear_got(); frame(clock);
  check(got(animated) && !got(shown), "sf 0 on the animated tile: its base, no stale frame");
  picanm[animated] = keep; sec->floorpicnum = floor;
 }
}
static void save_records(uint8_t *arena, uint32_t bytes, uint32_t count)
{
 uint32_t room = b64_tiles_cooked_room();
 uint8_t *records = arena + room; int32_t k, i, t = -1;
 picanm_t *want = (picanm_t *)(void *)(records + 8192u);   /* the table as saved */
 uint8_t bad[B64_SAVE_ANIM_RECORD];
 check(bytes >= room + 8192u + sizeof(picanm_t) * NUMBERS, "the arena holds the cooked table, the records and a copy");
 k = b64_save_anim_diff(records, 8192u, arena, room);
 check(k == 0, "no records for the cooked table");
 for (i = 1; i < (int32_t)count && t < 0; ++i) if (picanm[i].num && (picanm[i].sf & PICANM_ANIMTYPE_MASK)) t = i;
 check(t > 0, "an animated tile to change");
 if (t <= 0) return;
 picanm[t].sf &= (uint8_t)~PICANM_ANIMTYPE_MASK;   /* as the game clears a key's animation */
 picanm[PAST].num = 3; picanm[PAST].sf = PICANM_ANIMTYPE_OSC | 2;
 check(b64_tiles_anims_changed(), "the changed table is not the cooked one");
 memcpy(want, picanm, sizeof(picanm_t) * NUMBERS);
 k = b64_save_anim_diff(records, 8192u, arena, room);
 check(k == 2 && (records[0] << 8 | records[1]) == t && (records[7] << 8 | records[8]) == PAST, "two records, ascending");
 /* the control: a load without the records leaves the cooked table */
 check(!b64_save_anim_restore(records, 0, arena, room), "restore without records");
 check(memcmp(want, picanm, sizeof(picanm_t) * NUMBERS) && !b64_tiles_anims_changed(), "without the records the table differs");
 check(!b64_save_anim_restore(records, (uint32_t)k, arena, room), "restore with the records");
 check(!memcmp(want, picanm, sizeof(picanm_t) * NUMBERS), "the records give the saved table back");
 memset(bad, 0, sizeof(bad)); bad[0] = (uint8_t)(NUMBERS >> 8); bad[1] = (uint8_t)NUMBERS;
 check(b64_save_anim_restore(bad, 1, arena, room) == -1 && !memcmp(want, picanm, sizeof(picanm_t) * NUMBERS),
       "a record past the table is refused, the table untouched");
 check(b64_save_anim_diff(records, 7u, arena, room) == -1, "records past the capacity are refused");
 (void)b64_save_anim_restore(records, 0, arena, room);
}
void b64_scene_test_boot(void)
{
 game_decl_t d;
 b64_rate_boot();
 d = *b64_game_decl(); d.tile_numbers = NUMBERS;
 b64_rate_set(&d);
}
void b64_scene_test_map(void)
{
 uint8_t *arena; uint32_t bytes, count;
 b64_render_set_hooks(NULL);   /* the game's sprite pass would edit the moved sprite */
 b64_io_drain(); arena = b64_tiles_borrow(&bytes);
 count = tables(arena, bytes);
 b64_tiles_return();
 if (count) {
  drawn_bits(count);
  live_picanm(count);
  b64_io_drain(); arena = b64_tiles_borrow(&bytes);
  save_records(arena, bytes, count);
  b64_tiles_return();
 }
 log_printf("tiletables: checks=%u failed=%u\n", checks, failed);
}
