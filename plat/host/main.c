/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/engine.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/code.h"
#include "b64/res.h"
#include "b64/snd.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "plat/host/host.h"
static size_t slurp(const char *what,const char *path,uint8_t *data,size_t capacity)
{
 FILE *f=fopen(path,"rb"); size_t n;
 if(!f)sys_error("%s: cannot open %s",what,path);
 n=fread(data,1,capacity,f);
 if(ferror(f) || !feof(f))sys_error("%s: read or size",what);
 fclose(f);
 return n;
}
/* tools/restab's cross-check: the engine's reader judges the built table. */
static void filetable_report(const char *path)
{
 /* One byte more than the largest table, so that end of file is seen. */
 static uint8_t data[B64_FILE_HEADER+B64_FILE_ENTRY*B64_FILE_MAX+1u];
 b64_filetable_t table; uint32_t i;
 size_t n=slurp("filetable",path,data,sizeof(data));
 if(b64_filetable_open(&table,data,(uint32_t)n))sys_error("filetable: invalid %s",path);
 log_printf("filetable: count=%lu end=%lu\n",(unsigned long)table.count,(unsigned long)table.pack_size);
 for(i=0;i<table.count;++i) {
  const uint8_t *e=data+B64_FILE_HEADER+B64_FILE_ENTRY*i; b64_file_t file;
  if(b64_file_find(&table,b64_be32(e),&file))sys_error("filetable: lookup %lu",(unsigned long)b64_be32(e));
  log_printf("file: id=%lu offset=%lu size=%lu crc=%08lx stored=%lu room=%lu\n",(unsigned long)file.id,(unsigned long)file.offset,
             (unsigned long)file.size,(unsigned long)file.crc,(unsigned long)file.stored,(unsigned long)file.room);
 }
 log_flush();
}
int main(int argc,char **argv)
{
 const char *route_path=NULL,*shot=NULL,*cart=NULL,*table=NULL; uint8_t route_data[B64_ROUTE_MAX];
 uint16_t *pixels=NULL; b64_route_t route; uint32_t i,batch=1; b64_pace_t pace;
 int unit=0,small=0,unloaded=0;
 for(i=1;i<(uint32_t)argc;++i) {
  if(!strcmp(argv[i],"--route") && i+1<(uint32_t)argc)route_path=argv[++i];
  else if(!strcmp(argv[i],"--shot") && i+1<(uint32_t)argc)shot=argv[++i];
  else if(!strcmp(argv[i],"--cart") && i+1<(uint32_t)argc)cart=argv[++i];
  else if(!strcmp(argv[i],"--filetable") && i+1<(uint32_t)argc)table=argv[++i];
  else if(!strcmp(argv[i],"--batch") && i+1<(uint32_t)argc) {
   batch=(uint32_t)strtoul(argv[++i],NULL,10);
   if(batch<1 || batch>B64_PACE_BATCH)sys_error("--batch takes 1..%u",B64_PACE_BATCH);
  }
  else if(!strcmp(argv[i],"--selftest"))unit=1;
  else if(!strcmp(argv[i],"--pool-small"))small=1;
  else if(!strcmp(argv[i],"--unloaded"))unloaded=1;
  else sys_error("usage: b64-host [--cart rom] [--route path] [--shot path] [--filetable path] [--batch 1..4] "
                 "[--selftest|--pool-small|--unloaded]");
 }
 if(cart && sys_cart_open(cart)<0)sys_error("cart: cannot open %s",cart);
 sys_shot_base(shot);
 b64_eng_boot();
 if(table) { filetable_report(table); sys_quit(0); }
 if(small) {
  mem_limit(B64_MEM_state,B64_BYTES_state-1u);
  (void)b64_mem_alloc(B64_MEM_state,B64_BYTES_state);
  sys_error("pool-small control escaped");
 }
 code_boot();
 if(unloaded) {
  code_loading_begin();code_load("test");
  if(code_call("test",0)!=156)sys_error("code test rodata mismatch");
  code_unload("test");code_loading_end();
  (void)code_call("test",0);sys_error("unloaded control escaped");
 }
 if(unit)sys_quit(b64_selftest());
 b64_snd_boot();
 if(route_path) {
  size_t n=slurp("route",route_path,route_data,sizeof(route_data));
  if(b64_route_open(&route,route_data,(uint32_t)n))sys_error("route: invalid bytecode");
  b64_eng_start(route.seed);
  if(!route.map) { pixels=mem_borrow_boot_card(); b64_boot_card(pixels); sys_present(pixels); }
  b64_scene_begin(&route);
  /* The cart's loop (plat/n64/main.c) without its clock: a fixed number of
   * ticks per render, `--batch` (default 1: every tick drawn), so that a
   * run is the same every time; the scene's own flags end a batch as on
   * the cart. The clock-wrap scene waits for the clock tick by tick. */
  b64_pace_begin(&pace,sys_time_us());
  for(i=0;i<route.ticks;) {
   uint32_t due=batch<b64_scene_batch() ? batch : b64_scene_batch(),flags=0,drawn;
   if(route.probe==B64_PROBE_CLOCK_WRAP)while(!b64_pace_due(&pace,sys_time_us(),1)) { }
   while(due--) {
    (void)b64_pace_take(&pace,sys_time_us());
    code_frame(i);b64_eng_tick(b64_route_tick(&route,i++));b64_snd_pump();
    flags=b64_scene_after();
    if(flags)break;
   }
   drawn=sys_time_us();
   b64_scene_draw();
   b64_pace_frame(&pace,i,drawn,sys_time_us());
   if(flags&B64_SCENE_RESTART)b64_pace_restart(&pace,sys_time_us());
  }
  b64_pace_report(&pace,sys_time_us());
  b64_scene_clock_report();
  if(pixels) { b64_boot_card(pixels); sys_present(pixels); }
  log_printf("scene: ticks=%lu state=%08lx\n",(unsigned long)b64_eng_state()->tick,
             (unsigned long)b64_state_hash(b64_eng_state()));
 }
 else { pixels=mem_borrow_boot_card(); b64_boot_card(pixels); sys_present(pixels); }
 b64_snd_report(); sys_memory_report();
 if(shot && sys_shot(shot)<0)sys_error("shot: write failed");
 log_flush(); sys_quit(0);
}
