/* SPDX-License-Identifier: MIT */
/* Shared between the files of engine/world; not an interface. */
#ifndef B64_WORLD_INTERN_H
#define B64_WORLD_INTERN_H
#include <stdint.h>
#include "b64/build.h"

/* Inputs outside a function's domain (build_domain_fault): 1 makes them a
 * fatal error naming the function, 0 counts them and returns the failure
 * result build.h documents. The test build is strict; the stand-alone test
 * programs set WORLD_STRICT themselves. */
#ifndef WORLD_STRICT
#include "build_id.h"
#define WORLD_STRICT B64_TEST
#endif
/* 1 checks every use of the geometry caches against the live walls
 * (engine/world/cache.c): on in host builds. */
#ifndef WORLD_VERIFY
#if defined(B64_HOST) && B64_HOST
#define WORLD_VERIFY 1
#else
#define WORLD_VERIFY 0
#endif
#endif
/* A sector index the tables hold. */
static inline int world_sector_ok(int32_t s) { return (uint32_t)s < (uint32_t)numsectors; }
/* A wall index the tables hold; the spare entry after the last wall counts. */
static inline int world_wall_ok(int32_t w) { return (uint32_t)w <= (uint32_t)numwalls; }

/* Wrapping 32-bit arithmetic (build-collision.md 2.2). */
static inline int32_t w_add(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static inline int32_t w_sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static inline int32_t w_mul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
static inline int32_t w_shl(int32_t a, int n) { return (int32_t)((uint32_t)a << n); }
static inline int32_t w_neg(int32_t a) { return (int32_t)(0u - (uint32_t)a); }
static inline int32_t w_abs(int32_t a) { return a < 0 ? w_neg(a) : a; }
static inline uint32_t w_hyp2(int32_t dx, int32_t dy)
{ return (uint32_t)dx * (uint32_t)dx + (uint32_t)dy * (uint32_t)dy; }
/* "a and b have different signs": exactly one is negative. */
static inline int w_differ(int32_t a, int32_t b) { return (a ^ b) < 0; }
/* scale(a, b, c) (build.h) with a 32-bit division when the product fits
 * (|a * b| < 2^31: the truncated quotients are equal; the VR4300's DIV
 * takes about half the cycles of DDIV). */
static inline int32_t w_scale(int32_t a, int32_t b, int32_t c)
{
 int64_t p = (int64_t)a * b;
 if (p > -2147483648LL && p < 2147483648LL) return (int32_t)p / c;
 return (int32_t)(p / c);
}

/* The rules of the engine-call variant in force (build_set_variant: all of
 * them in BUILD_VARIANT_3DR, none in BUILD_VARIANT_BLOOD; tests take one
 * away for a negative control): sw-sim.md 3.4 a, b, c (clip lines and the
 * sector work lists), 3.5, 3.3 (alignment 48); duke-sim.md 3.1 (krand). */
enum {
 WORLD_3DR_CLIPCODE = 1, WORLD_3DR_CLIPSECTOR = 2, WORLD_3DR_CLIPLINES = 4, WORLD_3DR_SECTLIST = 8,
 WORLD_3DR_NEARTAG = 16, WORLD_3DR_ALIGN48 = 32, WORLD_3DR_POOLFULL = 64, WORLD_3DR_KRAND = 128, WORLD_3DR_ALL = 255
};
extern uint32_t world_3dr;
/* The sector work list (build-collision.md 2.6): ordered, no duplicates, at
 * most 512 entries; an append to a full list is ignored. The 3D Realms
 * variant holds 1,024 (sw-sim.md 3.4 c: more than any Shadow Warrior or
 * Duke Nukem 3D map has sectors, so its lists never fill). */
enum { WORLD_SECTLIST = 512, WORLD_SECTLIST_3DR = 1024 };
typedef struct { int32_t count; int16_t at[WORLD_SECTLIST_3DR]; } world_sectlist_t;
static inline void world_sectlist_start(world_sectlist_t *l, int16_t s) { l->count = 1; l->at[0] = s; }
static inline void world_sectlist_add(world_sectlist_t *l, int16_t s)
{
 int32_t i;
 for (i = l->count - 1; i >= 0; --i) if (l->at[i] == s) return;
 if (l->count < ((world_3dr & WORLD_3DR_SECTLIST) ? WORLD_SECTLIST_3DR : WORLD_SECTLIST)) l->at[l->count++] = s;
}

/* Sprite geometry (build-collision.md section 3). */
void world_sprite_zrange(const spritetype *p, int32_t *ztop, int32_t *zbot);
void world_wallsprite_ends(const spritetype *p, vec2_t *e1, vec2_t *e2);
void world_floorsprite_corners(const spritetype *p, vec2_t q[4]);
int world_quad(const vec2_t v[4]);
/* The face test of build-collision-hitscan.md section 4; 1 and *out on success. */
int world_face_test(int32_t ox, int32_t oy, int32_t oz, int32_t vx, int32_t vy, int32_t vz,
 const spritetype *p, int32_t bx, int32_t by, int32_t e, vec3_t *out);
/* The curb rule of build-collision-clipmove.md 2.4. */
int world_curb(int32_t s, int32_t n, int32_t tx, int32_t ty, int32_t z, int32_t flordist, int32_t ceildist);
/* rintersect without its return value's division: 1 where rintersect is
 * not -1 (its value then lies in 0..65535), with the same point, and its
 * numerator and denominator in topu_bot. */
int world_rintersect(int32_t x1, int32_t y1, int32_t z1, int32_t vx, int32_t vy, int32_t vz,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz, int32_t *topu_bot);
/* cansee with the wall cstat mask that blocks sight as an argument. */
int32_t world_cansee(int32_t x1, int32_t y1, int32_t z1, int16_t sect1,
 int32_t x2, int32_t y2, int32_t z2, int16_t sect2, uint32_t wallmask);

/* Sprite lists as a map load leaves them (build-sprites.md 4.6). */
void world_lists_load(int32_t numsprites);
/* Fatal when the game has not chosen a list discipline. */
void world_lists_require_discipline(void);
/* 1 in the tail discipline (BUILD_LISTS_TAIL). */
int world_lists_tail(void);

/* Per-sector lists of the sprites whose status is not passive
 * (build_sprite_passive_status), in sector-list order, singly linked (-1
 * ends a list): null when the game declared no passive status. Bytes in
 * the side storage. */
enum { WORLD_PASSIVE_BITS = CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN };
extern int16_t *world_side_head, *world_side_next;
uint32_t world_side_bytes(int32_t numsectors, int32_t spritepool);
void world_side_bind(void *memory);
/* After a list change of sprite x, which was in sector `from` before:
 * WORLD_SIDE_TAIL or _HEAD when x was put at that end of its sector list,
 * WORLD_SIDE_STATUS when its place there did not change (a sprite on no
 * per-sector list goes after the last listed sprite before it). */
enum { WORLD_SIDE_STATUS = 0, WORLD_SIDE_TAIL = 1, WORLD_SIDE_HEAD = 2 };
void world_side_fix(int16_t x, int32_t from, int how);
/* The links a sector's sprite walk with sprite mask sprmask follows, and
 * its first sprite: the per-sector list when every sprite it leaves out
 * fails the mask. */
static inline const int16_t *world_walk_links(uint32_t sprmask)
{ return world_side_next && !(sprmask & ~(uint32_t)WORLD_PASSIVE_BITS) ? world_side_next : nextspritesect; }
static inline int32_t world_walk_first(int32_t s, const int16_t *links)
{ return links == nextspritesect ? headspritesect[s] : world_side_head[s]; }
/* Fatal: sector s's per-sector list is not its sector list's non-passive
 * sprites in order, or a passive one matches sprmask (host builds). */
void world_side_check(int32_t s, uint32_t sprmask, const char *function);

/* Geometry caches (cache.c). A sector of WORLD_BAND_MIN to WORLD_BAND_WALLS
 * walls gets a grid while one of WORLD_BAND_SLOTS slots holds it. */
enum { WORLD_BAND_MIN = 24, WORLD_BAND_WALLS = 256, WORLD_BAND_WORDS = WORLD_BAND_WALLS / 32, WORLD_BAND_SLOTS = 6 };
uint32_t world_cache_bytes(int32_t numsectors);
void world_cache_bind(void *memory);
/* Sectors build_wall_moved has named since the map load (bitmap): they
 * get no grid. */
extern uint8_t *world_moved;
/* The collision scratch (clip.c, bound by build_bind_clipscratch): it
 * holds nothing between calls of the collision functions, so the
 * renderer's floor cut (engine/render/flatlive.c) borrows it while it
 * draws. Its bytes (0 when none is bound). */
void *world_clip_scratch(uint32_t *bytes);
/* 0 when valid sector s cannot have a grid. */
static inline int world_grid_may(int32_t s)
{
 int32_t n = sector[s].wallnum;
 return n >= WORLD_BAND_MIN && n <= WORLD_BAND_WALLS && !((world_moved[s >> 3] >> (s & 7)) & 1);
}
/* Sector boxes: the extent of the sector's points in units of 16, rounded
 * outward, valid while world_box_epoch is world_geom_epoch. One 8-byte
 * record per sector holds everything a test reads: x0 > x1 is no box (y0 1:
 * not built yet, y0 0: none), x1 odd: the loops are closed in index order
 * (x1 is raised by one where needed: a larger box is still a box). */
typedef struct { int16_t x0, y0, x1, y1; } world_box_t;
extern uint32_t world_geom_epoch, world_box_epoch;
extern world_box_t *world_boxes;
/* Fatal when sector s's box differs from its walls. */
void world_box_check(int32_t s);
/* inside() of valid sector s when its built box decides it (0), else -1. */
static inline int32_t world_box_inside(int32_t x, int32_t y, int32_t s)
{
 const world_box_t *b = &world_boxes[s];
 if (world_box_epoch != world_geom_epoch || b->x0 > b->x1 ||
     (uint32_t)w_add(x, 1 << 30) >= 1u << 31 || (uint32_t)w_add(y, 1 << 30) >= 1u << 31) return -1;
 if (y <= b->y0 * 16 || y > b->y1 * 16 || x < b->x0 * 16 || (x > b->x1 * 16 && (b->x1 & 1))) {
  if (WORLD_VERIFY) world_box_check(s);
  return 0;
 }
 return -1;
}
/* Scans over every sector (updatesector, updatesectorz, clipmove's last
 * resort) test the boxes in their own loop and call inside() only for the
 * sectors a box does not rule out: world_boxes_current first. */
void world_boxes_current(void);
static inline int world_box_rules_out(int32_t x, int32_t y, int32_t s) { return world_box_inside(x, y, s) == 0; }
/* The walls of valid sector s whose end points' x range meets [xlo, xhi]
 * and y range meets [ylo, yhi]: a superset as bits over the sector's walls
 * (bit i of out[i / 32]: wall wallptr + i) and the number of words, or -1
 * when the sector has no grid or a range is empty (visit every wall). */
int32_t world_grid_walls(int32_t s, int32_t xlo, int32_t xhi, int32_t ylo, int32_t yhi, uint32_t out[WORLD_BAND_WORDS]);
/* The same for the walls that the segment from (x, y) to (x + dx, y + dy)
 * can cross by cansee's test (ray 0), or that the ray from (x, y) along
 * (dx, dy) can meet by rintersect's (ray 1); -1 also when the test could
 * wrap. */
int32_t world_grid_line(int32_t s, int32_t x, int32_t y, int32_t dx, int32_t dy, int ray, uint32_t out[WORLD_BAND_WORDS]);
/* The index of the one bit of a power of two: world_bit_index[(b * 0x077CB531) >> 27]. */
extern const uint8_t world_bit_index[32];
static inline int32_t world_low_bit(uint32_t b) { return world_bit_index[(b * 0x077CB531u) >> 27]; }
/* The walls of a sector a query visits, in index order: all of them when
 * words < 0, else those whose bits are set (world_grid_walls). One loop
 * body serves both. */
typedef struct {
 const walltype *at, *end;
 const uint32_t *bits;
 int32_t words, k;
 uint32_t m;
} world_walls_t;
static inline void world_walls_start(world_walls_t *it, int32_t s, const uint32_t *bits, int32_t words)
{
 it->at = &wall[sector[s].wallptr]; it->end = it->at + sector[s].wallnum;
 it->bits = bits; it->words = words; it->k = 0; it->m = words > 0 ? bits[0] : 0;
}
static inline const walltype *world_walls_next(world_walls_t *it)
{
 uint32_t low;
 if (it->words < 0) return it->at < it->end ? it->at++ : (const walltype *)0;
 while (!it->m) {
  if (++it->k >= it->words) return (const walltype *)0;
  it->m = it->bits[it->k];
 }
 low = it->m & (0u - it->m);
 it->m ^= low;
 return it->at + 32 * it->k + world_low_bit(low);
}
/* inside() of valid sector s from the caches: 0 or 1, or -1 when the plain
 * walk has to decide. */
int32_t world_inside_cached(int32_t x, int32_t y, int32_t s);
#if WORLD_VERIFY
/* Answers world_inside_cached gave from a grid cell (host builds). */
extern uint32_t world_cell_answers;
#endif
/* Fatal: a cache of sector s disagrees with the live walls. */
void world_verify_fail(int32_t s, const char *what);
/* 1 when wall w counts toward inside(x, y) (build-collision.md section 5). */
static inline uint32_t world_wall_counts(const walltype *w, int32_t x, int32_t y)
{
 const walltype *p2 = &wall[w->point2];
 int32_t ay = w_sub(w->y, y), by = w_sub(p2->y, y), ax, bx;
 if (!w_differ(ay, by)) return 0;
 ax = w_sub(w->x, x); bx = w_sub(p2->x, x);
 if (!w_differ(ax, bx)) return (uint32_t)(ax < 0);
 return (uint32_t)((w_sub(w_mul(ax, by), w_mul(bx, ay)) < 0) != (by < 0));
}
#endif
