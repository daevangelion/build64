/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (pool table, carve, bump arenas, library
 * claim); the level arena and video borrow are not part of build64. */
#ifndef B64_MEM_H
#define B64_MEM_H
#include <stdint.h>
#include <stddef.h>
/* The pool table: include/b64/pools.def, or a diagnostic build's own
 * (plat/n64/module.mk B64_RDPQ_DEBUG=1). */
#ifndef B64_POOLS_DEF
#define B64_POOLS_DEF "b64/pools.def"
#endif
enum {
#define B64_POOL(id, kib, kind) B64_MEM_##id,
#include B64_POOLS_DEF
#undef B64_POOL
 B64_MEM_COUNT
};
/* B64_PAK: a CARVE row carved from the Expansion Pak's RDRAM outside the
 * display (architecture D27) by mem_boot_carve_pak; once placed it is a
 * CARVE row in every respect (its stats report kind CARVE). A table with
 * such rows is Pak-only unless the build has a stock table too (below). */
enum { B64_IMAGE, B64_FIXED, B64_CARVE, B64_PAK };
enum {
#define B64_POOL(id, kib, kind) B64_BYTES_##id = kib * 1024u,
#include B64_POOLS_DEF
#undef B64_POOL
 B64_BYTES_END = 0
};
/* The PAK rows' total: 0 in a table without them (every build but
 * Shadow Warrior's), which then compiles none of the Pak carve. */
enum {
 B64_PAK_BYTES = 0u
#define B64_POOL(id, kib, kind) + (B64_##kind == B64_PAK ? kib * 1024u : 0u)
#include B64_POOLS_DEF
#undef B64_POOL
};
/* A Pak table's stock twin (Shadow Warrior: B64_POOLS_STOCK_DEF, set with
 * B64_POOLS_DEF in engine/test/module.mk): the same rows in the same order
 * without PAK rows, taken by mem_select(0) on a console without the Pak.
 * Rows the two tables size differently are read at run time through
 * B64_POOL_BYTES; B64_PAK_TABLE is 1 when the boot's table has PAK rows.
 * Without a stock table both are the build's constants. */
#ifdef B64_POOLS_STOCK_DEF
/* Once, before mem_boot_carve: 1 keeps B64_POOLS_DEF, 0 takes the stock
 * table. */
void mem_select(int pak);
/* 1 while the boot's table is B64_POOLS_DEF (the Pak's). */
int mem_pak(void);
#define B64_POOL_BYTES(id) mem_budget(B64_MEM_##id)
#define B64_PAK_TABLE mem_pak()
#else
#define B64_POOL_BYTES(id) ((uint32_t)B64_BYTES_##id)
#define B64_PAK_TABLE (B64_PAK_BYTES!=0u)
#endif
typedef struct {
 const char *name; uint8_t kind; uint8_t *base;
 uint32_t budget, used, peak;
} b64_mem_stats_t;
typedef struct { void *base; uint32_t bytes; } mem_region_t;
/* The Pak's two rooms for PAK rows, in carve order (plat/n64/surfaces.c
 * places them beside D27's display; the host models the same two): between
 * the third frame buffer and the Z buffer, and above the Z buffer. */
#define B64_PAK_ROOM0_BYTES 0x109000u   /* 1,060 KiB */
#define B64_PAK_ROOM1_BYTES 0x83000u    /* 524 KiB */
/* Sole carve entry: all CARVE rows (not PAK rows), once in file order.
 * Capacity is checked before any pointer is published. Platform lazy boot
 * calls this at most once. */
void mem_boot_carve(void *region, uint32_t capacity);
/* After mem_boot_carve, when B64_PAK_BYTES: the PAK rows in file order,
 * each in the first of `count` regions (4 KiB aligned) with room left after
 * the rows before it; a row that fits none is sys_error naming it, before
 * anything is published. */
void mem_boot_carve_pak(const mem_region_t *region, unsigned count);
int mem_is_booted(void);
uint32_t mem_carve_bytes(void);
uint32_t mem_budget(int pool);
void mem_fixed(int pool, void *base, uint32_t bytes);
/* Bump allocation, 16-byte aligned. Exceeding the row is sys_error naming
 * the pool, in every build. */
void *b64_mem_alloc(int pool, uint32_t bytes);
/* Claim an empty CARVE pool for the boot library allocator; bump/reset/limit
 * are then forbidden, preventing mixed allocators from overlapping it. */
void mem_library_claim(int pool);
/* Named boot-state borrow of the empty tile cache row for the boot card's
 * pixels (320x240x16), in scenes that load no map. The row cannot be reset
 * or borrowed again while the borrow is live. */
void *mem_borrow_boot_card(void);
void b64_mem_reset(int pool);
void b64_mem_stats(int pool, b64_mem_stats_t *out);
void b64_mem_log(void);
void mem_account(int pool, uint32_t used);
/* Reduce an unused pool by exactly one byte, for a production overflow gate. */
void mem_limit(int pool, uint32_t capacity);
/* Boot, once per row, while the CARVE row is empty: take `bytes` (a
 * multiple of 16) off the row's end for good; the row's budget shrinks by
 * them (architecture 4.1: the MIDI song row from the tile row). Fatal
 * otherwise. */
void *mem_carve_tail(int pool, uint32_t bytes);
#endif
