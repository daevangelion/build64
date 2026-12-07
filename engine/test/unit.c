/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc): focused host
 * checks of the skeleton. The pool rows, route format, file table and
 * rejected operations checked here are build64's. */
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>
#include "b64/io.h"
#include "b64/engine.h"
#include "b64/eng.h"
#include "b64/mem.h"
#include "b64/fixed.h"
#include "b64/res.h"
#include "b64/code.h"
#include "b64/tiles.h"
#include "b64/gpu.h"
#include "game_select.h"
#include "engine/res/maskbits.h"
#include "engine/res/glue.h"
#include "engine/render/rintern.h"
#include "engine/mem/pool.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/render/split.h"
#include "plat/host/host.h"
#define CHECK(x) do { ++checks; if(!(x)) { fprintf(stderr,"unit FAIL line=%d %s\n",__LINE__,#x); return 1; } } while(0)
static void wr(uint8_t *p,uint32_t x)
{ p[0]=(uint8_t)(x>>24);p[1]=(uint8_t)(x>>16);p[2]=(uint8_t)(x>>8);p[3]=(uint8_t)x; }
static void double_load_frame(uint32_t frame,void *context)
{
 (void)frame;(void)context;
 code_load("test");code_unload("test");code_load("test");
}
enum { OVERFLOW_BASE=100 };
/* Synthetic texel masks (docs/formats/n64-masks.md): a bits section held in memory. */
static uint8_t mask_section[192];
static const uint8_t *mask_block(uint32_t block,void *context) { (void)context; return mask_section+block*B64_MASK_BLOCK; }
#if B64_GAME_IS_TEST
/* The test game's units (engine/test/units.def). */
static const char *const unit_a[]={"tgame_a"},*const unit_ab[]={"tgame_a","tgame_b"},*const unit_bc[]={"tgame_b","tgame_c"};
static const char *const unit_aa[]={"tgame_a","tgame_a"},*const unit_ac[]={"tgame_a","tgame_c"},*const unit_c[]={"tgame_c"};
#endif
static const char *const unit_engine[]={"test"};
/* The step-aside's planted pointer: resident data pointing into unit test. */
extern uint32_t b64_unit_test(uint32_t);
static uint32_t (*volatile planted)(uint32_t);
/* A packet route (b64/route.h flag 128), opened in the parent, replayed by
 * operation 33 under Blood's declaration (packet_bytes 0). */
static b64_route_t packet_route;
/* Run one operation in a child; it must die through sys_error (exit 1) with
 * the stated reason on stderr. */
static int operation_rejected(int operation,const char *reason)
{
 int fd[2],status; pid_t child; char message[256]; size_t used=0;
 if(pipe(fd))return 0;
 child=fork();
 if(child<0) { close(fd[0]); close(fd[1]); return 0; }
 if(!child) {
  close(fd[0]); if(dup2(fd[1],2)<0)_exit(99); close(fd[1]);
  switch(operation) {
  case 0: (void)mem_borrow_boot_card();(void)mem_borrow_boot_card();break;
  case 1: (void)mem_borrow_boot_card();b64_mem_reset(B64_MEM_tiles);break;
  case 2: (void)b64_mem_alloc(B64_MEM_tiles,16);(void)mem_borrow_boot_card();break;
  case 3: code_load("test");break;
  case 4: code_loading_end();break;
  case 5: code_loading_begin();code_load("invalid-unit!");break;
  case 6: code_loading_begin();code_load("test");(void)code_call("test",UINT32_MAX);break;
  case 7: code_loading_begin();code_set_frame_handler(double_load_frame,NULL);code_loading_end();code_frame(0);break;
  case 8: code_frame(1000);code_loading_begin();code_load("init");break;
  case 9: (void)eng_game_state_alloc(B64_POOL_BYTES(state)+1u);break;
  case 10: (void)b64_mem_alloc(B64_MEM_fb,16);break;
  case 11: mem_library_claim(B64_MEM_map);(void)b64_mem_alloc(B64_MEM_map,16);break;
  case 12: mem_boot_carve((void *)(uintptr_t)4096,1);break;
  case 13: (void)b64_mem_alloc(B64_MEM_COUNT,16);break;
  case 14: (void)b64_mem_alloc(B64_MEM_map,16);mem_limit(B64_MEM_map,64);break;
  case 15: b64_mem_reset(B64_MEM_stack);break;
  case 16: code_frame(7);code_frame(7);break;
  case 17: code_closure(NULL,0,0);break;
  case 18: code_loading_begin();code_closure(unit_engine,1,0);break;
  case 19: eng_code_units(NULL,0);break;
  /* The step-aside (code_aside): a resident pointer into the unit, a second
   * open one; the map start's pause guard (code_map_log). */
  case 30: code_loading_begin();code_load("test");planted=b64_unit_test;code_aside(unit_engine,1);break;
  case 31: code_loading_begin();code_aside(unit_engine,1);code_aside(unit_engine,1);break;
  case 32: code_map_log("e6m5",B64_BYTES_code/4096u+1u);break;
  case 33: { game_decl_t blood={30u,GAME_PAD_BLOOD,0u,0u,NULL,0u,NULL}; game_input_t gi; b64_rate_set(&blood);
   b64_route_game_input(&packet_route,0,1,&gi); break; }
  /* A pad layout past the last (GAME_PAD_DUKE + 1). */
  case 36: { game_decl_t d={30u,GAME_PAD_DUKE+1u,10u,0u,NULL,0u,NULL}; b64_rate_set(&d); break; }
  /* The tile arena lent to engine/save: never inside a frame, before boot, or returned unlent. */
  case 26: { b64_gpu_view_t v; uint32_t n; v.horizon_q8=120*256; v.clear=1; b64_gpu_frame_begin(&v); (void)b64_tiles_borrow(&n); break; }
  case 27: { uint32_t n; (void)b64_tiles_borrow(&n); break; }
  case 28: b64_tiles_return();break;
#if B64_GAME_IS_TEST
  case 20: code_loading_begin();code_closure(unit_aa,2,0);break;
  case 21: code_loading_begin();code_load("tgame_c");code_closure(unit_c,1,0);break;
  /* tgame_a (2 pages) fits beside 30 kept-free frames, tgame_c (3) does not. */
  case 22: code_loading_begin();code_closure(unit_ac,2,30);break;
  /* a leaves (2 pages), b stays (1), c comes (3): 4 pages beside 29 kept-free frames do not fit. */
  case 23: code_loading_begin();code_closure(unit_ab,2,0);code_closure(unit_bc,2,29);break;
  case 24: code_loading_begin();code_closure(unit_a,1,0);code_closure(unit_a,1,31);break;
  case 25: code_loading_begin();code_closure(unit_a,1,0);code_unload("tgame_a");break;
  case 29: (void)eng_code_run("test",0);break;
  /* The game's save unit (docs/architecture.md 6) runs beside no match:
   * refused while split is loaded; without it the run goes past the guard
   * (the planted fatal after it). */
  case 34: case 35: { game_decl_t d={30u,GAME_PAD_BLOOD,0u,0u,"tgame_a",0u,NULL}; b64_rate_set(&d);
   if(operation==34) { code_loading_begin(); code_load("split"); code_loading_end(); }
   (void)eng_code_run("tgame_a",0); sys_error("save unit ran"); break; }
  /* The game's play units (docs/architecture.md 6), checked as a map start
   * ends: one the closure leaves out, an engine unit, then the control (both
   * loaded: the check passes and the planted fatal after it is reached). */
  case 37: case 38: case 39: {
   game_decl_t d={30u,GAME_PAD_BLOOD,0u,0u,NULL,0u,operation==37 ? "tgame_a  tgame_b" : operation==38 ? "test" : "tgame_a tgame_b"};
   b64_rate_set(&d);
   code_loading_begin(); code_closure(operation==39 ? unit_ab : unit_a,operation==39 ? 2u : 1u,0);
   b64_play_units_check("e1m1"); sys_error("play units loaded"); break; }
#endif
  default:
   /* One byte more than the row, for every pool that is an arena. */
   if(operation<OVERFLOW_BASE || operation>=OVERFLOW_BASE+B64_MEM_COUNT)_exit(98);
   (void)b64_mem_alloc(operation-OVERFLOW_BASE,mem_budget(operation-OVERFLOW_BASE)+1u);
  }
  _exit(0);
 }
 close(fd[1]);
 while(used<sizeof(message)-1) {
  ssize_t n=read(fd[0],message+used,sizeof(message)-1-used);
  if(n<0 && errno==EINTR)continue;
  if(n<=0)break;
  used+=(size_t)n;
 }
 message[used]=0; close(fd[0]);
 while(waitpid(child,&status,0)<0)if(errno!=EINTR)return 0;
 return WIFEXITED(status) && WEXITSTATUS(status)==1 && strstr(message,reason)!=NULL;
}
static void seal(uint8_t *route,uint32_t size) { wr(route+24,b64_crc32(0,route+32,size-32)); }
static void seal_table(uint8_t *table,uint32_t size) { wr(table+20,b64_crc32(b64_crc32(0,table,20),table+32,size-32)); }
/* The build table's PAK rows (include/b64/mem.h B64_PAK): outside the low
 * carve when the boot's table is that one (B64_PAK_TABLE). */
static const uint8_t pak_row[]={
#define B64_POOL(id, kib, kind) B64_##kind == B64_PAK,
#include B64_POOLS_DEF
#undef B64_POOL
};
/* Every stock 4 MiB pool table's rows (docs/architecture.md 4.1): 4,090 KiB,
 * 6 KiB reserve. Pak tables keep their own total. */
#define STOCK_KIB 4090u
int b64_selftest(void)
{
 unsigned checks=0,i; uint32_t total=0,pak=0,rng=1,bitmap[32]; uint8_t *end=NULL;
 b64_mem_stats_t p; mem_slots_t slots; void *first,*second;
 uint8_t route[B64_ROUTE_HEADER+12]={0}; b64_route_t r; b64_input_t in;
 for(i=0;i<B64_MEM_COUNT;++i) {
  b64_mem_stats((int)i,&p); CHECK(p.used<=p.budget);
  if(B64_PAK_TABLE && pak_row[i]) { pak+=p.budget; continue; }
  total+=p.budget;
  if(p.kind==B64_CARVE) { if(end)CHECK(end==p.base); end=p.base+p.budget; }
 }
#ifdef B64_POOLS_STOCK_DEF
 /* Shadow Warrior's two tables (include/b64/pools-sw*.def): the low rows
  * fill the stock 4 MiB less the reserve in both, the PAK rows fit the
  * Pak's two rooms, and a stock fb row holds the stock display. */
 CHECK(B64_MEM_COUNT==15 && total==(mem_pak() ? 4082u : STOCK_KIB)*1024u && pak<=B64_PAK_ROOM0_BYTES+B64_PAK_ROOM1_BYTES);
 CHECK(mem_pak() ? pak && !B64_POOL_BYTES(fb) && !B64_POOL_BYTES(zbuf) :
       !pak && B64_POOL_BYTES(fb)==2u*B64_WIDTH*B64_HEIGHT*2u && B64_POOL_BYTES(zbuf)==B64_WIDTH*B64_HEIGHT*2u);
#elif defined(B64_POOLS_GAME)
 /* A game's own stock table (include/b64/pools-duke.def, engine/test/module.mk):
  * the rows fill the stock 4 MiB less architecture 4.1's 6 KiB reserve, with
  * the stock display. */
 CHECK(B64_MEM_COUNT==15 && total==STOCK_KIB*1024u && B64_RDRAM_BYTES-total==6u*1024u && !pak);
 CHECK(B64_BYTES_fb==2u*B64_WIDTH*B64_HEIGHT*2u && B64_BYTES_zbuf==B64_WIDTH*B64_HEIGHT*2u);
#else
 /* docs/architecture.md section 4.1, row by row. */
 CHECK(B64_BYTES_image==712u*1024u && B64_BYTES_code==128u*1024u && B64_BYTES_stack==64u*1024u);
 CHECK(B64_BYTES_fb==300u*1024u && B64_BYTES_zbuf==150u*1024u && B64_BYTES_gpu==144u*1024u);
 CHECK(B64_BYTES_audio==128u*1024u && B64_BYTES_libheap==4u*1024u && B64_BYTES_map==664u*1024u);
 CHECK(B64_BYTES_tiles==1056u*1024u && B64_BYTES_lists==128u*1024u);
 CHECK(B64_BYTES_state==256u*1024u && B64_BYTES_io==48u*1024u);
 CHECK(B64_BYTES_gameres==112u*1024u && B64_BYTES_render==196u*1024u);
 CHECK(B64_MEM_COUNT==15 && total==STOCK_KIB*1024u && B64_RDRAM_BYTES-total==6u*1024u && !pak);
 CHECK(B64_BYTES_fb==2u*B64_WIDTH*B64_HEIGHT*2u && B64_BYTES_zbuf==B64_WIDTH*B64_HEIGHT*2u);
#endif
 CHECK(sizeof(void *)==4);
 {
  /* The pacer across the clock's wrap: ticks due by the clock, at most a
   * batch, the excess dropped and counted, a restart owing nothing. */
  uint32_t origin=UINT32_MAX-10000u,saved=b64_tick_due_us; b64_pace_t pace;
  b64_pace_begin(&pace,origin);
  CHECK(b64_pace_due(&pace,origin,4)==1 && b64_pace_take(&pace,origin)==origin && b64_tick_due_us==origin);
  b64_pace_frame(&pace,1,origin+60u,origin+100u);
  CHECK(pace.batches[1]==1 && pace.latency_worst==B64_FRAME_US+100u);
  CHECK(b64_pace_due(&pace,origin+B64_FRAME_US-1u,4)==0);
  CHECK(b64_pace_due(&pace,origin+3u*B64_FRAME_US,4)==3 && !pace.dropped);
  CHECK(b64_pace_take(&pace,origin+3u*B64_FRAME_US)==origin+B64_FRAME_US);
  CHECK(b64_pace_take(&pace,origin+3u*B64_FRAME_US+10u)==origin+2u*B64_FRAME_US);
  b64_pace_frame(&pace,3,origin+3u*B64_FRAME_US+20u,origin+3u*B64_FRAME_US+50u);
  CHECK(pace.batches[2]==1 && pace.latency_worst==3u*B64_FRAME_US+50u);
  CHECK(pace.win_sim==60u+20u && pace.win_draw==40u+30u);
  CHECK(b64_pace_due(&pace,origin+3u*B64_FRAME_US,4)==1 && b64_pace_take(&pace,origin)==origin+3u*B64_FRAME_US);
  CHECK(b64_pace_due(&pace,origin+10u*B64_FRAME_US,4)==4 && pace.dropped==3 && pace.next==origin+7u*B64_FRAME_US);
  CHECK(b64_pace_due(&pace,origin+10u*B64_FRAME_US,1)==1 && pace.dropped==6);
  b64_pace_restart(&pace,origin+20u*B64_FRAME_US);
  CHECK(b64_pace_due(&pace,origin+20u*B64_FRAME_US,4)==1 && pace.dropped==6);
  /* The time cap: another tick only if it would end within B64_PACE_BUSY_US. */
  b64_pace_begin(&pace,origin);
  (void)b64_pace_take(&pace,origin);
  CHECK(b64_pace_more(&pace,origin+B64_PACE_BUSY_US/3u) && !pace.capped);
  (void)b64_pace_take(&pace,origin+B64_PACE_BUSY_US/3u);
  CHECK(!b64_pace_more(&pace,origin+B64_PACE_BUSY_US*3u/4u) && pace.capped==1);
  CHECK(b64_pace_more(&pace,origin+B64_PACE_BUSY_US*2u/3u) && pace.capped==1);
  b64_tick_due_us=saved;
  CHECK((uint32_t)(50u-(UINT32_MAX-50u))==101u);
 }
 {
  uint32_t before=sys_time_us(),ticks=sys_profile_ticks(),after=sys_time_us();
  CHECK((uint32_t)(ticks-before)<=(uint32_t)(after-before));
  CHECK(sys_profile_us(0)==0);CHECK(sys_profile_us(1234567u)==1234567u);
  CHECK(sys_profile_us(UINT32_MAX)==UINT32_MAX); /* Host profile units are us. */
 }
 code_loading_begin();code_loading_begin();CHECK(!code_is_loaded("test"));
 code_load("test");CHECK(code_is_loaded("test") && code_call("test",123)==279u);
 code_loading_end();CHECK(code_call("test",321)==477u);
 code_unload("test");code_loading_end();CHECK(!code_is_loaded("test"));log_flush();
 CHECK(operation_rejected(0,"pool tiles duplicate boot-card borrow"));
 CHECK(operation_rejected(1,"pool tiles cannot reset active boot-card borrow"));
 CHECK(operation_rejected(2,"pool tiles boot-card borrow requires an empty row"));
 CHECK(operation_rejected(3,"code: transition outside loading/frame point"));
 CHECK(operation_rejected(4,"code: loading scope not open"));
 CHECK(operation_rejected(5,"code unit invalid-unit! unknown"));
 CHECK(operation_rejected(6,"code: transition while unit executing"));
 CHECK(operation_rejected(7,"code: more than one load in frame"));
 CHECK(operation_rejected(8,"code unit init boot only"));
 CHECK(operation_rejected(9,"pool state overflow"));
 CHECK(operation_rejected(10,"pool fb not an arena"));
 CHECK(operation_rejected(11,"pool map owned by library allocator"));
 CHECK(operation_rejected(12,"memory: duplicate mem_boot_carve"));
 CHECK(operation_rejected(13,"memory: invalid pool 15"));
 CHECK(operation_rejected(14,"pool map invalid limit"));
 CHECK(operation_rejected(15,"pool stack cannot reset"));
 CHECK(operation_rejected(16,"code: repeated frame transition point"));
 {
  /* A 5x3 tile at offset 70 (crossing into the second 64-byte block):
   * texels (2,1) = bit 7 and (4,2) = bit 14 transparent. */
  static const vec2_16_t sizes[4]={{5,3},{2,2},{0,0},{5,3}};
  uint32_t entries[4]={70,B64_MASK_TRANSPARENT,B64_MASK_OPAQUE,191}; int32_t x,y,n=0;
  memset(mask_section,0,sizeof(mask_section)); mask_section[70]=0x80; mask_section[71]=0x40;
  for(x=0;x<5;++x)for(y=0;y<3;++y)
   n+=b64_mask_texel(entries[0],3,x,y,mask_block,NULL)!=((x==2 && y==1) || (x==4 && y==2));
  CHECK(!n && b64_mask_texel(entries[1],2,1,1,mask_block,NULL)==1 && b64_mask_texel(entries[2],1,0,0,mask_block,NULL)==0);
  /* The directory check: a bitmap past the section's end, a transparent entry without texels. */
  CHECK(b64_mask_check(entries,3,sizes,192)==-1 && b64_mask_check(entries,4,sizes,192)==3);
  entries[3]=190; CHECK(b64_mask_check(entries,4,sizes,192)==-1);
  entries[3]=B64_MASK_OPAQUE; entries[2]=B64_MASK_TRANSPARENT; CHECK(b64_mask_check(entries,4,sizes,192)==2);
  entries[2]=B64_MASK_OPAQUE; entries[0]=8; CHECK(b64_mask_check(entries,4,sizes,192)==0);
 }
 CHECK(operation_rejected(17,"code: closure outside loading state"));
 CHECK(operation_rejected(18,"code unit test is the engine's, not a game unit"));
 CHECK(operation_rejected(19,"eng_code_units outside game_map_start"));
 /* A unit steps aside and comes back; a planted pointer into it, a second
  * step-aside and a pause that cannot fit are refused. */
 code_loading_begin(); code_load("test"); code_aside(unit_engine,1);
 CHECK(!code_is_loaded("test") && code_aside_active());
 code_aside_end(); CHECK(code_is_loaded("test") && !code_aside_active() && code_pages("test")>0);
 code_unload("test"); code_loading_end();
 CHECK(operation_rejected(30,"code unit test steps aside while resident data at"));
 CHECK(operation_rejected(31,"code: step-aside already open"));
 CHECK(operation_rejected(32,"code: map e6m5 keeps 0 frames and its pause needs 33 more"));
 CHECK(operation_rejected(26,"tiles: borrow inside a frame"));
 CHECK(operation_rejected(27,"tiles: borrow before boot"));
 CHECK(operation_rejected(28,"tiles: return without borrow"));
 /* Model views (n64-models.md 3): the nearest of 8 directions to the view
  * axis relative to the entry's ang, ties to the larger; no model section,
  * no model for any tile. */
 CHECK(r_model_view(0,0)==0 && r_model_view(1024<<16,0)==4 && r_model_view(1024<<16,1536)==6);
 CHECK(r_model_view(127<<16,0)==0 && r_model_view(128<<16,0)==1 && r_model_view((128<<16)-1,0)==0);
 CHECK(r_model_view(1920<<16,0)==0 && r_model_view((1919<<16)+65535,0)==7 && r_model_view(0,-512)==2);
 CHECK(r_model_view(5<<16,2047)==0 && r_model_view(1024<<16,256)==3 && r_model_view(0x7ffffff,0)==0);
 CHECK(eng_tile_model(558)==-1 && b64_tiles_model_of(-1)==-1);
 for(i=0;i<B64_MEM_COUNT;++i) {
  char reason[64];
  b64_mem_stats((int)i,&p);
  snprintf(reason,sizeof(reason),p.kind==B64_CARVE ? "pool %s overflow request=%lu" : "pool %s not an arena",p.name,(unsigned long)p.budget+1u);
  CHECK(operation_rejected(OVERFLOW_BASE+(int)i,reason));
 }
 first=b64_mem_alloc(B64_MEM_state,17); second=eng_game_state_alloc(1);
 CHECK((uint8_t *)second==(uint8_t *)first+32);
 b64_mem_stats(B64_MEM_state,&p); CHECK(p.used==33 && p.peak==33);
 b64_mem_reset(B64_MEM_state); b64_mem_stats(B64_MEM_state,&p); CHECK(!p.used && p.peak==33);
 first=b64_mem_alloc(B64_MEM_map,B64_BYTES_map);b64_mem_stats(B64_MEM_map,&p);
 CHECK(first==p.base && p.used==B64_BYTES_map);b64_mem_reset(B64_MEM_map);
 mem_slots_init(&slots,B64_MEM_io,64,bitmap,32);
 first=mem_slots_take(&slots,2,64); second=mem_slots_take(&slots,1,64);
 CHECK(first!=second && slots.used==3);
 memset(first,0xa5,128); memset(second,0x5a,64);
 mem_slots_release(&slots,first,2); CHECK(slots.used==1 && *(uint8_t *)second==0x5a);
 mem_slots_release(&slots,second,1); CHECK(!slots.used);
 CHECK(b64_fixed_mul(65536,-32768)==-32768); CHECK(b64_fixed_add(INT32_MAX,1)==INT32_MAX);
 CHECK(b64_random(&rng)==270369u); CHECK(b64_random(&rng)==67634689u);
 CHECK(b64_crc32(0,(const uint8_t *)"123456789",9)==0xcbf43926u);
 memcpy(route,"B64R",4);wr(route+4,B64_ROUTE_VERSION);wr(route+8,sizeof(route));wr(route+12,60);wr(route+16,1);wr(route+20,1);
 route[B64_ROUTE_HEADER+5]=1;route[B64_ROUTE_HEADER+6]=16;route[B64_ROUTE_HEADER+7]=240;seal(route,sizeof(route));
 CHECK(!b64_route_open(&r,route,sizeof(route)));in=b64_route_tick(&r,0);
 CHECK(!r.map && r.ticks==60 && r.seed==1 && in.buttons==1 && in.x==16 && in.y==-16);
 wr(route+28,B64_PROBE_CLOCK_WRAP);CHECK(!b64_route_open(&r,route,sizeof(route)) && r.probe==B64_PROBE_CLOCK_WRAP);
 wr(route+28,B64_PROBE_COUNT);CHECK(b64_route_open(&r,route,sizeof(route))<0);wr(route+28,B64_PROBE_NONE);
 /* The retired probe 9 is refused; a scene without a game runs up to 600 ticks. */
 wr(route+28,B64_PROBE_NET_RETIRED);CHECK(b64_route_open(&r,route,sizeof(route))<0);wr(route+28,B64_PROBE_NONE);
 wr(route+12,B64_SCENE_TICKS_MAX+1u);CHECK(b64_route_open(&r,route,sizeof(route))<0);
 wr(route+12,60);
 for(i=0;i<sizeof(route);++i)CHECK(b64_route_open(&r,route,i)<0);
 route[B64_ROUTE_HEADER+6]=81;seal(route,sizeof(route));CHECK(b64_route_open(&r,route,sizeof(route))<0);
 route[B64_ROUTE_HEADER+6]=16;memcpy(route+32,"e1m1",5);seal(route,sizeof(route));
 CHECK(!b64_route_open(&r,route,sizeof(route)) && r.map && !strcmp(r.map,"e1m1"));
 route[32]='E';seal(route,sizeof(route));CHECK(b64_route_open(&r,route,sizeof(route))<0);
 route[32]='1';seal(route,sizeof(route));CHECK(b64_route_open(&r,route,sizeof(route))<0);
 route[32]='e';seal(route,sizeof(route));
 wr(route+4,2);CHECK(b64_route_open(&r,route,sizeof(route))<0);wr(route+4,B64_ROUTE_VERSION);
 memset(route+32,'a',32);seal(route,sizeof(route));CHECK(b64_route_open(&r,route,sizeof(route))<0);
 memset(route+32,0,32);memcpy(route+32,"e1m1",5);route[40]='x';seal(route,sizeof(route));
 CHECK(b64_route_open(&r,route,sizeof(route))<0);
 memset(route+32,0,32);seal(route,sizeof(route));route[B64_ROUTE_HEADER+5]^=1;
 CHECK(b64_route_open(&r,route,sizeof(route))<0);route[B64_ROUTE_HEADER+5]^=1;
 wr(route+B64_ROUTE_HEADER+8,1);seal(route,sizeof(route));CHECK(b64_route_open(&r,route,sizeof(route))<0);
 wr(route+B64_ROUTE_HEADER+8,0);wr(route+B64_ROUTE_HEADER,60);seal(route,sizeof(route));CHECK(b64_route_open(&r,route,sizeof(route))<0);
 {
  /* Version 3, a play scene on input runs (2, 1 and 700 ticks) with a
   * session and a start picture, then one shot event. */
  uint8_t g[B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK+3*B64_ROUTE_RUN_BYTES+12]={0}; b64_route_t v; game_input_t gi;
  uint8_t *runs=g+B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK;
  memcpy(g,"B64R",4);wr(g+4,B64_ROUTE_VERSION_GAME);wr(g+8,sizeof(g));wr(g+12,800);wr(g+20,1);memcpy(g+32,"e1m1",5);
  memcpy(g+64,"blood",6);wr(g+80,3);wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_START);
  wr(g+88,B64_ROUTE_SESSION|4u<<8|GAME_SESSION_GOD|GAME_SESSION_GIVE1800|GAME_SESSION_NOEXIT);
  wr(runs,2);runs[4]=0x08;wr(runs+24,1);wr(runs+24+8,(uint32_t)-65536);wr(runs+48,700);wr(runs+48+16,GAME_IN_FIRE);runs[48+20]=3;
  wr(runs+72,5);wr(runs+72+8,B64_ROUTE_EVENT_SHOT);seal(g,sizeof(g));
  CHECK(!b64_route_open(&v,g,sizeof(g)) && v.play && v.start && !v.front && v.runs==3 && v.count==1 &&
        v.session==(B64_ROUTE_SESSION|0x407u) && v.hash_every==1 && !strcmp(v.game,"blood"));
  /* Input runs are scripted input: the scene ends, harness or not. */
  CHECK(!v.pads && !b64_route_endless(&v,0) && !b64_route_endless(&v,1));
  b64_route_game_input(&v,0,1,&gi);CHECK(gi.forward==2048 && !gi.turn);
  b64_route_game_input(&v,0,3,&gi);CHECK(!gi.forward && gi.turn==-65536);
  b64_route_game_input(&v,0,703,&gi);CHECK(gi.buttons==GAME_IN_FIRE && gi.weapon==3);
  b64_route_game_input(&v,0,704,&gi);CHECK(!gi.buttons && !gi.weapon);
  b64_route_game_input(&v,0,2,&gi);CHECK(gi.forward==2048);
  wr(g+88,B64_ROUTE_SESSION|5u<<8);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+88,B64_ROUTE_SESSION|8u);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+88,4u<<8);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+88,0);wr(g+92,1);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);wr(g+92,0);
  /* The state hash interval: flag 8 and word 28 of the block, 0..20000. */
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_START|B64_ROUTE_GAME_HASH);wr(g+92,B64_ROUTE_PLAY_TICKS);seal(g,sizeof(g));
  CHECK(!b64_route_open(&v,g,sizeof(g)) && v.play && v.start && v.hash_every==B64_ROUTE_PLAY_TICKS);
  wr(g+92,B64_ROUTE_PLAY_TICKS+1u);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_HASH);wr(g+92,0);seal(g,sizeof(g));
  CHECK(!b64_route_open(&v,g,sizeof(g)) && v.play && !v.start && !v.hash_every);
  /* One frame per tick (`render every-tick`): flag 16 with a play scene only. */
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_HASH|B64_ROUTE_GAME_EVERY);seal(g,sizeof(g));
  CHECK(!b64_route_open(&v,g,sizeof(g)) && v.play && v.every);
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_HASH);seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && !v.every);
  wr(g+84,B64_ROUTE_GAME_EVERY);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_PAD);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0); /* pad events beside runs */
  wr(g+84,B64_ROUTE_GAME_PLAY|256u);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_PACKETS);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0); /* runs not packets */
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_MATCH);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0); /* no match block */
  wr(g+84,B64_ROUTE_GAME_HASH);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+84,B64_ROUTE_GAME_START);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);
  wr(g+84,0);wr(g+20,0);wr(g+12,600);wr(g+8,sizeof(g)-12);seal(g,sizeof(g)-12);CHECK(b64_route_open(&v,g,sizeof(g)-12)<0); /* a trace: run of 700 */
  wr(runs+48,600);seal(g,sizeof(g)-12);CHECK(!b64_route_open(&v,g,sizeof(g)-12) && !v.play && v.runs==3);
 }
 {
  /* A 2-player match trace (flag 64): the 80-byte match block, player 0's
   * two runs, player 1's one. */
  uint8_t g[B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK+B64_ROUTE_MATCH_BYTES+3*B64_ROUTE_RUN_BYTES]={0}; b64_route_t v;
  game_input_t gi; game_match_t m;
  uint8_t *mb=g+B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK,*runs=mb+B64_ROUTE_MATCH_BYTES;
  memcpy(g,"B64R",4);wr(g+4,B64_ROUTE_VERSION_GAME);wr(g+8,sizeof(g));wr(g+12,10);memcpy(g+32,"bb1",4);
  memcpy(g+64,"blood",6);wr(g+80,3);wr(g+84,B64_ROUTE_GAME_MATCH);
  wr(mb,GAME_MODE_BLOODBATH);wr(mb+4,2);wr(mb+16,2);wr(mb+36,1);wr(mb+44,20);wr(mb+52,3);wr(mb+56,2);wr(mb+60,1);
  wr(runs,4);runs[4]=0x08;wr(runs+24,6);wr(runs+24+16,GAME_IN_FIRE);wr(runs+48,10);wr(runs+48+8,(uint32_t)-65536);
  seal(g,sizeof(g));
  CHECK(!b64_route_open(&v,g,sizeof(g)) && v.match && v.players==2 && v.pad_mask==3 && v.runs==3 && !v.play);
  CHECK(!split_route(&v,&m) && m.mode==GAME_MODE_BLOODBATH && m.players==2 && m.skill==2 && m.friendly_fire==1 &&
        m.frag_limit==20 && !m.time_limit_ticks);
  b64_route_game_input(&v,0,4,&gi);CHECK(gi.forward==2048);
  b64_route_game_input(&v,1,4,&gi);CHECK(gi.turn==-65536 && !gi.forward);
  b64_route_game_input(&v,0,5,&gi);CHECK(gi.buttons==GAME_IN_FIRE && !gi.forward);
  b64_route_game_input(&v,1,10,&gi);CHECK(gi.turn==-65536);
  b64_route_game_input(&v,0,10,&gi);CHECK(gi.buttons==GAME_IN_FIRE);
  b64_route_game_input(&v,2,1,&gi);CHECK(!gi.turn && !gi.forward && !gi.buttons);
  wr(mb+60,2);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);wr(mb+60,1);   /* runs per player against the count */
  wr(mb+56,1);wr(mb+64,1);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);   /* runs of a third player */
  wr(mb+56,2);wr(mb+64,0);
  /* the values: unit split's check (split_route) */
  wr(mb+52,1);seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && split_route(&v,&m)<0);wr(mb+52,3); /* player 1's pad */
  wr(mb+16,5);seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && split_route(&v,&m)<0);wr(mb+16,2); /* skill */
  wr(mb+56,3);wr(mb+60,0);seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && split_route(&v,&m)<0); /* no run */
  wr(mb+56,2);wr(mb+60,1);
  wr(mb+72,1);seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && !split_route(&v,&m) && m.drop_packs==1); /* drop packs */
  wr(mb+72,2);seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && split_route(&v,&m)<0);wr(mb+72,0);
  wr(mb+76,1);seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && split_route(&v,&m)<0);wr(mb+76,0); /* reserved */
  wr(mb+4,5);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);wr(mb+4,2);     /* players */
  wr(g+88,B64_ROUTE_SESSION|2u<<8);seal(g,sizeof(g));CHECK(b64_route_open(&v,g,sizeof(g))<0);wr(g+88,0); /* and a session */
  seal(g,sizeof(g));CHECK(!b64_route_open(&v,g,sizeof(g)) && !split_route(&v,&m));
 }
#if B64_SW
 /* (a build without Shadow Warrior, B64_SW 0, has no packet runs:
  * engine/test/route.c) */
 {
  /* Packet runs (flag 128, docs/specs/sw-sim.md 2.2): a trace of packet A
   * for 3 ticks and B for 2, then zero packets. */
  static uint8_t g[B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK+2*B64_ROUTE_RUN_BYTES];
  static const uint8_t pa[10]={0x09,0x03,0xda,0xfc,0xe4,0x05,0x00,0x00,0x04,0x80}; /* 777 -806 -28 5 -2147221504 */
  static const uint8_t pb[10]={0x01,0x00,0x00,0x00,0x7f,0x80,0x00,0x00,0x01,0x00}; /* 1 0 127 -128 65536 */
  static const uint8_t zero[GAME_PACKET_MAX];
  uint8_t *runs=g+B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK; b64_route_t v; game_input_t gi;
  game_decl_t saved=*b64_game_decl(),sw={40u,GAME_PAD_SW,B64_ROUTE_PACKET_BYTES,6144u,NULL,1u,NULL};
  uint32_t size=sizeof(g),k;
  memcpy(g,"B64R",4);wr(g+4,B64_ROUTE_VERSION_GAME);wr(g+8,size);wr(g+12,10);memcpy(g+32,"e1m1",5);
  memcpy(g+64,"sw",3);wr(g+80,2);wr(g+84,B64_ROUTE_GAME_PACKETS);
  wr(runs,3);runs[4]=B64_ROUTE_PACKET_BYTES;memcpy(runs+5,pa,10);
  wr(runs+24,2);runs[28]=B64_ROUTE_PACKET_BYTES;memcpy(runs+29,pb,10);seal(g,size);
  CHECK(!b64_route_open(&packet_route,g,size) && !packet_route.play && packet_route.runs==2);
  /* Blood declares no packet: replaying one is fatal. */
  CHECK(operation_rejected(33,"route: packet runs of 10 bytes, the game declares 0"));
  b64_rate_set(&sw);
  for(k=1;k<=7;++k) {
   const uint8_t *want=k<=3 ? pa : k<=5 ? pb : zero;
   b64_route_game_input(&packet_route,0,k,&gi);
   CHECK(gi.packet_bytes==B64_ROUTE_PACKET_BYTES && !memcmp(gi.packet,want,10) && !memcmp(gi.packet+10,zero,GAME_PACKET_MAX-10) &&
         !gi.forward && !gi.strafe && !gi.turn && !gi.look && !gi.buttons && !gi.weapon && !gi.item);
  }
  b64_route_game_input(&packet_route,0,2,&gi);CHECK(!memcmp(gi.packet,pa,10));   /* an earlier tick again */
  b64_route_game_input(&packet_route,0,0,&gi);CHECK(!gi.packet_bytes && !memcmp(gi.packet,zero,10));
  /* Negative control: the same bytes without the flag are game_input_t fields, no packet. */
  wr(g+84,0);seal(g,size);CHECK(!b64_route_open(&v,g,size));
  b64_route_game_input(&v,0,1,&gi);CHECK(!gi.packet_bytes && gi.forward==0x0a09 && gi.strafe==0x03da);
  wr(g+84,B64_ROUTE_GAME_PACKETS);
  /* The check: the byte count is 10, the bytes after the packet zero. */
  runs[28]=9;seal(g,size);CHECK(b64_route_open(&v,g,size)<0);
  runs[28]=GAME_PACKET_MAX+1;seal(g,size);CHECK(b64_route_open(&v,g,size)<0);runs[28]=B64_ROUTE_PACKET_BYTES;
  runs[15]=1;seal(g,size);CHECK(b64_route_open(&v,g,size)<0);runs[15]=0;
  runs[24+23]=1;seal(g,size);CHECK(b64_route_open(&v,g,size)<0);runs[24+23]=0;
  seal(g,size);CHECK(!b64_route_open(&v,g,size));
  /* The flag needs runs and is not a front-end scene's (controls: without it they open). */
  wr(g+80,0);size-=2*B64_ROUTE_RUN_BYTES;wr(g+8,size);
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_PACKETS);seal(g,size);CHECK(b64_route_open(&v,g,size)<0);
  wr(g+84,B64_ROUTE_GAME_PLAY);seal(g,size);CHECK(!b64_route_open(&v,g,size));
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT|B64_ROUTE_GAME_PACKETS);seal(g,size);CHECK(b64_route_open(&v,g,size)<0);
  wr(g+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT);seal(g,size);CHECK(!b64_route_open(&v,g,size));
  b64_rate_set(&saved);
 }
#endif
 {
  /* A 3-player play scene on pad events by port: tick 0 ports 0 and 2,
   * tick 3 port 1; a port holds until its next event. */
  uint8_t f[B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK+B64_ROUTE_MATCH_BYTES+3*12]={0}; b64_route_t v; b64_input_t in;
  uint8_t *mb=f+B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK,*ev=mb+B64_ROUTE_MATCH_BYTES;
  int32_t x0,y0,w,h;
  memcpy(f,"B64R",4);wr(f+4,B64_ROUTE_VERSION_GAME);wr(f+8,sizeof(f));wr(f+12,20);wr(f+20,3);memcpy(f+32,"e1m1",5);
  memcpy(f+64,"blood",6);wr(f+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_PAD|B64_ROUTE_GAME_MATCH);
  wr(mb,GAME_MODE_COOP);wr(mb+4,3);wr(mb+52,7);
  ev[4]=0x80;ev[7]=10;wr(ev+12,0);ev[16]=0x20;wr(ev+20,2u<<8);wr(ev+24,3);ev[28]=0x40;ev[30]=(uint8_t)-5;wr(ev+32,1u<<8);
  seal(f,sizeof(f));
  CHECK(!b64_route_open(&v,f,sizeof(f)) && v.players==3 && v.pads==3 && !b64_route_endless(&v,0));
  in=b64_route_tick(&v,0);CHECK(in.buttons==B64_PAD_A && in.y==10 && v.inputs[2].buttons==B64_PAD_Z && !v.inputs[1].buttons);
  in=b64_route_tick(&v,1);CHECK(in.buttons==B64_PAD_A && v.inputs[2].buttons==B64_PAD_Z);
  in=b64_route_tick(&v,3);CHECK(in.buttons==B64_PAD_A && v.inputs[1].buttons==B64_PAD_B && v.inputs[1].x==-5);
  wr(ev+20,3u<<8);seal(f,sizeof(f));CHECK(b64_route_open(&v,f,sizeof(f))<0);      /* port 3 not connected */
  wr(ev+20,0);seal(f,sizeof(f));CHECK(b64_route_open(&v,f,sizeof(f))<0);           /* tick 0 port 0 twice */
  wr(ev+20,2u<<8|4u);seal(f,sizeof(f));CHECK(b64_route_open(&v,f,sizeof(f))<0);   /* other bits */
  /* the split's viewports (D23) */
  b64_render_viewport(2,1,&x0,&y0,&w,&h);CHECK(x0==0 && y0==120 && w==320 && h==120);
  b64_render_viewport(4,3,&x0,&y0,&w,&h);CHECK(x0==160 && y0==120 && w==160 && h==120);
  b64_render_viewport(3,2,&x0,&y0,&w,&h);CHECK(x0==0 && y0==120 && w==160 && h==120);
 }
 {
  /* The pad policy (b64_route_endless; the shipping cart's route is a
   * front-end scene with one picture event): picture events alone leave the
   * game on the pad, and outside the harness the scene keeps running; pad
   * events (flag 32) make it scripted, and it ends after its ticks. */
  uint8_t f[B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK+2*12]={0}; b64_route_t v; b64_input_t in;
  uint8_t *ev=f+B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK;
  memcpy(f,"B64R",4);wr(f+4,B64_ROUTE_VERSION_GAME);wr(f+8,sizeof(f));wr(f+12,120);wr(f+20,2);memcpy(f+32,"e1m1",5);
  memcpy(f+64,"blood",6);wr(f+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT);
  wr(ev,50);wr(ev+8,B64_ROUTE_EVENT_SHOT);wr(ev+12,100);wr(ev+20,B64_ROUTE_EVENT_SHOT);seal(f,sizeof(f));
  CHECK(!b64_route_open(&v,f,sizeof(f)) && v.front && v.play && v.count==2 && !v.pads);
  CHECK(b64_route_endless(&v,0) && !b64_route_endless(&v,1));
  wr(f+84,B64_ROUTE_GAME_PLAY);seal(f,sizeof(f));
  CHECK(!b64_route_open(&v,f,sizeof(f)) && !v.front && !v.pads && b64_route_endless(&v,0) && !b64_route_endless(&v,1));
  /* Pad fields in an event need flag 32. */
  ev[4]=0x10;seal(f,sizeof(f));CHECK(b64_route_open(&v,f,sizeof(f))<0);
  wr(f+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT|B64_ROUTE_GAME_PAD);seal(f,sizeof(f));
  CHECK(!b64_route_open(&v,f,sizeof(f)) && v.pads==2 && !b64_route_endless(&v,0) && !b64_route_endless(&v,1));
  in=b64_route_tick(&v,50);CHECK(in.buttons==B64_PAD_START && v.shot);
  /* A scripted front-end scene's state hash interval: flag 8 and word 28 of
   * the block, 0..20000 (default every game tick). */
  CHECK(v.hash_every==1);
  wr(f+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT|B64_ROUTE_GAME_PAD|B64_ROUTE_GAME_HASH);seal(f,sizeof(f));
  CHECK(!b64_route_open(&v,f,sizeof(f)) && v.front && v.pads==2 && !v.hash_every);
  wr(f+92,B64_ROUTE_PLAY_TICKS);seal(f,sizeof(f));CHECK(!b64_route_open(&v,f,sizeof(f)) && v.hash_every==B64_ROUTE_PLAY_TICKS);
  wr(f+92,B64_ROUTE_PLAY_TICKS+1u);seal(f,sizeof(f));CHECK(b64_route_open(&v,f,sizeof(f))<0);
  wr(f+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT|B64_ROUTE_GAME_PAD);wr(f+92,0);
  /* Flag 32 needs events; without events or the flag the scene is the pad's. */
  wr(f+20,0);wr(f+8,sizeof(f)-24);seal(f,sizeof(f)-24);CHECK(b64_route_open(&v,f,sizeof(f)-24)<0);
  wr(f+84,B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT);seal(f,sizeof(f)-24);
  CHECK(!b64_route_open(&v,f,sizeof(f)-24) && !v.pads && b64_route_endless(&v,0) && !b64_route_endless(&v,1));
 }
#if B64_GAME_IS_TEST
 /* After the route checks: a closure ends boot, and b64_route_open's check
  * runs in code unit init, which loads during boot only. */
 /* A closure per map start: {a, b}, then {b, c} keeps b, then nothing. */
 code_loading_begin();
 code_closure(unit_ab,2,ENG_CODE_FRAMES_FREE);
 CHECK(code_is_loaded("tgame_a") && code_is_loaded("tgame_b") && !code_is_loaded("tgame_c"));
 CHECK(code_call("tgame_b",2)==10u+0u);
 /* Exactly fits only when a's frames are counted free: 1 + 3 pages beside 28. */
 code_closure(unit_bc,2,28);
 CHECK(!code_is_loaded("tgame_a") && code_is_loaded("tgame_b") && code_is_loaded("tgame_c"));
 code_closure(NULL,0,ENG_CODE_FRAMES_FREE);
 CHECK(!code_is_loaded("tgame_a") && !code_is_loaded("tgame_b") && !code_is_loaded("tgame_c"));
 code_loading_end();
 /* A transient unit is loaded, called and unloaded; a closure's unit is just called. */
 CHECK(eng_code_run("tgame_c",4999)==35035u && !code_is_loaded("tgame_c"));
 code_loading_begin(); code_closure(unit_c,1,ENG_CODE_FRAMES_FREE); code_loading_end();
 CHECK(eng_code_run("tgame_c",0)==40u && code_is_loaded("tgame_c"));
 code_loading_begin(); code_closure(NULL,0,ENG_CODE_FRAMES_FREE); code_loading_end();
 CHECK(!code_is_loaded("tgame_c"));
 CHECK(operation_rejected(20,"code unit tgame_a named twice in a closure"));
 CHECK(operation_rejected(21,"code unit tgame_c is loaded outside the closure"));
 CHECK(operation_rejected(22,"code unit tgame_c does not fit"));
 CHECK(operation_rejected(23,"code unit tgame_c does not fit"));
 CHECK(operation_rejected(24,"code: the closure keeps 2 frames"));
 CHECK(operation_rejected(25,"code unit tgame_a belongs to the game's closure"));
 CHECK(operation_rejected(37,"game: play unit tgame_b not in map e1m1's closure"));
 CHECK(operation_rejected(38,"game: play unit test is an engine unit"));
 CHECK(operation_rejected(39,"play units loaded"));
 CHECK(operation_rejected(29,"eng_code_run: code unit test is the engine's, not a game unit"));
 CHECK(operation_rejected(34,"eng_code_run: the game's save unit tgame_a in a match or online"));
 CHECK(operation_rejected(35,"save unit ran"));
#endif
 {
  /* docs/controls.md: jump and use are separate buttons. A held jumps and
   * never uses; B's press uses and never jumps (held, it does nothing more);
   * L held crouches; D-pad right alone is the next weapon. */
  b64_input_t p={0,0,0}; game_input_t gi;
  const uint32_t ju=GAME_IN_JUMP|GAME_IN_USE|GAME_IN_CROUCH|GAME_IN_NEXTWEAPON;
  p.buttons=B64_PAD_A;b64_input_game(p,0,&gi);CHECK((gi.buttons&ju)==GAME_IN_JUMP);
  b64_input_game(p,B64_PAD_A,&gi);CHECK((gi.buttons&ju)==GAME_IN_JUMP);
  p.buttons=B64_PAD_B;b64_input_game(p,0,&gi);CHECK((gi.buttons&ju)==GAME_IN_USE);
  b64_input_game(p,B64_PAD_B,&gi);CHECK(!(gi.buttons&ju));
  p.buttons=B64_PAD_A|B64_PAD_B;b64_input_game(p,0,&gi);CHECK((gi.buttons&ju)==(GAME_IN_JUMP|GAME_IN_USE));
  p.buttons=B64_PAD_L;b64_input_game(p,0,&gi);CHECK((gi.buttons&ju)==GAME_IN_CROUCH);
  b64_input_game(p,B64_PAD_L,&gi);CHECK((gi.buttons&ju)==GAME_IN_CROUCH);
  p.buttons=B64_PAD_RIGHT;b64_input_game(p,0,&gi);CHECK((gi.buttons&ju)==GAME_IN_NEXTWEAPON);
  p.buttons=0;b64_input_game(p,B64_PAD_A|B64_PAD_B|B64_PAD_L,&gi);CHECK(gi.buttons==GAME_IN_RUN);
 }
#if B64_SW
 /* (a build without Shadow Warrior, B64_SW 0, has one schedule and pad
  * table: engine/core/eng.c b64_rate_set refuses another) */
 {
  /* docs/specs/sw-sim.md 1.2 and 1.4: at 40 Hz engine ticks run 1, 1, 2
   * game ticks, from 1 again after a restart, and the view fraction
   * repeats 21845, 43690, 0 (0 in a scene drawn after every game tick);
   * 2.3 and 2.4: GAME_PAD_SW, a press acts on the first game tick of an
   * engine tick only; without the front end the crosshair is the declared
   * default (sw-view.md 11). Blood's declaration is the control. */
  static const game_decl_t sw={40u,GAME_PAD_SW,10u,6144u,NULL,1u,NULL},blood={30u,GAME_PAD_BLOOD,0u,0u,NULL,0u,NULL};
  b64_input_t p={0,0,0}; game_input_t gi; uint32_t n,k[6],sum=0;
  b64_rate_set(&sw); b64_rate_single(0); CHECK(eng_crosshair()==1);
  for(n=0;n<6;++n)k[n]=b64_rate_step();
  CHECK(k[0]==1 && k[1]==1 && k[2]==2 && k[3]==1 && k[4]==1 && k[5]==2 && eng_view_frac()==0);
  CHECK(b64_rate_step()==1 && eng_view_frac()==21845 && b64_rate_step()==1 && eng_view_frac()==43690);
  b64_rate_restart(); CHECK(b64_rate_step()==1 && eng_view_frac()==21845);
  b64_rate_single(1); CHECK(eng_view_frac()==0); b64_rate_single(0);
  b64_rate_restart(); for(n=0;n<3000;++n)sum+=b64_rate_step();
  CHECK(sum==4000);
  p.buttons=B64_PAD_A;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_JUMP && !gi.item && !gi.packet_bytes);
  p.buttons=B64_PAD_B;b64_input_game(p,B64_PAD_B,&gi);CHECK(gi.buttons==GAME_IN_USE);
  p.buttons=B64_PAD_R|B64_PAD_A;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_RUNLOCK);
  b64_input_game(p,p.buttons,&gi);CHECK(gi.buttons==0);
  p.buttons=B64_PAD_R|B64_PAD_L;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_CRAWLLOCK);
  p.buttons=B64_PAD_UP;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_WEAPONMODE);
  b64_input_game(p,B64_PAD_UP,&gi);CHECK(gi.buttons==0);
  p.buttons=B64_PAD_R|B64_PAD_UP;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_SPIN180);
  p.buttons=B64_PAD_R|B64_PAD_DOWN;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_HOLSTER);
  p.buttons=B64_PAD_R|B64_PAD_LEFT;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_PREVITEM);
  p.buttons=B64_PAD_DOWN;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_USEITEM);
  p.buttons=B64_PAD_R|B64_PAD_C_LEFT;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.item==1 && !gi.strafe);
  b64_input_game(p,p.buttons,&gi);CHECK(!gi.item);
  p.buttons=B64_PAD_R|B64_PAD_C_RIGHT;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.item==3 && !gi.strafe);
  p.buttons=B64_PAD_C_LEFT;b64_input_game(p,0,&gi);CHECK(gi.strafe==2048 && !gi.buttons);
  p.buttons=B64_PAD_C_UP;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_AIMUP && !gi.look);
  p.buttons=B64_PAD_C_UP|B64_PAD_C_DOWN;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_LOOKCENTER);
  p.buttons=B64_PAD_R|B64_PAD_C_DOWN;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_LOOKDOWN);
  p.buttons=B64_PAD_R|B64_PAD_Z;b64_input_game(p,B64_PAD_R|B64_PAD_Z,&gi);CHECK(gi.buttons==GAME_IN_FIRE);
  p.buttons=0;p.x=80;p.y=-80;b64_input_game(p,0,&gi);CHECK((gi.turn>>16)==28 && gi.forward==-2048 && !gi.buttons);
  p.x=5;p.y=6;b64_input_game(p,0,&gi);CHECK(!gi.turn && !gi.forward);
  p.x=p.y=0;
  b64_rate_set(&blood);
  CHECK(eng_crosshair()==0);
  p.buttons=B64_PAD_A;b64_input_game(p,0,&gi);CHECK(gi.buttons==(GAME_IN_JUMP|GAME_IN_RUN));
  p.buttons=B64_PAD_UP;b64_input_game(p,0,&gi);CHECK(gi.buttons==(GAME_IN_PREVITEM|GAME_IN_RUN));
  b64_rate_restart(); for(n=0,sum=0;n<6;++n)sum+=b64_rate_step();
  CHECK(sum==6 && eng_view_frac()==0);
 }
 {
  /* docs/specs/duke-sim.md 1.1 and 2.4: Duke Nukem 3D's declaration, one
   * game tick per engine tick, and GAME_PAD_DUKE; Shadow Warrior's table
   * is the control (the same pad states give its answers). */
  static const game_decl_t duke={30u,GAME_PAD_DUKE,10u,0u,NULL,0u,NULL},sw={40u,GAME_PAD_SW,10u,6144u,NULL,1u,NULL};
  static const game_decl_t blood={30u,GAME_PAD_BLOOD,0u,0u,NULL,0u,NULL};
  b64_input_t p={0,0,0}; game_input_t gi; uint32_t n,sum=0;
  b64_rate_set(&duke); b64_rate_restart();
  for(n=0;n<6;++n)sum+=b64_rate_step();
  CHECK(sum==6 && eng_view_frac()==0);
  p.x=80;p.y=80;b64_input_game(p,0,&gi);CHECK((gi.turn>>16)==30 && gi.forward==2048 && !gi.buttons && !gi.packet_bytes);
  p.x=-7;p.y=7;b64_input_game(p,0,&gi);CHECK(!gi.turn && !gi.forward);
  p.x=p.y=0;
  p.buttons=B64_PAD_A|B64_PAD_B|B64_PAD_L;b64_input_game(p,p.buttons,&gi);
  CHECK(gi.buttons==(GAME_IN_JUMP|GAME_IN_USE|GAME_IN_CROUCH));
  p.buttons=B64_PAD_Z;b64_input_game(p,B64_PAD_Z,&gi);CHECK(gi.buttons==GAME_IN_FIRE);
  p.buttons=B64_PAD_R|B64_PAD_Z;b64_input_game(p,p.buttons,&gi);CHECK(gi.buttons==GAME_IN_FIRE);
  p.buttons=B64_PAD_C_LEFT;b64_input_game(p,0,&gi);CHECK(gi.strafe==2048 && !gi.buttons);
  p.buttons=B64_PAD_C_RIGHT;b64_input_game(p,0,&gi);CHECK(gi.strafe==-2048 && !gi.buttons);
  p.buttons=B64_PAD_C_UP;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_AIMUP && !gi.look);
  p.buttons=B64_PAD_C_DOWN;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_AIMDOWN);
  p.buttons=B64_PAD_C_UP|B64_PAD_C_DOWN;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_LOOKCENTER);
  p.buttons=B64_PAD_R|B64_PAD_C_UP;b64_input_game(p,p.buttons,&gi);CHECK(gi.buttons==GAME_IN_LOOKUP);
  p.buttons=B64_PAD_R|B64_PAD_C_DOWN;b64_input_game(p,p.buttons,&gi);CHECK(gi.buttons==GAME_IN_LOOKDOWN);
  p.buttons=B64_PAD_R|B64_PAD_C_LEFT;b64_input_game(p,p.buttons,&gi);CHECK(gi.buttons==GAME_IN_LOOKLEFT && !gi.strafe);
  p.buttons=B64_PAD_R|B64_PAD_C_RIGHT;b64_input_game(p,p.buttons,&gi);CHECK(gi.buttons==GAME_IN_LOOKRIGHT && !gi.strafe);
  p.buttons=B64_PAD_LEFT;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_PREVWEAPON);
  p.buttons=B64_PAD_RIGHT;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_NEXTWEAPON);
  p.buttons=B64_PAD_UP;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_QUICKKICK);
  b64_input_game(p,B64_PAD_UP,&gi);CHECK(gi.buttons==0);
  p.buttons=B64_PAD_DOWN;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_USEITEM);
  p.buttons=B64_PAD_R|B64_PAD_LEFT;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_PREVITEM);
  p.buttons=B64_PAD_R|B64_PAD_RIGHT;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_NEXTITEM);
  p.buttons=B64_PAD_R|B64_PAD_DOWN;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_HOLSTER);
  p.buttons=B64_PAD_R|B64_PAD_UP;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.buttons==GAME_IN_SPIN180);
  p.buttons=B64_PAD_R|B64_PAD_L;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.item==4 && !gi.buttons);
  b64_input_game(p,p.buttons,&gi);CHECK(!gi.item);
  p.buttons=B64_PAD_R|B64_PAD_B;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.item==1 && !gi.buttons);
  p.buttons=B64_PAD_R|B64_PAD_A;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.item==5 && !gi.buttons);
  p.buttons=B64_PAD_R;b64_input_game(p,0,&gi);CHECK(!gi.buttons && !gi.item && !gi.strafe);
  p.buttons=B64_PAD_START;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_PAUSE);
  /* The control: Shadow Warrior's table answers the same states its way. */
  b64_rate_set(&sw);
  p.buttons=B64_PAD_UP;b64_input_game(p,0,&gi);CHECK(gi.buttons==GAME_IN_WEAPONMODE);
  p.buttons=B64_PAD_R|B64_PAD_C_LEFT;b64_input_game(p,B64_PAD_R,&gi);CHECK(gi.item==1 && !gi.buttons);
  p.buttons=0;p.x=80;b64_input_game(p,0,&gi);CHECK((gi.turn>>16)==28);
  p.x=0;
  CHECK(operation_rejected(36,"game: declared rate 30 Hz, pad layout 3, packet 10 bytes"));
  b64_rate_set(&blood);
 }
#endif
 {
  /* File table: 32-byte header, two 24-byte entries (one stored as used,
   * one compressed), sections after it. */
  uint8_t table[80]={0}; b64_filetable_t files; b64_file_t file;
  memcpy(table,"B64F",4);wr(table+4,2);wr(table+8,2);wr(table+12,80);wr(table+16,4096);
  wr(table+32,7);wr(table+36,80);wr(table+40,100);wr(table+44,0x11111111u);wr(table+48,100);wr(table+52,112);
  wr(table+56,9);wr(table+60,192);wr(table+64,3920);wr(table+68,0x22222222u);wr(table+72,3904);wr(table+76,3936);
  seal_table(table,80);
  CHECK(!b64_filetable_open(&files,table,80) && files.count==2 && files.pack_size==4096);
  CHECK(!b64_file_find(&files,9,&file) && file.offset==192 && file.size==3920 && file.crc==0x22222222u &&
        file.stored==3904 && file.room==3936);
  CHECK(!b64_file_find(&files,7,&file) && file.offset==80 && file.size==100 && file.stored==100 && file.room==112);
  CHECK(b64_file_find(&files,8,&file)<0 && b64_file_find(&files,0,&file)<0);
  for(i=0;i<80;++i)CHECK(b64_filetable_open(&files,table,i)<0);
  wr(table+60,176);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* overlap */
  wr(table+60,200);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* alignment */
  wr(table+60,192);wr(table+72,3905);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* past end */
  wr(table+72,3920);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* as used: room is the padded size */
  wr(table+72,3921);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* stored beyond the size */
  wr(table+72,16);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* no stream past its header */
  wr(table+72,3904);wr(table+76,3904);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* room under the size */
  wr(table+76,3940);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* room not a multiple of 16 */
  wr(table+76,3936);wr(table+52,128);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* plain room */
  wr(table+52,112);wr(table+56,7);seal_table(table,80);CHECK(b64_filetable_open(&files,table,80)<0); /* id order */
  wr(table+56,9);CHECK(b64_filetable_open(&files,table,80)<0); /* stale check word */
  seal_table(table,80);CHECK(!b64_filetable_open(&files,table,80));
 }
 {
  uint8_t *data=b64_mem_alloc(B64_MEM_io,8192); char path[512]; FILE *file;
  b64_io_req_t request={0}; uint32_t before;uint64_t bus_before;
  CHECK(getenv("TMPDIR")!=NULL);
  CHECK(snprintf(path,sizeof(path),"%s/bus-model.%ld.cart",getenv("TMPDIR"),(long)getpid())<(int)sizeof(path));
  file=fopen(path,"wb"); CHECK(file!=NULL);
  for(i=0;i<8192;++i)data[i]=(uint8_t)(i*7u+(i>>8));
  CHECK(fwrite(data,1,8192,file)==8192); CHECK(!fclose(file));
  memset(data,0,8192);
  CHECK(sys_cart_open(path)==8192 && sys_cart_size()==8192); b64_io_init(8192);
  request.dst=data+1; request.size=8192; CHECK(b64_io_submit(&request)==B64_IO_SUBMIT_INVALID);
  request.dst=data; request.size=8194; CHECK(b64_io_submit(&request)==B64_IO_SUBMIT_INVALID);
  request.size=8192; CHECK(!b64_io_submit(&request));
  CHECK(b64_io_submit(&request)==B64_IO_SUBMIT_INVALID);
  CHECK(b64_io_pending()==1 && sys_cart_open(path)==-1);
  b64_io_frame();before=sys_time_us();bus_before=sys_io_total_us();
  b64_io_pump();CHECK(request.state==B64_IO_ACTIVE && b64_io_frame_bytes()==B64_IO_PIECE);
  for(i=0;i<8;++i)b64_io_pump();
  CHECK(request.state==B64_IO_DONE && request.done==8192);
  for(i=0;i<8192;++i)CHECK(data[i]==(uint8_t)(i*7u+(i>>8)));
  CHECK(sys_io_frame_us()==1560 && sys_time_us()-before>=1560);
  CHECK(sys_io_total_us()-bus_before==1560u && !b64_io_pending());
  b64_io_frame(); CHECK(sys_io_frame_us()==0);
  {
   /* 32 KiB per frame: a 40 KiB request needs a second frame. */
   static b64_io_req_t big; uint8_t *wide; uint32_t n;
   b64_mem_reset(B64_MEM_io);wide=b64_mem_alloc(B64_MEM_io,40960);
   file=fopen(path,"wb"); CHECK(file!=NULL);
   memset(wide,0x3c,40960);CHECK(fwrite(wide,1,40960,file)==40960); CHECK(!fclose(file));
   CHECK(sys_cart_open(path)==40960); b64_io_init(40960);
   big.dst=wide;big.size=40960;CHECK(!b64_io_submit(&big));
   b64_io_frame();for(n=0;n<64;++n)b64_io_pump();
   CHECK(big.state!=B64_IO_DONE && big.done<=B64_IO_FRAME && b64_io_frame_bytes()==B64_IO_FRAME);
   b64_io_frame();for(n=0;n<64;++n)b64_io_pump();
   CHECK(big.state==B64_IO_DONE && big.done==40960 && b64_io_frame_bytes()==40960-B64_IO_FRAME);
   {
    /* A deadline read goes ahead of the queue, behind the request in flight. */
    static b64_io_req_t a,b,c;
    a.dst=wide;a.size=8192;b.dst=wide+8192;b.size=4096;c.dst=wide+12288;c.size=4096;
    CHECK(!b64_io_submit(&a) && !b64_io_submit(&b));
    b64_io_frame();b64_io_pump();CHECK(a.state==B64_IO_ACTIVE);
    CHECK(!b64_io_submit_first(&c) && b64_io_submit_first(&c)==B64_IO_SUBMIT_INVALID);
    for(n=0;n<64 && c.state!=B64_IO_DONE;++n)b64_io_pump();
    CHECK(c.state==B64_IO_DONE && a.state==B64_IO_DONE && b.state==B64_IO_QUEUED);
    for(n=0;n<64;++n)b64_io_pump();
    CHECK(a.state==B64_IO_DONE && b.state==B64_IO_DONE && !b64_io_pending());
   }
   {
    /* A load waits out every read in flight (b64_io_drain), past the frame's
     * budget: 40 KiB in two requests, done without a frame between. */
    static b64_io_req_t d,e;
    memset(wide,0,40960);
    d.dst=wide;d.size=24576;e.dst=wide+24576;e.offset=24576;e.size=16384;
    CHECK(!b64_io_submit(&d) && !b64_io_submit(&e) && b64_io_pending()==2u);
    b64_io_frame();b64_io_drain();
    CHECK(!b64_io_pending() && d.state==B64_IO_DONE && e.state==B64_IO_DONE && d.done==24576 && e.done==16384);
    for(n=0;n<40960;++n)CHECK(wide[n]==0x3c);
   }
  }
  CHECK(!remove(path));
  printf("IO model PASS bytes=8192 bus_us=1560 (195 us/KiB counted in sys_time_us); 4 KiB pieces, 32 KiB per frame\n");
 }
 b64_mem_reset(B64_MEM_io); /* The completed I/O fixture retains no live data. */
 printf("unit: PASS (%u checks, 32-bit pointers, pool rows/carve/bump/slots, code units, route VM, file table, I/O model, hash/fixed/RNG)\n",checks);
 return 0;
}
