/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/tile.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_TILE_H
#define BLOOD_TILE_H
#include "common_game.h"

typedef enum SurfaceType {
    kSurfNone = 0,
    kSurfStone,
    kSurfMetal,
    kSurfWood,
    kSurfFlesh,
    kSurfWater,
    kSurfDirt,
    kSurfClay,
    kSurfSnow,
    kSurfIce,
    kSurfLeaves,
    kSurfCloth,
    kSurfPlant,
    kSurfGoo,
    kSurfLava,
    kSurfMax
} SurfaceType;

extern const char *surfType; /* [kMaxTiles], resident resource */

void tileInit(void);
void tilePreloadTile(int nTile);
/* default: nType = 1 */
void tilePrecacheTile(int nTile, int nType);
/* default: nType = 0 */
char tileGetSurfType(int hit, int nType);
#endif
