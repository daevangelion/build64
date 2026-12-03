/* SPDX-License-Identifier: MIT */
/* M4 negative control (test/scenes/m4-starve.route): the cost scene with
 * the audio read allowance cut to 256 bytes a tick. */
#define STARVE 1
#include "engine/snd/scene-bench.c"
