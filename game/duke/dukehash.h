/* SPDX-License-Identifier: GPL-2.0-only */
/* Written from docs/specs/duke-oracle-fixtures.md 4.2; with sections 5, 6 and 7 (the oracle's hashes); see game/duke/LICENSE. */
/* The oracle's hashed state (dukehash.c). */
#ifndef DUKE_DUKEHASH_H
#define DUKE_DUKEHASH_H
#include <stdint.h>

#define DUKE_PLAYER_FIELDS 72
#define DUKE_GLOBALS 16
#define DUKE_SPRITE_BLOCK 120
/* The oracle's sprite pool (duke-oracle-fixtures.md 1). */
#define DUKE_ORACLE_POOL 4096

extern uint32_t duke_ticks, duke_draws_base;
void duke_player_fields(int p, int32_t *f);
void duke_globals(int32_t *g);
void duke_sprite_block(int i, uint8_t *b);
void duke_sector_bytes(int s, uint8_t *p);
void duke_wall_bytes(int w, uint8_t *p);
int32_t duke_live_count(void);
uint64_t duke_hash_state(int32_t tick);
uint64_t duke_hash_world(void);
uint64_t duke_hash_game(void);
#endif
