/* SPDX-License-Identifier: MIT */
/* Sector queries of the Build API (docs/specs/build-collision.md sections
 * 4.4 to 10, build-world.md Slopes): point in sector, sector search, slope
 * heights and alignment, neighbour by height, vertex drag, wall distance. */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

static int32_t inside_walk(int32_t x, int32_t y, int32_t s)
{
 const walltype *w = &wall[sector[s].wallptr], *end = w + sector[s].wallnum;
 uint32_t count = 0;
 for (; w < end; ++w) count ^= world_wall_counts(w, x, y);
 return (int32_t)count;
}

/* The grid (cache.c) when the sector can have one or its box is not built
 * yet, else the walk. */
static __attribute__((noinline)) int32_t inside_rest(int32_t x, int32_t y, int32_t s)
{
 const world_box_t *b = &world_boxes[s];
 int32_t r = -1;
 if (world_grid_may(s) || world_box_epoch != world_geom_epoch || (b->x0 > b->x1 && b->y0 == 1)) r = world_inside_cached(x, y, s);
 else if (WORLD_VERIFY) world_box_check(s);
 if (r < 0) return inside_walk(x, y, s);
 if (WORLD_VERIFY && r != inside_walk(x, y, s)) world_verify_fail(s, "inside answer");
 return r;
}

/* The box decides most calls without a stack frame. */
int32_t inside(int32_t x, int32_t y, int16_t sectnum)
{
 int32_t r;
 if (!world_sector_ok(sectnum)) return -1;
 r = world_box_inside(x, y, sectnum);
 if (r >= 0) return r;
 return inside_rest(x, y, sectnum);
}

void updatesector(int32_t x, int32_t y, int16_t *sectnum)
{
 int32_t s = *sectnum, i;
 if (s >= 0) {
  if (inside(x, y, (int16_t)s) == 1) return;
  if (s < numsectors) {
   const walltype *w = &wall[sector[s].wallptr], *end = w + sector[s].wallnum;
   for (; w < end; ++w)
    if (w->nextsector >= 0 && inside(x, y, w->nextsector) == 1) { *sectnum = w->nextsector; return; }
  }
 }
 world_boxes_current();
 for (i = numsectors - 1; i >= 0; --i)
  if (!world_box_rules_out(x, y, i) && inside(x, y, (int16_t)i) == 1) { *sectnum = (int16_t)i; return; }
 *sectnum = -1;
}

static int inside_z(int32_t x, int32_t y, int32_t z, int16_t s)
{
 int32_t cz, fz;
 if (inside(x, y, s) != 1) return 0;
 getzsofslope(s, x, y, &cz, &fz);
 return cz <= z && z <= fz;
}

void updatesectorz(int32_t x, int32_t y, int32_t z, int16_t *sectnum)
{
 int32_t s = *sectnum, i;
 if (s >= 0 && s < numsectors) {
  const walltype *w = &wall[sector[s].wallptr], *end = w + sector[s].wallnum;
  if (inside_z(x, y, z, (int16_t)s)) return;
  for (; w < end; ++w)
   if (w->nextsector >= 0 && inside_z(x, y, z, w->nextsector)) { *sectnum = w->nextsector; return; }
 }
 world_boxes_current();
 for (i = numsectors - 1; i >= 0; --i)
  if (!world_box_rules_out(x, y, i) && inside_z(x, y, z, (int16_t)i)) { *sectnum = (int16_t)i; return; }
 *sectnum = -1;
}

/* ksqrt of a sector's first wall's squared length, the last one asked
 * kept (exact: ksqrt is a function of its argument alone). A sloped
 * sector is asked at many points in a row: the renderer's two or four per
 * wall and every corner of a floor, each a table read that missed the
 * D-cache in wide views (CP03 tick 5: 1.5% of the frame in ksqrt). */
static int32_t slope_root(uint32_t n)
{
 static uint32_t in;
 static int32_t out, have;
 if (!have || n != in) { in = n; out = ksqrt(n); have = 1; }
 return out;
}

/* Height of a sloped surface: build-world.md, Slopes. */
static int32_t slope_z(const sectortype *s, int32_t heinum, int32_t z0, int32_t x, int32_t y)
{
 const walltype *w = &wall[s->wallptr], *p2 = &wall[w->point2];
 int32_t dx = w_sub(p2->x, w->x), dy = w_sub(p2->y, w->y);
 int32_t length = w_shl(slope_root(w_hyp2(dx, dy)), 5), j;
 if (length == 0) return z0;
 j = dmulscale3(dx, w_sub(y, w->y), w_neg(dy), w_sub(x, w->x));
 return w_add(z0, w_scale(heinum, j, length));
}

int32_t getceilzofslope(int16_t sectnum, int32_t x, int32_t y)
{
 const sectortype *s;
 if (!world_sector_ok(sectnum)) { build_domain_fault("getceilzofslope"); return 0; }
 s = &sector[sectnum];
 if (!(s->ceilingstat & CSTAT_SECTOR_SLOPE)) return s->ceilingz;
 return slope_z(s, s->ceilingheinum, s->ceilingz, x, y);
}

int32_t getflorzofslope(int16_t sectnum, int32_t x, int32_t y)
{
 const sectortype *s;
 if (!world_sector_ok(sectnum)) { build_domain_fault("getflorzofslope"); return 0; }
 s = &sector[sectnum];
 if (!(s->floorstat & CSTAT_SECTOR_SLOPE)) return s->floorz;
 return slope_z(s, s->floorheinum, s->floorz, x, y);
}

void getzsofslope(int16_t sectnum, int32_t x, int32_t y, int32_t *ceilz, int32_t *florz)
{
 const sectortype *s;
 const walltype *w, *p2;
 int32_t dx, dy, length, j;
 if (!world_sector_ok(sectnum)) { build_domain_fault("getzsofslope"); *ceilz = *florz = 0; return; }
 s = &sector[sectnum];
 *ceilz = s->ceilingz; *florz = s->floorz;
 if (!((s->ceilingstat | s->floorstat) & CSTAT_SECTOR_SLOPE)) return;
 w = &wall[s->wallptr]; p2 = &wall[w->point2];
 dx = w_sub(p2->x, w->x); dy = w_sub(p2->y, w->y);
 length = w_shl(slope_root(w_hyp2(dx, dy)), 5);
 if (length == 0) return;
 j = dmulscale3(dx, w_sub(y, w->y), w_neg(dy), w_sub(x, w->x));
 if (s->ceilingstat & CSTAT_SECTOR_SLOPE) *ceilz = w_add(*ceilz, w_scale(s->ceilingheinum, j, length));
 if (s->floorstat & CSTAT_SECTOR_SLOPE) *florz = w_add(*florz, w_scale(s->floorheinum, j, length));
}

static void align_slope(int16_t sectnum, int32_t x, int32_t y, int32_t z, int floor)
{
 sectortype *s;
 const walltype *w, *p2;
 int32_t dx, dy, i;
 int16_t heinum;
 if (!world_sector_ok(sectnum)) { build_domain_fault(floor ? "alignflorslope" : "alignceilslope"); return; }
 s = &sector[sectnum]; w = &wall[s->wallptr]; p2 = &wall[w->point2];
 dx = w_sub(p2->x, w->x); dy = w_sub(p2->y, w->y);
 i = w_sub(w_mul(w_sub(y, w->y), dx), w_mul(w_sub(x, w->x), dy));
 if (i == 0) return;
 heinum = (int16_t)(uint16_t)scale(w_shl(w_sub(z, floor ? s->floorz : s->ceilingz), 8), ksqrt(w_hyp2(dx, dy)), i);
 if (floor) {
  s->floorheinum = heinum;
  s->floorstat = heinum ? (uint16_t)(s->floorstat | CSTAT_SECTOR_SLOPE) : (uint16_t)(s->floorstat & ~CSTAT_SECTOR_SLOPE);
 } else {
  s->ceilingheinum = heinum;
  s->ceilingstat = heinum ? (uint16_t)(s->ceilingstat | CSTAT_SECTOR_SLOPE) : (uint16_t)(s->ceilingstat & ~CSTAT_SECTOR_SLOPE);
 }
}

void alignceilslope(int16_t sectnum, int32_t x, int32_t y, int32_t z) { align_slope(sectnum, x, y, z, 0); }
void alignflorslope(int16_t sectnum, int32_t x, int32_t y, int32_t z) { align_slope(sectnum, x, y, z, 1); }

int32_t nextsectorneighborz(int16_t sectnum, int32_t refz, int16_t topbottom, int16_t direction)
{
 const walltype *w, *end;
 int32_t best = direction == 1 ? INT32_MAX : INT32_MIN, found = -1;
 if (!world_sector_ok(sectnum)) { build_domain_fault("nextsectorneighborz"); return -1; }
 w = &wall[sector[sectnum].wallptr]; end = w + sector[sectnum].wallnum;
 for (; w < end; ++w) {
  int32_t z;
  if (w->nextsector < 0) continue;
  z = topbottom == 1 ? sector[w->nextsector].floorz : sector[w->nextsector].ceilingz;
  if (direction == 1) { if (z > refz && z < best) { best = z; found = w->nextsector; } }
  else if (z < refz && z > best) { best = z; found = w->nextsector; }
 }
 return found;
}

void dragpoint(int16_t wallnum, int32_t x, int32_t y, uint8_t flags)
{
 int32_t w = wallnum, steps = BUILD_MAXINDEX;
 (void)flags;
 if (wallnum < 0 || wallnum >= numwalls) { build_domain_fault("dragpoint"); return; }
 wall[w].x = x; wall[w].y = y;
 build_wall_moved((int16_t)w);
 /* Around the vertex through nextwall links (build-collision.md section
  * 10): forward until the walk ends or closes, then backward. A wall is
  * "in the set" when it is the start or was reached before; with one
  * vertex the walk can only close on the start. One safety limit of
  * 16384 steps covers both walks. */
 for (; steps > 0; --steps) {
  if (wall[w].nextwall < 0) break;
  w = wall[wall[w].nextwall].point2;
  if (w == wallnum) return;
  wall[w].x = x; wall[w].y = y;
  build_wall_moved((int16_t)w);
 }
 w = wallnum;
 for (; steps > 0; --steps) {
  int32_t prev = lastwall((int16_t)w);
  if (wall[prev].nextwall < 0) break;
  w = wall[prev].nextwall;
  if (w == wallnum) return;
  wall[w].x = x; wall[w].y = y;
  build_wall_moved((int16_t)w);
 }
}

int32_t getwalldistpoint(vec2_t in, int32_t wallnum, vec2_t *out)
{
 const walltype *w, *p2;
 int64_t dx, dy, i;
 vec2_t c;
 if (!world_wall_ok(wallnum)) { build_domain_fault("getwalldist"); if (out) *out = in; return INT32_MAX; }
 w = &wall[wallnum]; p2 = &wall[w->point2];
 dx = (int64_t)p2->x - w->x; dy = (int64_t)p2->y - w->y;
 i = dx * ((int64_t)in.x - w->x) + dy * ((int64_t)in.y - w->y);
 c = w->xy;
 if (i > 0) {
  int64_t j = dx * dx + dy * dy;
  if (i >= j) c = p2->xy;
  else {
   int64_t k = ((i << 15) / j) << 15;
   c.x = w_add(w->x, (int32_t)((dx * k) >> 30));
   c.y = w_add(w->y, (int32_t)((dy * k) >> 30));
  }
 }
 if (out) *out = c;
 return w_add(w_abs(w_sub(c.x, in.x)), w_abs(w_sub(c.y, in.y)));
}

int32_t getwalldist(vec2_t in, int32_t wallnum) { return getwalldistpoint(in, wallnum, NULL); }

int32_t getsectordist(vec2_t in, int32_t sectnum, vec2_t *out)
{
 int32_t w, end, best = INT32_MAX;
 vec2_t nearest = in;
 if (!world_sector_ok(sectnum)) { build_domain_fault("getsectordist"); if (out) *out = in; return INT32_MAX; }
 if (inside(in.x, in.y, (int16_t)sectnum) == 1) { if (out) *out = in; return 0; }
 w = sector[sectnum].wallptr; end = w + sector[sectnum].wallnum;
 for (; w < end; ++w) {
  vec2_t c;
  int32_t d = getwalldistpoint(in, w, &c);
  if (d < best) { best = d; nearest = c; }
 }
 if (out) *out = nearest;
 return best;
}
