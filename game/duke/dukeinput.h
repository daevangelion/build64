/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/player.c at 55c5f95 (getinput); see game/duke/LICENSE. */
/* The per-tick packet from game_input_t (dukeinput.c). */
#ifndef DUKE_DUKEINPUT_H
#define DUKE_DUKEINPUT_H
#include "b64/game.h"

void duke_packet_from_input(const game_input_t *in, int snum, input *loc);
#endif
