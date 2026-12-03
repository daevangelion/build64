/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_MASKBITS_H
#define B64_RES_MASKBITS_H
#include <stdint.h>
#include "b64/build.h"
/* The texel masks' lookup rule (docs/formats/n64-masks.md), apart from
 * where the bits come from: the engine reads them through its block cache
 * (engine/res/masks.c), engine/world's replay from the whole section in
 * memory. Integer only. */
#define B64_MASK_OPAQUE 0u
#define B64_MASK_TRANSPARENT 1u
#define B64_MASK_HEADER 16u
#define B64_MASK_BLOCK 64u  /* bytes of the bits section a fetch returns, aligned */
/* The 64-byte block `block` of the bits section (bytes block * 64 ..). */
typedef const uint8_t *(*b64_mask_fetch_fn)(uint32_t block, void *context);
/* 1 when texel (x, y) of a tile of height h is transparent: the directory
 * entry is OPAQUE, TRANSPARENT or the bitmap's offset in the bits section;
 * bit x * h + y of the bitmap, least significant bit first. x, y inside the
 * tile (build_texel_transparent has checked them). */
int32_t b64_mask_texel(uint32_t entry, int32_t h, int32_t x, int32_t y, b64_mask_fetch_fn fetch, void *context);
/* The directory against the tile sizes and the bits section's size:
 * -1 when every entry is OPAQUE, TRANSPARENT (of a tile with texels) or a
 * bitmap inside the section, else the first bad tile number. */
int32_t b64_mask_check(const uint32_t *entries, uint32_t count, const vec2_16_t *sizes, uint32_t bits_size);
#endif
