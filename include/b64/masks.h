/* SPDX-License-Identifier: MIT */
#ifndef B64_MASKS_H
#define B64_MASKS_H
#include <stdint.h>
/* The simulation's texel query (build_texel_transparent, build-tiles.md
 * section 5) from the cooked masks (docs/formats/n64-masks.md): the map's
 * tile set's directory resident in the `map` row, bits read from the cart
 * through a small block cache in the same row, by one synchronous read
 * ahead of the queue on a miss. Answers never depend on the cache. */
typedef struct { uint32_t queries, misses, bytes; } b64_masks_stats_t;
/* Loading state, at map load after the tile set is bound: read tile set
 * `tileset`'s directory, set up the cache, bind the query. Fatal, naming
 * the reason, when the pack lacks the sections or they do not match the
 * tile set. */
void b64_masks_bind(uint32_t tileset);
/* Since boot. */
void b64_masks_stats(b64_masks_stats_t *out);
#endif
