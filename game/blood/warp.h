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
/* An online client's link tables from the map's markers (thin mode). */
void warpInitThin(void);
/* The link marker `nSprite` of gUpperLink, gLowerLink or a marker's owner:
 * the sprite; in thin mode the client's copy (warpInitThin), as the
 * client's sprite table need not hold the marker. Every read of a link
 * marker goes through it. */
extern spritetype *gThinMarker;
spritetype *warpMarkerThin(int nSprite);
static inline spritetype *warpMarker(int nSprite)
{
    return gThinMarker ? warpMarkerThin(nSprite) : &sprite[nSprite];
}
/* The reference overloads CheckLink:
 *   CheckLink(spritetype *)             -> CheckLink
 *   CheckLink(int *x, *y, *z, *nSector) -> CheckLinkXYZ */
int CheckLink(spritetype *pSprite);
int CheckLinkXYZ(int *x, int *y, int *z, int *nSector);
#endif
