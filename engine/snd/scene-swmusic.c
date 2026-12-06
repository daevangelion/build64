/* SPDX-License-Identifier: MIT */
/* Shadow Warrior music scene (test/scenes/sw-music.route,
 * test/run/sw-snd.sh): eng_snd_music_play on a cooked SW pack. Track 2
 * looped from its start; the same request again (keep: no restart); a
 * pause and its resume (the track goes on where it stopped; the output is
 * rebuilt from the B64_SND_VOICELOG events by test/run/sw-snd-wav.py); a
 * restart of the playing track; track 14 played once from 1 s before its
 * end, which then ends ("still playing" 0); track 3; a track the cart lacks
 * (stops the music, counted missing). Any deviation is fatal. */
#include "b64/snd.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
static void want(int ok,const char *what) { if(!ok)sys_error("sw-music: %s",what); }
void b64_snd_scene(uint32_t tick)
{
 switch(tick) {
 case 0:
  want(eng_snd_music_playing()==0,"silent at boot");
  eng_snd_music_play(2,ENG_SND_MUSIC_LOOP|ENG_SND_MUSIC_RESTART);
  want(eng_snd_music_playing()==2,"track 2 playing");
  log_printf("snd-scene: driver=swmusic\n");
  break;
 case 60: eng_snd_music_play(2,ENG_SND_MUSIC_LOOP); want(eng_snd_music_playing()==2,"keep"); break;
 case 90: eng_snd_music_pause(1); want(eng_snd_music_playing()==2,"paused still playing"); break;
 case 150: eng_snd_music_pause(0); break;
 case 210: eng_snd_music_play(2,ENG_SND_MUSIC_LOOP|ENG_SND_MUSIC_RESTART); want(eng_snd_music_playing()==2,"restart"); break;
 case 270: {
  uint32_t n;
  eng_snd_music_play(14,0);
  want(eng_snd_music_playing()==14 && (n=b64_snd_test_music_samples())>11025u,"track 14");
  b64_snd_test_music_seek(n-11025u);
  break;
 }
 case 330: want(eng_snd_music_playing()==0,"track 14 played once has ended"); break;
 case 340: eng_snd_music_play(3,ENG_SND_MUSIC_LOOP); want(eng_snd_music_playing()==3,"track 3"); break;
 case 400:
  eng_snd_music_play(15,ENG_SND_MUSIC_LOOP);
  want(eng_snd_music_playing()==0,"a track the cart lacks stops the music");
  log_printf("snd-scene: swmusic flow=ok\n");
  break;
 default: break;
 }
}
void b64_snd_scene_report(void)
{
 /* starts: 2, the restart, 14, 3; changes: every start after the first. */
 log_printf("snd-scene: swmusic expect starts=4 changes=3 loops=0 missing=1 underruns=0\n");
}
