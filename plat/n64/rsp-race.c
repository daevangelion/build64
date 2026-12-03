/* SPDX-License-Identifier: MIT */
/* Scene-test source: the stranded RSP wakeup (plat/n64/gpu.c, kick) on the
 * cart. Not part of any normal build:
 *
 *   B64_SCENE_TEST_SOURCES=plat/n64/rsp-race.c test/run/scene.sh --ares \
 *     test/scenes/rsp-race.route
 *
 * At the first frame's end, TRIALS times: a few no-op commands flushed to
 * the RSP, a CPU delay swept over the RSP's way to idle, then a syncpoint
 * and a flush, as rspq_wait queues them. If the RSP then sits halted with
 * SIG_MORE set and the syncpoint unreached after 1 ms, the trial is
 * stranded: libdragon's rspq_wait polls without flushing and would time
 * out there (200 ms, "RSP FATAL rspq_syncpoint_wait"); its SP_STATUS and
 * SP_PC are kept. Then b64_gpu_rsp_sync (the fix's wait, gpu.c) on the same
 * syncpoint with no flush first, which must recover it. One line:
 *   rsp-race: trials=T stranded=S kicks=K status=XXXXXXXX pc=XXX
 * The scene asks for S >= 1 (the sweep reaches the window) and K >= 1;
 * with libdragon's rspq_syncpoint_wait in place of b64_gpu_rsp_sync the
 * first stranded trial is the menu scene's RSP FATAL and the line never
 * comes (measured). The host build compiles this to
 * nothing. */
#ifdef N64
#include <libdragon.h>
#include <rspq_constants.h>
#include "engine/core/log.h"
#include "plat/n64/gpu.h"
#define TRIALS 32768u
static int done;
static void hook(const void *batch,uint32_t bytes,int32_t horizon_q2)
{
 uint32_t trial,stranded=0,status=0,pc=0,kicks=b64_gpu_rsp_kicks;
 (void)batch; (void)horizon_q2;
 if(bytes || done)return;
 done=1;
 for(trial=0;trial<TRIALS;++trial) {
  uint32_t k,began; volatile uint32_t d; rspq_syncpoint_t sync;
  for(k=0;k<=((trial>>8)&63u);++k)rspq_noop();
  rspq_flush();
  for(d=0;d<(trial&255u);++d) { }
  if(trial&16384u)(void)*SP_STATUS;   /* a bus read: another phase */
  sync=rspq_syncpoint_new();
  rspq_flush();
  began=TICKS_READ();
  while(!rspq_syncpoint_check(sync) && TICKS_READ()-began<TICKS_FROM_MS(1)) { }
  if(!rspq_syncpoint_check(sync) && (*SP_STATUS&(SP_STATUS_HALTED|SP_STATUS_SIG_MORE))==(SP_STATUS_HALTED|SP_STATUS_SIG_MORE)) {
   if(!stranded) { status=*SP_STATUS; pc=*SP_PC&0xfffu; }
   ++stranded;
  }
  b64_gpu_rsp_sync(sync);   /* no flush first: only a kick wakes a stranded RSP */
  rspq_wait();               /* the RSP is halted and idle: no window */
 }
 log_printf("rsp-race: trials=%lu stranded=%lu kicks=%lu status=%08lx pc=%03lx\n",(unsigned long)TRIALS,(unsigned long)stranded,
            (unsigned long)(b64_gpu_rsp_kicks-kicks),(unsigned long)status,(unsigned long)pc);
}
static void __attribute__((constructor)) rsp_race_install(void) { b64_gpu_batch_hook=hook; }
#else
typedef int b64_rsp_race_cart_only;
#endif
