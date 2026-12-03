/* SPDX-License-Identifier: MIT */
#ifndef B64_SND_SYS_H
#define B64_SND_SYS_H
#include <stdint.h>
/* engine/snd <-> the platform audio output (plat/n64/snd.c, plat/host/snd.c).
 * sys_snd_boot starts the output and returns one 16-byte aligned arena of
 * `bytes` from the audio pool (with the output's own buffers, everything the
 * audio row holds); it is called once, before sys_heap_freeze. sys_snd_pump
 * fills every free output buffer with b64_snd_mix and returns 1, or returns
 * 0 at once when it is not yet time to look (the cart: once a millisecond;
 * the engine plans its reads after a 1). */
void *sys_snd_boot(uint32_t bytes);
/* After the arena is laid out: the output may call b64_snd_mix from now on
 * (the cart: from the AI interrupt). sys_snd_lock/unlock hold the mixer off
 * (nesting); every change the frame loop makes to the voices is inside. */
void sys_snd_start(void);
void sys_snd_lock(void);
void sys_snd_unlock(void);
uint32_t sys_snd_rate(void);
void sys_snd_tick(void);
int sys_snd_pump(void);
void sys_snd_report(void);
/* The mixer: `frames` stereo frames (interleaved int16) at sys_snd_rate(). */
void b64_snd_mix(int16_t *out, uint32_t frames);
/* Largest `frames` a platform passes to b64_snd_mix. */
#define B64_SND_MIX_MAX 256u
/* Voices mixed at once (the cost scene measures 8 effects of the 22,050 Hz
 * class plus music). */
#define B64_SND_VOICES 8u
/* Scene drivers (engine/snd/scene-*.c, linked only through
 * B64_SCENE_TEST_SOURCES): called at the start of each audio tick and at the
 * report. b64_snd_test_read_cap cuts the per-tick read allowance (the starved
 * stream negative control). */
void b64_snd_scene(uint32_t tick) __attribute__((weak));
void b64_snd_scene_report(void) __attribute__((weak));
void b64_snd_test_read_cap(uint32_t bytes);
/* Scene drivers only: an effect's stored samples, base rate and loop (-1 for
 * an unknown or dangling id); move the music stream to a frame boundary
 * (decoder history restarts at zero there); the playing track's length. */
int b64_snd_test_effect(int32_t id, uint32_t *samples, uint32_t *rate, int *looped);
void b64_snd_test_music_seek(uint32_t sample);
uint32_t b64_snd_test_music_samples(void);
#endif
