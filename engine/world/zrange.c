/* SPDX-License-Identifier: MIT */
/* getzrange (docs/specs/build-collision-zrange.md). */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

typedef struct {
 int32_t x, y, z, xmin, xmax, ymin, ymax;
 uint32_t wallmask;
 int32_t *ceilz, *ceilhit, *florz, *florhit;
 world_sectlist_t *list;
} zrange_t;

/* One wall of a listed sector (build-collision-zrange.md). */
static inline void zrange_wall(const zrange_t *q, const walltype *w)
{
 const walltype *p2;
 const sectortype *k;
 int32_t x1, y1, x2, y2, dx, dy, a, b, cz, fz;
 if (w->nextsector < 0) return;
 p2 = &wall[w->point2];
 x1 = w->x; y1 = w->y; x2 = p2->x; y2 = p2->y;
 if ((x1 < q->xmin && x2 < q->xmin) || (x1 > q->xmax && x2 > q->xmax)) return;
 if ((y1 < q->ymin && y2 < q->ymin) || (y1 > q->ymax && y2 > q->ymax)) return;
 dx = w_sub(x2, x1); dy = w_sub(y2, y1);
 if (w_mul(dx, w_sub(q->y, y1)) < w_mul(w_sub(q->x, x1), dy)) return;
 a = w_mul(dx, w_sub(dx > 0 ? q->ymin : q->ymax, y1));
 b = w_mul(dy, w_sub(dy > 0 ? q->xmax : q->xmin, x1));
 if (a >= b) return;
 if (w->cstat & q->wallmask) return;
 k = &sector[w->nextsector];
 if (!(k->ceilingstat & CSTAT_SECTOR_PARALLAX) && q->z <= w_add(k->ceilingz, 768)) return;
 if (!(k->floorstat & CSTAT_SECTOR_PARALLAX) && q->z >= w_sub(k->floorz, 768)) return;
 world_sectlist_add(q->list, w->nextsector);
 if ((x1 < w_add(q->xmin, 1024) && x2 < w_add(q->xmin, 1024)) || (x1 > w_sub(q->xmax, 1024) && x2 > w_sub(q->xmax, 1024))) return;
 if ((y1 < w_add(q->ymin, 1024) && y2 < w_add(q->ymin, 1024)) || (y1 > w_sub(q->ymax, 1024) && y2 > w_sub(q->ymax, 1024))) return;
 a = dx > 0 ? w_add(a, w_mul(dx, 1024)) : w_sub(a, w_mul(dx, 1024));
 b = dy > 0 ? w_sub(b, w_mul(dy, 1024)) : w_add(b, w_mul(dy, 1024));
 if (a >= b) return;
 getzsofslope(w->nextsector, q->x, q->y, &cz, &fz);
 if (cz > *q->ceilz) { *q->ceilz = cz; *q->ceilhit = 16384 + w->nextsector; }
 if (fz < *q->florz) { *q->florz = fz; *q->florhit = 16384 + w->nextsector; }
}

void getzrange(int32_t x, int32_t y, int32_t z, int16_t sectnum, int32_t *ceilz, int32_t *ceilhit,
 int32_t *florz, int32_t *florhit, int32_t walldist, uint32_t cliptype)
{
 world_sectlist_t list;
 zrange_t q;
 const int16_t *links;
 uint32_t wallmask = cliptype & 65535u, sprmask = cliptype >> 16;
 int32_t extent, xmin, xmax, ymin, ymax, at;
 if (!world_sector_ok(sectnum)) {
  if (sectnum >= 0) build_domain_fault("getzrange");
  *ceilz = INT32_MIN; *ceilhit = -1; *florz = INT32_MAX; *florhit = -1;
  return;
 }
 getzsofslope(sectnum, x, y, ceilz, florz);
 *ceilhit = *florhit = 16384 + sectnum;
 extent = w_add(walldist, 1025);
 xmin = w_sub(x, extent); xmax = w_add(x, extent); ymin = w_sub(y, extent); ymax = w_add(y, extent);
 world_sectlist_start(&list, sectnum);
 q.x = x; q.y = y; q.z = z; q.xmin = xmin; q.xmax = xmax; q.ymin = ymin; q.ymax = ymax; q.wallmask = wallmask;
 q.ceilz = ceilz; q.ceilhit = ceilhit; q.florz = florz; q.florhit = florhit; q.list = &list;
 /* Walls whose x or y range misses the box are rejected by its test: a
  * gridded sector visits only the others, in index order (cache.c). */
 for (at = 0; at < list.count; ++at) {
  int32_t s = list.at[at];
  const walltype *w;
  world_walls_t it;
  uint32_t bits[WORLD_BAND_WORDS];
  world_walls_start(&it, s, bits, world_grid_walls(s, xmin, xmax, ymin, ymax, bits));
  while ((w = world_walls_next(&it))) zrange_wall(&q, w);
 }
 if (!sprmask) return;
 /* Sprites of a passive status fail the mask (sprites.c). */
 links = world_walk_links(sprmask);
 for (at = 0; at < list.count; ++at) {
  int32_t i;
#if WORLD_VERIFY
  if (links != nextspritesect) world_side_check(list.at[at], sprmask, "getzrange");
#endif
  for (i = world_walk_first(list.at[at], links); i >= 0; i = links[i]) {
   const spritetype *p = &sprite[i];
   int32_t under, top;
   if (!(p->cstat & sprmask)) continue;
   switch (p->cstat & CSTAT_SPRITE_ALIGNMENT) {
   case CSTAT_SPRITE_ALIGNMENT_FACING: {
    int32_t reach = w_add(w_add(walldist, w_shl(p->clipdist, 2)), 1);
    if (w_abs(w_sub(p->x, x)) > reach || w_abs(w_sub(p->y, y)) > reach) continue;
    world_sprite_zrange(p, &top, &under);
    break;
   }
   case CSTAT_SPRITE_ALIGNMENT_WALL: {
    vec2_t e1, e2;
    world_wallsprite_ends(p, &e1, &e2);
    if (!clipinsideboxline(x, y, e1.x, e1.y, e2.x, e2.y, w_add(walldist, 1))) continue;
    world_sprite_zrange(p, &top, &under);
    break;
   }
   case CSTAT_SPRITE_ALIGNMENT_FLOOR: {
    vec2_t q[4];
    int32_t margin, gx, gy;
    if ((p->cstat & CSTAT_SPRITE_ONE_SIDED) && (z > p->z) == !(p->cstat & CSTAT_SPRITE_YFLIP)) continue;
    world_floorsprite_corners(p, q);
    margin = w_add(walldist, 4);
    gx = mulscale14(sintable[(p->ang + 256) & 2047], margin);
    gy = mulscale14(sintable[(p->ang - 256) & 2047], margin);
    q[0].x = w_add(w_sub(q[0].x, x), gx); q[0].y = w_add(w_sub(q[0].y, y), gy);
    q[1].x = w_sub(w_sub(q[1].x, x), gy); q[1].y = w_add(w_sub(q[1].y, y), gx);
    q[2].x = w_sub(w_sub(q[2].x, x), gx); q[2].y = w_sub(w_sub(q[2].y, y), gy);
    q[3].x = w_add(w_sub(q[3].x, x), gy); q[3].y = w_sub(w_sub(q[3].y, y), gx);
    if (!world_quad(q)) continue;
    top = under = p->z;
    break;
   }
   default:
    /* Alignment 48: no candidate; outside the domain except in the 3D Realms variant (sw-sim.md 3.3). */
    if (!(world_3dr & WORLD_3DR_ALIGN48)) build_domain_fault("getzrange");
    continue;
   }
   if (z > under && under > *ceilz) { *ceilz = under; *ceilhit = 49152 + i; }
   if (z < top && top < *florz) { *florz = top; *florhit = 49152 + i; }
  }
 }
}
