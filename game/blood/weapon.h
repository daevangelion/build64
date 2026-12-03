/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/weapon.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_WEAPON_H
#define BLOOD_WEAPON_H
#include "common_game.h"
#include "blood.h"
#include "db.h"
#include "player.h"
#include "qav.h"


#define kQAVEndVanilla  125
#define kQAVCanDown2Fix 125 // custom qav for spray can unequip animation fix
#define kQAVEnd         126

extern QAV* weaponQAV[];
extern QAV *weaponQAVTable; /* [kQAVEnd], game state pool (gamemem.c) */

char checkLitSprayOrTNT(PLAYER *pPlayer);
void WeaponInit(void);
void WeaponRaise(PLAYER *pPlayer);
void WeaponLower(PLAYER *pPlayer);
/* default: checkUnderwater = true */
char WeaponIsEquipable(PLAYER *pPlayer, int nWeapon, char checkUnderwater);
char WeaponUpgrade(PLAYER *pPlayer, char newWeapon);
void WeaponProcess(PLAYER *pPlayer);
void WeaponUpdateState(PLAYER* pPlayer);
void teslaHit(spritetype *pMissile, int a2);
/* defaults: a3 = -1, a4 = 0 */
void StartQAV(PLAYER* pPlayer, int nWeaponQAV, int a3, char a4);
void WeaponPrecache(void);
void WeaponDraw(PLAYER *pPlayer, int a2, int x, int y, int a5);
#endif
