/* SPDX-License-Identifier: MIT */
/* The floor and ceiling of a sector whose wall points the game moved
 * (docs/specs/build-render.md 1.1: the outline minus its holes as the
 * world tables hold it when drawn; docs/design/render.md section 2).
 *
 * Method, exact integers throughout (products of point differences, at
 * most 2^21 apart, fit 64 bits):
 * - The walls' point2 cycles are the loops; a loop of positive area is an
 *   outer loop, of negative area a hole, of none a slit (left out).
 * - Two walls that cross away from their ends (each one's ends strictly on
 *   both sides of the other's line): refused, FLAT_CUT_CROSSING.
 * - Each hole is joined to the outer loop that holds it by a bridge from
 *   its rightmost point to a point of that loop it sees (the nearest wall
 *   to the right along a horizontal ray, then of the points in the
 *   triangle so cut off the one nearest the ray's direction), rightmost
 *   hole first, so a later bridge may end on an earlier hole. Both ends of
 *   a bridge appear twice in the ring; the ring is then one outline that
 *   touches itself only along bridges and where loops already touched.
 * - Ear clipping of the ring: a corner that turns left whose triangle
 *   holds no other point of the ring (on its edges included, points equal
 *   to its corners excluded) is cut off. Spikes and repeated points carry
 *   no area and go first. With no such ear the clip relaxes: straight
 *   corners go, and a point on an ear's edge no longer blocks it; then any
 *   left-turning corner is cut (a self-crossing outline has no exact
 *   cover with wall points only); the counts say how often.
 * - Triangles are merged into convex polygons as they are cut: the ear
 *   next to the last cut is tried first, and a triangle that shares the
 *   open edge of the polygon being built joins it while every angle stays
 *   at most 180 degrees, no point is a corner twice and it has at most 10
 *   corners. */
#include "engine/render/flatcut.h"

#define NONE 0xffffu
/* cell: the next node in the same grid cell (ear clipping); prev NONE once cut off */
typedef struct { int32_t x, y; uint16_t prev, next, wall, cell; } node_t;
typedef struct {
 node_t *nd;
 uint8_t *out; uint32_t room, used; int wide; int failed;
 int strict;   /* flat_keep's region: every loop must be cut whole */
 uint16_t poly[FLAT_CUT_CORNERS]; uint32_t k;   /* the polygon being built: open edge poly[0] -> poly[k-1] in the ring */
 uint16_t *head; uint32_t cells; int32_t gx, gy; uint32_t gw, shift;   /* the ring's grid: first node of each cell */
 flat_cut_stats_t *st;
} cut_t;

static inline __attribute__((always_inline)) int32_t X(const cut_t *c, uint32_t i) { return c->nd[i].x; }
static inline __attribute__((always_inline)) int32_t Y(const cut_t *c, uint32_t i) { return c->nd[i].y; }
static __attribute__((noinline)) int same(const cut_t *c, uint32_t a, uint32_t b) { return X(c, a) == X(c, b) && Y(c, a) == Y(c, b); }
static __attribute__((noinline)) int64_t orient(const cut_t *c, uint32_t a, uint32_t b, uint32_t p)
{
 int64_t ax = X(c, a), ay = Y(c, a);
 return ((int64_t)X(c, b) - ax) * ((int64_t)Y(c, p) - ay) - ((int64_t)Y(c, b) - ay) * ((int64_t)X(c, p) - ax);
}
static inline int sign(int64_t v) { return (v > 0) - (v < 0); }

/* ---- output ---- */
/* An entry: u8, or u16 in the machine's order (the map's are, after the
 * loader's swap). */
static void put(cut_t *c, uint32_t v)
{
 if (c->used + (c->wide ? 2u : 1u) > c->room) { c->failed = 1; return; }
 if (c->wide) { uint16_t h = (uint16_t)v; __builtin_memcpy(c->out + c->used, &h, 2u); c->used += 2u; }
 else c->out[c->used++] = (uint8_t)v;
}
static void flush(cut_t *c)
{
 uint32_t i, s = 0;
 if (!c->k) return;
 for (i = 0; i < c->k; ++i)
  if (orient(c, c->poly[(i + c->k - 1u) % c->k], c->poly[i], c->poly[(i + 1u) % c->k]) > 0) { s = i; break; }
 put(c, c->k);
 for (i = 0; i < c->k; ++i) put(c, c->nd[c->poly[(s + i) % c->k]].wall);
 ++c->st->polygons;
 c->k = 0;
}
static int corner_new(const cut_t *c, uint32_t p)
{
 uint32_t i;
 for (i = 0; i < c->k; ++i) if (same(c, c->poly[i], p)) return 0;
 return 1;
}
/* Triangle a, e, c (e the ear cut, a -> c now an edge of the ring). */
static void emit(cut_t *c, uint32_t a, uint32_t e, uint32_t b)
{
 uint32_t k = c->k;
 ++c->st->triangles;
 if (k && k < FLAT_CUT_CORNERS && e == c->poly[k - 1u] && a == c->poly[0] && corner_new(c, b) &&
     orient(c, c->poly[k - 2u], e, b) >= 0 && orient(c, b, a, c->poly[1]) >= 0) {
  c->poly[c->k++] = (uint16_t)b;   /* the next ear along: b joins after e */
  return;
 }
 if (k && k < FLAT_CUT_CORNERS && e == c->poly[0] && b == c->poly[k - 1u] && corner_new(c, a) &&
     orient(c, a, e, c->poly[1]) >= 0 && orient(c, c->poly[k - 2u], b, a) >= 0) {
  uint32_t i;
  for (i = k; i > 0; --i) c->poly[i] = c->poly[i - 1u];   /* the ear before: a joins before e */
  c->poly[0] = (uint16_t)a; ++c->k;
  return;
 }
 flush(c);
 c->poly[0] = (uint16_t)a; c->poly[1] = (uint16_t)e; c->poly[2] = (uint16_t)b; c->k = 3;
}

/* ---- ears ---- */
/* 1: point p lies in triangle a, e, b; strict: not on its edges. */
static int in_triangle(const cut_t *c, uint32_t a, uint32_t e, uint32_t b, uint32_t p, int strict)
{
 int64_t u = orient(c, a, e, p), v = orient(c, e, b, p), t = orient(c, b, a, p);
 return strict ? u > 0 && v > 0 && t > 0 : u >= 0 && v >= 0 && t >= 0;
}
/* 1: from corner v of triangle a, e, b the direction to q lies strictly
 * inside the triangle's angle at v. */
static int into_corner(const cut_t *c, uint32_t a, uint32_t e, uint32_t b, uint32_t v, uint32_t q)
{
 int ae = orient(c, a, e, q) > 0, eb = orient(c, e, b, q) > 0, ba = orient(c, b, a, q) > 0;
 return v == a ? ae && ba : v == e ? ae && eb : eb && ba;
}
/* 1: point (px, py) / 3 lies inside the loop through `start` (even-odd);
 * on one of its walls: `on`. Scaled by 3, a triangle's centroid is exact. */
static __attribute__((noinline)) int in_loop(const cut_t *c, uint32_t start, int64_t px, int64_t py, int on)
{
 uint32_t p = start, q;
 int32_t ay = 3 * Y(c, p), by;
 int in = 0;
 do {
  int across;
  q = c->nd[p].next; by = 3 * Y(c, q);
  /* only a wall level with the point (on it, or crossing its row) counts;
   * one wholly to its left or right crosses the row there (|3y| < 2^23) */
  across = (ay > py) != (by > py);
  if (across || ay == py || by == py) {
   int32_t ax = 3 * X(c, p), bx = 3 * X(c, q);
   if (ax > px && bx > px) in ^= across;
   else if (ax >= px || bx >= px) {
    int64_t o = ((int64_t)bx - ax) * (py - ay) - ((int64_t)by - ay) * (px - ax);
    if (o == 0 && px >= (ax < bx ? ax : bx) && px <= (ax > bx ? ax : bx) && py >= (ay < by ? ay : by) && py <= (ay > by ? ay : by)) return on;
    if (across && (o > 0) == (by > ay)) in ^= 1;
   }
  }
  p = q; ay = by;
 } while (p != start);
 return in;
}
/* 0: point p does not stop the ear a, e, b (bounds x0..x1, y0..y1) at
 * this pass; 1: it does; 2: it equals a corner without entering. */
static int blocks(const cut_t *c, uint32_t a, uint32_t e, uint32_t b, uint32_t p, int pass, const int32_t *box)
{
 const node_t *nd = c->nd;
 int32_t x = X(c, p), y = Y(c, p);
 if (x < box[0] || x > box[1] || y < box[2] || y > box[3]) return 0;
 if (same(c, p, a) || same(c, p, e) || same(c, p, b)) {
  uint32_t v = same(c, p, a) ? a : same(c, p, e) ? e : b;
  return into_corner(c, a, e, b, v, nd[p].prev) || into_corner(c, a, e, b, v, nd[p].next) ? 1 : 2;
 }
 return in_triangle(c, a, e, b, p, pass);
}
/* An ear at e: e turns left and (pass 0) no other point of the ring lies
 * in its triangle or on its edges, or (pass 1) strictly inside it; a point
 * equal to a corner blocks it when one of its walls leaves that corner
 * into the triangle, and when there is one the triangle's centroid must
 * lie inside the ring (a ring that runs along itself, as two doors meeting
 * do, can close a region off the sector with walls only). Pass 2: any
 * corner that turns left. The points looked at are those of the grid
 * cells the triangle's bounds cover. */
static int is_ear(const cut_t *c, uint32_t e, int pass)
{
 const node_t *nd = c->nd;
 uint32_t a = nd[e].prev, b = nd[e].next, p, cx, cy, cx0, cx1, cy1;
 int32_t box[4];
 int touched = 0;
 if (orient(c, a, e, b) <= 0) return 0;
 if (pass >= 2) return 1;
 box[0] = box[1] = X(c, a); box[2] = box[3] = Y(c, a);
 for (p = 0; p < 2u; ++p) {
  uint32_t v = p ? b : e;
  if (X(c, v) < box[0]) box[0] = X(c, v);
  if (X(c, v) > box[1]) box[1] = X(c, v);
  if (Y(c, v) < box[2]) box[2] = Y(c, v);
  if (Y(c, v) > box[3]) box[3] = Y(c, v);
 }
 cx0 = (uint32_t)(box[0] - c->gx) >> c->shift; cx1 = (uint32_t)(box[1] - c->gx) >> c->shift;
 cy1 = (uint32_t)(box[3] - c->gy) >> c->shift;
 for (cy = (uint32_t)(box[2] - c->gy) >> c->shift; cy <= cy1; ++cy)
  for (cx = cx0; cx <= cx1; ++cx)
   for (p = c->head[cy * c->gw + cx]; p != NONE; p = nd[p].cell) {
    int r;
    if (p == a || p == e || p == b) continue;
    r = blocks(c, a, e, b, p, pass, box);
    if (r == 1) return 0;
    touched |= r;
   }
 return !touched || in_loop(c, e, (int64_t)X(c, a) + X(c, e) + X(c, b), (int64_t)Y(c, a) + Y(c, e) + Y(c, b), 0);
}
/* e out of the ring and out of its grid cell */
static void unlink_node(cut_t *c, uint32_t e)
{
 node_t *nd = c->nd;
 uint16_t *at = &c->head[((uint32_t)(Y(c, e) - c->gy) >> c->shift) * c->gw + ((uint32_t)(X(c, e) - c->gx) >> c->shift)];
 nd[nd[e].prev].next = nd[e].next; nd[nd[e].next].prev = nd[e].prev;
 while (*at != e) at = &nd[*at].cell;
 *at = nd[e].cell;
}
/* What cutting at e does: 2 an ear, 1 a corner without area removed, 0 nothing. */
static int step(cut_t *c, uint32_t e, int pass)
{
 uint32_t a = c->nd[e].prev, b = c->nd[e].next;
 int64_t o = orient(c, a, e, b);
 int repeated = same(c, e, b) || same(c, e, a);
 /* a spike: a and b on the same side of e on one line */
 int spike = o == 0 && ((int64_t)X(c, a) - X(c, e)) * ((int64_t)X(c, b) - X(c, e)) +
                       ((int64_t)Y(c, a) - Y(c, e)) * ((int64_t)Y(c, b) - Y(c, e)) > 0;
 if (repeated || spike || (o == 0 && pass >= 1)) {
  c->st->relaxed += !repeated && !spike;   /* a straight corner: no longer a corner of the cover */
  flush(c); unlink_node(c, e);
  return 1;
 }
 if (!is_ear(c, e, pass)) return 0;
 c->st->relaxed += pass == 1; c->st->forced += pass == 2;
 emit(c, a, e, b); unlink_node(c, e);
 return 2;
}
/* The ring's points by grid cell: square cells of a power of two, no more
 * cells than points or than c->cells (the work bytes left after the
 * nodes). */
static void grid(cut_t *c, uint32_t start, uint32_t count)
{
 node_t *nd = c->nd;
 int32_t x0 = X(c, start), x1 = x0, y0 = Y(c, start), y1 = y0;
 uint32_t p = start, w, h, s = 0, limit = count < c->cells ? count : c->cells, i;
 do {
  if (X(c, p) < x0) x0 = X(c, p);
  if (X(c, p) > x1) x1 = X(c, p);
  if (Y(c, p) < y0) y0 = Y(c, p);
  if (Y(c, p) > y1) y1 = Y(c, p);
  p = nd[p].next;
 } while (p != start);
 for (;; ++s) {
  w = ((uint32_t)(x1 - x0) >> s) + 1u; h = ((uint32_t)(y1 - y0) >> s) + 1u;
  if (w <= limit && h <= limit && w * h <= limit) break;
 }
 c->gx = x0; c->gy = y0; c->gw = w; c->shift = s;
 for (i = 0; i < w * h; ++i) c->head[i] = NONE;
 do {
  i = ((uint32_t)(Y(c, p) - y0) >> s) * w + ((uint32_t)(X(c, p) - x0) >> s);
  nd[p].cell = c->head[i]; c->head[i] = (uint16_t)p;
  p = nd[p].next;
 } while (p != start);
}
static void clip(cut_t *c, uint32_t e, uint32_t count)
{
 uint32_t seen = 0, back = NONE;
 int pass = 0;
 grid(c, e, count);
 while (count > 2u && !c->failed) {
  uint32_t a = c->nd[e].prev, b = c->nd[e].next;
  int r = step(c, e, pass);
  if (r) {
   /* the next ear along the cut first, then (once) the one before it:
    * both share the polygon's open edge */
   --count; seen = 0; pass = 0; back = r == 2 ? a : NONE; e = b;
   continue;
  }
  if (back != NONE) { e = back; back = NONE; continue; }
  e = b;
  if (++seen >= count) {
   seen = 0;
   if (++pass > 2) {
    /* what no ear takes: counted when it has area (a lobe turned the
     * other way, a self-crossing outline), else walls along walls */
    int64_t area = 0;
    uint32_t p = c->nd[e].next;
    for (; c->nd[p].next != e; p = c->nd[p].next) area += orient(c, e, p, c->nd[p].next);
    if (area > 0) c->st->left += count;
    c->failed |= c->strict;
    break;
   }
  }
 }
 flush(c);
}

/* ---- holes ---- */
/* 1: from a, the direction to point m lies inside the ring's angle at a. */
static int locally_inside(const cut_t *c, uint32_t a, uint32_t m)
{
 uint32_t p = c->nd[a].prev, n = c->nd[a].next;
 if (orient(c, p, a, n) >= 0) return orient(c, a, n, m) >= 0 && orient(c, a, m, p) >= 0;
 return orient(c, a, n, m) >= 0 || orient(c, a, m, p) >= 0;
}
/* The ring point the hole point m is joined to, or NONE. */
static uint32_t bridge(const cut_t *c, uint32_t start, uint32_t m)
{
 const node_t *nd = c->nd;
 int64_t mx = X(c, m), my = Y(c, m), bnum = 0, bden = 1;
 uint32_t p = start, hit = NONE, best, q;
 do {
  int64_t py = Y(c, p), qy, num, den;
  q = nd[p].next; qy = Y(c, q);
  if (py <= my && my <= qy && py < qy) {
   den = qy - py; num = X(c, p) * den + (my - py) * ((int64_t)X(c, q) - X(c, p));
   if (num >= mx * den && (hit == NONE || num * bden < bnum * den)) { hit = p; bnum = num; bden = den; }
  }
  p = q;
 } while (p != start);
 if (hit == NONE) return NONE;
 q = nd[hit].next;
 if (Y(c, hit) == my) return hit;
 if (Y(c, q) == my) return q;
 best = X(c, hit) >= X(c, q) ? hit : q;
 if (bnum == mx * bden) return best;   /* m lies on that wall */
 {
  /* points of the triangle m, crossing, best: the one nearest the ray's direction */
  int64_t by = Y(c, best) - my, tn = 0, td = 1, bx = 0;
  uint32_t r = start, pick = best;
  int s = sign(by);
  do {
   int64_t rx = X(c, r) - mx, ry = Y(c, r) - my;
   if (rx == 0 && ry == 0) return r;
   if (r != best && rx > 0 && sign(ry) * s >= 0 && orient(c, hit, q, r) >= 0 && -sign(orient(c, m, best, r)) * s >= 0 &&
       locally_inside(c, r, m)) {
    int64_t an = ry < 0 ? -ry : ry;
    if (pick == best || an * td < tn * rx || (an * td == tn * rx && rx < bx)) { pick = r; tn = an; td = rx; bx = rx; }
   }
   r = nd[r].next;
  } while (r != start);
  return pick;
 }
}

typedef struct { uint16_t start, right, outer; int8_t sign; } loop_t;

/* 1: two walls cross away from their ends (a sliding sector mid-move):
 * the floor there has corners that are no wall point. */
static __attribute__((noinline)) int apart(const cut_t *c, uint32_t a, uint32_t b, uint32_t p, uint32_t q)
{
 return sign(orient(c, a, b, p)) * sign(orient(c, a, b, q)) < 0;
}
/* Pairs of walls whose y spans overlap (open), in order of their lower y
 * (lo, order: 6n bytes of work past the walls' nodes). */
static int crossing(const cut_t *c, uint32_t n, int32_t *lo, uint16_t *order)
{
 static const uint16_t gaps[] = { 132, 57, 23, 10, 4, 1 };
 uint32_t i, j, g;
 for (i = 0; i < n; ++i) {
  uint32_t b = c->nd[i].next;
  lo[i] = Y(c, i) < Y(c, b) ? Y(c, i) : Y(c, b); order[i] = (uint16_t)i;
 }
 for (g = 0; g < sizeof(gaps) / sizeof(gaps[0]); ++g)
  for (i = gaps[g]; i < n; ++i) {
   uint16_t v = order[i];
   for (j = i; j >= gaps[g] && lo[order[j - gaps[g]]] > lo[v]; j -= gaps[g]) order[j] = order[j - gaps[g]];
   order[j] = v;
  }
 for (i = 0; i < n; ++i) {
  uint32_t u = order[i], b = c->nd[u].next;
  int32_t hi = Y(c, u) ^ Y(c, b) ^ lo[u], xl = X(c, u) < X(c, b) ? X(c, u) : X(c, b), xh = X(c, u) ^ X(c, b) ^ xl;
  for (j = i + 1u; j < n && lo[order[j]] < hi; ++j) {
   uint32_t v = order[j], d = c->nd[v].next;
   /* wall v reaches above wall u's lower end and is not wholly to one side */
   if ((Y(c, v) > lo[u] || Y(c, d) > lo[u]) && (X(c, v) >= xl || X(c, d) >= xl) && (X(c, v) <= xh || X(c, d) <= xh) &&
       apart(c, u, b, v, d) && apart(c, v, d, u, b))
    return 1;
  }
 }
 return 0;
}

/* A hole that touches the ring at a point (door panels sliding in a
 * recess share its corners): the ring node at that point whose angle the
 * hole leaves into, and in *m the hole's node there; NONE when none. A
 * bridge of no length there keeps the ring from crossing the hole's walls
 * that lie along the ring's. */
static uint32_t touch(const cut_t *c, uint32_t start, uint32_t hole, uint32_t *m)
{
 /* the first hole point (from `hole`) that has a ring point (from
  * `start`) so; only ring points within the hole's bounds are looked at */
 uint32_t h = hole, r = start, best = NONE, at = NONE;
 int32_t x0 = X(c, h), x1 = x0, y0 = Y(c, h), y1 = y0;
 do {
  if (X(c, h) < x0) x0 = X(c, h);
  if (X(c, h) > x1) x1 = X(c, h);
  if (Y(c, h) < y0) y0 = Y(c, h);
  if (Y(c, h) > y1) y1 = Y(c, h);
  h = c->nd[h].next;
 } while (h != hole);
 do {
  if (X(c, r) >= x0 && X(c, r) <= x1 && Y(c, r) >= y0 && Y(c, r) <= y1) {
   uint32_t rank = 0;
   for (h = hole; rank < best; ++rank) {
    if (same(c, r, h) && (locally_inside(c, r, c->nd[h].next) || locally_inside(c, r, c->nd[h].prev))) {
     best = rank; at = r; *m = h;
     break;
    }
    h = c->nd[h].next;
    if (h == hole) break;
   }
  }
  r = c->nd[r].next;
 } while (r != start);
 return at;
}

/* The cut of the n nodes' loops (x, y, next, prev, wall set), after
 * c->used bytes of output. */
static int32_t cut(cut_t *c, uint32_t n, uint32_t work_bytes)
{
 loop_t loop[FLAT_CUT_LOOPS];
 node_t *nd = c->nd;
 flat_cut_stats_t *st = c->st;
 uint32_t i, loops = 0, nodes = n, outers = 0;
 /* past the walls' nodes the work holds 32 bytes a hole could bridge
  * (n / 3 of them): at least 6n */
 if (crossing(c, n, (int32_t *)(void *)(nd + n), (uint16_t *)(void *)((int32_t *)(void *)(nd + n) + n))) return FLAT_CUT_CROSSING;
 /* loops: visited walls carry 0x8000 in `wall` until all are found */
 for (i = 0; i < n; ++i) {
  int64_t area = 0;
  uint32_t p = i, right = i;
  if (nd[i].wall & 0x8000u) continue;
  do {
   uint32_t q = nd[p].next;
   area += orient(c, i, p, q);
   if (X(c, p) > X(c, right) || (X(c, p) == X(c, right) && Y(c, p) < Y(c, right))) right = p;
   nd[p].wall |= 0x8000u; p = q;
  } while (p != i);
  if (!area) {
   if (c->strict) return -1;
   continue;
  }
  if (loops == FLAT_CUT_LOOPS) return -1;
  loop[loops].start = (uint16_t)i; loop[loops].right = (uint16_t)right; loop[loops].outer = NONE;
  loop[loops].sign = area > 0 ? 1 : -1; outers += area > 0;
  ++loops;
 }
 for (i = 0; i < n; ++i) nd[i].wall &= 0x7fffu;
 /* each hole to the first outer loop holding its rightmost point */
 for (i = 0; i < loops; ++i) {
  uint32_t j;
  if (loop[i].sign > 0) continue;
  ++st->holes;
  for (j = 0; j < loops; ++j)
   if (loop[j].sign > 0 && (outers == 1u || in_loop(c, loop[j].start, 3 * (int64_t)X(c, loop[i].right), 3 * (int64_t)Y(c, loop[i].right), 1))) {
    loop[i].outer = (uint16_t)j;
    break;
   }
  if (loop[i].outer == NONE) ++st->lost_holes;
 }
 if (c->strict && st->lost_holes) return -1;
 for (i = 0; i < loops; ++i) {
  uint32_t count = 0, p, j;
  if (loop[i].sign < 0) continue;
  p = loop[i].start;
  do { ++count; p = nd[p].next; } while (p != loop[i].start);
  for (;;) {
   /* the rightmost hole not yet joined */
   uint32_t h = NONE, m, b, m2, b2, hc = 0;
   for (j = 0; j < loops; ++j)
    if (loop[j].sign < 0 && loop[j].outer == i &&
        (h == NONE || X(c, loop[j].right) > X(c, loop[h].right) ||
         (X(c, loop[j].right) == X(c, loop[h].right) && Y(c, loop[j].right) < Y(c, loop[h].right)))) h = j;
   if (h == NONE) break;
   loop[h].outer = NONE;
   m = loop[h].right;
   b = touch(c, loop[i].start, loop[h].start, &m);
   if (b == NONE) b = bridge(c, loop[i].start, m = loop[h].right);
   if (b == NONE) {
    if (c->strict) return -1;
    ++st->lost_holes;
    continue;
   }
   p = m;
   do { ++hc; p = nd[p].next; } while (p != m);
   m2 = nodes++; b2 = nodes++;
   nd[m2] = nd[m]; nd[b2] = nd[b];
   /* b -> m ... (the hole) ... -> m2 -> b2 -> b's old next */
   nd[m2].prev = nd[m].prev; nd[nd[m].prev].next = (uint16_t)m2;
   nd[b2].next = nd[b].next; nd[nd[b].next].prev = (uint16_t)b2;
   nd[m2].next = (uint16_t)b2; nd[b2].prev = (uint16_t)m2;
   nd[b].next = (uint16_t)m; nd[m].prev = (uint16_t)b;
   count += hc + 2u;
  }
  /* the grid in what the nodes left (at least the 32 bytes of a hole
   * fewer than n / 3 can have: a sector has an outer loop) */
  c->head = (uint16_t *)(void *)(nd + nodes); c->cells = (work_bytes - 16u * nodes) / 2u;
  clip(c, loop[i].start, count);
  if (c->failed || (c->strict && st->forced)) return -1;
 }
 return (int32_t)c->used;
}

static void begin(cut_t *c, void *out, uint32_t room, int wide, void *work, flat_cut_stats_t *st)
{
 c->nd = work; c->out = out; c->room = room; c->used = 0; c->wide = wide; c->failed = 0; c->strict = 0; c->k = 0; c->st = st;
 st->polygons = st->triangles = st->holes = st->lost_holes = st->relaxed = st->forced = st->left = 0;
}

int32_t flat_cut(const walltype *w, int32_t first, uint32_t n, int wide, void *out, uint32_t room,
                 void *work, uint32_t work_bytes, flat_cut_stats_t *st)
{
 flat_cut_stats_t dummy;
 cut_t c;
 node_t *nd = work;
 uint32_t i;
 begin(&c, out, room, wide, work, st ? st : &dummy);
 if (n < 3u || n >= 0x8000u || work_bytes < flat_cut_work(n)) return -1;
 for (i = 0; i < n; ++i) nd[i].prev = NONE;
 for (i = 0; i < n; ++i) {
  int32_t p = w[i].point2 - first;
  if (p < 0 || (uint32_t)p >= n || nd[p].prev != NONE) return -1;
  nd[i].next = (uint16_t)p; nd[p].prev = (uint16_t)i; nd[i].wall = (uint16_t)i; nd[i].x = w[i].x; nd[i].y = w[i].y;
 }
 return cut(&c, n, work_bytes);
}

/* ---- keeping a cover ---- */
static uint32_t entry(const void *list, int wide, uint32_t at)
{
 return wide ? ((const uint16_t *)list)[at] : ((const uint8_t *)list)[at];
}
/* 1: the polygon of `count` corners at entry `at` is convex and turned
 * the right way over the walls' points (straight corners allowed). */
static int fits(const walltype *w, const void *list, int wide, uint32_t at, uint32_t count)
{
 int32_t x[FLAT_CUT_CORNERS], y[FLAT_CUT_CORNERS];
 uint32_t k;
 if (count > FLAT_CUT_CORNERS) return 0;
 for (k = 0; k < count; ++k) {
  const walltype *p = &w[entry(list, wide, at + k)];
  x[k] = p->x; y[k] = p->y;
 }
 for (k = 0; k < count; ++k) {
  uint32_t a = k ? k - 1u : count - 1u, b = k + 1u < count ? k + 1u : 0u;
  if (((int64_t)x[k] - x[a]) * ((int64_t)y[b] - y[a]) - ((int64_t)y[k] - y[a]) * ((int64_t)x[b] - x[a]) < 0) return 0;
  if (k >= 1u && b > k && ((int64_t)x[k] - x[0]) * ((int64_t)y[b] - y[0]) - ((int64_t)y[k] - y[0]) * ((int64_t)x[b] - x[0]) < 0)
   return 0;
 }
 return 1;
}

/* The region of the marked polygons, whose boundary is the m edges: out
 * receives the polygons not marked, then the region's cut. */
static int32_t region(cut_t *c, const walltype *w, uint32_t n, const void *old, uint32_t entries, const uint8_t *mark,
                      const uint16_t *edge, uint32_t m, uint32_t work_bytes)
{
 node_t *nd = c->nd;
 uint32_t at, p, count, i, j, width = c->wide ? 2u : 1u;
 for (at = p = 0; at < entries; at += count + 1u, ++p) {
  count = entry(old, c->wide, at);
  if (mark[p]) continue;
  if (c->used + (count + 1u) * width > c->room) return -1;
  __builtin_memcpy(c->out + c->used, (const uint8_t *)old + at * width, (count + 1u) * width);
  c->used += (count + 1u) * width;
 }
 if (m < 3u || work_bytes < flat_cut_work(m)) return -1;
 /* node j: edge j's first point; its next the one edge leaving its
  * second point (none, or two: not one boundary) */
 for (j = 0; j < m; ++j) nd[j].prev = NONE;
 for (j = 0; j < m; ++j) {
  uint32_t next = NONE;
  for (i = 0; i < m; ++i)
   if (edge[2u * i] == edge[2u * j + 1u]) {
    if (next != NONE) return -1;
    next = i;
   }
  if (next == NONE || nd[next].prev != NONE || edge[2u * j] >= n) return -1;
  nd[j].next = (uint16_t)next; nd[next].prev = (uint16_t)j; nd[j].wall = edge[2u * j];
  nd[j].x = w[edge[2u * j]].x; nd[j].y = w[edge[2u * j]].y;
 }
 return cut(c, m, work_bytes);
}

int32_t flat_keep(const walltype *w, uint32_t n, int wide, const void *old, uint32_t entries, void *out, uint32_t room,
                  uint32_t moved, uint32_t shift, void *work, uint32_t work_bytes, flat_cut_stats_t *st)
{
 flat_cut_stats_t dummy;
 cut_t c;
 uint32_t at, p, polys = 0, count, k, e, i, round, top;
 uint8_t *mark;
 uint16_t *edge;
 int32_t r = -1;
 int any = 0;
 if (!st) st = &dummy;
 for (at = 0; at < entries; at += entry(old, wide, at) + 1u) ++polys;
 /* at the top of the work: a mark per polygon (1: in the region), under
  * it the region's edges (u, v), under them the nodes and the cut's work */
 if (n >= 0x8000u || work_bytes < polys + 4u * FLAT_KEEP_EDGES + 4u) return -1;
 mark = (uint8_t *)work + work_bytes - polys;
 top = (work_bytes - polys - 4u * FLAT_KEEP_EDGES) & ~3u;
 edge = (uint16_t *)(void *)((uint8_t *)work + top);
 for (at = p = 0; at < entries; at += count + 1u, ++p) {
  count = entry(old, wide, at);
  /* a polygon with no corner in a block of walls that moved fits as it did */
  for (k = 0; k < count && !((moved >> (entry(old, wide, at + 1u + k) >> shift)) & 1u); ++k) {}
  mark[p] = (uint8_t)(k < count && !fits(w, old, wide, at + 1u, count));
  any |= mark[p];
 }
 if (!any) return FLAT_CUT_KEPT;
 if (!room) return -1;
 /* the failing polygons' region cut again; when it is no boundary of
  * loops the cut takes whole, the polygons along it join it (twice) */
 for (round = 0; round < 3u; ++round) {
  /* the marked polygons' edges; a diagonal between two of them cancels */
  for (at = p = e = 0; at < entries; at += count + 1u, ++p) {
   count = entry(old, wide, at);
   if (!mark[p]) continue;
   for (k = 0; k < count; ++k) {
    uint16_t u = (uint16_t)entry(old, wide, at + 1u + k), v = (uint16_t)entry(old, wide, at + 1u + (k + 1u) % count);
    for (i = 0; i < e && !(edge[2u * i] == v && edge[2u * i + 1u] == u); ++i) {}
    if (i < e) { --e; edge[2u * i] = edge[2u * e]; edge[2u * i + 1u] = edge[2u * e + 1u]; continue; }
    if (e == FLAT_KEEP_EDGES) return -1;
    edge[2u * e] = u; edge[2u * e + 1u] = v; ++e;
   }
  }
  begin(&c, out, room, wide, work, st);
  c.strict = 1;
  r = region(&c, w, n, old, entries, mark, edge, e, top);
  if (r >= 0) return r;
  for (at = p = 0; at < entries; at += count + 1u, ++p) {
   count = entry(old, wide, at);
   for (k = 0; k < count && !mark[p]; ++k) {
    uint16_t u = (uint16_t)entry(old, wide, at + 1u + k), v = (uint16_t)entry(old, wide, at + 1u + (k + 1u) % count);
    for (i = 0; i < e; ++i) if (edge[2u * i] == v && edge[2u * i + 1u] == u) mark[p] = 1;
   }
  }
 }
 return r;
}
