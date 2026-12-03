/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (plat/n64/hot-profile.c). */
/* Opt-in PC-sampling probe: a measurement build only, never the shipping
 * image (performance A/B runs omit it). plat/n64/module.mk links it for
 *   make B64_PCPROF=game|frame B64_PCPROF_FIRST=N B64_PCPROF_LAST=M \
 *     [B64_PCPROF_PERIOD_US=500] [B64_PCPROF_SAMPLES=4096] ...
 * (or the same variables in the environment of test/run/scene.sh), then
 *   test/run/pc-rank.py ENGINE_LOG BUILD_DIR/build64.elf
 * Game ticks are counted from 1 over b64_play_tick calls (a trace or play
 * scene: its route tick). The window is game ticks FIRST..LAST. A libdragon
 * timer every PERIOD_US runs from the start of tick FIRST and samples the
 * interrupted EPC (+4 in a branch delay slot) while recording is on:
 *   game   inside game_tick of the window's ticks only;
 *   frame  from tick FIRST to the end of the draw after tick LAST: game
 *          ticks, the loop's pumps and waits and the render (game ticks
 *          after LAST batched into that frame are left out).
 * When the buffer fills, every other sample is dropped and the stride
 * doubles (unbiased; `stride` in the header line). Code with interrupts
 * masked is sampled late: statistical occupancy for ranking, not cycles.
 * A sample taken inside game_tick has bit 0 of its PC set (PCs are word
 * aligned): test/run/pc-rank.py splits the window into the game ticks and
 * the rest (the loop, the state hash if the route logs it, the render).
 * Every window tick's game_tick time is kept (`pcprof-tick:`). After the
 * window: `pc-profile:`, `pc-sample:` (8 PCs a line), `pcprof-tick:` and a
 * `pcprof-ticks:` summary. A LAST beyond the scene's ticks logs nothing. */
#include <libdragon.h>
#include "b64/engine.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/test/pcprof.h"
#if !defined(B64_PCPROF_FIRST) || !defined(B64_PCPROF_LAST) || !defined(B64_PCPROF_FRAME)
#error "pc-profile: build with make B64_PCPROF=game|frame B64_PCPROF_FIRST=N B64_PCPROF_LAST=M"
#endif
#if B64_PCPROF_FIRST<1 || B64_PCPROF_LAST<B64_PCPROF_FIRST
#error "pc-profile: the window needs 1 <= B64_PCPROF_FIRST <= B64_PCPROF_LAST"
#endif
#ifndef B64_PCPROF_PERIOD_US
#define B64_PCPROF_PERIOD_US 500
#endif
#ifndef B64_PCPROF_SAMPLES
#define B64_PCPROF_SAMPLES 4096
#endif
enum { FIRST=B64_PCPROF_FIRST,LAST=B64_PCPROF_LAST,WINDOW=LAST-FIRST+1,SAMPLES=B64_PCPROF_SAMPLES,
       PERIOD_US=B64_PCPROF_PERIOD_US,LINE_PCS=8 };
typedef char samples_even[(SAMPLES>=2*LINE_PCS && !(SAMPLES&1)) ? 1 : -1];
static uint32_t pcs[SAMPLES],tick_us[WINDOW];
static volatile uint32_t count,stride=1,skip,events,recording,in_tick;
static uint32_t ticks,start,state; /* state 0: before, 1: in the window, 2: logged */
static timer_link_t timer;
static void sample(int late)
{
 uint32_t pc,cause,i;
 (void)late;
 if(!recording)return;
 __asm__ volatile("mfc0 %0,$14; mfc0 %1,$13":"=r"(pc),"=r"(cause));
 ++events;
 if(++skip<stride)return;
 skip=0;
 if(count==SAMPLES) {
  /* Keep every other sample; the next is 2*stride after the last kept. */
  for(i=0;i<SAMPLES/2;++i)pcs[i]=pcs[2*i+1];
  count=SAMPLES/2; skip=stride; stride*=2;
  return;
 }
 pcs[count++]=(pc+((cause&0x80000000u) ? 4u : 0u))|in_tick;
}
static void hex8(char *out,uint32_t v)
{
 int i;
 for(i=7;i>=0;--i) { out[i]="0123456789abcdef"[v&15u]; v>>=4; }
}
static void finish(void)
{
 char line[LINE_PCS*9+1];
 uint32_t i,n,worst=0,at=FIRST; uint64_t sum=0;
 stop_timer(&timer); recording=0; state=2;
 if(!count)sys_error("pc-profile: no samples in ticks %u..%u",FIRST,LAST);
 log_printf("pc-profile: mode=%s first=%u last=%u period_us=%u stride=%lu samples=%lu events=%lu ranking-only=1\n",
            B64_PCPROF_FRAME ? "frame" : "game",FIRST,LAST,PERIOD_US,(unsigned long)stride,(unsigned long)count,
            (unsigned long)events);
 log_flush();
 for(i=0;i<count;i+=n) {
  uint32_t j;
  n=count-i<LINE_PCS ? count-i : LINE_PCS;
  for(j=0;j<n;++j) { line[j*9]=' '; hex8(line+j*9+1,pcs[i+j]); }
  line[n*9]=0;
  log_printf("pc-sample:%s\n",line);
  if(((i/LINE_PCS)&15u)==15u)log_flush();
 }
 log_flush();
 for(i=0;i<WINDOW;++i) {
  log_printf("pcprof-tick: tick=%lu us=%lu\n",(unsigned long)(FIRST+i),(unsigned long)tick_us[i]);
  sum+=tick_us[i];
  if(tick_us[i]>worst) { worst=tick_us[i]; at=FIRST+i; }
  if((i&31u)==31u)log_flush();
 }
 log_printf("pcprof-ticks: first=%u last=%u ticks=%u mean_us=%lu worst_us=%lu at_tick=%lu total_us=%llu\n",FIRST,LAST,WINDOW,
            (unsigned long)(sum/WINDOW),(unsigned long)worst,(unsigned long)at,(unsigned long long)sum);
 log_flush();
}
void b64_pcprof_tick(int done)
{
 if(state==2)return;
 if(!done) {
  if(++ticks==FIRST) {
   state=1;
   start_timer(&timer,TIMER_TICKS(PERIOD_US),TF_CONTINUOUS,sample);
  }
  if(state!=1)return;
  /* frame mode: a game tick after LAST before the window's last draw is not recorded. */
  recording=ticks<=LAST;
  in_tick=1;
  start=sys_profile_ticks();
  return;
 }
 in_tick=0;
 if(state!=1 || ticks>LAST) {
  if(state==1)recording=1;
  return;
 }
 tick_us[ticks-FIRST]=sys_profile_us(sys_profile_ticks()-start);
 recording=B64_PCPROF_FRAME;
 if(ticks==LAST && !B64_PCPROF_FRAME)finish();
}
void b64_pcprof_drawn(void)
{
 if(B64_PCPROF_FRAME && state==1 && ticks>=LAST)finish();
}
