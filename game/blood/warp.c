/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/warp.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */

#include "common_game.h"
#include "blood.h"
#include "db.h"
#include "gameutil.h"
#include "levels.h"
#include "loadsave.h"
#include "view.h"
#include "warp.h"

ZONE gStartZone[kMaxPlayers];
spritetype *gThinMarker;
static int nThinMarkers;

UNIT_CODE(gstart) void warpInit(void)
{
    gThinMarker = NULL;
    nThinMarkers = 0;
    for (int i = 0; i < kMaxSectors; i++)
    {
        gUpperLink[i] = -1;
        gLowerLink[i] = -1;
    }
    for (int nSprite = 0; nSprite < kMaxSprites; nSprite++)
    {
        if (sprite[nSprite].statnum < kMaxStatus) {
            spritetype *pSprite = &sprite[nSprite];
            int nXSprite = pSprite->extra;
            if (nXSprite > 0) {
                XSPRITE *pXSprite = &xsprite[nXSprite];
                switch (pSprite->type) {
                    case kMarkerSPStart:
                        if ((gGameOptions.nGameType <= kGameTypeCoop) && pXSprite->data1 >= 0 && pXSprite->data1 < kMaxPlayers) {
                            ZONE *pZone = &gStartZone[pXSprite->data1];
                            pZone->x = pSprite->x;
                            pZone->y = pSprite->y;
                            pZone->z = pSprite->z;
                            pZone->sectnum = pSprite->sectnum;
                            pZone->ang = pSprite->ang;
                        }
                        DeleteSprite(nSprite);
                        break;
                    case kMarkerMPStart:
                        if (pXSprite->data1 >= 0 && pXSprite->data2 < kMaxPlayers) {
                            /* Port: and data1 below kMaxPlayers, the zone
                             * table's size (the reference writes past it;
                             * every stock marker has 0..7). */
                            if (gGameOptions.nGameType >= kGameTypeBloodBath && pXSprite->data1 < kMaxPlayers) {
                                // default if BB or teams without data2 specified
                                ZONE* pZone = &gStartZone[pXSprite->data1];
                                pZone->x = pSprite->x;
                                pZone->y = pSprite->y;
                                pZone->z = pSprite->z;
                                pZone->sectnum = pSprite->sectnum;
                                pZone->ang = pSprite->ang;


                            }
                            DeleteSprite(nSprite);
                        }
                        break;
                    case kMarkerUpLink:
                        gUpperLink[pSprite->sectnum] = nSprite;
                        pSprite->cstat |= 32768;
                        pSprite->cstat &= ~257;
                        break;
                    case kMarkerLowLink:
                        gLowerLink[pSprite->sectnum] = nSprite;
                        pSprite->cstat |= 32768;
                        pSprite->cstat &= ~257;
                        break;
                    case kMarkerUpWater:
                    case kMarkerUpStack:
                    case kMarkerUpGoo:
                        gUpperLink[pSprite->sectnum] = nSprite;
                        pSprite->cstat |= 32768;
                        pSprite->cstat &= ~257;
                        pSprite->z = getflorzofslope(pSprite->sectnum, pSprite->x, pSprite->y);
                        break;
                    case kMarkerLowWater:
                    case kMarkerLowStack:
                    case kMarkerLowGoo:
                        gLowerLink[pSprite->sectnum] = nSprite;
                        pSprite->cstat |= 32768;
                        pSprite->cstat &= ~257;
                        pSprite->z = getceilzofslope(pSprite->sectnum, pSprite->x, pSprite->y);
                        break;
                }
            }
        }
    }


    for (int i = 0; i < kMaxSectors; i++)
    {
        int nSprite = gUpperLink[i];
        if (nSprite >= 0)
        {
            spritetype *pSprite = &sprite[nSprite];
            int nXSprite = pSprite->extra;
            dassert(nXSprite > 0 && nXSprite < kMaxXSprites);
            XSPRITE *pXSprite = &xsprite[nXSprite];
            int nLink = pXSprite->data1;
            for (int j = 0; j < kMaxSectors; j++)
            {
                int nSprite2 = gLowerLink[j];
                if (nSprite2 >= 0)
                {
                    spritetype *pSprite2 = &sprite[nSprite2];
                    int nXSprite = pSprite2->extra;
                    dassert(nXSprite > 0 && nXSprite < kMaxXSprites);
                    XSPRITE *pXSprite2 = &xsprite[nXSprite];
                    if (pXSprite2->data1 == nLink)
                    {
                        pSprite->owner = gLowerLink[j];
                        pSprite2->owner = gUpperLink[i];
                    }
                }
            }
        }
    }
}

static UNIT_CODE(gstart) bool IsUpperMarker(int nType)
{
    return nType == kMarkerUpLink || nType == kMarkerUpWater || nType == kMarkerUpStack || nType == kMarkerUpGoo;
}

static UNIT_CODE(gstart) bool IsLowerMarker(int nType)
{
    return nType == kMarkerLowLink || nType == kMarkerLowWater || nType == kMarkerLowStack || nType == kMarkerLowGoo;
}

/* An online client's link tables (thin mode): the sectors of warpInit's
 * link markers in the map's sprites, without the start markers' deletion.
 * The server's visible set may leave a marker out of the client's sprite
 * table (never sent, or removed: no sector), so the link readers read the
 * client's own copies of the markers (warpMarker), made here as warpInit
 * leaves them on the server: z on the floor or ceiling for water, stack
 * and goo, owner the other end. Markers never change after it (sector
 * movement skips status kStatMarker). The copies, in sprite order, `index`
 * the sprite, `extra` its extension record (dbLoadMapThin leaves the map's
 * `extra` in the table and puts the record where the server's map start
 * does, `reference` the sprite), are in the game state row (the thin start's
 * per-map state, game.h: the map row has no room for them on CP09, where
 * local play's map start nearly fills it). */
UNIT_CODE(gstart) void warpInitThin(void)
{
    for (int i = 0; i < kMaxSectors; i++)
    {
        gUpperLink[i] = -1;
        gLowerLink[i] = -1;
    }
    nThinMarkers = 0;
    for (int nSprite = 0; nSprite < kMaxSprites; nSprite++)
    {
        spritetype *pSprite = &sprite[nSprite];
        if (pSprite->statnum >= kMaxStatus || pSprite->extra <= 0)
            continue;
        if (IsUpperMarker(pSprite->type))
            gUpperLink[pSprite->sectnum] = nSprite;
        else if (IsLowerMarker(pSprite->type))
            gLowerLink[pSprite->sectnum] = nSprite;
        else
            continue;
        nThinMarkers++;
    }
    gThinMarker = eng_game_state_alloc(sizeof(spritetype)*(nThinMarkers > 0 ? nThinMarkers : 1));
    int nCopy = 0;
    for (int nSprite = 0; nSprite < kMaxSprites; nSprite++)
    {
        const spritetype *pSprite = &sprite[nSprite];
        if (pSprite->statnum >= kMaxStatus || pSprite->extra <= 0
            || (!IsUpperMarker(pSprite->type) && !IsLowerMarker(pSprite->type)))
            continue;
        spritetype *pCopy = &gThinMarker[nCopy++];
        *pCopy = *pSprite;
        pCopy->index = nSprite;
        switch (pCopy->type) {
        case kMarkerUpWater:
        case kMarkerUpStack:
        case kMarkerUpGoo:
            pCopy->z = getflorzofslope(pCopy->sectnum, pCopy->x, pCopy->y);
            break;
        case kMarkerLowWater:
        case kMarkerLowStack:
        case kMarkerLowGoo:
            pCopy->z = getceilzofslope(pCopy->sectnum, pCopy->x, pCopy->y);
            break;
        }
    }
    for (int nXSprite = 1; nXSprite < kMaxXSprites; nXSprite++)
    {
        int nSprite = xsprite[nXSprite].reference;
        if (nSprite < 0 || nSprite >= kMaxSprites)
            continue;
        const spritetype *pSprite = &sprite[nSprite];
        if (pSprite->statnum < kMaxStatus && pSprite->extra > 0
            && (IsUpperMarker(pSprite->type) || IsLowerMarker(pSprite->type)))
            warpMarkerThin(nSprite)->extra = nXSprite;
    }
    /* warpInit's pairing: every upper marker with every lower one of its
     * link number, the last one winning, in the same order. */
    for (int i = 0; i < kMaxSectors; i++)
    {
        if (gUpperLink[i] < 0)
            continue;
        spritetype *pUpper = warpMarkerThin(gUpperLink[i]);
        int nLink = xsprite[pUpper->extra].data1;
        for (int j = 0; j < kMaxSectors; j++)
        {
            if (gLowerLink[j] < 0)
                continue;
            spritetype *pLower = warpMarkerThin(gLowerLink[j]);
            if (xsprite[pLower->extra].data1 == nLink)
            {
                pUpper->owner = gLowerLink[j];
                pLower->owner = gUpperLink[i];
            }
        }
    }
}

spritetype *warpMarkerThin(int nSprite)
{
    int lo = 0, hi = nThinMarkers-1;
    while (lo <= hi)
    {
        int mid = (lo+hi)>>1;
        if (gThinMarker[mid].index == nSprite)
            return &gThinMarker[mid];
        if (gThinMarker[mid].index < nSprite)
            lo = mid+1;
        else
            hi = mid-1;
    }
    ThrowError("Sprite %d is not a link marker", nSprite);
    return &gThinMarker[0];
}

int CheckLink(spritetype *pSprite)
{
    int nSector = pSprite->sectnum;
    int nUpper = gUpperLink[nSector];
    int nLower = gLowerLink[nSector];
    if (nUpper >= 0)
    {
        spritetype *pUpper = warpMarker(nUpper);
        int z;
        if (pUpper->type == kMarkerUpLink)
            z = pUpper->z;
        else
            z = getflorzofslope(pSprite->sectnum, pSprite->x, pSprite->y);
        if (z <= pSprite->z)
        {
            nLower = pUpper->owner;
            dassert(nLower >= 0 && nLower < kMaxSprites);
            spritetype *pLower = warpMarker(nLower);
            dassert(pLower->sectnum >= 0 && pLower->sectnum < kMaxSectors);
            ChangeSpriteSect(pSprite->index, pLower->sectnum);
            vec3_t const oldpos = pSprite->xyz;
            pSprite->x += pLower->x-pUpper->x;
            pSprite->y += pLower->y-pUpper->y;
            int z2;
            if (pLower->type == kMarkerLowLink)
                z2 = pLower->z;
            else
                z2 = getceilzofslope(pSprite->sectnum, pSprite->x, pSprite->y);
            pSprite->z += z2-z;
            viewCorrectSpriteInterpolateOffsets(pSprite->index, pSprite, &oldpos); // if sprite is set to be interpolated, update previous position
            return pUpper->type;
        }
    }
    if (nLower >= 0)
    {
        spritetype *pLower = warpMarker(nLower);
        int z;
        if (pLower->type == kMarkerLowLink)
            z = pLower->z;
        else
            z = getceilzofslope(pSprite->sectnum, pSprite->x, pSprite->y);
        if (z >= pSprite->z)
        {
            nUpper = pLower->owner;
            dassert(nUpper >= 0 && nUpper < kMaxSprites);
            spritetype *pUpper = warpMarker(nUpper);
            dassert(pUpper->sectnum >= 0 && pUpper->sectnum < kMaxSectors);
            ChangeSpriteSect(pSprite->index, pUpper->sectnum);
            vec3_t const oldpos = pSprite->xyz;
            pSprite->x += pUpper->x-pLower->x;
            pSprite->y += pUpper->y-pLower->y;
            int z2;
            if (pUpper->type == kMarkerUpLink)
                z2 = pUpper->z;
            else
                z2 = getflorzofslope(pSprite->sectnum, pSprite->x, pSprite->y);
            pSprite->z += z2-z;
            viewCorrectSpriteInterpolateOffsets(pSprite->index, pSprite, &oldpos); // if sprite is set to be interpolated, update previous position
            return pLower->type;
        }
    }
    return 0;
}

int CheckLinkXYZ(int *x, int *y, int *z, int *nSector)
{
    int nUpper = gUpperLink[*nSector];
    int nLower = gLowerLink[*nSector];
    if (nUpper >= 0)
    {
        spritetype *pUpper = warpMarker(nUpper);
        int z1;
        if (pUpper->type == kMarkerUpLink)
            z1 = pUpper->z;
        else
            z1 = getflorzofslope(*nSector, *x, *y);
        if (z1 <= *z)
        {
            nLower = pUpper->owner;
            dassert(nLower >= 0 && nLower < kMaxSprites);
            spritetype *pLower = warpMarker(nLower);
            dassert(pLower->sectnum >= 0 && pLower->sectnum < kMaxSectors);
            *nSector = pLower->sectnum;
            *x += pLower->x-pUpper->x;
            *y += pLower->y-pUpper->y;
            int z2;
            if (pUpper->type == kMarkerLowLink)
                z2 = pLower->z;
            else
                z2 = getceilzofslope(*nSector, *x, *y);
            *z += z2-z1;
            return pUpper->type;
        }
    }
    if (nLower >= 0)
    {
        spritetype *pLower = warpMarker(nLower);
        int z1;
        if (pLower->type == kMarkerLowLink)
            z1 = pLower->z;
        else
            z1 = getceilzofslope(*nSector, *x, *y);
        if (z1 >= *z)
        {
            nUpper = pLower->owner;
            dassert(nUpper >= 0 && nUpper < kMaxSprites);
            spritetype *pUpper = warpMarker(nUpper);
            dassert(pUpper->sectnum >= 0 && pUpper->sectnum < kMaxSectors);
            *nSector = pUpper->sectnum;
            *x += pUpper->x-pLower->x;
            *y += pUpper->y-pLower->y;
            int z2;
            if (pLower->type == kMarkerUpLink)
                z2 = pUpper->z;
            else
                z2 = getflorzofslope(*nSector, *x, *y);
            *z += z2-z1;
            return pLower->type;
        }
    }
    return 0;
}

UNIT_CODE(gsave) void WarpLoadSave_Load(void)
{
    LoadSave_Read(gStartZone, sizeof(gStartZone));
    LoadSave_Read(gUpperLink, kMaxSectors * sizeof(*gUpperLink));
    LoadSave_Read(gLowerLink, kMaxSectors * sizeof(*gLowerLink));
}

UNIT_CODE(gsave) void WarpLoadSave_Save(void)
{
    LoadSave_Write(gStartZone, sizeof(gStartZone));
    LoadSave_Write(gUpperLink, kMaxSectors * sizeof(*gUpperLink));
    LoadSave_Write(gLowerLink, kMaxSectors * sizeof(*gLowerLink));
}
