/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 without its level release transaction. */
#include <limits.h>
#include <string.h>
#include "b64/code.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "engine/mem/pool.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "units.h"
typedef uint32_t (*entry_t)(uint32_t);
#define DECLARE(n) extern uint32_t b64_unit_##n(uint32_t);
B64_UNITS(DECLARE)
#undef DECLARE
#define FRAME_COUNT (B64_BYTES_code/4096u)
/* A unit's pages: half the code pool at most (the frames a map start keeps
 * free are 8); each unit's resident row holds this many frame pointers. */
#define UNIT_PAGES_MAX (FRAME_COUNT/2u)
typedef struct {
 const char *name; entry_t entry; const void *handle;
 uint32_t pages; int loaded, closure; void *frames[UNIT_PAGES_MAX];
} unit_t;
#define ROW(n) {#n,b64_unit_##n,NULL,0,0,0,{NULL}},
static unit_t units[]={B64_UNITS(ROW)};
#undef ROW
#define UNIT_COUNT (sizeof(units)/sizeof(units[0]))
static mem_slots_t frames;
static uint32_t bitmap[(FRAME_COUNT+31u)/32u];
/* Pages loaded: frames.used, and on an unbounded pool (code_unbounded) the
 * count alone. */
static uint32_t held;
enum { CODE_OFF, CODE_BOOT, CODE_IDLE, CODE_LOADING, CODE_FRAME };
static unsigned phase,loading_depth,dispatch_depth,frame_loads;
#ifdef B64_HOST
/* b64-server (plat/host/server.c) is a PC program and never runs on a cart:
 * its units take no frames (the host maps no code into them, plat/host/
 * sys.c), so no closure of any map meets the cart's frame limits there. */
static int unbounded;
void code_unbounded(void)
{
 if(phase!=CODE_OFF)sys_error("code: unbounded pool after boot");
 unbounded=1;
}
void code_units_log(void)
{
 unsigned i;
 for(i=0;i<UNIT_COUNT;++i)log_printf("code: unit %s pages=%lu\n",units[i].name,(unsigned long)units[i].pages);
 log_printf("code: pool frames=%lu\n",(unsigned long)frames.count);
}
void code_plant(uint32_t count)
{
 if(phase!=CODE_IDLE || unbounded || !count || count>frames.count-frames.used)sys_error("code: cannot plant %lu frames",(unsigned long)count);
 (void)mem_slots_take(&frames,count,4096);
 held+=count;
 log_printf("code: planted %lu frames used=%lu\n",(unsigned long)count,(unsigned long)held);
}
#else
#define unbounded 0
#endif
/* The frames the checks count against: the pool's, none on an unbounded one. */
#define LIMIT (unbounded ? UINT32_MAX/2u : (uint32_t)frames.count)
/* Frames in use at most: since boot, and since the last map start. */
static uint32_t peak,map_peak;
/* A map load's step-aside (code_aside): the units it unloaded. */
static uint8_t aside[UNIT_COUNT];
static int aside_on;
/* Boot ends at the first frame transition or game closure: from then on
 * the init unit never loads again. */
static int frame_seen,in_closure,boot_over;
static uint32_t last_frame;
static code_frame_handler_t frame_handler;
static void *frame_context;
static void context_check(void)
{
 if(phase==CODE_OFF)sys_error("code: not booted");
 if(!sys_code_context_ok())sys_error("code: requires IRQ-enabled resident context");
}
static unit_t *find(const char *name)
{
 unsigned i;
 if(!name)sys_error("code: NULL unit name");
 for(i=0;i<sizeof(units)/sizeof(units[0]);++i)
  if(units[i].name==name || !strcmp(units[i].name,name))return &units[i];
 sys_error("code unit %s unknown",name);
}
static void transition_check(void)
{
 context_check();
 if(dispatch_depth)sys_error("code: transition while unit executing");
 if(phase!=CODE_BOOT && phase!=CODE_LOADING && phase!=CODE_FRAME)
  sys_error("code: transition outside loading/frame point");
}
void code_load(const char *name)
{
 unit_t *u; uint32_t i;
 transition_check();u=find(name);
 if(boot_over && !strcmp(u->name,"init"))sys_error("code unit init boot only");
 if(u->loaded)sys_error("code unit %s already loaded",name);
 if(!u->pages || u->pages>LIMIT)sys_error("pool code cannot fit unit %s pages=%lu",name,(unsigned long)u->pages);
 if(sys_code_entries()+(u->pages+1)/2>32)sys_error("code unit %s TLB capacity",name);
 if(phase==CODE_FRAME && frame_loads)sys_error("code: more than one load in frame");
 if(!unbounded)for(i=0;i<u->pages;++i)u->frames[i]=mem_slots_take(&frames,1,4096);
 sys_code_load(u->handle,u->frames,u->pages);sys_code_probe(u->handle,1);u->loaded=1;
 held+=u->pages;
 if(phase==CODE_FRAME)++frame_loads;
 if(held>peak)peak=held;
 if(held>map_peak)map_peak=held;
 log_printf("code: load %s pages=%lu pairs=%lu first=%08lx last=%08lx used=%lu\n",name,(unsigned long)u->pages,(unsigned long)((u->pages+1)/2),(unsigned long)(uintptr_t)u->frames[0],(unsigned long)(uintptr_t)u->frames[u->pages-1],(unsigned long)held);
}
void code_unload(const char *name)
{
 unit_t *u;uint32_t i;
 transition_check();u=find(name);
 if(!u->loaded)sys_error("code unit %s not loaded",name);
 if(u->closure && !in_closure)sys_error("code unit %s belongs to the game's closure; only a closure unloads it",name);
 sys_code_unload(u->handle);sys_code_probe(u->handle,0);u->loaded=0;u->closure=0;
 if(!unbounded)for(i=0;i<u->pages;++i)mem_slots_release(&frames,u->frames[i],1);
 held-=u->pages;
 log_printf("code: unload %s released=%lu\n",name,(unsigned long)u->pages);
}
int code_is_loaded(const char *name)
{ context_check();return find(name)->loaded; }
int code_is_engine(const char *name)
{ context_check();return find(name)<units+B64_UNITS_ENGINE; }
uint32_t code_pages(const char *name)
{ context_check();return find(name)->pages; }
void code_aside(const char *const *names,uint32_t count)
{
 uint32_t i; unit_t *u;
 context_check();
 if(phase!=CODE_LOADING || dispatch_depth)sys_error("code: step-aside outside loading state");
 if(aside_on)sys_error("code: step-aside already open");
 aside_on=1;
 for(i=0;i<count;++i) {
  u=find(names[i]);
  if(u->closure)sys_error("code unit %s belongs to the game's closure; it cannot step aside",u->name);
  if(!u->loaded)continue;
#ifdef B64_HOST
  sys_code_aside_check(u->handle,units,(uint32_t)sizeof(units));
#endif
  code_unload(u->name); aside[u-units]=1;
 }
}
void code_aside_end(void)
{
 uint32_t i;
 context_check();
 if(phase!=CODE_LOADING || dispatch_depth || !aside_on)sys_error("code: step-aside end outside its loading state");
 aside_on=0;
 for(i=0;i<UNIT_COUNT;++i)if(aside[i]) {
  aside[i]=0;
  if(held+units[i].pages>LIMIT)
   sys_error("code unit %s does not fit after the map start: %lu of %lu frames in use",units[i].name,(unsigned long)held,
             (unsigned long)frames.count);
  /* The unit's read is a synchronous cart read: the map start's tile
   * reads in flight land first. */
  b64_io_drain();
  code_load(units[i].name);
 }
}
int code_aside_active(void) { return aside_on; }
void code_closure(const char *const *names,uint32_t count,uint32_t keep_free)
{
 int named[UNIT_COUNT]; uint32_t i,used=held,entries; unit_t *u;
 context_check();
 if(dispatch_depth)sys_error("code: closure while a unit executes");
 if(phase!=CODE_LOADING)sys_error("code: closure outside loading state");
 boot_over=1;
 if(count && !names)sys_error("code: closure names NULL");
 if(keep_free>LIMIT)sys_error("code: closure keeps %lu of %lu frames free",(unsigned long)keep_free,(unsigned long)frames.count);
 memset(named,0,sizeof(named));
 for(i=0;i<count;++i) {
  u=find(names[i]);
  if(u<units+B64_UNITS_ENGINE)sys_error("code unit %s is the engine's, not a game unit",u->name);
  if(named[u-units])sys_error("code unit %s named twice in a closure",u->name);
  if(u->loaded && !u->closure)sys_error("code unit %s is loaded outside the closure",u->name);
  named[u-units]=1;
 }
 /* Check the whole transition before making any of it. With 32 frames, one
  * wired entry and at most 30 game units the TLB check cannot fire today
  * (a unit takes at most as many entries as pages); it guards a larger
  * wired image. */
 entries=sys_code_entries();
 for(i=0;i<UNIT_COUNT;++i)if(units[i].closure && !named[i]) { used-=units[i].pages; entries-=(units[i].pages+1u)/2u; }
 for(i=0;i<UNIT_COUNT;++i)if(named[i] && !units[i].loaded) {
  used+=units[i].pages; entries+=(units[i].pages+1u)/2u;
  if(used+keep_free>LIMIT)
   sys_error("code unit %s does not fit: the closure needs %lu frames, %lu of %lu are kept free",units[i].name,
             (unsigned long)used,(unsigned long)keep_free,(unsigned long)frames.count);
  if(entries>32u)sys_error("code unit %s TLB capacity: the closure needs %lu entries of 32",units[i].name,(unsigned long)entries);
 }
 if(used+keep_free>LIMIT)
  sys_error("code: the closure keeps %lu frames, %lu of %lu must stay free",(unsigned long)used,(unsigned long)keep_free,
            (unsigned long)frames.count);
 in_closure=1;
 for(i=0;i<UNIT_COUNT;++i)if(units[i].closure && !named[i])code_unload(units[i].name);
 in_closure=0;
 for(i=0;i<UNIT_COUNT;++i)if(named[i] && !units[i].loaded) { code_load(units[i].name); units[i].closure=1; }
}
uint32_t code_call(const char *name,uint32_t argument)
{
 unit_t *u;uint32_t result;
 context_check();u=find(name);
 if(dispatch_depth)sys_error("code: unit dispatch re-entry");
 /* Native fetch, rather than a software loaded-bit check, guards the cart. */
 sys_code_before_call(u->handle);dispatch_depth=1;
 result=u->entry(argument);dispatch_depth=0;
 return result;
}
uint32_t code_run(const char *name,uint32_t argument)
{
 unit_t *u; uint32_t result,free_frames,t0,t1,t2;
 context_check();u=find(name);
 if(dispatch_depth)sys_error("code unit %s run while a unit executes",u->name);
 if(u->loaded)return code_call(name,argument);
 code_loading_begin();
 free_frames=LIMIT-held;
 if(u->pages>free_frames)
  sys_error("code unit %s does not fit: %lu pages, %lu of %lu frames free",u->name,(unsigned long)u->pages,
            (unsigned long)free_frames,(unsigned long)frames.count);
 /* The unit's read is a synchronous cart read: the reads in flight land first. */
 b64_io_drain();
 t0=sys_time_us();code_load(name);t1=sys_time_us();
 result=code_call(name,argument);t2=sys_time_us();
 code_unload(name);
 code_loading_end();
 log_printf("code: run %s op=%lu load_us=%lu call_us=%lu unload_us=%lu\n",u->name,(unsigned long)argument,
            (unsigned long)(t1-t0),(unsigned long)(t2-t1),(unsigned long)(sys_time_us()-t2));
 return result;
}
void code_loading_begin(void)
{
 context_check();
 if(dispatch_depth)sys_error("code: loading scope while unit executing");
 if(phase!=CODE_IDLE && phase!=CODE_LOADING)sys_error("code: invalid loading scope entry");
 if(loading_depth==UINT_MAX)sys_error("code: loading scope overflow");
 ++loading_depth;phase=CODE_LOADING;
}
void code_loading_end(void)
{
 context_check();
 if(dispatch_depth)sys_error("code: loading scope while unit executing");
 if(phase!=CODE_LOADING || !loading_depth)sys_error("code: loading scope not open");
 if(!--loading_depth)phase=CODE_IDLE;
}
void code_set_frame_handler(code_frame_handler_t handler,void *context)
{
 context_check();
 if(phase!=CODE_LOADING || dispatch_depth)sys_error("code: frame planner registration requires loading state");
 frame_handler=handler;frame_context=context;
}
void code_frame(uint32_t frame)
{
 context_check();
 if(phase!=CODE_IDLE || dispatch_depth)sys_error("code: invalid frame transition point");
 if(frame_seen && last_frame==frame)sys_error("code: repeated frame transition point");
 frame_seen=1;boot_over=1;last_frame=frame;frame_loads=0;phase=CODE_FRAME;
 if(frame_handler)frame_handler(frame,frame_context);
 phase=CODE_IDLE;
}
void code_log(void)
{
 log_printf("code: frames used=%lu free=%lu tlb_entries=%u wired=%u peak=%lu map_peak=%lu\n",(unsigned long)held,(unsigned long)(frames.count-frames.used),sys_code_entries(),sys_code_wired(),(unsigned long)peak,(unsigned long)map_peak);
}
void code_map_begin(void) { map_peak=held; }
void code_map_log(const char *map,uint32_t need)
{
 log_printf("code: map %s start used=%lu peak=%lu of %lu pause=%lu\n",map,(unsigned long)held,(unsigned long)map_peak,
            (unsigned long)frames.count,(unsigned long)need);
 if(held+need>LIMIT)
  sys_error("code: map %s keeps %lu frames and its pause needs %lu more, %lu of %lu",map,(unsigned long)held,
            (unsigned long)need,(unsigned long)(held+need),(unsigned long)frames.count);
}
void code_boot(void)
{
 uint32_t i,signature;
 if(phase!=CODE_OFF)sys_error("code: duplicate boot");
 phase=CODE_BOOT;sys_code_init();
 mem_slots_init(&frames,B64_MEM_code,4096,bitmap,(FRAME_COUNT+31u)/32u);
 for(i=0;i<sizeof(units)/sizeof(units[0]);++i) {
  units[i].handle=sys_code_find(units[i].name,&units[i].pages);
  if(units[i].pages>UNIT_PAGES_MAX)
   sys_error("code unit %s has %lu pages, at most %u",units[i].name,(unsigned long)units[i].pages,(unsigned)UNIT_PAGES_MAX);
 }
 /* The init unit's signature: loaded, called, released; the boot code in it
  * runs later through code_run, until boot ends. */
 code_load("init");signature=code_call("init",0);
 if(signature!=0x4ce352e2u)sys_error("code init signature %08lx",(unsigned long)signature);
 code_unload("init");phase=CODE_IDLE;code_log();log_flush();
}
