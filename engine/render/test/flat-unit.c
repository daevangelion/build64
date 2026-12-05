/* SPDX-License-Identifier: MIT */
/* Host unit test of engine/render/flatcut.c (flat_cut): synthetic sectors
 * whose holes and door loops are rotated, touch the outer loop or each
 * other, or lie on its walls, plus collinear and degenerate outlines. Every
 * cover is checked against the sector itself: polygons convex, positively
 * oriented, 3 to 10 distinct corners, their total area the loops' signed
 * area (outer minus holes), and at a grid of sample points off every line
 * the number of polygons holding the point equals the even-odd inside
 * test of the walls (no overlap, no gap). Ends with negative controls: the
 * checker must reject a cover with a polygon dropped, doubled or turned. */
#include <stdio.h>
#include <string.h>
#include "engine/render/flatcut.h"

#define MAXW 1024
static long checks, failures;
static const char *what;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("flat-unit FAIL %s line %d: %s\n", what, __LINE__, #x); } } while (0)

typedef struct { int32_t x, y; } pt_t;
static walltype walls[MAXW];
static uint32_t nwalls, loop_first;
static uint8_t out[16384];
static uint32_t work[4096];

static void begin(void) { nwalls = 0; memset(walls, 0, sizeof(walls)); }
static void loop_begin(void) { loop_first = nwalls; }
static void point(int32_t x, int32_t y) { walls[nwalls].x = x; walls[nwalls].y = y; walls[nwalls].point2 = (int16_t)(nwalls + 1u); ++nwalls; }
static void loop_end(void) { walls[nwalls - 1u].point2 = (int16_t)loop_first; }

static int64_t orient3(int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t cx, int64_t cy)
{ return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax); }
static int64_t loops_area2(void)
{
 int64_t a = 0; uint32_t i;
 for (i = 0; i < nwalls; ++i) { const walltype *p = &walls[i], *q = &walls[p->point2]; a += (int64_t)p->x * q->y - (int64_t)q->x * p->y; }
 return a;
}
/* Sample points are (x * S + OX, y * S + OY) / S: scaled by S. */
#define S 64
#define OX 23
#define OY 41
/* Inside the walls at a scaled point: their winding number there is
 * positive (the outline minus its holes: a lobe turned the other way or a
 * hole pushed out of the outer loop is not inside); -1 on a wall. */
static int inside_walls(int64_t px, int64_t py)
{
 uint32_t i; int wn = 0;
 for (i = 0; i < nwalls; ++i) {
  int64_t ax = (int64_t)walls[i].x * S, ay = (int64_t)walls[i].y * S;
  int64_t bx = (int64_t)walls[walls[i].point2].x * S, by = (int64_t)walls[walls[i].point2].y * S;
  int64_t o = orient3(ax, ay, bx, by, px, py);
  if (o == 0 && px >= (ax < bx ? ax : bx) && px <= (ax > bx ? ax : bx) && py >= (ay < by ? ay : by) && py <= (ay > by ? ay : by)) return -1;
  if ((ay > py) != (by > py) && ((o > 0) == (by > ay))) wn += by > ay ? 1 : -1;
 }
 return wn > 0;
}
typedef struct { uint32_t n; uint16_t v[FLAT_CUT_CORNERS]; } poly_t;
static poly_t polys[2048];
static uint32_t npolys;
/* Read a cover; 0 when its format is wrong. */
static int parse(int32_t bytes, int wide)
{
 int32_t at = 0;
 npolys = 0;
 while (at < bytes) {
  uint32_t n, k;
  if (wide) { uint16_t h; memcpy(&h, out + at, 2); n = h; at += 2; } else n = out[at++];
  if (n < 3u || n > FLAT_CUT_CORNERS || npolys == 2048u) return 0;
  polys[npolys].n = n;
  for (k = 0; k < n; ++k) {
   uint32_t v;
   if (wide) { uint16_t h; memcpy(&h, out + at, 2); v = h; at += 2; } else v = out[at++];
   if (v >= nwalls) return 0;
   polys[npolys].v[k] = (uint16_t)v;
  }
  ++npolys;
 }
 return at == bytes;
}
/* 1 when the polygons are an exact cover of the walls' interior. kept:
 * polygons kept over moved points may start at a straight corner or
 * repeat a point (their area and cover are checked the same). */
static int cover_check(int64_t expect_area2, int quiet, int kept)
{
 uint32_t i, k, j;
 int64_t total = 0, x0 = INT32_MAX, x1 = INT32_MIN, y0 = INT32_MAX, y1 = INT32_MIN, gx, gy;
 for (i = 0; i < npolys; ++i) {
  const poly_t *p = &polys[i]; int turns = 0;
  for (k = 0; k < p->n; ++k) {
   const walltype *a = &walls[p->v[(k + p->n - 1u) % p->n]], *b = &walls[p->v[k]], *c = &walls[p->v[(k + 1u) % p->n]];
   int64_t o = orient3(a->x, a->y, b->x, b->y, c->x, c->y);
   if (o < 0) { if (!quiet) printf("  polygon %u corner %u turns right\n", i, k); return 0; }
   turns += o > 0;
   for (j = k + 1u; j < p->n && !kept; ++j)
    if (walls[p->v[j]].x == b->x && walls[p->v[j]].y == b->y) { if (!quiet) printf("  polygon %u repeats a point\n", i); return 0; }
   if (k >= 1u && k + 1u < p->n) total += orient3(walls[p->v[0]].x, walls[p->v[0]].y, b->x, b->y, c->x, c->y);
  }
  if (!kept && (!turns || orient3(walls[p->v[0]].x, walls[p->v[0]].y, walls[p->v[1]].x, walls[p->v[1]].y,
                                  walls[p->v[p->n - 1u]].x, walls[p->v[p->n - 1u]].y) <= 0)) { if (!quiet) printf("  polygon %u does not start at a turn\n", i); return 0; }
 }
 if (total != expect_area2) { if (!quiet) printf("  area2 %lld, loops %lld\n", (long long)total, (long long)expect_area2); return 0; }
 for (i = 0; i < nwalls; ++i) {
  if (walls[i].x < x0) x0 = walls[i].x;
  if (walls[i].x > x1) x1 = walls[i].x;
  if (walls[i].y < y0) y0 = walls[i].y;
  if (walls[i].y > y1) y1 = walls[i].y;
 }
 for (gy = 0; gy <= 96; ++gy)
  for (gx = 0; gx <= 96; ++gx) {
   int64_t px = (x0 + (x1 - x0) * gx / 96) * S + OX, py = (y0 + (y1 - y0) * gy / 96) * S + OY;
   int in = inside_walls(px, py), count = 0, edge = 0;
   if (in < 0) continue;
   for (i = 0; i < npolys && !edge; ++i) {
    const poly_t *p = &polys[i]; int all = 1;
    for (k = 0; k < p->n; ++k) {
     const walltype *a = &walls[p->v[k]], *b = &walls[p->v[(k + 1u) % p->n]];
     int64_t o = orient3((int64_t)a->x * S, (int64_t)a->y * S, (int64_t)b->x * S, (int64_t)b->y * S, px, py);
     if (o == 0) { edge = 1; break; }
     if (o < 0) all = 0;
    }
    count += all;
   }
   if (edge) continue;
   if (count != in) { if (!quiet) printf("  point (%lld/%d, %lld/%d) covered %d times, inside %d\n", (long long)px, S, (long long)py, S, count, in); return 0; }
  }
 return 1;
}
static int cover_ok(int64_t expect_area2, int quiet) { return cover_check(expect_area2, quiet, 0); }
static flat_cut_stats_t last;
/* Cut the sector built and check the cover. exact: no relaxed or forced cuts expected. */
static void cut_check_area(const char *name, int exact, int64_t area2, uint32_t lost)
{
 int wide = nwalls > 256u;
 int32_t bytes = flat_cut(walls, 0, nwalls, wide, out, flat_cut_room(nwalls, wide ? 2u : 1u), work, sizeof(work), &last);
 long before = failures;
 what = name;
 CHECK(bytes >= 0);
 if (bytes < 0) return;
 CHECK(parse(bytes, wide));
 CHECK(cover_ok(area2, 0));
 CHECK(last.lost_holes == lost && !last.left);
 if (exact) CHECK(!last.forced);
 if (failures != before) {
  uint32_t i;
  printf("  stats: polygons %u triangles %u holes %u lost %u relaxed %u forced %u left %u; walls:", last.polygons, last.triangles,
         last.holes, last.lost_holes, last.relaxed, last.forced, last.left);
  for (i = 0; i < nwalls; ++i) printf(" %u(%ld,%ld)->%d", i, (long)walls[i].x, (long)walls[i].y, walls[i].point2);
  printf("\n");
 }
}
static void cut_and_check(const char *name, int exact) { cut_check_area(name, exact, loops_area2(), 0); }

/* ---- flat_keep: a cover kept while the points move ---- */
static uint8_t prev[16384];
static int32_t prev_bytes;
static walltype prev_walls[MAXW];
static long kept_n, region_n, recut_n, stale_n;
/* The sector built cut afresh: the cover kept from here on. */
static void keep_start(void)
{
 int wide = nwalls > 256u;
 prev_bytes = flat_cut(walls, 0, nwalls, wide, prev, sizeof(prev), work, sizeof(work), NULL);
 CHECK(prev_bytes > 0);
 memcpy(prev_walls, walls, sizeof(walls));
}
/* The points moved: the cover kept (all of it, or the polygons that still
 * fit and their failing region cut again; else a fresh cut) must be exact
 * over the walls now; it is kept for the next move. flat_keep is told the
 * blocks of walls (32 a sector) whose points moved. */
static void keep_check(const char *name)
{
 int wide = nwalls > 256u;
 uint32_t width = wide ? 2u : 1u, moved = 0, shift = 0, i;
 int32_t bytes;
 int stale;
 what = name;
 while ((nwalls - 1u) >> shift >= 32u) ++shift;
 for (i = 0; i < nwalls; ++i) if (walls[i].x != prev_walls[i].x || walls[i].y != prev_walls[i].y) moved |= 1u << (i >> shift);
 memcpy(prev_walls, walls, sizeof(walls));
 /* control: a cover the fit test turns away is no exact cover now */
 memcpy(out, prev, (size_t)prev_bytes);
 stale = !(parse(prev_bytes, wide) && cover_check(loops_area2(), 1, 1));
 bytes = flat_keep(walls, nwalls, wide, prev, (uint32_t)prev_bytes / width, out, sizeof(out), moved, shift, work, sizeof(work), &last);
 if (bytes == FLAT_CUT_KEPT) { memcpy(out, prev, (size_t)prev_bytes); bytes = prev_bytes; ++kept_n; CHECK(!stale); }
 else {
  stale_n += stale;
  if (bytes >= 0) ++region_n;
  else { bytes = flat_cut(walls, 0, nwalls, wide, out, sizeof(out), work, sizeof(work), &last); ++recut_n; }
 }
 CHECK(bytes > 0);
 if (bytes <= 0) return;
 CHECK(parse(bytes, wide));
 CHECK(cover_check(loops_area2(), 0, 1));
 memcpy(prev, out, (size_t)bytes); prev_bytes = bytes;
}
/* End a loop that must run the hole's way (negative): reversed if not. */
static void hole_end(void)
{
 int64_t a = 0; uint32_t i, n = nwalls - loop_first;
 for (i = loop_first; i < nwalls; ++i) {
  uint32_t j = i + 1u < nwalls ? i + 1u : loop_first;
  a += (int64_t)walls[i].x * walls[j].y - (int64_t)walls[j].x * walls[i].y;
 }
 for (i = 0; a > 0 && i < n / 2u; ++i) { walltype t = walls[loop_first + i]; walls[loop_first + i] = walls[nwalls - 1u - i]; walls[nwalls - 1u - i] = t; }
 for (i = loop_first; i < nwalls; ++i) walls[i].point2 = (int16_t)(i + 1u < nwalls ? i + 1u : loop_first);
}

/* ---- rotations by Pythagorean triples: exact cos, sin as a/c, b/c ---- */
typedef struct { int64_t a, b, c; } rot_t;
static const rot_t base_rot[] = { {1, 0, 1}, {24, 7, 25}, {12, 5, 13}, {15, 8, 17}, {4, 3, 5}, {21, 20, 29},
                                  {20, 21, 29}, {3, 4, 5}, {8, 15, 17}, {5, 12, 13}, {7, 24, 25}, {0, 1, 1} };
#define NROT ((int)(sizeof(base_rot) / sizeof(base_rot[0])))
static int64_t div_round(int64_t n, int64_t d) { return n >= 0 ? (n + d / 2) / d : -((-n + d / 2) / d); }
/* (x, y) about (hx, hy) by the rotation, `dir` +1 or -1. */
static pt_t rotate(int32_t hx, int32_t hy, int32_t x, int32_t y, rot_t r, int dir)
{
 int64_t dx = x - hx, dy = y - hy, s = dir * r.b;
 pt_t p = { hx + (int32_t)div_round(dx * r.a - dy * s, r.c), hy + (int32_t)div_round(dx * s + dy * r.a, r.c) };
 return p;
}
/* A room (a 300-corner outline when wide) with a grid of square pillars
 * and, at (cx, cy), a seven-corner hole turned by r. */
static void pillars_turning(rot_t r, int32_t cx, int32_t cy, int wide)
{
 static const pt_t hep[7] = { { 400, 0 }, { 250, 310 }, { -90, 390 }, { -360, 170 }, { -360, -170 }, { -90, -390 }, { 250, -310 } };
 static const int sx[4] = { -1, -1, 1, 1 }, sy[4] = { -1, 1, 1, -1 };
 int k, gx, gy;
 begin(); loop_begin();
 if (wide) {
  for (k = 0; k < 75; ++k) point(k * 128, 0);
  for (k = 0; k < 75; ++k) point(9600, k * 128);
  for (k = 75; k > 0; --k) point(k * 128, 9600);
  for (k = 75; k > 0; --k) point(0, k * 128);
 } else { point(0, 0); point(9600, 0); point(9600, 9600); point(0, 9600); }
 loop_end();
 for (gy = 0; gy < 4; ++gy)
  for (gx = 0; gx < 4; ++gx) {
   int32_t px = 1200 + gx * 2400, py = 1200 + gy * 2400;
   if (px == cx && py == cy) continue;
   loop_begin();
   for (k = 0; k < 4; ++k) point(px + sx[k] * 300, py + sy[k] * 300);
   loop_end();
  }
 loop_begin();
 for (k = 6; k >= 0; --k) { pt_t p = rotate(cx, cy, cx + hep[k].x, cy + hep[k].y, r, 1); point(p.x, p.y); }
 hole_end();
}

/* A square room (positive loop) with a square pillar (hole) of half size
 * h rotated about (cx, cy). */
static void room_pillar(rot_t r, int32_t cx, int32_t cy, int32_t h, int touch)
{
 static const int sx[4] = { -1, -1, 1, 1 }, sy[4] = { -1, 1, 1, -1 };   /* clockwise in the formula: a hole */
 int k;
 begin();
 loop_begin(); point(0, 0); point(4096, 0); point(4096, 4096); point(0, 4096); loop_end();
 loop_begin();
 for (k = 0; k < 4; ++k) { pt_t p = rotate(cx, cy, cx + sx[k] * h, cy + sy[k] * h, r, 1); point(p.x, p.y); }
 loop_end();
 (void)touch;
}
/* The corridor with two swing doors: loops of the corridor's own outline
 * (as E1M1 stores its front doors). Doors of length len hinged on the
 * side walls at y = 3700, swung by rotation r from along the walls (open)
 * towards the doorway (closed: r = 90 degrees). off: the door's outer face
 * off the wall (0 on it, -1 inside). */
static void corridor(rot_t r, int32_t len, int32_t off)
{
 const int32_t hy = 3700, wd = 2048;
 /* door B on the right wall x = wd, door A mirrored on x = 0; the door's
  * corners relative to its hinge, in the order its loop runs */
 pt_t b[3] = { { off, -len }, { -128 + off, -len }, { -128, 0 } };
 int k;
 begin(); loop_begin();
 point(0, 0); point(wd, 0); point(wd, hy);
 /* door B: from the hinge up its outer face, across, back to the hinge level */
 for (k = 0; k < 3; ++k) { pt_t p = rotate(wd, hy, wd + b[k].x, hy + b[k].y, r, -1); point(p.x, p.y); }
 point(wd, hy); point(wd, 4000); point(0, 4000); point(0, hy);
 for (k = 2; k >= 0; --k) { pt_t p = rotate(0, hy, -b[k].x, hy + b[k].y, r, 1); point(p.x, p.y); }
 point(0, hy);
 loop_end();
}

int main(void)
{
 int i, j;
 rot_t rots[NROT * NROT];
 int nrots = 0;
 /* every product of two base rotations under 180 degrees */
 for (i = 0; i < NROT; ++i)
  for (j = 0; j < NROT; ++j) {
   rot_t p = { base_rot[i].a * base_rot[j].a - base_rot[i].b * base_rot[j].b, base_rot[i].a * base_rot[j].b + base_rot[j].a * base_rot[i].b,
               base_rot[i].c * base_rot[j].c };
   if (p.b >= 0) rots[nrots++] = p;
  }
 /* rotated pillars: centred, near a wall, touching a wall when unrotated */
 for (i = 0; i < nrots; ++i) {
  room_pillar(rots[i], 2048, 2048, 700, 0); cut_and_check("pillar centred", 1);
  room_pillar(rots[i], 3200, 1500, 600, 0); cut_and_check("pillar off centre", 1);
 }
 room_pillar(base_rot[0], 3496, 2048, 600, 1); cut_and_check("pillar on the wall's line", 0);
 room_pillar(base_rot[0], 3496, 3496, 600, 1); cut_and_check("pillar in the corner", 0);
 /* the doors: open (as stored), every swing angle, closed; gap and touching */
 for (i = 0; i < NROT; ++i) {
  int k;
  for (k = 0; k < 2; ++k) {
   corridor(base_rot[i], 1013, k ? -1 : 0); cut_and_check(k ? "doors inside the walls" : "doors on the walls", 0);
   corridor(base_rot[i], 1024, k ? -1 : 0); cut_and_check(k ? "doors meeting, inside" : "doors meeting, on the walls", 0);
  }
 }
 for (i = 0; i < nrots; ++i) if (rots[i].a >= 0) { corridor(rots[i], 1013, -1); cut_and_check("doors swinging", 0); }
 /* flat_keep: holes and doors turning in small steps (rotations in order
  * of angle), each step from the cover kept at the last */
 {
  rot_t seq[NROT * NROT];
  int wide;
  memcpy(seq, rots, sizeof(rot_t) * (size_t)nrots);
  for (i = 1; i < nrots; ++i)
   for (j = i; j > 0 && seq[j - 1].a * seq[j].b - seq[j - 1].b * seq[j].a < 0; --j) { rot_t t = seq[j]; seq[j] = seq[j - 1]; seq[j - 1] = t; }
  room_pillar(seq[0], 2048, 2048, 700, 0); keep_start();
  for (i = 1; i < nrots; ++i) { room_pillar(seq[i], 2048, 2048, 700, 0); keep_check("keep: pillar turning"); }
  room_pillar(seq[0], 3200, 1500, 600, 0); keep_start();
  for (i = 1; i < nrots; ++i) { room_pillar(seq[i], 3200, 1500, 600, 0); keep_check("keep: pillar off centre turning"); }
  corridor(seq[0], 1013, -1); keep_start();
  for (i = 1; i < nrots; ++i) if (seq[i].a >= 0) { corridor(seq[i], 1013, -1); keep_check("keep: doors swinging"); }
  for (i = nrots - 1; i >= 0; --i) if (seq[i].a >= 0) { corridor(seq[i], 1013, -1); keep_check("keep: doors swinging back"); }
  for (wide = 0; wide < 2; ++wide) {
   pillars_turning(seq[0], 3600, 3600, wide); keep_start();
   for (i = 1; i < nrots; i += wide ? 4 : 1) { pillars_turning(seq[i], 3600, 3600, wide); keep_check(wide ? "keep: hole turning, u16" : "keep: hole turning"); }
   /* a jump: half a turn at once */
   pillars_turning(seq[0], 3600, 3600, wide); keep_check("keep: hole jumping back");
  }
  what = "keep: paths";
  CHECK(kept_n > 0 && region_n > 0);
  CHECK(stale_n == region_n + recut_n);
 }
 /* collinear corners: a room whose walls are cut at many points, with a
  * hole sharing a wall's line */
 begin(); loop_begin();
 for (i = 0; i < 8; ++i) point(i * 512, 0);
 for (i = 0; i < 8; ++i) point(4096, i * 512);
 for (i = 8; i > 0; --i) point(i * 512, 4096);
 for (i = 8; i > 0; --i) point(0, i * 512);
 loop_end();
 loop_begin(); point(1024, 1024); point(1024, 3072); point(2048, 3072); point(2048, 2048); point(2048, 1024); loop_end();
 cut_and_check("collinear", 1);
 CHECK(!last.relaxed);
 /* holes touching each other at a corner and along an edge */
 begin(); loop_begin(); point(0, 0); point(4096, 0); point(4096, 4096); point(0, 4096); loop_end();
 loop_begin(); point(512, 512); point(512, 1536); point(1536, 1536); point(1536, 512); loop_end();
 loop_begin(); point(1536, 1536); point(1536, 2560); point(2560, 2560); point(2560, 1536); loop_end();
 loop_begin(); point(2560, 1536); point(2560, 2560); point(3584, 2560); point(3584, 1536); loop_end();
 cut_and_check("holes touching", 0);
 /* a hole touching the outer loop at a point */
 begin(); loop_begin(); point(0, 0); point(4096, 0); point(4096, 4096); point(0, 4096); loop_end();
 loop_begin(); point(4096, 2048); point(3000, 1500); point(3000, 2600); loop_end();
 cut_and_check("hole touching the outer loop", 0);
 /* two outer loops, each with a hole, and a slit loop of no area */
 begin(); loop_begin(); point(0, 0); point(2000, 0); point(2000, 2000); point(0, 2000); loop_end();
 loop_begin(); point(500, 500); point(500, 1500); point(1500, 1500); point(1500, 500); loop_end();
 loop_begin(); point(3000, 0); point(5000, 0); point(5000, 2000); point(3000, 2000); loop_end();
 loop_begin(); point(3500, 500); point(3500, 1500); point(4500, 1500); point(4500, 500); loop_end();
 loop_begin(); point(100, 100); point(200, 100); loop_end();
 cut_and_check("two outer loops", 1);
 /* a three-wall sector of no area: no polygon */
 begin(); loop_begin(); point(0, 0); point(100, 100); point(200, 200); loop_end();
 what = "no area";
 CHECK(flat_cut(walls, 0, nwalls, 0, out, sizeof(out), work, sizeof(work), &last) == 0);
 /* over 256 walls (u16 entries): a 300-corner polygon with rotated holes */
 for (i = 0; i < nrots; i += 7) {
  int k;
  begin(); loop_begin();
  for (k = 0; k < 75; ++k) point(k * 64, 0);
  for (k = 0; k < 75; ++k) point(4800, k * 64);
  for (k = 75; k > 0; --k) point(k * 64, 4800);
  for (k = 75; k > 0; --k) point(0, k * 64);
  loop_end();
  for (k = 0; k < 3; ++k) {
   static const int sx[4] = { -1, -1, 1, 1 }, sy[4] = { -1, 1, 1, -1 };
   int m;
   loop_begin();
   for (m = 0; m < 4; ++m) { pt_t p = rotate(1000 + k * 1400, 2400, 1000 + k * 1400 + sx[m] * 500, 2400 + sy[m] * 500, rots[i], 1); point(p.x, p.y); }
   loop_end();
  }
  cut_and_check("u16 entries", 1);
 }
 /* refusals: a shared point2, a point2 outside, too little room */
 /* Shapes the campaign's moving sectors take (synthetic: the patterns of
  * e4m4 151 and e2m3 297, cpbb03 113, bb2 160, e1m3 183). Door panels
  * sliding in a recess of the outer loop, sharing its corners, touching
  * each other along a line and standing out of it by a few units. */
 begin(); loop_begin();
 point(0, 0); point(3000, 0); point(3000, 4000); point(0, 4000); point(0, 3048); point(-64, 3048); point(-64, 1000); point(0, 1000);
 loop_end();
 loop_begin(); point(3, 2024); point(-61, 2024); point(-64, 3048); point(0, 3048); hole_end();
 loop_begin(); point(-64, 1000); point(-58, 2024); point(6, 2024); point(0, 1000); hole_end();
 cut_and_check("panels in a recess", 1);
 /* a hole pushed out through the outer loop, touching it at a corner:
  * not floor (no bridge reaches it) */
 begin(); loop_begin(); point(0, 0); point(1000, 0); point(1000, 500); point(1000, 1000); point(0, 1000); loop_end();
 loop_begin(); point(1000, 500); point(1500, 300); point(1600, 500); point(1500, 700); hole_end();
 cut_check_area("hole outside the outer loop", 1, 2000000, 1);
 /* a lobe of the outline turned the other way, outside it */
 begin(); loop_begin();
 point(0, 0); point(1000, 0); point(1000, 1000); point(500, 1000); point(500, 1300); point(600, 1300); point(600, 1000); point(500, 1000);
 point(0, 1000); loop_end();
 cut_check_area("lobe turned outward", 0, 2000000, 0);
 /* an arm of a hole's loop inside the hole, turned the hole's way */
 begin(); loop_begin(); point(0, 0); point(2000, 0); point(2000, 2000); point(0, 2000); loop_end();
 loop_begin();
 point(500, 500); point(500, 1500); point(1500, 1500); point(1500, 1000); point(1400, 1000); point(800, 980); point(780, 1000);
 point(800, 1020); point(1400, 1000); point(1500, 1000); point(1500, 500);
 loop_end();
 cut_check_area("arm inside a hole", 0, 6000000, 0);
 /* a sliding sector mid-move: two of its points passed each other, so
  * walls cross away from their ends; the cut refuses it (the caller draws
  * the cooked polygons) */
 begin(); loop_begin();
 point(0, 0); point(1000, 0); point(1000, 1000); point(600, 1000); point(600, 400); point(800, 1200); point(0, 1000); loop_end();
 what = "crossing walls";
 CHECK(flat_cut(walls, 0, nwalls, 0, out, sizeof(out), work, sizeof(work), NULL) == FLAT_CUT_CROSSING);
 begin(); loop_begin(); point(0, 0); point(100, 0); point(100, 100); loop_end();
 what = "refusals";
 walls[1].point2 = 0;
 CHECK(flat_cut(walls, 0, nwalls, 0, out, sizeof(out), work, sizeof(work), NULL) < 0);
 walls[1].point2 = 7;
 CHECK(flat_cut(walls, 0, nwalls, 0, out, sizeof(out), work, sizeof(work), NULL) < 0);
 walls[1].point2 = 2;
 CHECK(flat_cut(walls, 0, nwalls, 0, out, 3, work, sizeof(work), NULL) < 0);
 CHECK(flat_cut(walls, 0, nwalls, 0, out, sizeof(out), work, 8, NULL) < 0);
 /* negative controls: the checker rejects broken covers */
 {
  int32_t bytes;
  int rejected = 0;
  room_pillar(rots[3], 2048, 2048, 700, 0);
  bytes = flat_cut(walls, 0, nwalls, 0, out, sizeof(out), work, sizeof(work), NULL);
  what = "controls";
  CHECK(bytes > 0 && parse(bytes, 0) && cover_ok(loops_area2(), 1) && npolys >= 2u);
  --npolys; rejected += !cover_ok(loops_area2(), 1);                                   /* a gap */
  ++npolys; polys[0] = polys[1]; rejected += !cover_ok(loops_area2(), 1);              /* an overlap */
  CHECK(parse(bytes, 0));
  { uint16_t t = polys[0].v[0]; polys[0].v[0] = polys[0].v[1]; polys[0].v[1] = t; } /* turned over */
  rejected += !cover_ok(loops_area2(), 1);
  CHECK(rejected == 3);
 }
 printf("flat-unit: %s (%ld checks, %ld failed; %d rotations, controls 3/3; keep: %ld kept, %ld regions cut, %ld cut whole, %ld turned away stale)\n",
        failures ? "FAIL" : "PASS", checks, failures, nrots, kept_n, region_n, recut_n, stale_n);
 return failures != 0;
}
