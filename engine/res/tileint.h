/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_TILEINT_H
#define B64_RES_TILEINT_H
/* The tile cache's state (engine/res/tilecache.c, resident) as its parts in
 * code units see it: the boot (unit `init`, engine/res/init_tiles.c) and
 * the tile set's bind (unit `mapload`, engine/res/mapload_tiles.c). */
#include <stdint.h>
#include "b64/tiles.h"
#include "b64/pack.h"
#include "b64/io.h"
#define BLOCKS 1536u
#define BUCKETS 1024u
#define REQUESTS 8u
#define TLUTS 256u
/* The free blocks are listed per arena region of 16 KiB (by their first
 * byte; the arena is at most 0xffff 16-byte units): 64 lists. */
#define FREE_REGION_SHIFT 14u
#define FREE_REGIONS 64u
/* TPAL (n64-tiles.md 3): header, the variant and rectangle of each base
 * palette id, the L lookups' fade colours, brightness rows, then the TLUTs
 * of every base palette variant. L is the header's (Blood 16, Shadow
 * Warrior 33); a `pal` of L or more draws as lookup 0. */
#define BASE_IDS 16u
#define VARIANT_AT 16u
#define RECT_AT 32u
#define FADE_AT 96u
#define LOOKUPS_MIN 16u
#define LOOKUPS_MAX 64u
#define SHADE_AT(l) (FADE_AT+4u*(l))
#define TLUT_AT(l) (SHADE_AT(l)+256u*(l))
#define TILE_VERSION 7u  /* of the directory, metadata and lookup palettes (n64-tiles.md) */
/* The model section (n64-models.md): header, tile-to-model rows, then a
 * record per model number: 16 bytes, then 8 views of 12. */
#define MODEL_SECTION 24u
#define MODEL_VERSION 1u
#define MODEL_RECORD 112u
#define MODEL_VIEWS 8u
#define MODEL_VIEW 12u
#if B64_SW
/* The half-resolution tile set (n64-tiles.md 6): its directory and model
 * section, read in place of the full set's on a console without an
 * Expansion Pak (mem_pak). The 2D layer draws the full set's pictures of
 * the halved tiles: their full entries are read from the cart's TDIR (stored
 * as it is used) into LAYER_SLOTS direct-mapped slots of 16 bytes (tile
 * number + 1, 4 bytes 0, the 8-byte entry) at the first draw. */
#define B64_ID_TILEDIR_HALF 12u /* + 2 * tile set */
#define MODEL_SECTION_HALF 25u
#define LAYER_SLOTS 256u
#define SECOND_HALF 2u          /* second-entry row bit: a halved version */
#endif
typedef struct {
 uint32_t offset, last;
 uint16_t size16, tile;
 uint16_t prev, next;   /* address order; `next` also chains unused descriptors */
 uint16_t older, newer; /* use order; a free block: its region's free list, in address order */
 uint16_t chain;        /* hash bucket */
 uint8_t piece, state;
} block_t;
typedef struct {
 const uint8_t *palettes, *tlut_base; /* the section; the active base palette variant's TLUTs */
 uint8_t *dir, *meta, *sizes, *gotbits, *tluts, *arena;
 /* meta_room: the metadata's room (a TMET load and the bound tables);
  * meta_section: what a TMET load alone needs; count: the directory's
  * entries; tables: the most tile numbers the tables hold (numtiles is
  * the larger of count and the game's tile_numbers) */
 /* anim_crc: CRC-32 of picanm as bound (the cooked table) */
 uint32_t dir_room, meta_room, meta_section, count, tables, tileset, variants, variant, anim_crc, lookups;
 int booted, bound, borrowed;
 b64_file_t texels;
 /* A custom map's overlay (docs/formats/n64-custom.md): its tiles' texels
  * (size 0: none) at directory offsets from ext_base = TEXL padded to 16;
  * gen: b64_pack_overlay_gen at the bind. */
 b64_file_t ext;
 uint32_t ext_base, gen;
 block_t *blocks; uint16_t *buckets;
 uint32_t *tlut_key, *tlut_frame;
 uint32_t arena_bytes, frame;
 uint16_t unused, newest, oldest;
 uint16_t free_first[FREE_REGIONS], free_max[FREE_REGIONS]; /* per region: first free block, largest (16-byte units) */
 b64_io_req_t req[REQUESTS]; uint16_t req_block[REQUESTS];
 b64_tile_stats_t stats;
#if B64_SW
 /* half: the bound directory is the half-resolution set's; half_bits its
  * HALF bitmap; full_dir the full set's TDIR on the cart; layer the 2D
  * layer's full entries (LAYER_SLOTS x 16 bytes) */
 int half;
 const uint8_t *half_bits;
 b64_file_t full_dir;
 uint8_t *layer;
#endif
} tile_cache_t;
/* The model section, outside the cache state (whose lines are placed for the frame). */
typedef struct { const uint8_t *rows, *records; uint32_t count, tiles; } tile_models_t;
tile_cache_t *tiles_state(void);
tile_models_t *tiles_models(void);
/* The arena emptied (no read may be in flight), the kept tiles forgotten. */
void tiles_reset_arena(void);
void tiles_keep_clear(void);
/* The parts in units. */
void init_tiles_boot(void);
void mapload_tiles_bind(uint32_t tileset);
#endif
