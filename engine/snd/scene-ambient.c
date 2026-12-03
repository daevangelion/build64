/* SPDX-License-Identifier: MIT */
/* M4 scene driver (test/scenes/m4-ambient.route): a looping ambient source
 * at the origin (near 1024, far 8192) while the listener walks in from
 * x=12000, through it and out again (40 units a tick); and an owner-tagged
 * looped effect at a raw volume (the game's ambient generators) started at
 * tick 30, silenced at 200 (it keeps looping), raised at 250, its loop ended
 * at tick 400; and a record without a loop, shorter than a second, played
 * with ENG_SND_LOOPALL at tick 40 and stopped at tick 300. */
#include "b64/snd.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#define OWNER 7u
#define WHOLE 9u
static int32_t amb,tagged,whole;
static int at150,at550,tagged_at399,tagged_end,whole_at299,whole_end;
void b64_snd_scene(uint32_t tick)
{
 int32_t x=(int32_t)(tick>300u ? tick-300u : 300u-tick)*40;
 if(tick==0) {
  int32_t id;
  /* The first two looped records with at least half a second of sample. */
  for(id=1;id<=11001 && !tagged;++id) {
   uint32_t samples,rate; int looped;
   if(b64_snd_test_effect(id,&samples,&rate,&looped) || !looped || samples<rate/2u)continue;
   if(!amb)amb=id; else tagged=id;
  }
  if(!tagged)sys_error("snd scene: two looped effects needed");
  for(id=1;id<=11001 && !whole;++id) {
   uint32_t samples,rate; int looped;
   if(!b64_snd_test_effect(id,&samples,&rate,&looped) && !looped && samples>=rate/4u && samples<rate)whole=id;
  }
  if(!whole)sys_error("snd scene: no short unlooped effect");
  if(eng_snd_ambient(amb,0,0,0,1024,8192,100)<0)sys_error("snd scene: ambient refused");
  log_printf("snd-scene: driver=ambient ambient=%ld tagged=%ld whole=%ld\n",(long)amb,(long)tagged,(long)whole);
 }
 eng_snd_listener(x,0,0,1024);
 if(tick==30 && eng_snd_play(tagged,OWNER,0,0,0,200,0,ENG_SND_LOOP|ENG_SND_RAWVOL)<0)
  sys_error("snd scene: tagged loop refused");
 if(tick==200)eng_snd_set_volume(OWNER,0);
 if(tick==250)eng_snd_set_volume(OWNER,120);
 if(tick==40 && eng_snd_play(whole,WHOLE,0,0,0,0,0,ENG_SND_LOOPALL)<0)sys_error("snd scene: whole loop refused");
 if(tick==299)whole_at299=eng_snd_playing(WHOLE);
 if(tick==300)eng_snd_stop(WHOLE);
 if(tick==301)whole_end=!eng_snd_playing(WHOLE);
 if(tick==150)at150=1;
 if(tick==399)tagged_at399=eng_snd_playing(OWNER);
 if(tick==400)eng_snd_end_loop(OWNER);
 if(tick==550) { at550=1; tagged_end=!eng_snd_playing(OWNER); }
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: ambient checks=%d tagged_playing_399=%d tagged_ended_550=%d whole_playing_299=%d whole_stopped_301=%d\n",
  at150 && at550,tagged_at399,tagged_end,whole_at299,whole_end);
}
