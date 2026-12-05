/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/seq.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_SEQ_H
#define BLOOD_SEQ_H
#include "common_game.h"
#include "seqcb.h"

/* One decoded frame of a sequence (the reference overlays this record on
 * the resource; the port decodes the source bits, seq.c). */
typedef struct SEQFRAME {
    unsigned int tile           : 12;
    unsigned int transparent    : 1; // mostly translucent
    unsigned int transparent2   : 1; // less translucent
    unsigned int blockable      : 1; // blocking
    unsigned int hittable       : 1; // hitscan sensitive
    unsigned int xrepeat        : 8; //
    unsigned int yrepeat        : 8; //
    signed   int shade          : 8; //
    unsigned int pal            : 5; //
    unsigned int trigger        : 1; // callback trigger
    unsigned int smoke          : 1; // smoke view sprite
    unsigned int autoaim        : 1; // weapon auto-aim sensitive
    unsigned int pushable       : 1; // can be pushed down via action key
    unsigned int playSound      : 1; // play global sound + random(soundRange)
    unsigned int invisible      : 1; //
    unsigned int xflip          : 1; //
    unsigned int yflip          : 1; //
    unsigned int tile2          : 4; // extends max tile number to 32767
    unsigned int reserved       : 7;
} SEQFRAME;

typedef struct ACTIVE
{
    unsigned char type;
    unsigned short xindex;
} ACTIVE;

/* The reference keeps a resource handle and a locked pointer to the
 * sequence; resources are resident here, so the instance points at the
 * resource's source bytes (header members and frames are read through
 * accessors in seq.c). */
typedef struct SEQINST
{
    const uint8_t *pSequence; /* NULL when no sequence is set */
    int nSeq;
    short nCallbackID;
    short timeCount;
    unsigned char frameIndex;
    char isPlaying;
} SEQINST;

static inline int seqGetTile(SEQFRAME* pFrame)
{
    return pFrame->tile+(pFrame->tile2<<12);
}

static inline int seqGetPal(SEQFRAME* pFrame)
{
    return pFrame->pal;
}

#define kMaxSequences 1024
/* Pool tables (gamemem.c). */
extern ACTIVE *activeList;  /* [kMaxSequences] */
extern SEQINST *siWall;     /* [kMaxXWalls] */
extern SEQINST *siCeiling;  /* [kMaxXSectors] */
extern SEQINST *siFloor;    /* [kMaxXSectors] */
extern SEQINST *siSprite;   /* [kMaxXSprites] */
extern SEQINST *siMasked;   /* [kMaxXWalls] */

/* The reference's gSysRes.Lookup(id, "SEQ") as an existence test. */
const void *seqLookup(int id);
void seqPrecacheId(int id);
SEQINST* GetInstance(int nType, int nXIndex);
/* default: nCallbackID = -1 */
void seqSpawn(int nSeq, int nType, int nXIndex, int nCallbackID);
void seqKill(int nType, int nXIndex);
void seqKillAll(void);
#if defined(B64_HOST) && !defined(B64_PC)
/* Server bots: the active list's copy and its restore (seq.c). */
int seqActiveSave(ACTIVE *pOut);
void seqActiveRestore(const ACTIVE *pIn, int nCount);
#endif
int seqGetStatus(int nType, int nXIndex);
int seqGetID(int nType, int nXIndex);
void seqProcess(int nTicks);
/* seqProcess for one instance only (a player's prediction). */
void seqProcessOne(int nType, int nXIndex, int nTicks);
/* Online client: set an instance as a record gives it (the sequence by its
 * number, frame, time, callback), in the active list while it plays. */
void seqSetInstance(int nType, int nXIndex, int nSeq, int nFrame, int nTimeCount, int nCallbackID, bool bPlaying);
#endif
