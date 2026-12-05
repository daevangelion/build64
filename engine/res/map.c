/* SPDX-License-Identifier: MIT */
/* The loaded map's resident side: its description, the map pool's
 * allocator, and the loader's entry point. The loader itself is code unit
 * `mapload` (engine/res/mapload_map.c). */
#include "b64/map.h"
#include "b64/pack.h"
#include "b64/tiles.h"
#include "b64/mem.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/res/mapload.h"
static b64_map_t current;
static int loaded;
mapload_call_t mapload_call;
b64_map_t *map_state(void) { return &current; }
void map_set_loaded(int on) { loaded=on; }
int map_is_loaded(void) { return loaded; }
void *b64_map_alloc(uint32_t bytes)
{
 if(!loaded)sys_error("map: allocation without a map");
 return b64_mem_alloc(B64_MEM_map,bytes);
}
const b64_map_t *b64_map_load(const char *name)
{
 mapload_call.name=name; mapload_call.map=NULL;
 (void)code_run("mapload",MAPLOAD_OP_MAP);
 return mapload_call.map;
}
const b64_map_t *b64_map_current(void) { return loaded ? &current : NULL; }
/* A custom map's slot (engine/res/overlay.h): checked and mounted by unit
 * `mapload`; the tile set binds again at the next map load (the overlay's
 * generation changed). */
int b64_overlay_mount(b64_overlay_call_t *c)
{
 /* the limits come from the tile cache's rooms (booted once, at boot) */
 b64_pack_mount(); b64_tiles_boot();
 mapload_call.overlay=c;
 (void)code_run("mapload",MAPLOAD_OP_OVERLAY);
 return c->result;
}
void b64_overlay_unmount(void) { b64_pack_overlay_off(); }
