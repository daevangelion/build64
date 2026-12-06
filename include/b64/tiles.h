/* SPDX-License-Identifier: MIT */
#ifndef B64_TILES_H
#define B64_TILES_H
#include <stdint.h>
#include "b64/build.h"   /* picanm_t */
/* Tile store and tile cache (docs/formats/n64-tiles.md, docs/design/tile-cache.md).
 * A tile is a chain of pieces: full-width row strips that fit TMEM. Pieces
 * are read on demand from the cart by one DMA each into the `tiles` pool
 * and evicted least recently used. A tile the maps draw on repeating
 * surfaces has a surface version: one piece, power-of-two sides, that the
 * RDP wraps; a tile drawn both ways has both versions. */
/* NONE: not in the store; EMPTY: stored, nothing to draw (no opaque texel). */
enum { B64_TILE_NONE = 0, B64_TILE_CI8 = 1, B64_TILE_CI4 = 2, B64_TILE_EMPTY = 3, B64_TILE_I4 = 4, B64_TILE_IA4 = 5 };
/* WRAPS: a surface version (one piece, power-of-two sides; its height
 * covers P(tilesizy) source rows, the rows past the picture being its last
 * row). POINT: drawn point sampled, because no one colour its transparent
 * texels can take hides them under the filter (n64-tiles.md 3). */
enum { B64_TILE_MASKED = 1, B64_TILE_WRAPS = 2, B64_TILE_POINT = 8 };
typedef struct {
 uint8_t format, flags;
 uint16_t width, height; /* cooked texels; the renderer scales by the source size */
 uint16_t rows;          /* rows per piece (the last piece may be shorter) */
 uint16_t pieces;
 uint16_t average;       /* RGBA5551 of the tile at shade 0, lookup 0 */
 uint8_t version;        /* which of the tile's entries: pass to b64_tile_use */
} b64_tile_t;
typedef struct {
 const uint8_t *texels;  /* TMEM-ready rows of the piece; NULL while it is not resident */
 /* Big-endian RGBA5551 words: 256 (CI8), 16 (CI4), or the ramp's two ends
  * lo, hi (I4, IA4); NULL with texels. */
 const uint8_t *tlut;
 /* CI8 with transparent texels: the RGBA5551 word (alpha 0) of the colour
  * they take under the filter, for TLUT entry 255; else NULL. */
 const uint8_t *edge;
 /* A sprite version with transparent texels: the piece's rectangle, 4
  * big-endian u16 x0, y0, x1, y1 (cooked texels, rows of the whole tile;
  * x0 == x1: the piece draws nothing). Outside it the filter reads only
  * transparent texels (n64-tiles.md 2). NULL: the whole piece. */
 const uint8_t *rect;
} b64_tile_piece_t;
typedef struct {
 uint32_t hits, misses, evictions, denied; /* this frame */
 uint32_t requests, request_bytes;         /* reads started this frame */
 uint32_t arrived, arrived_bytes;          /* reads completed since the last frame */
 uint32_t resident_bytes, resident_pieces; /* now */
 uint32_t frame_bytes;                     /* resident pieces drawn this frame: the working set */
 uint32_t arena_bytes;
 uint32_t total_misses, total_evictions, total_bytes, total_requests;
 uint32_t borrows;                         /* times the arena was lent (b64_tiles_borrow) */
 /* b64_tile_preload since boot: calls, refusals (no room without evicting,
  * or the arena lent) and the bytes of the pieces they left out, bytes read
  * into the arena. */
 uint32_t preloads, preload_refused, preload_refused_bytes, preload_bytes;
 /* b64_tile_keep since boot: calls, refusals; bytes the map keeps now. */
 uint32_t keeps, keep_refused, keep_bytes;
 /* Since boot: look-ups of a tile the bound store lacks (format NONE) that
  * has a picture (a source size): a tile the cook left off this cart
  * (tools/cook/carts.py). Must stay 0; the first few are logged
  * ("res-miss: tile"). */
 uint32_t absent;
#if B64_SW
 /* Since boot: full-resolution entries the 2D layer read from the cart
  * (the half-resolution set bound, n64-tiles.md 6). */
 uint32_t layer_reads;
#endif
} b64_tile_stats_t;
/* Boot, after the pack is mounted: the lookup palettes and every table the
 * cache needs, from the `tiles` pool; the rest of the pool is the arena. */
void b64_tiles_boot(void);
/* Loading state: bind a tile set's directory and metadata (and the Build
 * API's tile tables). Drops every resident piece when the set changes. */
void b64_tiles_bind(uint32_t tileset);
uint32_t b64_tiles_bound(void);
/* 0 when the tile has nothing to draw (empty, absent, out of range). With
 * surface set, the surface version when the tile has one; else (or when it
  * has only a surface version) the other. Surface 2 (B64_TILE_SKY): the
  * sky's version, as 1 except the first entry when the second entry's row
  * sets SKY_FIRST (a large sky, n64-tiles.md 1 and 2). */
#define B64_TILE_SKY 2
/* Surface 3 (B64_TILE_2D): the 2D layer's version, the first entry of the
 * full-resolution set even when the cache reads the half-resolution set
 * (n64-tiles.md 6; a build without Shadow Warrior: as 0). */
#if B64_SW
#define B64_TILE_2D 3
#else
#define B64_TILE_2D 0
#endif
int b64_tile_info(int32_t tile, int surface, b64_tile_t *out);
/* 1 when the bound store has an entry for the tile (drawable or empty). */
int b64_tile_stored(int32_t tile);
/* Once per frame, before any use: publish finished reads, start the
 * frame's accounting. */
void b64_tiles_frame(uint32_t frame);
/* Mark a piece drawn this frame (it is not evicted in this frame; the
 * renderer sets the tile's gotpic bit, docs/specs/sw-sim.md 5.2), request
 * it if it is absent, and return its texels and the palette of `pal`.
 * Returns 1 when resident, 0 when the caller draws the stand-in. With
 * `out` NULL it only marks and requests (no palette is made). */
int b64_tile_use(int32_t tile, unsigned version, unsigned piece, unsigned pal, b64_tile_piece_t *out);
/* b64_tile_use(tile, t->version, ...) for a caller holding the tile's
 * description `t` from b64_tile_info in this frame (the renderer's
 * surfaces): the same result and accounting, without the directory
 * lookup on the way to a resident piece. */
int b64_tile_use_info(int32_t tile, const b64_tile_t *t, unsigned piece, unsigned pal, b64_tile_piece_t *out);
/* b64_tile_use for the 2D layer, which has no stand-in: an absent piece is
 * read now and drawn this frame when it fits the frame's tile read budget
 * and what the frame may still read from the cart, and room is found
 * without evicting a piece drawn this frame; else as b64_tile_use. The
 * wait is one DMA of at most 4 KiB behind the one in flight. */
int b64_tile_use_now(int32_t tile, unsigned version, unsigned piece, unsigned pal, b64_tile_piece_t *out);
/* Request a version's absent pieces for a later frame, as b64_tile_use
 * would, without marking the tile drawn or counting a miss (the 2D layer's
 * and the sprites' next animation frames); stops at the first refused read. */
void b64_tile_prefetch(int32_t tile, unsigned version);
/* 1 when every piece of a version is resident (drawable this frame). Only
 * a query: no request, no drawn flag, no count. */
int b64_tile_resident(int32_t tile, unsigned version);
/* Loading state: read the pieces of both of a tile's versions now (map
 * start). Returns 0 when the arena has no room left without evicting. */
int b64_tile_preload(int32_t tile);
/* Loading state: preload the tile and keep its pieces resident for the
 * whole map (never evicted; read again after b64_tiles_return). At most
 * B64_TILE_KEEP_BYTES and 256 tiles a map. Returns 0 when refused (over
 * the limits, or no room left in the arena without evicting). */
#define B64_TILE_KEEP_BYTES 65536u
int b64_tile_keep(int32_t tile);
void b64_tiles_stats(b64_tile_stats_t *out);
/* The bound tile set's picanm as cooked (docs/specs/sw-sim.md 5.1: a save
 * carries the records the game changed): its metadata read from the pack
 * into `scratch` (16-byte aligned, at least b64_tiles_cooked_room() bytes;
 * no read may be pending), *count its entries (tile numbers past them are
 * 0 x 0 with no animation). NULL when no set is bound or the scratch does
 * not fit. b64_tiles_cooked_room: 0 when no set is bound. */
#if B64_SW
uint32_t b64_tiles_cooked_room(void);
const picanm_t *b64_tiles_cooked(uint8_t *scratch, uint32_t bytes, uint32_t *count);
/* 1 when the live picanm table differs from the cooked one (by CRC-32 of
 * the whole table against the bind's; no pack read): a save with nothing
 * to carry and a load with nothing to write back skip the read above. */
int b64_tiles_anims_changed(void);
#endif
/* Lend the whole arena to engine/save (a save or load holds the game's
 * stream, hundreds of KiB, while the map stays resident). Between frames
 * only (fatal inside one, before boot, or twice): the piece reads in flight
 * land first, then every resident piece is dropped. Until b64_tiles_return
 * the cache reads nothing: b64_tile_use and b64_tile_preload return 0 (the
 * draw uses stand-ins). Returns the arena (16-byte
 * aligned) and its size. */
uint8_t *b64_tiles_borrow(uint32_t *bytes);
/* Take the arena back, empty (between frames; fatal without a borrow). */
void b64_tiles_return(void);
int b64_tiles_borrowed(void);
/* Loading state, with no read pending (b64_io_drain first): forget every
 * resident piece and finished request; the next frames read what they draw
 * again. A map load does this (a new map's tile set). */
void b64_tiles_drop(void);
/* Colour a lookup's shade table ends in (R, G, B, 255). */
const uint8_t *b64_tiles_fade(unsigned pal);
/* The vertex colour of each of a lookup's 64 shade levels: 64 x (R, G, B,
 * 255), the level's brightness per channel times 248 (n64-tiles.md 3). */
const uint8_t *b64_tiles_shade(unsigned pal);
/* Select the base palette (docs/specs/blood-view.md 4.2, n64-tiles.md 3)
 * every palette b64_tile_use gives from now on is made under: its cooked
 * TLUT variant, else variant 0 (palette 0's). Returns the rectangle to blend
 * over the finished frame for a base palette with no variant of its own (R,
 * G, B, alpha 0..255; alpha 0: none). Every variant stays resident, so it
 * may change between any two draws. */
const uint8_t *b64_tiles_base(unsigned palette);
/* Voxel model impostors (docs/formats/n64-models.md): the pack's model
 * section, resident from boot. View v (0..7) of model m is a picture of
 * the model seen along the model-relative angle v * 256, cooked like a
 * sprite tile and cached and drawn as tile number
 * B64_TILE_MODEL_BASE + 8 m + v (above every tile set's tile numbers; no
 * gotpic bit: the sprite's own tile has it) through b64_tile_info /
 * b64_tile_use / b64_tile_preload. */
#define B64_TILE_MODEL_BASE 0x7e00
#define B64_TILE_MODELS 64
typedef struct {
 b64_tile_t tile;     /* the view's picture: width texels across, one row per voxel of height */
 int32_t number;      /* its tile number */
 int32_t anchor16;    /* texels * 16 from the picture's left edge to the column of the model's pivot */
 int32_t middle16;    /* rows * 16 from the top to the model's vertical middle (zsiz / 2) */
 int32_t foot16;      /* the same for a sprite that is not centred (zsiz / 2 + zpivot) */
#if B64_SW
 /* the picture's own size: texels across, rows; the cooked tile's may be
  * halved (the half-resolution set, n64-tiles.md 6) */
 int32_t width, height;
#endif
} b64_tile_model_t;
/* 0 when the pack has no model section, the model has no record, or the
 * view draws nothing. */
int b64_tile_model(int32_t model, unsigned view, b64_tile_model_t *out);
/* The model voxel.dat gives a tile, -1 for none or without the section. */
int32_t b64_tiles_model_of(int32_t tile);
#endif
