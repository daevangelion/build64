/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/global.c at 55c5f95 (the tables it defines, placed in the engine's rows); see game/duke/LICENSE. */
/* The game's tables in the engine's rows (duke-sim.md 5.3):
 *  - the game state row (eng_game_state_alloc, once at game_init): the
 *    per-sprite actor records, the player records and starts, the effector
 *    points, cyclers, animated walls, the debris queue, the frag table and
 *    the message slots the scripts and play write; zeroed;
 *  - the map row (eng_map_alloc, at every map start, sized from the map's
 *    counts): the bots' sector search.
 * The records hold no pointers (the player's palette is an id). Sizes:
 * `duke-host --rows` prints them. */
#include "duke3d.h"
#include "dukemem.h"

extern short *searchsect, *searchparent;

/* The state row's tables: pointer, element, count. */
#define DUKE_STATICS(X) \
    X(hittype, struct weaponhit, MAXSPRITES) \
    X(ps, struct player_struct, MAXPLAYERS) \
    X(po, struct player_orig, MAXPLAYERS) \
    X(msx, int, 2048) \
    X(msy, int, 2048) \
    X(cyclers, short[6], MAXCYCLERS) \
    X(animwall, struct animwalltype, MAXANIMWALLS) \
    X(spriteq, short, 1024) \
    X(frags, short[MAXPLAYERS], MAXPLAYERS) \
    X(fta_quotes, char[64], NUMOFFIRSTTIMEACTIVE) \
    X(oldipos, int, MAXINTERPOLATIONS) \
    X(bakipos, int, MAXINTERPOLATIONS) \
    X(curipos, int *, MAXINTERPOLATIONS)

static uint32_t stateBytes, mapBytes;

UNIT_CODE(gstart) void duke_mem_boot(void)
{
#define DUKE_ALLOC(name, type, count) \
    name = eng_game_state_alloc(sizeof(type) * (count)); \
    memset(name, 0, sizeof(type) * (count)); \
    stateBytes += (sizeof(type) * (count) + 15u) & ~15u;
    DUKE_STATICS(DUKE_ALLOC)
#undef DUKE_ALLOC
}

void duke_mem_fresh(void)
{
#define DUKE_ZERO(name, type, count) \
    if ((void *)name != (void *)fta_quotes) \
        memset(name, 0, sizeof(type) * (count));
    DUKE_STATICS(DUKE_ZERO)
#undef DUKE_ZERO
}

void duke_mem_map(void)
{
    uint32_t n = (uint32_t)numsectors * sizeof(short);

    searchsect = eng_map_alloc(n);
    searchparent = eng_map_alloc(n);
    mapBytes = 2 * ((n + 15u) & ~15u);
}

uint32_t duke_mem_state_bytes(void)
{
    return stateBytes;
}

uint32_t duke_mem_map_bytes(void)
{
    return mapBytes;
}
