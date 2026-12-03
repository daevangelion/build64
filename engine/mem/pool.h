/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
#ifndef B64_POOL_H
#define B64_POOL_H
#include <stdint.h>
/* Fixed slots; bitmap storage is caller-owned resident state. */
typedef struct {
 int pool; uint8_t *base; uint32_t slot_bytes, count, used, cursor;
 uint32_t *bits;
} mem_slots_t;
void mem_slots_init(mem_slots_t *slots,int pool,uint32_t slot_bytes,uint32_t *bits,uint32_t words);
void *mem_slots_take(mem_slots_t *slots,uint32_t count,uint32_t alignment);
/* Align base+offset while charging only count slots (e.g. allocation header). */
void *mem_slots_take_offset(mem_slots_t *slots,uint32_t count,uint32_t alignment,uint32_t offset);
void mem_slots_release(mem_slots_t *slots,void *base,uint32_t count);
#endif
