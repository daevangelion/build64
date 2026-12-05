/* SPDX-License-Identifier: MIT */
/* A sector's floor and ceiling polygons over its live wall points
 * (engine/render/flatcut.c; docs/design/render.md section 3.1). No
 * dependency but the wall record: host tests link it alone. */
#ifndef B64_FLATCUT_H
#define B64_FLATCUT_H
#include <stdint.h>
#include "b64/build.h"
/* Most loops of a sector the cut takes (more: it refuses the sector). */
#define FLAT_CUT_LOOPS 64u
/* Most corners of a polygon it writes (n64-map.md section 1). */
#define FLAT_CUT_CORNERS 10u
/* Work bytes for a sector of n walls: a node per wall and two per bridged
 * hole (a hole has at least three walls), 16 bytes each. */
static inline uint32_t flat_cut_work(uint32_t n) { return 16u * (n + 2u * (n / 3u)); }
/* Output bytes that always suffice for n walls: a triangle (4 entries) per
 * node, entries of `width` bytes. */
static inline uint32_t flat_cut_room(uint32_t n, uint32_t width) { return 4u * (n + 2u * (n / 3u)) * width; }
typedef struct {
 uint32_t polygons, triangles, holes;
 uint32_t lost_holes;   /* holes no outer loop holds or no bridge reaches */
 uint32_t relaxed;      /* ears taken with a point on their edge, or straight corners dropped */
 uint32_t forced;       /* ears taken over another point (a self-crossing outline) */
 uint32_t left;         /* corners left when no ear was found at all */
} flat_cut_stats_t;
/* flat_cut's answer for an outline whose walls cross away from their ends:
 * no cover with wall points only is exact (Main's decision: the caller
 * draws the cooked polygons). */
#define FLAT_CUT_CROSSING (-2)
/* The sector whose n walls are w[0..n-1] (w[i].point2 - first: the wall
 * that follows wall i): its outline minus its holes as they are now,
 * covered by convex polygons in the map's polygon format (a corner count
 * 3..FLAT_CUT_CORNERS, then that many wall numbers relative to w), each
 * positively oriented, every corner a wall point, no point a corner twice,
 * starting at a corner that turns. Entries are u8, or u16 with `wide`.
 * Returns the bytes written to out (at most room), FLAT_CUT_CROSSING, or
 * -1: a point2 outside the sector or shared, more than FLAT_CUT_LOOPS
 * loops, work too small, or out too small. `st` (may be NULL) receives
 * what was done. */
int32_t flat_cut(const walltype *w, int32_t first, uint32_t n, int wide, void *out, uint32_t room,
                 void *work, uint32_t work_bytes, flat_cut_stats_t *st);
/* flat_keep's answer when every polygon of the list still fits. */
#define FLAT_CUT_KEPT (-3)
/* Most corners of failing polygons flat_keep cuts again (their edges are
 * paired in quadratic time); more: -1, the caller cuts the sector. */
#define FLAT_KEEP_EDGES 256u
/* A cover of the sector (its n walls w[0..n-1], flat_cut's format,
 * `entries` entries at `old`) kept over the walls as they are now. A
 * polygon still convex and turned the right way keeps covering what it
 * did; the polygons' boundaries sum to the walls (their diagonals cancel),
 * so with every one turned the right way the number over a point is the
 * walls' winding number there: the outline minus its holes, exactly.
 * Every polygon fits: FLAT_CUT_KEPT. Else, room 0: -1 (only the test; a
 * list that is no exact sum of the walls must not be repaired). Else the
 * failing ones' region (the edges of theirs no other failing one shares:
 * walls and diagonals to the polygons kept) is cut as flat_cut cuts a
 * sector, every loop whole (no hole without a bridge, no corner left, no
 * ear forced): out receives the kept polygons, then the region's; returns
 * its bytes, or -1 or
 * FLAT_CUT_CROSSING when the region is not one boundary of non-crossing
 * loops (the caller cuts the sector); when it is not, the polygons along
 * its edges join it, twice at most. moved: bit b set when walls b << shift
 * to (b + 1) << shift - 1 may have moved since the list last fitted
 * ((n - 1) >> shift < 32; all: 0xffffffff, 31): a polygon with no corner
 * there is not tested. Work: flat_cut_work(e) + 4 * FLAT_KEEP_EDGES + 4
 * bytes and one a polygon, for e corners of the failing region. */
int32_t flat_keep(const walltype *w, uint32_t n, int wide, const void *old, uint32_t entries, void *out, uint32_t room,
                  uint32_t moved, uint32_t shift, void *work, uint32_t work_bytes, flat_cut_stats_t *st);
#endif
