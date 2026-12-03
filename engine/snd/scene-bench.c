/* SPDX-License-Identifier: MIT */
/* M4 cost scene (test/scenes/m4-bench.route): eight effects of the 22,050 Hz
 * class playing at once for the whole scene (each restarted when it ends)
 * and music track 5. Built with STARVE (scene-starve.c) the audio read
 * allowance is cut to 256 bytes a tick: the negative control, whose streams
 * must be reported as underruns. */
#include "b64/snd.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#ifndef STARVE
#define STARVE 0
#endif
static int32_t ids[8];
void b64_snd_scene(uint32_t tick)
{
 uint32_t i;
 if(tick==0) {
  int32_t id; uint32_t n=0;
  for(id=1;id<=11001 && n<8u;++id) {
   uint32_t samples,rate; int looped;
   if(b64_snd_test_effect(id,&samples,&rate,&looped) || rate!=22050u || samples<2u*rate)continue;
   ids[n++]=id;
  }
  if(n<8u)sys_error("snd scene: only %lu long 22,050 Hz effects",(unsigned long)n);
  eng_snd_listener(0,0,0,0);
  eng_snd_music(5,1);
  if(STARVE)b64_snd_test_read_cap(256u);
  log_printf("snd-scene: driver=%s first=%ld last=%ld\n",STARVE ? "starve" : "bench",(long)ids[0],(long)ids[7]);
 }
 /* relVol 1 (gain 80/255 each): eight voices and the music stay unclipped. */
 for(i=0;i<8u;++i)if(!eng_snd_playing(i+1u))(void)eng_snd_play(ids[i],i+1u,0,0,0,1,0,0);
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: %s voices=8 music=5\n",STARVE ? "starve" : "bench");
}
