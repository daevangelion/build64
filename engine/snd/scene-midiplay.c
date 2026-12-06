/* SPDX-License-Identifier: MIT */
/* MIDI in gameplay (test/scenes/m10-midi-play.route): the Blood shareware's
 * song for e1m1 (its INI Song, Cblood2) looped from tick 0, beside the
 * game's own effects. */
#include "b64/snd.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
void b64_snd_scene(uint32_t tick)
{
 if(tick==0) {
  if(eng_snd_song("Cblood2",ENG_SND_MUSIC_LOOP))sys_error("snd scene: song Cblood2 missing");
  log_printf("snd-scene: driver=midiplay song=Cblood2\n");
 }
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: midiplay playing=%ld\n",(long)eng_snd_music_playing());
}
