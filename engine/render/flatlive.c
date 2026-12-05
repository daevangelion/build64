/* SPDX-License-Identifier: MIT */
/* Floors and ceilings over moved wall points (docs/specs/build-render.md
 * 1.1, docs/design/render.md section 2): the cook's polygons of a sector
 * (n64-map.md 1) are its outline over the map file's points; where the
 * game moved points so that they no longer cover the outline, polygons
 * are made from the live points (flatcut.c) and kept until the points
 * move again.
 *
 * Which sectors: only those build_wall_moved named since the map load
 * (the world's bitmap; the game announces every moved point that way,
 * build.h). For such a sector a hash of its walls tells whether they
 * changed since it was last decided. When they did, the polygons drawn
 * last (the cook's, or the last cut's) are tested first: they still cover
 * the outline exactly when each is still convex and turned the right way
 * (their walls are the outline and their diagonals cancel, so the number
 * of polygons over a point is the outline's winding number there: with
 * none turned over it is 1 inside and 0 outside). Doors that slide or turn
 * whole keep theirs; a sector whose hole turned inside it (E1M1's corridor
 * 55 and its doors 50, 51) gets new ones: of a list we cut, only the
 * failing polygons' region is cut again (flatcut.c flat_keep), else the
 * whole sector. A sector back in a shape its cooked polygons fit (doors
 * open as stored) draws those again.
 *
 * Storage: 32 slots of decisions and an arena of the polygons made (`map`
 * row, at the map's load, ARENA or ARENA_WIDE bytes); the cut's work nodes and its
 * output before it is kept come from the collision scratch, which the
 * world lends while nothing collides (engine/world/clip.c, 13,824 bytes:
 * room for a sector of 800 walls). A slot is taken least recently used
 * first; a cut that finds too little room left in the arena packs the
 * kept lists down, and empties it and every slot only when that is not
 * enough (the sectors seen next are decided again). A sector the
 * cut refuses (walls that cross away from their ends, a broken loop, no
 * room) draws its cooked polygons until its points move again; test builds
 * log it once a sector a map. */
#include <string.h>
#ifdef B64_HOST
#include <stdlib.h>
#endif
#include "engine/render/rintern.h"
#include "engine/render/flatcut.h"
#include "engine/core/log.h"
#include "engine/world/wintern.h"   /* world_moved, world_clip_scratch */

#define SLOTS 32u
/* Blocks of walls hashed apart: the watched sector (the last decided)
 * tests again only polygons with a corner in a block that changed. */
#define BLOCKS 32u
/* Arena bytes: 1 KiB on maps of u8 entries (the largest cut, e3m8's, is
 * 501), 4 KiB on maps of u16 (only cpsl: sector 147, 278 walls, cuts to
 * 2,054-2,066 bytes; over 2 KiB it was cut again on every still frame).
 * A larger cut is drawn from the scratch it was made in and cut again at
 * its next draw. CP09's map row: peak 676,996 of 679,936. */
#define ARENA 1024u
#define ARENA_WIDE 4096u
typedef struct { uint32_t hash, used; int16_t sect; uint16_t cooked; uint32_t at, bytes; } slot_t;
static struct {
 slot_t *slot;
 uint8_t *arena, *seen;   /* seen: test builds, bits 2s and 2s+1: sector s cut, refused (each logged once) */
 uint32_t *block;         /* the watched sector's block hashes when last decided */
 int32_t watch;
 uint32_t arena_used, arena_bytes, width, clock, worst_us;
} lv;

void r_flat_live_map(void)
{
 uint32_t i;
 lv.width = rf.map->polywide ? 2u : 1u;
 lv.arena_bytes = rf.map->polywide ? ARENA_WIDE : ARENA;
 lv.slot = b64_map_alloc(SLOTS * sizeof(slot_t));
 lv.arena = b64_map_alloc(lv.arena_bytes);
 lv.block = b64_map_alloc(BLOCKS * 4u);
 lv.watch = -1;
 lv.seen = B64_TEST ? b64_map_alloc(((uint32_t)numsectors + 3u) / 4u) : NULL;
 if (lv.seen) memset(lv.seen, 0, ((uint32_t)numsectors + 3u) / 4u);
 for (i = 0; i < SLOTS; ++i) { lv.slot[i].sect = -1; lv.slot[i].used = 0; lv.slot[i].bytes = 0; }
 lv.arena_used = lv.clock = lv.worst_us = 0;
}

/* The sector's walls in BLOCKS blocks of 1 << *shift: a hash of each
 * block's points and point2s into b, of them all returned. */
static uint32_t hash_of(int32_t sect, uint32_t *b, uint32_t *shift)
{
 const sectortype *s = &sector[sect];
 const walltype *w = &wall[s->wallptr];
 uint32_t i, k, n = (uint32_t)s->wallnum, sh = 0, h = 2166136261u ^ (uint32_t)s->wallptr ^ (n << 16);
 while ((n - 1u) >> sh >= BLOCKS) ++sh;
 for (k = 0; k <= (n - 1u) >> sh; ++k) {
  uint32_t g = 2166136261u ^ k;
  for (i = k << sh; i < n && i < (k + 1u) << sh; ++i) {
   g = (g ^ (uint32_t)w[i].x ^ ((uint32_t)(uint16_t)w[i].point2 << 20)) * 16777619u;
   g = (g ^ (uint32_t)w[i].y) * 16777619u;
  }
  b[k] = g; h = (h ^ g) * 16777619u;
 }
 *shift = sh;
 return h;
}
/* Test builds log a sector's first cut on the map, a new worst time and a
 * cut that was not exact; the host with B64_FLAT_LOG set logs every cut. */
static int log_every(void)
{
#ifdef B64_HOST
 static int every = -1;
 if (every < 0) every = getenv("B64_FLAT_LOG") != NULL;
 return every;
#else
 return 0;
#endif
}
#ifdef B64_HOST
/* Host builds: a cut's polygons are convex, turned the right way, and
 * their area is the outline's minus its holes': where the walls' winding
 * number is positive (slabs between the points' heights; a lobe turned the
 * other way, a hole pushed out through the outer loop, an arm inside a
 * hole are not floor). A self-crossing outline has no exact cover with
 * wall points; a cut that is not exact is logged with its walls. */
static double inside_area2(const walltype *w, uint32_t n, int32_t first)
{
 double total = 0.0;
 uint32_t i, j, k;
 for (i = 0; i < n; ++i) {
  double low = w[i].y, high = 1e18;
  for (j = 0; j < n; ++j) if (w[j].y > low && w[j].y < high) high = w[j].y;
  if (high == 1e18) continue;
  {
   double xs[1024]; int ds[1024], wn = 0; uint32_t m = 0, dup = 0;
   for (j = 0; j < i; ++j) dup |= w[j].y == w[i].y;
   if (dup) continue;
   for (j = 0; j < n && m < 1024u; ++j) {
    const walltype *a = &w[j], *b = &w[w[j].point2 - first];
    double ay = a->y, by = b->y, lo = ay < by ? ay : by, hi = ay < by ? by : ay, mid = (low + high) / 2;
    if (lo <= low && hi >= high && ay != by) { xs[m] = a->x + (b->x - (double)a->x) * (mid - ay) / (by - ay); ds[m++] = by < ay ? 1 : -1; }
   }
   for (j = 1; j < m; ++j)
    for (k = j; k > 0 && xs[k - 1] > xs[k]; --k) { double t = xs[k]; int d = ds[k]; xs[k] = xs[k - 1]; ds[k] = ds[k - 1]; xs[k - 1] = t; ds[k - 1] = d; }
   for (j = 0; j + 1 < m; ++j) { wn += ds[j]; if (wn > 0) total += 2.0 * (xs[j + 1] - xs[j]) * (high - low); }
  }
 }
 return total;
}
static void verify(int32_t sect, const uint8_t *out, uint32_t bytes)
{
 const walltype *w = &wall[sector[sect].wallptr];
 int64_t polys = 0;
 double loops;
 uint32_t at = 0, k, n = (uint32_t)sector[sect].wallnum, bad = 0;
 loops = inside_area2(w, n, sector[sect].wallptr);
 while (at < bytes) {
  uint32_t c[B64_MAP_POLY_MAX], count;
  uint16_t h;
  if (lv.width == 2u) { memcpy(&h, out + at, 2u); count = h; at += 2u; } else count = out[at++];
  for (k = 0; k < count; ++k) {
   if (lv.width == 2u) { memcpy(&h, out + at, 2u); c[k] = h; at += 2u; } else c[k] = out[at++];
  }
  for (k = 0; k < count; ++k) {
   const walltype *a = &w[c[(k + count - 1u) % count]], *b = &w[c[k]], *d = &w[c[(k + 1u) % count]];
   bad += ((int64_t)b->x - a->x) * ((int64_t)d->y - a->y) - ((int64_t)b->y - a->y) * ((int64_t)d->x - a->x) < 0;
   if (k >= 1u && k + 1u < count)
    polys += ((int64_t)b->x - w[c[0]].x) * ((int64_t)d->y - w[c[0]].y) - ((int64_t)b->y - w[c[0]].y) * ((int64_t)d->x - w[c[0]].x);
  }
 }
 if (bad || (double)polys - loops > 0.5 || loops - (double)polys > 0.5) {
  log_printf("flat-live: sect=%ld VERIFY polygons' area2=%lld inside area2=%lld corners turning right=%lu\n", (long)sect,
             (long long)polys, (long long)(loops + 0.5), (unsigned long)bad);
  for (k = 0; k < n; ++k)
   log_printf("flat-live: sect=%ld wall %lu x=%ld y=%ld point2=%ld\n", (long)sect, (unsigned long)k, (long)w[k].x, (long)w[k].y,
              (long)(w[k].point2 - sector[sect].wallptr));
 }
}
#endif
/* Slot s's polygons (bytes at `from`, in the lent scratch) into the arena:
 * its old ones freed, the others packed down when the room left is too
 * small, all dropped when that is not enough. */
static void keep(slot_t *s, int32_t sect, const uint8_t *from, uint32_t bytes)
{
 uint32_t i;
 if (s->sect == sect && !s->cooked && s->at + s->bytes == lv.arena_used) lv.arena_used = s->at;
 s->sect = (int16_t)sect; s->cooked = 1u;
 if (lv.arena_bytes - lv.arena_used < bytes) {
  /* lowest first: each moves down to where the last ended */
  uint32_t at = 0;
  for (;;) {
   slot_t *low = NULL;
   for (i = 0; i < SLOTS; ++i) {
    slot_t *t = &lv.slot[i];
    if (t->sect >= 0 && !t->cooked && t->at >= at && (!low || t->at < low->at)) low = t;
   }
   if (!low) break;
   memmove(lv.arena + at, lv.arena + low->at, low->bytes);
   low->at = at; at += low->bytes;
  }
  lv.arena_used = at;
  if (lv.arena_bytes - at < bytes) {
   for (i = 0; i < SLOTS; ++i) if (!lv.slot[i].cooked) lv.slot[i].sect = -1;
   lv.arena_used = 0;
   s->sect = (int16_t)sect;
  }
 }
 memcpy(lv.arena + lv.arena_used, from, bytes);
 s->cooked = 0; s->at = lv.arena_used; s->bytes = bytes; lv.arena_used += bytes;
}
__attribute__((noinline, cold)) static void live(int32_t sect, rpolys_t *p)
{
 const b64_map_t *map = rf.map;
 const walltype *w = &wall[sector[sect].wallptr];
 uint32_t b[BLOCKS], shift, h = hash_of(sect, b, &shift), i, n = (uint32_t)sector[sect].wallnum, t0, us, lent, moved = ~0u;
 uint32_t work = (flat_cut_work(n) + 3u) & ~3u, entries, room;
 uint8_t *scratch = world_clip_scratch(&lent), *res;
 const uint8_t *list;
 slot_t *s = NULL, *old = NULL;
 flat_cut_stats_t st;
 int32_t bytes;
 int first = 0, ours;
 ++lv.clock;
 for (i = 0; i < SLOTS; ++i) {
  slot_t *t = &lv.slot[i];
  if (t->sect == sect) { s = t; break; }
  /* else the first free slot, or the least recently used */
  if (!old || (old->sect >= 0 && (t->sect < 0 || t->used < old->used))) old = t;
 }
 if (s && s->hash == h) {
  s->used = lv.clock;
  if (s->cooked == 1u) return;
  if (!s->cooked) { p->base = lv.arena + s->at; p->at = 0; p->end = s->bytes / lv.width; return; }
  /* 2: too large to keep, cut again for this draw */
 }
 if (!s) { s = old; s->sect = -1; }
 s->hash = h; s->used = lv.clock;
 /* the watched sector's list fitted its points when last decided: only
  * its blocks that changed since can make a polygon fail */
 if (lv.watch == sect && s->sect == sect) {
  moved = 0;
  for (i = 0; i < BLOCKS; ++i) moved |= (uint32_t)(b[i] != lv.block[i]) << i;
 }
 lv.watch = sect; memcpy(lv.block, b, sizeof(b));
 /* the polygons drawn last (kept, or cut, or the cook's) while they fit,
  * else their failing region cut again (flatcut.c flat_keep): its output
  * (those kept and the region's) at the scratch's end, its work below.
  * The cook's polygons cover the outline but are no exact sum of its
  * walls (cpsl 32 and 184: a region cut from them missed 32,768 and
  * 16,384 units): from them only all kept (room 0), else the sector is cut */
 ours = s->sect == sect && !s->cooked;
 if (ours) { list = lv.arena + s->at; entries = s->bytes / lv.width; }
 else { list = map->polys + map->polyfirst[sect] * lv.width; entries = map->polyfirst[sect + 1] - map->polyfirst[sect]; }
 room = entries * lv.width + flat_cut_room(FLAT_KEEP_EDGES, lv.width);
 res = scratch + ((lent - room) & ~3u);
 t0 = sys_profile_ticks();
 bytes = lent < room ? -1 : flat_keep(w, n, lv.width == 2u, list, entries, res, ours ? room : 0u, moved, shift, scratch,
                                      (uint32_t)(res - scratch), &st);
 us = sys_profile_us(sys_profile_ticks() - t0);
 if (bytes == FLAT_CUT_KEPT) {
  if (!ours) { s->sect = (int16_t)sect; s->cooked = 1u; return; }
#ifdef B64_HOST
  verify(sect, list, s->bytes);
#endif
  p->base = lv.arena + s->at; p->at = 0; p->end = s->bytes / lv.width;
  return;
 }
 if (bytes < 0) {
  res = scratch + work;
  t0 = sys_profile_ticks();
  bytes = lent < work ? -1 : flat_cut(w, sector[sect].wallptr, n, lv.width == 2u, res, lent - work, scratch, work, &st);
  us = sys_profile_us(sys_profile_ticks() - t0);
  ours = 0;   /* from here ours: the bytes are a region's cut */
 }
 if (B64_TEST) {
  /* the sector's first cut or first refusal on the map (logged once) */
  uint32_t k = (uint32_t)sect * 2u + (bytes < 0);
  first = !(lv.seen[k >> 3] & (1u << (k & 7)));
  lv.seen[k >> 3] |= (uint8_t)(1u << (k & 7));
 }
 if (bytes < 0) {
  /* crossing walls (a sliding sector mid-move) or a broken loop: the
   * cooked polygons, the map file's shape (logged once a sector a map) */
  if (first)
   log_printf("flat-live: sect=%ld walls=%lu %s: the cooked polygons are drawn\n", (long)sect, (unsigned long)n,
              bytes == FLAT_CUT_CROSSING ? "walls cross" : "refused");
  if (s->sect == sect && !s->cooked && s->at + s->bytes == lv.arena_used) lv.arena_used = s->at;
  s->sect = (int16_t)sect; s->cooked = 1u;   /* decided: cooked until the points move again */
  lv.watch = -1;                             /* (polygons that do not fit) */
  return;
 }
#ifdef B64_HOST
 verify(sect, res, (uint32_t)bytes);
#endif
 if ((uint32_t)bytes > lv.arena_bytes) {
  /* drawn from the lent scratch (nothing collides before the draw is
   * done), cut again at its next draw */
  if (s->sect == sect && !s->cooked && s->at + s->bytes == lv.arena_used) lv.arena_used = s->at;
  s->sect = (int16_t)sect;
  s->cooked = 2u;
  lv.watch = -1;
  p->base = res; p->at = 0; p->end = (uint32_t)bytes / lv.width;
  if (B64_TEST) log_printf("flat-live: sect=%ld walls=%lu bytes=%ld over the arena: drawn from the cut\n", (long)sect,
                           (unsigned long)n, (long)bytes);
  return;
 }
 keep(s, sect, res, (uint32_t)bytes);
 p->base = lv.arena + s->at; p->at = 0; p->end = s->bytes / lv.width;
 if (B64_TEST && (first || us > lv.worst_us || st.forced || st.left || st.lost_holes || log_every()))
  log_printf("flat-live: sect=%ld walls=%lu %s holes=%lu polygons=%lu triangles=%lu bytes=%ld relaxed=%lu forced=%lu left=%lu lost=%lu us=%lu arena=%lu/%lu\n",
             (long)sect, (unsigned long)n, ours ? "region" : "cut", (unsigned long)st.holes, (unsigned long)st.polygons, (unsigned long)st.triangles,
             (long)bytes, (unsigned long)st.relaxed, (unsigned long)st.forced, (unsigned long)st.left,
             (unsigned long)st.lost_holes, (unsigned long)us, (unsigned long)lv.arena_used, (unsigned long)lv.arena_bytes);
 if (us > lv.worst_us) lv.worst_us = us;
}

void r_flat_polys(int32_t sect, rpolys_t *p)
{
 const b64_map_t *map = rf.map;
 p->base = map->polys; p->at = map->polyfirst[sect]; p->end = map->polyfirst[sect + 1];
 if ((world_moved[sect >> 3] >> (sect & 7)) & 1) live(sect, p);
}
