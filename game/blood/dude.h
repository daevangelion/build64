/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/dude.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_DUDE_H
#define BLOOD_DUDE_H
#include "actor.h"
#include "blood.h"
typedef struct DUDEINFO {
    short seqStartID; // seq
    short startHealth; // health
    unsigned short mass; // mass
    int at6; // unused?
    unsigned char clipdist; // clipdist
    int eyeHeight;
    int aimHeight; // used by just Cerberus
    int hearDist; // hear radius
    int seeDist; // sight radius
    int periphery; // periphery
    int meleeDist; // unused?
    int fleeHealth; // at which hp level enemy will turn in burning dude
    int hinderDamage; // recoil damage
    int changeTarget; // chance to change target when attacked someone else
    int changeTargetKin; // chance to change target when attacked by same type
    int alertChance;
    char lockOut; // indicates if this dude can trigger something via trigger flags
    int frontSpeed; // acceleration
    int sideSpeed; // dodge
    int backSpeed; // backward speed (unused)
    int angSpeed; // turn speed
    int nGibType[3]; // which gib used when explode dude
    int startDamage[kDamageMax]; // start damage shift
    int curDamage[kDamageMax]; // current damage stat (post-shift)
    int at8c; // unused ?
    int at90; // unused ?
} DUDEINFO;

extern DUDEINFO dudeInfo[kDudeMax-kDudeBase];
extern DUDEINFO gPlayerTemplate[4];
extern DUDEINFO fakeDudeInfo;

static inline DUDEINFO *getDudeInfo(int const nType)
{
    if (nType >= kDudeBase && nType < kDudeMax)
        return &dudeInfo[nType - kDudeBase];
    return &fakeDudeInfo;
}
#endif
