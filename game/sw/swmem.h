/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* The game state row (docs/specs/sw-sim.md 6.2). At game_init the game takes
 * its static tables (the player records, the sector objects) and one
 * dynamic region of SW_MEM_DYNAMIC bytes from the engine's game state pool
 * (eng_game_state_alloc, a bump allocator called only here). The game's own
 * allocations (AllocMem, CallocMem, ReAllocMem, FreeMem: sprite and sector
 * records, tracks, panel sprites, sound records) are freed and reused inside
 * that region. An allocation the region cannot satisfy is fatal, naming the
 * pool, with the size asked, the bytes live and the peak. */
#ifndef SW_SWMEM_H
#define SW_SWMEM_H
#include <stdint.h>

/* 384 KiB on all three carts, block headers included (Main, 2026-12-06,
 * provisional: the oracle's fight-heavy $DOZER, sw-save.md 6.3, about
 * 365 KB, plus 5%; PORT.md 5.2). A measurement build may set another size
 * on the command line. */
#ifndef SW_MEM_DYNAMIC
#define SW_MEM_DYNAMIC (384u * 1024u)
#endif
/* Every block carries this many bytes of header before its payload. */
#define SW_MEM_HEADER 8u

typedef struct
{
    uint32_t live;        /* payload bytes of the live blocks */
    uint32_t live_peak;
    uint32_t used;        /* bytes of the region in live blocks, headers and rounding included */
    uint32_t used_peak;
    uint32_t blocks;      /* live blocks */
    uint32_t blocks_peak;
    uint32_t top;         /* bytes of the region ever handed out since the last reset (high water) */
    uint32_t top_peak;
    uint32_t calls;       /* allocations since boot */
    uint32_t statics;     /* bytes of the static tables taken at boot */
} sw_mem_stats_t;

/* game_init: the static tables and the region; their contents zeroed. */
void sw_mem_boot(void);
void *sw_mem_alloc(uint32_t bytes);
void *sw_mem_calloc(uint32_t bytes);
void *sw_mem_realloc(void *block, uint32_t bytes);
void sw_mem_free(void *block);
void sw_mem_stats(sw_mem_stats_t *out);
/* The peaks start again from the live state (a measurement's start). */
void sw_mem_reset_peaks(void);
/* A level's end (the next map start): every block was freed; the region
 * starts over zeroed, so the next map start hands out the same blocks with
 * the same bytes as after boot (a save's base, sw-save.md 5.1). A block
 * still live is fatal, naming the count. */
void sw_mem_level_end(void);
#ifdef B64_HOST
/* sw-host --heap-cap: the region ends at `bytes` from now on (the overflow
 * check's negative control). */
void sw_mem_cap(uint32_t bytes);
#endif
#endif
