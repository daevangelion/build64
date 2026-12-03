/* SPDX-License-Identifier: MIT */
/* M4 scene driver (test/scenes/m4-burst.route): 16 overlapping effects in
 * one tick on 8 voices, then 4 distant ones. By the voice rule of
 * engine/snd/snd.c the first wave steals 8 voices (equal priority: the
 * oldest goes) and refuses nothing; the distant wave is quieter than every
 * playing voice and is refused. The 8 survivors play to their ends. */
#include "b64/snd.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
static int32_t ids[16];
static uint32_t picked;
void b64_snd_scene(uint32_t tick)
{
 uint32_t i;
 if(tick==0) {
  int32_t id;
  eng_snd_listener(0,0,0,0);
  /* Effects of 1 to 3 seconds: they overlap for the whole burst. */
  for(id=1;id<=11001 && picked<16u;++id) {
   uint32_t samples,rate; int looped;
   if(b64_snd_test_effect(id,&samples,&rate,&looped) || looped || samples<rate || samples>3u*rate)continue;
   ids[picked++]=id;
  }
  if(picked<16u)sys_error("snd scene: only %lu effects of 1-3 s",(unsigned long)picked);
  log_printf("snd-scene: driver=burst first=%ld last=%ld\n",(long)ids[0],(long)ids[15]);
 }
 if(tick==5)for(i=0;i<16u;++i)(void)eng_snd_play(ids[i],0,0,0,0,0,0,0);
 if(tick==6)for(i=0;i<4u;++i)(void)eng_snd_play(ids[i],0,40000+(int32_t)i*1000,0,0,0,0,ENG_SND_3D);
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: burst expect plays=16 stolen=8 refused=4 ended=8\n");
}
