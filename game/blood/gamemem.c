/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/db.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "actor.h"
#include "ai.h"
#include "db.h"
#include "droppack.h"
#include "eventq.h"
#include "gamemem.h"
#include "gameutil.h"
#include "player.h"
#include "sectorfx.h"
#include "seq.h"
#include "trig.h"
#include "triggers.h"
#include "weapon.h"

int gMaxXSprites, gMaxXWalls, gMaxXSectors;
int gRxBucketMax;
int gBaseWallCount;

/* The walls of the sectors that have an extension record, as runs of the
 * wall table in ascending order: run k is walls first..first+count-1 and
 * their rest positions start at baseWall[base]. */
typedef struct BASEWALLRUN { int first, count, base; } BASEWALLRUN;
static int gBaseWallRuns;

/* The sectors whose walls move: those the busy functions translate (path,
 * step-rotate, slide and rotate, marked or not), with an extension record. */
static UNIT_CODE(gstart) bool SectorTranslates(int nSector)
{
    return sector[nSector].extra > 0 && sector[nSector].type >= kSectorPath && sector[nSector].type <= kSectorRotate;
}

/* type, name, count. The reference's dimension is in the comment. */
#define BOOT_TABLES(X) \
 X(int, costable, 2048)                          /* costable[2048] */ \
 X(int, xvel, kSpritePoolCap)                    /* [kMaxSprites] */ \
 X(int, yvel, kSpritePoolCap) \
 X(int, zvel, kSpritePoolCap) \
 X(char, qsprite_filler, kSpritePoolCap) \
 X(POSTPONE, gPost, kSpritePoolCap) \
 X(POINT3D, baseSprite, kSpritePoolCap) \
 X(SPRITEHIT, gSpriteHit, kSpritePoolCap)        /* [kMaxXSprites] */ \
 X(int, cumulDamage, kSpritePoolCap) \
 X(int, gDudeSlope, kSpritePoolCap) \
 X(DUDEEXTRA, gDudeExtra, kSpritePoolCap) \
 X(unsigned short, nextXSprite, kSpritePoolCap) \
 X(SEQINST, siSprite, kSpritePoolCap) \
 X(ACTIVE, activeList, kMaxSequences)            /* activeList[1024] */ \
 X(QUEUEITEM, queueItems, kPQueueSize)           /* the event queue */ \
 X(unsigned short, queueSpriteCount, kSpritePoolCap) /* its events per sprite (eventq.c) */ \
 X(BUSY, gBusy, kMaxBusyCount)                   /* gBusy[128] */ \
 X(PLAYER, gPlayer, kMaxPlayers)                 /* gPlayer[kMaxPlayers] */ \
 X(PLAYER, gPlayerTemp, kMaxPlayers)             /* gPlayerTemp[kMaxPlayers] */ \
 X(DROPPACKS, gDropPacks, 1)                     /* the drop packs (droppack.h) */ \
 X(QAV, weaponQAVTable, kQAVEnd)                 /* weaponQAVTable[kQAVEnd] */ \
 X(unsigned short, gStatCount, kMaxStatus + 1)   /* gStatCount[kMaxStatus + 1] */ \
 X(unsigned short, bucketHead, 1024 + 1)         /* bucketHead[1024+1] */

#define MAP_TABLES(X) \
 X(XSPRITE, xsprite, gMaxXSprites)               /* [kMaxXSprites] */ \
 X(XSECTOR, xsector, gMaxXSectors)               /* [kMaxXSectors] */ \
 X(XWALL, xwall, gMaxXWalls)                     /* [kMaxXWalls] */ \
 X(unsigned short, nextXSector, gMaxXSectors) \
 X(unsigned short, nextXWall, gMaxXWalls) \
 X(SEQINST, siWall, gMaxXWalls) \
 X(SEQINST, siMasked, gMaxXWalls) \
 X(SEQINST, siCeiling, gMaxXSectors) \
 X(SEQINST, siFloor, gMaxXSectors) \
 X(char, qsector_filler, numsectors)             /* [kMaxSectors] */ \
 X(POINT2D, baseWall, gBaseWallCount)            /* [kMaxWalls] */ \
 X(BASEWALLRUN, baseWallRun, gBaseWallRuns) \
 X(int, baseFloor, gMaxXSectors)                 /* [kMaxSectors] */ \
 X(int, baseCeil, gMaxXSectors)                  /* [kMaxSectors] */ \
 X(int, velFloor, numsectors) \
 X(int, velCeil, numsectors) \
 X(short, gUpperLink, numsectors) \
 X(short, gLowerLink, numsectors) \
 X(int, basePath, gMaxXSectors)                  /* [kMaxSectors] */ \
 X(short, gAffectedSectors, numsectors + 1) \
 X(short, gAffectedXWalls, gMaxXWalls) \
 X(short, shadeList, gMaxXSectors) \
 X(short, panList, gMaxXSectors) \
 X(short, gMotionSectors, gMaxXSectors)          /* port: ProcessMotion's sectors (triggers.c) */ \
 X(char, gotsectorROR, bitmap_size(numsectors)) \
 X(short, wallPanList, gMaxXWalls) \
 X(short, wallPanListSect, gMaxXWalls) \
 X(short, wallPanListNextSect, gMaxXWalls) \
 X(RXBUCKET, rxBucket, gRxBucketMax)             /* rxBucket[kChannelMax+1] */

#define X(type, name, count) type *name;
BOOT_TABLES(X)
MAP_TABLES(X)
#undef X

typedef struct MEMROW { const char *pzName; uint16_t nElement; uint32_t nCount; } MEMROW;
#define X(type, name, count) + 1
enum { kBootTables = 0 BOOT_TABLES(X), kMapTables = 0 MAP_TABLES(X) };
#undef X
static MEMROW bootRows[kBootTables], mapRows[kMapTables];

UNIT_CODE(ginit) void gameMemBoot(void)
{
    int nRow = 0;
#define X(type, name, count) \
    name = eng_game_state_alloc(sizeof(type)*(count)); \
    memset(name, 0, sizeof(type)*(count)); \
    bootRows[nRow].pzName = #name; bootRows[nRow].nElement = sizeof(type); bootRows[nRow++].nCount = (count);
    BOOT_TABLES(X)
#undef X
}

void gameMemNewGame(void)
{
#define X(type, name, count) \
    if ((void *)name != (void *)costable && (void *)name != (void *)weaponQAVTable) \
        memset(name, 0, sizeof(type)*(count));
    BOOT_TABLES(X)
#undef X
}

/* Online client (thin mode, D26): only the per-boot tables the view, the
 * HUD, the weapon layer and the player's prediction read (blood-net.md 5,
 * G11); every other table's pointer is NULL, so a thin client that reached
 * simulation state would stop at once. */
#define THIN_TABLES(X) \
 X(int, costable, 2048) \
 X(int, xvel, kSpritePoolCap) \
 X(int, yvel, kSpritePoolCap) \
 X(int, zvel, kSpritePoolCap) \
 X(char, qsprite_filler, kSpritePoolCap) \
 X(SPRITEHIT, gSpriteHit, kSpritePoolCap) \
 X(unsigned short, nextXSprite, kSpritePoolCap) \
 X(SEQINST, siSprite, kSpritePoolCap) \
 X(ACTIVE, activeList, kMaxSequences) \
 X(PLAYER, gPlayer, kMaxPlayers) \
 X(QAV, weaponQAVTable, kQAVEnd)

UNIT_CODE(ginit) void gameMemThinBoot(void)
{
    int nRow = 0;
#define X(type, name, count) name = NULL;
    BOOT_TABLES(X)
#undef X
    memset(bootRows, 0, sizeof(bootRows));
#define X(type, name, count) \
    name = eng_game_state_alloc(sizeof(type)*(count)); \
    memset(name, 0, sizeof(type)*(count)); \
    bootRows[nRow].pzName = #name; bootRows[nRow].nElement = sizeof(type); bootRows[nRow++].nCount = (count);
    THIN_TABLES(X)
#undef X
}

UNIT_CODE(gstart) void gameMemMapStart(const game_map_t *pMap)
{
    if (build_spritepool > kSpritePoolCap)
        ThrowError("Sprite pool %d exceeds the game tables (%d)", (int)build_spritepool, kSpritePoolCap);
    gMaxXSprites = ClipHigh(pMap->xsprite_count+pMap->xsprite_growth+1, build_spritepool);
    gMaxXSectors = pMap->xsector_count+1;
    gMaxXWalls = pMap->xwall_count+1;
    gRxBucketMax = pMap->xsector_count+pMap->xwall_count+pMap->xsprite_count+1;
    gBaseWallRuns = 0;
    gBaseWallCount = 0;
    for (int i = 0; i < numsectors; i++)
    {
        if (SectorTranslates(i))
        {
            gBaseWallRuns++;
            gBaseWallCount += sector[i].wallnum;
        }
    }
    int nRow = 0;
#define X(type, name, count) \
    name = eng_map_alloc(sizeof(type)*(count)); \
    memset(name, 0, sizeof(type)*(count)); \
    mapRows[nRow].pzName = #name; mapRows[nRow].nElement = sizeof(type); mapRows[nRow++].nCount = (count);
    MAP_TABLES(X)
#undef X
    /* Runs in ascending wall order (insertion sort: sectors usually are). */
    int nRuns = 0, nBase = 0;
    for (int i = 0; i < numsectors; i++)
    {
        if (!SectorTranslates(i))
            continue;
        BASEWALLRUN run = { sector[i].wallptr, sector[i].wallnum, nBase };
        nBase += sector[i].wallnum;
        int j = nRuns++;
        for (; j > 0 && baseWallRun[j-1].first > run.first; j--)
            baseWallRun[j] = baseWallRun[j-1];
        baseWallRun[j] = run;
    }
}

static POINT2D *baseWallFind(int nWall)
{
    int lo = 0, hi = gBaseWallRuns-1;
    while (lo <= hi)
    {
        int mid = (lo+hi)>>1;
        const BASEWALLRUN *pRun = &baseWallRun[mid];
        if (nWall < pRun->first)
            hi = mid-1;
        else if (nWall >= pRun->first+pRun->count)
            lo = mid+1;
        else
            return &baseWall[pRun->base+nWall-pRun->first];
    }
    return NULL;
}

UNIT_CODE(gstart) bool baseWallIndexed(int nWall)
{
    return baseWallFind(nWall) != NULL;
}

#if defined(B64_HOST) || B64_TEST
#define OUTSIDE(...) ThrowError(__VA_ARGS__)
#else
#define OUTSIDE(...) ((void)0)
#endif
static POINT2D scratchWall;
static int scratchHeight;

POINT2D *baseWallAt(int nWall)
{
    POINT2D *p = baseWallFind(nWall);
    if (p)
        return p;
    OUTSIDE("Rest position of wall %d, which is not in a moving sector", nWall);
    return &scratchWall;
}

static int XSectorOf(int nSector, const char *pzTable)
{
    UNREFERENCED_PARAMETER(pzTable);
    int nXSector = nSector >= 0 && nSector < numsectors ? sector[nSector].extra : -1;
    if (nXSector > 0 && nXSector < kMaxXSectors)
        return nXSector;
    OUTSIDE("%s of sector %d, which has no extension record", pzTable, nSector);
    return -1;
}

int *baseFloorAt(int nSector)
{
    int nXSector = XSectorOf(nSector, "baseFloor");
    return nXSector > 0 ? &baseFloor[nXSector] : &scratchHeight;
}

int *baseCeilAt(int nSector)
{
    int nXSector = XSectorOf(nSector, "baseCeil");
    return nXSector > 0 ? &baseCeil[nXSector] : &scratchHeight;
}

int *basePathAt(int nSector)
{
    int nXSector = XSectorOf(nSector, "basePath");
    return nXSector > 0 ? &basePath[nXSector] : &scratchHeight;
}

static uint32_t RowBytes(const MEMROW *pRows, int nRows, bool bLog, const char *pzPool)
{
    uint32_t nTotal = 0;
    for (int i = 0; i < nRows; i++)
    {
        uint32_t nBytes = (pRows[i].nElement*pRows[i].nCount+15)&~15u;
        nTotal += nBytes;
        if (bLog)
            eng_log("gamemem %s %s element=%d count=%d bytes=%d", pzPool, pRows[i].pzName, (int)pRows[i].nElement, (int)pRows[i].nCount, (int)nBytes);
    }
    return nTotal;
}

uint32_t gameMemBootBytes(void) { return RowBytes(bootRows, kBootTables, false, ""); }
uint32_t gameMemMapBytes(void) { return RowBytes(mapRows, kMapTables, false, ""); }

void gameMemReport(void)
{
    uint32_t nBoot = RowBytes(bootRows, kBootTables, true, "state");
    uint32_t nMap = RowBytes(mapRows, kMapTables, true, "map");
    eng_log("gamemem total state=%d map=%d", (int)nBoot, (int)nMap);
}
