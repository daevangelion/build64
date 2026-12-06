/* SPDX-License-Identifier: MIT */
/* B64_GAME=duke before the game tree exists (engine/test/module.mk): Duke
 * Nukem 3D's declaration (docs/specs/duke-sim.md 1.1) and nothing else, so
 * the engine links and boots with its rate, pad table and packet size. Every
 * other game entry point stays absent (weak in the engine): a scene that
 * asks for the game fails closed naming it. The cook's tile set holds the
 * run-time tiles 5,120-5,124 (duke-sim.md 3.3): tile_numbers 0. */
#include "b64/game.h"
void game_declare(game_decl_t *out)
{
 out->tick_hz = 30u; out->pad_layout = GAME_PAD_DUKE; out->packet_bytes = 10u; out->tile_numbers = 0u;
 out->save_unit = 0; out->crosshair = 0u;
}
