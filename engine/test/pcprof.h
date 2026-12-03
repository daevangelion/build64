/* SPDX-License-Identifier: MIT */
#ifndef B64_TEST_PCPROF_H
#define B64_TEST_PCPROF_H
/* The opt-in PC-sampling probe's hooks (plat/n64/pc-profile.c, linked only
 * by `make B64_PCPROF=game|frame ...`; plat/n64/module.mk). Weak: a build
 * without the probe has them null and engine/test/trace.c skips them. */
/* Before (done 0) and after (done 1) every game_tick (b64_play_tick). */
void b64_pcprof_tick(int done) __attribute__((weak));
/* After every frame's draw (b64_play_draw). */
void b64_pcprof_drawn(void) __attribute__((weak));
#endif
