/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc). */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "engine/core/sys.h"
#include "engine/core/race.h"
#include "engine/core/log.h"
#include "engine/core/fmt.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "cart_layout.h"
#include "units.h"
#include "build_id.h"
#include "plat/host/host.h"
/* The RDRAM model: the stock 4 MiB; after it, for a table with PAK rows
 * (include/b64/mem.h B64_PAK), the Pak's two rooms in the cart's order and,
 * without an fb row (the cart's display is in the Pak), the picture the host
 * shows. One array, so the code-unit check's scan leaves all of it out.
 * The host models a console with the Pak; B64_NO_PAK=1 one without it, whose
 * boot takes the stock table (mem_select) when the build has one. */
#define HOST_PAK (B64_PAK_BYTES ? B64_PAK_ROOM0_BYTES+B64_PAK_ROOM1_BYTES : 0u)
#define HOST_PICTURE (B64_BYTES_fb ? 0u : (uint32_t)B64_WIDTH*B64_HEIGHT*2u)
static uint8_t rdram[B64_RDRAM_BYTES+HOST_PAK+HOST_PICTURE] __attribute__((aligned(4096)));
static uint16_t *pixels;
static FILE *cart;
static char cart_path[1024];
static uint32_t cart_size,frame_bus_us;
static uint64_t total_bus_us;
static uint32_t clock_offset;
static int read_result;
static const char *shot_base;
#if !B64_PC
static int presented;
static b64_pad_t pads[4];
static uint32_t pads_connected;
#endif
void sys_error(const char *fmt,...)
{
 va_list ap;char line[256];int n;log_flush();va_start(ap,fmt);
 n=b64_vsnprintf(line,sizeof(line),fmt,ap);va_end(ap);
 if(n<0)b64_snprintf(line,sizeof(line),"INVALID FATAL FORMAT: %s",fmt);
 fputs("b64 fatal: ",stderr);fputs(line,stderr);fputc('\n',stderr);sys_quit(1);
}
void sys_log_write(const char *s,uint32_t n) { fwrite(s,1,n,stdout); fflush(stdout); }
void sys_cache_writeback(void *p,uint32_t n) { (void)p;(void)n; }
void sys_memory_boot(void)
{
 uint32_t fb;
 if(mem_is_booted())return;
#ifdef B64_POOLS_STOCK_DEF
 {
  const char *e=getenv("B64_NO_PAK");
  mem_select(!(e && !strcmp(e,"1")));
 }
#endif
 fb=B64_RDRAM_BYTES-B64_BYTES_stack-B64_POOL_BYTES(zbuf)-B64_POOL_BYTES(fb);
 if(B64_CART_CARVE_START>=fb)sys_error("image overlaps fixed surfaces");
 mem_boot_carve(rdram+B64_CART_CARVE_START,fb-B64_CART_CARVE_START);
 if(B64_PAK_TABLE) {
  /* the table's PAK rows: the cart's two rooms, in its order */
  mem_region_t room[2]={{rdram+B64_RDRAM_BYTES,B64_PAK_ROOM0_BYTES},
                        {rdram+B64_RDRAM_BYTES+B64_PAK_ROOM0_BYTES,B64_PAK_ROOM1_BYTES}};
  mem_boot_carve_pak(room,2u);
 }
 mem_fixed(B64_MEM_image,rdram,B64_CART_EXTENT);
 mem_fixed(B64_MEM_stack,rdram+B64_RDRAM_BYTES-B64_BYTES_stack,B64_BYTES_stack);
 mem_fixed(B64_MEM_zbuf,rdram+B64_RDRAM_BYTES-B64_BYTES_stack-B64_POOL_BYTES(zbuf),B64_POOL_BYTES(zbuf));
 mem_fixed(B64_MEM_fb,rdram+fb,B64_POOL_BYTES(fb));
 pixels=(uint16_t *)(B64_POOL_BYTES(fb) ? rdram+fb : rdram+B64_RDRAM_BYTES+HOST_PAK);
}
void sys_memory_report(void)
{
 b64_mem_log();log_printf("frame: io_us=%lu\n",(unsigned long)sys_io_frame_us());
 log_report();
}
/* The host libc owns its FILE runtime, not libdragon. No host libc allocation
 * is charged to the cart library pool; engine allocations use the real carve. */
void sys_heap_freeze(void) { }
void sys_heap_check(void) { }
void sys_heap_report(void) { log_printf("libheap: host-libc outside cart SDK model\n"); }
void sys_test_probe(unsigned probe) { sys_error("host unsupported cart probe %u",probe); }
#if !B64_PC
/* The PC build (plat/sdl) has its own pads, picture and shots. */
void sys_pad_boot(void) { }
void sys_pad_read(unsigned port,b64_pad_t *p) { if(port<4u)*p=pads[port]; else memset(p,0,sizeof(*p)); }
uint32_t sys_pad_connected(void) { return pads_connected; }
/* The online server's clients' pads (plat/host/server.c). */
void host_pad_set(unsigned port,uint16_t buttons,int8_t x,int8_t y)
{
 if(port>=4u)return;
 pads[port].buttons=buttons; pads[port].x=x; pads[port].y=y; pads_connected|=1u<<port;
}
#endif
void host_nap(void) { struct timespec t={0,200000}; nanosleep(&t,NULL); }
int sys_cart_open(const char *path)
{
 long n;
 if(read_result || b64_io_pending())return -1;
 if(cart) { fclose(cart); cart=NULL; }
 cart=fopen(path,"rb");
 if(!cart || fseek(cart,0,SEEK_END) || (n=ftell(cart))<0 || (unsigned long)n>B64_CART_BYTES) {
  if(cart)fclose(cart);
  cart=NULL; return -1;
 }
 /* absolute: the cook (plat/host/custom.c) runs in the repository */
 {
  char here[512];
  if(path[0]!='/' && getcwd(here,sizeof(here)))snprintf(cart_path,sizeof(cart_path),"%s/%s",here,path);
  else snprintf(cart_path,sizeof(cart_path),"%s",path);
 }
 cart_size=(uint32_t)n; rewind(cart); return (int)cart_size;
}
const char *host_cart_path(void) { return cart ? cart_path : NULL; }
uint32_t sys_cart_size(void) { return cart ? cart_size : 0; }
/* The custom-map slot (sys_slot): memory behind the ROM file, allocated at
 * the first write. */
#define HOST_SLOT_MAX (64u*1024u*1024u)
static uint8_t *slot_mem;
static uint32_t slot_base(void) { return (cart_size+0xffffu)&~0xffffu; }
uint32_t sys_slot(uint32_t *bytes)
{
 *bytes=cart ? HOST_SLOT_MAX : 0u;
 return cart ? slot_base() : 0u;
}
int host_slot_write(uint32_t offset,const void *bytes,uint32_t count)
{
 uint32_t base=slot_base();
 if(!cart || offset<base || count>HOST_SLOT_MAX || offset-base>HOST_SLOT_MAX-count)return -1;
 if(!slot_mem && !(slot_mem=calloc(1,HOST_SLOT_MAX)))return -1;
 memcpy(slot_mem+(offset-base),bytes,count);
 return 0;
}
int host_slot_load(const char *path,uint32_t *rom,uint32_t *bytes)
{
 FILE *f=fopen(path,"rb"); uint8_t chunk[65536]; size_t got; uint32_t at;
 if(!f)return -1;
 *rom=slot_base(); at=*rom;
 while((got=fread(chunk,1,sizeof(chunk),f))>0) {
  if(host_slot_write(at,chunk,(uint32_t)got)) { fclose(f); return -1; }
  at+=(uint32_t)got;
 }
 fclose(f);
 *bytes=at-*rom;
 return 0;
}
int sys_read_start(void *dst,uint32_t offset,uint32_t n)
{
 uint32_t us;
 if(!cart || n>B64_IO_PIECE || read_result)return -1;
 if(n>cart_size || offset>cart_size-n) {
  uint32_t base=slot_base();
  if(!slot_mem || offset<base || offset-base>HOST_SLOT_MAX-n)return -1;
  B64_RACE_WRITE(dst,n,"cart read");
  us=(n*195u+1023u)/1024u; frame_bus_us+=us; total_bus_us+=us;
  memcpy(dst,slot_mem+(offset-base),n); read_result=1;
  return 0;
 }
 B64_RACE_WRITE(dst,n,"cart read");
 us=(n*195u+1023u)/1024u; frame_bus_us+=us; total_bus_us+=us;
 read_result=fseek(cart,(long)offset,SEEK_SET) || fread(dst,1,n,cart)!=n ? -1 : 1;
 return 0;
}
int sys_read_poll(void) { int result=read_result; read_result=0; return result; }
void sys_io_frame_begin(void) { frame_bus_us=0; }
uint32_t sys_io_frame_us(void) { return frame_bus_us; }
uint64_t sys_io_total_us(void) { return total_bus_us; }
#if !B64_PC
void sys_present(const uint16_t *p) { memcpy(pixels,p,B64_WIDTH*B64_HEIGHT*2u); presented=1; }
int sys_shot(const char *path)
{
 FILE *f; unsigned i; int failed=0;
 if(!presented)return 1;
 f=fopen(path,"wb");
 if(!f)return -1;
 if(fprintf(f,"P6\n%d %d\n255\n",B64_WIDTH,B64_HEIGHT)<0)failed=1;
 for(i=0;i<B64_WIDTH*B64_HEIGHT;++i) {
  unsigned r=pixels[i]>>11&31,g=pixels[i]>>6&31,b=pixels[i]>>1&31;
  uint8_t rgb[3]={(uint8_t)(r<<3|r>>2),(uint8_t)(g<<3|g>>2),(uint8_t)(b<<3|b>>2)};
  if(fwrite(rgb,1,3,f)!=3)failed=1;
 }
 if(fclose(f))failed=1;
 return failed?-1:0;
}
#endif
void sys_quit(int status) { if(cart)fclose(cart); exit(status); }
void sys_shot_base(const char *path) { shot_base=path; }
int sys_shot_index(unsigned index)
{
 char path[512]; const char *dot;
 if(!shot_base)return 1;
 dot=strrchr(shot_base,'.');
 if(!dot || strchr(dot,'/'))dot=shot_base+strlen(shot_base);
 if(snprintf(path,sizeof(path),"%.*s-%02u%s",(int)(dot-shot_base),shot_base,index,dot)>=(int)sizeof(path))return -1;
 return sys_shot(path);
}
uint32_t sys_time_us(void)
{
 struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
 return (uint32_t)((uint64_t)t.tv_sec*1000000u+(uint32_t)t.tv_nsec/1000u+total_bus_us)+clock_offset;
}
uint32_t sys_profile_ticks(void) { return sys_time_us(); }
uint32_t sys_profile_us(uint32_t elapsed) { return elapsed; }
void sys_test_clock_rebase(uint32_t target)
{
#if B64_TEST
 clock_offset+=target-sys_time_us();
#else
 (void)target;sys_error("clock rebase requires B64_TEST=1");
#endif
}
typedef struct { const char *name; uint32_t pages; int loaded; } model_t;
#define MODEL(n) {#n,B64_UNIT_PAGES_##n,0},
static model_t models[]={B64_UNITS(MODEL)};
#undef MODEL
void sys_code_init(void) { }
int sys_code_context_ok(void) { return 1; } /* Host model has no ISR callbacks. */
const void *sys_code_find(const char *name,uint32_t *pages)
{
 unsigned i;
 for(i=0;i<sizeof(models)/sizeof(models[0]);++i)if(!strcmp(name,models[i].name)) {
  *pages=models[i].pages; return &models[i];
 }
 sys_error("code unit %s missing",name);
}
void sys_code_load(const void *unit,void *const *frames,uint32_t count)
{
 model_t *u=(model_t *)unit;
 if(!frames || count!=u->pages || u->loaded || sys_code_entries()+(count+1)/2>32)sys_error("host code load/TLB capacity");
 u->loaded=1;
}
void sys_code_unload(const void *unit)
{
 model_t *u=(model_t *)unit;
 if(!u->loaded)sys_error("host code unload state");
 u->loaded=0;
}
unsigned sys_code_wired(void) { return 1; }
unsigned sys_code_entries(void)
{
 unsigned i,count=sys_code_wired();
 for(i=0;i<sizeof(models)/sizeof(models[0]);++i)if(models[i].loaded)count+=(models[i].pages+1)/2;
 return count;
}
void sys_code_probe(const void *unit,int loaded)
{
 const model_t *u=unit;
 if(u->loaded!=loaded)sys_error("host code residency mismatch");
 log_printf("code: probe %s mapped_pages=%lu expected=%lu\n",u->name,(unsigned long)(loaded ? u->pages : 0),(unsigned long)(loaded ? u->pages : 0));
}
void sys_code_before_call(const void *unit)
{ const model_t *u=unit; if(!u->loaded)sys_error("code unit %s not loaded",u->name); }
/* The step-aside's pointer check. The host build puts the code and
 * read-only data of each unit that steps aside in a section of its own
 * (b64u_NAME, engine/render/module.mk), so its range is known here. The
 * words scanned: the image's data and bss without the RDRAM model's
 * carved rows (texels and map words would match by chance), plus the game
 * state row, where the game keeps its tables; `skip` (the engine's
 * dispatch table, the one allowed reference) is left out. */
extern char __data_start[],_end[];
#define ASIDE(n) extern const char __start_b64u_##n[] __attribute__((weak)),__stop_b64u_##n[] __attribute__((weak));
ASIDE(test) ASIDE(split) ASIDE(bake)
#undef ASIDE
static void aside_scan(const char *name,const uint8_t *lo,const uint8_t *hi,uintptr_t a,uintptr_t b,
                       const uint8_t *skip,uint32_t skip_bytes)
{
 const uint8_t *p;
 for(p=(const uint8_t *)(((uintptr_t)lo+3u)&~(uintptr_t)3u);p+4<=hi;p+=4) {
  uintptr_t v;
  if(p>=skip && p<skip+skip_bytes)continue;
  memcpy(&v,p,sizeof(v));
  if(v>=a && v<b)sys_error("code unit %s steps aside while resident data at %p points into it (%p)",name,(const void *)p,(void *)v);
 }
}
void sys_code_aside_check(const void *unit,const void *skip,uint32_t skip_bytes)
{
 static const struct { const char *name; const char *lo,*hi; } ranges[]={
#define ASIDE(n) {#n,__start_b64u_##n,__stop_b64u_##n},
  ASIDE(test) ASIDE(split) ASIDE(bake)
#undef ASIDE
 };
 const model_t *u=unit; b64_mem_stats_t s; unsigned i;
 for(i=0;i<sizeof(ranges)/sizeof(ranges[0]);++i)if(!strcmp(ranges[i].name,u->name))break;
 if(i==sizeof(ranges)/sizeof(ranges[0]) || !ranges[i].lo || ranges[i].hi<=ranges[i].lo)
  sys_error("code unit %s steps aside and the host build has no section b64u_%s for its check",u->name,u->name);
 aside_scan(u->name,(const uint8_t *)__data_start,rdram,(uintptr_t)ranges[i].lo,(uintptr_t)ranges[i].hi,skip,skip_bytes);
 aside_scan(u->name,rdram+sizeof(rdram),(const uint8_t *)_end,(uintptr_t)ranges[i].lo,(uintptr_t)ranges[i].hi,skip,skip_bytes);
 b64_mem_stats(B64_MEM_state,&s);
 aside_scan(u->name,s.base,s.base+s.used,(uintptr_t)ranges[i].lo,(uintptr_t)ranges[i].hi,skip,skip_bytes);
}
