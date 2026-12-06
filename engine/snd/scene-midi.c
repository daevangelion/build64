/* SPDX-License-Identifier: MIT */
/* MIDI scene driver (test/scenes/m10-midi.route, test/run/midi-check.py):
 * song CBLOOD2 looped from tick 0 (asked for as "cblood2.mid": any case,
 * the extension ignored); at tick 30 the same request, which must keep it
 * (no restart). The route runs past the song's end so the loop is taken. */
#include "b64/snd.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
void b64_snd_scene(uint32_t tick)
{
 if(tick==0) {
  if(eng_snd_song("cblood2.mid",ENG_SND_MUSIC_LOOP))sys_error("snd scene: song CBLOOD2 missing");
  log_printf("snd-scene: driver=midi song=CBLOOD2 playing=%ld\n",(long)eng_snd_music_playing());
 }
 if(tick==30 && eng_snd_song("CBLOOD2",ENG_SND_MUSIC_LOOP))sys_error("snd scene: keep refused");
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: midi playing=%ld tracks=%ld\n",(long)eng_snd_music_playing(),(long)eng_snd_music_tracks());
}
