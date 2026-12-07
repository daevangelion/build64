/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_GLUE_H
#define B64_RES_GLUE_H
#include <stdint.h>
#include "b64/game.h"
/* The engine side of the game link (include/b64/game.h and eng.h): what a
 * scene that runs a game calls around the game's entry points. */
/* Loading state, once: mount the pack (fatal without one), bind the math
 * tables, boot the tile cache, read the game resources. */
void b64_game_boot(void);
/* The pack's math tables (section TABL) bound into the Build API, once,
 * from the `io` row. */
void b64_tables_bind(void);
/* The game resource sections (docs/formats/n64-game.md) into the `gameres`
 * row, once; part of b64_game_boot. */
void b64_res_boot(void);
/* Loading state: load the named map (b64_map_load) and its game records
 * section (docs/formats/n64-map.md section 5) into the `map` row, and fill
 * *out for game_map_start. Fatal, naming the reason, on a missing or
 * malformed records section. */
void b64_game_map(const char *name, game_map_t *out);
/* Brackets the game's loading calls (game_init, game_map_start): a tile
 * hint then reads the tile now; outside it a hint reads nothing. */
void b64_game_loading(int on);
/* Calls start(map) (the game's game_map_start) in the code loading state,
 * the only place eng_code_units may change the game's code units. */
void b64_game_map_start(const game_map_t *map, void (*start)(const game_map_t *));
#if B64_SW
/* Inside b64_game_map_start once the game's start has named its closure
 * (and the selftest's negative controls): each of game_decl_t.play_units
 * is a game unit and loaded, else fatal naming it and the map. */
void b64_play_units_check(const char *map);
#endif
#if B64_SW && defined(B64_HOST)
/* b64-host --plant-save-unit N: the map start's pause guard counts the
 * game's save unit as N pages (0: its own), the fit proof's control of the
 * declared unit (tools/cook/codefit.py). */
extern uint32_t b64_plant_save_pages;
#endif
#endif
