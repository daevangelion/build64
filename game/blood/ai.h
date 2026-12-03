/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/ai.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_AI_H
#define BLOOD_AI_H
#include "common_game.h"
#include "actor.h"
#include "db.h"

struct AISTATE {
    int stateType; // By NoOne: current type of state. Basically required for kModernDudeTargetChanger, but can be used for something else.
    int seqId;
    int funcId; // seq callback
    int stateTicks;
    void(*enterFunc)(spritetype *, XSPRITE *);
    void(*moveFunc)(spritetype *, XSPRITE *);
    void(*thinkFunc)(spritetype *, XSPRITE *);
    AISTATE *nextState;
};
extern AISTATE aiState[];
extern AISTATE genIdle;
extern AISTATE genRecoil;
/* port: a state's number in aistates.h (-1 for NULL; fatal for a state not
 * listed there), and the state of a number (NULL outside the list). */
int aiStateNumber(const AISTATE *pState);
AISTATE *aiStateOfNumber(int nNumber);

typedef enum AI_SFX_PRIORITY {
    AI_SFX_PRIORITY_0 = 0,
    AI_SFX_PRIORITY_1,
    AI_SFX_PRIORITY_2,
} AI_SFX_PRIORITY;


typedef struct DUDEEXTRA_STATS
{
    __extension__ union {
        int thinkTime;
        int birthCounter;
    };
    char active;
} DUDEEXTRA_STATS;

/* Members as in the reference, ordered to 16 bytes; sfx_priority holds an
 * AI_SFX_PRIORITY. */
typedef struct DUDEEXTRA
{
    int clock;
    DUDEEXTRA_STATS stats;
    char teslaHit;
    signed char sfx_priority;
} DUDEEXTRA;

typedef struct TARGETTRACK {
    int at0;
    int at4;
    int at8; // view angle
    int atc;
    int at10; // Move predict
} TARGETTRACK;

extern int gCultTeslaFireChance[5];
/* Pool tables (gamemem.c), [kMaxXSprites]. */
extern DUDEEXTRA *gDudeExtra;
extern int *gDudeSlope;
extern int *cumulDamage;

bool dudeIsPlayingSeq(spritetype *pSprite, int nSeq);
void aiPlay3DSound(spritetype *pSprite, int soundId, AI_SFX_PRIORITY nPriority, int chanId);
void aiNewState(spritetype *pSprite, XSPRITE *pXSprite, AISTATE *pAIState);
void aiChooseDirection(spritetype *pSprite, XSPRITE *pXSprite, int a3);
void aiMoveForward(spritetype *pSprite, XSPRITE *pXSprite);
void aiMoveTurn(spritetype *pSprite, XSPRITE *pXSprite);
void aiMoveDodge(spritetype *pSprite, XSPRITE *pXSprite);
void aiActivateDude(spritetype *pSprite, XSPRITE *pXSprite);
/* The reference overloads aiSetTarget:
 *   aiSetTarget(pXSprite, x, y, z)  -> aiSetTargetXYZ
 *   aiSetTarget(pXSprite, nTarget)  -> aiSetTarget */
void aiSetTargetXYZ(XSPRITE *pXSprite, int x, int y, int z);
void aiSetTarget(XSPRITE *pXSprite, int nTarget);
int aiDamageSprite(spritetype *pSprite, XSPRITE *pXSprite, int nSource, DAMAGE_TYPE nDmgType, int nDamage);
void aiThinkTarget(spritetype *pSprite, XSPRITE *pXSprite);
void aiLookForTarget(spritetype *pSprite, XSPRITE *pXSprite);
void aiProcessDudes(void);
void aiInit(void);
void aiInitSprite(spritetype *pSprite);
bool CanMove(spritetype* pSprite, int a2, int nAngle, int nRange);
void RecoilDude(spritetype* pSprite, XSPRITE* pXSprite);
#endif
