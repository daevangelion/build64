/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/view.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * M7 (docs/architecture.md D23): the code only a local match runs, in the
 * code unit `mp` (units.def), which StartLevel's unit list names when the
 * game type is not single player (aiUnitsMapStart): the multiplayer HUD
 * (view.cpp viewDrawPlayerFrags, viewDrawPlayerFlags, viewDrawCtfHud, and
 * the quarter view's compact parts) and the match's frag and time limits.
 * Resident code calls in only while a match runs. */
#include "common_game.h"
#include "aiunit.h"
#include "blood.h"
#include "player.h"
#include "view.h"
#include "viewhud.h"

AI_UNIT_ENTRY(mp)

/* The split view's virtual screen (b64/eng.h): HALF 320x100, QUARTER
 * 160x100. */
static int32_t Map2DX(int32_t x, int nShift, int nStat, bool bAnchor)
{
    const int32_t nFull = (320<<16)>>nShift, nWidth = (n2DLayout == GAME_LAYOUT_QUARTER ? 160 : 320)<<16;
    x >>= nShift;
    if (bAnchor && (nStat&256))
        return x;
    if (bAnchor && (nStat&512))
        return nWidth-(nFull-x);
    return x+((nWidth-nFull)>>1);
}

static int32_t Map2DY(int32_t y, int nLayer)
{
    switch (nLayer)
    {
    case ENG_2D_VIEW: return y>>1;
    case ENG_2D_HUD_BOTTOM: return y-(100<<16);
    case ENG_2D_HUD_CENTRE: return y-(50<<16);
    default: return y;
    }
}

bool viewMapSplit(int nLayer, int32_t *pX, int32_t *pY, int32_t *pZoom, int32_t nStat,
    int32_t *pCX1, int32_t *pCY1, int32_t *pCX2, int32_t *pCY2, bool bAnchor)
{
    const int nShift = nLayer == ENG_2D_VIEW ? 1 : 0;
    const int32_t nWidth = n2DLayout == GAME_LAYOUT_QUARTER ? 160 : 320;
    *pX = Map2DX(*pX, nShift, nStat, bAnchor);
    *pY = Map2DY(*pY, nLayer);
    *pZoom >>= nShift;
    int32_t x1 = Map2DX(*pCX1<<16, nShift, nStat, bAnchor)>>16, x2 = (Map2DX((*pCX2+1)<<16, nShift, nStat, bAnchor)>>16)-1;
    int32_t y1 = Map2DY(*pCY1<<16, nLayer)>>16, y2 = (Map2DY((*pCY2+1)<<16, nLayer)>>16)-1;
    *pCX1 = ClipLow(x1, 0);
    *pCX2 = ClipHigh(x2, nWidth-1);
    *pCY1 = ClipLow(y1, 0);
    *pCY2 = ClipHigh(y2, 99);
    return *pCX1 <= *pCX2 && *pCY1 <= *pCY2;
}

/* The name as the reference prints it: upper case, the skill in brackets
 * when it is not the default (2). */
static size_t FormatPlayerName(char *pBuf, int nPlayer)
{
    size_t n = 0;
    for (const char *s = gProfile[nPlayer].name; *s && n < MAXPLAYERNAME; s++)
        pBuf[n++] = (char)(*s >= 'a' && *s <= 'z' ? *s-32 : *s);
    if (gProfile[nPlayer].skill != 2)
    {
        pBuf[n++] = ' ';
        pBuf[n++] = '[';
        n += FormatNumber(pBuf+n, "%d", gProfile[nPlayer].skill);
        pBuf[n++] = ']';
    }
    pBuf[n] = '\0';
    return n;
}

/* viewDrawPlayerSlots and the names of viewDrawPlayerFrags (bFlags 0) or
 * viewDrawPlayerFlags (bFlags 1): a row of 80-column slots (four players
 * fit one row of a full or half view). */
static void viewDrawPlayerRow(bool bFlags)
{
    char buffer[MAXPLAYERNAME+16];
    nStatLayer = ENG_2D_HUD_TOP;
    for (int nRows = (gNetPlayers - 1) / 4; nRows >= 0; nRows--)
        for (int nCol = 0; nCol < 4; nCol++)
            DrawStatSprite(2229, 40 + nCol * 80, 4 + nRows * 9, 16, 0, 0, 65536);
    for (int i = 0, p = connecthead; p >= 0; i++, p = connectpoint2[p])
    {
        int x = 80 * (i & 3);
        int y = 9 * (i / 4);
        int col = gPlayer[p].teamId & 3;
        FormatPlayerName(buffer, p);
        viewDrawText(ENG_2D_HUD_TOP, 4, buffer, x + 4, y + 1, -128, 11 + col, 0, 0, 0, 0);
        if (!bFlags)
        {
            FormatNumber(buffer, "%2d", gPlayer[p].fragCount);
            viewDrawText(ENG_2D_HUD_TOP, 4, buffer, x + 76, y + 1, -128, 11 + col, 2, 0, 0, 0);
            continue;
        }
        x += 76;
        if (gPlayer[p].hasFlag & 2)
        {
            viewDrawText(ENG_2D_HUD_TOP, 4, "F", x, y + 1, -128, 12, 2, 0, 0, 0);
            x -= 6;
        }
        if (gPlayer[p].hasFlag & 1)
            viewDrawText(ENG_2D_HUD_TOP, 4, "F", x, y + 1, -128, 11, 2, 0, 0, 0);
    }
}

/* viewDrawCtfHud on the centre anchor: each base's flag (the view's
 * player carrying it, dropped, or taken) and the team scores. The scores'
 * digits are the pack's (2250: the reference's kSBarNumberInv tiles are
 * not in the game data), drawn without the reference's blink (its timer,
 * gPlayerScoreTicks, is counted down by the reference's drawing; here
 * drawing changes no game state). */
static void viewDrawCtfHud(void)
{
    bool blueFlagTaken = false;
    bool redFlagTaken = false;
    int blueFlagCarrierColor = 0;
    int redFlagCarrierColor = 0;
    for (int p = connecthead; p >= 0; p = connectpoint2[p])
    {
        if ((gPlayer[p].hasFlag & 1) != 0)
        {
            blueFlagTaken = true;
            blueFlagCarrierColor = gPlayer[p].teamId & 3;
        }
        if ((gPlayer[p].hasFlag & 2) != 0)
        {
            redFlagTaken = true;
            redFlagCarrierColor = gPlayer[p].teamId & 3;
        }
    }
    nStatLayer = ENG_2D_HUD_CENTRE;
    bool meHaveBlueFlag = gView->hasFlag & 1;
    DrawStatMaskedSprite(meHaveBlueFlag ? 3558 : 3559, 320, 75, 0, 10, 512, 22938);
    if (gBlueFlagDropped)
        DrawStatMaskedSprite(2332, 305, 83, 0, 10, 512, 65536);
    else if (blueFlagTaken)
        DrawStatMaskedSprite(4097, 307, 77, 0, blueFlagCarrierColor ? 2 : 10, 512, 65536);
    DrawStatNumber("%d", gPlayerScores[0], 2250, 290, 90, 0, 10, 512, 65536);

    bool meHaveRedFlag = gView->hasFlag & 2;
    DrawStatMaskedSprite(meHaveRedFlag ? 3558 : 3559, 320, 110, 0, 2, 512, 22938);
    if (gRedFlagDropped)
        DrawStatMaskedSprite(2332, 305, 117, 0, 2, 512, 65536);
    else if (redFlagTaken)
        DrawStatMaskedSprite(4097, 307, 111, 0, redFlagCarrierColor ? 2 : 10, 512, 65536);
    DrawStatNumber("%d", gPlayerScores[1], 2250, 290, 125, 0, 2, 512, 65536);
}

/* A split view's one line at the top, the fewest pictures (each 2D call
 * costs 35-70 us on the cart: SplitPerf): BloodBath the view's frags in
 * its colour, teams both scores in the team colours (blue left, red right)
 * with an F for a carried flag, co-op nothing. Font 4, as the reference's
 * frag bar; no shadow pass in a split view (viewDrawText). */
static void viewDrawSplitLine(void)
{
    char buffer[16];
    size_t n;
    if (gGameOptions.nGameType == kGameTypeBloodBath)
    {
        FormatNumber(buffer, "%d", gView->fragCount);
        viewDrawText(ENG_2D_HUD_TOP, 4, buffer, 3, 2, -128, 11 + (gView->teamId & 3), 0, 1, 256, 0);
    }
    else if (gGameOptions.nGameType == kGameTypeTeams)
    {
        n = FormatNumber(buffer, "%d", gPlayerScores[0]);
        if (gView->hasFlag & 2)
            buffer[n++] = 'F', buffer[n] = '\0';
        viewDrawText(ENG_2D_HUD_TOP, 4, buffer, 3, 2, -128, 10, 0, 1, 256, 0);
        n = FormatNumber(buffer, "%d", gPlayerScores[1]);
        if (gView->hasFlag & 1)
            buffer[n++] = 'F', buffer[n] = '\0';
        viewDrawText(ENG_2D_HUD_TOP, 4, buffer, 317, 2, -128, 7, 2, 1, 512, 0);
    }
}

void viewDrawQuarterKeys(PLAYER *pPlayer)
{
    for (int i = 0; i < 6; i++)
        if (pPlayer->hasKey[i+1])
            DrawStatSprite(2220+i, 6+i*9, 172, 0, 0, 256, 65536);
}

void viewDrawMultiplayerHud(void)
{
    if (n2DLayout != GAME_LAYOUT_FULL)
    {
        viewDrawSplitLine();
        return;
    }
    if (gGameOptions.nGameType == kGameTypeTeams)
    {
        viewDrawCtfHud();
        viewDrawPlayerRow(true);
    }
    else
        viewDrawPlayerRow(false);
}

void matchCheckEnd(void)
{
    if (gMatchEnd)
        return;
    if (gMatchTimeLimit > 0 && gLevelTime >= gMatchTimeLimit)
        gMatchEnd = true;
    if (gMatchFragLimit <= 0)
        return;
    if (gGameOptions.nGameType == kGameTypeTeams)
    {
        if (gPlayerScores[0] >= gMatchFragLimit || gPlayerScores[1] >= gMatchFragLimit)
            gMatchEnd = true;
        return;
    }
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
        if (gPlayer[i].fragCount >= gMatchFragLimit)
            gMatchEnd = true;
}
