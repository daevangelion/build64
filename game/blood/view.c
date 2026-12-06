/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/view.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "sectorfx.h"
#include "gameutil.h"
#include "globals.h"
#include "trig.h"
#include "view.h"
#include "warp.h"

VIEWMAP gViewMap;
int gViewMode = 3;
int gScreenTilt;
int deliriumTilt, deliriumTurn, deliriumPitch;
int gScreenTiltO, deliriumTurnO, deliriumPitchO;
VIEWFRAME gViewFrame;
/* game_view's last frame and output per player (the camera kept while the
 * body is absent, view.h viewBodyPresent). */
static VIEWFRAME viewFrameLast[kMaxPlayers];
static game_view_t viewLast[kMaxPlayers];
/* config.cpp's defaults (the crosshair option is the front end's:
 * eng_crosshair, game_draw_2d) */
int gViewHBobbing = 1, gViewVBobbing = 1, gSlopeTilting = 0, gCenterHoriz = 0;

void viewSetMessage(const char *pMessage, const int pal, const MESSAGE_PRIORITY priority)
{
    eng_msg(pMessage, pal, priority);
}

void viewSetMessageTo(int nPlayer, const char *pMessage, const int pal, const MESSAGE_PRIORITY priority)
{
    if (nPlayer < 0 || numplayers <= 1)
        eng_msg(pMessage, pal, priority);
    else
        eng_msg_to(nPlayer, pMessage, pal, priority);
}

void viewSetMessageOthers(int nPlayer, const char *pMessage, const int pal, const MESSAGE_PRIORITY priority)
{
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
        if (i != nPlayer)
            eng_msg_to(i, pMessage, pal, priority);
}

/* The delirium roll of each local player's view (M7): the globals hold the
 * values of player nDeliriumView, the table everyone else's. In single
 * player the globals are player 0's throughout. View state only. */
typedef struct DELIRIUMVIEW {
    int tilt, tiltO, dTilt, dTurn, dTurnO, dPitch, dPitchO;
} DELIRIUMVIEW;
static DELIRIUMVIEW gDeliriumView[kMaxPlayers];
static int nDeliriumView;

void viewSelectDelirium(int nPlayer)
{
    if (nPlayer == nDeliriumView)
        return;
    DELIRIUMVIEW *p = &gDeliriumView[nDeliriumView];
    p->tilt = gScreenTilt; p->tiltO = gScreenTiltO; p->dTilt = deliriumTilt;
    p->dTurn = deliriumTurn; p->dTurnO = deliriumTurnO; p->dPitch = deliriumPitch; p->dPitchO = deliriumPitchO;
    p = &gDeliriumView[nPlayer];
    gScreenTilt = p->tilt; gScreenTiltO = p->tiltO; deliriumTilt = p->dTilt;
    deliriumTurn = p->dTurn; deliriumTurnO = p->dTurnO; deliriumPitch = p->dPitch; deliriumPitchO = p->dPitchO;
    nDeliriumView = nPlayer;
}

/* playerResetPowerUps' reset of the delirium roll, for that player's view. */
void viewResetDelirium(int nPlayer)
{
    int nWas = nDeliriumView;
    viewSelectDelirium(nPlayer);
    gScreenTiltO = gScreenTilt = 0;
    deliriumTurnO = deliriumTurn = 0;
    deliriumPitchO = deliriumPitch = 0;
    viewSelectDelirium(nWas);
}

static void viewUpdateDeliriumOf(PLAYER *pView)
{
    gScreenTiltO = gScreenTilt;
    deliriumTurnO = deliriumTurn;
    deliriumPitchO = deliriumPitch;
    int powerCount;
    if ((powerCount = powerupCheck(pView, kPwUpDeliriumShroom)) != 0)
    {
        int tilt1 = 170, tilt2 = 170, pitch = 20;
        int timer = (int)gFrameClock << 1;
        if (powerCount < 512)
        {
            int powerScale = (powerCount<<16) / 512;
            tilt1 = mulscale16(tilt1, powerScale);
            tilt2 = mulscale16(tilt2, powerScale);
            pitch = mulscale16(pitch, powerScale);
        }
        int sin2 = costable[(2*timer-512)&2047] / 2;
        int sin3 = costable[(3*timer-512)&2047] / 2;
        gScreenTilt = mulscale30(sin2+sin3,tilt1);
        int sin4 = costable[(4*timer-512)&2047] / 2;
        deliriumTurn = mulscale30(sin3+sin4,tilt2);
        int sin5 = costable[(5*timer-512)&2047] / 2;
        deliriumPitch = mulscale30(sin4+sin5,pitch);
        return;
    }
    gScreenTilt = ((gScreenTilt+1024)&2047)-1024;
    if (gScreenTilt > 0)
    {
        gScreenTilt -= 8;
        if (gScreenTilt < 0)
            gScreenTilt = 0;
    }
    else if (gScreenTilt < 0)
    {
        gScreenTilt += 8;
        if (gScreenTilt >= 0)
            gScreenTilt = 0;
    }
}

/* The reference updates its one view's roll each tick; here every local
 * player's. */
void viewUpdateDelirium(void)
{
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
    {
        viewSelectDelirium(i);
        viewUpdateDeliriumOf(&gPlayer[i]);
    }
    viewSelectDelirium(gView->nPlayer);
}

int shakeHoriz, shakeAngle, shakeX, shakeY, shakeZ, shakeBobX, shakeBobY;

/* Draws from the view-only generator (qrand) only. ProcessFrame calls it
 * once per tick as the reference does; game_view calls it again for the
 * frame, as viewDrawScreen does, and applies the values. */
void viewUpdateShake(void)
{
    shakeHoriz = 0;
    shakeAngle = 0;
    shakeX = 0;
    shakeY = 0;
    shakeZ = 0;
    shakeBobX = 0;
    shakeBobY = 0;
    if (gView->flickerEffect)
    {
        int nValue = ClipHigh(gView->flickerEffect * 8, 2000);
        shakeHoriz += QRandom2(nValue >> 8);
        shakeAngle += QRandom2(nValue >> 8);
        shakeX += QRandom2(nValue >> 4);
        shakeY += QRandom2(nValue >> 4);
        shakeZ += QRandom2(nValue);
        shakeBobX += QRandom2(nValue);
        shakeBobY += QRandom2(nValue);
    }
    if (gView->quakeEffect)
    {
        int nValue = ClipHigh(gView->quakeEffect * 8, 2000);
        shakeHoriz += QRandom2(nValue >> 8);
        shakeAngle += QRandom2(nValue >> 8);
        shakeX += QRandom2(nValue >> 4);
        shakeY += QRandom2(nValue >> 4);
        shakeZ += QRandom2(nValue);
        shakeBobX += QRandom2(nValue);
        shakeBobY += QRandom2(nValue);
    }
}

/* viewDrawScreen's choice of base palette (blood-view.md 4.2). */
int viewBasePalette(PLAYER *pView)
{
    int nPalette = 0;
    if (powerupCheck(pView, kPwUpDeathMask) > 0) nPalette = 4;
    else if(powerupCheck(pView, kPwUpReflectShots) > 0) nPalette = 1;
    else if (pView->isUnderwater) {
        if (pView->nWaterPal) nPalette = pView->nWaterPal;
        else {
            if (pView->pXSprite->medium == kMediumWater) nPalette = 1;
            else if (pView->pXSprite->medium == kMediumGoo) nPalette = 3;
            else nPalette = 2;
        }
    }
    return nPalette;
}

/* UpdateDacs's tint, as one rectangle blended over the frame (blood-view.md
 * 4.4): the reference adds or subtracts the four terms per palette channel,
 * which a blend cannot do, so the rectangle takes the colour and alpha of
 * the term with the largest alpha; on equal alphas the earlier term of the
 * table (pain, pickup, blind, choke) wins. No term: all zero. */
void viewTint(const PLAYER *pView, uint8_t *pR, uint8_t *pG, uint8_t *pB, uint8_t *pA)
{
    static const uint8_t color[4][3] = { {255, 0, 0}, {255, 255, 0}, {0, 0, 0}, {64, 0, 32} };
    int alpha[4];
    alpha[0] = ClipHigh(6*ClipHigh(pView->painEffect, 85), 255);
    alpha[1] = ClipHigh(2*pView->pickupEffect, 255);
    alpha[2] = ClipHigh(2*pView->blindEffect, 255);
    alpha[3] = ClipHigh(pView->chokeEffect>>4, 255);
    int nTerm = 0;
    for (int i = 1; i < 4; i++)
    {
        if (alpha[i] > alpha[nTerm])
            nTerm = i;
    }
    int nAlpha = ClipLow(alpha[nTerm], 0);
    *pR = nAlpha ? color[nTerm][0] : 0;
    *pG = nAlpha ? color[nTerm][1] : 0;
    *pB = nAlpha ? color[nTerm][2] : 0;
    *pA = (uint8_t)nAlpha;
}

/* viewDrawScreen's camera (view mode 3, first person). Differences from
 * the reference, all display only: the cart presents at the tick rate, so
 * nothing is interpolated between ticks; the non-vanilla view angle and
 * look (gViewAngle, gViewLook) are the float view adjustments the port
 * does not keep, so the player's own angle and horizon are used; the
 * light of missiles and explosions in view (the visibility's `unk` term,
 * which needs the renderer's sectors of the previous frame) is not added.
 * The tilted view (the reference renders into a tile and draws it rotated
 * by gScreenTilt) is `tilt`, a roll of the projection; UpdateDacs's
 * palette and tint are `palette` and the tint rectangle (viewTint).
 * M7: the camera of player `player`'s view (gView until the next tick:
 * the sprite pass and the 2D layer of this view read it). */
void game_view(int32_t player, int32_t layout, game_view_t *out)
{
    viewSetView(player);
    /* the sector lighting of this frame (sectorfx.h), before the world draws */
    SectorLightingApply();
    PLAYER *pView = gView;
    VIEWFRAME *f = &gViewFrame;
    if (!viewBodyPresent(pView))
    {
        *f = viewFrameLast[pView->nPlayer];
        *out = viewLast[pView->nPlayer];
        out->player = pView->nPlayer;
        out->layout = layout;
        return;
    }
    f->nDefaultHoriz = gCenterHoriz ? 100 : 90;
    f->nSmooth = 65536;
    int cX = pView->pSprite->x;
    int cY = pView->pSprite->y;
    int cZ = pView->zView;
    int zDelta = pView->zWeapon-pView->zView-(12<<8);
    fix16_t cA = pView->q16ang;
    fix16_t q16horiz = pView->q16horiz;
    fix16_t q16slopehoriz = pView->q16slopehoriz;
    int v74 = pView->bobWidth;
    int v8c = pView->bobHeight;
    int v4c = pView->swayWidth;
    int v48 = pView->swayHeight;
    int nSectnum = pView->pSprite->sectnum;
    viewUpdateShake();
    q16horiz += fix16_from_int(shakeHoriz);
    cA += fix16_from_int(shakeAngle);
    cX += shakeX;
    cY += shakeY;
    cZ += shakeZ;
    v4c += shakeBobX;
    v48 += shakeBobY;
    q16horiz += fix16_from_int(mulscale30(0x40000000-Cos(pView->tiltEffect<<2), 30));
    if (gViewHBobbing)
    {
        cX -= mulscale30(v74, Sin(fix16_to_int(cA)))>>4;
        cY += mulscale30(v74, Cos(fix16_to_int(cA)))>>4;
    }
    if (gViewVBobbing)
        cZ += v8c;
    if (gSlopeTilting)
        q16horiz += q16slopehoriz;
    cZ += fix16_to_int(q16horiz*10);
    CheckLinkXYZ(&cX, &cY, &cZ, &nSectnum);
    bool bDelirium = powerupCheck(pView, kPwUpDeliriumShroom) > 0;
    if (!bDelirium)
    {
        deliriumTilt = 0;
        deliriumTurn = 0;
        deliriumPitch = 0;
    }
    cA += fix16_from_int(deliriumTurn);
    int32_t vfc, vf8;
    getzsofslope(nSectnum, cX, cY, &vfc, &vf8);
    if ((cZ > vf8-(8<<4)) && (gUpperLink[nSectnum] == -1)) // clamp to floor
    {
        cZ = vf8-(8<<4);
    }
    if ((cZ < vfc+(8<<4)) && (gLowerLink[nSectnum] == -1)) // clamp to ceiling
    {
        cZ = vfc+(8<<4);
    }
    q16horiz = ClipRange(q16horiz, F16(-200), F16(200));

    f->cX = cX;
    f->cY = cY;
    f->cZ = cZ;
    f->cA = fix16_to_int(cA) & kAngMask;
    f->q16horiz = q16horiz;
    f->nSectnum = nSectnum;
    f->swayX = v4c;
    f->swayY = v48;
    f->zDelta = zDelta;

    memset(out, 0, sizeof(*out));
    out->x = cX;
    out->y = cY;
    out->z = cZ;
    out->ang_q16 = cA & 0x7ffffff;
    out->horiz_q16 = q16horiz + fix16_from_int(f->nDefaultHoriz) + fix16_from_int(deliriumPitch);
    out->sect = nSectnum;
    out->visibility = ClipLow(gVisibility - 32*pView->visibility, 0);
    out->clock = gFrameClock;
    out->tilt = gScreenTilt;
    out->palette = viewBasePalette(pView);
    viewTint(pView, &out->tint_r, &out->tint_g, &out->tint_b, &out->tint_a);
    out->player = pView->nPlayer;
    out->layout = layout;
    viewFrameLast[pView->nPlayer] = *f;
    viewLast[pView->nPlayer] = *out;
}

bool viewBodyPresent(const PLAYER *pPlayer)
{
    const spritetype *pSprite = pPlayer->pSprite;
    return pSprite && pSprite->statnum < kMaxStatus && pSprite->sectnum >= 0 && pSprite->sectnum < numsectors;
}

void viewForgetFrames(void)
{
    memset(viewFrameLast, 0, sizeof(viewFrameLast));
    memset(viewLast, 0, sizeof(viewLast));
}

/* The view's player: gView and its delirium roll. A player outside the
 * match is player 0. */
void viewSetView(int nPlayer)
{
    if (nPlayer < 0 || nPlayer >= numplayers)
        nPlayer = 0;
    gView = &gPlayer[nPlayer];
    viewSelectDelirium(nPlayer);
}
