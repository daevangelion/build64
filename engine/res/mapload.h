/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_MAPLOAD_H
#define B64_RES_MAPLOAD_H
#include <stdint.h>
#include "b64/map.h"
#include "b64/game.h"
#include "engine/res/overlay.h"
/* Code unit `mapload` (engine/res/mapload_*.c): the code that runs only
 * while a map loads. Its resident entry points (b64_map_load, b64_game_map)
 * fill the call block and run the unit (code_run: loaded into the frames a
 * map start keeps free, called, unloaded); inside the unit, its parts call
 * each other directly. */
enum { MAPLOAD_OP_MAP = 1, MAPLOAD_OP_GAME_MAP, MAPLOAD_OP_TILES_BIND, MAPLOAD_OP_OVERLAY };
typedef struct {
 const char *name;
 game_map_t *out;
 const b64_map_t *map;
 uint32_t tileset;
 b64_overlay_call_t *overlay;
} mapload_call_t;
extern mapload_call_t mapload_call;
/* The unit's parts. */
const b64_map_t *mapload_map(const char *name);
void mapload_game_map(const char *name, game_map_t *out);
void mapload_overlay(b64_overlay_call_t *c);
/* engine/res/map.c's state, resident: the loaded map's description and
 * whether a map is loaded. */
b64_map_t *map_state(void);
void map_set_loaded(int loaded);
int map_is_loaded(void);
#endif
