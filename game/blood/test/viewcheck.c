/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/view.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --view (host test code): game_view's palette, tint and tilt
 * and game_draw_2d's layers in scripted situations (harness steps, like
 * --exit's), each value compared with docs/specs/blood-view.md's formulas
 * and worked examples: pain, pickup, blind, the power-up palettes,
 * delirium, shake, under water, goo, drowning, the choking hand, death;
 * every weapon animation's frames through WeaponDraw, the mini HUD's
 * numbers, the messages' pal and priority, the map title; that drawing
 * leaves the simulation's hashes unchanged; and negative controls (a model
 * one tick late, a perturbed run) that must be caught. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "engine/core/sys.h"
#include "common_game.h"
#include "actor.h"
#include "blood.h"
#include "db.h"
#include "endgame.h"
#include "gameutil.h"
#include "globals.h"
#include "levels.h"
#include "player.h"
#include "qav.h"
#include "route.h"
#include "trig.h"
#include "triggers.h"
#include "view.h"
#include "weapon.h"

static int nChecks, nFailed;
static int nPool, nGrowth;

static void Check(bool bPass, const char *pzFormat, ...)
{
    char text[256];
    va_list args;
    va_start(args, pzFormat);
    vsnprintf(text, sizeof(text), pzFormat, args);
    va_end(args);
    nChecks++;
    if (!bPass)
        nFailed++;
    printf("view: %s: %s\n", text, bPass ? "PASS" : "FAIL");
}

/* ---- 2D calls of one draw ---- */
typedef struct { int32_t layer, sx, sy, zoom, angle, picnum, shade, pal, stat; } CALL2D;
static CALL2D calls[4096];
static int nCalls;

static void Hook(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle, int32_t picnum, int32_t shade,
    int32_t pal, int32_t stat)
{
    if (nCalls < (int)ARRAY_SIZE(calls))
    {
        CALL2D c = { layer, sx, sy, zoom, angle, picnum, shade, pal, stat };
        calls[nCalls] = c;
    }
    nCalls++;
}

static void Draw2D(const game_view_t *v)
{
    nCalls = 0;
    host_2d_hook = Hook;
    game_draw_2d(v);
    host_2d_hook = NULL;
}

static int CountLayer(int32_t layer)
{
    int n = 0;
    for (int i = 0; i < nCalls && i < (int)ARRAY_SIZE(calls); i++)
        n += calls[i].layer == layer;
    return n;
}

/* A call of tile `picnum` at whole virtual pixels (x, y) on `layer`. */
static bool Drawn(int32_t layer, int picnum, int x, int y)
{
    for (int i = 0; i < nCalls && i < (int)ARRAY_SIZE(calls); i++)
        if (calls[i].layer == layer && calls[i].picnum == picnum && calls[i].sx == x<<16 && calls[i].sy == y<<16)
            return true;
    return false;
}

static bool DrawnTile(int picnum)
{
    for (int i = 0; i < nCalls && i < (int)ARRAY_SIZE(calls); i++)
        if (calls[i].picnum == picnum)
            return true;
    return false;
}

/* ---- the model: blood-view.md 4.2 and 4.4, written from the spec ---- */
typedef struct { int pain, pickup, blind, choke; } COUNTERS;

static COUNTERS Counters(const PLAYER *p)
{
    COUNTERS c = { p->painEffect, p->pickupEffect, p->blindEffect, p->chokeEffect };
    return c;
}

/* The tint rectangle of 4.4: each term's colour and alpha; the largest
 * alpha, the table's order on equal alphas (PORT.md section 2). */
static void ModelTint(const COUNTERS *c, int *rgba)
{
    const int q = c->pain < 85 ? c->pain : 85;
    const int term[4][4] = {
        { 255, 0, 0, 6*q < 255 ? 6*q : 255 },
        { 255, 255, 0, 2*c->pickup < 255 ? 2*c->pickup : 255 },
        { 0, 0, 0, 2*c->blind < 255 ? 2*c->blind : 255 },
        { 64, 0, 32, (c->choke>>4) < 255 ? (c->choke>>4) : 255 },
    };
    int best = -1;
    for (int i = 0; i < 4; i++)
        if (term[i][3] > 0 && (best < 0 || term[i][3] > term[best][3]))
            best = i;
    for (int k = 0; k < 4; k++)
        rgba[k] = best < 0 ? 0 : term[best][k];
}

static bool TintIs(const game_view_t *v, const int *rgba)
{
    return v->tint_r == rgba[0] && v->tint_g == rgba[1] && v->tint_b == rgba[2] && v->tint_a == rgba[3];
}

/* 4.2: invulnerability 4, reflective shots 1, under water by medium. */
static int ModelPalette(const PLAYER *p)
{
    if (p->pwUpTime[kPwUpDeathMask] > 0)
        return 4;
    if (p->pwUpTime[kPwUpReflectShots] > 0)
        return 1;
    if (p->isUnderwater)
        return p->pXSprite->medium == kMediumWater ? 1 : p->pXSprite->medium == kMediumGoo ? 3 : 2;
    return 0;
}

/* 1.5, while delirious: tilt = ms(30, sin(2T)/2 + sin(3T)/2, 170 k) with
 * T = 2 x game clock at the tick's end (before the clock advanced) and the
 * constant scaled by ms(16, 170, (t << 16) / 512) for time left t < 512. */
static int ModelDeliriumTilt(int nClock, int nLeft)
{
    const int T = nClock<<1;
    const int c = nLeft < 512 ? mulscale16(170, (nLeft<<16)/512) : 170;
    return mulscale30(Sin(2*T)/2 + Sin(3*T)/2, c);
}

/* ---- running ---- */
static PLAYER *p;
static game_view_t view;
static int nTick;

static void Tick(const game_input_t *gi)
{
    game_input_t none;
    memset(&none, 0, sizeof(none));
    game_tick(gi ? gi : &none, 1);
    nTick++;
    game_view(0, GAME_LAYOUT_FULL, &view);
}

static void PrintView(const char *pzPhase)
{
    printf("view: %s tick %d palette %d tint %d,%d,%d,%d tilt %d | pain %d pickup %d blind %d choke %d health %d\n",
        pzPhase, nTick, (int)view.palette, view.tint_r, view.tint_g, view.tint_b, view.tint_a, (int)view.tilt,
        p->painEffect, p->pickupEffect, p->blindEffect, p->chokeEffect, p->pXSprite->health>>4);
}

static void Start(const char *pzMap)
{
    game_map_t map;
    game_new(0, 3);
    host_load_map(pzMap, nPool, nGrowth, &map);
    host_msg_count = 0;
    game_map_start(&map);
    p = &gPlayer[0];
    nTick = 0;
    game_view(0, GAME_LAYOUT_FULL, &view);
}

/* A run of ticks checking palette and tint against the model each tick;
 * also against the model one tick late (the negative control): returns
 * the ticks where the late model differs. */
static int TintRun(const char *pzPhase, int nTicks, bool bPrint, int *pnBad)
{
    int nLate = 0;
    COUNTERS prev = Counters(p);
    for (int i = 0; i < nTicks; i++)
    {
        Tick(NULL);
        COUNTERS now = Counters(p);
        int rgba[4], late[4];
        ModelTint(&now, rgba);
        ModelTint(&prev, late);
        if (!TintIs(&view, rgba) || view.palette != ModelPalette(p))
        {
            (*pnBad)++;
            printf("view: %s tick %d differs: model tint %d,%d,%d,%d palette %d\n", pzPhase, nTick, rgba[0], rgba[1], rgba[2], rgba[3],
                ModelPalette(p));
        }
        nLate += !TintIs(&view, late);
        if (bPrint)
            PrintView(pzPhase);
        prev = now;
    }
    return nLate;
}

/* A point inside sector nSector, 64 units in from a wall's middle. */
static bool PointIn(int nSector, int *px, int *py)
{
    sectortype *s = &sector[nSector];
    long cx = 0, cy = 0;
    for (int i = 0; i < s->wallnum; i++)
        cx += wall[s->wallptr+i].x, cy += wall[s->wallptr+i].y;
    cx /= s->wallnum;
    cy /= s->wallnum;
    if (inside((int32_t)cx, (int32_t)cy, (int16_t)nSector) == 1)
    {
        *px = (int)cx, *py = (int)cy;
        return true;
    }
    for (int i = 0; i < s->wallnum; i++)
    {
        walltype *w = &wall[s->wallptr+i], *w2 = &wall[w->point2];
        int mx = (w->x+w2->x)/2, my = (w->y+w2->y)/2;
        int dx = (int)cx-mx, dy = (int)cy-my;
        int d = ksqrt(dx*dx+dy*dy);
        if (d < 128)
            continue;
        mx += scale(dx, 64, d), my += scale(dy, 64, d);
        if (inside(mx, my, (int16_t)nSector) == 1)
        {
            *px = mx, *py = my;
            return true;
        }
    }
    return false;
}

/* The surface sector of the first water (or goo) link of the loaded map:
 * its floor's link marker (gUpperLink, warp.c CheckLink) has type nMarker
 * (kMarkerUpWater, kMarkerUpGoo: the medium of actormove.c's link case). */
static int SurfaceSector(int nMarker)
{
    for (int i = 0; i < numsectors; i++)
        if (gUpperLink[i] >= 0 && sprite[gUpperLink[i]].type == nMarker)
            return i;
    return -1;
}

/* Harness step: the player just above the surface, falling (it then
 * crosses the link the way a jump into the water does). */
static bool Drop(int nSector)
{
    int x, y;
    if (!PointIn(nSector, &x, &y))
        return false;
    vec3_t pos = { x, y, getflorzofslope((int16_t)nSector, x, y) - (8<<8) };
    setsprite((int16_t)p->nSprite, &pos);
    zvel[p->nSprite] = 0x30000;
    return p->pSprite->sectnum == nSector;
}

/* The first map (BLOOD.RFF's, then the add-on's) with a link of nMarker;
 * nMapsScanned: the maps started to find it. */
static int nMapsScanned;
static bool FindMap(int nMarker, char *pzOut)
{
    static char names[128][16];
    int n = host_map_names(names, 128);
    for (int i = 0; i < n; i++)
    {
        Start(names[i]);
        if (SurfaceSector(nMarker) >= 0)
        {
            strcpy(pzOut, names[i]);
            nMapsScanned = i+1;
            return true;
        }
    }
    nMapsScanned = n;
    return false;
}

static void CheckStart(void)
{
    Start("E1M1");
    Check(!strcmp(host_msg_text, "") && host_msg_pal == 0 && host_msg_priority == MESSAGE_PRIORITY_NORMAL && host_msg_count >= 1,
        "map start clears the messages (viewSetMessage \"\", pal 0, priority NORMAL)");
    int nBad = 0;
    TintRun("start", 10, true, &nBad);
    Check(!nBad && view.palette == 0 && view.tint_a == 0 && view.tilt == 0, "E1M1 start, 10 ticks: palette 0, no tint, tilt 0");
    /* The map title: font 1 (tiles 4192..), centred at (160, 50), with a
     * shadow; the classic renderer's fade from level time 37 to 45. */
    const char *pzTitle = levelGetTitle();
    int nGlyphs = 0;
    for (const char *s = pzTitle; s && *s; s++)
    {
        int t = ((*s-' ')&127)+4192;
        nGlyphs += tilesiz[t].x && tilesiz[t].y;
    }
    Draw2D(&view);
    int nTitle = 0, nTitleStat = -1;
    for (int i = 0; i < nCalls; i++)
        if (calls[i].layer == ENG_2D_HUD_CENTRE && calls[i].picnum >= 4192 && calls[i].picnum < 4288)
            nTitle++, nTitleStat = calls[i].stat;
    Check(pzTitle && nGlyphs > 0 && nTitle == 2*nGlyphs && nTitleStat == 26, "map title \"%s\" at level time %d: %d glyph draws (%d glyphs + shadows), stat 26",
        pzTitle ? pzTitle : "-", gLevelTime, nTitle, nGlyphs);
    while (gLevelTime < 40)
        Tick(NULL);
    Draw2D(&view);
    nTitle = 0;
    for (int i = 0; i < nCalls; i++)
        if (calls[i].layer == ENG_2D_HUD_CENTRE && calls[i].picnum >= 4192 && calls[i].picnum < 4288)
            nTitle++, nTitleStat = calls[i].stat;
    Check(nTitle == 2*nGlyphs && nTitleStat == (26|1|32), "map title at level time 40 (alpha 95): the more opaque translucency (stat %d)", nTitleStat);
    while (gLevelTime < 45)
        Tick(NULL);
    Draw2D(&view);
    nTitle = 0;
    for (int i = 0; i < nCalls; i++)
        nTitle += calls[i].layer == ENG_2D_HUD_CENTRE;
    Check(nTitle == 0, "map title gone at level time 45");
}

static void CheckWorkedExamples(void)
{
    /* 4.2's worked examples as 4.4's rectangles, through viewTint itself. */
    static const struct { int pain, pickup, blind, choke, r, g, b, a; } ex[] = {
        { 40, 0, 0, 0, 255, 0, 0, 240 },
        { 85, 0, 0, 0, 255, 0, 0, 255 },
        { 600, 0, 0, 0, 255, 0, 0, 255 },
        { 0, 30, 0, 0, 255, 255, 0, 60 },
        { 0, 0, 128, 0, 0, 0, 0, 255 },
        { 0, 0, 0, 1200, 64, 0, 32, 75 },
        { 10, 30, 0, 0, 255, 255, 0, 60 },  /* pickup 60 over pain 60: the earlier term wins a tie */
        { 0, 0, 0, 0, 0, 0, 0, 0 },
    };
    PLAYER q = *p;
    for (int i = 0; i < (int)ARRAY_SIZE(ex); i++)
    {
        q.painEffect = ex[i].pain, q.pickupEffect = ex[i].pickup, q.blindEffect = ex[i].blind, q.chokeEffect = ex[i].choke;
        uint8_t r, g, b, a;
        viewTint(&q, &r, &g, &b, &a);
        if (ex[i].pain == 10)
            Check(r == 255 && g == 0 && b == 0 && a == 60, "tie pain 10 (alpha 60) and pickup 30 (alpha 60): pain, the table's first term -> %d,%d,%d,%d",
                r, g, b, a);
        else
            Check(r == ex[i].r && g == ex[i].g && b == ex[i].b && a == ex[i].a, "worked example pain %d pickup %d blind %d choke %d -> %d,%d,%d,%d",
                ex[i].pain, ex[i].pickup, ex[i].blind, ex[i].choke, r, g, b, a);
    }
}

static void CheckPainPickupBlind(void)
{
    int nBad = 0;
    /* Harness step: 62.5 health of damage (pain += damage >> 3, up to 600). */
    actDamageSprite(p->nSprite, p->pSprite, kDamageFall, 1000);
    int nPain0 = p->painEffect;
    int nLate = TintRun("pain", 40, true, &nBad);
    Check(!nBad && nPain0 >= 85 && p->painEffect == 0, "pain from %d: red, alpha min(255, 6 min(pain, 85)) each tick down to 0", nPain0);
    Check(nLate > 0, "negative control: the pain model one tick late differs on %d ticks", nLate);

    nBad = 0;
    uint32_t nMsg = host_msg_count;
    actDropObject(p->pSprite, kItemArmorBasic);
    nLate = TintRun("pickup", 10, true, &nBad);
    Check(!nBad && p->pickupEffect == 0 && view.tint_a == 0, "pickup: yellow, alpha 2 x pickup from 60 down to 0");
    Check(nLate > 0, "negative control: the pickup model one tick late differs on %d ticks", nLate);
    Check(host_msg_count > nMsg && !strncmp(host_msg_text, "Picked up ", 10) && host_msg_pal == 0 && host_msg_priority == MESSAGE_PRIORITY_PICKUP,
        "pickup message \"%s\": pal %d priority %d (0, PICKUP -10)", host_msg_text, (int)host_msg_pal, (int)host_msg_priority);

    nBad = 0;
    p->blindEffect = 128;  /* harness step: a spider's bite */
    TintRun("blind", 34, false, &nBad);
    Check(!nBad && p->blindEffect == 0, "blind 128: black, alpha min(255, 2 x blind) down to 0");

    nBad = 0;
    powerupActivate(p, kPwUpDeathMask);
    TintRun("invulnerable", 3, true, &nBad);
    Check(!nBad && view.palette == 4, "invulnerability: palette 4");
    p->pwUpTime[kPwUpDeathMask] = 0;
    powerupActivate(p, kPwUpReflectShots);
    TintRun("reflect", 3, true, &nBad);
    Check(!nBad && view.palette == 1, "reflective shots: palette 1");
    p->pwUpTime[kPwUpReflectShots] = 0;
    Tick(NULL);
    Check(view.palette == 0, "power-ups over: palette 0");
}

static void CheckMessages(void)
{
    trTextOver(1);
    Check(!strcmp(host_msg_text, "Hit the switch to end the level.") && host_msg_pal == 8 && host_msg_priority == MESSAGE_PRIORITY_INI,
        "INI message 2: \"%s\" pal %d priority %d (8, INI 20)", host_msg_text, (int)host_msg_pal, (int)host_msg_priority);
    gSecretMgr_Found(0);
    Check((!strcmp(host_msg_text, "A secret is revealed.") || !strcmp(host_msg_text, "You found a secret.")) && host_msg_pal == 0
        && host_msg_priority == MESSAGE_PRIORITY_SECRET, "secret: \"%s\" pal %d priority %d (0, SECRET 10)", host_msg_text,
        (int)host_msg_pal, (int)host_msg_priority);
}

static void CheckDelirium(void)
{
    powerupActivate(p, kPwUpDeliriumShroom);
    int nBad = 0, nMax = 0;
    for (int i = 0; i < 30; i++)
    {
        Tick(NULL);
        int t = ModelDeliriumTilt(gFrameClock-kTicsPerFrame, p->pwUpTime[kPwUpDeliriumShroom]);
        if (view.tilt != t)
            nBad++;
        nMax = klabs(view.tilt) > nMax ? klabs(view.tilt) : nMax;
        PrintView("delirium");
    }
    Check(!nBad && nMax > 0 && nMax <= 170, "delirium: tilt = ms(30, sin 2T/2 + sin 3T/2, 170) each tick (largest |tilt| %d)", nMax);
    /* Harness step: the last 40 clock ticks, so k scales the constants. */
    p->pwUpTime[kPwUpDeliriumShroom] = 40;
    nBad = 0;
    int nPrev = 0, nDecay = 0;
    for (int i = 0; i < 40; i++)
    {
        int nLeft = p->pwUpTime[kPwUpDeliriumShroom];
        Tick(NULL);
        PrintView("delirium end");
        if (nLeft > kTicsPerFrame)
        {
            if (view.tilt != ModelDeliriumTilt(gFrameClock-kTicsPerFrame, p->pwUpTime[kPwUpDeliriumShroom]))
                nBad++;
        }
        else if (p->pwUpTime[kPwUpDeliriumShroom] == 0)
        {
            int want = nPrev > 0 ? ClipLow(nPrev-8, 0) : ClipHigh(nPrev+8, 0);
            if (view.tilt != want)
                nBad++;
            nDecay++;
        }
        nPrev = view.tilt;
    }
    Check(!nBad && nDecay > 0 && view.tilt == 0 && deliriumTurn == 0 && deliriumPitch == 0,
        "delirium ending: k = t/512 scaling, then the tilt moves 8 per tick to 0; turn and pitch 0");
}

static void CheckShake(void)
{
    p->quakeEffect = 250;  /* harness step: an earthquake of strength 250 */
    game_view_t base, shaken;
    int nMoved = 0, nOut = 0;
    for (int i = 0; i < 20; i++)
    {
        int nQuake = p->quakeEffect;
        p->quakeEffect = 0;
        game_view(0, GAME_LAYOUT_FULL, &base);
        p->quakeEffect = nQuake;
        game_view(0, GAME_LAYOUT_FULL, &shaken);
        int n = ClipHigh(nQuake*8, 2000);
        int da = ((((shaken.ang_q16 - base.ang_q16)>>16)+1024)&2047)-1024;
        int dh = (shaken.horiz_q16 - base.horiz_q16)>>16;
        nMoved += shaken.x != base.x || shaken.y != base.y || shaken.z != base.z;
        /* x, y: +-(n >> 4); angle and horizon +-(n >> 8); z +-n before the head pivot's 10 x h */
        if (klabs(shaken.x-base.x) > (n>>4)+1 || klabs(shaken.y-base.y) > (n>>4)+1 || klabs(da) > (n>>8)+1 || klabs(dh) > (n>>8)+1
            || klabs(shaken.z-base.z) > n+10*((n>>8)+1))
        {
            nOut++;
            printf("view: shake frame %d quake %d: dx %d dy %d dz %d dang %d dhoriz %d\n", i, nQuake, shaken.x-base.x, shaken.y-base.y,
                shaken.z-base.z, da, dh);
        }
        Tick(NULL);
    }
    Check(nMoved >= 15 && !nOut, "quake 250: the camera shakes on %d of 20 frames, within 1.4's bounds", nMoved);
    p->quakeEffect = 0;
}

static void CheckChokeHand(void)
{
    /* Harness step: a hand holds the player, for one drawn frame. */
    p->hand = 1;
    Draw2D(&view);
    p->hand = 0;
    int zn = ((p->zWeapon-p->zView-(12<<8))>>7)+220;
    Check(Drawn(ENG_2D_VIEW, 2011, 160+9, zn-10) && Drawn(ENG_2D_VIEW, 734, 160-45, zn-59),
        "choking hand: QAV 518 frame 0 (tiles 2011, 734) at origin (160, %d), view layer", zn);
    int nStat = -1;
    for (int i = 0; i < nCalls; i++)
        if (calls[i].picnum == 2011)
            nStat = calls[i].stat;
    Check(nStat == 10, "choking hand: stat 10 (%d)", nStat);
    Draw2D(&view);
    Check(!DrawnTile(2011), "no hand: not drawn");
}

/* Under water in pzMap's first water link, then drowning; then, as a
 * harness step on the swimming player, the other media of 4.2. */
static void CheckWater(const char *pzMap)
{
    const int nMarker = kMarkerUpWater, nPalette = 1;
    const char *pzWhat = "water";
    Start(pzMap);
    int nSector = SurfaceSector(nMarker);
    Check(nSector >= 0 && Drop(nSector), "%s: %s has a surface sector (%d); the player dropped onto it", pzWhat, pzMap, nSector);
    if (nSector < 0)
        return;
    game_input_t dive;
    memset(&dive, 0, sizeof(dive));
    dive.buttons = GAME_IN_CROUCH;  /* swim down */
    int nUnder = 0, nBad = 0;
    for (int i = 0; i < 90 && !nUnder; i++)
    {
        Tick(&dive);
        nUnder = p->isUnderwater;
    }
    for (int i = 0; i < 10; i++)
    {
        Tick(&dive);
        PrintView(pzWhat);
        if (view.palette != ModelPalette(p) || (p->isUnderwater && view.palette != nPalette))
            nBad++;
    }
    Check(nUnder && p->isUnderwater && !nBad && view.palette == nPalette, "%s: under water (medium %d), palette %d", pzWhat,
        p->pXSprite->medium, (int)view.palette);
    if (!p->isUnderwater)
        return;
    /* Harness step: the medium field as goo, then as neither (4.2's case
     * 3), for one frame each. */
    const int nMedium = p->pXSprite->medium;
    p->pXSprite->medium = kMediumGoo;
    game_view(0, GAME_LAYOUT_FULL, &view);
    const int nGooPalette = view.palette;
    p->pXSprite->medium = kMediumNormal;
    game_view(0, GAME_LAYOUT_FULL, &view);
    const int nOtherPalette = view.palette;
    p->pXSprite->medium = nMedium;
    Check(nGooPalette == 3 && nOtherPalette == 2, "under water in goo: palette %d (3); in neither water nor goo: palette %d (2)", nGooPalette,
        nOtherPalette);
    /* Drowning: underwaterTime runs out after 1200 clock ticks, then choke
     * grows by 4 per tick (and draws damage). */
    for (int i = 0; i < 400 && p->isUnderwater && p->underwaterTime; i++)
        Tick(&dive);
    Check(p->isUnderwater && !p->underwaterTime, "drowning: the air ran out under water at tick %d", nTick);
    nBad = 0;
    int nGrowth4 = 0, nChoke = 0, nRun = 0;
    for (int i = 0; i < 240 && p->isUnderwater && p->pXSprite->health > 0; i++)
    {
        int nPrev = p->chokeEffect;
        COUNTERS now;
        Tick(&dive);
        now = Counters(p);
        int rgba[4];
        ModelTint(&now, rgba);
        if (!TintIs(&view, rgba) || view.palette != nPalette)
            nBad++;
        nGrowth4 += p->chokeEffect == nPrev+kTicsPerFrame;
        nChoke += view.tint_r == 64 && view.tint_b == 32;
        nRun++;
        if (i % 8 == 0)
            PrintView("drowning");
    }
    Check(!nBad && nRun >= 30 && nGrowth4 == nRun && nChoke > 0,
        "drowning, %d ticks: choke +4 per tick; the strongest term each tick, choke's (64, 0, 32) on %d ticks; palette %d", nRun, nChoke, nPalette);
}

static void CheckDeath(void)
{
    Start("E1M1");
    for (int i = 0; i < 5; i++)
        Tick(NULL);
    actDamageSprite(p->nSprite, p->pSprite, kDamageBullet, 4000<<4);
    int nBad = 0, nTicks = 0;
    for (int i = 0; i < 45; i++)
    {
        Tick(NULL);
        if (p->pXSprite->health != 0)
            continue;
        nTicks++;
        fix16_t h = mulscale16(0x8000-(Cos(ClipHigh(p->deathTime*8, 1024))>>15), F16(120));
        fix16_t want = ClipRange(h + fix16_from_int(mulscale30(0x40000000-Cos(p->tiltEffect<<2), 30)), F16(-200), F16(200)) + F16(90);
        int32_t c, f;
        getzsofslope((int16_t)view.sect, view.x, view.y, &c, &f);
        if (p->q16horiz != h || view.horiz_q16 != want || view.tilt != 0 || view.z > f-(8<<4) || view.z < c+(8<<4))
            nBad++;
        if (i % 4 == 0)
            printf("view: death tick %d deathTime %d horizon %d (16.16 %d) z %d floor %d tilt %d palette %d\n", nTick, p->deathTime,
                view.horiz_q16>>16, (int)view.horiz_q16, view.z, f, (int)view.tilt, (int)view.palette);
    }
    Check(nTicks > 30 && !nBad, "death: the horizon sweeps to looking up (ms(16, 0x8000 - cos(min(8 t, 1024)) >> 15, 120) + 90), the eye within its sector, no tilt");
    Check(p->deathTime >= 128 && (view.horiz_q16>>16) == 210, "death: after 32 ticks the horizon holds at 90 + 120 (%d)", view.horiz_q16>>16);
    Draw2D(&view);
    Check(p->curWeapon == kWeaponNone && CountLayer(ENG_2D_VIEW) == 0, "death: no weapon layer (%d view-layer draws)", CountLayer(ENG_2D_VIEW));
}

typedef struct { int picnum, x, y, z, stat, shade, pal, angle; } LAYER;

static void ReadLayers(int id, int nFrame, LAYER *l)
{
    uint8_t b[8*24];
    uint32_t n = eng_res_read(ENG_RES_QAV, id, 36u+204u*(uint32_t)nFrame+12u, b, sizeof(b));
    memset(l, 0, 8*sizeof(LAYER));
    if (n != sizeof(b))
        return;
    for (int i = 0; i < 8; i++)
    {
        const uint8_t *q = b+24*i;
        l[i].picnum = (int)(q[0]|q[1]<<8|q[2]<<16|(uint32_t)q[3]<<24);
        l[i].x = (int)(q[4]|q[5]<<8|q[6]<<16|(uint32_t)q[7]<<24);
        l[i].y = (int)(q[8]|q[9]<<8|q[10]<<16|(uint32_t)q[11]<<24);
        l[i].z = (int)(q[12]|q[13]<<8|q[14]<<16|(uint32_t)q[15]<<24);
        l[i].stat = (int)(q[16]|q[17]<<8|q[18]<<16|(uint32_t)q[19]<<24);
        l[i].shade = (signed char)q[20];
        l[i].pal = q[21];
        l[i].angle = q[22]|q[23]<<8;
    }
}

/* 5.4: every frame of every weapon animation through WeaponDraw, at the
 * rest origin (160, 204) and view shade 0, pal 0. */
static void CheckWeapons(void)
{
    Start("E1M1");
    int nIds = 0, nFrames = 0, nLayers = 0, nBad = 0, nEmpty = 0;
    const int qav = p->weaponQav, timer = p->weaponTimer;
    for (int id = 0; id < kQAVEnd; id++)
    {
        QAV *pQAV = weaponQAV[id];
        if (!pQAV)
            continue;
        int nDrawn = 0;
        for (int f = 0; f < pQAV->nFrames; f++)
        {
            LAYER l[8];
            ReadLayers(id, f, l);
            p->weaponQav = id;
            p->weaponTimer = pQAV->at10 - f*pQAV->ticksPerFrame;
            nCalls = 0;
            host_2d_hook = Hook;
            WeaponDraw(p, 0, 160<<16, 204<<16, 0);
            host_2d_hook = NULL;
            int k = 0;
            for (int i = 0; i < 8; i++)
            {
                if (l[i].picnum <= 0)
                    continue;
                int stat = 2|l[i].stat, angle = l[i].angle;
                if (stat & 256)
                    angle = (angle+1024)&2047, stat = (stat&~256)^4;
                const CALL2D *c = k < nCalls ? &calls[k] : NULL;
                if (!c || c->layer != ENG_2D_VIEW || c->picnum != l[i].picnum || c->sx != (160+l[i].x)<<16 || c->sy != (204+l[i].y)<<16
                    || c->zoom != l[i].z || c->angle != angle || c->stat != stat || c->shade != ClipRange(l[i].shade, -128, 127)
                    || c->pal != l[i].pal)
                    nBad++;
                k++;
            }
            if (k != nCalls)
                nBad++;
            nLayers += k;
            nDrawn += k;
            nFrames++;
        }
        nIds++;
        nEmpty += nDrawn == 0;
    }
    p->weaponQav = qav, p->weaponTimer = timer;
    Check(nIds == kQAVEndVanilla && !nBad && !nEmpty, "weapon layer: %d animations (ids 0..124), %d frames, %d layers drawn as stored (tile, offset, zoom, angle, mirror, shade, pal)",
        nIds, nFrames, nLayers);
    /* The idle frame and the invisibility rule (5.4). */
    p->weaponQav = 1, p->weaponTimer = 0, p->pwUpTime[kPwUpShadowCloak] = 1000;
    nCalls = 0;
    host_2d_hook = Hook;
    WeaponDraw(p, 5, 160<<16, 204<<16, 0);
    host_2d_hook = NULL;
    Check(nCalls == 1 && calls[0].picnum == 3222 && calls[0].sx == 159<<16 && calls[0].sy == 184<<16 && calls[0].shade == -128 && (calls[0].stat&1),
        "pitchfork idle (id 1): tile 3222 anchored at (159, 184); invisible: shade -128, translucent");
    p->weaponQav = qav, p->weaponTimer = timer, p->pwUpTime[kPwUpShadowCloak] = 0;
}

/* 5.3: the mini HUD's numbers, armour, keys, the pack item, a power-up. */
static void CheckHud(void)
{
    Start("E1M1");
    Tick(NULL);
    p->pXSprite->health = 77<<4;
    p->curWeapon = kWeaponSprayCan;
    p->weaponAmmo = 6;
    p->ammoCount[6] = 1234;
    p->armor[0] = 50<<4, p->armor[1] = 60<<4, p->armor[2] = 70<<4;
    for (int i = 0; i < 6; i++)
        p->hasKey[i+1] = !(i&1);
    p->packSlots[0].curAmount = 55;
    p->packItemId = 0;
    p->pwUpTime[kPwUpReflectShots] = 1000;
    game_view(0, GAME_LAYOUT_FULL, &view);
    Draw2D(&view);
    const int B = ENG_2D_HUD_BOTTOM;
    const int w1 = tilesiz[2190].x+1, w2 = tilesiz[2240].x+1, w3 = tilesiz[2230].x+1, w4 = tilesiz[2250].x+1;
    Check(Drawn(B, 2201, 34, 187) && Drawn(B, 2173, 284, 187), "mini HUD panels 2201 at (34, 187), 2173 at (284, 187)");
    Check(Drawn(B, 2197, 8+w1, 183) && Drawn(B, 2197, 8+2*w1, 183) && !Drawn(B, 2190, 8, 183), "health 77: \" 77\" in digits 2190 at (8, 183)");
    Check(Drawn(B, 2241, 42, 183) && Drawn(B, 2242, 42+w2, 183) && Drawn(B, 2243, 42+2*w2, 183), "spray ammo 1234 shown /10: \"123\" in digits 2240 at (42, 183)");
    Check(Drawn(B, 2207, 250, 175) && Drawn(B, 2236, 255+w3, 178) && Drawn(B, 2230, 255+2*w3, 178), "body armour 60: gauge 2207 at (250, 175), \" 60\" at (255, 178)");
    Check(Drawn(B, 2209, 250, 183) && Drawn(B, 2235, 255+w3, 186) && Drawn(B, 2230, 255+2*w3, 186), "fire armour 50: gauge 2209 at (250, 183), \" 50\" at (255, 186)");
    Check(Drawn(B, 2208, 250, 191) && Drawn(B, 2237, 255+w3, 194) && Drawn(B, 2230, 255+2*w3, 194), "spirit armour 70: gauge 2208 at (250, 191), \" 70\" at (255, 194)");
    bool bKeys = true;
    for (int i = 0; i < 6; i++)
    {
        int x = (i&1) ? 242-10*(i>>1) : 73+10*(i>>1);
        bKeys = bKeys && Drawn(B, 2220+i, x, 194) == !(i&1);
    }
    Check(bKeys, "keys 1, 3, 5 held: tiles 2220, 2222, 2224 at (73, 194), (83, 194), (93, 194); 2, 4, 6 not drawn");
    Check(Drawn(B, 2569, 286, 186) && Drawn(B, 2255, 302+w4, 183) && Drawn(B, 2255, 302+2*w4, 183), "pack item: medical kit icon 2569 at (286, 186), \" 55\" at (302, 183)");
    Check(Drawn(ENG_2D_HUD_TOP, gPowerUpInfo[kPwUpReflectShots].picnum, 15, 55), "power-up list: reflective shots icon %d at (15, 55)",
        gPowerUpInfo[kPwUpReflectShots].picnum);
    p->pXSprite->health = 8;  /* below 1: blinks with the clock's bit 16 */
    totalclock = 16;
    Draw2D(&view);
    bool bOn = DrawnTile(2190);
    totalclock = 32;
    Draw2D(&view);
    bool bOff = DrawnTile(2190);
    Check(bOn && !bOff, "health below 1 blinks with (clock & 16)");
}

/* The crosshair (blood-view.md 5.5 and its N64 note): with the front
 * end's option on, tile 2319 at (160, 90), zoom 65536, angle 0, shade 0,
 * pal 0, stat 2, blended at 50%, before the weapon; it stays at the
 * default horizon while the player looks up. Off (Blood's default): no
 * draw. Negative control: the same call opaque is not taken for it. */
static bool IsCrosshair(const CALL2D *c)
{
    return c->layer == (ENG_2D_VIEW|ENG_2D_BLEND50) && c->picnum == 2319 && c->sx == 160<<16 && c->sy == 90<<16 &&
        c->zoom == 65536 && c->angle == 0 && c->shade == 0 && c->pal == 0 && c->stat == 2;
}

static void CheckCrosshair(void)
{
    Start("E1M1");
    Tick(NULL);
    host_crosshair = 0;
    Draw2D(&view);
    Check(nCalls > 0 && !DrawnTile(2319), "crosshair off (Blood's default): tile 2319 not drawn (%d calls)", nCalls);
    host_crosshair = 1;
    Draw2D(&view);
    int nMarks = 0;
    for (int i = 0; i < nCalls && i < (int)ARRAY_SIZE(calls); i++)
        nMarks += calls[i].picnum == 2319;
    bool bFirst = nCalls > 1 && IsCrosshair(&calls[0]);
    Check(bFirst && nMarks == 1, "crosshair on: one tile 2319 at (160, 90), zoom 65536, stat 2, ENG_2D_VIEW|ENG_2D_BLEND50, first of %d calls",
        nCalls);
    CALL2D opaque = calls[0];
    opaque.layer = ENG_2D_VIEW;
    Check(bFirst && !IsCrosshair(&opaque), "negative: the same call without ENG_2D_BLEND50 is not the crosshair");
    p->q16horiz = fix16_from_int(-60);
    game_view(0, GAME_LAYOUT_FULL, &view);
    Draw2D(&view);
    Check(nCalls > 0 && IsCrosshair(&calls[0]), "crosshair while looking up (horiz -60): still at (160, 90)");
    host_crosshair = 0;
}

/* One run of CheckHashes in a child process: E1M1, N ticks of scripted
 * play; bDraw: game_view and game_draw_2d every tick, plus the seven
 * view-generator draws of a frame's shake; nPerturb: the tick at which a
 * harness step takes 1 health (-1 none). */
enum { HASH_TICKS = 300 };
static void HashRun(bool bDraw, int nPerturb, uint64_t *pHashes)
{
    Start("E1M1");
    for (int i = 0; i < HASH_TICKS; i++)
    {
        game_input_t gi;
        memset(&gi, 0, sizeof(gi));
        gi.forward = (int16_t)(i < 200 ? 1024 : 0);
        gi.turn = (i % 60) < 20 ? 8<<16 : 0;
        gi.buttons = (i % 50) < 5 ? GAME_IN_FIRE : 0;
        if (i == nPerturb)
            p->pXSprite->health -= 16;
        game_tick(&gi, 1);
        if (bDraw)
        {
            game_view(0, GAME_LAYOUT_FULL, &view);
            Draw2D(&view);
            for (int k = 0; k < 7; k++)
                qrand();
        }
        pHashes[i] = game_state_hash();
    }
}

/* Drawing every frame leaves the simulation's hashes as they are; a
 * perturbed run (negative control) differs. Each run is a child process
 * forked from the same state, as each oracle run is a fresh process. */
static void CheckHashes(void)
{
    enum { N = HASH_TICKS };
    static uint64_t a[N], b[N], c[N];
    uint64_t *runs[3] = { a, b, c };
    for (int r = 0; r < 3; r++)
    {
        int fd[2];
        if (pipe(fd) != 0)
            sys_error("view: pipe");
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            close(fd[0]);
            HashRun(r != 1, r == 2 ? 150 : -1, runs[r]);
            ssize_t nOut = write(fd[1], runs[r], sizeof(a));
            _exit(nOut == (ssize_t)sizeof(a) ? 0 : 1);
        }
        close(fd[1]);
        size_t nGot = 0;
        while (nGot < sizeof(a))
        {
            ssize_t n = read(fd[0], (uint8_t *)runs[r]+nGot, sizeof(a)-nGot);
            if (n <= 0)
                break;
            nGot += (size_t)n;
        }
        close(fd[0]);
        int status;
        waitpid(pid, &status, 0);
        if (nGot != sizeof(a) || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
            memset(runs[r], 0xff-r, sizeof(a));
    }
    int nDiff = 0, nNeg = 0;
    for (int i = 0; i < N; i++)
        nDiff += a[i] != b[i], nNeg += a[i] != c[i];
    Check(!nDiff, "E1M1, %d ticks of play drawn every tick (and 7 view-generator draws) and not drawn: equal state hashes (%d differ)", N, nDiff);
    Check(nNeg > 0, "negative control: health changed at tick 150: %d of %d hashes differ", nNeg, N);
}

int RunViewCheck(const char *pzData, int nPoolArg, int nGrowthArg)
{
    nPool = nPoolArg, nGrowth = nGrowthArg;
    host_open(pzData);
    game_init();
    CheckStart();
    CheckWorkedExamples();
    CheckPainPickupBlind();
    CheckMessages();
    CheckDelirium();
    CheckShake();
    CheckChokeHand();
    char water[16], goo[16];
    bool bWater = FindMap(kMarkerUpWater, water);
    Check(bWater, "a map with water: %s", bWater ? water : "none");
    if (bWater)
        CheckWater(water);
    bool bGoo = FindMap(kMarkerUpGoo, goo);
    printf("view: goo links: %s (%d maps started)\n", bGoo ? goo : "none in any map", nMapsScanned);
    CheckDeath();
    CheckWeapons();
    CheckHud();
    CheckCrosshair();
    CheckHashes();
    printf("view: %d of %d checks PASS\n", nChecks-nFailed, nChecks);
    return nFailed ? 1 : 0;
}
