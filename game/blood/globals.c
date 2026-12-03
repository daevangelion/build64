/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/globals.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "config.h"
#include "globals.h"

ClockTicks gFrameClock;
ClockTicks gFrameTicks;
int gFrame;
int gFrameRate;

/* The settings and cheat switches the simulation reads (config.cpp), at
 * the reference's defaults, which are the oracle's. */
int32_t gCenterViewOnDrop = 0;
int32_t gAutoAim = 1;
int32_t gWeaponSwitch = 1;
int32_t gbAdultContent = 0;
int32_t gWeaponsV10x = 0;
bool gNoClip;
bool gInfiniteAmmo;
bool gFullMap;

/* misc.cpp: the view-only generator. Never part of the simulation state. */
unsigned int randSeed = 1;

unsigned int qrand(void)
{
    if (randSeed&0x80000000)
        randSeed = ((randSeed<<1)^0x20000004)|0x1;
    else
        randSeed = randSeed<<1;
    return randSeed&0x7fff;
}

void __dassert(const char *pzExpr, const char *pzFile, int nLine)
{
    sys_error("Assertion failed: %s in file %s at line %d", pzExpr, pzFile, nLine);
}

void __dassert_unit(int nLine)
{
    sys_error("Assertion failed in an enemy family's code unit at line %d", nLine);
}
