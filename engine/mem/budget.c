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
#define B64_POOL(id, kib, kind) {#id, B64_##kind, NULL, kib * 1024u, 0, 0},
#include "b64/pools.def"
#undef B64_POOL
};
static int booted;
static void *boot_card_borrow;
static uint8_t library_owned[B64_MEM_COUNT];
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
 for(i=0;i<B64_MEM_COUNT;++i)if(pools[i].kind==B64_CARVE)bytes+=pools[i].budget;
 return bytes;
}
void mem_boot_carve(void *region,uint32_t capacity)
{
 uintptr_t cursor=(uintptr_t)region; uint32_t left=capacity; int i;
 if(booted)sys_error("memory: duplicate mem_boot_carve");
 if(!region || (cursor & 4095u))sys_error("memory: carve region alignment");
 /* Fail before publishing anything, naming the first row that does not fit. */
 for(i=0;i<B64_MEM_COUNT;++i)if(pools[i].kind==B64_CARVE) {
  if(pools[i].budget>left)sys_error("pool %s overflow during carve",pools[i].name);
  left-=pools[i].budget;
 }
 for(i=0;i<B64_MEM_COUNT;++i)if(pools[i].kind==B64_CARVE) {
  pools[i].base=(uint8_t *)cursor; cursor+=pools[i].budget;
 }
 booted=1;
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
 for(i=0;i<B64_MEM_COUNT;++i) {
  b64_mem_stats_t *p=&pools[i];
  log_printf("pool: %s base=%08lx size=%lu used=%lu peak=%lu kind=%u\n",p->name,(unsigned long)(uintptr_t)p->base,(unsigned long)p->budget,(unsigned long)p->used,(unsigned long)p->peak,p->kind);
 }
 if(boot_card_borrow)log_printf("borrow: boot-card pool=tiles base=%08lx bytes=%lu\n",(unsigned long)(uintptr_t)boot_card_borrow,(unsigned long)BOOT_CARD_BYTES);
 log_flush();
}
