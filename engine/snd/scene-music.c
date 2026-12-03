/* SPDX-License-Identifier: MIT */
/* M4 scene driver (test/scenes/m4-music.route): track 9 looped, moved to
 * about two seconds before its end so the loop seam is crossed; at tick 240
 * a change to track 3; at tick 241 the same request again, which must not
 * restart it. */
#include "b64/snd.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
void b64_snd_scene(uint32_t tick)
{
 if(tick==0) {
  uint32_t n;
  eng_snd_music(9,1);
  n=b64_snd_test_music_samples();
  if(!n)sys_error("snd scene: track 9 missing");
  b64_snd_test_music_seek(n-n/62u);
  log_printf("snd-scene: driver=music seek=%lu of %lu\n",(unsigned long)(n-n/62u),(unsigned long)n);
 }
 if(tick==240 || tick==241)eng_snd_music(3,1);
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: music expect starts=2 changes=1 loops=1\n");
}
