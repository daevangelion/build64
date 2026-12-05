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
enum { B64_IMAGE, B64_FIXED, B64_CARVE };
enum {
#define B64_POOL(id, kib, kind) B64_BYTES_##id = kib * 1024u,
#include B64_POOLS_DEF
#undef B64_POOL
 B64_BYTES_END = 0
};
typedef struct {
 const char *name; uint8_t kind; uint8_t *base;
 uint32_t budget, used, peak;
} b64_mem_stats_t;
/* Sole carve entry: all CARVE rows, once in file order. Capacity is checked
 * before any pointer is published. Platform lazy boot calls this at most once. */
void mem_boot_carve(void *region, uint32_t capacity);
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
#endif
