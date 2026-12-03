/* SPDX-License-Identifier: MIT */
/* M4 negative control in gameplay (test/scenes/m4-playstarve.route): the
 * game plays as in m4-play, with the audio read allowance cut to 128 bytes
 * a tick from the first tick (the music alone needs about 244). */
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
void b64_snd_scene(uint32_t tick)
{
 if(tick)return;
 b64_snd_test_read_cap(128u);
 log_printf("snd-scene: driver=playstarve cap=128\n");
}
void b64_snd_scene_report(void) { }
