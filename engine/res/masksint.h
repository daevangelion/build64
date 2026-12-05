/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_MASKSINT_H
#define B64_RES_MASKSINT_H
#include <stdint.h>
#include "b64/masks.h"
#include "b64/res.h"
/* engine/res/masks.c's state as the masks' bind (code unit `mapload`,
 * engine/res/mapload_masks.c) sees it. */
#define MASKS_SLOTS 128u   /* 8 KiB of blocks (Main: the measured miss rate) */
typedef struct {
 const uint32_t *dir;
 uint32_t count;
 b64_file_t bits;
 /* A custom map's own bitmaps (docs/formats/n64-custom.md; size 0: none),
  * at directory offsets from ext_base = MBIT padded to 64. */
 b64_file_t ext;
 uint32_t ext_base;
 uint8_t *cache;   /* MASKS_SLOTS * B64_MASK_BLOCK */
 uint32_t *tag;    /* block + 1, 0 = empty */
 b64_masks_stats_t stats;
} masks_t;
extern masks_t masks_state;
/* The texel query build_bind_texel installs once the directory is bound. */
int32_t masks_query(int32_t tilenum, int32_t x, int32_t y);
#endif
