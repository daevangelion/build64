/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/endgame.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_ENDGAME_H
#define BLOOD_ENDGAME_H
#include "common_game.h"

/* The reference's manager classes have one instance each:
 * gKillMgr.method(...) -> gKillMgr_method(...), likewise gSecretMgr. The
 * data members stay members of the instances. */
typedef struct CKillMgr {
    int at0, at4;
} CKillMgr;

typedef struct CSecretMgr {
    int nAllSecrets, nNormalSecretsFound, nSuperSecretsFound;
} CSecretMgr;

extern CSecretMgr gSecretMgr;
extern CKillMgr gKillMgr;

bool gKillMgr_AllowedType(spritetype *pSprite);
void gKillMgr_SetCount(int);
/* The reference overloads AddCount: AddCount(int) -> gKillMgr_AddCount,
 * AddCount(spritetype *) -> gKillMgr_AddCountSprite. */
void gKillMgr_AddCount(int);
void gKillMgr_AddCountSprite(spritetype *pSprite);
void gKillMgr_AddKill(spritetype *pSprite);
void gKillMgr_RemoveKill(spritetype *pSprite);
void gKillMgr_CountTotalKills(void);
void gKillMgr_Clear(void);
void gSecretMgr_SetCount(int);
void gSecretMgr_Found(int);
void gSecretMgr_Clear(void);
#endif
