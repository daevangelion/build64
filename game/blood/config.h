/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/config.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_CONFIG_H
#define BLOOD_CONFIG_H
#include "common_game.h"

/* The settings and cheat switches the simulation reads, at the values the
 * oracle runs with (docs/specs/oracle-fixtures.md section 1). */
extern int32_t gCenterViewOnDrop;
extern int32_t gAutoAim;
extern int32_t gWeaponSwitch;
extern int32_t gbAdultContent;
extern int32_t gWeaponsV10x;
extern bool gNoClip;
extern bool gInfiniteAmmo;
extern bool gFullMap;
#endif
