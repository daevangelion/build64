/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/warp.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_WARP_H
#define BLOOD_WARP_H
#include "common_game.h"

typedef struct ZONE {
    int x, y, z;
    short sectnum, ang;
} ZONE;
extern ZONE gStartZone[kMaxPlayers];

void warpInit(void);
/* The reference overloads CheckLink:
 *   CheckLink(spritetype *)             -> CheckLink
 *   CheckLink(int *x, *y, *z, *nSector) -> CheckLinkXYZ */
int CheckLink(spritetype *pSprite);
int CheckLinkXYZ(int *x, int *y, int *z, int *nSector);
#endif
