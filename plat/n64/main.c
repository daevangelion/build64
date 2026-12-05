/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (boot and frame bracket originally from
 * ac3n64 04134cc). */
#include <libdragon.h>
#include "b64/engine.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/code.h"
#include "b64/gpu.h"
#include "b64/snd.h"
#include "b64/net.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "route_blob.h"
#include "plat/n64/harness.h"
#include "engine/ui/online.h"
#include "build_id.h"
extern void sys_surfaces_check(void);
/* The front end's JOIN SERVER (engine/ui/online.h): the SummerCart64's
 * registers answer after their unlock (plat/n64/net.c does the same at the
 * link's open; a cart without the SC64 ignores the writes). */
int sys_net_link(void)
{
 io_write(0x1FFF0010u,0); io_write(0x1FFF0010u,0x5F554E4Cu); io_write(0x1FFF0010u,0x4F434B5Fu);
 return io_read(0x1FFF000Cu)==0x53437632u;   /* "SCv2" */
}
int main(void)
{
 uint16_t *pixels=NULL; b64_route_t route; uint32_t tick=0; b64_pace_t pace;
 sys_memory_boot(); debug_init_isviewer(); timer_init();
 display_init(RESOLUTION_320x240,DEPTH_16_BPP,2,GAMMA_NONE,FILTERS_DISABLED);
 (void)display_get_zbuf(); sys_surfaces_check(); sys_pad_boot();
 b64_eng_boot(); code_boot();
 /* Audio output and arena are boot allocations in the audio pool. */
 b64_snd_boot();
 if(!b64_route_blob_size || b64_route_open(&route,b64_route_blob,b64_route_blob_size))
  sys_error("route: invalid embedded bytecode");
 b64_eng_start(route.seed);
 if(!route.map) { pixels=mem_borrow_boot_card(); b64_boot_card(pixels); sys_present(pixels); }
 /* A map scene draws through the 3D back end: its SDK buffers are boot allocations. */
 else b64_gpu_init();
 /* All SDK boot allocations are complete: from here malloc is fatal. */
 sys_heap_freeze(); sys_memory_report();
 b64_scene_begin(&route);
 /* engine/core/frame.h: the ticks due (a play scene up to B64_PACE_BATCH
  * back to back, within B64_PACE_BUSY_US, the reads and the sound served
  * between them), then one render of the latest state. */
 b64_pace_begin(&pace,sys_time_us());
 for(;;) {
  uint32_t due,flags=0,drawn,online;
  b64_io_pump();
  b64_snd_pump();
  /* Online play: the link pumped and the frames applied every pass (the
   * SC64's USB-pending bit read every pass); one draw per client tick. */
  online=b64_front_pass();
  if(!online)b64_net_pump();
  if(online&B64_SCENE_RESTART)b64_pace_restart(&pace,sys_time_us());
  due=b64_pace_due(&pace,sys_time_us(),b64_scene_batch());
  if(!due)continue;
  while(due--) {
   (void)b64_pace_take(&pace,sys_time_us());
   /* Code transitions occur only here, before each tick's work. */
   code_frame(tick);
   if(tick==2) {
    if(route.probe==B64_PROBE_UNLOADED)(void)code_call("test",0);
    else if(route.probe==B64_PROBE_POOL) {
     mem_limit(B64_MEM_state,B64_BYTES_state-1u);
     (void)b64_mem_alloc(B64_MEM_state,B64_BYTES_state);
    } else if(route.probe==B64_PROBE_HIGHMEM || route.probe==B64_PROBE_HEAP || route.probe==B64_PROBE_CHECK ||
              route.probe>=B64_PROBE_NULL_LOAD)
     sys_test_probe(route.probe);
   }
   b64_eng_tick(b64_route_tick(&route,tick++)); sys_heap_check();
   flags=b64_scene_after();
   if(flags || !due)break;
   b64_pace_serve();
   if(!b64_pace_more(&pace,sys_time_us()))break;
  }
  drawn=sys_time_us();
  b64_scene_draw();
  b64_pace_frame(&pace,tick,drawn,sys_time_us());
  if(flags&B64_SCENE_RESTART)b64_pace_restart(&pace,sys_time_us());
  /* A play scene on the pad, outside the test harness, is the game: it
   * keeps running after the route's ticks (b64_route_endless). */
  if(tick==route.ticks && !b64_route_endless(&route,th_present())) {
   b64_pace_report(&pace,sys_time_us());
   b64_scene_clock_report();
   if(pixels) { b64_boot_card(pixels); sys_present(pixels); }
   log_printf("scene: ticks=%lu state=%08lx\n",(unsigned long)tick,
              (unsigned long)b64_state_hash(b64_eng_state()));
   b64_snd_report(); b64_route_report(); sys_memory_report(); code_log(); log_flush();
   wait_ms(40);
   /* A map scene takes its pictures per pose. */
   if(pixels && sys_shot(NULL)<0 && th_present())sys_error("shot: capture failed");
   if(th_present())sys_quit(0);
   for(;;) { }
  }
 }
}
