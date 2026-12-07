/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/global.c at 55c5f95 (the tables it defines, placed in the engine's rows); see game/duke/LICENSE. */
/* The game's tables in the engine's rows (dukemem.c). */
#ifndef DUKE_DUKEMEM_H
#define DUKE_DUKEMEM_H
#include <stdint.h>

/* game_init: the state row's tables, zeroed. */
void duke_mem_boot(void);
/* game_new, game_new_match: the state row's tables zeroed again but the
 * message slots, so a new game starts from the state the original starts
 * from in a new process (the saves' base, duke-save.md 5.1). */
void duke_mem_fresh(void);
/* game_map_start: the map row's tables for the bound map. */
void duke_mem_map(void);
/* Bytes the game took from each row (16-byte rounding included). */
uint32_t duke_mem_state_bytes(void);
uint32_t duke_mem_map_bytes(void);
#endif
