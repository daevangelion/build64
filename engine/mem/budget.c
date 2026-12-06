/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 without its level arena and video borrow.
 * pools.def is the single source of sizes and carve order. */
#include <stdint.h>
#include "b64/mem.h"
#include "b64/limits.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define BOOT_CARD_BYTES ((uint32_t)B64_WIDTH*B64_HEIGHT*2u)
static b64_mem_stats_t pools[] = {
#define B64_POOL(id, kib, kind) {#id, B64_##kind == B64_PAK ? B64_CARVE : B64_##kind, NULL, kib * 1024u, 0, 0},
#include B64_POOLS_DEF
#undef B64_POOL
};
/* The table's PAK rows (CARVE rows placed by mem_boot_carve_pak). */
static const uint8_t pak_row[] = {
#define B64_POOL(id, kib, kind) B64_##kind == B64_PAK,
#include B64_POOLS_DEF
#undef B64_POOL
};
static int booted;
static void *boot_card_borrow;
static uint8_t library_owned[B64_MEM_COUNT];
static uint8_t tail_carved[B64_MEM_COUNT];
#ifdef B64_POOLS_STOCK_DEF
/* The stock table (include/b64/mem.h B64_POOLS_STOCK_DEF): the same rows
 * in the same order and kinds (a PAK row a CARVE row), no PAK rows, and
 * the rows other code sizes at compile time (B64_BYTES_*) equal. */
enum {
#define B64_POOL(id, kib, kind) STOCK_MEM_##id,
#include B64_POOLS_STOCK_DEF
#undef B64_POOL
 STOCK_COUNT
};
enum {
#define B64_POOL(id, kib, kind) TABLE_KIND_##id = B64_##kind == B64_PAK ? B64_CARVE : B64_##kind,
#include B64_POOLS_DEF
#undef B64_POOL
 TABLE_KIND_END
};
enum {
#define B64_POOL(id, kib, kind) STOCK_BYTES_##id = kib * 1024u,
#include B64_POOLS_STOCK_DEF
#undef B64_POOL
 STOCK_BYTES_END
};
#define B64_POOL(id, kib, kind) _Static_assert((int)STOCK_MEM_##id==(int)B64_MEM_##id && (int)B64_##kind==(int)TABLE_KIND_##id, \
                                               "stock pool table row " #id);
#include B64_POOLS_STOCK_DEF
#undef B64_POOL
#define SAME(id) ((uint32_t)STOCK_BYTES_##id==(uint32_t)B64_BYTES_##id)
_Static_assert((int)STOCK_COUNT==(int)B64_MEM_COUNT && SAME(stack) && SAME(code) && SAME(gpu) && SAME(audio) && SAME(libheap),
               "stock pool table rows");
#undef SAME
static const uint32_t stock_budget[]={
#define B64_POOL(id, kib, kind) kib * 1024u,
#include B64_POOLS_STOCK_DEF
#undef B64_POOL
};
static int pak_table=B64_PAK_BYTES!=0u,selected;
void mem_select(int pak)
{
 int i;
 if(booted || selected++)sys_error("memory: pool table chosen twice or after the carve");
 pak_table=pak!=0;
 if(!pak)for(i=0;i<B64_MEM_COUNT;++i)pools[i].budget=stock_budget[i];
}
int mem_pak(void) { return pak_table; }
#define PAK_TABLE pak_table
#else
#define PAK_TABLE 1
#endif
/* A CARVE row of the stock carve (no PAK rows in the boot's table: every
 * CARVE row). */
#define LOW_CARVE(i) (pools[i].kind==B64_CARVE && !(B64_PAK_BYTES && PAK_TABLE && pak_row[i]))
static b64_mem_stats_t *get(int id)
{
 if(id<0 || id>=B64_MEM_COUNT)sys_error("memory: invalid pool %d",id);
 return &pools[id];
}
uint32_t mem_budget(int id) { return get(id)->budget; }
int mem_is_booted(void) { return booted; }
uint32_t mem_carve_bytes(void)
{
 uint32_t bytes=0; int i;
 for(i=0;i<B64_MEM_COUNT;++i)if(LOW_CARVE(i))bytes+=pools[i].budget;
 return bytes;
}
void mem_boot_carve(void *region,uint32_t capacity)
{
 uintptr_t cursor=(uintptr_t)region; uint32_t left=capacity; int i;
 if(booted)sys_error("memory: duplicate mem_boot_carve");
 if(!region || (cursor & 4095u))sys_error("memory: carve region alignment");
 /* Fail before publishing anything, naming the first row that does not fit. */
 for(i=0;i<B64_MEM_COUNT;++i)if(LOW_CARVE(i)) {
  if(pools[i].budget>left)sys_error("pool %s overflow during carve",pools[i].name);
  left-=pools[i].budget;
 }
 for(i=0;i<B64_MEM_COUNT;++i)if(LOW_CARVE(i)) {
  pools[i].base=(uint8_t *)cursor; cursor+=pools[i].budget;
 }
 booted=1;
}
void mem_boot_carve_pak(const mem_region_t *region,unsigned count)
{
 uintptr_t at[4]; uint32_t left[4]; uint8_t *base[B64_MEM_COUNT]; unsigned r; int i;
 if(!B64_PAK_BYTES || !PAK_TABLE)return;
 if(!booted || !count || count>4u)sys_error("memory: invalid Pak carve");
 for(r=0;r<count;++r) {
  at[r]=(uintptr_t)region[r].base; left[r]=region[r].bytes;
  if(!at[r] || (at[r]&4095u))sys_error("memory: Pak carve region alignment");
 }
 /* Fail before publishing anything, naming the first row that does not fit. */
 for(i=0;i<B64_MEM_COUNT;++i)if(pak_row[i]) {
  if(pools[i].base)sys_error("memory: duplicate mem_boot_carve_pak");
  for(r=0;r<count && pools[i].budget>left[r];++r) {}
  if(r==count)sys_error("pool %s overflow during Pak carve",pools[i].name);
  base[i]=(uint8_t *)at[r]; at[r]+=pools[i].budget; left[r]-=pools[i].budget;
 }
 for(i=0;i<B64_MEM_COUNT;++i)if(pak_row[i])pools[i].base=base[i];
}
void mem_fixed(int id,void *base,uint32_t bytes)
{
 b64_mem_stats_t *p=get(id);
 if(!booted || p->kind==B64_CARVE || !base || p->base)sys_error("pool %s invalid placement",p->name);
 if(p->kind!=B64_IMAGE && bytes>p->budget)sys_error("pool %s overflow placed=%lu budget=%lu",p->name,(unsigned long)bytes,(unsigned long)p->budget);
 p->base=base; p->used=p->peak=bytes;
}
void mem_account(int id,uint32_t bytes)
{
 b64_mem_stats_t *p=get(id);
 if(!booted || bytes>p->budget)sys_error("pool %s overflow used=%lu budget=%lu",p->name,(unsigned long)bytes,(unsigned long)p->budget);
 p->used=bytes; if(bytes>p->peak)p->peak=bytes;
}
void mem_library_claim(int id)
{
 b64_mem_stats_t *p=get(id);
 if(!booted || p->kind!=B64_CARVE || p->used || library_owned[id])
  sys_error("pool %s cannot transfer library ownership",p->name);
 library_owned[id]=1;
}
void *b64_mem_alloc(int id,uint32_t bytes)
{
 b64_mem_stats_t *p=get(id); uint32_t start=(p->used+15u)&~15u;
 if(!booted || p->kind!=B64_CARVE)sys_error("pool %s not an arena",p->name);
 if(library_owned[id])sys_error("pool %s owned by library allocator",p->name);
 if(start>p->budget || bytes>p->budget-start)sys_error("pool %s overflow request=%lu used=%lu budget=%lu",p->name,(unsigned long)bytes,(unsigned long)p->used,(unsigned long)p->budget);
 mem_account(id,start+bytes); return p->base+start;
}
void b64_mem_reset(int id)
{
 b64_mem_stats_t *p=get(id);
 if(p->kind!=B64_CARVE)sys_error("pool %s cannot reset",p->name);
 if(id==B64_MEM_tiles && boot_card_borrow)sys_error("pool tiles cannot reset active boot-card borrow");
 if(library_owned[id])sys_error("pool %s owned by library allocator",p->name);
 p->used=0;
}
void mem_limit(int id,uint32_t capacity)
{
 b64_mem_stats_t *p=get(id);
 if(library_owned[id])sys_error("pool %s owned by library allocator",p->name);
 if(!booted || p->kind!=B64_CARVE || p->used || !capacity || capacity>=p->budget)
  sys_error("pool %s invalid limit",p->name);
 p->budget=capacity;
}
void *mem_carve_tail(int id,uint32_t bytes)
{
 b64_mem_stats_t *p=get(id);
 if(!booted || p->kind!=B64_CARVE || p->used || library_owned[id] || tail_carved[id] || !bytes || (bytes&15u) ||
    bytes>=p->budget)
  sys_error("pool %s invalid tail carve of %lu bytes",p->name,(unsigned long)bytes);
 tail_carved[id]=1; p->budget-=bytes;
 log_printf("pool %s tail carve %lu bytes, budget %lu\n",p->name,(unsigned long)bytes,(unsigned long)p->budget);
 return p->base+p->budget;
}
void b64_mem_stats(int id,b64_mem_stats_t *out) { *out=*get(id); }
void *mem_borrow_boot_card(void)
{
 if(boot_card_borrow)sys_error("pool tiles duplicate boot-card borrow");
 if(pools[B64_MEM_tiles].used)sys_error("pool tiles boot-card borrow requires an empty row");
 boot_card_borrow=b64_mem_alloc(B64_MEM_tiles,BOOT_CARD_BYTES);
 return boot_card_borrow;
}
void b64_mem_log(void)
{
 int i;
#ifdef B64_POOLS_STOCK_DEF
 log_printf("memory: pool table %s\n",pak_table ? "expansion-pak" : "stock");
#endif
 for(i=0;i<B64_MEM_COUNT;++i) {
  b64_mem_stats_t *p=&pools[i];
  log_printf("pool: %s base=%08lx size=%lu used=%lu peak=%lu kind=%u\n",p->name,(unsigned long)(uintptr_t)p->base,(unsigned long)p->budget,(unsigned long)p->used,(unsigned long)p->peak,p->kind);
 }
 if(boot_card_borrow)log_printf("borrow: boot-card pool=tiles base=%08lx bytes=%lu\n",(unsigned long)(uintptr_t)boot_card_borrow,(unsigned long)BOOT_CARD_BYTES);
 log_flush();
}
