/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/db.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_GAMEMEM_H
#define BLOOD_GAMEMEM_H
#include "common_game.h"

/* The game's pool tables (PORT.md section 3): every table the reference
 * sizes by a compile-time maximum. gameMemBoot takes the per-boot tables
 * from the game state pool; gameMemMapStart takes the per-map tables from
 * the map pool at the loaded map's counts and sets kMaxXSprites,
 * kMaxXWalls, kMaxXSectors. */
void gameMemBoot(void);
/* Online client: the thin mode's per-boot tables only (the rest NULL). */
void gameMemThinBoot(void);
void gameMemMapStart(const game_map_t *pMap);
/* A new game (game_new): the per-boot tables back to their boot state,
 * zero, but the two game_init fills (costable, weaponQAVTable), so that
 * nothing of an earlier game is left in them. */
void gameMemNewGame(void);
/* One log line per table: element bytes, count, bytes, pool; then totals. */
void gameMemReport(void);
uint32_t gameMemBootBytes(void);
uint32_t gameMemMapBytes(void);
#endif
