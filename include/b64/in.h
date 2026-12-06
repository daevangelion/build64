/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
/* Ported from MIT ac3n64 04134cc. */
#ifndef B64_IN_H
#define B64_IN_H
#include <stdint.h>
#include "b64/game.h"
/* The pad as read: buttons in the controller's word (B64_PAD_*), stick
 * -80..80 (right and up positive). */
typedef struct { uint16_t buttons; int8_t x, y; } b64_input_t;
enum {
 B64_PAD_A = 0x8000, B64_PAD_B = 0x4000, B64_PAD_Z = 0x2000, B64_PAD_START = 0x1000,
 B64_PAD_UP = 0x0800, B64_PAD_DOWN = 0x0400, B64_PAD_LEFT = 0x0200, B64_PAD_RIGHT = 0x0100,
 B64_PAD_L = 0x0020, B64_PAD_R = 0x0010,
 B64_PAD_C_UP = 0x0008, B64_PAD_C_DOWN = 0x0004, B64_PAD_C_LEFT = 0x0002, B64_PAD_C_RIGHT = 0x0001
};
/* Pad `port` (0..3) for the tick being run (engine/core/sys.h sys_pad_read). */
b64_input_t b64_input_read(unsigned port);
/* Bit k: a controller in port k (cart; the host has none). */
uint32_t b64_input_connected(void);
/* The pad of one tick as the game's input (docs/controls.md). `held` is
 * the previous tick's buttons (press-tick actions fire when a button goes
 * down); the caller keeps it. */
void b64_input_game(b64_input_t pad, uint16_t held, game_input_t *out);
/* The table b64_input_game applies: GAME_PAD_* of the game's declaration
 * (set by the engine at boot; GAME_PAD_BLOOD until then). A build without
 * Shadow Warrior (B64_SW 0) has Blood's table only. */
#if B64_SW
void b64_input_layout(uint32_t layout);
#endif
#endif
