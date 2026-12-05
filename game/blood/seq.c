/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/seq.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"

#include "db.h"
#include "eventq.h"
#include "globals.h"
#include "levels.h"
#include "loadsave.h"
#include "sfx.h"
#include "seq.h"
#include "gameutil.h"
#include "actor.h"
#include "tile.h"
#include "view.h"
#include "statehash.h"
#include "player.h"

static int activeCount = 0;

int seqActiveCount(void)
{
    return activeCount;
}

#if defined(B64_HOST) && !defined(B64_PC)
/* Server bots (bot.c): a probe's movement may start the body's sequence
 * (appended) or end it (the last entry moved into its place); the probe
 * puts the table back as it was, entries past the count too (a save
 * writes the whole table). pOut holds kMaxSequences entries. */
int seqActiveSave(ACTIVE *pOut)
{
    memcpy(pOut, activeList, kMaxSequences*sizeof(activeList[0]));
    return activeCount;
}

void seqActiveRestore(const ACTIVE *pIn, int nCount)
{
    dassert(nCount >= 0 && nCount <= kMaxSequences);
    memcpy(activeList, pIn, kMaxSequences*sizeof(activeList[0]));
    activeCount = nCount;
}
#endif

/* The reference fills this table at start-up (seqRegisterClient); the
 * numbers are fixed in seqcb.h. */
static void(*const clientCallback[kSeqClientMax])(int, int) = {
#define X(id, fn) fn,
 SEQ_CLIENTS(X)
#undef X
};

/* ---- the sequence resource in source bytes (docs/formats/src-seq.md) ---- */
static int seqLE16(const uint8_t *p) { return (int16_t)(p[0]|(p[1]<<8)); }
static uint32_t seqLE32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static int seqVersion(const uint8_t *pSeq) { return seqLE16(pSeq+4); }
static int seqFrames(const uint8_t *pSeq) { return seqLE16(pSeq+6); }
static int seqTicksPerFrame(const uint8_t *pSeq) { return seqLE16(pSeq+8); }
static int seqSoundID(const uint8_t *pSeq) { return seqLE16(pSeq+10); }
static int seqFlags(const uint8_t *pSeq) { return (int)seqLE32(pSeq+12); }

/* Frame nFrame decoded into the reference's SEQFRAME. The reference clears
 * tile2 of every frame when the minor version is 0 (seqSpawn). */
static SEQFRAME seqFrame(const uint8_t *pSeq, int nFrame)
{
    const uint8_t *p = pSeq+16+nFrame*8;
    uint32_t a = seqLE32(p), b = seqLE32(p+4);
    SEQFRAME frame;
    frame.tile = a&4095;
    frame.transparent = (a>>12)&1;
    frame.transparent2 = (a>>13)&1;
    frame.blockable = (a>>14)&1;
    frame.hittable = (a>>15)&1;
    frame.xrepeat = (a>>16)&255;
    frame.yrepeat = (a>>24)&255;
    frame.shade = (int8_t)(b&255);
    frame.pal = (b>>8)&31;
    frame.trigger = (b>>13)&1;
    frame.smoke = (b>>14)&1;
    frame.autoaim = (b>>15)&1;
    frame.pushable = (b>>16)&1;
    frame.playSound = (b>>17)&1;
    frame.invisible = (b>>18)&1;
    frame.xflip = (b>>19)&1;
    frame.yflip = (b>>20)&1;
    frame.tile2 = (seqVersion(pSeq)&0xff) == 0x00 ? 0 : (b>>21)&15;
    frame.reserved = (b>>25)&127;
    return frame;
}

const void *seqLookup(int id)
{
    return eng_res(ENG_RES_SEQ, id, NULL);
}

static const uint8_t *seqLock(int nSeq)
{
    const uint8_t *pSeq = eng_res(ENG_RES_SEQ, nSeq, NULL);
    if (!pSeq)
        ThrowError("Missing sequence #%d", nSeq);
    if (memcmp(pSeq, "SEQ\x1a", 4) != 0)
        ThrowError("Invalid sequence %d", nSeq);
    if ((seqVersion(pSeq) & 0xff00) != 0x300)
        ThrowError("Sequence %d is obsolete version", nSeq);
    return pSeq;
}

UNIT_CODE(gstart) void seqPrecacheId(int id)
{
    const uint8_t *pSeq = eng_res(ENG_RES_SEQ, id, NULL);
    if (!pSeq)
        return;
    if (memcmp(pSeq, "SEQ\x1a", 4) != 0)
        ThrowError("Invalid sequence");
    if ((seqVersion(pSeq) & 0xff00) != 0x300)
        ThrowError("Obsolete sequence version");
    for (int i = 0; i < seqFrames(pSeq); i++)
    {
        SEQFRAME frame = seqFrame(pSeq, i);
        tilePrecacheTile(seqGetTile(&frame), 1);
    }
}

/* The reference scales the repeats by XSPRITE::scale, which only the
 * modern extensions set: it is always 0 here, and the member is gone. */
static void UpdateSprite(int nXSprite, SEQFRAME *pFrame)
{
    dassert(nXSprite > 0 && nXSprite < kMaxXSprites);
    int nSprite = xsprite[nXSprite].reference;
    dassert(nSprite >= 0 && nSprite < kMaxSprites);
    spritetype *pSprite = &sprite[nSprite];
    dassert(pSprite->extra == nXSprite);

    if (pSprite->flags & kPhysGravity)
    {
        if (tilesiz[pSprite->picnum].y != tilesiz[seqGetTile(pFrame)].y || picanm[pSprite->picnum].yofs != picanm[seqGetTile(pFrame)].yofs
            || (pFrame->yrepeat && pFrame->yrepeat != pSprite->yrepeat))
            pSprite->flags |= kPhysFalling;
    }

    pSprite->picnum = seqGetTile(pFrame);

    if (pFrame->pal)
        pSprite->pal = seqGetPal(pFrame);

    pSprite->shade = pFrame->shade;

    if (pFrame->xrepeat)
    {
        pSprite->xrepeat = pFrame->xrepeat;
    }

    if (pFrame->yrepeat)
    {
        pSprite->yrepeat = pFrame->yrepeat;
    }

    if (pFrame->transparent)
        pSprite->cstat |= CSTAT_SPRITE_TRANSLUCENT;
    else
        pSprite->cstat &= ~CSTAT_SPRITE_TRANSLUCENT;

    if (pFrame->transparent2)
        pSprite->cstat |= CSTAT_SPRITE_TRANSLUCENT_INVERT;
    else
        pSprite->cstat &= ~CSTAT_SPRITE_TRANSLUCENT_INVERT;

    if (pFrame->blockable)
        pSprite->cstat |= CSTAT_SPRITE_BLOCK;
    else
        pSprite->cstat &= ~CSTAT_SPRITE_BLOCK;

    if (pFrame->hittable)
        pSprite->cstat |= CSTAT_SPRITE_BLOCK_HITSCAN;
    else
        pSprite->cstat &= ~CSTAT_SPRITE_BLOCK_HITSCAN;

    if (pFrame->invisible)
        pSprite->cstat |= CSTAT_SPRITE_INVISIBLE;
    else
        pSprite->cstat &= (unsigned short)~CSTAT_SPRITE_INVISIBLE;

    if (pFrame->pushable)
        pSprite->cstat |= CSTAT_SPRITE_RESERVED3;
    else
        pSprite->cstat &= ~CSTAT_SPRITE_RESERVED3;

    if (pFrame->smoke)
        pSprite->flags |= kHitagSmoke;
    else
        pSprite->flags &= ~kHitagSmoke;

    if (pFrame->autoaim)
        pSprite->flags |= kHitagAutoAim;
    else
        pSprite->flags &= ~kHitagAutoAim;

    if (pFrame->xflip)
        pSprite->flags |= kHitagFlipX;
    else
        pSprite->flags &= ~kHitagFlipX;

    if (pFrame->yflip)
        pSprite->flags |= kHitagFlipY;
    else
        pSprite->flags &= ~kHitagFlipY;

}

static void UpdateWall(int nXWall, SEQFRAME *pFrame)
{
    dassert(nXWall > 0 && nXWall < kMaxXWalls);
    int nWall = xwall[nXWall].reference;
    dassert(nWall >= 0 && nWall < kMaxWalls);
    walltype *pWall = &wall[nWall];
    dassert(pWall->extra == nXWall);

    pWall->picnum = seqGetTile(pFrame);

    if (pFrame->pal)
        pWall->pal = seqGetPal(pFrame);

    if (pFrame->transparent)
        pWall->cstat |= CSTAT_WALL_TRANSLUCENT;
    else
        pWall->cstat &= ~CSTAT_WALL_TRANSLUCENT;

    if (pFrame->transparent2)
        pWall->cstat |= CSTAT_WALL_TRANS_FLIP;
    else
        pWall->cstat &= ~CSTAT_WALL_TRANS_FLIP;

    if (pFrame->blockable)
        pWall->cstat |= CSTAT_WALL_BLOCK;
    else
        pWall->cstat &= ~CSTAT_WALL_BLOCK;

    if (pFrame->hittable)
        pWall->cstat |= CSTAT_WALL_BLOCK_HITSCAN;
    else
        pWall->cstat &= ~CSTAT_WALL_BLOCK_HITSCAN;
}

static void UpdateMasked(int nXWall, SEQFRAME *pFrame)
{
    dassert(nXWall > 0 && nXWall < kMaxXWalls);
    int nWall = xwall[nXWall].reference;
    dassert(nWall >= 0 && nWall < kMaxWalls);
    walltype *pWall = &wall[nWall];
    dassert(pWall->extra == nXWall);
    dassert(pWall->nextwall >= 0);
    walltype *pWallNext = &wall[pWall->nextwall];

    pWall->overpicnum = pWallNext->overpicnum = seqGetTile(pFrame);

    if (pFrame->pal)
        pWall->pal = pWallNext->pal = seqGetPal(pFrame);

    if (pFrame->transparent)
    {
        pWall->cstat |= CSTAT_WALL_TRANSLUCENT;
        pWallNext->cstat |= CSTAT_WALL_TRANSLUCENT;
    }
    else
    {
        pWall->cstat &= ~CSTAT_WALL_TRANSLUCENT;
        pWallNext->cstat &= ~CSTAT_WALL_TRANSLUCENT;
    }

    if (pFrame->transparent2)
    {
        pWall->cstat |= CSTAT_WALL_TRANS_FLIP;
        pWallNext->cstat |= CSTAT_WALL_TRANS_FLIP;
    }
    else
    {
        pWall->cstat &= ~CSTAT_WALL_TRANS_FLIP;
        pWallNext->cstat &= ~CSTAT_WALL_TRANS_FLIP;
    }

    if (pFrame->blockable)
    {
        pWall->cstat |= CSTAT_WALL_BLOCK;
        pWallNext->cstat |= CSTAT_WALL_BLOCK;
    }
    else
    {
        pWall->cstat &= ~CSTAT_WALL_BLOCK;
        pWallNext->cstat &= ~CSTAT_WALL_BLOCK;
    }

    if (pFrame->hittable)
    {
        pWall->cstat |= CSTAT_WALL_BLOCK_HITSCAN;
        pWallNext->cstat |= CSTAT_WALL_BLOCK_HITSCAN;
    }
    else
    {
        pWall->cstat &= ~CSTAT_WALL_BLOCK_HITSCAN;
        pWallNext->cstat &= ~CSTAT_WALL_BLOCK_HITSCAN;
    }
}

static void UpdateFloor(int nXSector, SEQFRAME *pFrame)
{
    dassert(nXSector > 0 && nXSector < kMaxXSectors);
    int nSector = xsector[nXSector].reference;
    dassert(nSector >= 0 && nSector < kMaxSectors);
    sectortype *pSector = &sector[nSector];
    dassert(pSector->extra == nXSector);

    pSector->floorpicnum = seqGetTile(pFrame);

    pSector->floorshade = pFrame->shade;

    if (pFrame->pal)
        pSector->floorpal = seqGetPal(pFrame);
}

static void UpdateCeiling(int nXSector, SEQFRAME *pFrame)
{
    dassert(nXSector > 0 && nXSector < kMaxXSectors);
    int nSector = xsector[nXSector].reference;
    dassert(nSector >= 0 && nSector < kMaxSectors);
    sectortype *pSector = &sector[nSector];
    dassert(pSector->extra == nXSector);

    pSector->ceilingpicnum = seqGetTile(pFrame);

    pSector->ceilingshade = pFrame->shade;

    if (pFrame->pal)
        pSector->ceilingpal = seqGetPal(pFrame);
}

/* The reference's SEQINST::Update. */
static void seqinstUpdate(SEQINST *pInst, ACTIVE *pActive)
{
    const uint8_t *pSequence = pInst->pSequence;
    dassert(pInst->frameIndex < seqFrames(pSequence));
    SEQFRAME frame = seqFrame(pSequence, pInst->frameIndex);
    SEQFRAME* pFrame = &frame;

    switch (pActive->type)
    {
    case 0:
        UpdateWall(pActive->xindex, pFrame);
        break;
    case 1:
        UpdateCeiling(pActive->xindex , pFrame);
        break;
    case 2:
        UpdateFloor(pActive->xindex, pFrame);
        break;
    case 3:
    {
        UpdateSprite(pActive->xindex, pFrame);
        spritetype* pSpr = &sprite[xsprite[pActive->xindex].reference];

        /* a player's prediction: the sound on the usercmd's first only */
        if (pFrame->playSound && (!gNetPredict || gNetPredictFirst))
            sfxPlay3DSound(pSpr, seqSoundID(pSequence), -1, 0);
        break;
    }
    case 4:
        UpdateMasked(pActive->xindex, pFrame);
        break;
    }
    if (pFrame->trigger && pInst->nCallbackID != -1 && !gNetPredict)
        clientCallback[pInst->nCallbackID](pActive->type, pActive->xindex);
}

SEQINST * GetInstance(int nType, int nXIndex)
{
    switch (nType)
    {
    case 0:
        if (nXIndex > 0 && nXIndex < kMaxXWalls) return &siWall[nXIndex];
        break;
    case 1:
        if (nXIndex > 0 && nXIndex < kMaxXSectors) return &siCeiling[nXIndex];
        break;
    case 2:
        if (nXIndex > 0 && nXIndex < kMaxXSectors) return &siFloor[nXIndex];
        break;
    case 3:
        if (nXIndex > 0 && nXIndex < kMaxXSprites) return &siSprite[nXIndex];
        break;
    case 4:
        if (nXIndex > 0 && nXIndex < kMaxXWalls) return &siMasked[nXIndex];
        break;
    }
    return NULL;
}

static void UnlockInstance(SEQINST *pInst)
{
    dassert(pInst != NULL);
    dassert(pInst->pSequence != NULL);
    pInst->pSequence = NULL;
    pInst->isPlaying = 0;
}

void seqSpawn(int nSeq, int nType, int nXIndex, int nCallbackID)
{
    SEQINST *pInst = GetInstance(nType, nXIndex);
    if (!pInst) return;

    const uint8_t *hSeq = eng_res(ENG_RES_SEQ, nSeq, NULL);
    if (!hSeq)
        ThrowError("Missing sequence #%d", nSeq);
    /* Port: a full table of playing sequences starts no new one (a map's
     * objects can ask for more; no stock run fills it). */
    if (!pInst->isPlaying && activeCount >= kMaxSequences)
    {
        consoleSysMsg("Sequence table full (%d): sequence %d not started", kMaxSequences, nSeq);
        return;
    }

    int i = activeCount;
    if (pInst->isPlaying)
    {
        if (hSeq == pInst->pSequence)
            return;
        UnlockInstance(pInst);
        for (i = 0; i < activeCount; i++)
        {
            if (activeList[i].type == nType && activeList[i].xindex == nXIndex)
                break;
        }
        dassert(i < activeCount);
    }
    const uint8_t *pSeq = seqLock(nSeq);
    pInst->isPlaying = 1;
    pInst->pSequence = pSeq;
    pInst->nSeq = nSeq;
    pInst->nCallbackID = nCallbackID;
    pInst->timeCount = seqTicksPerFrame(pSeq);
    pInst->frameIndex = 0;
    if (i == activeCount)
    {
        dassert(activeCount < kMaxSequences);
        activeList[activeCount].type = nType;
        activeList[activeCount].xindex = nXIndex;
        activeCount++;
    }
    seqinstUpdate(pInst, &activeList[i]);
}

void seqKill(int nType, int nXIndex)
{
    SEQINST *pInst = GetInstance(nType, nXIndex);
    if (!pInst || !pInst->isPlaying)
        return;
    int i;
    for (i = 0; i < activeCount; i++)
    {
        if (activeList[i].type == nType && activeList[i].xindex == nXIndex)
            break;
    }
    dassert(i < activeCount);
    activeCount--;
    activeList[i] = activeList[activeCount];
    pInst->isPlaying = 0;
    UnlockInstance(pInst);
}

void seqKillAll(void)
{
    for (int i = 0; i < kMaxXWalls; i++)
    {
        if (siWall[i].isPlaying)
            UnlockInstance(&siWall[i]);
        if (siMasked[i].isPlaying)
            UnlockInstance(&siMasked[i]);
    }
    for (int i = 0; i < kMaxXSectors; i++)
    {
        if (siCeiling[i].isPlaying)
            UnlockInstance(&siCeiling[i]);
        if (siFloor[i].isPlaying)
            UnlockInstance(&siFloor[i]);
    }
    for (int i = 0; i < kMaxXSprites; i++)
    {
        if (siSprite[i].isPlaying)
            UnlockInstance(&siSprite[i]);
    }
    activeCount = 0;
}

int seqGetStatus(int nType, int nXIndex)
{
    SEQINST *pInst = GetInstance(nType, nXIndex);
    if (pInst && pInst->isPlaying)
        return pInst->frameIndex;
    return -1;
}

int seqGetID(int nType, int nXIndex)
{
    SEQINST *pInst = GetInstance(nType, nXIndex);
    if (pInst)
        return pInst->nSeq;
    return -1;
}

/* seqProcess's step of active instance i; 1 when it ended and left the
 * list (its place now holds the list's last instance). */
static int seqStep(int i, int nTicks)
{
    SEQINST *pInst = GetInstance(activeList[i].type, activeList[i].xindex);
    const uint8_t *pSeq = pInst->pSequence;
    dassert(pInst->frameIndex < seqFrames(pSeq));
    pInst->timeCount -= nTicks;
    while (pInst->timeCount < 0)
    {
        pInst->timeCount += seqTicksPerFrame(pSeq);
        pInst->frameIndex++;
        if (pInst->frameIndex == seqFrames(pSeq))
        {
            if (seqFlags(pSeq) & 1)
                pInst->frameIndex = 0;
            else
            {
                UnlockInstance(pInst);
                /* a player's prediction ends the instance; the sprite's
                 * fate is the server's */
                if ((seqFlags(pSeq) & 2) && !gNetPredict)
                {
                    switch (activeList[i].type)
                    {
                    case 3:
                    {
                        int nXSprite = activeList[i].xindex;
                        int nSprite = xsprite[nXSprite].reference;
                        dassert(nSprite >= 0 && nSprite < kMaxSprites);
                        evKill(nSprite, 3);
                        if ((sprite[nSprite].flags & kHitagRespawn) && sprite[nSprite].inittype >= kDudeBase && sprite[nSprite].inittype < kDudeMax)
                            evPostCallback(nSprite, 3, gGameOptions.nMonsterRespawnTime, kCallbackRespawn);
                        else if (sprite[nSprite].statnum < kMaxStatus)
                            DeleteSprite(nSprite);
                        break;
                    }
                    case 4:
                    {
                        int nXWall = activeList[i].xindex;
                        int nWall = xwall[nXWall].reference;
                        dassert(nWall >= 0 && nWall < kMaxWalls);
                        wall[nWall].cstat &= ~(8 + 16 + 32);
                        if (wall[nWall].nextwall != -1)
                            wall[wall[nWall].nextwall].cstat &= ~(8 + 16 + 32);
                        break;
                    }
                    }
                }
                activeList[i] = activeList[--activeCount];
                return 1;
            }
        }
        seqinstUpdate(pInst, &activeList[i]);
    }
    return 0;
}

void seqProcess(int nTicks)
{
    for (int i = 0; i < activeCount; i++)
    {
        if (seqStep(i, nTicks))
            i--;
    }
}

void seqProcessOne(int nType, int nXIndex, int nTicks)
{
    for (int i = 0; i < activeCount; i++)
    {
        if (activeList[i].type == nType && activeList[i].xindex == nXIndex)
        {
            seqStep(i, nTicks);
            return;
        }
    }
}

void seqSetInstance(int nType, int nXIndex, int nSeq, int nFrame, int nTimeCount, int nCallbackID, bool bPlaying)
{
    SEQINST *pInst = GetInstance(nType, nXIndex);
    if (!pInst)
        return;
    int i;
    for (i = 0; i < activeCount; i++)
        if (activeList[i].type == nType && activeList[i].xindex == nXIndex)
            break;
    if (bPlaying && i == activeCount && activeCount >= kMaxSequences)
        return; /* port: as seqSpawn on a full table */
    const uint8_t *pSeq = bPlaying ? eng_res(ENG_RES_SEQ, nSeq, NULL) : NULL;
    pInst->nSeq = nSeq;
    pInst->nCallbackID = (short)nCallbackID;
    pInst->timeCount = (short)nTimeCount;
    pInst->frameIndex = (unsigned char)nFrame;
    if (!pSeq)
    {
        if (pInst->isPlaying)
            UnlockInstance(pInst);
        if (i < activeCount)
            activeList[i] = activeList[--activeCount];
        return;
    }
    pInst->pSequence = pSeq;
    pInst->isPlaying = 1;
    /* An online client's move record arrives word by word, so for a frame
     * or more the sequence (word 27) and its frame (word 3) can be of
     * different server ticks (NET.md 9): the frame stays in the sequence. */
    if (pInst->frameIndex >= seqFrames(pSeq))
        pInst->frameIndex = (unsigned char)(seqFrames(pSeq)-1);
    if (i == activeCount)
    {
        dassert(activeCount < kMaxSequences);
        activeList[activeCount].type = nType;
        activeList[activeCount].xindex = nXIndex;
        activeCount++;
    }
}

UNIT_CODE(gsave) void SeqLoadSave_Load(void)
{
    LoadSave_Read(siWall, kMaxXWalls*sizeof(siWall[0]));
    LoadSave_Read(siMasked, kMaxXWalls*sizeof(siMasked[0]));
    LoadSave_Read(siCeiling, kMaxXSectors*sizeof(siCeiling[0]));
    LoadSave_Read(siFloor, kMaxXSectors*sizeof(siFloor[0]));
    LoadSave_Read(siSprite, kMaxXSprites*sizeof(siSprite[0]));
    LoadSave_Read(activeList, kMaxSequences*sizeof(activeList[0]));
    LoadSave_Read(&activeCount, sizeof(activeCount));
    for (int i = 0; i < kMaxXWalls; i++)
    {
        siWall[i].pSequence = NULL;
        siMasked[i].pSequence = NULL;
    }
    for (int i = 0; i < kMaxXSectors; i++)
    {
        siCeiling[i].pSequence = NULL;
        siFloor[i].pSequence = NULL;
    }
    for (int i = 0; i < kMaxXSprites; i++)
    {
        siSprite[i].pSequence = NULL;
    }
    for (int i = 0; i < activeCount; i++)
    {
        SEQINST *pInst = GetInstance(activeList[i].type, activeList[i].xindex);
        if (pInst->isPlaying)
        {
            int nSeq = pInst->nSeq;
            const uint8_t *pSeq = seqLock(nSeq);

            // Edited SEQ and loading old savegame...
            if (pInst->frameIndex >= seqFrames(pSeq))
                pInst->frameIndex = seqFrames(pSeq) - 1;

            pInst->pSequence = pSeq;
        }
    }
}

/* The instances with their sequence pointers written as NULL (the load
 * sets them from nSeq): the stream does not depend on where the resources
 * are. 64 instances at a time through a 1 KB copy. */
static UNIT_CODE(gsave) void SeqWriteInstances(const SEQINST *pInst, int nCount)
{
    static SEQINST buffer[64];
    while (nCount > 0)
    {
        int n = nCount < 64 ? nCount : 64;
        memcpy(buffer, pInst, n*sizeof(SEQINST));
        for (int i = 0; i < n; i++)
            buffer[i].pSequence = NULL;
        LoadSave_Write(buffer, n*sizeof(SEQINST));
        pInst += n;
        nCount -= n;
    }
}

UNIT_CODE(gsave) void SeqLoadSave_Save(void)
{
    SeqWriteInstances(siWall, kMaxXWalls);
    SeqWriteInstances(siMasked, kMaxXWalls);
    SeqWriteInstances(siCeiling, kMaxXSectors);
    SeqWriteInstances(siFloor, kMaxXSectors);
    SeqWriteInstances(siSprite, kMaxXSprites);
    LoadSave_Write(activeList, kMaxSequences*sizeof(activeList[0]));
    LoadSave_Write(&activeCount, sizeof(activeCount));
}

/* port: the bytes SeqLoadSave_Save writes (game_save_tables' layout). */
uint32_t SeqLoadSave_Size(void)
{
    return (uint32_t)(sizeof(SEQINST)*(2*kMaxXWalls+2*kMaxXSectors+kMaxXSprites)
        + kMaxSequences*sizeof(activeList[0]) + sizeof(activeCount));
}
