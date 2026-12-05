/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --predict (with --camp, --long or --mp-session): the G1
 * prototype of game/blood/NET.md. Before every tick of a session, for each
 * player, the state is saved (game_save_sink), one tick of that player's
 * movement alone is run on it (Predict: the movement parts of
 * playerProcess, ProcessInput, the player's own sequence and the player's
 * step of actProcessSprites' second dude loop, MoveDude, all with their
 * side effects left out: no trigger, damage, pickup, weapon, sound, effect,
 * event or random draw), the result is kept and the state is loaded back
 * (the state hash must be the one saved). Then the full tick runs with
 * probes on the instrumented game functions (guard.c) and the predicted
 * position, velocity and sector are compared with the full tick's. Each
 * mismatch is put down to the first stage where the two runs part and the
 * game function that changed the player there. The copies of the
 * movement code below are the reference's statements in the reference's
 * order with the side effects removed; a real client would get them from
 * player.c and actormove.c behind a prediction flag (NET.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "common_game.h"
#include "actor.h"
#include "ai.h"
#include "blood.h"
#include "controls.h"
#include "db.h"
#include "eventq.h"
#include "fx.h"
#include "gameutil.h"
#include "globals.h"
#include "player.h"
#include "sectorfx.h"
#include "seq.h"
#include "trig.h"
#include "triggers.h"
#include "view.h"
#include "warp.h"
#include "weapon.h"
#include "predict.h"

/* Not in the headers (triggers.c). */
void TranslateSector(int nSector, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10, int a11, char bAllWalls);
void ZTranslateSector(int nSector, XSECTOR *pXSector, int a3, int a4);
void OperateTeleport(unsigned int nSector, XSECTOR *pXSector);
/* Not in the headers (weapon.c). */
void SpawnBulletEject(PLAYER *pPlayer, int a2, int a3);
void SpawnShellEject(PLAYER *pPlayer, int a2, int a3);

/* ---- the player's state compared, and the move record (G3) ---- */
typedef struct {
    int32_t x, y, z, xv, yv, zv, sect, ang, health, posture;
    uint32_t move; /* hash of the move record */
} PSTATE;

static int MoveRecord(int p, int32_t *w);
enum { kMoveWords = 30 };

static void PState(int p, PSTATE *s)
{
    PLAYER *pPlayer = &gPlayer[p];
    spritetype *pSprite = pPlayer->pSprite;
    int n = pSprite->index;
    s->x = pSprite->x; s->y = pSprite->y; s->z = pSprite->z;
    s->xv = xvel[n]; s->yv = yvel[n]; s->zv = zvel[n];
    s->sect = pSprite->sectnum; s->ang = pSprite->ang;
    s->health = pPlayer->pXSprite ? (int32_t)pPlayer->pXSprite->health : 0;
    s->posture = pPlayer->posture;
    int32_t w[kMoveWords];
    MoveRecord(p, w);
    uint32_t h = 2166136261u;
    for (int i = 0; i < kMoveWords; i++)
        h = (h ^ (uint32_t)w[i]) * 16777619u;
    s->move = h;
}

static int PvsEqual(const PSTATE *a, const PSTATE *b)
{
    return a->x == b->x && a->y == b->y && a->z == b->z && a->xv == b->xv && a->yv == b->yv && a->zv == b->zv
        && a->sect == b->sect;
}

static int PStateEqual(const PSTATE *a, const PSTATE *b)
{
    return PvsEqual(a, b) && a->ang == b->ang && a->health == b->health && a->posture == b->posture
        && a->move == b->move;
}

/* The move record: what Predict reads and writes besides the world tables
 * (the sprite's own fields x, y, z, ang, sectnum, cstat, picnum, repeats,
 * clipdist and flags travel as table fields), 32-bit words. Not in it:
 * restTime (idle sounds only, the server's). */
static int MoveRecord(int p, int32_t *w)
{
    PLAYER *pPlayer = &gPlayer[p];
    spritetype *pSprite = pPlayer->pSprite;
    int n = pSprite->index, nX = pSprite->extra;
    XSPRITE *pXSprite = &xsprite[nX];
    SEQINST *pInst = &siSprite[nX];
    int k = 0;
    w[k++] = xvel[n];
    w[k++] = yvel[n];
    w[k++] = zvel[n];
    w[k++] = (pPlayer->posture&3) | (pPlayer->lifeMode&3)<<2 | (pPlayer->isRunning?1:0)<<4 | (pPlayer->isUnderwater?1:0)<<5
        | (pPlayer->cantJump?1:0)<<6 | (pPlayer->fallScream?1:0)<<7 | (pPlayer->input.keyFlags.lookCenter?1:0)<<8
        | (pPlayer->packSlots[kPackJumpBoots].isActive?1:0)<<9 | (pXSprite->medium&3)<<10 | (pInst->isPlaying?1:0)<<12
        | (pInst->frameIndex&255)<<16 | (pXSprite->height&255)<<24;
    w[k++] = pPlayer->bobPhase;
    w[k++] = pPlayer->bobAmp;
    w[k++] = pPlayer->bobHeight;
    w[k++] = pPlayer->bobWidth;
    w[k++] = pPlayer->swayAmp;
    w[k++] = pPlayer->swayHeight;
    w[k++] = pPlayer->swayWidth;
    w[k++] = pPlayer->zView;
    w[k++] = pPlayer->zViewVel;
    w[k++] = pPlayer->zWeapon;
    w[k++] = pPlayer->zWeaponVel;
    w[k++] = pPlayer->q16look;
    w[k++] = pPlayer->q16horiz;
    w[k++] = pPlayer->q16slopehoriz;
    w[k++] = pPlayer->slope;
    w[k++] = pPlayer->q16ang;
    w[k++] = pPlayer->angold;
    w[k++] = pPlayer->spin;
    w[k++] = pPlayer->deathTime;
    w[k++] = (int32_t)pXSprite->height;
    w[k++] = gSpriteHit[nX].hit;
    w[k++] = gSpriteHit[nX].ceilhit;
    w[k++] = gSpriteHit[nX].florhit;
    w[k++] = pInst->nSeq;
    w[k++] = (uint16_t)pInst->timeCount | (int32_t)pInst->nCallbackID<<16;
    w[k++] = pPlayer->fraggerId;
    return k;
}

/* The HUD record (G4): what game_view, game_draw_2d and the weapon layer
 * read of the viewed player besides the move record, 32-bit words. */
static const int kHudPowerUps[] = {
    kPwUpFeatherFall, kPwUpShadowCloak, kPwUpDeathMask, kPwUpTwoGuns, kPwUpDivingSuit, kPwUpGasMask,
    kPwUpDoppleganger, kPwUpReflectShots, kPwUpBeastVision, kPwUpShadowCloakUseless, kPwUpDeliriumShroom,
    kPwUpGrowShroom, kPwUpShrinkShroom, kPwUpAsbestArmor
};
enum { kHudWords = 41 };
static int HudRecord(int p, int32_t *w)
{
    PLAYER *pPlayer = &gPlayer[p];
    XSPRITE *pXSprite = pPlayer->pXSprite;
    int k = 0;
    w[k++] = (int32_t)pXSprite->health;
    w[k++] = (int32_t)pXSprite->burnTime;
    for (int i = 0; i < 3; i++)
        w[k++] = pPlayer->armor[i];
    for (int i = 0; i < 12; i += 2)
        w[k++] = (pPlayer->ammoCount[i]&0xffff) | pPlayer->ammoCount[i+1]<<16;
    w[k++] = (uint8_t)pPlayer->curWeapon | (pPlayer->weaponAmmo&255)<<8 | (pPlayer->weaponQav&255)<<16 | (pPlayer->weaponState&255)<<24;
    w[k++] = pPlayer->weaponTimer;
    w[k++] = pPlayer->throwPower;
    for (unsigned i = 0; i < sizeof(kHudPowerUps)/sizeof(kHudPowerUps[0]); i++)
        w[k++] = pPlayer->pwUpTime[kHudPowerUps[i]];
    int32_t nActive = 0;
    for (int i = 0; i < kPackMax; i++)
        nActive |= (pPlayer->packSlots[i].isActive?1:0) << i;
    w[k++] = (pPlayer->packSlots[0].curAmount&255) | (pPlayer->packSlots[1].curAmount&255)<<8
        | (pPlayer->packSlots[2].curAmount&255)<<16 | (pPlayer->packSlots[3].curAmount&255)<<24;
    w[k++] = (pPlayer->packSlots[4].curAmount&255) | nActive<<8 | (pPlayer->packItemId&255)<<16;
    w[k++] = pPlayer->packItemTime;
    int32_t nKeys = 0;
    for (int i = 0; i < 8; i++)
        nKeys |= (pPlayer->hasKey[i]?1:0) << i;
    w[k++] = nKeys | (pPlayer->hand?1:0)<<8 | (pPlayer->flashEffect?1:0)<<9 | (pPlayer->teamId&3)<<10
        | (pPlayer->nWaterPal&15)<<12;
    w[k++] = pPlayer->painEffect;
    w[k++] = pPlayer->pickupEffect;
    w[k++] = pPlayer->blindEffect;
    w[k++] = pPlayer->chokeEffect;
    w[k++] = pPlayer->flickerEffect;
    w[k++] = pPlayer->quakeEffect;
    w[k++] = pPlayer->tiltEffect;
    w[k++] = pPlayer->visibility;
    return k;
}

/* ---- the prediction: one tick of one player's movement ---- */

/* The probe's record of a stage of the prediction (A1: after the player's
 * process, B0/B1: around MoveDude). */
static PSTATE predA1, predB0, predB1;
static int bPredMoved;

/* seq.c's frame decoding and UpdateSprite for the player's own instance;
 * no sound, no callback, no active list. */
static int SeqLE16(const uint8_t *p) { return (int16_t)(p[0]|(p[1]<<8)); }
static uint32_t SeqLE32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }

static void PredictSeqUpdate(SEQINST *pInst, int nXSprite)
{
    const uint8_t *pSeq = pInst->pSequence;
    const uint8_t *f = pSeq+16+pInst->frameIndex*8;
    uint32_t a = SeqLE32(f), b = SeqLE32(f+4);
    int nTile = (int)(a&4095) + ((SeqLE16(pSeq+4)&0xff) == 0 ? 0 : (int)((b>>21)&15)<<12);
    int nXRepeat = (a>>16)&255, nYRepeat = (a>>24)&255, nPal = (b>>8)&31;
    spritetype *pSprite = &sprite[xsprite[nXSprite].reference];
    if (pSprite->flags & kPhysGravity)
    {
        if (tilesiz[pSprite->picnum].y != tilesiz[nTile].y || picanm[pSprite->picnum].yofs != picanm[nTile].yofs
            || (nYRepeat && nYRepeat != pSprite->yrepeat))
            pSprite->flags |= kPhysFalling;
    }
    pSprite->picnum = nTile;
    if (nPal)
        pSprite->pal = nPal;
    pSprite->shade = (int8_t)(b&255);
    if (nXRepeat)
        pSprite->xrepeat = nXRepeat;
    if (nYRepeat)
        pSprite->yrepeat = nYRepeat;
#define SETBIT(cond, field, bit) do { if (cond) field |= (bit); else field &= ~(bit); } while (0)
    SETBIT((a>>12)&1, pSprite->cstat, CSTAT_SPRITE_TRANSLUCENT);
    SETBIT((a>>13)&1, pSprite->cstat, CSTAT_SPRITE_TRANSLUCENT_INVERT);
    SETBIT((a>>14)&1, pSprite->cstat, CSTAT_SPRITE_BLOCK);
    SETBIT((a>>15)&1, pSprite->cstat, CSTAT_SPRITE_BLOCK_HITSCAN);
    SETBIT((b>>18)&1, pSprite->cstat, (unsigned short)CSTAT_SPRITE_INVISIBLE);
    SETBIT((b>>16)&1, pSprite->cstat, CSTAT_SPRITE_RESERVED3);
    SETBIT((b>>14)&1, pSprite->flags, kHitagSmoke);
    SETBIT((b>>15)&1, pSprite->flags, kHitagAutoAim);
    SETBIT((b>>19)&1, pSprite->flags, kHitagFlipX);
    SETBIT((b>>20)&1, pSprite->flags, kHitagFlipY);
#undef SETBIT
}

static void PredictSeqSpawn(int nSeq, int nXSprite)
{
    SEQINST *pInst = &siSprite[nXSprite];
    const uint8_t *pSeq = eng_res(ENG_RES_SEQ, nSeq, NULL);
    if (!pSeq)
        return;
    if (pInst->isPlaying && pInst->pSequence == pSeq)
        return;
    pInst->isPlaying = 1;
    pInst->pSequence = pSeq;
    pInst->nSeq = nSeq;
    pInst->nCallbackID = -1;
    pInst->timeCount = (short)SeqLE16(pSeq+8);
    pInst->frameIndex = 0;
    PredictSeqUpdate(pInst, nXSprite);
}

static void PredictSeqProcess(int nXSprite)
{
    SEQINST *pInst = &siSprite[nXSprite];
    if (!pInst->isPlaying || !pInst->pSequence)
        return;
    const uint8_t *pSeq = pInst->pSequence;
    pInst->timeCount -= kTicsPerFrame;
    while (pInst->timeCount < 0)
    {
        pInst->timeCount += SeqLE16(pSeq+8);
        pInst->frameIndex++;
        if (pInst->frameIndex == SeqLE16(pSeq+6))
        {
            if (SeqLE32(pSeq+12) & 1)
                pInst->frameIndex = 0;
            else
            {
                /* the end of a death sequence: the server's (not predicted) */
                pInst->pSequence = NULL;
                pInst->isPlaying = 0;
                break;
            }
        }
        PredictSeqUpdate(pInst, nXSprite);
    }
}

/* game_tick's conversion of a pad input (blood.c ToGINPUT). */
static void GinputOf(const game_input_t *input, GINPUT *pInput)
{
    memset(pInput, 0, sizeof(*pInput));
    pInput->forward = input->forward;
    pInput->strafe = input->strafe;
    pInput->q16turn = input->turn;
    pInput->q16mlook = input->look;
    pInput->buttonFlags.jump = (input->buttons&GAME_IN_JUMP) != 0;
    pInput->buttonFlags.crouch = (input->buttons&GAME_IN_CROUCH) != 0;
    pInput->buttonFlags.shoot = (input->buttons&GAME_IN_FIRE) != 0;
    pInput->buttonFlags.shoot2 = (input->buttons&GAME_IN_ALTFIRE) != 0;
    pInput->buttonFlags.lookUp = (input->buttons&GAME_IN_LOOKUP) != 0;
    pInput->buttonFlags.lookDown = (input->buttons&GAME_IN_LOOKDOWN) != 0;
    pInput->keyFlags.action = (input->buttons&GAME_IN_USE) != 0;
    pInput->keyFlags.prevItem = (input->buttons&GAME_IN_PREVITEM) != 0;
    pInput->keyFlags.nextItem = (input->buttons&GAME_IN_NEXTITEM) != 0;
    pInput->keyFlags.useItem = (input->buttons&GAME_IN_USEITEM) != 0;
    pInput->keyFlags.prevWeapon = (input->buttons&GAME_IN_PREVWEAPON) != 0;
    pInput->keyFlags.nextWeapon = (input->buttons&GAME_IN_NEXTWEAPON) != 0;
    pInput->keyFlags.holsterWeapon = (input->buttons&GAME_IN_HOLSTER) != 0;
    pInput->keyFlags.lookCenter = (input->buttons&GAME_IN_LOOKCENTER) != 0;
    pInput->keyFlags.spin180 = (input->buttons&GAME_IN_SPIN180) != 0;
    pInput->keyFlags.pause = (input->buttons&GAME_IN_PAUSE) != 0;
    pInput->keyFlags.restart = (input->buttons&GAME_IN_RESTART) != 0;
    pInput->keyFlags.lastWeapon = (input->buttons&GAME_IN_LASTWEAPON) != 0;
    pInput->useFlags.useBeastVision = (input->buttons&GAME_IN_BEASTVISION) != 0;
    pInput->useFlags.useCrystalBall = (input->buttons&GAME_IN_CRYSTALBALL) != 0;
    pInput->useFlags.useJumpBoots = (input->buttons&GAME_IN_JUMPBOOTS) != 0;
    pInput->useFlags.useMedKit = (input->buttons&GAME_IN_MEDKIT) != 0;
    pInput->syncFlags.run = (input->buttons&GAME_IN_RUN) != 0;
    pInput->newWeapon = input->weapon;
}

/* ProcessFrame's copy of the tick's input into the player's: the movement
 * fields, the buttons, the latched key flags OR-ed (lookCenter and spin180
 * are the movement's; the rest is consumed by the server's code). */
static void PredictLatchInput(PLAYER *pPlayer, const game_input_t *in)
{
    GINPUT g;
    GinputOf(in, &g);
    pPlayer->input.buttonFlags = g.buttonFlags;
    pPlayer->input.keyFlags.word |= g.keyFlags.word;
    pPlayer->input.forward = g.forward;
    pPlayer->input.q16turn = g.q16turn;
    pPlayer->input.strafe = g.strafe;
    pPlayer->input.q16mlook = g.q16mlook;
}

/* ProcessInput's movement: velocity, angle, jump, posture, look, slope.
 * Left out: WeaponProcess, the action key's scan and triggers, the pack
 * items, holstering, pickups (CheckPickUp), the jump sound, and in death
 * the respawn. */
static void PredictInput(PLAYER *pPlayer)
{
    spritetype *pSprite = pPlayer->pSprite;
    XSPRITE *pXSprite = pPlayer->pXSprite;
    int nSprite = pPlayer->nSprite;
    POSTURE *pPosture = &pPlayer->pPosture[pPlayer->lifeMode][pPlayer->posture];
    GINPUT *pInput = &pPlayer->input;

    pPlayer->isRunning = pInput->syncFlags.run;
    if (pInput->buttonFlags.byte || pInput->forward || pInput->strafe || pInput->q16turn)
        pPlayer->restTime = 0;
    else if (pPlayer->restTime >= 0)
        pPlayer->restTime += kTicsPerFrame;
    if (pXSprite->health == 0)
    {
        char bSeqStat = playerSeqPlaying(pPlayer, 16);
        if (pPlayer->fraggerId != -1)
        {
            pPlayer->angold = pSprite->ang = getangle(sprite[pPlayer->fraggerId].x - pSprite->x, sprite[pPlayer->fraggerId].y - pSprite->y);
            pPlayer->q16ang = fix16_from_int(pSprite->ang);
        }
        pPlayer->deathTime += kTicsPerFrame;
        if (!bSeqStat)
            pPlayer->q16horiz = mulscale16(0x8000-(Cos(ClipHigh(pPlayer->deathTime*8, 1024))>>15), F16(120));
        return;
    }
    if (pPlayer->posture == kPostureSwim)
    {
        int x = Cos(pSprite->ang);
        int y = Sin(pSprite->ang);
        if (pInput->forward)
        {
            int forward = pInput->forward;
            if (forward > 0)
                forward = mulscale8(pPosture->frontAccel, forward);
            else
                forward = mulscale8(pPosture->backAccel, forward);
            xvel[nSprite] += mulscale30(forward, x);
            yvel[nSprite] += mulscale30(forward, y);
        }
        if (pInput->strafe)
        {
            int strafe = pInput->strafe;
            strafe = mulscale8(pPosture->sideAccel, strafe);
            xvel[nSprite] += mulscale30(strafe, y);
            yvel[nSprite] -= mulscale30(strafe, x);
        }
    }
    else if (pXSprite->height < 256)
    {
        int speed = 0x10000;
        if (pXSprite->height > 0)
            speed -= divscale16(pXSprite->height, 256);
        int x = Cos(pSprite->ang);
        int y = Sin(pSprite->ang);
        if (pInput->forward)
        {
            int forward = pInput->forward;
            if (forward > 0)
                forward = mulscale8(pPosture->frontAccel, forward);
            else
                forward = mulscale8(pPosture->backAccel, forward);
            if (pXSprite->height)
                forward = mulscale16(forward, speed);
            xvel[nSprite] += mulscale30(forward, x);
            yvel[nSprite] += mulscale30(forward, y);
        }
        if (pInput->strafe)
        {
            int strafe = pInput->strafe;
            strafe = mulscale8(pPosture->sideAccel, strafe);
            if (pXSprite->height)
                strafe = mulscale16(strafe, speed);
            xvel[nSprite] += mulscale30(strafe, y);
            yvel[nSprite] -= mulscale30(strafe, x);
        }
    }
    if (pInput->q16turn)
        pPlayer->q16ang = (pPlayer->q16ang+pInput->q16turn)&0x7ffffff;
    if (pInput->keyFlags.spin180)
    {
        if (!pPlayer->spin)
            pPlayer->spin = -kAng180;
        pInput->keyFlags.spin180 = 0;
    }
    if (pPlayer->spin < 0)
    {
        const int speed = (pPlayer->posture == kPostureSwim) ? 64 : 128;
        pPlayer->spin = min(pPlayer->spin+speed, 0);
        pPlayer->q16ang += fix16_from_int(speed);
    }
    pPlayer->q16ang = (pPlayer->q16ang+fix16_from_int(pSprite->ang-pPlayer->angold))&0x7ffffff;
    pPlayer->angold = pSprite->ang = fix16_to_int(pPlayer->q16ang);
    if (!pInput->buttonFlags.jump)
        pPlayer->cantJump = 0;
    switch (pPlayer->posture) {
    case kPostureSwim:
        if (pInput->buttonFlags.jump)
            zvel[nSprite] -= pPosture->normalJumpZ;
        if (pInput->buttonFlags.crouch)
            zvel[nSprite] += pPosture->normalJumpZ;
        break;
    case kPostureCrouch:
        if (!pInput->buttonFlags.crouch)
            pPlayer->posture = kPostureStand;
        break;
    default:
        if (!pPlayer->cantJump && pInput->buttonFlags.jump && pXSprite->height == 0) {
            if (packItemActive(pPlayer, kPackJumpBoots)) zvel[nSprite] = pPosture->pwupJumpZ;
            else zvel[nSprite] = pPosture->normalJumpZ;
            pPlayer->cantJump = 1;
        }
        if (pInput->buttonFlags.crouch)
            pPlayer->posture = kPostureCrouch;
        break;
    }
    {
        enum { upAngle = 289, downAngle = -347 };
        enum { kF16LookStepUp = 1262660, kF16LookStepDown = 1516066 };
        if (pInput->keyFlags.lookCenter && !pInput->buttonFlags.lookUp && !pInput->buttonFlags.lookDown)
        {
            if (pPlayer->q16look < 0)
                pPlayer->q16look = fix16_min(pPlayer->q16look+kF16LookStepDown, F16(0));
            if (pPlayer->q16look > 0)
                pPlayer->q16look = fix16_max(pPlayer->q16look-kF16LookStepUp, F16(0));
            if (!pPlayer->q16look)
                pInput->keyFlags.lookCenter = 0;
        }
        else
        {
            if (pInput->buttonFlags.lookUp)
                pPlayer->q16look = fix16_min(pPlayer->q16look+kF16LookStepUp, F16(upAngle));
            if (pInput->buttonFlags.lookDown)
                pPlayer->q16look = fix16_max(pPlayer->q16look-kF16LookStepDown, F16(downAngle));
        }
        pPlayer->q16look = fix16_clamp(pPlayer->q16look+(pInput->q16mlook<<3), F16(downAngle), F16(upAngle));
        pPlayer->q16horiz = trigLookHoriz(pPlayer->q16look);
    }
    int nSector = pSprite->sectnum;
    int florhit = gSpriteHit[pSprite->extra].florhit & 0xc000;
    char va;
    if (pXSprite->height < 16 && (florhit == 0x4000 || florhit == 0))
        va = 1;
    else
        va = 0;
    if (va && (sector[nSector].floorstat&2))
    {
        int z1 = getflorzofslope(nSector, pSprite->x, pSprite->y);
        int x2 = pSprite->x+mulscale30(64, Cos(pSprite->ang));
        int y2 = pSprite->y+mulscale30(64, Sin(pSprite->ang));
        short nSector2 = nSector;
        updatesector(x2, y2, &nSector2);
        if (nSector2 == nSector)
        {
            int z2 = getflorzofslope(nSector2, x2, y2);
            pPlayer->q16slopehoriz = interpolate(pPlayer->q16slopehoriz, fix16_from_int(z1-z2)>>3, 0x4000);
        }
    }
    else
    {
        pPlayer->q16slopehoriz = interpolate(pPlayer->q16slopehoriz, F16(0), 0x4000);
        if (klabs(pPlayer->q16slopehoriz) < 4)
            pPlayer->q16slopehoriz = 0;
    }
    pPlayer->slope = (-fix16_to_int(pPlayer->q16horiz))<<7;
    /* the action key is consumed by the server's ActionScan */
    pInput->keyFlags.action = 0;
}

/* playerProcess without powerupProcess, the crush damage of pushmove, the
 * effect counters (HUD record), the dropped hand, the air supply and the
 * diving suit (server's). */
static void PredictPlayerProcess(PLAYER *pPlayer)
{
    spritetype *pSprite = pPlayer->pSprite;
    int nSprite = pPlayer->nSprite;
    int nXSprite = pSprite->extra;
    XSPRITE *pXSprite = pPlayer->pXSprite;
    POSTURE* pPosture = &pPlayer->pPosture[pPlayer->lifeMode][pPlayer->posture];
    int top, bottom;
    GetSpriteExtents(pSprite, &top, &bottom);
    int dzb = (bottom-pSprite->z)/4;
    int dzt = (pSprite->z-top)/4;
    int dw = pSprite->clipdist<<2;
    if (!gNoClip)
    {
        short nSector = pSprite->sectnum;
        pushmove(&pSprite->x, &pSprite->y, &pSprite->z, &nSector, dw, dzt, dzb, CLIPMASK0);
        if (pSprite->sectnum != nSector)
        {
            if (nSector == -1)
                nSector = pSprite->sectnum;
            ChangeSpriteSect(nSprite, nSector);
        }
    }
    PredictInput(pPlayer);
    int nSpeed = approxDist(xvel[nSprite], yvel[nSprite]);
    pPlayer->zViewVel = interpolate(pPlayer->zViewVel, zvel[nSprite], 0x7000);
    int dz = pPlayer->pSprite->z-pPosture->eyeAboveZ-pPlayer->zView;
    if (dz > 0)
        pPlayer->zViewVel += mulscale16(dz<<8, 0xa000);
    else
        pPlayer->zViewVel += mulscale16(dz<<8, 0x1800);
    pPlayer->zView += pPlayer->zViewVel>>8;
    pPlayer->zWeaponVel = interpolate(pPlayer->zWeaponVel, zvel[nSprite], 0x5000);
    dz = pPlayer->pSprite->z-pPosture->weaponAboveZ-pPlayer->zWeapon;
    if (dz > 0)
        pPlayer->zWeaponVel += mulscale16(dz<<8, 0x8000);
    else
        pPlayer->zWeaponVel += mulscale16(dz<<8, 0xc00);
    pPlayer->zWeapon += pPlayer->zWeaponVel>>8;
    pPlayer->bobPhase = ClipLow(pPlayer->bobPhase-kTicsPerFrame, 0);
    nSpeed >>= 16;
    if (pPlayer->posture == kPostureSwim)
    {
        pPlayer->bobAmp = (pPlayer->bobAmp+17)&2047;
        pPlayer->swayAmp = (pPlayer->swayAmp+17)&2047;
        pPlayer->bobHeight = mulscale30(pPosture->bobV*10, Sin(pPlayer->bobAmp*2));
        pPlayer->bobWidth = mulscale30(pPosture->bobH*pPlayer->bobPhase, Sin(pPlayer->bobAmp-256));
        pPlayer->swayHeight = mulscale30(pPosture->swayV*pPlayer->bobPhase, Sin(pPlayer->swayAmp*2));
        pPlayer->swayWidth = mulscale30(pPosture->swayH*pPlayer->bobPhase, Sin(pPlayer->swayAmp-0x155));
    }
    else
    {
        if (pXSprite->height < 256)
        {
            pPlayer->bobAmp = (pPlayer->bobAmp+pPosture->pace[pPlayer->isRunning]*4) & 2047;
            pPlayer->swayAmp = (pPlayer->swayAmp+(pPosture->pace[pPlayer->isRunning]*4)/2) & 2047;
            if (pPlayer->isRunning)
            {
                if (pPlayer->bobPhase < 60)
                    pPlayer->bobPhase = ClipHigh(pPlayer->bobPhase+nSpeed, 60);
            }
            else
            {
                if (pPlayer->bobPhase < 30)
                    pPlayer->bobPhase = ClipHigh(pPlayer->bobPhase+nSpeed, 30);
            }
        }
        pPlayer->bobHeight = mulscale30(pPosture->bobV*pPlayer->bobPhase, Sin(pPlayer->bobAmp*2));
        pPlayer->bobWidth = mulscale30(pPosture->bobH*pPlayer->bobPhase, Sin(pPlayer->bobAmp-256));
        pPlayer->swayHeight = mulscale30(pPosture->swayV*pPlayer->bobPhase, Sin(pPlayer->swayAmp*2));
        pPlayer->swayWidth = mulscale30(pPosture->swayH*pPlayer->bobPhase, Sin(pPlayer->swayAmp-0x155));
    }
    if (!pXSprite->health)
        return;
    pPlayer->isUnderwater = 0;
    if (pPlayer->posture == kPostureSwim)
    {
        pPlayer->isUnderwater = 1;
        int nSector = pSprite->sectnum;
        int nLink = gLowerLink[nSector];
        if (nLink > 0 && (sprite[nLink].type == kMarkerLowGoo || sprite[nLink].type == kMarkerLowWater))
        {
            if (getceilzofslope(nSector, pSprite->x, pSprite->y) > pPlayer->zView)
                pPlayer->isUnderwater = 0;
        }
    }
    int nType = kDudePlayer1-kDudeBase;
    switch (pPlayer->posture)
    {
    case kPostureSwim:
        PredictSeqSpawn(dudeInfo[nType].seqStartID+9, nXSprite);
        break;
    case kPostureCrouch:
        PredictSeqSpawn(dudeInfo[nType].seqStartID+10, nXSprite);
        break;
    default:
        if (!nSpeed)
            PredictSeqSpawn(dudeInfo[nType].seqStartID, nXSprite);
        else
            PredictSeqSpawn(dudeInfo[nType].seqStartID+8, nXSprite);
        break;
    }
}

/* MoveDude for a player without its side effects: no damage, no impact of
 * a missile, no touch, push, enter or exit trigger, no sound, no listener
 * update, no bubble callback, no splash effect. The wall bounce, the link
 * crossing, the landing's bounce and the drag stay. */
static void PredictMoveDude(spritetype *pSprite)
{
    int nXSprite = pSprite->extra;
    XSPRITE *pXSprite = &xsprite[nXSprite];
    int nSprite = pSprite->index;
    PLAYER *pPlayer = &gPlayer[pSprite->type-kDudePlayer1];
    int top, bottom;
    GetSpriteExtents(pSprite, &top, &bottom);
    int bz = (bottom-pSprite->z)/4;
    int tz = (pSprite->z-top)/4;
    int wd = pSprite->clipdist<<2;
    int nSector = pSprite->sectnum;
    if (xvel[nSprite] || yvel[nSprite])
    {
        if (gNoClip)
        {
            pSprite->x += xvel[nSprite]>>12;
            pSprite->y += yvel[nSprite]>>12;
            if (!FindSector(pSprite->x, pSprite->y, &nSector))
                nSector = pSprite->sectnum;
        }
        else
        {
            short bakCstat = pSprite->cstat;
            pSprite->cstat &= ~257;
            gSpriteHit[nXSprite].hit = ClipMove((int*)&pSprite->x, (int*)&pSprite->y, (int*)&pSprite->z, &nSector, xvel[nSprite]>>12, yvel[nSprite]>>12, wd, tz, bz, CLIPMASK0);
            if (nSector == -1)
                nSector = pSprite->sectnum;
            if (sector[nSector].type >= kSectorPath && sector[nSector].type <= kSectorRotate)
            {
                short nSector2 = nSector;
                pushmove(&pSprite->x, &pSprite->y, &pSprite->z, &nSector2, wd, tz, bz, CLIPMASK0);
                if (nSector2 != -1)
                    nSector = nSector2;
            }
            pSprite->cstat = bakCstat;
        }
        if ((gSpriteHit[nXSprite].hit&0xc000) == 0x8000)
            actWallBounceVector((int*)&xvel[nSprite], (int*)&yvel[nSprite], gSpriteHit[nXSprite].hit&0x3fff, 0);
    }
    else
        FindSectorZ(pSprite->x, pSprite->y, pSprite->z, &nSector);
    if (pSprite->sectnum != nSector)
    {
        ChangeSpriteSect(nSprite, nSector);
        nSector = pSprite->sectnum;
    }
    char bUnderwater = 0;
    char bDepth = 0;
    if (sector[nSector].extra > 0)
    {
        XSECTOR *pXSector = &xsector[sector[nSector].extra];
        if (pXSector->Underwater)
            bUnderwater = 1;
        if (pXSector->Depth)
            bDepth = 1;
    }
    int nUpperLink = gUpperLink[nSector];
    int nLowerLink = gLowerLink[nSector];
    if (nUpperLink >= 0 && (sprite[nUpperLink].type == kMarkerUpWater || sprite[nUpperLink].type == kMarkerUpGoo))
        bDepth = 1;
    if (nLowerLink >= 0 && (sprite[nLowerLink].type == kMarkerLowWater || sprite[nLowerLink].type == kMarkerLowGoo))
        bDepth = 1;
    wd += 16;
    if (zvel[nSprite])
        pSprite->z += zvel[nSprite]>>8;
    int ceilZ, ceilHit, floorZ, floorHit;
    GetZRange(pSprite, &ceilZ, &ceilHit, &floorZ, &floorHit, wd, CLIPMASK0, PARALLAXCLIP_CEILING|PARALLAXCLIP_FLOOR);
    GetSpriteExtents(pSprite, &top, &bottom);
    if (pSprite->flags & 2)
    {
        int vc = 58254;
        if (bDepth)
        {
            if (bUnderwater)
            {
                int cz = getceilzofslope(nSector, pSprite->x, pSprite->y);
                if (cz > top)
                    vc += ((bottom-cz)*-80099) / NonZeroDivisor(bottom-top, "predict buoyancy ceiling");
                else
                    vc = 0;
            }
            else
            {
                int fz = getflorzofslope(nSector, pSprite->x, pSprite->y);
                if (fz < bottom)
                    vc += ((bottom-fz)*-80099) / NonZeroDivisor(bottom-top, "predict buoyancy floor");
            }
        }
        else
        {
            if (bUnderwater)
                vc = 0;
            else if (bottom >= floorZ)
                vc =  0;
        }
        if (vc)
        {
            pSprite->z += ((vc*4)/2)>>8;
            zvel[nSprite] += vc;
        }
    }
    if (zvel[nSprite] > 0x155555 && !pPlayer->fallScream && pXSprite->height > 0 && pXSprite->health > 0)
        pPlayer->fallScream = 1;
    vec3_t const oldpos = pSprite->xyz;
    int nLink = CheckLink(pSprite);
    if (nLink)
    {
        GetZRange(pSprite, &ceilZ, &ceilHit, &floorZ, &floorHit, wd, CLIPMASK0, PARALLAXCLIP_CEILING|PARALLAXCLIP_FLOOR);
        playerCorrectInertia(pPlayer, &oldpos);
        switch (nLink) {
        case kMarkerLowWater:
        case kMarkerLowGoo:
            pXSprite->medium = kMediumNormal;
            pPlayer->posture = kPostureStand;
            pPlayer->bubbleTime = 0;
            if (!pPlayer->cantJump && pPlayer->input.buttonFlags.jump) {
                zvel[nSprite] = -0x6aaaa;
                pPlayer->cantJump = 1;
            }
            break;
        case kMarkerUpWater:
        case kMarkerUpGoo:
            pXSprite->medium = nLink == kMarkerUpGoo ? kMediumGoo : kMediumWater;
            pPlayer->posture = kPostureSwim;
            pXSprite->burnTime = 0;
            pPlayer->bubbleTime = klabs(zvel[nSprite]) >> 12;
            break;
        }
    }
    GetSpriteExtents(pSprite, &top, &bottom);
    if (bottom >= floorZ)
    {
        int floorZ2 = floorZ;
        int floorHit2 = floorHit;
        GetZRange(pSprite, &ceilZ, &ceilHit, &floorZ, &floorHit, pSprite->clipdist<<2, CLIPMASK0, PARALLAXCLIP_CEILING|PARALLAXCLIP_FLOOR);
        if (bottom <= floorZ && pSprite->z - floorZ2 < bz)
        {
            floorZ = floorZ2;
            floorHit = floorHit2;
        }
    }
    if (floorZ <= bottom)
    {
        gSpriteHit[nXSprite].florhit = floorHit;
        pSprite->z += floorZ-bottom;
        int v30 = zvel[nSprite]-velFloor[pSprite->sectnum];
        if (v30 > 0)
        {
            actFloorBounceVector((int*)&xvel[nSprite], (int*)&yvel[nSprite], (int*)&v30, pSprite->sectnum, 0);
            pPlayer->fallScream = 0;
            zvel[nSprite] = v30;
            if (klabs(zvel[nSprite]) < 0x10000)
            {
                zvel[nSprite] = velFloor[pSprite->sectnum];
                pSprite->flags &= ~4;
            }
            else
                pSprite->flags |= 4;
        }
        else if (zvel[nSprite] == 0)
            pSprite->flags &= ~4;
    }
    else
    {
        gSpriteHit[nXSprite].florhit = 0;
        if (pSprite->flags&2)
            pSprite->flags |= 4;
    }
    if (top <= ceilZ)
    {
        gSpriteHit[nXSprite].ceilhit = ceilHit;
        pSprite->z += ClipLow(ceilZ-top, 0);
        if (zvel[nSprite] <= 0 && (pSprite->flags&4))
            zvel[nSprite] = mulscale16(-zvel[nSprite], 0x2000);
    }
    else
        gSpriteHit[nXSprite].ceilhit = 0;
    GetSpriteExtents(pSprite,&top,&bottom);
    pXSprite->height = ClipLow(floorZ-bottom, 0)>>8;
    if (xvel[nSprite] || yvel[nSprite])
    {
        if ((floorHit & 0xc000) == 0xc000)
        {
            int nHitSprite = floorHit & 0x3fff;
            if ((sprite[nHitSprite].cstat & 0x30) == 0)
            {
                xvel[nSprite] += mulscale2(4, pSprite->x - sprite[nHitSprite].x);
                yvel[nSprite] += mulscale2(4, pSprite->y - sprite[nHitSprite].y);
                return;
            }
        }
        int nXSector = sector[pSprite->sectnum].extra;
        if (nXSector > 0 && xsector[nXSector].Underwater)
            return;
        if (pXSprite->height >= 0x100)
            return;
        int nDrag = gDudeDrag;
        if (pXSprite->height > 0)
            nDrag -= scale(gDudeDrag, pXSprite->height, 0x100);
        xvel[nSprite] -= mulscale16r(xvel[nSprite], nDrag);
        yvel[nSprite] -= mulscale16r(yvel[nSprite], nDrag);
        if (approxDist(xvel[nSprite], yvel[nSprite]) < 0x1000)
            xvel[nSprite] = yvel[nSprite] = 0;
    }
}

/* One tick of player p's movement (the proposed game_net_predict). */
static void Predict(int p, const game_input_t *in)
{
    PLAYER *pPlayer = &gPlayer[p];
    PredictLatchInput(pPlayer, in);
    PredictPlayerProcess(pPlayer);
    PState(p, &predA1);
    spritetype *pSprite = pPlayer->pSprite;
    int nSprite = pSprite->index;
    if (pSprite->extra > 0)
        PredictSeqProcess(pSprite->extra);
    /* actProcessSprites' second dude loop, the player's step */
    int nSector = pSprite->sectnum;
    int nXSector = sector[nSector].extra;
    XSECTOR *pXSector = nXSector > 0 ? &xsector[nXSector] : NULL;
    if (pXSector)
    {
        int top, bottom;
        GetSpriteExtents(pSprite, &top, &bottom);
        if (getflorzofslope(nSector, pSprite->x, pSprite->y) <= bottom)
        {
            int angle = pXSector->panAngle;
            int speed = 0;
            if (pXSector->panAlways || pXSector->state || pXSector->busy)
            {
                speed = pXSector->panVel << 9;
                if (!pXSector->panAlways && pXSector->busy)
                    speed = mulscale16(speed, pXSector->busy);
            }
            if (sector[nSector].floorstat&64)
                angle = (angle+GetWallAngle(sector[nSector].wallptr)+512)&2047;
            xvel[nSprite] += mulscale30(speed, Cos(angle));
            yvel[nSprite] += mulscale30(speed, Sin(angle));
        }
    }
    if (pXSector && pXSector->Underwater)
        actAirDrag(pSprite, 5376);
    else
        actAirDrag(pSprite, 128);
    PState(p, &predB0);
    bPredMoved = 0;
    if ((pSprite->flags&4) || xvel[nSprite] || yvel[nSprite] || zvel[nSprite] ||
        velFloor[pSprite->sectnum] || velCeil[pSprite->sectnum])
    {
        PredictMoveDude(pSprite);
        bPredMoved = 1;
    }
    PState(p, &predB1);
}

/* ---- probes on the full tick (guard.c's instrumentation) ---- */
typedef struct { void *fn; const char *name; int bContainer; } WATCH;
static WATCH watch[] = {
    { (void *)playerProcess, "playerProcess", 1 },
    { (void *)MoveDude, "MoveDude", 1 },
    { (void *)trProcessBusy, "trProcessBusy (sector movers: lifts, doors)", 1 },
    { (void *)evProcess, "evProcess (timed events and callbacks)", 1 },
    { (void *)seqProcess, "seqProcess (animation)", 1 },
    { (void *)DoSectorPanning, "DoSectorPanning", 1 },
    { (void *)actProcessSprites, "actProcessSprites", 1 },
    { (void *)aiProcessDudes, "aiProcessDudes (enemy AI)", 1 },
    { (void *)actPostProcess, "actPostProcess (posted deletions/status changes)", 1 },
    { (void *)gFX_fxProcess, "fxProcess (effects)", 1 },
    { (void *)powerupProcess, "powerupProcess", 0 },
    { (void *)WeaponProcess, "WeaponProcess", 0 },
    { (void *)CheckPickUp, "CheckPickUp (pickups)", 0 },
    { (void *)packUseItem, "packUseItem", 0 },
    { (void *)playerStart, "playerStart (respawn)", 0 },
    { (void *)ConcussSprite, "ConcussSprite (explosion push)", 0 },
    { (void *)actDamageSprite, "actDamageSprite (damage)", 0 },
    { (void *)actKillDude, "actKillDude (death)", 0 },
    { (void *)actImpactMissile, "actImpactMissile (missile hit)", 0 },
    { (void *)actFireVector, "actFireVector (hitscan hit)", 0 },
    { (void *)ProcessTouchObjects, "ProcessTouchObjects (touch)", 0 },
    { (void *)actKickObject, "actKickObject", 0 },
    { (void *)trTriggerSector, "trTriggerSector (sector trigger)", 0 },
    { (void *)trTriggerSprite, "trTriggerSprite (sprite trigger)", 0 },
    { (void *)trTriggerWall, "trTriggerWall (wall trigger)", 0 },
    { (void *)TranslateSector, "TranslateSector (moving sector, xy)", 0 },
    { (void *)ZTranslateSector, "ZTranslateSector (lift/door z)", 0 },
    { (void *)OperateTeleport, "OperateTeleport (teleport)", 0 },
    { (void *)SpawnBulletEject, "SpawnBulletEject (cartridge: resets zView)", 0 },
    { (void *)SpawnShellEject, "SpawnShellEject (shell: resets zView)", 0 },
};
enum { kWatch = sizeof(watch)/sizeof(watch[0]), kWatchPlayerProcess = 0, kWatchMoveDude = 1 };

enum { kMaxEvents = 64, kStack = 64 };
typedef struct { int nWatch, nSeq, nDepth; } PEVENT;
typedef struct {
    PSTATE s0, a1, b0, b1, f, pred, predA1, predB0, predB1;
    int32_t moveF[kMoveWords], movePred[kMoveWords];
    int nA1Seq, nB0Seq, nB1Seq, bMoved, bOwnMove, nMoveOrdinal;
    PEVENT events[kMaxEvents];
    int nEvents;
    /* world differences at the player's MoveDude (against the tick's start) */
    int bGeom, bSprite, bVelFloor, bSectorState;
    /* the recheck: PredictMoveDude from the server's state at the entry of
     * the player's MoveDude (captured in a rerun of the tick) */
    int bRecheck;
} PTICK;

static PTICK tick[GAME_PLAYERS_MAX];
static int nPlayers;
static int bProbing;
static int nSeqCounter, nProcessSeen, nMoveDudeCalls;
static struct { int nWatch, nEntrySeq, nOrdinal; PSTATE s[GAME_PLAYERS_MAX]; } stack[kStack];
static int nStack;
/* capture mode (the rerun): at MoveDude call number nCapture[p] the state
 * is saved into pCapture[p] */
static int bCapturing, nCapture[GAME_PLAYERS_MAX];
static uint8_t *pCapture[GAME_PLAYERS_MAX];
static uint32_t nCaptureBytes[GAME_PLAYERS_MAX];
/* the world at the tick's start, for the differences */
static sectortype *pSector0;
static walltype *pWall0;
static spritetype *pSprite0;
static int32_t *pVelFloor0, *pVelCeil0;
static uint32_t *pXSecState0;

/* Every instrumented call comes through here: an open-addressed table. */
enum { kWatchHash = 512 };
static signed char watchHash[kWatchHash];
static int bWatchHash;

static unsigned WatchSlot(void *fn)
{
    uintptr_t a = (uintptr_t)fn;
    return (unsigned)((a >> 4) ^ (a >> 13)) & (kWatchHash-1);
}

static int WatchIndex(void *fn)
{
    if (!bWatchHash)
    {
        memset(watchHash, -1, sizeof(watchHash));
        for (int i = 0; i < kWatch; i++)
        {
            unsigned s = WatchSlot(watch[i].fn);
            while (watchHash[s] >= 0)
                s = (s+1) & (kWatchHash-1);
            watchHash[s] = (signed char)i;
        }
        bWatchHash = 1;
    }
    for (unsigned s = WatchSlot(fn); watchHash[s] >= 0; s = (s+1) & (kWatchHash-1))
        if (watch[(int)watchHash[s]].fn == fn)
            return watchHash[s];
    return -1;
}

/* Changes since the tick's start near player p's position: sector heights,
 * slopes and stats and wall points and stats within nReach of it; sprites
 * that block (now or then) within nReach; the floor velocity and the busy
 * state of the player's sector. */
static void WorldDiff(int p, PTICK *t)
{
    spritetype *pSprite = gPlayer[p].pSprite;
    const int nReach = 2048;
    int px = pSprite->x, py = pSprite->y;
    for (int i = 0; i < numsectors; i++)
    {
        const sectortype *a = &sector[i], *b = &pSector0[i];
        if (a->floorz == b->floorz && a->ceilingz == b->ceilingz && a->floorheinum == b->floorheinum
            && a->ceilingheinum == b->ceilingheinum && a->floorstat == b->floorstat && a->ceilingstat == b->ceilingstat)
        {
            int bWalls = 0;
            for (int j = a->wallptr; j < a->wallptr+a->wallnum; j++)
                if (wall[j].x != pWall0[j].x || wall[j].y != pWall0[j].y || wall[j].cstat != pWall0[j].cstat)
                    bWalls = 1;
            if (!bWalls)
                continue;
        }
        for (int j = a->wallptr; j < a->wallptr+a->wallnum; j++)
        {
            if (klabs(wall[j].x-px) < nReach+1024 && klabs(wall[j].y-py) < nReach+1024)
            {
                t->bGeom = 1;
                break;
            }
        }
    }
    for (int i = 0; i < kMaxSprites; i++)
    {
        const spritetype *a = &sprite[i], *b = &pSprite0[i];
        if (i == pSprite->index)
            continue;
        if (a->x == b->x && a->y == b->y && a->z == b->z && a->cstat == b->cstat && a->picnum == b->picnum
            && a->xrepeat == b->xrepeat && a->yrepeat == b->yrepeat && a->clipdist == b->clipdist
            && a->sectnum == b->sectnum && a->statnum == b->statnum)
            continue;
        if (!((a->statnum < kMaxStatus && (a->cstat & 257)) || (b->statnum < kMaxStatus && (b->cstat & 257))))
            continue;
        if ((klabs(a->x-px) < nReach && klabs(a->y-py) < nReach) || (klabs(b->x-px) < nReach && klabs(b->y-py) < nReach))
            t->bSprite = 1;
    }
    int nSector = pSprite->sectnum;
    if (velFloor[nSector] != pVelFloor0[nSector] || velCeil[nSector] != pVelCeil0[nSector])
        t->bVelFloor = 1;
    int nXSector = sector[nSector].extra;
    if (nXSector > 0 && ((uint32_t)xsector[nXSector].busy | (uint32_t)xsector[nXSector].state<<17) != pXSecState0[nSector])
        t->bSectorState = 1;
}

static uint8_t *pSinkBuffer;
static uint32_t nSinkBytes, nSinkCapacity;
static void BufferSink(const uint8_t *pBytes, uint32_t nCount, void *pCtx)
{
    (void)pCtx;
    if (nSinkBytes+nCount <= nSinkCapacity)
        memcpy(pSinkBuffer+nSinkBytes, pBytes, nCount);
    nSinkBytes += nCount;
}

/* game_save_sink into pBuffer (nCapacity bytes): its size. */
static uint32_t SaveInto(uint8_t *pBuffer, uint32_t nCapacity)
{
    pSinkBuffer = pBuffer;
    nSinkCapacity = nCapacity;
    nSinkBytes = 0;
    game_save_sink(BufferSink, NULL);
    if (nSinkBytes > nCapacity)
    {
        fprintf(stderr, "predict: save of %u bytes over the buffer\n", (unsigned)nSinkBytes);
        exit(2);
    }
    return nSinkBytes;
}

static void ProbeEnter(void *fn)
{
    if (bCapturing)
    {
        if (fn != (void *)MoveDude)
            return;
        nMoveDudeCalls++;
        for (int p = 0; p < nPlayers; p++)
        {
            if (nCapture[p] == nMoveDudeCalls)
            {
                bCapturing = 0;
                nCaptureBytes[p] = SaveInto(pCapture[p], 1u<<21);
                bCapturing = 1;
            }
        }
        return;
    }
    if (!bProbing)
        return;
    int w = WatchIndex(fn);
    if (w < 0 || nStack >= kStack)
        return;
    if (w == kWatchMoveDude)
        nMoveDudeCalls++;
    stack[nStack].nWatch = w;
    stack[nStack].nEntrySeq = nSeqCounter;
    stack[nStack].nOrdinal = nMoveDudeCalls;
    for (int p = 0; p < nPlayers; p++)
        PState(p, &stack[nStack].s[p]);
    nStack++;
}

static void ProbeExit(void *fn)
{
    if (!bProbing)
        return;
    if (!nStack || watch[stack[nStack-1].nWatch].fn != fn)
        return;
    nStack--;
    int w = stack[nStack].nWatch;
    int nSeq = ++nSeqCounter;
    if (w == kWatchPlayerProcess)
    {
        int p = nProcessSeen++;
        if (p < nPlayers)
        {
            PState(p, &tick[p].a1);
            tick[p].nA1Seq = nSeq;
        }
        return;
    }
    int nChanged = 0, nWho = -1;
    for (int p = 0; p < nPlayers; p++)
    {
        PSTATE now;
        PState(p, &now);
        if (!PStateEqual(&now, &stack[nStack].s[p]))
            nChanged++, nWho = p;
    }
    if (w == kWatchMoveDude && nChanged == 1 && !tick[nWho].bOwnMove)
    {
        /* the player's own MoveDude: events inside it are numbered between
         * its entry and its exit; the world differences are taken now (the
         * move itself changes only the player) */
        PTICK *t = &tick[nWho];
        t->bOwnMove = 1;
        t->b0 = stack[nStack].s[nWho];
        PState(nWho, &t->b1);
        t->nB0Seq = stack[nStack].nEntrySeq;
        t->nB1Seq = nSeq;
        t->nMoveOrdinal = stack[nStack].nOrdinal;
        WorldDiff(nWho, t);
        return;
    }
    for (int p = 0; p < nPlayers; p++)
    {
        PSTATE now;
        PState(p, &now);
        if (PStateEqual(&now, &stack[nStack].s[p]))
            continue;
        PTICK *t = &tick[p];
        if (t->nEvents < kMaxEvents)
            t->events[t->nEvents++] = (PEVENT){ w, nSeq, nStack };
    }
}

/* ---- per-session tallies ---- */
enum { kStage1, kStage2, kStage3, kStage4, kStages };
static const char *const stageName[kStages] = {
    "input phase (playerProcess)", "between (before the player's MoveDude)", "MoveDude", "after MoveDude"
};
enum { kMaxCauses = 96 };
typedef struct { char label[256]; int n, nMaxXY, nMaxZ; long nSumXY; } CAUSE;
static CAUSE causes[kMaxCauses];
static int nCauses;
static long nTicks, nPvs, nPvsAng, nMove, nMoveWhenPvs, nAlive;
static long nMoveChangedWords, nHudChangedWords, nTickRecords;
static int nMaxMoveChanged, nMaxHudChanged;
static long hudHist[kHudWords+1], moveHist[kMoveWords+1];
static int nMaxStep, nMaxClipStep, nMaxZStep, nMaxJump;
static int32_t prevMove[GAME_PLAYERS_MAX][kMoveWords], prevHud[GAME_PLAYERS_MAX][kHudWords];
static int bHavePrev;
static uint8_t *pSaveBuffer;
static uint32_t nSaveCapacity = 1u<<21, nSaveBytes;
static const game_input_t *pTickInput;
int bPredictApi;
static long nApiTicks, nApiAgree, nApiSounds0, nApiOrigins, nApiFirstTicks, nApiSounds1;
static long nTickCount;

/* nXY, nZ: the predicted position's error against the full tick's. */
static void Tally(const char *pzLabel, int nXY, int nZ)
{
    int i = 0;
    while (i < nCauses && strcmp(causes[i].label, pzLabel))
        i++;
    if (i == nCauses)
    {
        if (nCauses == kMaxCauses)
            return;
        memset(&causes[i], 0, sizeof(causes[i]));
        snprintf(causes[i].label, sizeof(causes[i].label), "%s", pzLabel);
        nCauses++;
    }
    causes[i].n++;
    causes[i].nSumXY += nXY;
    causes[i].nMaxXY = max(causes[i].nMaxXY, nXY);
    causes[i].nMaxZ = max(causes[i].nMaxZ, nZ);
}

static void SaveSink(const uint8_t *pBytes, uint32_t nCount, void *pCtx)
{
    (void)pCtx;
    if (nSaveBytes+nCount <= nSaveCapacity)
        memcpy(pSaveBuffer+nSaveBytes, pBytes, nCount);
    nSaveBytes += nCount;
}

void PredictBefore(const game_input_t *input, int nCount)
{
    if (!pSaveBuffer)
    {
        pSaveBuffer = malloc(nSaveCapacity);
        pSector0 = malloc(sizeof(sectortype)*kMaxSectors);
        pWall0 = malloc(sizeof(walltype)*kMaxWalls);
        pSprite0 = malloc(sizeof(spritetype)*kMaxSprites);
        pVelFloor0 = malloc(sizeof(int32_t)*kMaxSectors);
        pVelCeil0 = malloc(sizeof(int32_t)*kMaxSectors);
        pXSecState0 = malloc(sizeof(uint32_t)*kMaxSectors);
        host_probe_enter = ProbeEnter;
        host_probe_exit = ProbeExit;
    }
    nPlayers = nCount;
    pTickInput = input;
    memcpy(pSector0, sector, sizeof(sectortype)*numsectors);
    memcpy(pWall0, wall, sizeof(walltype)*numwalls);
    memcpy(pSprite0, sprite, sizeof(spritetype)*kMaxSprites);
    for (int i = 0; i < numsectors; i++)
    {
        pVelFloor0[i] = velFloor[i];
        pVelCeil0[i] = velCeil[i];
        int n = sector[i].extra;
        pXSecState0[i] = n > 0 ? ((uint32_t)xsector[n].busy | (uint32_t)xsector[n].state<<17) : 0;
    }
    memset(tick, 0, sizeof(tick));
    nSaveBytes = 0;
    uint64_t h0 = game_state_hash();
    game_save_sink(SaveSink, NULL);
    if (nSaveBytes > nSaveCapacity)
    {
        fprintf(stderr, "predict: save of %u bytes over the buffer\n", (unsigned)nSaveBytes);
        exit(2);
    }
    for (int p = 0; p < nPlayers; p++)
    {
        PTICK *t = &tick[p];
        PState(p, &t->s0);
        Predict(p, &input[p]);
        PState(p, &t->pred);
        t->predA1 = predA1; t->predB0 = predB0; t->predB1 = predB1;
        t->bMoved = bPredMoved;
        MoveRecord(p, t->movePred);
        if (game_load(pSaveBuffer, nSaveBytes) != 0 || game_state_hash() != h0)
        {
            fprintf(stderr, "predict: the state loaded back after the prediction differs\n");
            exit(2);
        }
        if (!bPredictApi)
            continue;
        /* the same tick through the interface: no sound (first 0), no
         * origin, the prototype's result; it replaces the prototype's in the
         * tallies */
        uint32_t nSnd = host_snd_requests;
        uint32_t nOrigin = host_net_origin_calls[0]+host_net_origin_calls[1]+host_net_origin_calls[2];
        game_net_predict(p, &input[p], 0);
        nApiSounds0 += host_snd_requests != nSnd;
        nApiOrigins += host_net_origin_calls[0]+host_net_origin_calls[1]+host_net_origin_calls[2] != nOrigin;
        PSTATE api;
        PState(p, &api);
        nApiTicks++;
        if (PStateEqual(&api, &t->pred))
            nApiAgree++;
        else if (host_verbose)
            printf("predict-api: p%d differs from the prototype: api %d,%d,%d v %d,%d,%d proto %d,%d,%d v %d,%d,%d\n", p,
                api.x, api.y, api.z, api.xv, api.yv, api.zv, t->pred.x, t->pred.y, t->pred.z, t->pred.xv, t->pred.yv, t->pred.zv);
        t->pred = api;
        MoveRecord(p, t->movePred);
        if (game_load(pSaveBuffer, nSaveBytes) != 0 || game_state_hash() != h0)
        {
            fprintf(stderr, "predict: the state loaded back after game_net_predict differs\n");
            exit(2);
        }
        if (nTickCount % 50 == 0)
        {
            /* first 1: the movement's sounds are made (counted) */
            nSnd = host_snd_requests;
            game_net_predict(p, &input[p], 1);
            nApiFirstTicks++;
            nApiSounds1 += host_snd_requests-nSnd;
            if (game_load(pSaveBuffer, nSaveBytes) != 0 || game_state_hash() != h0)
                exit(2);
        }
    }
    nSeqCounter = nProcessSeen = nStack = nMoveDudeCalls = 0;
    bProbing = 1;
}

static int StepOf(const PSTATE *a, const PSTATE *b)
{
    return approxDist(a->x-b->x, a->y-b->y);
}

/* The recheck's counters: PredictMoveDude run from the server's own state
 * at the entry of the player's MoveDude equals the server's MoveDude
 * (bRecheck 1), differs (2), or the rerun did not reproduce the entry
 * state (3). */
static long nRecheck[4], nRecheckControl[4];

/* game_tick without the session's gifts (the rerun only captures states;
 * the run goes on from the saved state after the real tick). */
static void RerunTick(const game_input_t *input, int nCount)
{
    viewSetView(myconnectindex);
    memset(gInput, 0, sizeof(gInput[0])*kMaxPlayers);
    for (int i = 0; i < nCount && i < numplayers; i++)
        GinputOf(&input[i], &gInput[i]);
    totalclock = gFrameClock;
    ProcessFrame();
    if (gGameOptions.nGameType >= kGameTypeBloodBath)
        matchCheckEnd();
}

static int RecordEqual(const PSTATE *a, const PSTATE *b)
{
    return PvsEqual(a, b) && a->move == b->move;
}

/* For the players with bWho set: rerun the tick from its start, save the
 * state at the entry of the player's MoveDude, load it, run PredictMoveDude
 * and compare with the server's exit state; then load the state after the
 * real tick back. */
static void Recheck(const int *bWho)
{
    static uint8_t *pAfter;
    const uint32_t nCap = 1u<<21;
    if (!pAfter)
    {
        pAfter = malloc(nCap);
        for (int p = 0; p < GAME_PLAYERS_MAX; p++)
            pCapture[p] = malloc(nCap);
    }
    uint64_t hAfter = game_state_hash();
    uint32_t nAfter = SaveInto(pAfter, nCap);
    if (game_load(pSaveBuffer, nSaveBytes) != 0)
        exit(2);
    for (int p = 0; p < nPlayers; p++)
    {
        nCapture[p] = bWho[p] ? tick[p].nMoveOrdinal : 0;
        nCaptureBytes[p] = 0;
    }
    nMoveDudeCalls = 0;
    bCapturing = 1;
    RerunTick(pTickInput, nPlayers);
    bCapturing = 0;
    for (int p = 0; p < nPlayers; p++)
    {
        if (!bWho[p])
            continue;
        PTICK *t = &tick[p];
        if (!nCaptureBytes[p] || game_load(pCapture[p], nCaptureBytes[p]) != 0)
        {
            t->bRecheck = 3;
            continue;
        }
        PSTATE b0, b1;
        PState(p, &b0);
        if (!RecordEqual(&b0, &t->b0))
        {
            t->bRecheck = 3;
            continue;
        }
        PredictMoveDude(gPlayer[p].pSprite);
        PState(p, &b1);
        t->bRecheck = RecordEqual(&b1, &t->b1) ? 1 : 2;
    }
    if (game_load(pAfter, nAfter) != 0 || game_state_hash() != hAfter)
    {
        fprintf(stderr, "predict: the state after the tick did not load back\n");
        exit(2);
    }
}

void PredictAfter(void)
{
    bProbing = 0;
    char label[200];
    int bWho[GAME_PLAYERS_MAX] = { 0 }, bAny = 0;
    int nStageOf[GAME_PLAYERS_MAX], bPvsOf[GAME_PLAYERS_MAX], bMoveOf[GAME_PLAYERS_MAX];
    nTickCount++;
    for (int p = 0; p < nPlayers; p++)
    {
        PTICK *t = &tick[p];
        PState(p, &t->f);
        MoveRecord(p, t->moveF);
        if (!t->bOwnMove)
        {
            /* no MoveDude of the player changed it: compare after the tick */
            t->b0 = t->b1 = t->f;
            t->nB0Seq = t->nB1Seq = 0x7fffffff;
        }
        bPvsOf[p] = PvsEqual(&t->pred, &t->f);
        bMoveOf[p] = !memcmp(t->moveF, t->movePred, sizeof(t->moveF));
        /* the first stage where the runs part: position, velocity and
         * sector, or (those equal) the move record */
        int (*eq)(const PSTATE *, const PSTATE *) = bPvsOf[p] ? RecordEqual : PvsEqual;
        if (bPvsOf[p] && bMoveOf[p])
            nStageOf[p] = -1;
        else if (!eq(&t->a1, &t->predA1))
            nStageOf[p] = kStage1;
        else if (!eq(&t->b0, &t->predB0))
            nStageOf[p] = kStage2;
        else if (!eq(&t->b1, &t->predB1))
            nStageOf[p] = kStage3;
        else
            nStageOf[p] = kStage4;
        /* the recheck: every stage-3 mismatch, and as a control every 16th
         * tick's exact moves */
        if (t->bOwnMove && (nStageOf[p] == kStage3 || (nStageOf[p] < 0 && nTickCount % 16 == 0)))
            bWho[p] = 1, bAny = 1;
    }
    if (bAny)
        Recheck(bWho);
    for (int p = 0; p < nPlayers; p++)
    {
        PTICK *t = &tick[p];
        nTicks++;
        int bAlive = t->s0.health > 0 && t->f.health > 0;
        nAlive += bAlive;
        int bPvs = bPvsOf[p];
        nPvs += bPvs;
        nPvsAng += bPvs && t->pred.ang == t->f.ang;
        int bMove = bMoveOf[p];
        nMove += bMove;
        nMoveWhenPvs += bPvs && bMove;
        /* G2: the step of the full tick */
        int nStep = StepOf(&t->f, &t->s0);
        if (nStep > 4096)
            nMaxJump = max(nMaxJump, nStep);
        else
            nMaxStep = max(nMaxStep, nStep);
        nMaxClipStep = max(nMaxClipStep, approxDist(t->b0.xv>>12, t->b0.yv>>12));
        nMaxZStep = max(nMaxZStep, klabs(t->f.z-t->s0.z));
        /* G3/G4: changed words per tick */
        int32_t hud[kHudWords];
        HudRecord(p, hud);
        if (bHavePrev)
        {
            int nm = 0, nh = 0;
            for (int i = 0; i < kMoveWords; i++)
                nm += t->moveF[i] != prevMove[p][i];
            for (int i = 0; i < kHudWords; i++)
                nh += hud[i] != prevHud[p][i];
            nMoveChangedWords += nm;
            nHudChangedWords += nh;
            nTickRecords++;
            nMaxMoveChanged = max(nMaxMoveChanged, nm);
            nMaxHudChanged = max(nMaxHudChanged, nh);
            moveHist[nm]++;
            hudHist[nh]++;
        }
        memcpy(prevMove[p], t->moveF, sizeof(t->moveF));
        memcpy(prevHud[p], hud, sizeof(hud));
        if (t->bRecheck && nStageOf[p] < 0)
            nRecheckControl[t->bRecheck]++;
        int nStage = nStageOf[p];
        if (nStage < 0)
            continue;
        int nFrom, nTo;
        if (nStage == kStage1)
            nFrom = 0, nTo = t->nA1Seq;
        else if (nStage == kStage2)
            nFrom = t->nA1Seq, nTo = t->nB0Seq+1;
        else if (nStage == kStage3)
            nFrom = t->nB0Seq, nTo = t->nB1Seq;
        else
            nFrom = t->nB1Seq, nTo = 0x7fffffff;
        /* the innermost specific function that changed the player there,
         * else the outermost container */
        int nBest = -1, nBestDepth = -1, nOuter = -1, nOuterDepth = 1 << 30;
        for (int i = 0; i < t->nEvents; i++)
        {
            const PEVENT *e = &t->events[i];
            if (e->nSeq <= nFrom || e->nSeq >= nTo)
                continue;
            if (!watch[e->nWatch].bContainer)
            {
                if (e->nDepth > nBestDepth)
                    nBest = e->nWatch, nBestDepth = e->nDepth;
            }
            else if (e->nDepth < nOuterDepth && e->nWatch != kWatchMoveDude)
                nOuter = e->nWatch, nOuterDepth = e->nDepth;
            else if (e->nWatch == kWatchMoveDude && nOuter < 0)
                nOuter = e->nWatch, nOuterDepth = e->nDepth;
        }
        const char *pzWhy;
        if (nBest >= 0)
            pzWhy = watch[nBest].name;
        else if (nOuter == kWatchMoveDude)
            pzWhy = "another sprite's MoveDude";
        else if (nOuter >= 0)
            pzWhy = watch[nOuter].name;
        else if (nStage == kStage3 && t->bGeom)
            pzWhy = "geometry near the player moved this tick (door, lift, sector)";
        else if (nStage == kStage3 && t->bSprite)
            pzWhy = "a blocking sprite near the player moved this tick";
        else if (t->bVelFloor)
            pzWhy = "the sector's floor/ceiling velocity changed this tick";
        else if (t->bSectorState)
            pzWhy = "the sector's busy/state changed this tick (conveyor, wind)";
        else if (!bAlive)
            pzWhy = "dead or dying";
        else
            pzWhy = "unexplained";
        char what[64] = "";
        if (bPvs)
        {
            int nWord = 0;
            while (nWord < kMoveWords && t->moveF[nWord] == t->movePred[nWord])
                nWord++;
            snprintf(what, sizeof(what), "position exact, move record word %d: ", nWord);
        }
        static const char *const recheckName[4] = { "", "; recheck: equal from the server's entry state",
            "; recheck: DIFFERS from the server's entry state", "; recheck: rerun did not reproduce the entry" };
        if (t->bRecheck)
            nRecheck[t->bRecheck]++;
        snprintf(label, sizeof(label), "%s%s: %s%s", what, stageName[nStage], pzWhy, recheckName[t->bRecheck]);
        Tally(label, StepOf(&t->pred, &t->f), klabs(t->pred.z-t->f.z));
        if (host_verbose)
            printf("predict: p%d %s: pred %d,%d,%d v %d,%d,%d s%d  full %d,%d,%d v %d,%d,%d s%d\n", p, label,
                t->pred.x, t->pred.y, t->pred.z, t->pred.xv, t->pred.yv, t->pred.zv, t->pred.sect,
                t->f.x, t->f.y, t->f.z, t->f.xv, t->f.yv, t->f.zv, t->f.sect);
    }
    bHavePrev = 1;
}

static int CauseOrder(const void *a, const void *b)
{
    return ((const CAUSE *)b)->n - ((const CAUSE *)a)->n;
}

static int Percentile(const long *hist, int nMax, long nTotal, int nPct)
{
    long nSum = 0;
    for (int i = 0; i <= nMax; i++)
    {
        nSum += hist[i];
        if (nSum*100 >= nTotal*nPct)
            return i;
    }
    return nMax;
}

int PredictReport(const char *pzName)
{
    printf("%s: predict: %ld player ticks (%ld alive), position+velocity+sector equal %ld (%.2f%%), also the angle %ld, "
        "move record equal %ld (%.2f%%), both %ld\n",
        pzName, nTicks, nAlive, nPvs, nTicks ? 100.0*nPvs/nTicks : 0.0, nPvsAng, nMove,
        nTicks ? 100.0*nMove/nTicks : 0.0, nMoveWhenPvs);
    qsort(causes, nCauses, sizeof(causes[0]), CauseOrder);
    for (int i = 0; i < nCauses; i++)
        printf("%s: predict:   %5d  %s [position error xy mean %ld max %d, z max %d]\n", pzName, causes[i].n,
            causes[i].label, causes[i].nSumXY/causes[i].n, causes[i].nMaxXY, causes[i].nMaxZ);
    if (bPredictApi)
        printf("%s: predict: game_net_predict equal to the prototype on %ld of %ld player ticks: %s; with first 0: "
            "%ld ticks made a sound, %ld called eng_net_origin; with first 1 (%ld ticks): %ld sounds\n", pzName, nApiAgree,
            nApiTicks, nApiAgree == nApiTicks ? "PASS" : "FAIL", nApiSounds0, nApiOrigins, nApiFirstTicks, nApiSounds1);
    printf("%s: predict: recheck (PredictMoveDude from the server's state at the entry of the player's MoveDude, "
        "captured in a rerun of the tick): stage-3 mismatches equal %ld, differ %ld, not reproduced %ld; "
        "control (every 16th tick's exact moves) equal %ld, differ %ld, not reproduced %ld\n", pzName,
        nRecheck[1], nRecheck[2], nRecheck[3], nRecheckControl[1], nRecheckControl[2], nRecheckControl[3]);
    printf("%s: predict: G2: largest step of a tick %d (teleports and links apart: largest jump %d), largest MoveDude step "
        "(velocity >> 12) %d, largest z change %d\n", pzName, nMaxStep, nMaxJump, nMaxClipStep, nMaxZStep);
    printf("%s: predict: move record %d words (%d B): changed words per tick mean %.2f p95 %d max %d; "
        "HUD record %d words (%d B): mean %.2f p95 %d max %d\n", pzName,
        kMoveWords, kMoveWords*4, nTickRecords ? (double)nMoveChangedWords/nTickRecords : 0.0,
        Percentile(moveHist, kMoveWords, nTickRecords, 95), nMaxMoveChanged,
        kHudWords, kHudWords*4, nTickRecords ? (double)nHudChangedWords/nTickRecords : 0.0,
        Percentile(hudHist, kHudWords, nTickRecords, 95), nMaxHudChanged);
    return !bPredictApi || nApiAgree == nApiTicks;
}
