/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/loadsave.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "sectorfx.h"
#include "ai.h"
#include "blood.h"
#include "config.h"
#include "db.h"
#include "droppack.h"
#include "gameutil.h"
#include "globals.h"
#include "levels.h"
#include "loadsave.h"
#include "player.h"

/* One stream, two uses: write the state through a sink (game_save_sink;
 * game_save is the sink into a buffer) or read it back from a buffer
 * (game_load). The world tables and the two engine generators are the
 * engine's to save. The format is the tables as they are in memory: a save
 * is for the build that wrote it (the hash, statehash.c, is portable).
 *
 * Layout. Every table is written whole, so the offset of every part but the
 * last depends only on the map's counts (numsectors, numwalls, the pool
 * size build_spritepool, the extension tables' sizes kMaxXSprites,
 * kMaxXWalls, kMaxXSectors, gBaseWallCount and gRxBucketMax, all fixed at
 * map start): a save at map start and a save later in the level differ in
 * contents, not in places. In order, with their sizes:
 *   MyLoadSave: gGameOptions (80); sector (40 x numsectors); wall (32 x
 *     numwalls); sprite (44 x pool); Numsprites, randomseed, wrand (4 each);
 *     headspritesect (2 x (numsectors+1)); headspritestat (2 x 1025);
 *     prev/nextspritesect, prev/nextspritestat (2 x pool each);
 *     qsector_filler (numsectors); qsprite_filler (pool); gVisibility,
 *     gFrameClock, gFrameTicks, gFrame, gLevelTime (4 each); gPaused (1);
 *     gbAdultContent (4); baseWall (8 x gBaseWallCount); baseSprite (12 x
 *     pool); baseFloor, baseCeil (4 x kMaxXSectors each); velFloor, velCeil
 *     (4 x numsectors each); gHitInfo; three bytes; gStatCount (2 x 1025);
 *     nextXSprite, nextXWall, nextXSector (2 x each table); xsprite (56 x
 *     kMaxXSprites), xwall (20 x kMaxXWalls), xsector (60 x kMaxXSectors):
 *     whole, by slot (the reference writes the records of the live owners
 *     only); xvel, yvel, zvel (4 x pool each); gMapRev, gSongId, gSkyCount.
 *   Seq: siWall, siMasked (16 x kMaxXWalls each), siCeiling, siFloor
 *     (16 x kMaxXSectors each), siSprite (16 x kMaxXSprites), their
 *     sequence pointers as NULL; activeList (4 x 1024), activeCount.
 *   Actor: gSpriteHit (kMaxXSprites), gAffectedSectors (numsectors+1),
 *     gAffectedXWalls (kMaxXWalls), gPostCount, gPost (pool).
 *   AI: cumulDamage, gDudeSlope, gDudeExtra (kMaxXSprites each).
 *   EndGame: the secret and kill counters (5 x 4).
 *   EventQ: rxBucket (gRxBucketMax), bucketHead (1025).
 *   Levels: gNextLevel, gGameOptions. Player: gPlayerScores, gNetPlayers,
 *     gProfile, gPlayer (8 x 1688, the three pointers as NULL). Triggers:
 *     gBusyCount, gBusy (16 x 128), basePath (4 x kMaxXSectors). Warp:
 *     gStartZone (8 x 16), gUpperLink, gLowerLink (2 x numsectors each).
 *     Weapon: nothing. Drop packs (droppack.h), in a match only (single
 *     player streams are as before the option): the option (4), and while
 *     it is on the packs (kDropPackMax records).
 *   The tail, from gSaveTailOffset: the event queue, its count (4) and per
 *     event its time (4) and record (EVENT, 8) in leaving order. The
 *     reference writes the events before the bucket tables; here they are
 *     last, the only part whose length depends on the state.
 * No pointer is in the stream, so equal states give equal bytes whatever
 * the resources' and tables' addresses. E1M1 with a pool of 2048: the tail
 * at offset 372,857. game_load reads the same order.
 *
 * game_save_tables names six of these tables, whose free records a save
 * need not keep (build-world.md "Free slots and saved games"), in stream
 * order: sprite (keep sectnum and statnum), xsprite, xvel, yvel, zvel,
 * gSpriteHit. Each is one array of whole records by slot. A sprite slot is
 * free when its statnum is MAXSTATUS (xvel, yvel and zvel too); an
 * extension record (and its hit record) when it is on the free list
 * (dbXSpriteFreeMap). SaveTablesLayout computes the six offsets from the
 * map's counts; every save checks them against the stream (SaveMark). */
enum { kStreamWrite, kStreamRead };
static int nStreamMode;
static const uint8_t *pStream;
static uint32_t nStreamPos, nStreamSize;
static void (*pStreamSink)(const uint8_t *, uint32_t, void *);
static void *pStreamSinkCtx;
uint32_t gSaveTailOffset;

enum { kSaveSprite, kSaveXSprite, kSaveXvel, kSaveYvel, kSaveZvel, kSaveHit, kSaveTables };
static uint32_t saveLayout[kSaveTables];
uint32_t SeqLoadSave_Size(void);

static void SaveTablesLayout(uint32_t *pOffset)
{
    uint32_t n = sizeof(gGameOptions)+sizeof(sector[0])*numsectors+sizeof(wall[0])*numwalls;
    pOffset[kSaveSprite] = n;
    n += sizeof(sprite[0])*build_spritepool+sizeof(Numsprites)+sizeof(randomseed)+sizeof(build_wrandstate)
        + sizeof(headspritesect[0])*(numsectors+1)+sizeof(headspritestat[0])*(MAXSTATUS+1)
        + (sizeof(prevspritesect[0])+sizeof(nextspritesect[0])+sizeof(prevspritestat[0])+sizeof(nextspritestat[0]))*build_spritepool;
    n += sizeof(qsector_filler[0])*numsectors+sizeof(qsprite_filler[0])*kMaxSprites
        + sizeof(gVisibility)+sizeof(gFrameClock)+sizeof(gFrameTicks)+sizeof(gFrame)+sizeof(gLevelTime)+sizeof(gPaused)
        + sizeof(gbAdultContent)+sizeof(baseWall[0])*gBaseWallCount+sizeof(baseSprite[0])*kMaxSprites
        + (sizeof(baseFloor[0])+sizeof(baseCeil[0]))*kMaxXSectors+(sizeof(velFloor[0])+sizeof(velCeil[0]))*numsectors
        + sizeof(gHitInfo)+sizeof(byte_1A76C6)+sizeof(byte_1A76C8)+sizeof(byte_1A76C7)+sizeof(gStatCount[0])*(kMaxStatus+1)
        + sizeof(nextXSprite[0])*kMaxXSprites+sizeof(nextXWall[0])*kMaxXWalls+sizeof(nextXSector[0])*kMaxXSectors;
    pOffset[kSaveXSprite] = n;
    n += sizeof(XSPRITE)*kMaxXSprites+sizeof(XWALL)*kMaxXWalls+sizeof(XSECTOR)*kMaxXSectors;
    pOffset[kSaveXvel] = n;
    n += sizeof(xvel[0])*kMaxSprites;
    pOffset[kSaveYvel] = n;
    n += sizeof(yvel[0])*kMaxSprites;
    pOffset[kSaveZvel] = n;
    n += sizeof(zvel[0])*kMaxSprites+sizeof(gMapRev)+sizeof(gSongId)+sizeof(gSkyCount)+SeqLoadSave_Size();
    pOffset[kSaveHit] = n;
}

int32_t game_save_tables(game_save_table_t *out, int32_t max)
{
    uint32_t offset[kSaveTables];
    SaveTablesLayout(offset);
    dbXSpriteFreeMap();
    int32_t n = 0;
    for (; n < kSaveTables && n < max; n++)
    {
        game_save_table_t *t = &out[n];
        memset(t, 0, sizeof(*t));
        t->offset = offset[n];
        switch (n)
        {
        case kSaveSprite:
            t->record_bytes = sizeof(sprite[0]);
            t->count = build_spritepool;
            t->nkeep = 2;
            t->keep[0].off = offsetof(spritetype, sectnum);
            t->keep[0].len = sizeof(sprite[0].sectnum);
            t->keep[1].off = offsetof(spritetype, statnum);
            t->keep[1].len = sizeof(sprite[0].statnum);
            break;
        case kSaveXSprite:
            t->record_bytes = sizeof(XSPRITE);
            t->count = kMaxXSprites;
            break;
        case kSaveHit:
            t->record_bytes = sizeof(SPRITEHIT);
            t->count = kMaxXSprites;
            break;
        default: /* xvel, yvel, zvel */
            t->record_bytes = sizeof(xvel[0]);
            t->count = build_spritepool;
            break;
        }
    }
    return n;
}

int32_t game_save_free(int32_t table, int32_t record)
{
    switch (table)
    {
    case kSaveSprite: case kSaveXvel: case kSaveYvel: case kSaveZvel:
        return record >= 0 && record < build_spritepool && sprite[record].statnum == MAXSTATUS;
    case kSaveXSprite: case kSaveHit:
        return record > 0 && record < kMaxXSprites && dbXSpriteIsFree(record);
    }
    return 0;
}

/* The stream reached table nTable: it must be where SaveTablesLayout says. */
static UNIT_CODE(gsave) void SaveMark(int nTable)
{
    if (nStreamPos != saveLayout[nTable])
        ThrowError("Save table %d at offset %u, layout %u", nTable, (unsigned)nStreamPos, (unsigned)saveLayout[nTable]);
}

UNIT_CODE(gsave) void LoadSave_Read(void *pData, int nSize)
{
    dassert(nStreamMode == kStreamRead);
    if (nStreamPos+nSize > nStreamSize)
        ThrowError("Saved game is truncated");
    memcpy(pData, pStream+nStreamPos, nSize);
    nStreamPos += nSize;
}

UNIT_CODE(gsave) void LoadSave_Write(void const *pData, int nSize)
{
    dassert(nStreamMode == kStreamWrite);
    if (nSize > 0)
        pStreamSink((const uint8_t *)pData, (uint32_t)nSize, pStreamSinkCtx);
    nStreamPos += nSize;
}

/* The fields of a bit-field word moved between the allocation from bit 0 up
 * and the one from bit 31 down (GCC's on big-endian targets); bits no field
 * holds come out 0. */
static UNIT_CODE(gsave) uint32_t BitsMove(uint32_t nWord, const uint8_t *pWidth, bool bFromTop, bool bToTop)
{
    uint32_t nOut = 0;
    int nBit = 0;
    for (; *pWidth; nBit += *pWidth++)
    {
        int nWidth = *pWidth;
        uint32_t nMask = nWidth == 32 ? ~0u : (1u<<nWidth)-1;
        uint32_t nField = (bFromTop ? nWord >> (32-nBit-nWidth) : nWord >> nBit) & nMask;
        nOut |= bToTop ? nField << (32-nBit-nWidth) : nField << nBit;
    }
    return nOut;
}

static const bool kBitsFromTop = __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__;

static UNIT_CODE(gsave) void BitsConvert(void *pRecord, int nOffset, const uint8_t *const *ppWords, int nWords, bool bOut)
{
    uint8_t *p = (uint8_t *)pRecord+nOffset;
    for (int i = 0; i < nWords; i++, p += 4)
    {
        uint32_t nWord;
        memcpy(&nWord, p, 4);
        nWord = bOut ? BitsMove(nWord, ppWords[i], kBitsFromTop, false) : BitsMove(nWord, ppWords[i], false, kBitsFromTop);
        memcpy(p, &nWord, 4);
    }
}

UNIT_CODE(gsave) void LoadSave_BitsOut(void *pRecord, int nOffset, const uint8_t *const *ppWords, int nWords)
{
    BitsConvert(pRecord, nOffset, ppWords, nWords, true);
}

UNIT_CODE(gsave) void LoadSave_BitsIn(void *pRecord, int nOffset, const uint8_t *const *ppWords, int nWords)
{
    BitsConvert(pRecord, nOffset, ppWords, nWords, false);
}

/* The bit-field words of the extension records (db.h), widths in
 * declaration order. */
static const uint8_t kXSprite0[] = { 20, 12, 0 };
static const uint8_t kXSprite1[] = { 17, 12, 3, 0 };
static const uint8_t kXSprite2[] = { 11, 10, 10, 1, 0 };
static const uint8_t kXSprite3[] = { 8, 8, 8, 5, 2, 1, 0 };
static const uint8_t kXSprite4[] = { 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0 };
static const uint8_t *const kXSpriteBits[] = { kXSprite0, kXSprite1, kXSprite2, kXSprite3, kXSprite4 };
enum { kXSpriteBitsAt = offsetof(XSPRITE, stateTimer)+2 };
static const uint8_t kXWall0[] = { 17, 15, 0 };
static const uint8_t kXWall1[] = { 16, 12, 3, 1, 0 };
static const uint8_t kXWall2[] = { 12, 10, 10, 0 };
static const uint8_t kXWall3[] = { 8, 8, 8, 8, 0 };
static const uint8_t kXWall4[] = { 8, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0 };
static const uint8_t *const kXWallBits[] = { kXWall0, kXWall1, kXWall2, kXWall3, kXWall4 };
static const uint8_t kXSector0[] = { 17, 14, 1, 0 };
static const uint8_t kXSector1[] = { 16, 16, 0 };
static const uint8_t kXSector2[] = { 16, 12, 4, 0 };
static const uint8_t kXSector3[] = { 12, 12, 8, 0 };
static const uint8_t kXSector4[] = { 12, 12, 8, 0 };
static const uint8_t kXSector5[] = { 11, 11, 10, 0 };
static const uint8_t kXSector6[] = { 11, 10, 10, 1, 0 };
static const uint8_t kXSector7[] = { 8, 8, 8, 8, 0 };
static const uint8_t kXSector8[] = { 8, 8, 8, 8, 0 };
static const uint8_t kXSector9[] = { 5, 4, 4, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0 };
static const uint8_t kXSector10[] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0 };
static const uint8_t *const kXSectorBits[] = { kXSector0, kXSector1, kXSector2, kXSector3, kXSector4, kXSector5, kXSector6, kXSector7, kXSector8, kXSector9, kXSector10 };
enum { kXSectorBitsAt = offsetof(XSECTOR, onFloorZ)+4 };
typedef char XRecordBitsCover[sizeof(XSPRITE) == kXSpriteBitsAt+5*4 && sizeof(XWALL) == 5*4 && sizeof(XSECTOR) == kXSectorBitsAt+11*4 ? 1 : -1];

/* The module pairs, in the reference's registration order (LoadSaveSetup);
 * the reference's message, mirror and view objects are not simulation. */
void SeqLoadSave_Load(void); void SeqLoadSave_Save(void);
void ActorLoadSave_Load(void); void ActorLoadSave_Save(void);
void AILoadSave_Load(void); void AILoadSave_Save(void);
void EndGameLoadSave_Load(void); void EndGameLoadSave_Save(void);
void EventQLoadSave_Load(void); void EventQLoadSave_Save(void);
void EventQLoadSave_LoadQueue(void); void EventQLoadSave_SaveQueue(void);
void LevelsLoadSave_Load(void); void LevelsLoadSave_Save(void);
void PlayerLoadSave_Load(void); void PlayerLoadSave_Save(void);
void TriggersLoadSave_Load(void); void TriggersLoadSave_Save(void);
void WarpLoadSave_Load(void); void WarpLoadSave_Save(void);
void WeaponLoadSave_Load(void); void WeaponLoadSave_Save(void);

/* The reference's MyLoadSave. */
/* The world tables, their sprite lists and the engine's two generators,
 * as the reference's MyLoadSave writes them (loadsave.cpp 473-498: sector,
 * wall, sprite, randomseed, the head/prev/next lists); the map loaded
 * before game_load is the saved map, so the table sizes are the loaded
 * map's. Also wrand's state, which the reference keeps in its own file. */
static UNIT_CODE(gsave) void WorldIO(bool bWrite, void *p, int n)
{
    if (bWrite)
        LoadSave_Write(p, n);
    else
        LoadSave_Read(p, n);
}

static UNIT_CODE(gsave) void WorldLoadSave(bool bWrite)
{
#define io(p, n) WorldIO(bWrite, (p), (int)(n))
    io(sector, sizeof(sector[0])*numsectors);
    io(wall, sizeof(wall[0])*numwalls);
    if (bWrite)
        SaveMark(kSaveSprite);
    io(sprite, sizeof(sprite[0])*build_spritepool);
    io(&Numsprites, sizeof(Numsprites));
    io(&randomseed, sizeof(randomseed));
    io(&build_wrandstate, sizeof(build_wrandstate));
    io(headspritesect, sizeof(headspritesect[0])*(numsectors+1));
    io(headspritestat, sizeof(headspritestat[0])*(MAXSTATUS+1));
    io(prevspritesect, sizeof(prevspritesect[0])*build_spritepool);
    io(nextspritesect, sizeof(nextspritesect[0])*build_spritepool);
    io(prevspritestat, sizeof(prevspritestat[0])*build_spritepool);
    io(nextspritestat, sizeof(nextspritestat[0])*build_spritepool);
#undef io
    /* The sector and wall tables were read back: announce it
     * (build_walls_moved, b64/build.h); likewise the sprite lists and the
     * sprites' sectnum and statnum (build_sprites_restored). */
    if (!bWrite)
    {
        build_walls_moved();
        build_sprites_restored();
    }
}

/* port: the extension records go into the stream with their bit-field
 * words in the stream's layout (LoadSave_BitsOut), and a sprite record's
 * AI state as its number plus one (0 for none, aistates.h) in place of the
 * pointer, which differs between targets and builds. */
typedef char AIStateSlotIs4Bytes[sizeof(AISTATE *) == 4 ? 1 : -1];

static UNIT_CODE(gsave) void XSpriteWrite(void)
{
    for (int i = 0; i < kMaxXSprites; i++)
    {
        XSPRITE record = xsprite[i];
        int32_t nNumber = aiStateNumber(record.aiState)+1;
        memcpy(&record.aiState, &nNumber, sizeof(nNumber));
        LoadSave_BitsOut(&record, kXSpriteBitsAt, kXSpriteBits, 5);
        LoadSave_Write(&record, sizeof(record));
    }
}

static UNIT_CODE(gsave) void XSpriteRead(void)
{
    LoadSave_Read(xsprite, sizeof(xsprite[0])*kMaxXSprites);
    for (int i = 0; i < kMaxXSprites; i++)
    {
        int32_t nNumber;
        LoadSave_BitsIn(&xsprite[i], kXSpriteBitsAt, kXSpriteBits, 5);
        memcpy(&nNumber, &xsprite[i].aiState, sizeof(nNumber));
        xsprite[i].aiState = aiStateOfNumber(nNumber-1);
        if (nNumber != 0 && !xsprite[i].aiState)
            ThrowError("Saved game has an unknown AI state");
    }
}

static UNIT_CODE(gsave) void XWallWrite(void)
{
    for (int i = 0; i < kMaxXWalls; i++)
    {
        XWALL record = xwall[i];
        LoadSave_BitsOut(&record, 0, kXWallBits, 5);
        LoadSave_Write(&record, sizeof(record));
    }
}

static UNIT_CODE(gsave) void XWallRead(void)
{
    LoadSave_Read(xwall, sizeof(xwall[0])*kMaxXWalls);
    for (int i = 0; i < kMaxXWalls; i++)
        LoadSave_BitsIn(&xwall[i], 0, kXWallBits, 5);
}

static UNIT_CODE(gsave) void XSectorWrite(void)
{
    for (int i = 0; i < kMaxXSectors; i++)
    {
        XSECTOR record = xsector[i];
        LoadSave_BitsOut(&record, kXSectorBitsAt, kXSectorBits, 11);
        LoadSave_Write(&record, sizeof(record));
    }
}

static UNIT_CODE(gsave) void XSectorRead(void)
{
    LoadSave_Read(xsector, sizeof(xsector[0])*kMaxXSectors);
    for (int i = 0; i < kMaxXSectors; i++)
        LoadSave_BitsIn(&xsector[i], kXSectorBitsAt, kXSectorBits, 11);
}

static UNIT_CODE(gsave) void MyLoadSave_Load(void)
{
    LoadSave_Read(&gGameOptions, sizeof(gGameOptions));
    WorldLoadSave(false);
    LoadSave_Read(qsector_filler, sizeof(qsector_filler[0])*numsectors);
    LoadSave_Read(qsprite_filler, sizeof(qsprite_filler[0])*kMaxSprites);
    LoadSave_Read(&gVisibility, sizeof(gVisibility));
    LoadSave_Read(&gFrameClock, sizeof(gFrameClock));
    LoadSave_Read(&gFrameTicks, sizeof(gFrameTicks));
    LoadSave_Read(&gFrame, sizeof(gFrame));
    LoadSave_Read(&gLevelTime, sizeof(gLevelTime));
    LoadSave_Read(&gPaused, sizeof(gPaused));
    LoadSave_Read(&gbAdultContent, sizeof(gbAdultContent));
    LoadSave_Read(baseWall, sizeof(baseWall[0])*gBaseWallCount);
    LoadSave_Read(baseSprite, sizeof(baseSprite[0])*kMaxSprites);
    LoadSave_Read(baseFloor, sizeof(baseFloor[0])*kMaxXSectors);
    LoadSave_Read(baseCeil, sizeof(baseCeil[0])*kMaxXSectors);
    LoadSave_Read(velFloor, sizeof(velFloor[0])*numsectors);
    LoadSave_Read(velCeil, sizeof(velCeil[0])*numsectors);
    LoadSave_Read(&gHitInfo, sizeof(gHitInfo));
    LoadSave_Read(&byte_1A76C6, sizeof(byte_1A76C6));
    LoadSave_Read(&byte_1A76C8, sizeof(byte_1A76C8));
    LoadSave_Read(&byte_1A76C7, sizeof(byte_1A76C7));
    LoadSave_Read(gStatCount, (kMaxStatus + 1)*sizeof(gStatCount[0]));
    LoadSave_Read(nextXSprite, sizeof(nextXSprite[0])*kMaxXSprites);
    LoadSave_Read(nextXWall, sizeof(nextXWall[0])*kMaxXWalls);
    LoadSave_Read(nextXSector, sizeof(nextXSector[0])*kMaxXSectors);
    XSpriteRead();
    dbCountXSprites();
    XWallRead();
    XSectorRead();
    LoadSave_Read(xvel, kMaxSprites*sizeof(xvel[0]));
    LoadSave_Read(yvel, kMaxSprites*sizeof(yvel[0]));
    LoadSave_Read(zvel, kMaxSprites*sizeof(zvel[0]));
    LoadSave_Read(&gMapRev, sizeof(gMapRev));
    LoadSave_Read(&gSongId, sizeof(gSongId));
    LoadSave_Read(&gSkyCount, sizeof(gSkyCount));
}

static UNIT_CODE(gsave) void MyLoadSave_Save(void)
{
    LoadSave_Write(&gGameOptions, sizeof(gGameOptions));
    WorldLoadSave(true);
    LoadSave_Write(qsector_filler, sizeof(qsector_filler[0])*numsectors);
    LoadSave_Write(qsprite_filler, sizeof(qsprite_filler[0])*kMaxSprites);
    LoadSave_Write(&gVisibility, sizeof(gVisibility));
    LoadSave_Write(&gFrameClock, sizeof(gFrameClock));
    LoadSave_Write(&gFrameTicks, sizeof(gFrameTicks));
    LoadSave_Write(&gFrame, sizeof(gFrame));
    LoadSave_Write(&gLevelTime, sizeof(gLevelTime));
    LoadSave_Write(&gPaused, sizeof(gPaused));
    LoadSave_Write(&gbAdultContent, sizeof(gbAdultContent));
    LoadSave_Write(baseWall, sizeof(baseWall[0])*gBaseWallCount);
    LoadSave_Write(baseSprite, sizeof(baseSprite[0])*kMaxSprites);
    LoadSave_Write(baseFloor, sizeof(baseFloor[0])*kMaxXSectors);
    LoadSave_Write(baseCeil, sizeof(baseCeil[0])*kMaxXSectors);
    LoadSave_Write(velFloor, sizeof(velFloor[0])*numsectors);
    LoadSave_Write(velCeil, sizeof(velCeil[0])*numsectors);
    LoadSave_Write(&gHitInfo, sizeof(gHitInfo));
    LoadSave_Write(&byte_1A76C6, sizeof(byte_1A76C6));
    LoadSave_Write(&byte_1A76C8, sizeof(byte_1A76C8));
    LoadSave_Write(&byte_1A76C7, sizeof(byte_1A76C7));
    LoadSave_Write(gStatCount, (kMaxStatus + 1)*sizeof(gStatCount[0]));
    LoadSave_Write(nextXSprite, sizeof(nextXSprite[0])*kMaxXSprites);
    LoadSave_Write(nextXWall, sizeof(nextXWall[0])*kMaxXWalls);
    LoadSave_Write(nextXSector, sizeof(nextXSector[0])*kMaxXSectors);
    SaveMark(kSaveXSprite);
    XSpriteWrite();
    XWallWrite();
    XSectorWrite();
    SaveMark(kSaveXvel);
    LoadSave_Write(xvel, kMaxSprites*sizeof(xvel[0]));
    SaveMark(kSaveYvel);
    LoadSave_Write(yvel, kMaxSprites*sizeof(yvel[0]));
    SaveMark(kSaveZvel);
    LoadSave_Write(zvel, kMaxSprites*sizeof(zvel[0]));
    LoadSave_Write(&gMapRev, sizeof(gMapRev));
    LoadSave_Write(&gSongId, sizeof(gSongId));
    LoadSave_Write(&gSkyCount, sizeof(gSkyCount));
}

/* Drop packs: after the options (MyLoadSave), so the loader knows the mode. */
static UNIT_CODE(gsave) void DropPackLoadSave_Save(void)
{
    if (gGameOptions.nGameType == kGameTypeSinglePlayer)
        return;
    LoadSave_Write(&gDropPacks->bOn, sizeof(gDropPacks->bOn));
    if (gDropPacks->bOn)
        LoadSave_Write(gDropPacks->pack, sizeof(gDropPacks->pack));
}

static UNIT_CODE(gsave) void DropPackLoadSave_Load(void)
{
    if (gGameOptions.nGameType == kGameTypeSinglePlayer)
        return;
    LoadSave_Read(&gDropPacks->bOn, sizeof(gDropPacks->bOn));
    if (gDropPacks->bOn)
        LoadSave_Read(gDropPacks->pack, sizeof(gDropPacks->pack));
    else
        memset(gDropPacks->pack, 0, sizeof(gDropPacks->pack));
}

static UNIT_CODE(gsave) void SaveAll(void)
{
    SaveTablesLayout(saveLayout);
    MyLoadSave_Save();
    SeqLoadSave_Save();
    SaveMark(kSaveHit);
    ActorLoadSave_Save();
    AILoadSave_Save();
    EndGameLoadSave_Save();
    EventQLoadSave_Save();
    LevelsLoadSave_Save();
    PlayerLoadSave_Save();
    TriggersLoadSave_Save();
    WarpLoadSave_Save();
    WeaponLoadSave_Save();
    DropPackLoadSave_Save();
    gSaveTailOffset = nStreamPos;
    EventQLoadSave_SaveQueue();
}

static UNIT_CODE(gsave) int LoadAll(void)
{
    MyLoadSave_Load();
    SeqLoadSave_Load();
    ActorLoadSave_Load();
    AILoadSave_Load();
    EndGameLoadSave_Load();
    EventQLoadSave_Load();
    LevelsLoadSave_Load();
    PlayerLoadSave_Load();
    TriggersLoadSave_Load();
    WarpLoadSave_Load();
    WeaponLoadSave_Load();
    DropPackLoadSave_Load();
    EventQLoadSave_LoadQueue();
    /* The reference's LoadGame after its loaders: each player's dude
     * table from his life mode and his profile's skill (Handicap).
     * ActorLoadSave_Load set every dude type's table from DudeDifficulty,
     * the player types' too (as actInit does); without this the player
     * took the enemies' scaling after every load and every front-end save
     * (skill 0: 512 instead of 144). */
    for (int i = 0; i < gNetPlayers; i++)
        playerSetRace(&gPlayer[i], gPlayer[i].lifeMode);
    return nStreamPos == nStreamSize ? 0 : -1;
}

/* Port: the coders are code unit gsave's (gameunit.h); the three entry
 * points set the stream up and run the unit. */
UNIT_CODE(gsave) uint32_t b64_unit_gsave(uint32_t nOp)
{
    if (nOp == kGSaveSink)
    {
        SaveAll();
        return nStreamPos;
    }
    return (uint32_t)LoadAll();
}

uint32_t game_save_sink(void (*sink)(const uint8_t *bytes, uint32_t count, void *ctx), void *ctx)
{
    SectorLightingUndo();
    nStreamMode = kStreamWrite;
    pStreamSink = sink;
    pStreamSinkCtx = ctx;
    nStreamPos = 0;
    return eng_code_run("gsave", kGSaveSink);
}

typedef struct { uint8_t *pBuffer; uint32_t nCapacity, nPos; } SAVEBUFFER;

static void SaveBufferSink(const uint8_t *pBytes, uint32_t nCount, void *pCtx)
{
    SAVEBUFFER *pSave = (SAVEBUFFER *)pCtx;
    if (pSave->nPos < pSave->nCapacity)
    {
        uint32_t nCopy = pSave->nCapacity-pSave->nPos;
        if (nCopy > nCount)
            nCopy = nCount;
        memcpy(pSave->pBuffer+pSave->nPos, pBytes, nCopy);
    }
    pSave->nPos += nCount;
}

uint32_t game_save(uint8_t *buffer, uint32_t capacity)
{
    /* The reference forbids saving in every multiplayer mode (its F2/F6
     * keys and save menu); so does a local match (D23). */
    if (gGameOptions.nGameType != kGameTypeSinglePlayer)
        return 0xFFFFFFFFu;
    SAVEBUFFER save = { buffer, capacity, 0 };
    return game_save_sink(SaveBufferSink, &save);
}

int game_load(const uint8_t *buffer, uint32_t bytes)
{
    SectorLightingUndo();
    nStreamMode = kStreamRead;
    pStream = buffer;
    nStreamPos = 0;
    nStreamSize = bytes;
    return (int)eng_code_run("gsave", kGSaveLoad);
}
