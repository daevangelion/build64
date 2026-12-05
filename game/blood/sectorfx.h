/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/sectorfx.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_SECTORFX_H
#define BLOOD_SECTORFX_H
#include "common_game.h"

extern int shadeCount;
extern int panCount;
/* Pool tables (gamemem.c). */
extern short *shadeList;     /* [kMaxXSectors] */
extern short *panList;       /* [kMaxXSectors] */
extern char *gotsectorROR;   /* [bitmap_size(kMaxSectors)] */
extern short *wallPanList;         /* [kMaxXWalls] */
extern short *wallPanListSect;     /* [kMaxXWalls] */
extern short *wallPanListNextSect; /* [kMaxXWalls] */

void DoSectorLighting(void);
void UndoSectorLighting(void);
/* Port: the reference's view applies DoSectorLighting before each drawn
 * frame and leaves the offset in the world tables until the next frame;
 * here the offset is view state. SectorLightingApply (game_view) removes
 * the last frame's offset and applies this frame's; SectorLightingUndo
 * removes it (idempotent) and runs first in every entry point that reads
 * or writes simulation state (game_tick, game_state_hash, game_save,
 * game_save_sink, game_load). game_map_start calls SectorLightingForget
 * instead: the loader has replaced the tables the offset was in. The
 * applied flag is not saved or hashed. UndoSectorLighting (no caller in
 * the reference) is not used: it indexes xsector by sector number. */
void SectorLightingApply(void);
void SectorLightingUndo(void);
void SectorLightingForget(void);
void DoSectorPanning(void);
void InitSectorFX(void);
/* An online client's lighting list (thin map start). */
void InitSectorFXThin(void);
/* default: bClearAll = false */
void ClearGotSectorSectorFX(const bool bClearAll);
void UpdateGotSectorSectorFX(void);
#endif
