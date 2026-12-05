/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/triggers.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_TRIGGERS_H
#define BLOOD_TRIGGERS_H
#include "common_game.h"

#include "blood.h"
#include "db.h"
#include "eventq.h"
#include "dude.h"
#include "player.h"

typedef enum BUSYID {
    BUSYID_0 = 0,
    BUSYID_1,
    BUSYID_2,
    BUSYID_3,
    BUSYID_4,
    BUSYID_5,
    BUSYID_6,
    BUSYID_7,
} BUSYID;

/* The reference's limit without the modern extensions. */
#define kMaxBusyCountVanilla 128
#define kMaxBusyCount kMaxBusyCountVanilla

typedef struct BUSY {
    int at0;
    int at4;
    int at8;
    BUSYID atc;
} BUSY;

/* Pool tables (gamemem.c). */
extern BUSY *gBusy;       /* [kMaxBusyCount] */
extern int *basePath;     /* [kMaxXSectors], by extension record: *basePathAt(nSector) */
int *basePathAt(int nSector);
extern short *gMotionSectors; /* [kMaxXSectors]: the sectors ProcessMotion moves (port) */
extern int gBusyCount;

/* The reference passes EVENT by const reference: by value here (8 bytes). */
void trTriggerSector(unsigned int nSector, XSECTOR *pXSector, int command, int causerID);
void trMessageSector(unsigned int nSector, EVENT event);
void trTriggerWall(unsigned int nWall, XWALL *pXWall, int command, int causerID);
void trMessageWall(unsigned int nWall, EVENT event);
void trTriggerSprite(unsigned int nSprite, XSPRITE *pXSprite, int command, int causerID);
void trMessageSprite(unsigned int nSprite, EVENT event);
void trProcessBusy(void);
void trInit(void);
void trTextOver(int nId);
void trTextOverTo(int nPlayer, int nId);
char SetSpriteState(int nSprite, XSPRITE* pXSprite, int nState, int causerID);
char SetWallState(int nWall, XWALL* pXWall, int nState, int causerID);
char SetSectorState(int nSector, XSECTOR* pXSector, int nState, int causerID);
void TeleFrag(int nKiller, int nSector);
void SectorStartSound(int nSector, int nState);
void SectorEndSound(int nSector, int nState);
void PathSound(int nSector, int nSound);
void TranslateSector(int nSector, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10, int a11, char bAllWalls);

void AddBusy(int a1, BUSYID a2, int nDelta);
void ReverseBusy(int a1, BUSYID a2);
unsigned int GetSourceBusy(EVENT a1);
unsigned int GetWaveValue(unsigned int nPhase, int nType);
#endif
