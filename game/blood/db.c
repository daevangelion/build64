/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/db.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "db.h"
#include "actor.h"
#include "eventq.h"

#define kMapHeaderNew 0x7474614D // 'ttaM' signature
#define kMapHeaderOld 0x4D617474 // 'Matt' signature

/* gStatCount: a pool table (gamemem.c). */

int gVisibility;
const char *gItemText[] = {
    "Skull Key",
    "Eye Key",
    "Fire Key",
    "Dagger Key",
    "Spider Key",
    "Moon Key",
    "Key 7",
    "Doctor's Bag",
    "Medicine Pouch",
    "Life Essence",
    "Life Seed",
    "Red Potion",
    "Feather Fall",
    "Limited Invisibility",
    "INVULNERABILITY",
    "Boots of Jumping",
    "Raven Flight",
    "Guns Akimbo",
    "Diving Suit",
    "Gas mask",
    "Clone",
    "Crystal Ball",
    "Decoy",
    "Doppleganger",
    "Reflective shots",
    "Beast Vision",
    "ShadowCloak",
    "Rage shroom",
    "Delirium Shroom",
    "Grow shroom",
    "Shrink shroom",
    "Death mask",
    "Wine Goblet",
    "Wine Bottle",
    "Skull Grail",
    "Silver Grail",
    "Tome",
    "Black Chest",
    "Wooden Chest",
    "Asbestos Armor",
    "Basic Armor",
    "Body Armor",
    "Fire Armor",
    "Spirit Armor",
    "Super Armor",
    "Blue Team Base",
    "Red Team Base",
    "Blue Flag",
    "Red Flag",
    "DUMMY",
    "Level map",
};

const char *gAmmoText[] = {
    "Spray can",
    "Bundle of TNT*",
    "Bundle of TNT",
    "Case of TNT",
    "Proximity Detonator",
    "Remote Detonator",
    "Trapped Soul",
    "4 shotgun shells",
    "Box of shotgun shells",
    "A few bullets",
    "Voodoo Doll",
    "OBSOLETE",
    "Full drum of bullets",
    "Tesla Charge",
    "OBSOLETE",
    "OBSOLETE",
    "Flares",
    "OBSOLETE",
    "OBSOLETE",
    "Gasoline Can",
    NULL,
};

const char *gWeaponText[] = {
    "RANDOM",
    "Sawed-off",
    "Tommy Gun",
    "Flare Pistol",
    "Voodoo Doll",
    "Tesla Cannon",
    "Napalm Launcher",
    "Pitchfork",
    "Spray Can",
    "Dynamite",
    "Life Leech",
};

/* The sprite lists are the engine's (discipline A, build-sprites.md
 * sections 3 and 4): the reference's own list code (InsertSpriteSect,
 * RemoveSpriteSect, InsertSpriteStat, RemoveSpriteStat, installed in
 * place of the engine's) appends at the tail, removes as section 3 does,
 * reuses the free list first in first out, leaves a free sprite in sector
 * -1 and status kMaxStatus and zeroes a new record before it joins its
 * lists: the effects of insertsprite, deletesprite, changespritesect and
 * changespritestat, which the functions below call. The game keeps its
 * per-status counter gStatCount as the reference's list code counts it
 * (every status, the free list included, all zero after
 * qinitspritelists) and its default field values. No game code writes the
 * lists, sectnum or statnum other than through these calls, except the
 * save load (build_sprites_restored, loadsave.c). */

/* The engine's initspritelists (sector and status heads -1, every slot of
 * the map's pool on the free list in index order with sector -1 and index
 * -1, Numsprites 0), then the reference's counter reset. */
UNIT_CODE(gstart) void qinitspritelists(void) // Replace
{
    initspritelists();
    memset(gStatCount, 0, (kMaxStatus + 1)*sizeof(gStatCount[0]));
}

int InsertSprite(int nSector, int nStat)
{
    int nSprite = insertsprite(nSector, nStat);
    dassert(nSprite < kMaxSprites);
    if (nSprite < 0)
    {
        return nSprite;
    }
    gStatCount[kMaxStatus]--;
    gStatCount[nStat]++;
    spritetype *pSprite = &sprite[nSprite];
    pSprite->cstat = 128;
    pSprite->clipdist = 32;
    pSprite->xrepeat = pSprite->yrepeat = 64;
    pSprite->owner = -1;
    pSprite->extra = -1;
    pSprite->index = nSprite;
    xvel[nSprite] = yvel[nSprite] = zvel[nSprite] = 0;
    qsprite_filler[nSprite] = 0;

    return nSprite;
}

int DeleteSprite(int nSprite)
{
    if (sprite[nSprite].extra > 0)
    {
        dbDeleteXSprite(sprite[nSprite].extra);
    }
    dassert(sprite[nSprite].statnum >= 0 && sprite[nSprite].statnum < kMaxStatus);
    dassert(sprite[nSprite].sectnum >= 0 && sprite[nSprite].sectnum < kMaxSectors);
    gStatCount[sprite[nSprite].statnum]--;
    gStatCount[kMaxStatus]++;
    deletesprite(nSprite);

    return nSprite;
}

int ChangeSpriteSect(int nSprite, int nSector)
{
    dassert(nSprite >= 0 && nSprite < kMaxSprites);
    dassert(nSector >= 0 && nSector < kMaxSectors);
    dassert(sprite[nSprite].sectnum >= 0 && sprite[nSprite].sectnum < kMaxSectors);
    changespritesect(nSprite, nSector);
    return 0;
}

int ChangeSpriteStat(int nSprite, int nStatus)
{
    dassert(nSprite >= 0 && nSprite < kMaxSprites);
    dassert(nStatus >= 0 && nStatus < kMaxStatus);
    dassert(sprite[nSprite].statnum >= 0 && sprite[nSprite].statnum < kMaxStatus);
    dassert(sprite[nSprite].sectnum >= 0 && sprite[nSprite].sectnum < kMaxSectors);
    gStatCount[sprite[nSprite].statnum]--;
    gStatCount[nStatus]++;
    changespritestat(nSprite, nStatus);
    return 0;
}

UNIT_CODE(gstart) void InitFreeList(unsigned short *pList, int nCount)
{
    for (int i = 1; i < nCount; i++)
    {
        pList[i] = i-1;
    }
    pList[0] = nCount - 1;
}

void InsertFree(unsigned short *pList, int nIndex)
{
    pList[nIndex] = pList[0];
    pList[0] = nIndex;
}

int gXSpriteRecycled;

/* The reference's table (16384 slots) cannot run out before its sprite
 * table does; when it did, it stopped with "Out of free XSprites". The
 * port's table is sized by the map pack (the file's records plus a growth
 * budget), so it can. Then it does for extension records what is done for
 * sprites when the sprite pool is full: the extension record of the first
 * sprite on the purge list that has one is freed and reused (actSpawnSprite
 * takes the purge list's first sprite); failing that, the oldest effect
 * with an extension record is deleted (actFreeOldestEffect). Each reuse is
 * counted (gXSpriteRecycled); fatal only when neither exists. */
static void RecycleXSprite(void)
{
    for (int nSprite = headspritestat[kStatPurge]; nSprite >= 0; nSprite = nextspritestat[nSprite])
    {
        if (sprite[nSprite].extra > 0)
        {
            dbDeleteXSprite(sprite[nSprite].extra);
            gXSpriteRecycled++;
            if (B64_TEST)
                eng_log("game: extension record of purge sprite %d reused (%d so far)", nSprite, gXSpriteRecycled);
            return;
        }
    }
    if (actFreeOldestEffect(true))
    {
        gXSpriteRecycled++;
        if (B64_TEST)
            eng_log("game: extension record of an effect reused (%d so far)", gXSpriteRecycled);
        return;
    }
    if (actFreeOldestGib(true))
    {
        gXSpriteRecycled++;
        return;
    }
    ThrowError("Out of free XSprites (%d slots, no purgeable record)", kMaxXSprites);
}

/* Extension records in use now and at most since map start, counted at
 * every insert and delete, so the peak includes records that live only
 * within a tick (the oracle's manifest peaks are counted between ticks).
 * Not simulation state: not saved, recounted after a load. */
int gXSpriteLive, gXSpritePeak;

uint8_t gXSpriteFree[kSpritePoolCap/8];

int dbXSpriteFreeMap(void)
{
    int nFree = 0;
    memset(gXSpriteFree, 0, (size_t)(kMaxXSprites+7)>>3);
    for (int i = nextXSprite[0]; i != 0; i = nextXSprite[i])
    {
        if (i >= kMaxXSprites || dbXSpriteIsFree(i))
            ThrowError("Extension record free list broken at %d", i);
        gXSpriteFree[i>>3] |= (uint8_t)(1u << (i&7));
        nFree++;
    }
    return nFree;
}

/* After a load: the records not on the free list. (The reference's way,
 * the records whose reference is set, no longer holds once a save leaves
 * free records out: their reference may come back as 0.) */
UNIT_CODE(gsave) void dbCountXSprites(void)
{
    gXSpriteLive = kMaxXSprites-1-dbXSpriteFreeMap();
    gXSpritePeak = gXSpriteLive;
}

/* An extension record off the free list for nSprite; dbInsertXSprite also
 * links the sprite to it (an online client's thin map start does not write
 * the world tables: the server's link arrives with them). */
static int dbTakeXSprite(int nSprite)
{
    if (nextXSprite[0] == 0)
        RecycleXSprite();
    int nXSprite = nextXSprite[0];
    nextXSprite[0] = nextXSprite[nXSprite];
    if (++gXSpriteLive > gXSpritePeak)
        gXSpritePeak = gXSpriteLive;
    memset(&xsprite[nXSprite], 0, sizeof(XSPRITE));
    memset(&gSpriteHit[nXSprite], 0, sizeof(SPRITEHIT));
    xsprite[nXSprite].reference = nSprite;
    return nXSprite;
}

unsigned short dbInsertXSprite(int nSprite)
{
    int nXSprite = dbTakeXSprite(nSprite);
    sprite[nSprite].extra = nXSprite;
    return nXSprite;
}

void dbDeleteXSprite(int nXSprite)
{
    dassert(xsprite[nXSprite].reference >= 0);
    dassert(sprite[xsprite[nXSprite].reference].extra == nXSprite);
    InsertFree(nextXSprite, nXSprite);
    gXSpriteLive--;
    sprite[xsprite[nXSprite].reference].extra = -1;
    xsprite[nXSprite].reference = -1;
}

static UNIT_CODE(gstart) int dbTakeXWall(int nWall)
{
    int nXWall = nextXWall[0];
    nextXWall[0] = nextXWall[nXWall];
    if (nXWall == 0)
    {
        ThrowError("Out of free XWalls");
    }
    memset(&xwall[nXWall], 0, sizeof(XWALL));
    xwall[nXWall].reference = nWall;
    return nXWall;
}

UNIT_CODE(gstart) unsigned short dbInsertXWall(int nWall)
{
    int nXWall = dbTakeXWall(nWall);
    wall[nWall].extra = nXWall;
    return nXWall;
}

void dbDeleteXWall(int nXWall)
{
    dassert(xwall[nXWall].reference >= 0);
    InsertFree(nextXWall, nXWall);
    wall[xwall[nXWall].reference].extra = -1;
    xwall[nXWall].reference = -1;
}

static UNIT_CODE(gstart) int dbTakeXSector(int nSector)
{
    int nXSector = nextXSector[0];
    nextXSector[0] = nextXSector[nXSector];
    if (nXSector == 0)
    {
        ThrowError("Out of free XSectors");
    }
    memset(&xsector[nXSector], 0, sizeof(XSECTOR));
    xsector[nXSector].reference = nSector;
    return nXSector;
}

UNIT_CODE(gstart) unsigned short dbInsertXSector(int nSector)
{
    int nXSector = dbTakeXSector(nSector);
    sector[nSector].extra = nXSector;
    return nXSector;
}

void dbDeleteXSector(int nXSector)
{
    dassert(xsector[nXSector].reference >= 0);
    InsertFree(nextXSector, nXSector);
    sector[xsector[nXSector].reference].extra = -1;
    xsector[nXSector].reference = -1;
}

void dbXSpriteClean(void)
{
    for (int i = 0; i < kMaxSprites; i++)
    {
        int nXSprite = sprite[i].extra;
        if (nXSprite == 0)
        {
            sprite[i].extra = -1;
        }
        if (sprite[i].statnum < kMaxStatus && nXSprite > 0)
        {
            dassert(nXSprite < kMaxXSprites);
            if (xsprite[nXSprite].reference != i)
            {
                int nXSprite2 = dbInsertXSprite(i);
                memcpy(&xsprite[nXSprite2], &xsprite[nXSprite], sizeof(XSPRITE));
                xsprite[nXSprite2].reference = i;
            }
        }
    }
    for (int i = 1; i < kMaxXSprites; i++)
    {
        int nSprite = xsprite[i].reference;
        if (nSprite >= 0)
        {
            dassert(nSprite < kMaxSprites);
            if (sprite[nSprite].statnum >= kMaxStatus || sprite[nSprite].extra != i)
            {
                InsertFree(nextXSprite, i);
                gXSpriteLive--;
                xsprite[i].reference = -1;
            }
        }
    }
}

void dbXWallClean(void)
{
    for (int i = 0; i < numwalls; i++)
    {
        int nXWall = wall[i].extra;
        if (nXWall == 0)
        {
            wall[i].extra = -1;
        }
        if (nXWall > 0)
        {
            dassert(nXWall < kMaxXWalls);
            if (xwall[nXWall].reference == -1)
            {
                wall[i].extra = -1;
            }
            else
            {
                xwall[nXWall].reference = i;
            }
        }
    }
    for (int i = 0; i < numwalls; i++)
    {
        int nXWall = wall[i].extra;
        if (nXWall > 0)
        {
            dassert(nXWall < kMaxXWalls);
            if (xwall[nXWall].reference != i)
            {
                int nXWall2 = dbInsertXWall(i);
                memcpy(&xwall[nXWall2], &xwall[nXWall], sizeof(XWALL));
                xwall[nXWall2].reference = i;
            }
        }
    }
    for (int i = 1; i < kMaxXWalls; i++)
    {
        int nWall = xwall[i].reference;
        if (nWall >= 0)
        {
            dassert(nWall < kMaxWalls);
            if (nWall >= numwalls || wall[nWall].extra != i)
            {
                InsertFree(nextXWall, i);
                xwall[i].reference = -1;
            }
        }
    }
}

void dbXSectorClean(void)
{


    for (int i = 0; i < numsectors; i++)
    {
        int nXSector = sector[i].extra;
        if (nXSector == 0)
        {
            sector[i].extra = -1;
        }
        if (nXSector > 0)
        {
            dassert(nXSector < kMaxXSectors);
            if (xsector[nXSector].reference == -1)
            {
                sector[i].extra = -1;
            }
            else
            {
                xsector[nXSector].reference = i;
            }
        }
    }
    for (int i = 0; i < numsectors; i++)
    {
        int nXSector = sector[i].extra;
        if (nXSector > 0)
        {
            dassert(nXSector < kMaxXSectors);
            if (xsector[nXSector].reference != i)
            {
                int nXSector2 = dbInsertXSector(i);
                memcpy(&xsector[nXSector2], &xsector[nXSector], sizeof(XSECTOR));
                xsector[nXSector2].reference = i;
            }
        }
    }
    for (int i = 1; i < kMaxXSectors; i++)
    {
        int nSector = xsector[i].reference;
        if (nSector >= 0)
        {
            dassert(nSector < kMaxSectors);
            if (nSector >= numsectors || sector[nSector].extra != i)
            {
                InsertFree(nextXSector, i);
                xsector[i].reference = -1;
            }
        }
    }
}

/* The reference also sets cstat = 128 on every sprite slot here; the map's
 * sprites are already in the table in this port, so dbLoadMap does that for
 * the free slots only. */
UNIT_CODE(gstart) void dbInit(void)
{
    InitFreeList(nextXSprite, kMaxXSprites);
    gXSpriteLive = gXSpritePeak = 0;
    for (int i = 1; i < kMaxXSprites; i++)
    {
        xsprite[i].reference = -1;
    }
    InitFreeList(nextXWall, kMaxXWalls);
    for (int i = 1; i < kMaxXWalls; i++)
    {
        xwall[i].reference = -1;
    }
    InitFreeList(nextXSector, kMaxXSectors);
    for (int i = 1; i < kMaxXSectors; i++)
    {
        xsector[i].reference = -1;
    }
}

UNIT_CODE(gstart) void PropagateMarkerReferences(void)
{
    int nSprite, nNextSprite;
    for (nSprite = headspritestat[kStatMarker]; nSprite != -1; nSprite = nNextSprite) {

        nNextSprite = nextspritestat[nSprite];

        switch (sprite[nSprite].type)  {
            case kMarkerOff:
            case kMarkerAxis:
            case kMarkerWarpDest: {
                int nOwner = sprite[nSprite].owner;
                if (nOwner >= 0 && nOwner < numsectors) {
                    int nXSector = sector[nOwner].extra;
                    if (nXSector > 0 && nXSector < kMaxXSectors) {
                        xsector[nXSector].marker0 = nSprite;
                        continue;
                    }
                }
            }
            break;
            case kMarkerOn: {
                int nOwner = sprite[nSprite].owner;
                if (nOwner >= 0 && nOwner < numsectors) {
                    int nXSector = sector[nOwner].extra;
                    if (nXSector > 0 && nXSector < kMaxXSectors) {
                        xsector[nXSector].marker1 = nSprite;
                        continue;
                    }
                }
            }
            break;
        }

        DeleteSprite(nSprite);
    }
}

bool byte_1A76C6, byte_1A76C7, byte_1A76C8;

int gMapRev, gSongId, gSkyCount;
#define nXSectorSize 60
#define nXSpriteSize 56
#define nXWallSize 24

/* The reference's BitReader over a source record (docs/formats/src-map.md
 * section 2): bit n of the record is bit (n & 7) of byte (n >> 3). */
typedef struct BitReader {
    const uint8_t *pBuffer;
    int nBitPos;
} BitReader;

static UNIT_CODE(gstart) unsigned int readUnsigned(BitReader *pReader, int nBits)
{
    unsigned int n = 0;
    for (int i = 0; i < nBits; i++)
    {
        n |= (unsigned int)((pReader->pBuffer[pReader->nBitPos>>3]>>(pReader->nBitPos&7))&1)<<i;
        pReader->nBitPos++;
    }
    return n;
}

static UNIT_CODE(gstart) int readSigned(BitReader *pReader, int nBits)
{
    unsigned int n = readUnsigned(pReader, nBits);
    if (nBits < 32 && (n&(1u<<(nBits-1))))
        n |= ~0u<<nBits;
    return (int)n;
}

/* Port (custom maps, game/blood/CUSTOMMAPS.md section 3): the map records
 * the game uses as indices into its own tables without a check, checked
 * before the map starts. A record outside them refuses the map through the
 * fatal path; every stock map passes. The enemy types a map may hold: no
 * player (231-238: the game would take the sprite for player 0-7), not the
 * unused 243 (no AI code), nothing from 254 on (extensions not ported). */
static UNIT_CODE(gstart) bool MapDudeAllowed(int nType)
{
    return (nType > kDudeBase && nType < kDudePlayer1) || (nType > kDudePlayer8 && nType < kDudeVanillaMax && nType != kDudeCultistReserved);
}

/* Weapons 41-50, ammunition 60-79 (80 has no name), items 100-146 (147
 * and 148 are the carried flags, 149 and 150 have no item data). */
static UNIT_CODE(gstart) bool MapItemAllowed(int nType)
{
    return (nType > kItemWeaponBase && nType < kItemWeaponMax) || (nType >= kItemAmmoBase && nType < kItemAmmoMax-1)
        || (nType >= kItemBase && nType <= kItemFlagBBase);
}

/* The status lists a map sprite may start on and the types each holds. */
static UNIT_CODE(gstart) bool MapSpriteAllowed(int nStat, int nType)
{
    switch (nStat)
    {
    case kStatDecoration:
        return (nType >= 0 && nType <= kMarkerMPStart) || nType == kMarkerLowLink || nType == kMarkerUpLink
            || (nType >= kMarkerUpWater && nType <= kMarkerLowGoo) || (nType >= kMarkerDudeSpawn && nType < kSwitchMax)
            || nType == kDecorationTorch || nType == kDecorationCandle || (nType >= kGenTrigger && nType <= kSoundSector)
            || nType == kSoundPlayer;
    case kStatItem:
        return MapItemAllowed(nType);
    case kStatThing:
        return nType >= kThingBase && nType < kThingMax;
    case kStatDude:
        return MapDudeAllowed(nType);
    case kStatMarker:
        return nType == kMarkerOff || nType == kMarkerOn || nType == kMarkerAxis || nType == kMarkerWarpDest;
    case kStatTraps:
        return nType >= kTrapFlame && nType <= kTrapExploder;
    case kStatAmbience:
        return nType == 710; /* ambient sound */
    case kStatPathMarker:
        return nType == kMarkerPath;
    }
    return false;
}

/* A trigger command of an extension record: never the game's own callback
 * command (an event with it calls a callback with the object's index). */
static UNIT_CODE(gstart) void CheckCommand(const uint8_t *pRecord, int nBit, const char *pzWhat, int nIndex)
{
    BitReader bitReader = { pRecord, nBit };
    if (readUnsigned(&bitReader, 8) == kCmdCallback)
        ThrowError("Map %s %d: trigger command %d", pzWhat, nIndex, kCmdCallback);
}

static UNIT_CODE(gstart) void dbCheckMap(const game_map_t *pMap)
{
    if (pMap->startsect < 0 || pMap->startsect >= numsectors)
        ThrowError("Map start sector %d outside the map's %d sectors", pMap->startsect, (int)numsectors);
    /* The sky's tile count, 2^pskybits (the source format's 0..8). */
    if (pMap->pskybits < 0 || pMap->pskybits > 8)
        ThrowError("Map sky of 2^%d tiles", pMap->pskybits);
    unsigned int nX = 0;
    for (int i = 0; i < numsectors; i++)
    {
        const sectortype *pSector = &sector[i];
        /* The slope alignment wall (AlignSlopes); it may lie past the
         * sector's own walls (E2M6, E4M3), not past the table. */
        if (pSector->fogpal && pSector->wallptr+pSector->fogpal >= numwalls)
            ThrowError("Map sector %d: slope wall %d outside the map's %d walls", i, pSector->wallptr+pSector->fogpal, (int)numwalls);
        if (pSector->extra > 0 && nX < pMap->xsector_count)
            CheckCommand(pMap->xsector + nXSectorSize*nX++, 74, "sector", i);
    }
    nX = 0;
    for (int i = 0; i < numwalls; i++)
    {
        if (wall[i].extra > 0 && nX < pMap->xwall_count)
            CheckCommand(pMap->xwall + nXWallSize*nX++, 74, "wall", i);
    }
    nX = 0;
    for (int i = 0; i < Numsprites; i++)
    {
        const spritetype *pSprite = &sprite[i];
        int nStat = pSprite->statnum, nType = pSprite->type;
        if (pSprite->sectnum < 0 || pSprite->sectnum >= numsectors)
            ThrowError("Map sprite %d: sector %d outside the map's %d sectors", i, pSprite->sectnum, (int)numsectors);
        if (pSprite->picnum < 0 || pSprite->picnum >= kMaxTiles)
            ThrowError("Map sprite %d: tile %d outside the %d tiles", i, pSprite->picnum, (int)kMaxTiles);
        if (!MapSpriteAllowed(nStat, nType))
            ThrowError("Map sprite %d: type %d on status list %d", i, nType, nStat);
        /* A marker's owner is its sector (PropagateMarkerReferences). */
        if (nStat != kStatMarker && pSprite->owner != -1)
            ThrowError("Map sprite %d: owner %d", i, pSprite->owner);
        if (pSprite->extra <= 0)
        {
            if (nStat == kStatItem || nStat == kStatThing || nStat == kStatDude || nStat == kStatTraps || nStat == kStatPathMarker)
                ThrowError("Map sprite %d: type %d without its extension record", i, nType);
            continue;
        }
        if (nX >= pMap->xsprite_count)
            break; /* the loader refuses the map */
        const uint8_t *pRecord = pMap->xsprite + nXSpriteSize*nX++;
        /* Bytes 30-51: target, its position, burn time and source,
         * height, state timer; run-time state, 0 in every stock map. */
        for (int b = 30; b < 52; b++)
        {
            if (pRecord[b])
                ThrowError("Map sprite %d: run-time state in its extension record", i);
        }
        CheckCommand(pRecord, 52, "sprite", i);
        BitReader bitReader = { pRecord, 96 };
        int nDrop = (int)readUnsigned(&bitReader, 8);
        if (nDrop && !MapItemAllowed(nDrop))
            ThrowError("Map sprite %d: drops type %d", i, nDrop);
        bitReader.nBitPos = 128;
        int nSpawn = readSigned(&bitReader, 16);
        if (nType == kMarkerDudeSpawn && nSpawn >= kDudeBase && nSpawn < kDudeMax && !MapDudeAllowed(nSpawn))
            ThrowError("Map sprite %d: spawns type %d", i, nSpawn);
    }
}

/* dbLoadMapThin: the map's records only, for an online client's thin map
 * start (D26): the extension records go to the indices the server's map
 * start gives them, and the world tables are only read (the sprite lists,
 * fillers, extension links and marker deletions of the server's map start
 * reach the client in the join image). */
static bool bLoadThin;

UNIT_CODE(gstart) void dbLoadMapThin(const game_map_t *pMap)
{
    int nX, nY, nZ;
    short nAngle, nSector;
    bLoadThin = true;
    dbLoadMap(pMap, &nX, &nY, &nZ, &nAngle, &nSector, NULL);
    bLoadThin = false;
}

UNIT_CODE(gstart) int dbLoadMap(const game_map_t *pMap, int *pX, int *pY, int *pZ, short *pAngle, short *pSector, unsigned int *pCRC) {
    gXSpriteRecycled = 0;
    gEffectsReused = 0;
    gGibsRecycled = 0;
    gHitscanZeroVector = 0;
    gZeroDivisor = 0;
    memset(xvel,0,kMaxSprites*sizeof(xvel[0]));
    memset(yvel,0,kMaxSprites*sizeof(yvel[0]));
    memset(zvel,0,kMaxSprites*sizeof(zvel[0]));
    memset(xsprite,0,kMaxXSprites*sizeof(XSPRITE));

    memset(qsprite_filler,0,kMaxSprites);
    memset(qsector_filler,0,kMaxSectors);

    byte_1A76C8 = 0;
    if ((pMap->version & 0xff00) == 0x700) {
        byte_1A76C8 = 1;
    } else if ((pMap->version & 0xff00) == 0x600) {
        // no-op
    } else {
        ThrowError("Map file is wrong version");
    }
    /* The loader has undone the header's obfuscation; version 7 files are
     * the obfuscated ones (src-map.md section 5). */
    byte_1A76C7 = byte_1A76C8;

    *pX = pMap->startx;
    *pY = pMap->starty;
    *pZ = pMap->startz;
    *pAngle = pMap->startang;
    *pSector = pMap->startsect;
    gVisibility = pMap->visibility;
    gSongId = pMap->mark;
    if (byte_1A76C8)
    {
        if ((unsigned int)gSongId == kMapHeaderNew || (unsigned int)gSongId == kMapHeaderOld)
        {
            byte_1A76C6 = 1;
        }
        else if (!gSongId)
        {
            byte_1A76C6 = 0;
        }
        else
        {
            ThrowError("Corrupted Map file");
        }
    }
    else if (gSongId)
    {
        ThrowError("Corrupted Map file");
    }
    gMapRev = pMap->revision;
    dbCheckMap(pMap);
    gSkyCount = 1<<pMap->pskybits;
    dbInit();

    unsigned int nXSectors = 0, nXWalls = 0, nXSprites = 0;
    for (int i = 0; i < numsectors; i++)
    {
        sectortype *pSector = &sector[i];
        qsector_filler[i] = pSector->fogpal;
        if (!bLoadThin)
            pSector->fogpal = 0;
        if (sector[i].extra > 0)
        {
            if (nXSectors >= pMap->xsector_count)
                ThrowError("Map has more extension sectors than records");
            BitReader bitReader = { pMap->xsector + nXSectorSize*nXSectors++, 0 };
            int nXSector = bLoadThin ? dbTakeXSector(i) : dbInsertXSector(i);
            XSECTOR *pXSector = &xsector[nXSector];
            memset(pXSector, 0, sizeof(XSECTOR));
            pXSector->reference = readSigned(&bitReader, 14);
            pXSector->state = readUnsigned(&bitReader, 1);
            pXSector->busy = readUnsigned(&bitReader, 17);
            pXSector->data = readUnsigned(&bitReader, 16);
            pXSector->txID = readUnsigned(&bitReader, 10);
            pXSector->busyWaveA = readUnsigned(&bitReader, 3);
            pXSector->busyWaveB = readUnsigned(&bitReader, 3);
            pXSector->rxID = readUnsigned(&bitReader, 10);
            pXSector->command = readUnsigned(&bitReader, 8);
            pXSector->triggerOn = readUnsigned(&bitReader, 1);
            pXSector->triggerOff = readUnsigned(&bitReader, 1);
            pXSector->busyTimeA = readUnsigned(&bitReader, 12);
            pXSector->waitTimeA = readUnsigned(&bitReader, 12);
            pXSector->restState = readUnsigned(&bitReader, 1);
            pXSector->interruptable = readUnsigned(&bitReader, 1);
            pXSector->amplitude = readSigned(&bitReader, 8);
            pXSector->freq = readUnsigned(&bitReader, 8);
            pXSector->reTriggerA = readUnsigned(&bitReader, 1);
            pXSector->reTriggerB = readUnsigned(&bitReader, 1);
            pXSector->phase = readUnsigned(&bitReader, 8);
            pXSector->wave = readUnsigned(&bitReader, 4);
            pXSector->shadeAlways = readUnsigned(&bitReader, 1);
            pXSector->shadeFloor = readUnsigned(&bitReader, 1);
            pXSector->shadeCeiling = readUnsigned(&bitReader, 1);
            pXSector->shadeWalls = readUnsigned(&bitReader, 1);
            pXSector->shade = readSigned(&bitReader, 8);
            pXSector->panAlways = readUnsigned(&bitReader, 1);
            pXSector->panFloor = readUnsigned(&bitReader, 1);
            pXSector->panCeiling = readUnsigned(&bitReader, 1);
            pXSector->Drag = readUnsigned(&bitReader, 1);
            pXSector->Underwater = readUnsigned(&bitReader, 1);
            pXSector->Depth = readUnsigned(&bitReader, 3);
            pXSector->panVel = readUnsigned(&bitReader, 8);
            pXSector->panAngle = readUnsigned(&bitReader, 11);
            readUnsigned(&bitReader, 1); // unused1
            pXSector->decoupled = readUnsigned(&bitReader, 1);
            pXSector->triggerOnce = readUnsigned(&bitReader, 1);
            pXSector->isTriggered = readUnsigned(&bitReader, 1);
            pXSector->Key = readUnsigned(&bitReader, 3);
            pXSector->Push = readUnsigned(&bitReader, 1);
            pXSector->Vector = readUnsigned(&bitReader, 1);
            pXSector->Reserved = readUnsigned(&bitReader, 1);
            pXSector->Enter = readUnsigned(&bitReader, 1);
            pXSector->Exit = readUnsigned(&bitReader, 1);
            pXSector->Wallpush = readUnsigned(&bitReader, 1);
            pXSector->color = readUnsigned(&bitReader, 1);
            readUnsigned(&bitReader, 1); // unused2
            pXSector->busyTimeB = readUnsigned(&bitReader, 12);
            pXSector->waitTimeB = readUnsigned(&bitReader, 12);
            pXSector->stopOn = readUnsigned(&bitReader, 1);
            pXSector->stopOff = readUnsigned(&bitReader, 1);
            pXSector->ceilpal = readUnsigned(&bitReader, 4);
            pXSector->offCeilZ = readSigned(&bitReader, 32);
            pXSector->onCeilZ = readSigned(&bitReader, 32);
            pXSector->offFloorZ = readSigned(&bitReader, 32);
            pXSector->onFloorZ = readSigned(&bitReader, 32);
            pXSector->marker0 = readUnsigned(&bitReader, 16);
            pXSector->marker1 = readUnsigned(&bitReader, 16);
            pXSector->Crush = readUnsigned(&bitReader, 1);
            pXSector->ceilXPanFrac = readUnsigned(&bitReader, 8);
            pXSector->ceilYPanFrac = readUnsigned(&bitReader, 8);
            pXSector->floorXPanFrac = readUnsigned(&bitReader, 8);
            pXSector->damageType = readUnsigned(&bitReader, 3);
            pXSector->floorpal = readUnsigned(&bitReader, 4);
            pXSector->floorYPanFrac = readUnsigned(&bitReader, 8);
            pXSector->locked = readUnsigned(&bitReader, 1);
            pXSector->windVel = readUnsigned(&bitReader, 10);
            pXSector->windAng = readUnsigned(&bitReader, 11);
            pXSector->windAlways = readUnsigned(&bitReader, 1);
            pXSector->dudeLockout = readUnsigned(&bitReader, 1);
            pXSector->bobTheta = readUnsigned(&bitReader, 11);
            pXSector->bobZRange = readUnsigned(&bitReader, 5);
            pXSector->bobSpeed = readSigned(&bitReader, 12);
            pXSector->bobAlways = readUnsigned(&bitReader, 1);
            pXSector->bobFloor = readUnsigned(&bitReader, 1);
            pXSector->bobCeiling = readUnsigned(&bitReader, 1);
            pXSector->bobRotate = readUnsigned(&bitReader, 1);
            xsector[nXSector].reference = i;
            xsector[nXSector].busy = xsector[nXSector].state<<16;

        }
    }
    for (int i = 0; i < numwalls; i++)
    {
        if (wall[i].extra > 0)
        {
            if (nXWalls >= pMap->xwall_count)
                ThrowError("Map has more extension walls than records");
            BitReader bitReader = { pMap->xwall + nXWallSize*nXWalls++, 0 };
            int nXWall = bLoadThin ? dbTakeXWall(i) : dbInsertXWall(i);
            XWALL *pXWall = &xwall[nXWall];
            memset(pXWall, 0, sizeof(XWALL));
            pXWall->reference = readSigned(&bitReader, 14);
            pXWall->state = readUnsigned(&bitReader, 1);
            pXWall->busy = readUnsigned(&bitReader, 17);
            pXWall->data = readSigned(&bitReader, 16);
            pXWall->txID = readUnsigned(&bitReader, 10);
            readUnsigned(&bitReader, 6); // unused1
            pXWall->rxID = readUnsigned(&bitReader, 10);
            pXWall->command = readUnsigned(&bitReader, 8);
            pXWall->triggerOn = readUnsigned(&bitReader, 1);
            pXWall->triggerOff = readUnsigned(&bitReader, 1);
            pXWall->busyTime = readUnsigned(&bitReader, 12);
            pXWall->waitTime = readUnsigned(&bitReader, 12);
            pXWall->restState = readUnsigned(&bitReader, 1);
            pXWall->interruptable = readUnsigned(&bitReader, 1);
            pXWall->panAlways = readUnsigned(&bitReader, 1);
            pXWall->panXVel = readSigned(&bitReader, 8);
            pXWall->panYVel = readSigned(&bitReader, 8);
            pXWall->decoupled = readUnsigned(&bitReader, 1);
            pXWall->triggerOnce = readUnsigned(&bitReader, 1);
            pXWall->isTriggered = readUnsigned(&bitReader, 1);
            pXWall->key = readUnsigned(&bitReader, 3);
            pXWall->triggerPush = readUnsigned(&bitReader, 1);
            pXWall->triggerVector = readUnsigned(&bitReader, 1);
            pXWall->triggerTouch = readUnsigned(&bitReader, 1);
            readUnsigned(&bitReader, 2); // unused2
            pXWall->xpanFrac = readUnsigned(&bitReader, 8);
            pXWall->ypanFrac = readUnsigned(&bitReader, 8);
            pXWall->locked = readUnsigned(&bitReader, 1);
            pXWall->dudeLockout = readUnsigned(&bitReader, 1);
            xwall[nXWall].reference = i;
            xwall[nXWall].busy = xwall[nXWall].state << 16;

        }
    }
    /* The reference reads each sprite record from the file after taking its
     * slot off the free list and puts it on its sector list, then its
     * status list. The records are in the table already, so the two fields
     * the list functions overwrite are parked in the sector links, which
     * qinitspritelists does not touch (initspritelists, build-sprites.md
     * 4.1), until each sprite is inserted; insertsprite takes the free
     * list's head, which is slot i (the free list is 0, 1, ... and slots
     * 0..i-1 were taken in order), appends it to both lists (the same
     * lists: one family does not see the other's order) and zeroes the
     * record, which is put back. */
    int const nMapSprites = Numsprites;
    if (!bLoadThin)
    {
        for (int i = 0; i < nMapSprites; i++)
        {
            nextspritesect[i] = sprite[i].sectnum;
            prevspritesect[i] = sprite[i].statnum;
        }
        for (int i = nMapSprites; i < kMaxSprites; i++)
        {
            memset(&sprite[i], 0, sizeof(spritetype));
            sprite[i].cstat = 128;
        }
        qinitspritelists();
    }
    for (int i = 0; i < nMapSprites; i++)
    {
        spritetype *pSprite = &sprite[i];
        if (bLoadThin)
            qsprite_filler[i] = pSprite->blend;
        else
        {
            int const nSector = nextspritesect[i], nStat = prevspritesect[i];
            spritetype const record = *pSprite;
            int const nSprite = insertsprite(nSector, nStat);
            dassert(nSprite == i);
            UNREFERENCED_PARAMETER(nSprite);
            gStatCount[kMaxStatus]--;
            gStatCount[nStat]++;
            int16_t const nListSector = pSprite->sectnum, nListStat = pSprite->statnum;
            *pSprite = record;
            pSprite->sectnum = nListSector;
            pSprite->statnum = nListStat;
            sprite[i].index = i;
            qsprite_filler[i] = pSprite->blend;
            pSprite->blend = 0;
        }
        if (sprite[i].extra > 0)
        {
            if (nXSprites >= pMap->xsprite_count)
                ThrowError("Map has more extension sprites than records");
            BitReader bitReader = { pMap->xsprite + nXSpriteSize*nXSprites++, 0 };
            int nXSprite = bLoadThin ? dbTakeXSprite(i) : dbInsertXSprite(i);
            XSPRITE *pXSprite = &xsprite[nXSprite];
            memset(pXSprite, 0, sizeof(XSPRITE));
            pXSprite->reference = readSigned(&bitReader, 14);
            pXSprite->state = readUnsigned(&bitReader, 1);
            pXSprite->busy = readUnsigned(&bitReader, 17);
            pXSprite->txID = readUnsigned(&bitReader, 10);
            pXSprite->rxID = readUnsigned(&bitReader, 10);
            pXSprite->command = readUnsigned(&bitReader, 8);
            pXSprite->triggerOn = readUnsigned(&bitReader, 1);
            pXSprite->triggerOff = readUnsigned(&bitReader, 1);
            pXSprite->wave = readUnsigned(&bitReader, 2);
            pXSprite->busyTime = readUnsigned(&bitReader, 12);
            pXSprite->waitTime = readUnsigned(&bitReader, 12);
            pXSprite->restState = readUnsigned(&bitReader, 1);
            pXSprite->Interrutable = readUnsigned(&bitReader, 1);
            readUnsigned(&bitReader, 2); // unused1
            pXSprite->respawnPending = readUnsigned(&bitReader, 2);
            readUnsigned(&bitReader, 1); // unused2
            pXSprite->lT = readUnsigned(&bitReader, 1);
            pXSprite->dropMsg = readUnsigned(&bitReader, 8);
            pXSprite->Decoupled = readUnsigned(&bitReader, 1);
            pXSprite->triggerOnce = readUnsigned(&bitReader, 1);
            pXSprite->isTriggered = readUnsigned(&bitReader, 1);
            pXSprite->key = readUnsigned(&bitReader, 3);
            pXSprite->Push = readUnsigned(&bitReader, 1);
            pXSprite->Vector = readUnsigned(&bitReader, 1);
            pXSprite->Impact = readUnsigned(&bitReader, 1);
            pXSprite->Pickup = readUnsigned(&bitReader, 1);
            pXSprite->Touch = readUnsigned(&bitReader, 1);
            pXSprite->Sight = readUnsigned(&bitReader, 1);
            pXSprite->Proximity = readUnsigned(&bitReader, 1);
            readUnsigned(&bitReader, 2); // unused3
            pXSprite->lSkill = readUnsigned(&bitReader, 5);
            pXSprite->lS = readUnsigned(&bitReader, 1);
            pXSprite->lB = readUnsigned(&bitReader, 1);
            pXSprite->lC = readUnsigned(&bitReader, 1);
            pXSprite->DudeLockout = readUnsigned(&bitReader, 1);
            pXSprite->data1 = readSigned(&bitReader, 16);
            pXSprite->data2 = readSigned(&bitReader, 16);
            pXSprite->data3 = readSigned(&bitReader, 16);
            pXSprite->goalAng = readUnsigned(&bitReader, 11);
            pXSprite->dodgeDir = readSigned(&bitReader, 2);
            pXSprite->locked = readUnsigned(&bitReader, 1);
            pXSprite->medium = readUnsigned(&bitReader, 2);
            pXSprite->respawn = readUnsigned(&bitReader, 2);
            pXSprite->data4 = readUnsigned(&bitReader, 16);
            readUnsigned(&bitReader, 6); // unused4
            pXSprite->lockMsg = readUnsigned(&bitReader, 8);
            pXSprite->health = readUnsigned(&bitReader, 12);
            pXSprite->dudeDeaf = readUnsigned(&bitReader, 1);
            pXSprite->dudeAmbush = readUnsigned(&bitReader, 1);
            pXSprite->dudeGuard = readUnsigned(&bitReader, 1);
            pXSprite->dudeFlag4 = readUnsigned(&bitReader, 1);
            pXSprite->target = readSigned(&bitReader, 16);
            pXSprite->targetX = readSigned(&bitReader, 32);
            pXSprite->targetY = readSigned(&bitReader, 32);
            pXSprite->targetZ = readSigned(&bitReader, 32);
            pXSprite->burnTime = readUnsigned(&bitReader, 16);
            pXSprite->burnSource = readSigned(&bitReader, 16);
            pXSprite->height = readUnsigned(&bitReader, 16);
            pXSprite->stateTimer = readUnsigned(&bitReader, 16);
            pXSprite->aiState = NULL;
            xsprite[nXSprite].reference = i;
            xsprite[nXSprite].busy = xsprite[nXSprite].state << 16;
            if (!byte_1A76C8) {
                xsprite[nXSprite].lT = xsprite[nXSprite].lB;
            }
        }
    }
    if (pCRC)
        *pCRC = pMap->crc;
    if (!bLoadThin)
        PropagateMarkerReferences();

    /* Version 6 files below minor version 3 need conversions the reference
     * applies here. No such file exists in the data (src-map.md section 4);
     * the loader rejects them. */
    if ((pMap->version & 0xff00) == 0x600 && (pMap->version & 0xff) < 3)
        ThrowError("Map file is wrong version");

    return 0;
}
