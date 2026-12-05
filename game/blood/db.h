/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/db.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_DB_H
#define BLOOD_DB_H
#include "common_game.h"

/* Extension table sizes come from the loaded map (gamemem.c). Slot 0 is the
 * head of the free list, as in the reference; slots are handed out from the
 * top down. The reference's tables hold 16384 / 16384 / 4096 slots, so its
 * index of a record is the port's plus (16384 - kMaxXSprites) and so on. */
extern int gMaxXSprites, gMaxXWalls, gMaxXSectors;
#define kMaxXSprites gMaxXSprites
#define kMaxXWalls gMaxXWalls
#define kMaxXSectors gMaxXSectors
#define kMaxXSpritesRef 16384

// by NoOne: functions to quickly check range of specific arrays
static inline bool xspriRangeIsFine(int nXindex) {
    return (nXindex > 0 && nXindex < kMaxXSprites);
}

static inline bool xsectRangeIsFine(int nXindex) {
    return (nXindex > 0 && nXindex < kMaxXSectors);
}

static inline bool xwallRangeIsFine(int nXindex) {
    return (nXindex > 0 && nXindex < kMaxXWalls);
}

typedef struct AISTATE AISTATE;

/* The three extension records keep the reference's member names and value
 * ranges (a member's width is the reference bit-field's width). The members
 * are ordered so the record is no larger than the source record: 56, 60 and
 * 20 bytes. The source layout is decoded by db.c, never overlaid. The
 * reference's unused members are not kept. */
typedef struct XSPRITE {
    signed int targetX;                 // target x
    signed int targetY;                 // target y
    signed int targetZ;                 // target z
    AISTATE* aiState;                   // ai
    int16_t reference;
    int16_t data1;                      // Data 1
    int16_t data2;                      // Data 2
    int16_t data3;                      // Data 3
    uint16_t data4;                     // Data 4
    int16_t target;                     // target sprite
    uint16_t burnTime;
    int16_t burnSource;
    uint16_t height;
    uint16_t stateTimer;                // ai timer
    /* word 0 */
    unsigned int health : 20; unsigned int busyTime : 12;
    /* word 1 */
    unsigned int busy : 17; unsigned int waitTime : 12; unsigned int key : 3;
    /* word 2 */
    unsigned int goalAng : 11; unsigned int txID : 10; unsigned int rxID : 10;
    unsigned int state : 1;
    /* word 3 */
    unsigned int command : 8; unsigned int dropMsg : 8; unsigned int lockMsg : 8;
    unsigned int lSkill : 5; unsigned int respawnPending : 2; unsigned int triggerOn : 1;
    /* word 4 */
    unsigned int wave : 2; unsigned int medium : 2; unsigned int respawn : 2;
    signed int dodgeDir : 2; unsigned int triggerOff : 1; unsigned int restState : 1;
    unsigned int Interrutable : 1; unsigned int Decoupled : 1; unsigned int triggerOnce : 1;
    unsigned int isTriggered : 1; unsigned int Push : 1; unsigned int Vector : 1;
    unsigned int Impact : 1; unsigned int Pickup : 1; unsigned int Touch : 1;
    unsigned int Sight : 1; unsigned int Proximity : 1; unsigned int lS : 1; unsigned int lB : 1;
    unsigned int lT : 1; unsigned int lC : 1; unsigned int DudeLockout : 1; unsigned int locked : 1;
    unsigned int dudeDeaf : 1; unsigned int dudeAmbush : 1; unsigned int dudeGuard : 1;
    unsigned int dudeFlag4 : 1;
} XSPRITE;

typedef struct XSECTOR {
    signed int offCeilZ;
    signed int onCeilZ;
    signed int offFloorZ;
    signed int onFloorZ;
    /* word 0 */
    unsigned int busy : 17; signed int reference : 14; unsigned int state : 1;
    /* word 1 */
    unsigned int data : 16; unsigned int marker0 : 16;
    /* word 2 */
    unsigned int marker1 : 16; unsigned int busyTimeA : 12; unsigned int wave : 4;
    /* word 3 */
    unsigned int waitTimeA : 12; unsigned int busyTimeB : 12; unsigned int command : 8;
    /* word 4 */
    unsigned int waitTimeB : 12; signed int bobSpeed : 12; signed int amplitude : 8;
    /* word 5 */
    unsigned int panAngle : 11; unsigned int windAng : 11; unsigned int txID : 10;
    /* word 6 */
    unsigned int bobTheta : 11; unsigned int rxID : 10; unsigned int windVel : 10;
    unsigned int triggerOn : 1;
    /* word 7 */
    unsigned int freq : 8; unsigned int phase : 8; signed int shade : 8; unsigned int panVel : 8;
    /* word 8 */
    unsigned int ceilXPanFrac : 8; unsigned int ceilYPanFrac : 8; unsigned int floorXPanFrac : 8;
    unsigned int floorYPanFrac : 8;
    /* word 9 */
    unsigned int bobZRange : 5; unsigned int ceilpal : 4; unsigned int floorpal : 4;
    unsigned int busyWaveA : 3; unsigned int busyWaveB : 3; unsigned int Depth : 3;
    unsigned int Key : 3; unsigned int damageType : 3; unsigned int triggerOff : 1;
    unsigned int restState : 1; unsigned int interruptable : 1; unsigned int reTriggerA : 1;
    /* word 10 */
    unsigned int reTriggerB : 1; unsigned int shadeAlways : 1; unsigned int shadeFloor : 1;
    unsigned int shadeCeiling : 1; unsigned int shadeWalls : 1; unsigned int panAlways : 1;
    unsigned int panFloor : 1; unsigned int panCeiling : 1; unsigned int Drag : 1;
    unsigned int Underwater : 1; unsigned int decoupled : 1; unsigned int triggerOnce : 1;
    unsigned int isTriggered : 1; unsigned int Push : 1; unsigned int Vector : 1;
    unsigned int Reserved : 1; unsigned int Enter : 1; unsigned int Exit : 1;
    unsigned int Wallpush : 1; unsigned int color : 1; unsigned int stopOn : 1;
    unsigned int stopOff : 1; unsigned int Crush : 1; unsigned int locked : 1;
    unsigned int windAlways : 1; unsigned int dudeLockout : 1; unsigned int bobAlways : 1;
    unsigned int bobFloor : 1; unsigned int bobCeiling : 1; unsigned int bobRotate : 1;
} XSECTOR;

typedef struct XWALL {
    /* word 0 */
    unsigned int busy : 17; signed int reference : 15;
    /* word 1 */
    signed int data : 16; unsigned int busyTime : 12; unsigned int key : 3; unsigned int state : 1;
    /* word 2 */
    unsigned int waitTime : 12; unsigned int txID : 10; unsigned int rxID : 10;
    /* word 3 */
    unsigned int command : 8; signed int panXVel : 8; signed int panYVel : 8;
    unsigned int xpanFrac : 8;
    /* word 4 */
    unsigned int ypanFrac : 8; unsigned int triggerOn : 1; unsigned int triggerOff : 1;
    unsigned int restState : 1; unsigned int interruptable : 1; unsigned int panAlways : 1;
    unsigned int decoupled : 1; unsigned int triggerOnce : 1; unsigned int isTriggered : 1;
    unsigned int triggerPush : 1; unsigned int triggerVector : 1; unsigned int triggerTouch : 1;
    unsigned int locked : 1; unsigned int dudeLockout : 1;
} XWALL;

B64_BUILD_ASSERT(xsprite, sizeof(XSPRITE) == 56);
B64_BUILD_ASSERT(xsector, sizeof(XSECTOR) == 60);
B64_BUILD_ASSERT(xwall, sizeof(XWALL) == 20);

typedef struct SPRITEHIT {
    int hit, ceilhit, florhit;
} SPRITEHIT;

extern unsigned short *gStatCount; /* [kMaxStatus + 1], game state pool (gamemem.c) */

/* Version flags of the loaded map: obfuscated header seen, version 7. */
extern bool byte_1A76C6, byte_1A76C7, byte_1A76C8;
/* Extension records reused from the purge list since map start (db.c). */
extern int gXSpriteRecycled;
/* Extension records in use and their peak since map start, within ticks
 * included (db.c); dbCountXSprites recounts them from the free list. */
extern int gXSpriteLive, gXSpritePeak;
void dbCountXSprites(void);
/* port: the extension records on the free list (nextXSprite from the head
 * in slot 0 to the 0 that ends it) as a bitmap, rebuilt by dbXSpriteFreeMap,
 * which returns their number. Slot 0, the list's head, is never free. For
 * the save's free records (game_save_tables) and the state hash: a saved
 * game need not keep what a free record holds (build-world.md "Free slots
 * and saved games"), so a loaded free record's `reference` may be 0, and
 * only the list says which records are free. */
extern uint8_t gXSpriteFree[kSpritePoolCap/8];
int dbXSpriteFreeMap(void);
static inline bool dbXSpriteIsFree(int nXSprite)
{
    return (gXSpriteFree[nXSprite>>3] >> (nXSprite&7)) & 1;
}

/* Pool tables (gamemem.c). */
extern XSPRITE *xsprite;         /* [kMaxXSprites] */
extern XSECTOR *xsector;         /* [kMaxXSectors] */
extern XWALL *xwall;             /* [kMaxXWalls] */
extern SPRITEHIT *gSpriteHit;    /* [kMaxXSprites] */
extern char *qsprite_filler;     /* [kMaxSprites] */
extern char *qsector_filler;     /* [kMaxSectors] */
extern int *xvel, *yvel, *zvel;  /* [kMaxSprites] */
extern unsigned short *nextXSprite; /* [kMaxXSprites] */
extern unsigned short *nextXWall;   /* [kMaxXWalls] */
extern unsigned short *nextXSector; /* [kMaxXSectors] */

extern int gVisibility;
extern int gMapRev, gSongId, gSkyCount;
extern const char *gItemText[];
extern const char *gAmmoText[];
extern const char *gWeaponText[];

static inline int GetWallType(int nWall)
{
    return wall[nWall].type;
}

static inline void GetSpriteExtents(spritetype const * const pSprite, int *top, int *bottom)
{
    *top = *bottom = pSprite->z;
    if ((pSprite->cstat & 0x30) != 0x20)
    {
        int height = tilesiz[pSprite->picnum].y;
        int center = height / 2 + picanm[pSprite->picnum].yofs;
        *top -= (pSprite->yrepeat << 2)*center;
        *bottom += (pSprite->yrepeat << 2)*(height - center);
    }
}

void qinitspritelists(void);
int InsertSprite(int nSector, int nStat);
int DeleteSprite(int nSprite);
int ChangeSpriteSect(int nSprite, int nSector);
int ChangeSpriteStat(int nSprite, int nStatus);
void InitFreeList(unsigned short *pList, int nCount);
void InsertFree(unsigned short *pList, int nIndex);
unsigned short dbInsertXSprite(int nSprite);
void dbDeleteXSprite(int nXSprite);
unsigned short dbInsertXWall(int nWall);
void dbDeleteXWall(int nXWall);
unsigned short dbInsertXSector(int nSector);
void dbDeleteXSector(int nXSector);
void dbXSpriteClean(void);
void dbXWallClean(void);
void dbXSectorClean(void);
void dbInit(void);
void PropagateMarkerReferences(void);
/* The reference's dbLoadMap, from the point where the file has been read:
 * the world records are bound, the extension records arrive in source
 * layout. Returns the editor start and the stored checksum as it does. */
int dbLoadMap(const game_map_t *pMap, int *pX, int *pY, int *pZ, short *pAngle, short *pSector, unsigned int *pCRC);
/* An online client's thin map start: the map's extension records at the
 * server's indices, the fillers; the world tables are only read. */
void dbLoadMapThin(const game_map_t *pMap);
#endif
