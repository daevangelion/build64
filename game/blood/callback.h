/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/callback.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_CALLBACK_H
#define BLOOD_CALLBACK_H
#include "common_game.h"
void sleeveStopBouncing(spritetype* pSprite);

typedef enum CALLBACK_ID {
    kCallbackNone = -1,
    kCallbackFXFlameLick = 0,
    kCallbackRemove = 1,
    kCallbackFXFlareBurst = 2,
    kCallbackFXFlareSpark = 3,
    kCallbackFXFlareSparkLite = 4,
    kCallbackFXZombieSpurt = 5,
    kCallbackFXBloodSpurt = 6,
    kCallbackFXArcSpark = 7,
    kCallbackFXDynPuff = 8,
    kCallbackRespawn = 9,
    kCallbackPlayerBubble = 10,
    kCallbackEnemeyBubble = 11,
    kCallbackCounterCheck = 12,
    kCallbackFinishHim = 13,
    kCallbackFXBloodBits = 14,
    kCallbackFXTeslaAlt = 15,
    kCallbackFXBouncingSleeve = 16,
    kCallbackReturnFlag = 17,
    kCallbackFXPodBloodSpray = 18,
    kCallbackFXPodBloodSplat = 19,
    kCallbackLeechStateTimer = 20,
    kCallbackDropVoodoo = 21, // unused
    kCallbackMax,
} CALLBACK_ID;

extern void (*gCallback[kCallbackMax])(int);
#endif
