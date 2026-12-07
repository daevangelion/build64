/* SPDX-License-Identifier: MIT */
/* Renderer internals (docs/design/render.md). Integer arithmetic only. */
#ifndef B64_RINTERN_H
#define B64_RINTERN_H
/* The cook's bake of the static lists runs on the host only (BAKE_COOK=1,
 * tools/cook/n64_lists.py): the cart objects of that build leave it out. */
#if defined(B64_BAKE_COOK) && !defined(B64_HOST)
#undef B64_BAKE_COOK
#endif
#include <stdint.h>
#include "b64/build.h"
#include "b64/render.h"
#include "b64/map.h"
#include "b64/tiles.h"
#include "b64/gpu.h"
#include "build_id.h"   /* B64_TEST */
#include "engine/core/sys.h"
/* The clock read per item for the submission's split (surface, bind,
 * geometry): measurement builds only (B64_TEST=1). A shipping build reads
 * 0 here and reports those three as 0; the per-frame stage times (flood,
 * collect, sort, submit, build) are read in every build. */
static inline uint32_t r_item_ticks(void) { return B64_TEST ? sys_profile_ticks() : 0u; }
/* docs/specs/sw-sim.md 5.2: the gotpic bit of a tile drawn this frame (the
 * picture after its animation; walls, floors, ceilings, masked walls,
 * sprites, sky, the 2D layer), whatever its size or the cache's state; the
 * game clears the bits. Set where a surface's picture is chosen, once it
 * is in view, before its tile is looked up. A build without Shadow Warrior
 * sets no bit here: the tile cache marks the tiles it draws, as before
 * (engine/res/tilecache.c b64_tile_use). */
#if B64_SW
static inline void r_got(int32_t pic)
{ if ((uint32_t)pic < (uint32_t)numtiles) gotpic[(uint32_t)pic >> 3] |= (uint8_t)(1u << ((uint32_t)pic & 7u)); }
#else
static inline void r_got(int32_t pic) { (void)pic; }
#endif
/* A polygon vertex carries every quantity that is linear over its surface,
 * so one clipper serves the view volume, the depth bands of the shade, the
 * texture-coordinate range and the piece seams. */
enum {
 AX, AY, /* map units * 16, relative to the camera */
 AZ,     /* z units relative to the camera (down is positive) */
 AU, AV, /* cooked texels * 256 */
 AD,     /* view-axis depth * 16 */
 AL, AR, AT, AB, /* >= 0 inside the left, right, top, bottom of the view */
 ATTRS
};
typedef struct { int32_t a[ATTRS]; } rvert_t;
#define RPOLY_MAX B64_GPU_POLY_MAX
typedef struct { int n; rvert_t v[RPOLY_MAX]; } rpoly_t;
/* Past the view volume a vertex keeps what the back end needs: sideways
 * offset, height above the camera, view-axis depth, u and v. */
enum { CS, CUP, CD, CU, CV, CATTRS };
typedef struct { int32_t a[CATTRS]; } cvert_t;
typedef struct { int n; cvert_t v[RPOLY_MAX]; } cpoly_t;
enum { PASS_SKY, PASS_OPAQUE, PASS_CUTOUT, PASS_BLEND };
enum { REPEAT_NONE, REPEAT_WRAP };
/* What a surface is drawn with. */
typedef struct {
 b64_tile_t tile;
 int32_t picnum;       /* after animation */
 unsigned pal;
 int32_t shade, vis;   /* build-render.md 5.2: the surface's shade, the sector's V */
 uint8_t pass;         /* PASS_* */
 uint8_t blend;        /* B64_GPU_BLEND33 / 66 / 0 */
 uint8_t repeat_s, repeat_t;
 uint8_t bias;         /* a decal: pulled toward the eye */
 uint8_t background;   /* the sky: no depth, no clip to the far plane */
 uint8_t flat_depth;   /* one shade for the whole polygon (face sprites) */
#if B64_SW
 /* b64_gpu_material_t.shift: a cooked list's texture coordinates, made
  * for the full-resolution tile, drawn on the half-resolution one */
 uint8_t shift;
#endif
 int32_t depth_q4;     /* its depth when flat_depth */
 uint32_t mask[8];     /* the pieces it can show, a bit per piece */
} rsurf_t;
typedef struct {
 b64_view_t view;
 const b64_map_t *map;
 int32_t cosine, sine;         /* Q14 */
 int32_t horizon_q8;
 int32_t ktop_q8, kbottom_q8;  /* slopes of the top and bottom of the view */
 uint32_t frame;
 uint32_t bind_ticks;          /* profile ticks spent binding pieces so far */
 b64_render_stats_t *stats;
 int32_t flip;                 /* -1 in a mirror's view (side negated: the picture flipped left-right), else 0 */
 /* The view rolled by tilt (docs/design/render.md 9): side and up of every
  * vertex turned about the screen centre before the view planes,
  * side' = roll[0] side + roll[1] up + roll[2] depth,
  * up' = roll[3] side + roll[4] up + roll[5] depth (Q14, up = -AZ); the
  * flood's columns reach 160 +- span_h (161 unrolled: one past each edge).
  * roll_zoom: the field of view's horizontal scale of side before the roll,
  * 16.16 (65536 at 90 degrees; render.c roll_setup). */
 int32_t tilted, span_h, roll_c, roll_s, roll_zoom;
 int32_t roll[6];
 int32_t special;              /* flip or tilted: the vertex path's one test (geom.c special()) */
 /* The reach (render.c's governor, docs/design/render.md 10): the far
  * plane of every surface but the sky, Q4 (B64_GPU_FAR * 16 when the
  * frame is cheap); past fog_q4 the level rises by fog_k / 65536
  * 256ths of a level per Q4 unit, 64 levels by the reach (none when
  * fog_q4 is the reach); sprite_far: the sprites' reach, map units, at
  * most the surfaces'. `polygons`: sent to the back end this frame. */
 int32_t far_q4, fog_q4, fog_k, sprite_far;
 uint32_t polygons;
 /* The view's rows (240; 120 for a half view, b64_render_views) and its
  * viewport on the screen: top left, shift (-1: the whole screen; 0 a
  * half, 1 a quarter: the full view at half scale). */
 int32_t vp_h, vp_x0, vp_y0, vp_shift;
 uint32_t view_index;          /* the frame's view (the sprites hook's index) */
#if B64_SW
 /* The frame's sky (game_view_t.sky_*, duke-view.md 6.4): the game's live
  * values when it gives a scale, else the map's; read through R_SKY_*. */
 int32_t sky_bits, sky_scale, sky_mask;
 const int16_t *sky_off;
 /* game_view_t.mirror (duke-view.md 3.5): 0 every mirror, k >= 1 only the
  * map's mirror link k - 1, -1 none. */
 int32_t mirror;
#endif
} rframe_t;
extern rframe_t rf;
#if B64_SW
#define R_SKY_BITS rf.sky_bits
#define R_SKY_SCALE rf.sky_scale
#define R_SKY_OFF(k) rf.sky_off[(k)&rf.sky_mask]
#else
#define R_SKY_BITS rf.map->pskybits
#define R_SKY_SCALE rf.map->horizon_scale
#define R_SKY_OFF(k) rf.map->pskyoff[(k)&15]
#endif
/* The blend of a translucent wall, sprite or flat, `reversed` its reversing
 * bit (walls and sprites bit 9; flats stat code 3). Blood (version 4 maps):
 * the plain level is the more transparent one (build-render.md 5.3: 1/3
 * surface, reversed 2/3). Shadow Warrior (version 5): the other way round,
 * as build-render.md 5.3 says of the other Build games [measured: the
 * reversed sprite 1244 of pic/shrine/window, the code-3 water of
 * pic/bullet/water-above, both at 1/3 surface]. */
#if B64_SW
static inline uint8_t r_blend(int reversed)
{ return (reversed!=0)!=(rf.map->flatstat!=0) ? B64_GPU_BLEND66 : B64_GPU_BLEND33; }
#else
static inline uint8_t r_blend(int reversed) { return reversed ? B64_GPU_BLEND66 : B64_GPU_BLEND33; }
#endif
/* Split screen (docs/architecture.md D23): code unit `split`
 * (engine/render/views.c) draws a frame of 2-4 views through the resident
 * renderer. It begins the GPU frame; per view it sets rf.vp_* and
 * rf.view_index, swaps the view's governor state in (r_gov), and calls
 * b64_render_frame, which with rf.vp_shift >= 0 draws that view only: its
 * world in its viewport and the governor's cost; then it swaps the state
 * out. After every view's world, the views' 2D layers (r_split_overlay,
 * one batch for all of them: r_draw2d_hold), then each view's base
 * palette and tint inside its viewport. The whole screen's overlay
 * (B64_RENDER_SCREEN: the front end's menus, in unit `front`) and the
 * frame's end follow in resident b64_render_views. The
 * governor's limits for one view are r_gov.single; for 2 views each view's
 * share of the frame's budget past the model's fixed part (base_us), the
 * reach down to 8,192; for 3 and 4 the same with the reach between
 * B64_RENDER_QUARTER_MIN and B64_RENDER_QUARTER_REACH, fogged over its
 * last quarter (views.c). `grow`: the widening step under `low`, the
 * reach over 2^grow a frame. `w`: the cost model's weights in us (render.c
 * estimate()) per sector, surface, polygon and culled sprite. */
#define R_GOV_BINS 64u
typedef struct { int32_t min, cap, start, fog_floor, sprite_min; uint32_t high, ext, low, views, grow; uint16_t w[4]; } r_limits_t;
typedef struct { int32_t reach, sprite; uint32_t us, polys, surfaces; int16_t last_start; } r_view_gov_t;
/* The split's histogram store: 2 x 2 x R_GOV_BINS words, each view's
 * surfaces' then sprites' bins: R_GOV_BINS each for 2 views, the first
 * R_GOV_QBINS each for 3 and 4 (their reach, at most 8,192, lies in them). */
#define R_GOV_HIST_WORDS (4u*R_GOV_BINS)
#define R_GOV_QBINS (R_GOV_BINS/4u)
/* render.c's governor, by address: its limits, its state. */
typedef struct {
 r_limits_t *lim;
 const r_limits_t *single;
 uint32_t base_us;
 int32_t *reach, *sprite;
 uint32_t *us, *polys, *surfaces, *hist, *sprites;   /* hist, sprites: R_GOV_BINS each */
 int16_t *last_start;
} r_gov_t;
extern const r_gov_t r_gov;
/* The split's resident state: each view's governor state (`render` row,
 * 4 x 24 + 1,024 B, carved at boot: R_GOV_HIST_WORDS), the map and count
 * of views it was reset for (map NULL: reset at the next split frame;
 * b64_render_map). */
typedef struct { r_view_gov_t *views; uint32_t *hists; const b64_map_t *map; uint32_t count; } r_split_t;
extern r_split_t r_split;
/* The governor's reach and state reset to the limits' start. */
void r_reach_reset(void);
static inline int32_t r_floor_div(int32_t a, int32_t b) { int32_t q = a / b; return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q; }
static inline int32_t r_pow2_at_least(int32_t n) { int32_t p = 1; while (p < n) p <<= 1; return p; }
/* x / 2^k rounded toward zero, as the division (a shift, not a 64-bit division). */
static inline int64_t r_div_pow2(int64_t x, int k) { return x < 0 ? -((-x) >> k) : x >> k; }
/* a * b, the 64-bit product. GCC's widening multiply on the VR4300 (mips3,
 * o64: mulsidi3_64bit, used for every (int64_t)int32 * int32 unless
 * -mfix-r4000, which also pads divisions with NOPs) is MULT, MFLO, MFHI
 * and five instructions joining HI and LO; an operand it cannot see
 * sign-extended (the empty asm) makes it DMULT, MFLO: the same product
 * (a register holds an int32 sign-extended), two instructions. */
static inline int64_t r_mul(int32_t a, int32_t b)
{
 int64_t x = a;
#if !(defined(B64_HOST) && B64_HOST)
 __asm__("" : "+r"(x));
#endif
 return x * b;
}
/* n / d rounded toward zero, as the 64-bit division, for many n over one
 * d > 0 (a flat's slope length, its first wall's length, its source size):
 * the reciprocal m = floor((2^64 - 1) / d) is one division, each quotient
 * the high half of |n| * m, which for |n| < 2^63 is the quotient or one
 * less, then one correction from the remainder. A multiply-high where
 * the cart's 64-bit division was (VR4300 DDIV about 69 cycles). */
typedef struct { uint64_t m, d; } r_recip_t;
static inline void r_recip(r_recip_t *r, uint64_t d) { r->d = d; r->m = UINT64_MAX / d; }
static inline uint64_t r_mulhi64(uint64_t a, uint64_t b)
{
#if defined(B64_HOST) && B64_HOST
 uint64_t al = (uint32_t)a, ah = a >> 32, bl = (uint32_t)b, bh = b >> 32;
 uint64_t lh = al * bh, hl = ah * bl, mid = ((al * bl) >> 32) + (uint32_t)lh + (uint32_t)hl;
 return ah * bh + (lh >> 32) + (hl >> 32) + (mid >> 32);
#else
 return (uint64_t)(((unsigned __int128)a * b) >> 64);   /* DMULTU, MFHI */
#endif
}
static inline int64_t r_recip_div(const r_recip_t *r, int64_t n)
{
 uint64_t u = n < 0 ? 0u - (uint64_t)n : (uint64_t)n, q = r_mulhi64(u, r->m);
 if (u - q * r->d >= r->d) ++q;
 return n < 0 ? -(int64_t)q : (int64_t)q;
}
/* A surface with every field but the tile zero. Field by field: a memset
 * call per surface was a measured I-cache cost on the cart. */
static inline void r_surf_clear(rsurf_t *s)
{
 s->picnum = 0; s->pal = 0; s->shade = s->vis = 0;
 s->pass = s->blend = s->repeat_s = s->repeat_t = s->bias = s->background = s->flat_depth = 0;
#if B64_SW
 s->shift = 0;
#endif
 s->depth_q4 = 0;
 s->mask[0] = s->mask[1] = s->mask[2] = s->mask[3] = s->mask[4] = s->mask[5] = s->mask[6] = s->mask[7] = 0;
}
/* v (texels * 256 over the source rows) on the cooked tile. A surface
 * version's height covers P(tilesizy) source rows (n64-tiles.md 2). */
static inline int32_t r_tile_v(const b64_tile_t *t, int32_t source, int32_t v)
{
 int k = 0;
 if (!(t->flags & B64_TILE_WRAPS))
  return t->height == source ? v : (int32_t)(((int64_t)v * t->height) / source);
 /* P(source) = 2^k rows: the division by it is a shift, rounded toward
  * zero as the division (no 64-bit division per vertex). */
 while ((1 << k) < source) ++k;
 if (t->height == 1 << k) return v;
 return (int32_t)r_div_pow2((int64_t)v * t->height, k);
}
/* geom.c */
void r_geom_boot(void); void r_flats_boot(void); void r_walls_boot(void); /* scratch from the `render` row */
#ifdef B64_STANDIN_LOG
void r_standin_flush(void);   /* geom.c: log the stand-in runs still open */
#endif
void r_bands_boot(void);
void r_bands_reach(void);   /* after a change of rf.far_q4 */
/* The frame's surface items, unused from the end of the world's submission
 * to the next frame: the 2D layer's batch (draw2d.c) lives there. */
void *r_items_scratch(uint32_t *bytes);
/* Split frames (views.c), after every view's world: view k's 2D layer
 * through the overlay hook on the screen's projection, its time added to
 * stats->overlay_us. */
void r_split_overlay(uint32_t k, b64_render_stats_t *stats);
/* on: the 2D layers that follow keep one batch (begin and end neither
 * clear nor draw it; views' rectangles never overlap); off: it is drawn. */
void r_draw2d_hold(int on);
/* Held batch: the base palette of the view whose 2D layer follows (its
 * pictures' palettes differ from another view's under another one). */
void r_draw2d_palette(unsigned palette);
void r_view_vertex(rvert_t *v);   /* AD, AL, AR, AT, AB from AX, AY, AZ */
/* r_view_vertex of two vertices with the same AX, AY (a wall's top and
 * bottom): the terms of the position once. */
void r_view_pair(rvert_t *a, rvert_t *b);
/* The part of the *n vertices at `in` with attr >= value (keep_ge) or
 * <= value: `in` itself when nothing is cut, else `out` (RPOLY_MAX room);
 * NULL when nothing is left. *n is the count of what is returned. */
const rvert_t *r_clip_v(const rvert_t *in, int *n, rvert_t *out, int attr, int32_t value, int keep_ge);
/* Cut scratch (the view-volume clip's, lent to sprites' cuts at
 * their sector's ceiling and floor before they are drawn): a cut writes
 * the buffer it does not read. */
extern rvert_t (*r_cut)[RPOLY_MAX];   /* [2], `render` row */
/* Add a polygon of the surface: clipped to the view volume, cut into
 * depth bands and texture ranges. r_draw_end then cuts what was added at
 * the piece seams and draws it piece by piece, each piece (or its
 * stand-in) bound once, adding to rf.bind_ticks. */
void r_draw_v(const rvert_t *v, int n, const rsurf_t *s);
static inline void r_draw(const rpoly_t *poly, const rsurf_t *s) { r_draw_v(poly->v, poly->n, s); }
/* Planes of the view volume a vertex is outside (none: inside; the sky has
 * no far plane): near, far, left, right, top, bottom. */
static inline unsigned r_outside(const int32_t *a, const rsurf_t *s)
{
 return (a[AD] < B64_GPU_NEAR * 16 ? 1u : 0u) | (a[AD] > rf.far_q4 && !s->background ? 2u : 0u) |
        (a[AL] < 0 ? 4u : 0u) | (a[AR] < 0 ? 8u : 0u) | (a[AT] < 0 ? 16u : 0u) | (a[AB] < 0 ? 32u : 0u);
}
/* r_draw_v of a polygon whose vertices' r_outside are known: `out` their
 * union, their intersection empty (a polygon wholly outside one plane is
 * not drawn). */
void r_draw_out(const rvert_t *v, int n, const rsurf_t *s, unsigned out);
/* r_draw_out of a polygon inside the view volume given as back-end
 * vertices (flats.c: each corner made once for all its polygons). */
void r_draw_c(const cpoly_t *c, const rsurf_t *s);
/* The back-end vertex of a vertex in a mirror's or a rolled view (the
 * plain view's is side = (AL - AR) / 2, up = -AZ, depth = AD). */
void r_back_end(const rvert_t *v, cvert_t *o);
void r_draw_end(const rsurf_t *s);
/* A sprite's four corners (no repeat, not rolled; 0, 1, 2, 3 at u0 v0,
 * u1 v0, u1 v1, u0 v1) drawn as r_draw_v + r_draw_end would when they
 * lie inside the view volume and one depth band; of several pieces, a
 * quad per piece rectangle; 0 (nothing done) otherwise. */
int r_draw_quad(const rvert_t *v, const rsurf_t *s);
/* Forget the last material sent (bind skips sending the same one again):
 * at the start of a frame and after anything that resets the back end's
 * render mode (b64_gpu_clear_depth). */
void r_material_reset(void);
void r_all_pieces(rsurf_t *s);    /* mask[] = every piece of the tile */
/* Pieces of a tile that rows [v0, v1) (texels * 256) can show, as a bit per
 * piece in mask[]; all of them when the range covers a period. */
void r_piece_range(const b64_tile_t *tile, int repeat, int32_t v0, int32_t v1, uint32_t mask[8]);
/* walls.c */
enum { PART_SOLID, PART_UPPER, PART_LOWER, PART_MASKED, PART_ONEWAY };
/* A wall part as described for its surface and drawn from. */
typedef struct {
 const walltype *w, *src;     /* the wall; the wall its texture fields come from */
 int32_t ax, ay, bx, by;
 int32_t top[2], bottom[2];   /* z at A and at B */
 int32_t t0, t1;              /* Q16 extent along the wall where the part exists */
 int32_t zref, picnum, period; /* period: P(tilesizy) of the source tile */
 int period_k;                /* period = 2^period_k */
 int ysign;
 /* z and v (cooked texels * 256) of the corners at t0, t1 (first index),
  * top and bottom (second): found by r_wall_surface, drawn from. */
 int32_t z[2][2], v[2][2];
} rwall_t;
/* Describe a wall part: 0 when it does not exist. Fills the surface,
 * with the pieces it can show, and the part `p` that r_wall_draw draws.
 * The caller keeps `p` (on its own stack, which no other data of the
 * frame shares cache lines with): a copy from a static kept per part
 * thrashed one D-cache line against the stack on the cart. `listed`: 0
 * when the collection lists it (the surface's tile, picture, palette,
 * pass and pieces only: not its shade, V or the part's v, which the
 * submission's description finds). */
int r_wall_surface(int32_t sect, int32_t w, int part, rsurf_t *s, rwall_t *p, int listed);
void r_wall_draw(const rwall_t *p, const rsurf_t *s);
int r_wall_open(int32_t sect, int32_t w);
/* Kept wall heights (walls.c): forget them at a frame's start; keep the
 * last described wall's for the item just added (0xffff: none kept);
 * describe from an item's (0xffff: from the world). */
void r_walls_frame(void);
uint16_t r_wall_keep(void);
void r_wall_kept(uint16_t h);
/* V of build-render.md 5.2 for a sector. */
int32_t r_sector_vis(int32_t sect);
/* flats.c */
/* listed: the item was listed this frame (its facing is known); the
 * flat described is kept for an r_flat_draw of it that follows. */
int r_flat_surface(int32_t sect, int ceiling, rsurf_t *s, int listed);
/* columns: the hull of the screen columns the sector was seen through,
 * lo / 2 << 8 | (hi + 1) / 2 (lo >= 0, hi <= 321), or 0xffff for all. */
void r_flat_draw(int32_t sect, int ceiling, const rsurf_t *s, uint16_t columns);
/* flatlive.c: a sector's floor and ceiling polygons, entries [at, end) of
 * `base` in the map's format (u8, u16 when rf.map->polywide): the cook's,
 * or ones made from the live wall points when the game moved them so that
 * the cook's no longer cover the outline. The pointer is good until the
 * next call. r_flat_live_map: its storage, at a map's load. */
typedef struct { const uint8_t *base; uint32_t at, end; } rpolys_t;
void r_flat_polys(int32_t sect, rpolys_t *p);
void r_flat_live_map(void);
/* sprites.c */
void r_sprites_begin(void);   /* before a pass over sprites: forget the last picture's description */
/* The hold (sprites.c): record lists from the `render` row at boot;
 * forgotten at a map's start; a frame's start makes the current frame's
 * list the last's. */
void r_hold_boot(void);
void r_hold_reset(void);
void r_hold_frame(void);
/* After the frame's own reads (the 2D layer's too): request the pictures
 * the frame's sprites with a missing piece go on to (b64_tile_prefetch:
 * within the frame's read budget, never evicting a piece drawn this frame). */
void r_hold_ahead(void);
/* b64_render_warm: every tile of an entry's animation read now. */
void r_sprite_warm(const spritetype *spr);
/* 1: the entry's surface; 0: it draws nothing; -1: it lies outside the
 * view volume (sprites.c may_show), the surface's tile, picnum, pal and
 * pieces filled in (its pieces are still asked for). `listed`: an entry
 * the collection listed (1 then, 2 when a piece of its picture was not
 * resident), the view test not made again, the picture recorded for the
 * hold or replaced by the held one. */
int r_sprite_surface(const spritetype *spr, rsurf_t *s, int listed);
/* A listed sprite's surface as the collection found it, kept for the
 * submission (one per tsprite entry, the `render` row): the submission
 * takes it back (r_sprite_kept: the hold's record, or the held picture)
 * instead of describing the sprite again. */
typedef struct {
 b64_tile_t tile;
 int16_t picnum;
 uint8_t pal, pass, blend, bias, flat_depth;
 int8_t shade;
 int32_t vis, depth_q4;
} rspr_t;
void r_sprite_keep(const rsurf_t *s, rspr_t *k);
int r_sprite_kept(const spritetype *spr, const rspr_t *k, rsurf_t *s, int listed);
void r_sprite_draw(const spritetype *spr, const rsurf_t *s);
/* The model view (n64-models.md) drawn for a camera angle (16.16) and an
 * entry's ang: the nearest of the 8 directions k * 256 to the view axis
 * relative to ang, a tie (exactly between two) to the larger k. */
int r_model_view(int32_t view_ang_q16, int32_t ang);
/* sky.c */
int r_sky_surface(int32_t sect, int ceiling, int column, rsurf_t *s);
void r_sky_draw(int32_t sect, int ceiling, int column, const rsurf_t *s);
#if B64_SW
int r_sky_shows(int32_t sect, int ceiling);   /* 0: its tile is empty (no sky) */
#endif
#if B64_TILE_VIEWS
/* render.c: tiles a game's tile view drew (TV cameras, sw-view.md 5.4).
 * A surface showing one has tile.format R_TILE_TARGET (not a store
 * format): B64_GPU_TARGET square, in pieces of B64_GPU_TARGET_ROWS rows,
 * its texels r_target_pixels' (geom.c binds them as B64_GPU_RGBA16). */
#define R_TILE_TARGET 0x40u
extern uint32_t r_ntargets;
int r_target_tile(int32_t picnum, b64_tile_t *tile);   /* 0: the tile has no drawn target */
const uint16_t *r_target_pixels(int32_t picnum);
#endif
#ifdef B64_BAKE
/* Test builds only (architecture D25, gate 2: engine/render/bake.c). */
int r_bind(const rsurf_t *s, unsigned piece);  /* geom.c's bind */
int r_bound_standin(void);                     /* 1: the last r_bind bound a stand-in (a flat colour, no texels) */
#ifdef B64_HWSHOT
extern uint8_t b64_hw_variant;   /* geom.c */
#endif
/* render.c: the sort key today's path gives an opaque wall (flat 0) or
 * floor or ceiling (flat 1) surface whose first piece is `first`. */
uint32_t r_bake_key(int flat, const rsurf_t *s, unsigned first);
#endif
#ifdef B64_BAKE_COOK
/* The cook's host build of the lists (BAKE_COOK=1, tools/cook/n64_lists.py). */
/* geom.c: while set, r_draw_end and the whole-piece path hand their
 * strips (back-end vertices: side, up, depth carry what the caller put in
 * CS, CUP, CD) to it instead of binding and drawing them. */
extern void (*r_bake_sink)(unsigned piece, const b64_gpu_vertex_t *v, unsigned n);
/* walls.c, flats.c: a described part's or flat's polygons in world terms
 * relative to (ox, oy, oz): x, y (map units x 16) in CS, CUP; z in CD. */
void r_wall_world(const rwall_t *p, const rsurf_t *s, cpoly_t *c, int32_t ox, int32_t oy, int32_t oz);
int r_wall_absent(int32_t sect, int32_t index, int part);
void r_flat_bake(int32_t sect, int ceiling, const rsurf_t *s, int32_t ox, int32_t oy, int32_t oz);
#endif
#endif
