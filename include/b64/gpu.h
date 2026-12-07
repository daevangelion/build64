/* SPDX-License-Identifier: MIT */
#ifndef B64_GPU_H
#define B64_GPU_H
#include <stdint.h>
/* The 3D back end (docs/design/render.md section 6). No SDK type crosses
 * this line. The renderer transforms to view space and clips every polygon
 * to the view volume itself; a back end projects, sets triangles up and
 * fills them. Vertices are in view space, map units * 16:
 *   side   to the right of the view axis
 *   up     above the camera
 *   depth  along the view axis, B64_GPU_NEAR*16 .. B64_GPU_FAR*16
 * Projection (build-render.md 9.3, 320x240 square pixels):
 *   column = 160 + 160 * side / depth
 *   row    = horizon - 153.6 * up / depth
 * s, t are interpolated with perspective, the colour without, as the RDP
 * does. Depth is kept in three bands, each linear in 1/depth, so that near
 * and far surfaces both get usable depth steps: every polygon lies within
 * one of [NEAR, BAND1], [BAND1, BAND2], [BAND2, FAR]. */
enum {
 B64_GPU_FOCAL_X = 160,       /* pixels per unit of slope */
 B64_GPU_FOCAL_Y_Q8 = 39322,  /* 153.6 rows per unit of slope */
 B64_GPU_NEAR = 8,            /* map units along the view axis */
 B64_GPU_BAND1 = 64,
 B64_GPU_BAND2 = 512,
 B64_GPU_FAR = 327680,        /* past every map's extent (CP07: 312,764): Build has no far plane */
 B64_GPU_POLY_MAX = 16
};
/* I4, IA4: intensity drawn through a two-colour ramp, colour = lo + (hi -
 * lo) * intensity, then times the vertex colour (IA4: 3 bits intensity,
 * 1 bit alpha). The tile cache's format codes. */
/* RGBA16: a render target's picture (b64_gpu_target), no palette, 16-bit
 * texels in the back end's own target layout. */
enum { B64_GPU_CI8 = 1, B64_GPU_CI4 = 2, B64_GPU_I4 = 4, B64_GPU_IA4 = 5, B64_GPU_RGBA16 = 6 };
enum {
 B64_GPU_WRAP_S = 1, B64_GPU_WRAP_T = 2, /* else clamp */
 B64_GPU_CUTOUT = 4,    /* texels with alpha 0 are not drawn */
 B64_GPU_BLEND33 = 8,   /* 1/3 surface + 2/3 behind; depth test, no depth write */
 B64_GPU_BLEND66 = 16,  /* 2/3 surface + 1/3 behind */
 /* BLEND33 | BLEND66: 1/2 surface + 1/2 behind (the 2D layer's
  * ENG_2D_BLEND50, b64/eng.h) */
 B64_GPU_BLEND50 = 24,
 B64_GPU_NO_DEPTH = 32, /* background: neither depth test nor write */
 B64_GPU_DECAL = 64,    /* lies in another surface's plane: its depth is taken 1/128 nearer */
 /* The RDP's bilinear (three-texel) filter, texel centres at half texels;
  * else point sampled. Cut-outs keep pixels at least half opaque. */
 B64_GPU_FILTER = 128
};
/* b64_gpu_rects only: texel alpha masks the rectangle's unmodulated RGB.
 * Shares the polygon-only DECAL bit; the two drawing APIs do not mix. */
#define B64_GPU_RECT_MASK B64_GPU_DECAL
typedef struct {
 int32_t side, up, depth;
 int16_t s, t;          /* texels * 32, relative to the piece's first texel */
 uint8_t r, g, b, a;
} b64_gpu_vertex_t;
typedef struct {
 const uint8_t *texels; /* TMEM-ready rows; NULL draws the flat colour */
 /* Big-endian RGBA5551: 256 entries (CI8), 16 (CI4), or the ramp's ends
  * lo, hi (I4, IA4). Texels fill at most 2 KiB of TMEM with a palette,
  * 4 KiB without. */
 const uint8_t *tlut;
 /* CI8 with transparent texels: one big-endian RGBA5551 word, alpha 0, that
  * TLUT entry 255 takes when filtered (the colour transparent texels lend
  * their opaque neighbours); else NULL. */
 const uint8_t *edge;
 uint16_t width, rows;  /* of this piece */
 uint8_t format, flags;
 uint16_t flat;         /* RGBA5551 */
#if B64_SW
 /* s and t are divided by 2^(shift & 15) and 2^(shift >> 4) before they
  * address the texels (the RDP tile's shifts): texture coordinates made
  * for a tile drawn on its halved version (n64-tiles.md 6). Else 0. */
 uint8_t shift;
#endif
} b64_gpu_material_t;
typedef struct {
 int32_t horizon_q8;    /* screen row of the horizon */
 uint16_t clear;        /* RGBA5551 */
} b64_gpu_view_t;
typedef struct {
 uint32_t polygons, triangles, vertices;
 uint32_t materials, texture_uploads, palette_uploads, upload_bytes;
 uint32_t command_bytes;
 uint32_t tints;        /* b64_gpu_tint rectangles drawn */
 /* Time inside b64_gpu_poly (projection and queueing) and b64_gpu_material. */
 uint32_t poly_us, material_us;
 /* Cart: emulated microseconds from just after the back buffer is obtained
  * to the end of submission, and to RSP and RDP completion. Host: 0. */
 uint32_t submit_us, done_us;
} b64_gpu_counts_t;
/* Boot only (the cart allocates its SDK buffers from the gpu pool here). */
void b64_gpu_init(void);
void b64_gpu_frame_begin(const b64_gpu_view_t *view);
/* The pointers stay valid until frame_end. */
void b64_gpu_material(const b64_gpu_material_t *material);
/* A convex fan of 3..B64_GPU_POLY_MAX vertices, either winding. */
void b64_gpu_poly(const b64_gpu_vertex_t *vertices, unsigned count);
/* Split screen: from now until the next call or frame_end a polygon lands
 * in the viewport whose top left is (x0, y0): column = x0 + (160 + 160
 * side / depth) >> shift, row = y0 + (horizon - 153.6 up / depth) >>
 * shift, horizon_q8 in the view's own rows (shift 0 or 1); shift -1 turns
 * the viewport off (the frame's own projection). */
void b64_gpu_viewport(int x0, int y0, int shift, int32_t horizon_q8);
/* Pixels outside [left, right) x [top, bottom) are not written. The frame
 * starts with the whole screen. */
void b64_gpu_scissor(int left, int top, int right, int bottom);
/* Between passes of one frame (a view through a linked surface first, the
 * main view over it): forget every depth written so far. */
void b64_gpu_clear_depth(void);
/* Render to texture (Shadow Warrior's TV cameras, docs/specs/sw-view.md
 * 5.4). Within a frame, before anything else is drawn in it: from
 * b64_gpu_target(pixels, horizon) until b64_gpu_target(NULL, 0) polygons,
 * materials and depth clears draw into `pixels`, a B64_GPU_TARGET x
 * B64_GPU_TARGET picture (B64_GPU_TARGET_BYTES, 64-byte aligned), cleared
 * to black with a cleared depth: the whole 320 x 240 view scaled into it
 * (column / 5, row * 4 / 15), the view's horizon given in its own 240 rows.
 * The screen's depth is cleared when the target ends. The picture is then
 * a material of format B64_GPU_RGBA16, width B64_GPU_TARGET, in pieces of
 * B64_GPU_TARGET_ROWS rows (TMEM: 4 KiB): piece k's texels at pixels + k *
 * B64_GPU_TARGET * B64_GPU_TARGET_ROWS. Only with B64_TILE_VIEWS (off: no
 * game draws tile views). */
#define B64_GPU_TARGET 64
#define B64_GPU_TARGET_ROWS 32
#define B64_GPU_TARGET_BYTES (B64_GPU_TARGET * B64_GPU_TARGET * 2)
#if B64_TILE_VIEWS
void b64_gpu_target(uint16_t *pixels, int32_t horizon_q8);
#endif
/* The 2D layer's axis-aligned pictures (docs/design/render.md 6.3): texture
 * rectangles, point sampled, no depth, over everything drawn so far, in the
 * order given, each clipped by the scissor. Pixel (x, y) of a rectangle,
 * x0 <= x < x1 and y0 <= y < y1, takes the piece's texel
 *   (floor((32 s + (x - x0) dsdx) / 1024), floor((32 t + (y - y0) dtdy) / 1024))
 * clamped to the piece, times (r, g, b) / 256 as a polygon's vertex colour.
 * The material: CI8 or CI4 texels with their palette, flags CUTOUT,
 * BLEND33, BLEND66 or BLEND50, and RECT_MASK (NO_DEPTH implied; no wrap
 * or filter). */
typedef struct {
 int16_t x0, y0, x1, y1; /* 2D grid pixels, 0 <= x0 < x1 <= width, 0 <= y0 < y1 <= b64_gpu_rows2d() */
 int16_t s, t;           /* texels * 32 at pixel (x0, y0), relative to the piece */
 int16_t dsdx, dtdy;     /* texels * 1024 per grid pixel to the right and per grid row down; negative mirrors */
 uint8_t r, g, b, a;     /* a: 255 */
} b64_gpu_rect_t;
void b64_gpu_rects(const b64_gpu_material_t *material, const b64_gpu_rect_t *rects, unsigned count);
/* The rows of the 2D grid b64_gpu_rects draws in, in the frame open: 240
 * (the engine's 320x240 pixels), or on the Expansion Pak's 640x400 screen
 * (architecture D27) 200: Blood's 320x200 at exactly 2x, each grid pixel
 * two screen pixels across and two down. Scissors, tints and viewports
 * stay in the engine's 320x240 pixels. */
int b64_gpu_rows2d(void);
/* A rectangle [left, right) x [top, bottom) blended over everything drawn
 * so far: out = frame + a / 255 (C - frame), C = (rgba[0], rgba[1],
 * rgba[2]), a = rgba[3] (0 draws nothing); no depth, whatever the scissor
 * (blood-view.md 4.4: the whole screen, or a split view's viewport). */
void b64_gpu_tint(const uint8_t rgba[4], int left, int top, int right, int bottom);
/* Waits for the picture to be complete, presents it, returns the counts.
 * The cart with an Expansion Pak (architecture D27) does not wait: the
 * picture is shown when the RDP has drawn it, and b64_gpu_finish waits
 * for that. */
void b64_gpu_frame_end(b64_gpu_counts_t *counts);
/* Waits until the GPU has finished the last frame ended: then memory its
 * texels came from may be reused. frame_begin calls it; so does anything
 * that reuses memory a frame may read (the tile cache's next frame, its
 * arena lent or reset). Nothing to wait for but on the cart with the Pak. */
void b64_gpu_finish(void);
/* 1 between frame_begin and frame_end. */
int b64_gpu_in_frame(void);
#endif
