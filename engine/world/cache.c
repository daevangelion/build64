/* SPDX-License-Identifier: MIT */
/* Geometry caches of the sector queries. Every answer they give is the
 * answer of the plain walk over the live walls: they only let a query skip
 * walls that cannot change its result.
 *
 * Rule: wall points (x, y) and the topology (wallptr, wallnum, point2)
 * change only in build_bind_world, dragpoint, or in a write that the writer
 * follows with build_walls_moved before the next engine call. An entry is
 * built from the live walls the first time it is used after the last such
 * change (world_geom_epoch). Host builds rebuild every entry they use from
 * the live walls and stop on a difference (WORLD_VERIFY).
 *
 * Per sector, its box: the extent of its points in units of 16, rounded
 * outward. With no subtraction able to wrap (the point within 2^30 of the
 * origin, every wall point within 2^19), inside() is 0 below or at the
 * box's bottom, above its top and left of it: no wall has end points on
 * both sides of the point's y, or every such wall has both end points right
 * of it. Right of the box it is 0 when the sector's loops are closed in
 * index order: then every wall with end points on both sides counts and
 * a closed loop has an even number of them.
 *
 * Per sector of WORLD_BAND_MIN to WORLD_BAND_WALLS walls, while one of
 * WORLD_BAND_SLOTS slots holds it, a grid: the x and the y range of its
 * points each cut into up to 32 bands, and four wall sets per band (bit i:
 * wall wallptr + i): the walls whose lower y is in that band or below,
 * whose upper y is in it or above, and the same for x. The walls whose x
 * and y ranges can meet a box are the intersection of four sets, one from
 * each table, found in constant time and visited in index order. The box
 * tests of getzrange and clipmove reject every other wall; inside() counts
 * only walls whose y range holds the point's y and that reach left of it;
 * a crossing of cansee or hitscan lies on the wall and on the line or ray,
 * whenever their products cannot wrap.
 *
 * Per band cell of a grid of at most CELL_BANDS bands (one x band by one
 * y band), inside() of its points once one of them was asked, when no
 * wall's x and y ranges both meet the cell's bands and the loops are
 * closed: then for every point of the cell each wall has both end points
 * on one side of its y, or both on one side of its x, so it counts exactly
 * when its y range holds the y and it lies left of the point (no product
 * is formed), which is the crossing parity of the leftward ray; for closed
 * loops that parity changes only where a wall is crossed, and the cell, a
 * rectangle, meets no wall. */
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

enum {
 BOX_SHIFT = 4, BOX_LIMIT = (1 << 19) - 32,   /* every point within 2^19 - 32 fits an int16 box */
 GRID_WORDS = 192, GRID_MOST = 32,            /* words of wall sets per slot; most bands per axis */
 CELL_BANDS = 16                              /* most bands per axis of a grid with cells: 65 to 256 walls */
};
typedef struct {
 int32_t x0, y0, x1, y1;    /* exact extent of the sector's points */
 uint32_t xrecip, yrecip;   /* band of v: (v - v0) * recip >> 20 */
 int32_t bands;             /* per axis: min(GRID_MOST, GRID_WORDS / (4 * words)) */
 int32_t words;             /* 32-bit words per set; 0: the sector has no grid this epoch */
 uint32_t bits[GRID_WORDS]; /* tables lower y, upper y, lower x, upper x: set k of table t at (t * bands + k) * words */
 uint8_t cells[CELL_BANDS * CELL_BANDS / 4]; /* 2 bits per cell, cell by * bands + bx: 0 not asked, 1 walls may meet it, 2 + inside() */
} world_grid_t;

uint32_t world_geom_epoch = 1;
#if WORLD_VERIFY
uint32_t world_cell_answers;
#endif
uint32_t world_box_epoch;            /* epoch at which every box was last marked not built */
world_box_t *world_boxes;            /* [numsectors] */
static world_grid_t *slots;          /* [WORLD_BAND_SLOTS] */
/* The slots' sectors (-1: free), world_geom_epoch when built and lookup
 * clock when last used, apart from the grids: a lookup reads one line. */
static int16_t slot_sect[WORLD_BAND_SLOTS];
static uint32_t slot_epoch[WORLD_BAND_SLOTS], slot_used[WORLD_BAND_SLOTS];
static uint32_t slot_clock;
static int32_t slot_hint;
/* Sectors build_wall_moved has named since the map load: they get no grid
 * (a moving sector's grid would be rebuilt between almost every two uses;
 * E1M1 spent 4% of its tick doing so). */
uint8_t *world_moved;                /* bitmap [numsectors] */
/* The last two sectors build_wall_moved found: a moving sector's walls
 * come in runs. */
static int16_t moved_sect[2];

/* Index of the lowest set bit of a power of two (de Bruijn). */
const uint8_t world_bit_index[32] = {
 0, 1, 28, 2, 29, 14, 24, 3, 30, 22, 20, 15, 25, 17, 4, 8,
 31, 27, 13, 23, 21, 19, 16, 7, 26, 12, 18, 6, 11, 5, 10, 9
};

uint32_t world_cache_bytes(int32_t numsectors_)
{
 uint32_t n = (uint32_t)numsectors_;
 return (uint32_t)(sizeof(world_grid_t) * WORLD_BAND_SLOTS) + 8u * n + bitmap_size(n);
}

void world_cache_bind(void *memory)
{
 uint8_t *at = memory;
 int32_t i;
 slots = (world_grid_t *)(void *)at; at += sizeof(world_grid_t) * WORLD_BAND_SLOTS;
 world_boxes = (world_box_t *)(void *)at; at += 8u * (uint32_t)numsectors;
 world_moved = at;
 for (i = 0; i < WORLD_BAND_SLOTS; ++i) slot_sect[i] = -1;
 slot_hint = 0; moved_sect[0] = moved_sect[1] = -1;
 build_walls_moved();
}

void build_walls_moved(void)
{
 if (++world_geom_epoch == 0) {
  int32_t i;
  world_geom_epoch = 1; world_box_epoch = 0;
  for (i = 0; i < WORLD_BAND_SLOTS; ++i) slot_sect[i] = -1;
 }
}

/* A moved point (x, y) of wall w belongs to w and to the wall whose point2
 * is w, both in w's sector: only that sector's box and grid go. */
void build_wall_moved(int16_t wallnum)
{
 int32_t s = -1, i;
 for (i = 0; i < 2 && s < 0; ++i) {
  int32_t m = moved_sect[i];
  if (m >= 0 && m < numsectors && wallnum >= sector[m].wallptr && wallnum < sector[m].wallptr + sector[m].wallnum) s = m;
 }
 if (s < 0) {
  if ((s = sectorofwall(wallnum)) < 0) { build_walls_moved(); return; }
  moved_sect[1] = moved_sect[0]; moved_sect[0] = (int16_t)s;
 }
 if (world_box_epoch == world_geom_epoch) { world_boxes[s].x0 = 1; world_boxes[s].x1 = 0; world_boxes[s].y0 = 1; }
 if (!(world_moved[s >> 3] & (1u << (s & 7)))) {
  world_moved[s >> 3] |= (uint8_t)(1u << (s & 7));
  for (i = 0; i < WORLD_BAND_SLOTS; ++i) if (slot_sect[i] == s) slot_sect[i] = -1;
 }
}

static void verify_fail(int32_t s, const char *what)
{
 sys_error("world: sector %ld %s differs from its walls: a wall write without build_walls_moved", (long)s, what);
}

void world_verify_fail(int32_t s, const char *what) { verify_fail(s, what); }

/* The sector's walls, when its wall range lies inside the table. */
static int sector_walls(int32_t s, const walltype **first, int32_t *count)
{
 int32_t a = sector[s].wallptr, n = sector[s].wallnum;
 if (a < 0 || n <= 0 || a + n > numwalls) return 0;
 *first = &wall[a]; *count = n;
 return 1;
}

/* Sector s's box as world_box_t encodes it. */
static __attribute__((noinline)) void box_build(int32_t s, world_box_t *box)
{
 const walltype *w;
 int32_t a, n, i, start, closed = 1, xmin = INT32_MAX, xmax = INT32_MIN, ymin = INT32_MAX, ymax = INT32_MIN, x1;
 box->x0 = 1; box->x1 = 0; box->y0 = box->y1 = 0;
 if (!sector_walls(s, &w, &n)) return;
 a = sector[s].wallptr; start = a;
 for (i = 0; i < n; ++i, ++w) {
  int32_t p = w->point2;
  if (p < a || p >= a + n) return;
  if (p != a + i + 1) { if (p != start) closed = 0; start = a + i + 1; }
  if (w->x < xmin) xmin = w->x;
  if (w->x > xmax) xmax = w->x;
  if (w->y < ymin) ymin = w->y;
  if (w->y > ymax) ymax = w->y;
 }
 if (xmin < -BOX_LIMIT || ymin < -BOX_LIMIT || xmax > BOX_LIMIT || ymax > BOX_LIMIT) return;
 /* Odd x1 for closed loops, even otherwise: at most 32767 (BOX_LIMIT). */
 x1 = (xmax + (1 << BOX_SHIFT) - 1) >> BOX_SHIFT;
 x1 = closed ? x1 | 1 : (x1 + 1) & ~1;
 box->x0 = (int16_t)(xmin >> BOX_SHIFT); box->y0 = (int16_t)(ymin >> BOX_SHIFT);
 box->x1 = (int16_t)x1;
 box->y1 = (int16_t)((ymax + (1 << BOX_SHIFT) - 1) >> BOX_SHIFT);
}

void world_boxes_current(void)
{
 if (world_box_epoch != world_geom_epoch) {
  int32_t i;
  for (i = 0; i < numsectors; ++i) { world_boxes[i].x0 = 1; world_boxes[i].x1 = 0; world_boxes[i].y0 = 1; }
  world_box_epoch = world_geom_epoch;
 }
}

static const world_box_t *box_of(int32_t s)
{
 world_box_t *box = &world_boxes[s];
 world_boxes_current();
 if (box->x0 > box->x1 && box->y0 == 1) box_build(s, box);
#if WORLD_VERIFY
 else world_box_check(s);
#endif
 return box;
}

void world_box_check(int32_t s)
{
 world_box_t live;
 box_build(s, &live);
 if (memcmp(&live, &world_boxes[s], sizeof live)) verify_fail(s, "box");
}

/* Band of v in [v0, v0 + range]: monotonic, and below bands at the top
 * since recip is floor(bands * 2^20 / (range + 1)); the product stays below
 * bands * 2^20. */
static inline int32_t band(int32_t v, int32_t v0, uint32_t recip) { return (int32_t)(((uint32_t)(v - v0) * recip) >> 20); }
static inline uint32_t *grid_set(world_grid_t *g, int32_t table, int32_t k) { return &g->bits[(table * g->bands + k) * g->words]; }
static inline const uint32_t *grid_get(const world_grid_t *g, int32_t table, int32_t k) { return &g->bits[(table * g->bands + k) * g->words]; }

static __attribute__((noinline)) void grid_build(int32_t s, world_grid_t *g)
{
 const walltype *w, *first;
 int32_t n, i, k, t, a = sector[s].wallptr;
 g->words = g->bands = 0; g->x0 = g->y0 = g->x1 = g->y1 = 0; g->xrecip = g->yrecip = 0;
 if (!sector_walls(s, &first, &n) || n < WORLD_BAND_MIN || n > WORLD_BAND_WALLS) return;
 g->x0 = g->y0 = INT32_MAX; g->x1 = g->y1 = INT32_MIN;
 for (i = 0, w = first; i < n; ++i, ++w) {
  int32_t p = w->point2;
  if (p < a || p >= a + n || w->x < -BOX_LIMIT || w->x > BOX_LIMIT || w->y < -BOX_LIMIT || w->y > BOX_LIMIT) {
   g->x0 = g->y0 = g->x1 = g->y1 = 0;
   return;
  }
  if (w->x < g->x0) g->x0 = w->x;
  if (w->x > g->x1) g->x1 = w->x;
  if (w->y < g->y0) g->y0 = w->y;
  if (w->y > g->y1) g->y1 = w->y;
 }
 g->words = (n + 31) >> 5;
 g->bands = GRID_WORDS / (4 * g->words) < GRID_MOST ? GRID_WORDS / (4 * g->words) : GRID_MOST;
 g->xrecip = ((uint32_t)g->bands << 20) / (uint32_t)(g->x1 - g->x0 + 1);
 g->yrecip = ((uint32_t)g->bands << 20) / (uint32_t)(g->y1 - g->y0 + 1);
 memset(g->bits, 0, sizeof(uint32_t) * (size_t)(4 * g->bands * g->words));
 if (g->bands <= CELL_BANDS) memset(g->cells, 0, (size_t)((g->bands * g->bands + 3) >> 2));
 for (i = 0, w = first; i < n; ++i, ++w) {
  const walltype *p2 = &wall[w->point2];
  int32_t end[4];
  end[0] = w->y < p2->y ? w->y : p2->y; end[1] = w->y < p2->y ? p2->y : w->y;
  end[2] = w->x < p2->x ? w->x : p2->x; end[3] = w->x < p2->x ? p2->x : w->x;
  for (t = 0; t < 4; ++t)
   grid_set(g, t, band(end[t], t < 2 ? g->y0 : g->x0, t < 2 ? g->yrecip : g->xrecip))[i >> 5] |= 1u << (i & 31);
 }
 /* Lower ends: in this band or below; upper ends: in this band or above. */
 for (t = 0; t < 4; ++t) {
  uint32_t *b = grid_set(g, t, 0);
  int32_t span = g->bands * g->words;
  if (!(t & 1)) for (k = g->words; k < span; ++k) b[k] |= b[k - g->words];
  else for (k = span - g->words - 1; k >= 0; --k) b[k] |= b[k + g->words];
 }
}

/* The grid of sector s, or NULL when it has none. */
static __attribute__((noinline)) world_grid_t *grid_of(int32_t s)
{
 world_grid_t *g;
 int32_t i = slot_hint, victim = 0;
 uint32_t oldest = UINT32_MAX;
 if (!world_grid_may(s)) return NULL;
 if (slot_sect[i] != s || slot_epoch[i] != world_geom_epoch)
  for (i = 0; i < WORLD_BAND_SLOTS; ++i) if (slot_sect[i] == s && slot_epoch[i] == world_geom_epoch) break;
 if (i == WORLD_BAND_SLOTS) {
  for (i = 0; i < WORLD_BAND_SLOTS; ++i) {
   if (slot_sect[i] < 0 || slot_epoch[i] != world_geom_epoch) { victim = i; break; }
   if (slot_used[i] < oldest) { oldest = slot_used[i]; victim = i; }
  }
  g = &slots[victim];
  grid_build(s, g);
  slot_epoch[victim] = world_geom_epoch;
  slot_sect[victim] = (int16_t)s;
  i = victim;
 }
#if WORLD_VERIFY
 else {
  static world_grid_t live;
  grid_build(s, &live);
  g = &slots[i];
  if (live.words != g->words || (live.words && (live.x0 != g->x0 || live.y0 != g->y0 || live.x1 != g->x1 || live.y1 != g->y1 ||
      live.xrecip != g->xrecip || live.yrecip != g->yrecip || live.bands != g->bands ||
      memcmp(live.bits, g->bits, sizeof(uint32_t) * (size_t)(4 * g->bands * g->words)))))
   verify_fail(s, "grid");
 }
#endif
 slot_hint = i;
 slot_used[i] = ++slot_clock;
 g = &slots[i];
 return g->words ? g : NULL;
}

/* 1 when no wall's x and y ranges both meet band cell (bx, by). */
static int cell_clear(const world_grid_t *g, int32_t bx, int32_t by)
{
 const uint32_t *a = grid_get(g, 0, by), *b = grid_get(g, 1, by), *c = grid_get(g, 2, bx), *d = grid_get(g, 3, bx);
 int32_t k;
 for (k = 0; k < g->words; ++k) if (a[k] & b[k] & c[k] & d[k]) return 0;
 return 1;
}

int32_t world_inside_cached(int32_t x, int32_t y, int32_t s)
{
 const world_box_t *box;
 world_grid_t *g;
 const walltype *base;
 const uint32_t *lower, *upper, *left;
 int32_t k, bx, by, cell = -1;
 uint32_t count = 0, state;
 int closed;
 if ((uint32_t)w_add(x, 1 << 30) >= 1u << 31 || (uint32_t)w_add(y, 1 << 30) >= 1u << 31) return -1;
 box = box_of(s);
 if (box->x0 > box->x1) return -1;
 closed = box->x1 & 1;
 if (y <= box->y0 * (1 << BOX_SHIFT) || y > box->y1 * (1 << BOX_SHIFT) || x < box->x0 * (1 << BOX_SHIFT)) return 0;
 if (closed && x > box->x1 * (1 << BOX_SHIFT)) return 0;
 if (!(g = grid_of(s))) return -1;
 if (y <= g->y0 || y > g->y1 || x <= g->x0) return 0;
 by = band(y, g->y0, g->yrecip);
 bx = x > g->x1 ? g->bands - 1 : band(x, g->x0, g->xrecip);
 if (closed && x <= g->x1 && g->bands <= CELL_BANDS) {
  cell = by * g->bands + bx;
  state = (g->cells[cell >> 2] >> ((cell & 3) << 1)) & 3u;
  if (state >= 2) {
#if WORLD_VERIFY
   if (!cell_clear(g, bx, by)) verify_fail(s, "inside cell");
   ++world_cell_answers;
#endif
   return (int32_t)(state - 2);
  }
  if (state || !cell_clear(g, bx, by)) {
   g->cells[cell >> 2] |= (uint8_t)(1u << ((cell & 3) << 1));
   cell = -1;
  }
 }
 /* Walls whose y range holds y and whose lower x is below x. */
 lower = grid_get(g, 0, by);
 upper = grid_get(g, 1, by);
 left = grid_get(g, 2, bx);
 base = &wall[sector[s].wallptr];
 for (k = 0; k < g->words; ++k, base += 32) {
  uint32_t m = lower[k] & upper[k] & left[k];
  while (m) {
   uint32_t low = m & (0u - m);
   m ^= low;
   count ^= world_wall_counts(base + world_low_bit(low), x, y);
  }
 }
 if (cell >= 0) g->cells[cell >> 2] |= (uint8_t)((2u + count) << ((cell & 3) << 1));
 return (int32_t)count;
}

__attribute__((noinline)) int32_t world_grid_walls(int32_t s, int32_t xlo, int32_t xhi, int32_t ylo, int32_t yhi, uint32_t out[WORLD_BAND_WORDS])
{
 const world_grid_t *g;
 const uint32_t *a, *b, *c, *d;
 int32_t k;
 if (xlo > xhi || ylo > yhi || !(g = grid_of(s))) return -1;
 if (xhi < g->x0 || xlo > g->x1 || yhi < g->y0 || ylo > g->y1) {
  for (k = 0; k < g->words; ++k) out[k] = 0;
  return g->words;
 }
 if (xlo < g->x0) xlo = g->x0;
 if (xhi > g->x1) xhi = g->x1;
 if (ylo < g->y0) ylo = g->y0;
 if (yhi > g->y1) yhi = g->y1;
 a = grid_get(g, 0, band(yhi, g->y0, g->yrecip)); b = grid_get(g, 1, band(ylo, g->y0, g->yrecip));
 c = grid_get(g, 2, band(xhi, g->x0, g->xrecip)); d = grid_get(g, 3, band(xlo, g->x0, g->xrecip));
 for (k = 0; k < g->words; ++k) out[k] = a[k] & b[k] & c[k] & d[k];
#if WORLD_VERIFY
 {
  const walltype *w = &wall[sector[s].wallptr];
  int32_t i;
  for (i = 0; i < sector[s].wallnum; ++i, ++w) {
   const walltype *p2 = &wall[w->point2];
   if (!(out[i >> 5] & (1u << (i & 31))) && !((w->x < xlo && p2->x < xlo) || (w->x > xhi && p2->x > xhi) ||
       (w->y < ylo && p2->y < ylo) || (w->y > yhi && p2->y > yhi))) verify_fail(s, "grid selection");
  }
 }
#endif
 return g->words;
}

static inline int32_t magnitude(int32_t v) { return v < 0 ? -v : v; }
/* Within 2^20 of the origin. */
static inline int near_origin(int32_t v) { return (uint32_t)(v + (1 << 20)) < 1u << 21; }

/* 1 when no product of the crossing tests of a line or ray from (x, y)
 * whose direction's components are at most `reach` in magnitude can reach
 * 2^30 against the walls of grid g: with E the grid's larger extent and D
 * the largest distance of its corners from (x, y) on either axis, the
 * products are bounded by reach * E, reach * D and D * E, and a difference
 * of two stays below 2^31. */
static inline int grid_exact(const world_grid_t *g, int32_t x, int32_t y, uint32_t reach)
{
 uint32_t e = (uint32_t)(g->x1 - g->x0 > g->y1 - g->y0 ? g->x1 - g->x0 : g->y1 - g->y0), d = 0, v;
 if ((v = (uint32_t)magnitude(g->x0 - x)) > d) d = v;
 if ((v = (uint32_t)magnitude(g->x1 - x)) > d) d = v;
 if ((v = (uint32_t)magnitude(g->y0 - y)) > d) d = v;
 if ((v = (uint32_t)magnitude(g->y1 - y)) > d) d = v;
 if ((reach | e | d) >= 1u << 16) return 0;
 return reach * e < 1u << 30 && reach * d < 1u << 30 && d * e < 1u << 30;
}

int32_t world_grid_line(int32_t s, int32_t x, int32_t y, int32_t dx, int32_t dy, int ray, uint32_t out[WORLD_BAND_WORDS])
{
 const world_grid_t *g;
 int32_t xlo, xhi, ylo, yhi, k;
 if (!near_origin(x) || !near_origin(y) || dx == INT32_MIN || dy == INT32_MIN || !(g = grid_of(s)) ||
     !grid_exact(g, x, y, (uint32_t)(magnitude(dx) > magnitude(dy) ? magnitude(dx) : magnitude(dy)))) return -1;
 /* A crossing is on the segment, a hit at or beyond the ray's start in
  * its direction on each axis (|dx|, |dy| < 2^16 here: no sum wraps). */
 xlo = dx < 0 ? (ray ? g->x0 : x + dx) : x; xhi = dx > 0 ? (ray ? g->x1 : x + dx) : x;
 ylo = dy < 0 ? (ray ? g->y0 : y + dy) : y; yhi = dy > 0 ? (ray ? g->y1 : y + dy) : y;
 if (xlo > xhi || ylo > yhi) {
  for (k = 0; k < g->words; ++k) out[k] = 0;
  return g->words;
 }
 return world_grid_walls(s, xlo, xhi, ylo, yhi, out);
}
