/* SPDX-License-Identifier: MIT */
/* B64_BAKE=1 (the default; architecture D25; B64_BAKE=0 opts out): static sectors
 * drawn from lists the cook made (engine/render/bake.c; pack sections of
 * docs/formats/n64-pack.md 7), through the draw overlay
 * plat/n64/rsp_bakedraw.S on the cart and an exact model of it on the
 * host. B64_BAKE_LOG=1 (with or without B64_BAKE) logs every frame's times
 * and counts. */
#ifndef B64_RENDER_BAKE_H
#define B64_RENDER_BAKE_H
#include <stdint.h>
#include "b64/render.h"
/* The lists' cache with its tables, allocated from the `lists` row at boot
 * (engine/res/init_tiles.c): BAKE_CACHE KiB on the make line, default 128
 * (the whole row). */
#ifndef B64_BAKE_CACHE_KIB
#define B64_BAKE_CACHE_KIB 128
#endif
#define BAKE_CACHE_BYTES ((uint32_t)B64_BAKE_CACHE_KIB*1024u)
#define BAKE_REGION_BYTES BAKE_CACHE_BYTES
extern uint8_t *r_bake_region;
/* A chunk of a sub-list (rsp_bakedraw.S): 16-byte header (vertex count,
 * triangle count), blocks of 8 vertices as 7 rows of 8 halves (x, y offsets
 * from the sector's origin in map units; z offset lo, hi; shade; s, t),
 * then 3 bytes per triangle. */
#define BAKE_MAXV 32u
#define BAKE_BLOCK 112u
/* Per view: the camera's rotation, the horizon and the viewport's screen
 * scale (quarter pixels per unit of slope as 16.16, x offset in quarter
 * pixels), the reach and its fog. */
typedef struct {
 int32_t horizon_q2, cosine, sine, far_q4, fog_q4, fog_k;
 int32_t xk_q16, yk_q16, xoff_q2;
} bake_view_t;
/* Per chunk: the chunk, the colours of its lookup's 64 levels, the live
 * shade, s and t offsets (texels x 32) and V of its sub-list, and the
 * sector origin less the camera turned by the camera: quotients Qd, Qs and
 * remainders of the Q14 products (depth = Qd + floor((c x + s y + Rd / 16)
 * / 2^10)), U0 = camera z - origin z. */
typedef struct {
 const uint8_t *chunk, *bright;
 uint32_t bytes;
 int32_t shade, qd, qs, rd16, rs16, u0, vis;
 int16_t soff, toff;
 uint32_t mode;   /* rsp_bakedraw.S's: 28 own cull, flipped, no routine cull; + 32 point sampled (s, t to pixel centres); + 64 a stand-in (untextured) */
} bake_draw_t;
/* The back ends (plat/n64/gpu-bake.c, plat/host/gpu-bake.c). Stats: the
 * overlay's counters since the last call (words: vertices, triangles,
 * drawn, culled, rejected, clipped, -, vertex cycles, ..., 12 total cycles,
 * 13 draws), then zeroed; the host counts what its model does, no cycles. */
void bake_gpu_view(const bake_view_t *v);
void bake_gpu_draw(const bake_draw_t *d);
void bake_gpu_stats(uint32_t out[16]);
/* Everything queued so far started on the RSP (cart; nothing on the host). */
void bake_gpu_kick(void);
/* Memory the back end reads by DMA, written by the CPU (cart: written back
 * from the D-cache): a bake's chunks, a frame's colour tables. */
void bake_gpu_publish(const void *p, uint32_t bytes);
/* engine/render/render.c and its callers (B64_BAKE). A view's lists are
 * the entries made by its collection; the main view's come first, a view
 * through an opening appends its own and drops them when drawn. */
void r_bake_map(void);
/* The map's op of unit bake (loads it when it is not): run by r_bake_map,
 * or inside a game map load (the step-aside, code_aside) by
 * b64_render_map_units at the end of the game's map start. */
void r_bake_map_unit(void);
/* A view's start: its lists empty; counts: a new frame's counts too. */
void r_bake_frame(int counts);
uint32_t r_bake_count(void);
void r_bake_truncate(uint32_t n);
/* The flood's sector: 1 when its static surfaces draw from its lists this
 * view (then r_bake_wall_skip and r_bake_flat_skip say which parts the
 * collection leaves out; surfaces, polygons: the governor's counts of what
 * it draws); 0: today's path for all of it (its lists are then read and
 * decoded at the frame's end; behind the loading screen, warming, at
 * once). near: its governor bin. */
int r_bake_sector(int32_t sect, unsigned near, int warming, uint32_t *surfaces, uint32_t *polygons);
/* At a frame's end, after its last view's submission (resident code: not
 * from unit `split`): the reads of the lists of the sectors that waited
 * this frame, nearest first, the decodes and checks of the lists read,
 * then the reads of the sectors next to the main view's listed ones
 * (through their two-sided walls), within B64_BAKE_BUDGET_US of CPU; the
 * RSP draws the frame meanwhile. */
void r_bake_work(void);
unsigned r_bake_wall_skip(int32_t w);   /* bit k: part k (walls.c PART_*) */
int r_bake_flat_skip(int ceiling);
/* give_up: the entries of sectors whose bin is past `keep` are dropped. */
void r_bake_give_up(unsigned keep);
/* The view's entries [first, end) drawn among its opaque items in the
 * items' order: begin sorts their sub-lists and returns the first one's
 * key (~0u: none); until draws those whose key is at most `key` and
 * returns the next one's. */
uint32_t r_bake_begin(uint32_t first, uint32_t end);
uint32_t r_bake_until(uint32_t key);
/* render.c: the walls the view's flood saw (a bit per wall); for the
 * cook's bake (B64_BAKE_COOK) a linked floor (0) or ceiling (1), a mirror
 * wall. */
const uint8_t *r_bake_wall_seen(void);
#ifdef B64_BAKE_COOK
int r_bake_linked(int32_t sect, int ceiling);
int r_bake_mirror(int32_t w);
#endif
/* render.c: a piece asked for as the collection asks (its cache of pieces
 * asked this collection). */
void r_bake_ask(int32_t picnum, unsigned version, unsigned piece, unsigned pal);
/* B64_BAKE_LOG: the frame's line, after its end (render.c). */
void r_bake_log(const b64_render_stats_t *stats);
#endif
