/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "b64/engine.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/code.h"
#include "b64/res.h"
#include "b64/snd.h"
#include "b64/net.h"
#include "b64/in.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/test/play.h"
#include "engine/net/qw_client.h"
#include "engine/ui/online.h"
#include "engine/res/glue.h"
#include "plat/host/host.h"
#include "plat/host/custom.h"
/* The front end's JOIN SERVER (engine/ui/online.h, b64/ui.h net): a link
 * when the environment names one (plat/host/net.c). B64_NET_SOCKET (the
 * bridge, as the cart) or B64_NET_BROWSE (the in-process bridge, as the
 * PC's, B64_NET_UDP its first entry): the server browser; B64_NET_UDP
 * alone: that server, joined at once. */
int sys_net_link(void)
{
 const char *u=getenv("B64_NET_UDP"),*s=getenv("B64_NET_SOCKET"),*b=getenv("B64_NET_BROWSE");
 if(b && *b)return 1;
 if(u && *u)return 3;
 return s && *s ? 1 : 0;
}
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
/* The client's ticks follow the wall clock: sys_time_us also counts the
 * emulated bus time of cart reads, which would run the client fast against
 * the server. */
static uint32_t wall_us(void)
{ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint32_t)((uint64_t)t.tv_sec*1000000u+(uint32_t)t.tv_nsec/1000u); }
/* The usercmd stamped for server tick `stamp` from the route's tick
 * stamp + 1 (b64_qw_call.cmd_input), so a session replays the same whatever
 * the join timing: slot K's input runs (player 0's when the route has one
 * player's), or without runs port K's pad events. Stamps only grow. */
static struct { b64_route_t *route; int slot; uint32_t next; uint16_t held; b64_input_t p0; } stamp;
static void stamp_input(uint32_t tick, game_input_t *in)
{
 b64_route_t *r=stamp.route; uint32_t t=tick+1u,slot=(uint32_t)(stamp.slot>=0 ? stamp.slot : b64_qw_client_player());
 if(slot>=B64_ROUTE_PORTS)slot=0;
 if(r->runs) { b64_route_game_input(r,r->run_count[slot] ? slot : 0u,t,in); return; }
 while(stamp.next<t)stamp.p0=b64_route_tick(r,stamp.next++);
 { b64_input_t pad=slot ? r->inputs[slot] : stamp.p0; b64_input_game(pad,stamp.held,in); stamp.held=pad.buttons; }
}
/* The QW test client (docs/design/net-qw.md 11.1): joins the server
 * named by B64_NET_UDP or B64_NET_SOCKET, then on the real clock one
 * client tick per `tick_us`, usercmds by stamp from the route
 * (stamp_input), the route's tick count once PLAYING, then BYE. Exit 0
 * after the last tick, 1 when dropped. */
static void client(b64_route_t *route,const char *name,int slot_arg,int draw,uint32_t tick_us)
{
 b64_qw_join_t join; uint32_t next,played=0,ticks=0,k; int s; game_input_t none;
 memset(&join,0,sizeof(join));
 memset(&none,0,sizeof(none));
 join.rate=1; join.reach=B64_QW_REACH_N64;
 strncpy(join.name,name,sizeof(join.name)-1u);
 if(b64_play_online_begin(&join))sys_error("client: no link (B64_NET_UDP or B64_NET_SOCKET)");
 stamp.route=route; stamp.slot=slot_arg; b64_qw_call.cmd_input=stamp_input;
 next=wall_us();
 for(;;) {
  b64_play_online_receive(NULL);
  log_flush();   /* the harness times lines as they arrive */
  s=b64_qw_client_state();
  if(s==B64_QW_DROPPED || played>=route->ticks)break;
  if((int32_t)(wall_us()-next)<0) { host_nap(); continue; }
  next+=tick_us;
  b64_io_frame(); for(k=0;k<64u;++k)b64_io_pump();
  code_frame(ticks); b64_snd_tick(ticks); b64_snd_pump();
  ++ticks;
  played+=s==B64_QW_PLAYING || s==B64_QW_INTERRUPTED;
  b64_play_online_tick(&none);   /* the usercmds come from stamp_input; LOADING while loading */
  if(draw)b64_play_online_draw(played,0,NULL);
 }
 b64_qw_client_report();
 b64_play_online_end();   /* the BYEs leave as the link closes */
 log_flush();
 sys_quit(s==B64_QW_DROPPED ? 1 : 0);
}
int main(int argc,char **argv)
{
 const char *route_path=NULL,*shot=NULL,*cart=NULL,*table=NULL,*name="player"; uint8_t route_data[B64_ROUTE_MAX];
 uint16_t *pixels=NULL; b64_route_t route; uint32_t i,batch=1; b64_pace_t pace;
 int unit=0,small=0,unloaded=0,online=0,draw=0,slot=-1,units=0; uint32_t tick_us=33333u,plant=0,plant_save=0;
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
  else if(!strcmp(argv[i],"--client"))online=1;
  else if(!strcmp(argv[i],"--draw"))draw=1;
  else if(!strcmp(argv[i],"--name") && i+1<(uint32_t)argc)name=argv[++i];
  else if(!strcmp(argv[i],"--input-slot") && i+1<(uint32_t)argc)slot=atoi(argv[++i]);
  else if(!strcmp(argv[i],"--tick-us") && i+1<(uint32_t)argc)tick_us=(uint32_t)strtoul(argv[++i],NULL,10);
  else if(!strcmp(argv[i],"--units"))units=1;
  else if(!strcmp(argv[i],"--plant-frames") && i+1<(uint32_t)argc)plant=(uint32_t)strtoul(argv[++i],NULL,10);
  else if(!strcmp(argv[i],"--plant-save-unit") && i+1<(uint32_t)argc)plant_save=(uint32_t)strtoul(argv[++i],NULL,10);
  else sys_error("usage: b64-host [--cart rom] [--route path] [--shot path] [--filetable path] [--batch 1..4] "
                 "[--selftest|--pool-small|--unloaded|--units] [--plant-frames N] [--plant-save-unit N] "
                 "[--client [--draw] [--name NAME] [--input-slot K] [--tick-us N]]");
 }
 if(online && (!route_path || slot>=(int)B64_ROUTE_PORTS || !tick_us))sys_error("--client needs --route, --input-slot 0..%u",B64_ROUTE_PORTS-1u);
 if(cart && sys_cart_open(cart)<0)sys_error("cart: cannot open %s",cart);
 sys_shot_base(shot);
 b64_eng_boot();
 if(table) { filetable_report(table); sys_quit(0); }
 if(small) {
  uint32_t row=B64_POOL_BYTES(state);
  mem_limit(B64_MEM_state,row-1u);
  (void)b64_mem_alloc(B64_MEM_state,row);
  sys_error("pool-small control escaped");
 }
 code_boot();
 /* The fit proof's (tools/cook/codefit.py): the unit table; frames taken
  * for good and the game's save unit's pages (its negative controls). */
 if(units) {
  code_units_log();
  b64_rate_boot();
  if(b64_game_decl()->save_unit)log_printf("code: game save unit %s\n",b64_game_decl()->save_unit);
  if(b64_game_decl()->play_units) {
   const char *p=b64_game_decl()->play_units;
   while(*p) {
    int n=0;
    while(*p==' ')++p;
    while(p[n] && p[n]!=' ')++n;
    if(n)log_printf("code: game play unit %.*s\n",n,p);
    p+=n;
   }
  }
  log_flush(); sys_quit(0);
 }
 if(plant)code_plant(plant);
#if B64_SW
 b64_plant_save_pages=plant_save;
#else
 if(plant_save)sys_error("--plant-save-unit: a build without Shadow Warrior counts no game save unit");
#endif
 if(unloaded) {
  code_loading_begin();code_load("test");
  if(code_call("test",0)!=156)sys_error("code test rodata mismatch");
  code_unload("test");code_loading_end();
  (void)code_call("test",0);sys_error("unloaded control escaped");
 }
 if(unit)sys_quit(b64_selftest());
 b64_snd_boot();
 /* B64_OVERLAY=SLOT: a custom map's slot image mounted over the pack
  * (the cook's fit proof, tools/cook/n64_custom.py; tests). */
 {
  const char *ov=getenv("B64_OVERLAY"); char why[48];
  if(ov && *ov && host_overlay_mount_file(ov,NULL,NULL,why))sys_error("overlay: %s: %s",ov,why);
 }
 if(route_path) {
  size_t n=slurp("route",route_path,route_data,sizeof(route_data));
  if(b64_route_open(&route,route_data,(uint32_t)n))sys_error("route: invalid bytecode");
  b64_eng_start(route.seed);
  if(online)client(&route,name,slot,draw,tick_us);
  if(!route.map) { pixels=mem_borrow_boot_card(); b64_boot_card(pixels); sys_present(pixels); }
  b64_scene_begin(&route);
  /* The cart's loop (plat/n64/main.c) without its clock: a fixed number of
   * ticks per render, `--batch` (default 1: every tick drawn), so that a
   * run is the same every time; the scene's own flags end a batch as on
   * the cart. The clock-wrap scene waits for the clock tick by tick. */
  b64_pace_begin(&pace,sys_time_us());
  for(i=0;!b64_scene_ended();) {
   uint32_t due=batch<b64_scene_batch() ? batch : b64_scene_batch(),flags=0,drawn;
   if(route.probe==B64_PROBE_CLOCK_WRAP)while(!b64_pace_due(&pace,sys_time_us(),1)) { }
   /* A front-end scene playing online (JOIN SERVER) runs on the clock too,
    * receiving every pass (engine/ui/online.h). */
   if(b64_front_pass())while(!b64_pace_due(&pace,sys_time_us(),1)) { (void)b64_front_pass(); host_nap(); }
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
 b64_snd_report(); sys_memory_report(); code_log();
 if(shot && sys_shot(shot)<0)sys_error("shot: write failed");
 log_flush(); sys_quit(0);
}
