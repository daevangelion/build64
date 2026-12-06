/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/view.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The 2D layer of viewDrawScreen in first person (game_draw_2d): crosshair,
 * weapon, overlays, and the status bar (UpdateStatusBar) at the default
 * view size (2: full view, mini HUD), single player. */
#include "common_game.h"
#include "blood.h"
#include "db.h"
#include "levels.h"
#include "player.h"
#include "qav.h"
#include "tile.h"
#include "view.h"
#include "viewhud.h"
#include "weapon.h"

#define kCrosshairTile 2319

#define kSBarNumberHealth 9220
#define kSBarNumberAmmo 9230
#define kSBarNumberInv 9240
#define kSBarNumberArmor1 9250
#define kSBarNumberArmor2 9260
#define kSBarNumberArmor3 9270
#define kSBarNegative 9280

/* The 2D layer's virtual screen (b64svc.h): 320x200, shown at 4:3 (the
 * engine's 320x240), so the reference's aspect correction is the identity
 * (xdimcorrect = xdim, xscalecorrect = 65536). */
static const int xdim = 320, ydim = 200;
static const int xscalecorrect = 65536;
/* config.cpp's defaults. */
static const int gViewSize = 2;
static const int gDetail = 4;
static const int gPowerupDuration = 1;
static const int gShowMapTitle = 1;

const int gViewX0 = 0, gViewY0 = 0, gViewX1 = 320-1, gViewY1 = 200-1;

/* The engine layer of the HUD helpers below: bottom-anchored elements
 * (status bar, pack) or top-anchored ones (power-up list, map marker);
 * set by each drawing block before it draws (blood-view.md 5.6). */
int nStatLayer = ENG_2D_HUD_BOTTOM;

/* The drawn view's layout (game_draw_2d). */
int n2DLayout = GAME_LAYOUT_FULL;

void viewRotateSprite(int nLayer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle, int32_t picnum, int32_t shade,
    int32_t pal, int32_t stat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2, bool bAnchor)
{
    /* a split view: the code unit mp maps the call (viewMapSplit) by the
     * layer without the blend flag */
    if (n2DLayout != GAME_LAYOUT_FULL &&
        !viewMapSplit(nLayer & ~ENG_2D_BLEND50, &sx, &sy, &zoom, stat, &cx1, &cy1, &cx2, &cy2, bAnchor))
        return;
    eng_rotatesprite(nLayer, sx, sy, zoom, angle, picnum, shade, pal, stat, cx1, cy1, cx2, cy2);
}

void DrawStatSprite(int nTile, int x, int y, int nShade, int nPalette, unsigned int nStat, int nScale)
{
    viewRotateSprite(nStatLayer, x<<16, y<<16, nScale, 0, nTile, nShade, nPalette, nStat | 74, 0, 0, xdim-1, ydim-1, true);
}
void DrawStatMaskedSprite(int nTile, int x, int y, int nShade, int nPalette, unsigned int nStat, int nScale)
{
    viewRotateSprite(nStatLayer, x<<16, y<<16, nScale, 0, nTile, nShade, nPalette, nStat | 10, 0, 0, xdim-1, ydim-1, true);
}

/* sprintf(pBuf, pFormat, nNumber) for the formats used here, "%d" and
 * "%<width>d" (right-aligned, padded with spaces). Returns the length. */
size_t FormatNumber(char *pBuf, const char *pFormat, int nNumber)
{
    char digits[12];
    size_t nDigits = 0, nLength = 0;
    int nWidth = 0;
    const char *p = pFormat+1;
    unsigned int u = nNumber < 0 ? 0u-(unsigned int)nNumber : (unsigned int)nNumber;
    dassert(pFormat[0] == '%');
    for (; *p >= '0' && *p <= '9'; p++)
        nWidth = nWidth*10+(*p-'0');
    dassert(p[0] == 'd' && p[1] == '\0');
    do
    {
        digits[nDigits++] = (char)('0'+u%10);
        u /= 10;
    } while (u);
    if (nNumber < 0)
        digits[nDigits++] = '-';
    while ((int)(nLength+nDigits) < nWidth)
        pBuf[nLength++] = ' ';
    while (nDigits)
        pBuf[nLength++] = digits[--nDigits];
    pBuf[nLength] = '\0';
    return nLength;
}

/* Tiles outside the tile table (the reference's kSBarNumber* and
 * kSBarNegative tiles are not in the game data) have size 0 in the
 * reference's table and draw nothing; here they are not read or drawn. */
void DrawStatNumber(const char *pFormat, int nNumber, int nTile, int x, int y, int nShade, int nPalette, unsigned int nStat, int nScale)
{
    char tempbuf[80];
    int width = ((unsigned int)nTile < (unsigned int)kMaxTiles ? tilesiz[nTile].x : 0)+1;
    x <<= 16;
    const size_t nLength = FormatNumber(tempbuf, pFormat, nNumber);
    for (size_t i = 0; i < nLength; i++, x += width*nScale)
    {
        int numTile, numScale, numY;
        if (tempbuf[i] == ' ')
            continue;
        if (tempbuf[i] == '-')
        {
            switch (nTile)
            {
            case 2190:
            case kSBarNumberHealth:
                numTile = kSBarNegative;
                break;
            case 2240:
            case kSBarNumberAmmo:
                numTile = kSBarNegative+1;
                break;
            case kSBarNumberInv:
                numTile = kSBarNegative+2;
                break;
            case kSBarNumberArmor1:
                numTile = kSBarNegative+3;
                break;
            case kSBarNumberArmor2:
                numTile = kSBarNegative+4;
                break;
            case kSBarNumberArmor3:
                numTile = kSBarNegative+5;
                break;
            default: // unknown font tile type, skip drawing minus sign
                continue;
            }
            numScale = nScale/3;
            numY = (y<<16) + (1<<15); // offset to center of number row
        }
        else // regular number
        {
            numTile = nTile+tempbuf[i]-'0';
            numScale = nScale;
            numY = y<<16;
        }
        if ((unsigned int)numTile >= (unsigned int)kMaxTiles)
            continue;
        viewRotateSprite(nStatLayer, x, numY, numScale, 0, numTile, nShade, nPalette, nStat | 10, 0, 0, xdim-1, ydim-1, true);
    }
}

static void TileHGauge(int nTile, int x, int y, int nMult, int nDiv, int nStat, int nScale)
{
    int bx = scale(mulscale16(tilesiz[nTile].x,nScale),nMult,nDiv)+x;
    int sbx;
    switch (nStat&(512+256))
    {
    case 256:
        sbx = mulscale16(bx, xscalecorrect)-1;
        break;
    case 512:
        bx -= 320;
        sbx = xdim+mulscale16(bx, xscalecorrect)-1;
        break;
    default:
        bx -= 160;
        sbx = (xdim>>1)+mulscale16(bx, xscalecorrect)-1;
        break;
    }
    viewRotateSprite(nStatLayer, x<<16, y<<16, nScale, 0, nTile, 0, 0, nStat|90, 0, 0, sbx, ydim-1, true);
}

static const int gPackIcons[kPackMax] = {
    2569, 2564, 2566, 2568, 2560
};

/* The pack icons of the larger status bar sizes (not ported): only the
 * tiles, for viewPrecacheTiles. */
typedef struct PACKICON2 {
    short nTile;
} PACKICON2;
static const PACKICON2 gPackIcons2[kPackMax] = {
    { 519 }, { 830 }, { 760 }, { 839 }, { 827 },
};

UNIT_CODE(gstart) void viewPrecacheTiles(void)
{
    tilePrecacheTile(2173, 0);
    tilePrecacheTile(2200, 0);
    tilePrecacheTile(2201, 0);
    tilePrecacheTile(2202, 0);
    tilePrecacheTile(2207, 0);
    tilePrecacheTile(2208, 0);
    tilePrecacheTile(2209, 0);
    tilePrecacheTile(2229, 0);
    tilePrecacheTile(2260, 0);
    tilePrecacheTile(2559, 0);
    tilePrecacheTile(2169, 0);
    tilePrecacheTile(2578, 0);
    tilePrecacheTile(2586, 0);
    tilePrecacheTile(2602, 0);
    for (int i = 0; i < 10; i++)
    {
        tilePrecacheTile(2190 + i, 0);
        tilePrecacheTile(2230 + i, 0);
        tilePrecacheTile(2240 + i, 0);
        tilePrecacheTile(2250 + i, 0);
        tilePrecacheTile(kSBarNumberHealth + i, 0);
        tilePrecacheTile(kSBarNumberAmmo + i, 0);
        tilePrecacheTile(kSBarNumberInv + i, 0);
        tilePrecacheTile(kSBarNumberArmor1 + i, 0);
        tilePrecacheTile(kSBarNumberArmor2 + i, 0);
        tilePrecacheTile(kSBarNumberArmor3 + i, 0);
    }
    for (int i = 0; i < 6; i++)
    {
        tilePrecacheTile(kSBarNegative + i, 0);
    }
    for (int i = 0; i < kPackMax; i++)
    {
        tilePrecacheTile(gPackIcons[i], 0);
        tilePrecacheTile(gPackIcons2[i].nTile, 0);
    }
    for (int i = 0; i < 6; i++)
    {
        tilePrecacheTile(2220 + i, 0);
        tilePrecacheTile(2552 + i, 0);
    }
}

UNIT_CODE(gstart) void viewKeepTiles(void)
{
    static const short nKeep[] = { 2201, 2173, 2260, 2207, 2208, 2209, kCrosshairTile };
    for (int i = 0; i < ARRAY_SSIZE(nKeep); i++)
        eng_tile_keep(nKeep[i]);
    for (int i = 0; i < 10; i++)
    {
        eng_tile_keep(2190 + i);
        eng_tile_keep(2230 + i);
        eng_tile_keep(2240 + i);
    }
    for (int i = 0; i < 6; i++)
        eng_tile_keep(2220 + i);
    for (int i = 0; i < kPackMax; i++)
        eng_tile_keep(gPackIcons[i]);
}

#define kMaxBurnFlames 9

typedef struct BURNTABLE {
    short nTile;
    unsigned char nStat;
    unsigned char nPal;
    int nScale;
    short nX, nY;
} BURNTABLE;
static const BURNTABLE gBurnTable[kMaxBurnFlames] = {
    {2101, 2, 0, 118784,  10, 220},
    {2101, 2, 0, 110592,  40, 220},
    {2101, 2, 0,  81920,  85, 220},
    {2101, 2, 0,  69632, 120, 220},
    {2101, 2, 0,  61440, 160, 220},
    {2101, 2, 0,  73728, 200, 220},
    {2101, 2, 0,  77824, 235, 220},
    {2101, 2, 0, 110592, 275, 220},
    {2101, 2, 0, 122880, 310, 220}
};

/* The flames' own animation phases (qanimateoffs(nTile, 32768+i)) are not
 * kept: the engine animates a 2D tile with phase 0 (blood-view.md 5.1). The
 * positions are the 4:3 ones (r_usenewaspect's widening is for wide
 * screens). */
static void viewBurnTime(int gScale)
{
    if (!gScale) return;

    for (int i = 0; i < kMaxBurnFlames; i++)
    {
        const BURNTABLE *pBurnTable = &gBurnTable[i];
        const int nTile = gBurnTable[i].nTile;
        int nScale = pBurnTable->nScale;
        if (gScale < 600)
            nScale = scale(nScale, gScale, 600);
        const int nX = pBurnTable->nX<<16;
        viewRotateSprite(ENG_2D_VIEW, nX, pBurnTable->nY<<16, nScale, 0, nTile,
            0, pBurnTable->nPal, pBurnTable->nStat, gViewX0, gViewY0, gViewX1, gViewY1, true);
    }
}

#define kPowerUps 12

/* The reference's nTile member is gPowerUpInfo[n].picnum, read at start-up;
 * C has no such initialiser, so the table names the power-up n. */
static const struct POWERUPDISPLAY {
    int nPowerUp;
    int nScaleRatio;
    int yOffset;
} gPowerups[kPowerUps] = {
    {kPwUpShadowCloak, 26214, 0}, // invisibility
    {kPwUpReflectShots, 26214, 5}, // reflects enemy shots
    {kPwUpDeathMask, 19661, 9}, // invulnerability
    {kPwUpTwoGuns, 16384, 4}, // guns akimbo
    {kPwUpShadowCloakUseless, 26214, 9}, // shadow cloak (does nothing, only appears at near the end of CP04)

    // not in official maps
    {kPwUpFeatherFall, 19661, 7}, // feather fall
    {kPwUpGasMask, 26214, 4}, // gas mask
    {kPwUpDoppleganger, 32768, 5}, // doppelganger
    {kPwUpAsbestArmor, 19661, 9}, // asbestos armor
    {kPwUpGrowShroom, 26214, 4}, // grow shroom
    {kPwUpShrinkShroom, 26214, 4}, // shrink shroom

    {kPwUpDivingSuit, 19661, 9}, // diving suit supply
};

/* The border redraw (viewUpdatePages, view sizes above 3) is not needed. */
static void viewDrawPowerUps(PLAYER* pPlayer)
{
    if (!gPowerupDuration)
        return;

    nStatLayer = ENG_2D_HUD_TOP;
    int nPowerActive[kPowerUps];
    nPowerActive[0] = pPlayer->pwUpTime[kPwUpShadowCloak]; // invisibility
    nPowerActive[1] = pPlayer->pwUpTime[kPwUpReflectShots]; // reflects enemy shots
    nPowerActive[2] = pPlayer->pwUpTime[kPwUpDeathMask]; // invulnerability
    nPowerActive[3] = pPlayer->pwUpTime[kPwUpTwoGuns];// guns akimbo
    nPowerActive[4] = pPlayer->pwUpTime[kPwUpShadowCloakUseless]; // shadow cloak

    // not in official maps
    nPowerActive[5] = pPlayer->pwUpTime[kPwUpFeatherFall]; // feather fall
    nPowerActive[6] = pPlayer->pwUpTime[kPwUpGasMask]; // gas mask
    nPowerActive[7] = pPlayer->pwUpTime[kPwUpDoppleganger]; // doppelganger
    nPowerActive[8] = pPlayer->pwUpTime[kPwUpAsbestArmor]; // asbestos armor
    nPowerActive[9] = pPlayer->pwUpTime[kPwUpGrowShroom]; // grow shroom
    nPowerActive[10] = pPlayer->pwUpTime[kPwUpShrinkShroom]; // shrink shroom

    nPowerActive[11] = pPlayer->isUnderwater && packItemActive(pPlayer, kPackDivingSuit) ? pPlayer->pwUpTime[kPwUpDivingSuit] : 0; // diving suit supply

    int nSortPower[kPowerUps+1];
    unsigned char nSortIndex[kPowerUps+1];
    unsigned char nSortCount = 0;
    for (int i = 0; i < kPowerUps; i++) // sort powerups
    {
        if (!nPowerActive[i])
            continue;
        nSortIndex[nSortCount] = i;
        nSortPower[nSortCount] = nPowerActive[i];
        nSortCount++;
    }
    for (int i = 1; i < nSortCount; i++)
    {
        for (int j = 0; j < nSortCount-i; j++)
        {
            if (nSortPower[j] <= nSortPower[j+1])
                continue;
            nSortPower[kPowerUps] = nSortPower[j];
            nSortPower[j] = nSortPower[j+1];
            nSortPower[j+1] = nSortPower[kPowerUps];
            nSortIndex[kPowerUps] = nSortIndex[j];
            nSortIndex[j] = nSortIndex[j+1];
            nSortIndex[j+1] = nSortIndex[kPowerUps];
        }
    }

    const int nWarning = 5;
    const int x = 15;
    int y = 50;
    /* M7: a split view's list starts higher and is cut to what fits
     * above its status bar. */
    if (n2DLayout == GAME_LAYOUT_HALF)
        y = 20, nSortCount = ClipHigh(nSortCount, 2);
    else if (n2DLayout == GAME_LAYOUT_QUARTER)
        y = 14, nSortCount = ClipHigh(nSortCount, 1);
    for (int i = 0; i < nSortCount; i++)
    {
        const struct POWERUPDISPLAY *pPowerups = &gPowerups[nSortIndex[i]];
        int nTime = nSortPower[i] / 100;
        if (nTime > nWarning || ((int)totalclock & 32))
            DrawStatMaskedSprite(gPowerUpInfo[pPowerups->nPowerUp].picnum, x, y + pPowerups->yOffset, 0, 0, 256, pPowerups->nScaleRatio);
        DrawStatNumber("%d", nTime, kSBarNumberInv, x + 15, y, 0, nTime > nWarning ? 0 : 2, 256, 32768);
        y += 20;
    }
}

/* The border redraw (viewUpdatePages) is not needed. */
static void viewDrawPack(PLAYER *pPlayer, int x, int y)
{
    int packs[kPackMax];
    if (pPlayer->packItemTime)
    {
        int nPacks = 0;
        int width = 0;
        for (int i = 0; i < kPackMax; i++)
        {
            if (pPlayer->packSlots[i].curAmount)
            {
                packs[nPacks++] = i;
                width += tilesiz[gPackIcons[i]].x + 1;
            }
        }
        width /= 2;
        x -= width;
        for (int i = 0; i < nPacks; i++)
        {
            int nPack = packs[i];
            DrawStatSprite(2568, x+1, y-8, 0, 0, 0, 65536);
            DrawStatSprite(2568, x+1, y-6, 0, 0, 0, 65536);
            DrawStatSprite(gPackIcons[nPack], x+1, y+1, 0, 0, 0, 65536);
            if (nPack == pPlayer->packItemId)
                DrawStatMaskedSprite(2559, x+1, y+1, 0, 0, 0, 65536);
            int nShade;
            if (pPlayer->packSlots[nPack].isActive)
                nShade = 4;
            else
                nShade = 24;
            DrawStatNumber("%3d", pPlayer->packSlots[nPack].curAmount, 2250, x-4, y-13, nShade, 0, 0, 65536);
            x += tilesiz[gPackIcons[nPack]].x + 1;
        }
    }
}

static void DrawPackItemInStatusBar(PLAYER *pPlayer, int x, int y, int x2, int y2, int nStat)
{
    if (pPlayer->packItemId < 0) return;

    DrawStatSprite(gPackIcons[pPlayer->packItemId], x, y, 0, 0, nStat, 65536);
    DrawStatNumber("%3d", pPlayer->packSlots[pPlayer->packItemId].curAmount, 2250, x2, y2, 4, 0, nStat, 65536);
}

/* The view size 2 branches of UpdateStatusBar (the multiplayer frag and
 * flag bars: viewDrawMultiplayerHud, viewmp.c). Its `arg`
 * (the frame time) fed only the capture-the-flag HUD. viewDrawStats is
 * not called: the level statistics option (gLevelStats) is off by
 * default. */
static void UpdateStatusBar(void)
{
    PLAYER *pPlayer = gView;
    XSPRITE *pXSprite = pPlayer->pXSprite;

    int nPalette = 0;

    if (gGameOptions.nGameType == kGameTypeTeams)
    {
        if (pPlayer->teamId & 1)
            nPalette = 7;
        else
            nPalette = 10;
    }

    nStatLayer = ENG_2D_HUD_BOTTOM;
    if (gViewSize <= 2)
    {
        if (pPlayer->throwPower && pXSprite->health > 0)
            TileHGauge(2260, 124, 175, pPlayer->throwPower, 65536, 0, 65536);
        else if (n2DLayout != GAME_LAYOUT_QUARTER)
            viewDrawPack(pPlayer, 166, 200-tilesiz[2201].y/2);
    }
    if (gViewSize == 2)
    {
        /* M7: a split view draws the fewest pictures (each 2D call costs
         * 35-70 us on the cart, whatever its size: SplitPerf): no panels
         * behind the numbers; a half view the armour gauges without their
         * numbers and the pack item without its count; a quarter view
         * health, ammunition and the keys (viewDrawQuarterKeys) only. */
        const bool bQuarter = n2DLayout == GAME_LAYOUT_QUARTER;
        const bool bSplit = n2DLayout != GAME_LAYOUT_FULL;
        if (!bSplit)
            DrawStatSprite(2201, 34, 187, 16, nPalette, 256, 65536);
        if (pXSprite->health >= 16 || ((int)totalclock&16) || pXSprite->health == 0)
        {
            DrawStatNumber("%3d", pXSprite->health>>4, 2190, 8, 183, 0, 0, 256, 65536);
        }
        if (pPlayer->curWeapon && pPlayer->weaponAmmo != -1)
        {
            int num = pPlayer->ammoCount[pPlayer->weaponAmmo];
            if (pPlayer->weaponAmmo == 6)
                num /= 10;
            DrawStatNumber("%3d", num, 2240, 42, 183, 0, 0, 256, 65536);
        }
        if (!bSplit)
            DrawStatSprite(2173, 284, 187, 16, nPalette, 512, 65536);
        if (pPlayer->armor[1] && !bQuarter)
        {
            TileHGauge(2207, 250, 175, pPlayer->armor[1], 3200, 512, 65536);
            if (!bSplit)
                DrawStatNumber("%3d", pPlayer->armor[1]>>4, 2230, 255, 178, 0, 0, 512, 65536);
        }
        if (pPlayer->armor[0] && !bQuarter)
        {
            TileHGauge(2209, 250, 183, pPlayer->armor[0], 3200, 512, 65536);
            if (!bSplit)
                DrawStatNumber("%3d", pPlayer->armor[0]>>4, 2230, 255, 186, 0, 0, 512, 65536);
        }
        if (pPlayer->armor[2] && !bQuarter)
        {
            TileHGauge(2208, 250, 191, pPlayer->armor[2], 3200, 512, 65536);
            if (!bSplit)
                DrawStatNumber("%3d", pPlayer->armor[2]>>4, 2230, 255, 194, 0, 0, 512, 65536);
        }
        if (!bSplit)
            DrawPackItemInStatusBar(pPlayer, 286, 186, 302, 183, 512);
        else if (!bQuarter && pPlayer->packItemId >= 0)
            DrawStatSprite(gPackIcons[pPlayer->packItemId], 286, 186, 0, 0, 512, 65536);

        if (gGameOptions.nGameType <= kGameTypeCoop && bQuarter)
            viewDrawQuarterKeys(pPlayer);
        else if (gGameOptions.nGameType <= kGameTypeCoop) // don't show keys for bloodbath/teams as all players have every key
        {
            for (int i = 0; i < 6; i++)
            {
                int nTile = 2220+i;
                int x, nStat = 0;
                int y = 200-6;
                if (i&1)
                {
                    x = 320-(78+(i>>1)*10);
                    nStat |= 512;
                }
                else
                {
                    x = 73+(i>>1)*10;
                    nStat |= 256;
                }
                if (pPlayer->hasKey[i+1])
                    DrawStatSprite(nTile, x, y, 0, 0, nStat, 65536);
            }
        }
        viewDrawPowerUps(pPlayer);
    }
}

/* choke.cpp: CChoke, the choking hand over the view. Init(518, ...) loads
 * QAV 518 at the first Draw instead of at boot (absent from the resources:
 * nothing is drawn), and chokeTimeInit runs then. Draw does not set
 * gFrameClock to totalclock around Play (simulation state): the hand's 35
 * frames have no sound and no trigger, so Play reads no clock. */
typedef struct CHOKE
{
    int nLoaded; /* 0 not tried, 1 loaded, -1 absent */
    QAV qav;
} CHOKE;
static CHOKE gChoke;
/* M7: the hand's own clock per player's view (the QAV is shared). */
static int nChokeDuration[kMaxPlayers], nChokeClock[kMaxPlayers];

static void gChoke_Draw(int nPlayer, int x, int y)
{
    if (!gChoke.nLoaded)
    {
        gChoke.nLoaded = qavLoad(&gChoke.qav, 518) ? 1 : -1;
        if (gChoke.nLoaded > 0)
        {
            gChoke.qav.nSprite = -1;
            for (int i = 0; i < kMaxPlayers; i++)
            {
                nChokeDuration[i] = gChoke.qav.at10;
                nChokeClock[i] = (int)totalclock;
            }
        }
    }
    if (gChoke.nLoaded < 0)
        return;
    QAV *pQav = &gChoke.qav;
    pQav->x = x;
    pQav->y = y;
    int diff = (int)totalclock-nChokeClock[nPlayer];
    nChokeClock[nPlayer] = (int)totalclock;
    nChokeDuration[nPlayer] -= diff;
    if (nChokeDuration[nPlayer] <= 0 || nChokeDuration[nPlayer] > pQav->at10)
        nChokeDuration[nPlayer] = pQav->at10;
    int vdi = pQav->at10-nChokeDuration[nPlayer];
    qavPlay(pQav, vdi-diff, vdi, -1, NULL);
    /* The reference widens the window to the whole screen for the draw:
     * the view window is the whole screen at view size 2 already. */
    qavDraw(pQav, vdi, 10, 0, 0);
}

/* viewInit's FontSet calls: first tile and spacing of fonts 0..4. The
 * retail BLOOD.RFF has no QFN fonts, so the spacing is the call's and every
 * y offset 0. The shareware BLOOD.RFF has QFN 0..4 (the cook builds their
 * tiles); their y offsets are 0 as well, and font 1, the only one drawn
 * here, has spacing 1 as below (fonts 0, 2 and 4 have 255, 0 and 1). */
#define kFontNum 5
static const struct { int tile, space; } gFont[kFontNum] = {
    {4096, 0}, {4192, 1}, {4288, 1}, {4384, 1}, {4480, 0}
};

/* The 2D service draws no alpha: a partial alpha (0 opaque .. 255 gone) is
 * drawn with the translucency levels of stat bits 0 and 5, 1..127 as the
 * more opaque level (1+32), 128..254 as the more transparent one (1). */
void viewDrawText(int nLayer, int nFont, const char *pString, int x, int y, int nShade, int nPalette, int position, char shadow, unsigned int nStat, uint8_t alpha)
{
    if (nFont < 0 || nFont >= kFontNum || !pString) return;
    const int nFirst = gFont[nFont].tile, nSpace = gFont[nFont].space;

    if (alpha >= 255)
        return;
    if (alpha >= 128)
        nStat |= 1;
    else if (alpha > 0)
        nStat |= 1|32;
    if (position)
    {
        const char *s = pString;
        int width = -nSpace;
        while (*s)
        {
            int nTile = ((*s-' ')&127)+nFirst;
            if (tilesiz[nTile].x && tilesiz[nTile].y)
                width += tilesiz[nTile].x+nSpace;
            s++;
        }
        if (position == 1)
            width >>= 1;
        x -= width;
    }
    const char *s = pString;
    while (*s)
    {
        int nTile = ((*s-' ')&127) + nFirst;
        if (tilesiz[nTile].x && tilesiz[nTile].y)
        {
            if (shadow && n2DLayout == GAME_LAYOUT_FULL) /* M7: a split view draws no shadow pass */
            {
                viewRotateSprite(nLayer, (x+1)<<16, (y+1)<<16, 65536, 0, nTile, 127, nPalette, 26|nStat, 0, 0, xdim-1, ydim-1, true);
            }
            viewRotateSprite(nLayer, x<<16, y<<16, 65536, 0, nTile, nShade, nPalette, 26|nStat, 0, 0, xdim-1, ydim-1, true);
            x += tilesiz[nTile].x+nSpace;
        }
        s++;
    }
}

/* The fade times of the classic renderer (1.25 s to 1.5 s of level time);
 * a centred title on the 2D layer's centre anchor (blood-view.md 5.6). */
static void viewDrawMapTitle(void)
{
    if (!gShowMapTitle)
        return;

    int const fadeStartTic = (5*kTicsPerSec)/4;
    int const fadeEndTic = (3*kTicsPerSec)/2;
    if (gLevelTime > fadeEndTic || n2DLayout != GAME_LAYOUT_FULL) /* M7: not in a split view */
        return;
    uint8_t const alpha = (uint8_t)ClipRange((gLevelTime-fadeStartTic)*255/(fadeEndTic-fadeStartTic), 0, 255);

    if (alpha != 255)
    {
        viewDrawText(ENG_2D_HUD_CENTRE, 1, levelGetTitle(), 160, 50, -128, 0, 1, 1, 0, alpha);
    }
}

/* viewDrawScreen after the 3D view, first person (view mode 3, view
 * position 0, the only ones the port has). The crosshair (gAimReticle) is
 * the front end's CROSSHAIR option (eng_crosshair; the engine's default,
 * off, is Blood's), drawn blended at 50% (blood-view.md 5.5); a split view
 * maps it like the weapon. Left out: the crystal ball lens (multiplayer
 * only; needs rendering to a tile), the messages (viewDisplayMessage: the
 * engine draws eng_msg's lines), the aimed player's name (off in the configuration's
 * defaults, and its hit scan writes the game's hit record) and the
 * spectated player's line (no spectators), the frame rate, and the palette
 * choice (UpdateDacs: game_view's palette and tint). M7: the view's
 * player and layout (view->player, view->layout). */
void game_draw_2d(const game_view_t *view)
{
    viewSetView(view->player);
    n2DLayout = ClipRange(view->layout, GAME_LAYOUT_FULL, GAME_LAYOUT_QUARTER);
    const VIEWFRAME *f = &gViewFrame;
    int defaultHoriz = f->nDefaultHoriz;
    int v4c = f->swayX;
    int v48 = f->swayY;
    int zDelta = f->zDelta;
    int nSectnum = f->nSectnum;
    int cX, cY;

    if (eng_crosshair())
    {
        viewRotateSprite(ENG_2D_VIEW|ENG_2D_BLEND50, 160<<16, defaultHoriz<<16, 65536, 0, kCrosshairTile, 0, 0, 2, gViewX0, gViewY0, gViewX1, gViewY1, true);
    }
    cX = (v4c<<8)+(160<<16);
    cY = (v48<<8)+(220<<16)+(zDelta<<9);
    int nShade = sector[nSectnum].floorshade; int nPalette = 0;
    /* the body's sector; the camera's while the body is absent (view.h) */
    int nBodySect = viewBodyPresent(gView) ? gView->pSprite->sectnum : nSectnum;
    if (sector[nBodySect].extra > 0) {
        sectortype *pSector = &sector[nBodySect];
        XSECTOR *pXSector = &xsector[pSector->extra];
        if (pXSector->color)
            nPalette = pSector->floorpal;
    }
    WeaponDraw(gView, nShade, cX, cY, nPalette);
    if (gView->pXSprite->burnTime > 60)
    {
        viewBurnTime(gView->pXSprite->burnTime);
    }
    if (packItemActive(gView, kPackDivingSuit))
    {
        viewRotateSprite(ENG_2D_VIEW, 0, 0, 65536, 0, 2344, 0, 0, 256+18, gViewX0, gViewY0, gViewX1, gViewY1, true);
        viewRotateSprite(ENG_2D_VIEW, 320<<16, 0, 65536, 1024, 2344, 0, 0, 512+22, gViewX0, gViewY0, gViewX1, gViewY1, true);
        viewRotateSprite(ENG_2D_VIEW, 0, 200<<16, 65536, 0, 2344, 0, 0, 256+22, gViewX0, gViewY0, gViewX1, gViewY1, true);
        viewRotateSprite(ENG_2D_VIEW, 320<<16, 200<<16, 65536, 1024, 2344, 0, 0, 512+18, gViewX0, gViewY0, gViewX1, gViewY1, true);
        if (gDetail >= 4)
        {
            viewRotateSprite(ENG_2D_VIEW, 15<<16, 3<<16, 65536, 0, 2346, 32, 0, 256+19, gViewX0, gViewY0, gViewX1, gViewY1, true);
            viewRotateSprite(ENG_2D_VIEW, 212<<16, 77<<16, 65536, 0, 2347, 32, 0, 512+19, gViewX0, gViewY0, gViewX1, gViewY1, true);
        }
    }
    if (powerupCheck(gView, kPwUpAsbestArmor) > 0)
    {
        viewRotateSprite(ENG_2D_VIEW, 0, 200<<16, 65536, 0, 2358, 0, 0, 256+22, gViewX0, gViewY0, gViewX1, gViewY1, true);
        viewRotateSprite(ENG_2D_VIEW, 320<<16, 200<<16, 65536, 1024, 2358, 0, 0, 512+18, gViewX0, gViewY0, gViewX1, gViewY1, true);
    }
    UpdateStatusBar();
    if (gGameOptions.nGameType != kGameTypeSinglePlayer)
        viewDrawMultiplayerHud(); /* code unit mp: loaded in a match */
    if (IsPlayerSprite(gView->pSprite) && (gView->hand == 1))
    {
        int zn = ((gView->zWeapon-gView->zView-(12<<8))>>7)+220;
        gChoke_Draw(gView->nPlayer, 160, zn);
    }
    if (byte_1A76C6)
    {
        nStatLayer = ENG_2D_HUD_TOP;
        DrawStatSprite(2048, xdim-15, 20, 0, 0, 0, 65536);
    }
    viewDrawMapTitle();
    if (gPaused)
    {
        viewDrawText(ENG_2D_HUD_TOP, 1, "PAUSED", 160, 10, 0, 0, 1, 0, 0, 0);
    }
}
