/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/gameutil.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_GAMEUTIL_H
#define BLOOD_GAMEUTIL_H
#include "common_game.h"

typedef struct HITINFO {
    short hitsect;
    short hitwall;
    short hitsprite;
    int hitx;
    int hity;
    int hitz;
} HITINFO;

/* Pool tables (gamemem.c). */
extern POINT3D *baseSprite;  /* [kMaxSprites] */
/* Scans with no horizontal direction taken as misses (gameutil.c). */
extern int gHitscanZeroVector;
/* Divisions by 0 in play that the reference performs (its process stops on
 * the trap, so the oracle has no result there): the divisor is taken as 1,
 * its nearest non-zero value (all but one guarded divisor are never
 * negative), counted in gZeroDivisor (reset at map start); test builds log
 * the site (gameutil.c). A non-zero divisor is returned unchanged. The
 * guarded sites: PORT.md section 7. */
extern int gZeroDivisor;
int ZeroDivisor(const char *pzSite);
static inline int NonZeroDivisor(int nDivisor, const char *pzSite)
{
    return nDivisor != 0 ? nDivisor : ZeroDivisor(pzSite);
}
/* The reference keeps a rest position per wall and rest heights per sector;
 * only sectors with an extension record ever move by them (every reader is
 * a busy or motion function of such a sector), and only those of the six
 * types the busy functions translate (kSectorPath..kSectorRotate) move
 * their walls. Here the rest positions are kept for the walls of those
 * sectors and the heights per extension record (gamemem.c). Outside that
 * set an access is fatal in host and test builds (so a wrong rule shows),
 * and uses a scratch value on the cart.
 * baseWall[n] -> *baseWallAt(n), baseFloor[s] -> *baseFloorAt(s), ... */
POINT2D *baseWallAt(int nWall);
int *baseFloorAt(int nSector);
int *baseCeilAt(int nSector);
/* The walls the rest positions are kept for; trInit's pass over every wall
 * and every sector sets only these. */
bool baseWallIndexed(int nWall);
extern POINT2D *baseWall;    /* [gBaseWallCount] */
extern int gBaseWallCount;
extern int *baseFloor;       /* [kMaxXSectors], by extension record */
extern int *baseCeil;        /* [kMaxXSectors], by extension record */
extern int *velFloor;        /* [kMaxSectors] */
extern int *velCeil;         /* [kMaxSectors] */
extern short *gUpperLink;    /* [kMaxSectors] */
extern short *gLowerLink;    /* [kMaxSectors] */
extern HITINFO gHitInfo;

enum {
    PARALLAXCLIP_CEILING = 1,
    PARALLAXCLIP_FLOOR = 2,
};


// by NoOne: functions to quickly check range of specific arrays
static inline bool spriRangeIsFine(int nIndex) {
    return (nIndex >= 0 && nIndex < kMaxSprites);
}

static inline bool sectRangeIsFine(int nIndex) {
    return (nIndex >= 0 && nIndex < kMaxSectors);
}

static inline bool wallRangeIsFine(int nIndex) {
    return (nIndex >= 0 && nIndex < kMaxWalls);
}
///

#define DANGLE(a1, a2)  		(((a1 + kAng180 - a2) & kAngMask) - kAng180)

bool AreSectorsNeighbors(int sect1, int sect2);
/* The reference overloads FindSector: with z -> FindSectorZ. */
bool FindSectorZ(int nX, int nY, int nZ, int *nSector);
bool FindSector(int nX, int nY, int *nSector);
void CalcFrameRate(void);
bool CheckProximity(spritetype *pSprite, int nX, int nY, int nZ, int nSector, int nDist);
bool CheckProximityPoint(int nX1, int nY1, int nZ1, int nX2, int nY2, int nZ2, int nDist);
bool CheckProximityWall(int nWall, int x, int y, int nDist);
int GetWallAngle(int nWall);
void GetWallNormal(int nWall, int *pX, int *pY);
bool IntersectRay(int wx, int wy, int wdx, int wdy, int x1, int y1, int z1, int x2, int y2, int z2, int *ix, int *iy, int *iz);
int HitScan(spritetype *pSprite, int z, int dx, int dy, int dz, unsigned int nMask, int a8);
/* defaults: pAdjustedRORPos = NULL, nAdjustedRORSect = 0 */
int VectorScan(spritetype *pSprite, int nOffset, int nZOffset, int dx, int dy, int dz, int nRange, int ac, vec3_t *pAdjustedRORPos, int nAdjustedRORSect);
int VectorScanROR(spritetype *pSprite, int nOffset, int nZOffset, int dx, int dy, int dz, int nRange, int ac, vec3_t *pAdjustedRORPos);
/* default: nClipParallax = 0 */
void GetZRange(spritetype *pSprite, int *ceilZ, int *ceilHit, int *floorZ, int *floorHit, int nDist, unsigned int nMask, unsigned int nClipParallax);
/* default: nClipParallax = 0 */
void GetZRangeAtXYZ(int x, int y, int z, int nSector, int *ceilZ, int *ceilHit, int *floorZ, int *floorHit, int nDist, unsigned int nMask, unsigned int nClipParallax);
int GetDistToLine(int x1, int y1, int x2, int y2, int x3, int y3);
unsigned int ClipMove(int *x, int *y, int *z, int *nSector, int xv, int yv, int wd, int cd, int fd, unsigned int nMask);
int GetClosestSectors(int nSector, int x, int y, int nDist, short *pSectors, char *pSectBit);
/* defaults: pWalls = NULL, bAccurateCheck = false */
int GetClosestSpriteSectors(int nSector, int x, int y, int nDist, short *pSectors, char *pSectBit, short *pWalls, bool bAccurateCheck);
/* The reference overloads GetSpriteExtents (db.h has the two-value form);
 * this is its box form. default: flags = 0x07 */
void GetSpriteExtentsBox(spritetype* pSpr, int* x1, int* y1, int* x2, int* y2, int* zt, int* zb, char flags);
#endif
