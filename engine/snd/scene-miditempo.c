/* SPDX-License-Identifier: MIT */
/* MIDI scene driver (test/scenes/m10-miditempo.route, test/run/midi.sh):
 * the synthetic test song TEMPO (test/run/midi-check.py --make-tempo: three
 * tempos, 13.2 s) looped from tick 0, so the 20 s run crosses its end. */
#include "b64/snd.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
void b64_snd_scene(uint32_t tick)
{
 if(tick==0) {
  if(eng_snd_song("TEMPO",ENG_SND_MUSIC_LOOP))sys_error("snd scene: song TEMPO missing");
  log_printf("snd-scene: driver=miditempo song=TEMPO\n");
 }
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: miditempo playing=%ld\n",(long)eng_snd_music_playing());
}
