/* SPDX-License-Identifier: MIT */
/* clipmove and pushmove (docs/specs/build-collision-clipmove.md). */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

int32_t clipmoveboxtracenum = 3;

/* A clip line: a directed segment, and the object code it reports kept in
 * a parallel array (codes are 32768..65535). 18 bytes per line. The 3D
 * Realms variant keeps CLIPLINE_LIMIT_3DR lines (sw-sim.md 3.4 c). */
typedef struct { int32_t x1, y1, x2, y2; } clipline_t;
enum { CLIPLINE_LIMIT = 4096, CLIPLINE_LIMIT_3DR = 1024, CLIPLINE_MINIMUM = 768, CLIPLINE_BYTES = 18 };
static clipline_t *lines;
static uint16_t *line_objects;
static uint32_t scratch_bytes;
static int32_t line_capacity, line_peak;
static uint32_t line_overflows;

typedef struct {
 int32_t count;             /* lines held */
 int32_t wanted;            /* lines the move asked for, up to the specified limit */
 int32_t x, y, z;           /* position at entry */
 int32_t walldist, ceildist, flordist;
 int32_t pathx, pathy;      /* the whole-unit move */
 int32_t cx, cy, rad;       /* centre of the path and its radius */
 int32_t xmin, xmax, ymin, ymax;
} collect_t;

void build_bind_clipscratch(void *memory, uint32_t bytes)
{
 uint32_t count = bytes / CLIPLINE_BYTES;
 if (!memory || ((uintptr_t)memory & 3u) || count < CLIPLINE_MINIMUM)
  sys_error("world: clip scratch needs %d lines (%d bytes), 4-byte aligned", CLIPLINE_MINIMUM, CLIPLINE_MINIMUM * CLIPLINE_BYTES);
 if (count > CLIPLINE_LIMIT) count = CLIPLINE_LIMIT;
 lines = memory;
 line_objects = (uint16_t *)(void *)(lines + count);
 line_capacity = (int32_t)count;
 scratch_bytes = count * CLIPLINE_BYTES;
}

void *world_clip_scratch(uint32_t *bytes)
{
 *bytes = lines ? scratch_bytes : 0u;
 return lines;
}

uint32_t build_clipline_peak(void) { return (uint32_t)line_peak; }
uint32_t build_clipline_overflows(void) { return line_overflows; }

/* A full list ignores further lines, as the specified limit of 4096 does;
 * a bound list shorter than that limit is counted when it does so. */
static void add_line(collect_t *c, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t object)
{
 clipline_t *l;
 if (c->wanted >= ((world_3dr & WORLD_3DR_CLIPLINES) ? CLIPLINE_LIMIT_3DR : CLIPLINE_LIMIT)) return;
 ++c->wanted;
 if (c->count >= line_capacity) return;
 line_objects[c->count] = (uint16_t)object;
 l = &lines[c->count++];
 l->x1 = x1; l->y1 = y1; l->x2 = x2; l->y2 = y2;
}

/* "in front" products of build-collision.md 2.4. */
static inline int behind(int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t px, int32_t py)
{ return w_mul(w_sub(x1, px), w_sub(y2, py)) < w_mul(w_sub(x2, px), w_sub(y1, py)); }

static void collect_wall(collect_t *c, world_sectlist_t *list, int32_t s, const walltype *w, uint32_t wallmask)
{
 const walltype *p2 = &wall[w->point2];
 int32_t x1 = w->x, y1 = w->y, x2 = p2->x, y2 = p2->y, dx, dy, a, b, ba, bb, ox, oy, object;
 if ((x1 < c->xmin && x2 < c->xmin) || (x1 > c->xmax && x2 > c->xmax)) return;
 if ((y1 < c->ymin && y2 < c->ymin) || (y1 > c->ymax && y2 > c->ymax)) return;
 dx = w_sub(x2, x1); dy = w_sub(y2, y1);
 if (w_mul(dx, w_sub(c->y, y1)) < w_mul(w_sub(c->x, x1), dy)) return;
 a = w_mul(dx, w_sub(dx > 0 ? c->ymin : c->ymax, y1));
 b = w_mul(dy, w_sub(dy > 0 ? c->xmax : c->xmin, x1));
 if (a >= b) return;
 if (w->nextsector >= 0 && !(w->cstat & wallmask)) {
  int32_t tx = c->x, ty = c->y, tz, q[2];
  (void)world_rintersect(c->x, c->y, 0, c->pathx, c->pathy, 0, x1, y1, x2, y2, &tx, &ty, &tz, q);
  if (!world_curb(s, w->nextsector, tx, ty, c->z, c->flordist, c->ceildist)) {
   world_sectlist_add(list, w->nextsector);
   return;
  }
 }
 object = 32768 + (int32_t)(w - wall);
 ba = c->pathx < 0 ? w_neg(c->walldist) : c->walldist;
 bb = c->pathy < 0 ? w_neg(c->walldist) : c->walldist;
 add_line(c, w_sub(x1, ba), w_sub(y1, ba), w_sub(x1, ba), w_add(y1, ba), object);
 add_line(c, w_sub(x2, ba), w_sub(y2, ba), w_sub(x2, ba), w_add(y2, ba), object);
 add_line(c, w_add(x1, bb), w_sub(y1, bb), w_sub(x1, bb), w_sub(y1, bb), object);
 add_line(c, w_add(x2, bb), w_sub(y2, bb), w_sub(x2, bb), w_sub(y2, bb), object);
 ox = dy > 0 ? w_neg(c->walldist) : c->walldist;
 oy = dx < 0 ? w_neg(c->walldist) : c->walldist;
 add_line(c, w_add(x1, ox), w_add(y1, oy), w_add(x2, ox), w_add(y2, oy), object);
}

static void collect_sprite(collect_t *c, int32_t i)
{
 const spritetype *p = &sprite[i];
 int32_t object = 49152 + i, ztop, zbot, vx, vy;
 switch (p->cstat & CSTAT_SPRITE_ALIGNMENT) {
 case CSTAT_SPRITE_ALIGNMENT_FACING: {
  int32_t reach, ba, bb;
  if (p->x < c->xmin || p->x > c->xmax || p->y < c->ymin || p->y > c->ymax) return;
  world_sprite_zrange(p, &ztop, &zbot);
  if (!(w_sub(ztop, c->flordist) < c->z && c->z < w_add(zbot, c->ceildist))) return;
  reach = w_add(w_shl(p->clipdist, 2), c->walldist);
  ba = c->pathx < 0 ? w_neg(reach) : reach;
  bb = c->pathy < 0 ? w_neg(reach) : reach;
  add_line(c, w_sub(p->x, ba), w_sub(p->y, ba), w_sub(p->x, ba), w_add(p->y, ba), object);
  add_line(c, w_add(p->x, bb), w_sub(p->y, bb), w_sub(p->x, bb), w_sub(p->y, bb), object);
  return;
 }
 case CSTAT_SPRITE_ALIGNMENT_WALL: {
  vec2_t e1, e2;
  world_sprite_zrange(p, &ztop, &zbot);
  if (!(w_sub(ztop, c->flordist) < c->z && c->z < w_add(zbot, c->ceildist))) return;
  world_wallsprite_ends(p, &e1, &e2);
  if (!clipinsideboxline(c->cx, c->cy, e1.x, e1.y, e2.x, e2.y, c->rad)) return;
  vx = mulscale14(sintable[(p->ang + 768) & 2047], c->walldist);
  vy = mulscale14(sintable[(p->ang + 256) & 2047], c->walldist);
  if (!behind(e1.x, e1.y, e2.x, e2.y, c->x, c->y))
   add_line(c, w_add(e1.x, vx), w_add(e1.y, vy), w_add(e2.x, vy), w_sub(e2.y, vx), object);
  else if (p->cstat & CSTAT_SPRITE_ONE_SIDED) return;
  else add_line(c, w_sub(e2.x, vx), w_sub(e2.y, vy), w_sub(e1.x, vy), w_add(e1.y, vx), object);
  if (w_add(w_mul(w_sub(e2.x, e1.x), w_sub(c->x, e1.x)), w_mul(w_sub(e2.y, e1.y), w_sub(c->y, e1.y))) < 0)
   add_line(c, w_sub(e1.x, vy), w_add(e1.y, vx), w_add(e1.x, vx), w_add(e1.y, vy), object);
  else if (w_add(w_mul(w_sub(e1.x, e2.x), w_sub(c->x, e2.x)), w_mul(w_sub(e1.y, e2.y), w_sub(c->y, e2.y))) < 0)
   add_line(c, w_add(e2.x, vy), w_sub(e2.y, vx), w_sub(e2.x, vx), w_sub(e2.y, vy), object);
  return;
 }
 case CSTAT_SPRITE_ALIGNMENT_FLOOR: {
  vec2_t q[4];
  if (!(w_sub(p->z, c->flordist) < c->z && c->z < w_add(p->z, c->ceildist))) return;
  if ((p->cstat & CSTAT_SPRITE_ONE_SIDED) && (c->z > p->z) == !(p->cstat & CSTAT_SPRITE_YFLIP)) return;
  world_floorsprite_corners(p, q);
  vx = mulscale14(sintable[(p->ang + 256) & 2047], c->walldist);
  vy = mulscale14(sintable[(p->ang - 256) & 2047], c->walldist);
  if (behind(q[0].x, q[0].y, q[1].x, q[1].y, c->x, c->y)) {
   if (clipinsideboxline(c->cx, c->cy, q[1].x, q[1].y, q[0].x, q[0].y, c->rad))
    add_line(c, w_sub(q[1].x, vy), w_add(q[1].y, vx), w_add(q[0].x, vx), w_add(q[0].y, vy), object);
  } else if (behind(q[2].x, q[2].y, q[3].x, q[3].y, c->x, c->y)) {
   if (clipinsideboxline(c->cx, c->cy, q[3].x, q[3].y, q[2].x, q[2].y, c->rad))
    add_line(c, w_add(q[3].x, vy), w_sub(q[3].y, vx), w_sub(q[2].x, vx), w_sub(q[2].y, vy), object);
  }
  if (behind(q[1].x, q[1].y, q[2].x, q[2].y, c->x, c->y)) {
   if (clipinsideboxline(c->cx, c->cy, q[2].x, q[2].y, q[1].x, q[1].y, c->rad))
    add_line(c, w_sub(q[2].x, vx), w_sub(q[2].y, vy), w_sub(q[1].x, vy), w_add(q[1].y, vx), object);
  } else if (behind(q[3].x, q[3].y, q[0].x, q[0].y, c->x, c->y)) {
   if (clipinsideboxline(c->cx, c->cy, q[0].x, q[0].y, q[3].x, q[3].y, c->rad))
    add_line(c, w_add(q[0].x, vx), w_add(q[0].y, vy), w_add(q[3].x, vy), w_sub(q[3].y, vx), object);
  }
  return;
 }
 default:
  /* Alignment 48: no lines; outside the domain except in the 3D Realms variant (sw-sim.md 3.3). */
  if (!(world_3dr & WORLD_3DR_ALIGN48)) build_domain_fault("clipmove");
 }
}

/* Strictly in front of the line: a.x*(y - A.y) > (x - A.x)*a.y. */
static inline int in_front(const clipline_t *l, int32_t ax, int32_t ay, int32_t x, int32_t y)
{ return w_mul(ax, w_sub(y, l->y1)) > w_mul(w_sub(x, l->x1), ay); }

/* The trace of section 3.1 from (px, py) toward *gx, *gy: the index of the
 * clip line met or -1; *gx, *gy become the farthest point reached. */
static int32_t trace(int32_t count, int32_t px, int32_t py, int32_t *gx, int32_t *gy)
{
 int32_t hit = -1, i;
 for (i = count - 1; i >= 0; --i) {
  const clipline_t *l = &lines[i];
  int32_t ax = w_sub(l->x2, l->x1), ay = w_sub(l->y2, l->y1);
  int32_t topu = w_sub(w_mul(ax, w_sub(py, l->y1)), w_mul(w_sub(px, l->x1), ay));
  int32_t dx, dy, bot, n, nx = px, ny = py;
  if (topu <= 0) continue;
  if (in_front(l, ax, ay, *gx, *gy)) continue;
  dx = w_sub(*gx, px); dy = w_sub(*gy, py);
  if (w_mul(dx, w_sub(l->y1, py)) > w_mul(w_sub(l->x1, px), dy)) continue;
  if (w_mul(dx, w_sub(l->y2, py)) <= w_mul(w_sub(l->x2, px), dy)) continue;
  bot = w_sub(w_mul(dx, ay), w_mul(ax, dy));
  if (bot == 0) continue;
  for (n = 0; n < 256; ++n) {
   nx = w_add(px, w_scale(dx, w_sub(topu, n), bot));
   ny = w_add(py, w_scale(dy, w_sub(topu, n), bot));
   if (in_front(l, ax, ay, nx, ny)) break;
  }
  if (n == 256) { *gx = px; *gy = py; return i; }
  if (w_add(w_abs(w_sub(px, nx)), w_abs(w_sub(py, ny))) < w_add(w_abs(w_sub(px, *gx)), w_abs(w_sub(py, *gy)))) {
   *gx = nx; *gy = ny; hit = i;
  }
 }
 return hit;
}

/* Section 3.2: unit steps, alternating between the axes, to the front of the line. */
static void keep_away(const clipline_t *l, int32_t *x, int32_t *y)
{
 int32_t ax = w_sub(l->x2, l->x1), ay = w_sub(l->y2, l->y1);
 int32_t stepx = -ksgn(ay), stepy = ksgn(ax), guard;
 int ystep = w_abs(ax) <= w_abs(ay);
 for (guard = 0; !in_front(l, ax, ay, *x, *y); ++guard) {
  /* Cannot happen for a line a trace returned; never spin on the cart. */
  if (guard == 1 << 20) { build_domain_fault("clipmove"); return; }
  if (ystep) *y = w_add(*y, stepy); else *x = w_add(*x, stepx);
  ystep = !ystep;
 }
}

int32_t clipmove(int32_t *x, int32_t *y, int32_t *z, int16_t *sectnum, int32_t xvect, int32_t yvect,
 int32_t walldist, int32_t ceildist, int32_t flordist, uint32_t cliptype)
{
 world_sectlist_t list;
 collect_t c;
 const int16_t *links = world_walk_links(cliptype >> 16);
 uint32_t wallmask = cliptype & 65535u, sprmask = cliptype >> 16;
 int32_t gx, gy, px, py, remx = xvect, remy = yvect, result = 0, rounds = clipmoveboxtracenum;
 int32_t earlier[3], hits = 0, at, hit, j, best;
 if ((xvect | yvect) == 0 || *sectnum < 0) return 0;
 if (!world_sector_ok(*sectnum)) { build_domain_fault("clipmove"); return 0; }
 if (rounds < 1 || rounds > 3) { build_domain_fault("clipmove"); rounds = rounds < 1 ? 1 : 3; }
 c.count = c.wanted = 0; c.x = *x; c.y = *y; c.z = *z;
 c.walldist = walldist; c.ceildist = ceildist; c.flordist = flordist;
 gx = w_add(c.x, xvect >> 14); gy = w_add(c.y, yvect >> 14);
 c.cx = w_add(c.x, gx) >> 1; c.cy = w_add(c.y, gy) >> 1;
 c.pathx = w_sub(gx, c.x); c.pathy = w_sub(gy, c.y);
 c.rad = w_add(w_add(w_add(ksqrt(w_hyp2(c.pathx, c.pathy)), 1024), walldist), 8);
 c.xmin = w_sub(c.cx, c.rad); c.xmax = w_add(c.cx, c.rad);
 c.ymin = w_sub(c.cy, c.rad); c.ymax = w_add(c.cy, c.rad);
 world_sectlist_start(&list, *sectnum);
 /* Walls whose x or y range misses the box are rejected by collect_wall's
  * test: a gridded sector visits only the others, in index order (cache.c). */
 for (at = 0; at < list.count; ++at) {
  int32_t s = list.at[at], i;
  const walltype *w;
  world_walls_t it;
  uint32_t bits[WORLD_BAND_WORDS];
  world_walls_start(&it, s, bits, world_grid_walls(s, c.xmin, c.xmax, c.ymin, c.ymax, bits));
  while ((w = world_walls_next(&it))) collect_wall(&c, &list, s, w, wallmask);
  if (!sprmask) continue;
  /* Sprites of a passive status fail the mask (sprites.c). */
#if WORLD_VERIFY
  if (links != nextspritesect) world_side_check(s, sprmask, "clipmove");
#endif
  for (i = world_walk_first(s, links); i >= 0; i = links[i])
   if (sprite[i].cstat & sprmask) collect_sprite(&c, i);
 }
 if (c.wanted > line_peak) line_peak = c.wanted;
 if (c.wanted > c.count) ++line_overflows;

 px = c.x; py = c.y;
 do {
  int32_t vx = gx, vy = gy;
  hit = trace(c.count, px, py, &vx, &vy);
  if (hit >= 0) {
   const clipline_t *l = &lines[hit];
   int32_t ax = w_sub(l->x2, l->x1), ay = w_sub(l->y2, l->y1);
   int32_t len2 = w_add(w_mul(ax, ax), w_mul(ay, ay)), side;
   if (len2 > 0) {
    int32_t dot = w_add(w_mul(w_sub(gx, vx), ax), w_mul(w_sub(gy, vy), ay));
    int32_t k = (w_abs(dot) >> 11) < len2 ? divscale20(dot, len2) : 0;
    gx = w_add(vx, mulscale20(ax, k)); gy = w_add(vy, mulscale20(ay, k));
   }
   side = dmulscale6(ax, xvect, ay, yvect);
   for (j = 0; j < hits; ++j) {
    const clipline_t *e = &lines[earlier[j]];
    if (w_differ(side, dmulscale6(w_sub(e->x2, e->x1), xvect, w_sub(e->y2, e->y1), yvect))) {
     /* The 3D Realms variant searches the sector from the start sector at the
      * position reached (sw-sim.md 3.4 b). */
     if (world_3dr & WORLD_3DR_CLIPSECTOR) updatesector(*x, *y, sectnum);
     return result;
    }
   }
   keep_away(l, &gx, &gy);
   remx = w_shl(w_sub(gx, vx), 14); remy = w_shl(w_sub(gy, vy), 14);
   /* The 3D Realms variant's code is the object code read as signed 16 bits (3.4 a). */
   if (!hits) result = (world_3dr & WORLD_3DR_CLIPCODE) ? (int32_t)(int16_t)line_objects[hit] : line_objects[hit];
   earlier[hits++] = hit;
  }
  *x = px = vx; *y = py = vy;
  --rounds;
 } while (hit >= 0 && (remx | remy) != 0 && rounds > 0);

 for (at = 0; at < list.count; ++at)
  if (inside(px, py, list.at[at]) == 1) { *sectnum = list.at[at]; return result; }
 *sectnum = -1; best = INT32_MAX;
 world_boxes_current();
 for (j = numsectors - 1; j >= 0; --j) {
  const sectortype *s = &sector[j];
  int32_t cz, fz, distance;
  if (world_box_rules_out(px, py, j) || inside(px, py, (int16_t)j) != 1) continue;
  cz = (s->ceilingstat & CSTAT_SECTOR_SLOPE) ? getceilzofslope((int16_t)j, px, py) : s->ceilingz;
  fz = (s->floorstat & CSTAT_SECTOR_SLOPE) ? getflorzofslope((int16_t)j, px, py) : s->floorz;
  if (w_sub(cz, c.z) > 0) distance = w_sub(cz, c.z);
  else if (w_sub(c.z, fz) <= 0) { *sectnum = (int16_t)j; return result; }
  else distance = w_sub(c.z, fz);
  if (distance < best) { best = distance; *sectnum = (int16_t)j; }
 }
 return result;
}

/* The walls of sector s that clipinsidebox at (x, y) with half-size d can
 * find nonzero: its first test returns 0 unless the wall's x range meets
 * [x - d, x + d - 1] and its y range [y - d, y + d - 1] (no sum wraps for
 * d in [1, 2^20) and points within 2^29 of the origin). The grid's words,
 * or -1: test every wall. */
static int32_t push_walls(int32_t s, int32_t x, int32_t y, int32_t d, uint32_t bits[WORLD_BAND_WORDS])
{
 if (d < 1 || d >= 1 << 20 || (uint32_t)x + (1u << 29) >= 1u << 30 || (uint32_t)y + (1u << 29) >= 1u << 30) return -1;
 return world_grid_walls(s, x - d, x + d - 1, y - d, y + d - 1, bits);
}

int32_t pushmove(int32_t *x, int32_t *y, int32_t *z, int16_t *sectnum,
 int32_t walldist, int32_t ceildist, int32_t flordist, uint32_t cliptype)
{
 world_sectlist_t list;
 uint32_t wallmask = cliptype & 65535u, bits[WORLD_BAND_WORDS];
 int32_t pushes = 32, reverse = 0, d = w_sub(walldist, 4);
 if (*sectnum < 0) return -1;
 if (!world_sector_ok(*sectnum)) { build_domain_fault("pushmove"); return -1; }
 for (;; reverse = !reverse) {
  int32_t at, pushed = 0;
  if (*sectnum < 0) return 0;
  world_sectlist_start(&list, *sectnum);
  for (at = 0; at < list.count; ++at) {
   int32_t s = list.at[at], first = sector[s].wallptr, count = sector[s].wallnum, n;
   /* Walls the box cannot meet are passed over by their bit, in the same
    * order (the reverse pass's first index, first + count, lies past the
    * sector and is always tested). */
   int32_t words = push_walls(s, *x, *y, d, bits);
   for (n = 0; n < count; ++n) {
    int32_t index = reverse ? first + count - n : first + n, k;
    const walltype *w, *p2;
    vec2_t at_pos;
    int32_t dx, dy, stepx, stepy, angle;
    if (words >= 0 && index - first < count && !(bits[(index - first) >> 5] & (1u << ((index - first) & 31)))) continue;
    w = &wall[index]; p2 = &wall[w->point2];
    at_pos.x = *x; at_pos.y = *y;
    if (clipinsidebox(at_pos, index, d) != 1) continue;
    dx = w_sub(p2->x, w->x); dy = w_sub(p2->y, w->y);
    if (w->nextsector >= 0 && !(w->cstat & wallmask)) {
     int32_t i = w_add(w_mul(dx, w_sub(*x, w->x)), w_mul(dy, w_sub(*y, w->y))), t = 0;
     if (i > 0) {
      int32_t j = w_add(w_mul(dx, dx), w_mul(dy, dy));
      t = i >= j ? 1 << 30 : divscale30(i, j);
     }
     if (!world_curb(s, w->nextsector, w_add(w->x, mulscale30(dx, t)), w_add(w->y, mulscale30(dy, t)), *z, flordist, ceildist)) {
      world_sectlist_add(&list, w->nextsector);
      continue;
     }
    }
    angle = getangle(dx, dy);
    stepx = sintable[(angle + 1024) & 2047] >> 11;
    stepy = sintable[(angle + 512) & 2047] >> 11;
    for (k = 0; k < 16; ++k) {
     *x = w_add(*x, stepx); *y = w_add(*y, stepy);
     at_pos.x = *x; at_pos.y = *y;
     if (k < 15 && clipinsidebox(at_pos, index, d) == 0) break;
    }
    if (--pushes == 0) return -1;
    updatesector(*x, *y, sectnum);
    pushed = 1;
    words = push_walls(s, *x, *y, d, bits);
   }
  }
  if (!pushed) return 0;
 }
}
