/* SPDX-License-Identifier: MIT */
/* hitscan, cansee, neartag (docs/specs/build-collision-hitscan.md). */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

vec2_t hitscangoal = { (1 << 29) - 1, (1 << 29) - 1 };

typedef struct {
 const vec3_t *from;
 int32_t vx, vy, vz;
 hitdata_t *hit;
} scan_t;

static inline int32_t manhattan(const scan_t *scan, int32_t x, int32_t y)
{ return w_add(w_abs(w_sub(x, scan->from->x)), w_abs(w_sub(y, scan->from->y))); }

static inline void scan_hit(const scan_t *scan, int32_t sect, int32_t wallnum, int32_t spritenum, int32_t x, int32_t y, int32_t z)
{
 hitdata_t *hit = scan->hit;
 hit->sect = (int16_t)sect; hit->wall = (int16_t)wallnum; hit->sprite = (int16_t)spritenum;
 hit->x = x; hit->y = y; hit->z = z;
}

/* Floor (how = 1) or ceiling (how = -1) of sector s. Returns 0 when the
 * rest of the sector is to be abandoned (sloped surface on a first wall of
 * zero length). */
static int scan_surface(const scan_t *scan, int32_t s, int32_t how)
{
 const sectortype *sec = &sector[s];
 const vec3_t *sv = scan->from;
 uint16_t stat = how > 0 ? sec->floorstat : sec->ceilingstat;
 int32_t zf = how > 0 ? sec->floorz : sec->ceilingz, i, t, x, y, z;
 if (!(stat & CSTAT_SECTOR_SLOPE)) {
  if (w_mul(how, scan->vz) <= 0 || w_mul(how, sv->z) > w_mul(how, zf)) return 1;
  i = w_sub(zf, sv->z);
  if ((w_abs(i) >> 1) >= w_abs(scan->vz)) return 1;
  t = divscale30(i, scan->vz);
  z = zf;
 } else {
  const walltype *w = &wall[sec->wallptr], *p2 = &wall[w->point2];
  int32_t dx = w_sub(p2->x, w->x), dy = w_sub(p2->y, w->y);
  int32_t heinum = how > 0 ? sec->floorheinum : sec->ceilingheinum;
  int32_t root = ksqrt(w_hyp2(dx, dy)), q, ex, ey, j;
  if (root == 0) return 0;
  q = divscale15(heinum, root);
  ex = w_mul(dx, q); ey = w_mul(dy, q);
  j = w_sub(w_shl(scan->vz, 8), dmulscale15(ex, scan->vy, w_neg(ey), scan->vx));
  i = w_add(w_shl(w_sub(zf, sv->z), 8), dmulscale15(ex, w_sub(sv->y, w->y), w_neg(ey), w_sub(sv->x, w->x)));
  if (j == 0 || w_differ(i, j) || (w_abs(i) >> 1) >= w_abs(j)) return 1;
  t = divscale30(i, j);
  z = w_add(sv->z, mulscale30(scan->vz, t));
 }
 x = w_add(sv->x, mulscale30(scan->vx, t));
 y = w_add(sv->y, mulscale30(scan->vy, t));
 if (manhattan(scan, x, y) < manhattan(scan, scan->hit->x, scan->hit->y) && inside(x, y, (int16_t)s) == 1)
  scan_hit(scan, s, -1, -1, x, y, z);
 return 1;
}

static void scan_sprite(const scan_t *scan, int32_t s, int32_t i)
{
 const spritetype *p = &sprite[i];
 const vec3_t *sv = scan->from;
 hitdata_t *hit = scan->hit;
 switch (p->cstat & CSTAT_SPRITE_ALIGNMENT) {
 case CSTAT_SPRITE_ALIGNMENT_FACING: {
  vec3_t point;
  if (world_face_test(sv->x, sv->y, sv->z, scan->vx, scan->vy, scan->vz, p, hit->x, hit->y, 0, &point))
   scan_hit(scan, s, -1, i, point.x, point.y, point.z);
  return;
 }
 case CSTAT_SPRITE_ALIGNMENT_WALL: {
  vec2_t e1, e2;
  int32_t x, y, z, ztop, zbot, q[2];
  world_wallsprite_ends(p, &e1, &e2);
  if ((p->cstat & CSTAT_SPRITE_ONE_SIDED) &&
      w_mul(w_sub(e1.x, sv->x), w_sub(e2.y, sv->y)) < w_mul(w_sub(e2.x, sv->x), w_sub(e1.y, sv->y))) return;
  if (!world_rintersect(sv->x, sv->y, sv->z, scan->vx, scan->vy, scan->vz, e1.x, e1.y, e2.x, e2.y, &x, &y, &z, q)) return;
  if (manhattan(scan, x, y) > manhattan(scan, hit->x, hit->y)) return;
  world_sprite_zrange(p, &ztop, &zbot);
  if (ztop < z && z < zbot) scan_hit(scan, s, -1, i, x, y, z);
  return;
 }
 case CSTAT_SPRITE_ALIGNMENT_FLOOR: {
  vec2_t q[4];
  int32_t rise = w_sub(p->z, sv->z), x, y, k;
  if (scan->vz == 0 || w_differ(rise, scan->vz)) return;
  if ((p->cstat & CSTAT_SPRITE_ONE_SIDED) && (sv->z > p->z) == !(p->cstat & CSTAT_SPRITE_YFLIP)) return;
  x = w_add(sv->x, scale(rise, scan->vx, scan->vz));
  y = w_add(sv->y, scale(rise, scan->vy, scan->vz));
  if (manhattan(scan, x, y) > manhattan(scan, hit->x, hit->y)) return;
  world_floorsprite_corners(p, q);
  for (k = 0; k < 4; ++k) { q[k].x = w_sub(q[k].x, x); q[k].y = w_sub(q[k].y, y); }
  if (world_quad(q)) scan_hit(scan, s, -1, i, x, y, p->z);
  return;
 }
 default:
  build_domain_fault("hitscan"); /* alignment 48 is not specified: never hit */
 }
}

/* Wall w of listed sector s against the scan. */
static inline void scan_wall(const scan_t *scan, world_sectlist_t *list, int32_t s, const walltype *w, uint32_t wallmask)
{
 const vec3_t *sv = scan->from;
 const walltype *p2 = &wall[w->point2];
 int32_t x, y, z, cz, fz, q[2];
 if (w_mul(w_sub(w->x, sv->x), w_sub(p2->y, sv->y)) < w_mul(w_sub(p2->x, sv->x), w_sub(w->y, sv->y))) return;
 if (!world_rintersect(sv->x, sv->y, sv->z, scan->vx, scan->vy, scan->vz, w->x, w->y, p2->x, p2->y, &x, &y, &z, q)) return;
 if (manhattan(scan, x, y) >= manhattan(scan, scan->hit->x, scan->hit->y)) return;
 if (w->nextsector < 0 || (w->cstat & wallmask)) { scan_hit(scan, s, (int32_t)(w - wall), -1, x, y, z); return; }
 getzsofslope(w->nextsector, x, y, &cz, &fz);
 if (z <= cz || z >= fz) { scan_hit(scan, s, (int32_t)(w - wall), -1, x, y, z); return; }
 world_sectlist_add(list, w->nextsector);
}

int32_t hitscan(const vec3_t *sv, int16_t sectnum, int32_t vx, int32_t vy, int32_t vz,
 hitdata_t *hitinfo, uint32_t cliptype)
{
 world_sectlist_t list;
 scan_t scan;
 const int16_t *links = world_walk_links(cliptype >> 16);
 uint32_t wallmask = cliptype & 65535u, sprmask = cliptype >> 16;
 int32_t at;
 hitinfo->sect = hitinfo->wall = hitinfo->sprite = -1;
 if (!world_sector_ok(sectnum)) {
  if (sectnum >= 0) build_domain_fault("hitscan");
  return -1;
 }
 hitinfo->x = hitscangoal.x; hitinfo->y = hitscangoal.y;
 scan.from = sv; scan.vx = vx; scan.vy = vy; scan.vz = vz; scan.hit = hitinfo;
 world_sectlist_start(&list, sectnum);
 /* A wall the ray meets has a point at or beyond the start in the ray's
  * direction whenever rintersect cannot wrap: a gridded sector visits only
  * those walls, in index order (cache.c). */
 for (at = 0; at < list.count; ++at) {
  int32_t s = list.at[at], i, words;
  const walltype *w;
  world_walls_t it;
  uint32_t bits[WORLD_BAND_WORDS];
  if (!scan_surface(&scan, s, -1) || !scan_surface(&scan, s, 1)) continue;
  words = world_grid_line(s, sv->x, sv->y, vx, vy, 1, bits);
  world_walls_start(&it, s, bits, words);
  while ((w = world_walls_next(&it))) scan_wall(&scan, &list, s, w, wallmask);
#if WORLD_VERIFY
  for (i = 0, w = &wall[sector[s].wallptr]; words >= 0 && i < sector[s].wallnum; ++i, ++w) {
   const walltype *p2 = &wall[w->point2];
   int32_t x, y, z;
   if (!(bits[i >> 5] & (1u << (i & 31))) &&
       rintersect(sv->x, sv->y, sv->z, vx, vy, vz, w->x, w->y, p2->x, p2->y, &x, &y, &z) != -1) world_verify_fail(s, "ray selection");
  }
#endif
  if (!sprmask) continue;
  /* Sprites of a passive status fail the mask (sprites.c). */
#if WORLD_VERIFY
  if (links != nextspritesect) world_side_check(s, sprmask, "hitscan");
#endif
  for (i = world_walk_first(s, links); i >= 0; i = links[i])
   if (sprite[i].cstat & sprmask) scan_sprite(&scan, s, i);
 }
 return 0;
}

typedef struct {
 int32_t x1, y1, z1, x21, y21, z21;
 uint32_t wallmask;
 world_sectlist_t *list;
} sight_t;

/* 1 when the sight line crosses wall w, with the test's denominator and
 * the line's parameter numerator. */
static inline int sight_crosses(const sight_t *q, const walltype *w, int32_t *bot, int32_t *tb)
{
 const walltype *p2 = &wall[w->point2];
 int32_t x31 = w_sub(w->x, q->x1), y31 = w_sub(w->y, q->y1);
 int32_t x34 = w_sub(w->x, p2->x), y34 = w_sub(w->y, p2->y), ta;
 *bot = w_sub(w_mul(q->y21, x34), w_mul(q->x21, y34));
 if (*bot <= 0) return 0;
 ta = w_sub(w_mul(q->y21, x31), w_mul(q->x21, y31));
 if ((uint32_t)ta >= (uint32_t)*bot) return 0;
 *tb = w_sub(w_mul(y31, x34), w_mul(x31, y34));
 return (uint32_t)*tb < (uint32_t)*bot;
}

/* Wall w of listed sector s: 1 when it blocks the sight line; a crossed
 * opening adds its sector to the list. */
static inline int sight_wall(const sight_t *q, int32_t s, const walltype *w)
{
 int32_t bot, tb, t, cx, cy, cz, ceil, flor;
 if (!sight_crosses(q, w, &bot, &tb)) return 0;
 if (w->nextsector < 0 || (w->cstat & q->wallmask)) return 1;
 t = divscale24(tb, bot);
 cx = w_add(q->x1, mulscale24(q->x21, t)); cy = w_add(q->y1, mulscale24(q->y21, t)); cz = w_add(q->z1, mulscale24(q->z21, t));
 getzsofslope((int16_t)s, cx, cy, &ceil, &flor);
 if (cz <= ceil || cz >= flor) return 1;
 getzsofslope(w->nextsector, cx, cy, &ceil, &flor);
 if (cz <= ceil || cz >= flor) return 1;
 world_sectlist_add(q->list, w->nextsector);
 return 0;
}

int32_t world_cansee(int32_t x1, int32_t y1, int32_t z1, int16_t sect1,
 int32_t x2, int32_t y2, int32_t z2, int16_t sect2, uint32_t wallmask)
{
 world_sectlist_t list;
 sight_t q;
 int32_t at;
 if (sect1 < 0 || sect2 < 0) return 0;
 if (!world_sector_ok(sect1) || !world_sector_ok(sect2)) { build_domain_fault("cansee"); return 0; }
 if (x1 == x2 && y1 == y2) return sect1 == sect2;
 q.x1 = x1; q.y1 = y1; q.z1 = z1;
 q.x21 = w_sub(x2, x1); q.y21 = w_sub(y2, y1); q.z21 = w_sub(z2, z1);
 q.wallmask = wallmask; q.list = &list;
 world_sectlist_start(&list, sect1);
 /* A wall the line crosses meets the line's bounding box whenever the
  * test's products cannot wrap: a gridded sector visits only those walls,
  * in index order (cache.c). */
 for (at = 0; at < list.count; ++at) {
  int32_t s = list.at[at], words;
  const walltype *w;
  world_walls_t it;
  uint32_t bits[WORLD_BAND_WORDS];
  words = world_grid_line(s, x1, y1, q.x21, q.y21, 0, bits);
  world_walls_start(&it, s, bits, words);
  while ((w = world_walls_next(&it))) if (sight_wall(&q, s, w)) return 0;
#if WORLD_VERIFY
  {
   int32_t i, bot, tb;
   for (i = 0, w = &wall[sector[s].wallptr]; words >= 0 && i < sector[s].wallnum; ++i, ++w)
    if (!(bits[i >> 5] & (1u << (i & 31))) && sight_crosses(&q, w, &bot, &tb)) world_verify_fail(s, "sight selection");
  }
#endif
 }
 for (at = 0; at < list.count; ++at) if (list.at[at] == sect2) return 1;
 return 0;
}

int32_t cansee(int32_t x1, int32_t y1, int32_t z1, int16_t sect1,
 int32_t x2, int32_t y2, int32_t z2, int16_t sect2)
{ return world_cansee(x1, y1, z1, sect1, x2, y2, z2, sect2, CSTAT_WALL_1WAY); }

static inline int tagged(int32_t lotag, int32_t hitag, uint8_t tagsearch)
{ return ((tagsearch & 1) && lotag) || ((tagsearch & 2) && hitag); }

void neartag(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int16_t ange,
 int16_t *neartagsector, int16_t *neartagwall, int16_t *neartagsprite, int32_t *neartaghitdist,
 int32_t neartagrange, uint8_t tagsearch, int32_t (*skip_sprite)(int32_t spritenum))
{
 world_sectlist_t list;
 int32_t c = sintable[(ange + 512) & 2047], s = sintable[ange & 2047];
 int32_t vx = mulscale14(c, neartagrange), vy = mulscale14(s, neartagrange);
 int32_t ex = w_add(xs, vx), ey = w_add(ys, vy), ez = 0, at;
 *neartagsector = *neartagwall = *neartagsprite = -1;
 *neartaghitdist = 0;
 if (sectnum < 0 || !(tagsearch & 3)) return;
 if (!world_sector_ok(sectnum)) { build_domain_fault("neartag"); return; }
 world_sectlist_start(&list, sectnum);
 for (at = 0; at < list.count; ++at) {
  int32_t sect = list.at[at], i;
  const walltype *w = &wall[sector[sect].wallptr], *end = w + sector[sect].wallnum;
  for (; w < end; ++w) {
   const walltype *p2 = &wall[w->point2];
   int32_t n = w->nextsector, ix, iy, iz;
   int gs = n >= 0 && tagged(sector[n].lotag, sector[n].hitag, tagsearch);
   int gw = tagged(w->lotag, w->hitag, tagsearch);
   if (!gs && !gw && n < 0) continue;
   if (((int64_t)w->x - xs) * ((int64_t)p2->y - ys) < ((int64_t)p2->x - xs) * ((int64_t)w->y - ys)) continue;
   if (!lintersect(xs, ys, zs, ex, ey, ez, w->x, w->y, p2->x, p2->y, &ix, &iy, &iz)) continue;
   if (gs || gw) {
    if (gs) *neartagsector = (int16_t)n;
    if (gw) *neartagwall = (int16_t)(w - wall);
    *neartaghitdist = dmulscale14(w_sub(ix, xs), c, w_sub(iy, ys), s);
    ex = ix; ey = iy; ez = iz;
   }
   if (n >= 0) world_sectlist_add(&list, (int16_t)n);
  }
  if (tagsearch & 4) continue;
  for (i = headspritesect[sect]; i >= 0; i = nextspritesect[i]) {
   const spritetype *p = &sprite[i];
   vec3_t point;
   if (!tagged(p->lotag, p->hitag, tagsearch)) continue;
   if (skip_sprite && skip_sprite(i)) continue;
   if (!world_face_test(xs, ys, zs, vx, vy, 0, p, ex, ey, 1, &point)) continue;
   ex = point.x; ey = point.y; ez = point.z;
   *neartagsprite = (int16_t)i;
   *neartaghitdist = dmulscale14(w_sub(point.x, xs), c, w_sub(point.y, ys), s);
  }
 }
}
