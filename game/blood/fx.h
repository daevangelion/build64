/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/fx.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_FX_H
#define BLOOD_FX_H
#include "common_game.h"

typedef enum FX_ID {
    FX_NONE = -1,
    FX_0 = 0,
    FX_1,
    FX_2,
    FX_3,
    FX_4,
    FX_5,
    FX_6,
    FX_7,
    FX_8,
    FX_9,
    FX_10,
    FX_11,
    FX_12,
    FX_13,
    FX_14,
    FX_15,
    FX_16,
    FX_17,
    FX_18,
    FX_19,
    FX_20,
    FX_21,
    FX_22,
    FX_23,
    FX_24,
    FX_25,
    FX_26,
    FX_27,
    FX_28,
    FX_29,
    FX_30,
    FX_31,
    FX_32,
    FX_33,
    FX_34,
    FX_35,
    FX_36,
    FX_37,
    FX_38,
    FX_39,
    FX_40,
    FX_41,
    FX_42,
    FX_43,
    FX_44,
    FX_45,
    FX_46,
    FX_47,
    FX_48,
    FX_49,
    FX_50,
    FX_51,
    FX_52,
    FX_53,
    FX_54,
    FX_55,
    FX_56,
    kFXMax
} FX_ID;

/* The reference's CFX class has one instance, gFX: gFX.method(...) -> gFX_method(...). */
void gFX_fxKill(int);
void gFX_fxFree(int);
/* default: duration = 0 */
spritetype * gFX_fxSpawn(FX_ID, int, int, int, int, unsigned int duration);
void gFX_fxProcess(void);

void fxSpawnBlood(spritetype *pSprite, int a2);
void fxSpawnPodBlood(spritetype *pSprite, int a2);
void fxSpawnEjectingBrass(spritetype *pSprite, int z, int a3, int a4);
void fxSpawnEjectingShell(spritetype *pSprite, int z, int a3, int a4);

void fxPrecache(void);
#endif
