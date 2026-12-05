/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Server bots, the game side (docs/specs/blood-bots.md section 6). Server
 * builds only: the host objects (b64-server, b64-host, the harness), never
 * the cart or the PC client (module.mk).
 *
 * game_bot_probe runs one player's movement through the prediction path
 * (game_net_predict: playerProcess, the body's sequence, actMoveDudeStep
 * behind gNetPredict, which skips weapons, the use key, triggers, pickups,
 * damage, sounds and events) on a live player's body, then puts back
 * everything that path writes:
 *   - the body's sprite record, its sector list place (and the lists it
 *     passed through), xvel/yvel/zvel, its extension record, its hit record;
 *   - the PLAYER record (input, posture, view heights, bob, look, angle);
 *   - the body's sequence instance and the active sequence table (the
 *     movement may start the body's sequence or end it);
 *   - gView (compared by the stacked-sector links' gotpic marks: view only);
 *   - velFloor[], velCeil[]: zero for the probe's length. The movers stand
 *     still in a probe, and in play trProcessBusy clears both before the
 *     players move; between ticks they hold the last tick's moves, at map
 *     start trInit's placing of every mover (a lift's whole travel, which
 *     MoveDude would take as a landing at that speed).
 * Other players' bodies do not block a probe (their blocking bit is off
 * for its length): the walk graph is the map's, not where players stand.
 * That is every player body in the dude list but the probe's own: the
 * live and dead ones of the slots in play, and the bodies a slot leaves
 * behind when it goes out of play (game_net_player_slot posts them to be
 * freed, which happens at the next tick's actPostProcess; the server's map
 * start takes every slot out, puts the bots back in and builds the graph
 * before that tick, so until then the old bodies stand on start points).
 * Damage is not dealt: the sites that would deal it add to gBotProbeDamage
 * (falls, crushing, leaving the map) and the floor's own damage (damage
 * sectors, lava surfaces, as actTouchFloor) is added here after each tick. */
#if !defined(B64_HOST) || defined(B64_PC)
#error "game/blood/bot.c is for the server build only"
#endif
#include "common_game.h"
#include "actor.h"
#include "blood.h"
#include "db.h"
#include "dude.h"
#include "gameutil.h"
#include "player.h"
#include "seq.h"
#include "statehash.h"
#include "tile.h"
#include "triggers.h"
#include "warp.h"
#include "bot.h"

int gBotProbe, gBotProbeDamage;

void botProbeDamage(const spritetype *pSprite, int nDamageType, int nDamage)
{
    int nFactor = getDudeInfo(pSprite->type)->curDamage[nDamageType];
    if (nFactor != 256)
        nDamage = mulscale8(nDamage, nFactor);
    gBotProbeDamage += nDamage;
}

/* actTouchFloor's damage, not dealt (actor.c). */
static void ProbeTouchFloor(spritetype *pSprite)
{
    int nHit = gSpriteHit[pSprite->extra].florhit;
    if ((nHit & 0xc000) != 0x4000)
        return;
    int nSector = nHit & 0x3fff;
    sectortype *pSector = &sector[nSector];
    XSECTOR *pXSector = pSector->extra > 0 ? &xsector[pSector->extra] : NULL;
    if (pXSector && (pSector->type == kSectorDamage || pXSector->damageType > 0))
    {
        int nType;
        if (pSector->type == kSectorDamage)
            nType = ClipRange(pXSector->damageType, kDamageFall, kDamageTesla);
        else
            nType = ClipRange(pXSector->damageType - 1, kDamageFall, kDamageTesla);
        int nDamage = pXSector->data ? ClipRange(pXSector->data, 0, 1000) : 1000;
        botProbeDamage(pSprite, nType, scale(4, nDamage, 120) << 4);
    }
    if (tileGetSurfType(nSector, 0x4000) == kSurfLava)
        botProbeDamage(pSprite, kDamageBurn, 16);
}

/* The probe's body: the first live player in the connect list. */
static PLAYER *ProbeBody(void)
{
    for (int p = connecthead; p >= 0; p = connectpoint2[p])
    {
        PLAYER *pPlayer = &gPlayer[p];
        spritetype *pSprite = pPlayer->pSprite;
        if (pSprite && pSprite->extra > 0 && pPlayer->pXSprite && IsPlayerSprite(pSprite)
            && pSprite->statnum == kStatDude && pPlayer->pXSprite->health > 0)
            return pPlayer;
    }
    return NULL;
}

static struct
{
    PLAYER *pPlayer;
    int nSector;           /* the body's sector at the start */
    int nAfter;            /* sprites after the body in that sector's list */
    short *pAfter;         /* [kMaxSprites] */
    spritetype sprite;
    XSPRITE xsprite;
    int xv, yv, zv;
    SPRITEHIT hit;
    SEQINST seq;
    int nActive;
    ACTIVE active[kMaxSequences];
    PLAYER player;
    PLAYER *pView;
    int nUnblocked;        /* other player bodies made non-blocking */
} snap;

/* The source format's limits: 1,024 sectors (Blood), the sprite pool cap. */
enum { kProbeSectors = 1024 };
static short aAfter[kSpritePoolCap];
static int aVelFloor[kProbeSectors], aVelCeil[kProbeSectors];
static short aUnblocked[kSpritePoolCap], aUnblockedCstat[kSpritePoolCap];

static void Save(PLAYER *pPlayer)
{
    spritetype *pSprite = pPlayer->pSprite;
    int nSprite = pSprite->index, nXSprite = pSprite->extra;
    snap.pPlayer = pPlayer;
    snap.nSector = pSprite->sectnum;
    snap.pAfter = aAfter;
    snap.nAfter = 0;
    for (int i = nextspritesect[nSprite]; i >= 0; i = nextspritesect[i])
        aAfter[snap.nAfter++] = (short)i;
    snap.sprite = *pSprite;
    snap.xsprite = xsprite[nXSprite];
    snap.xv = xvel[nSprite]; snap.yv = yvel[nSprite]; snap.zv = zvel[nSprite];
    snap.hit = gSpriteHit[nXSprite];
    snap.seq = siSprite[nXSprite];
    snap.nActive = seqActiveSave(snap.active);
    snap.player = *pPlayer;
    snap.pView = gView;
    dassert(numsectors <= kProbeSectors);
    memcpy(aVelFloor, velFloor, numsectors*sizeof(velFloor[0]));
    memcpy(aVelCeil, velCeil, numsectors*sizeof(velCeil[0]));
    memset(velFloor, 0, numsectors*sizeof(velFloor[0]));
    memset(velCeil, 0, numsectors*sizeof(velCeil[0]));
    snap.nUnblocked = 0;
    for (int i = headspritestat[kStatDude]; i >= 0; i = nextspritestat[i])
    {
        spritetype *pOther = &sprite[i];
        if (i == nSprite || !IsPlayerSprite(pOther) || !(pOther->cstat & CSTAT_SPRITE_BLOCK))
            continue;
        aUnblocked[snap.nUnblocked] = (short)i;
        aUnblockedCstat[snap.nUnblocked++] = pOther->cstat;
        pOther->cstat &= ~CSTAT_SPRITE_BLOCK;
    }
    gView = NULL;
}

static void Restore(void)
{
    PLAYER *pPlayer = snap.pPlayer;
    spritetype *pSprite = pPlayer->pSprite;
    int nSprite = pSprite->index, nXSprite = snap.sprite.extra;
    int bPlace = pSprite->sectnum == snap.nSector;
    if (bPlace)
    {
        /* back in its sector: in its place only if the same sprites follow */
        int i = nextspritesect[nSprite], k = 0;
        for (; i >= 0 && k < snap.nAfter && i == snap.pAfter[k]; i = nextspritesect[i])
            k++;
        bPlace = i < 0 && k == snap.nAfter;
    }
    if (!bPlace)
    {
        /* back to the end of its sector's list (the lists it passed through
         * lose it from their ends, as they were), then the sprites that
         * followed it move behind it again in their order */
        ChangeSpriteSect(nSprite, snap.nSector);
        for (int i = 0; i < snap.nAfter; i++)
            ChangeSpriteSect(snap.pAfter[i], snap.nSector);
    }
    *pSprite = snap.sprite;
    xsprite[nXSprite] = snap.xsprite;
    xvel[nSprite] = snap.xv; yvel[nSprite] = snap.yv; zvel[nSprite] = snap.zv;
    gSpriteHit[nXSprite] = snap.hit;
    siSprite[nXSprite] = snap.seq;
    seqActiveRestore(snap.active, snap.nActive);
    *pPlayer = snap.player;
    gView = snap.pView;
    memcpy(velFloor, aVelFloor, numsectors*sizeof(velFloor[0]));
    memcpy(velCeil, aVelCeil, numsectors*sizeof(velCeil[0]));
    for (int i = 0; i < snap.nUnblocked; i++)
        sprite[aUnblocked[i]].cstat = aUnblockedCstat[i];
}

static int PoseMedium(int nSector)
{
    if (!IsUnderwaterSector(nSector))
        return kMediumNormal;
    /* MoveDude gives goo to a body crossing a kMarkerUpGoo surface; the
     * sector below holds its pair, kMarkerLowGoo, as its ceiling link */
    int nLink = gLowerLink[nSector];
    if (nLink >= 0 && warpMarker(nLink)->type == kMarkerLowGoo)
        return kMediumGoo;
    return kMediumWater;
}

/* Puts the saved body into `from`, at rest. 0, or -1 if the pose is not a
 * place a body can stand. */
static int SetPose(PLAYER *pPlayer, const game_bot_pose_t *from)
{
    spritetype *pSprite = pPlayer->pSprite;
    XSPRITE *pXSprite = pPlayer->pXSprite;
    int nSprite = pSprite->index;
    int nSector = from->sector;
    if (nSector < 0 || nSector >= numsectors || !inside(from->x, from->y, nSector))
        return -1;
    int nMedium = PoseMedium(nSector);
    int nPosture = nMedium != kMediumNormal ? kPostureSwim : (from->flags & GAME_BOT_POSE_CROUCH) ? kPostureCrouch : kPostureStand;
    /* the posture's sequence (playerProcess's choice), replaced in place */
    int nType = kDudePlayer1-kDudeBase;
    int nSeq = nPosture == kPostureSwim ? 9 : nPosture == kPostureCrouch ? 10 : 0;
    seqSpawn(dudeInfo[nType].seqStartID+nSeq, 3, pSprite->extra, -1);
    if (pSprite->sectnum != nSector)
        ChangeSpriteSect(nSprite, nSector);
    int top, bottom;
    pSprite->x = from->x;
    pSprite->y = from->y;
    pSprite->z = 0;
    GetSpriteExtents(pSprite, &top, &bottom);
    pSprite->z = from->z - bottom;
    GetSpriteExtents(pSprite, &top, &bottom);
    int32_t cz, fz;
    getzsofslope(nSector, from->x, from->y, &cz, &fz);
    /* feet below a water surface (the floor links down into water): a body
     * just come up through it, as CheckLink leaves one */
    int nLink = gUpperLink[nSector];
    int bSurface = nLink >= 0 && (warpMarker(nLink)->type == kMarkerUpWater || warpMarker(nLink)->type == kMarkerUpGoo);
    if (nMedium == kMediumNormal && ((bottom > fz && !bSurface) || top < cz))
        return -1;
    int32_t x = from->x, y = from->y, z = pSprite->z;
    int16_t nPushSector = (int16_t)nSector;
    if (pushmove(&x, &y, &z, &nPushSector, pSprite->clipdist<<2, (pSprite->z-top)/4, (bottom-pSprite->z)/4, CLIPMASK0) < 0
        || nPushSector < 0)
        return -1;
    int nAng = (from->ang >> 16) & 2047;
    pSprite->ang = (short)nAng;
    xvel[nSprite] = from->xvel;
    yvel[nSprite] = from->yvel;
    zvel[nSprite] = from->zvel;
    pXSprite->medium = nMedium;
    pXSprite->burnTime = 0;
    int ceilZ, ceilHit, floorZ, floorHit;
    GetZRange(pSprite, &ceilZ, &ceilHit, &floorZ, &floorHit, (pSprite->clipdist<<2)+16, CLIPMASK0,
        PARALLAXCLIP_CEILING|PARALLAXCLIP_FLOOR);
    pXSprite->height = ClipLow(floorZ-bottom, 0)>>8;
    SPRITEHIT *pHit = &gSpriteHit[pSprite->extra];
    pHit->hit = 0;
    pHit->ceilhit = 0;
    pHit->florhit = pXSprite->height == 0 ? floorHit : 0;
    if (pXSprite->height == 0 && !zvel[nSprite])
        pSprite->flags &= ~4;
    else
        pSprite->flags |= 4;
    /* the player at rest in that posture */
    memset(&pPlayer->input, 0, sizeof(pPlayer->input));
    pPlayer->lifeMode = kModeHuman;
    pPlayer->posture = nPosture;
    POSTURE *pPosture = &pPlayer->pPosture[kModeHuman][nPosture];
    pPlayer->isRunning = 0;
    pPlayer->isUnderwater = nPosture == kPostureSwim;
    pPlayer->zView = pSprite->z-pPosture->eyeAboveZ;
    pPlayer->zWeapon = pSprite->z-pPosture->weaponAboveZ;
    pPlayer->zViewVel = pPlayer->zWeaponVel = 0;
    pPlayer->bobPhase = pPlayer->bobAmp = pPlayer->bobHeight = pPlayer->bobWidth = 0;
    pPlayer->swayPhase = pPlayer->swayAmp = pPlayer->swayHeight = pPlayer->swayWidth = 0;
    pPlayer->q16look = pPlayer->q16horiz = pPlayer->q16slopehoriz = 0;
    pPlayer->slope = 0;
    pPlayer->spin = 0;
    pPlayer->cantJump = 0;
    pPlayer->fallScream = 0;
    pPlayer->restTime = 0;
    pPlayer->hand = 0;
    pPlayer->packSlots[kPackJumpBoots].isActive = 0;
    pPlayer->q16ang = fix16_from_int(nAng);
    pPlayer->angold = nAng;
    return 0;
}

static int nRunSpeed = -1;

int32_t game_bot_probe(const game_bot_pose_t *from, const game_input_t *cmds, int32_t ticks, game_bot_pose_t *to)
{
    PLAYER *pPlayer = ProbeBody();
    if (!pPlayer || !from || !to || ticks < 0 || (ticks > 0 && !cmds))
        return -1;
    if (nRunSpeed < 0)
    {
        game_bot_body_t body;
        game_bot_body(&body);
    }
    spritetype *pSprite = pPlayer->pSprite;
    int nSprite = pSprite->index;
    Save(pPlayer);
    if (SetPose(pPlayer, from) < 0)
    {
        Restore();
        return -1;
    }
    int nHealth = pPlayer->pXSprite->health;
    int nAsked = 0;
    gBotProbe = 1;
    gBotProbeDamage = 0;
    for (int t = 0; t < ticks && gBotProbeDamage < nHealth; t++)
    {
        game_net_predict(pPlayer->nPlayer, &cmds[t], 0);
        ProbeTouchFloor(pSprite);
        nAsked += mulscale11(nRunSpeed, ClipHigh(approxDist(cmds[t].forward, cmds[t].strafe), 2048));
    }
    gBotProbe = 0;
    int top, bottom;
    GetSpriteExtents(pSprite, &top, &bottom);
    memset(to, 0, sizeof(*to));
    to->x = pSprite->x;
    to->y = pSprite->y;
    to->z = bottom;
    to->xvel = xvel[nSprite];
    to->yvel = yvel[nSprite];
    to->zvel = zvel[nSprite];
    to->ang = pPlayer->q16ang;
    to->sector = pSprite->sectnum;
    to->damage = gBotProbeDamage >> 4;
    uint16_t nFlags = 0;
    if (pPlayer->posture == kPostureSwim)
        nFlags |= GAME_BOT_POSE_WATER;
    else if (pPlayer->pXSprite->height == 0)
        nFlags |= GAME_BOT_POSE_GROUND;
    if (pPlayer->posture == kPostureCrouch)
        nFlags |= GAME_BOT_POSE_CROUCH;
    if (gBotProbeDamage > 0)
        nFlags |= GAME_BOT_POSE_HURT;
    if (gBotProbeDamage >= nHealth)
        nFlags |= GAME_BOT_POSE_DEAD;
    if (approxDist(to->x-from->x, to->y-from->y)*8 < nAsked)
        nFlags |= GAME_BOT_POSE_BLOCKED;
    to->flags = nFlags;
    gBotProbeDamage = 0;
    Restore();
    return 0;
}

/* The body's sizes. The heights come from the player's sequences (the
 * standing and crouching tiles) on a live body, put back after; the reach
 * from the movement's own per-tick rules (ProcessInput, actAirDrag,
 * MoveDude): the jump's rise, the run's step and the longest fall whose
 * landing does no damage. Vertical values in z units. */
void game_bot_body(game_bot_body_t *out)
{
    memset(out, 0, sizeof(*out));
    POSTURE *pStand = &gPostureDefaults[kModeHuman][kPostureStand];
    POSTURE *pCrouch = &gPostureDefaults[kModeHuman][kPostureCrouch];
    int nClip = 48, nStandFeet = 0, nCrouchFeet = 0;
    PLAYER *pPlayer = ProbeBody();
    if (pPlayer)
    {
        spritetype *pSprite = pPlayer->pSprite;
        int nType = kDudePlayer1-kDudeBase, top, bottom;
        Save(pPlayer);
        nClip = pSprite->clipdist;
        seqSpawn(dudeInfo[nType].seqStartID, 3, pSprite->extra, -1);
        GetSpriteExtents(pSprite, &top, &bottom);
        out->height_stand = bottom-top;
        nStandFeet = bottom-pSprite->z;
        seqSpawn(dudeInfo[nType].seqStartID+10, 3, pSprite->extra, -1);
        GetSpriteExtents(pSprite, &top, &bottom);
        out->height_crouch = bottom-top;
        nCrouchFeet = bottom-pSprite->z;
        Restore();
    }
    out->radius = nClip<<2;
    out->eye_stand = nStandFeet+pStand->eyeAboveZ;
    out->eye_crouch = nCrouchFeet+pCrouch->eyeAboveZ;
    /* clipmove's curb (build-collision-clipmove.md 2.4) with MoveDude's
     * floor distance (feet - z)/4: a rise up to (feet - z) - that passes,
     * and one of 256 or less always */
    out->step_up = ClipLow(nStandFeet-nStandFeet/4, 256);
    /* the jump: zvel set, then each tick the air drag, the move and gravity */
    int v = pStand->normalJumpZ, dz = 0, nPeak = 0;
    while (v < 0)
    {
        v -= mulscale16(v, 128);
        dz += v>>8;
        dz += (58254*4/2)>>8;
        v += 58254;
        nPeak = ClipHigh(nPeak, dz);
    }
    out->jump_up = -nPeak+out->step_up;
    /* full forward on the ground: ProcessInput's push, the air drag, the
     * move (velocity >> 12), the ground drag */
    v = 0;
    int nStep = 0;
    for (int t = 0; t < 256; t++)
    {
        v += mulscale8(pStand->frontAccel, 2048);
        v -= mulscale16(v, 128);
        nStep = v>>12;
        v -= mulscale16r(v, gDudeDrag);
    }
    out->run_speed = nStep;
    nRunSpeed = nStep;
    /* the fall: safe while the landing speed's square (mulscale30) is at
     * most 100<<4 (MoveDude) */
    v = 0;
    dz = 0;
    for (int t = 0; t < 1024; t++)
    {
        v -= mulscale16(v, 128);
        int dz2 = dz+(v>>8)+((58254*4/2)>>8);
        int v2 = v+58254;
        if ((int)(((int64_t)v2*v2)>>30) > (100<<4))
            break;
        dz = dz2;
        v = v2;
    }
    out->fall_safe = dz;
    /* ActionScan: a hit counts when approxDist(...) >> 4 < 64 */
    out->use_reach = 64<<4;
    /* the air supply playerStart gives (120 Hz) */
    out->air_ticks = 1200/kTicsPerFrame;
}

/* ---- map start: item spawns and movers as the map begins ---- */

static BOTITEM aItems[kSpritePoolCap];
BOTITEM *gBotItems = aItems;
int gBotItemCount;

typedef struct
{
    int16_t nSector;
    uint8_t nKind, nState; /* nState: the state at map start */
    uint8_t nEnd;          /* SLIDE, ROTATE: where game_bot_mover_set put it, 0 = the start end */
    int32_t floorz[2], ceilingz[2];
} BOTMOVER;
static BOTMOVER aMovers[kProbeSectors];
static int nMovers;

/* SLIDE, ROTATE: the sprites the sector held, as they were when
 * game_bot_mover_set first moved it off its start end (by sprite). */
typedef struct
{
    int32_t x, y;
    int16_t ang;
    uint8_t bSaved;
} BOTSPRITEPOS;
static BOTSPRITEPOS aMoveSave[kSpritePoolCap];

static int IsItemType(int nType)
{
    return (nType >= kItemWeaponBase && nType < kItemWeaponMax) || (nType >= kItemAmmoBase && nType < kItemAmmoMax)
        || (nType >= kItemBase && nType < kItemMax);
}

/* The mover kind of a sector, -1 when it does not move (triggers.c's busy
 * functions by sector type). A step-rotating sector (StepRotateBusy) turns
 * on by its step each time it runs, never back: it has no two ends, and is
 * moving ground (PATH). */
static int MoverKind(int nSector)
{
    if (sector[nSector].extra <= 0)
        return -1;
    XSECTOR *x = &xsector[sector[nSector].extra];
    switch (sector[nSector].type)
    {
    case kSectorZMotion:
    case kSectorZMotionSprite:
    {
        int dFloor = x->onFloorZ-x->offFloorZ, dCeil = x->onCeilZ-x->offCeilZ;
        if (dFloor && (!dCeil || dFloor == dCeil))
            return GAME_BOT_MOVER_LIFT;
        if (dCeil)
            return GAME_BOT_MOVER_DOOR; /* the ceiling, or both apart */
        return GAME_BOT_MOVER_OTHER;
    }
    case kSectorTeleport: return GAME_BOT_MOVER_TELEPORT;
    case kSectorPath: case kSectorRotateStep: return GAME_BOT_MOVER_PATH;
    case kSectorSlideMarked: case kSectorSlide: return GAME_BOT_MOVER_SLIDE;
    case kSectorRotateMarked: case kSectorRotate: return GAME_BOT_MOVER_ROTATE;
    default: return -1;
    }
}

void botMapStart(void)
{
    gBotItemCount = 0;
    for (int i = 0; i < kMaxSprites && gBotItemCount < kSpritePoolCap; i++)
    {
        spritetype *s = &sprite[i];
        if (s->statnum != kStatItem || !IsItemType(s->type))
            continue;
        BOTITEM *p = &aItems[gBotItemCount++];
        p->nSprite = (int16_t)i;
        p->nType = s->type;
        p->nSector = s->sectnum;
        p->x = s->x;
        p->y = s->y;
        p->z = s->z;
        p->nRespawn = ClipLow(actGetRespawnTime(s), 0)/kTicsPerFrame;
    }
    nMovers = 0;
    dassert(numsectors <= kProbeSectors);
    for (int i = 0; i < numsectors; i++)
    {
        int nKind = MoverKind(i);
        if (nKind < 0)
            continue;
        XSECTOR *x = &xsector[sector[i].extra];
        BOTMOVER *m = &aMovers[nMovers++];
        m->nSector = (int16_t)i;
        m->nKind = (uint8_t)nKind;
        m->nState = x->state != 0;
        m->nEnd = 0;
        /* [0] as the map begins, [1] the other end */
        m->floorz[0] = sector[i].floorz;
        m->ceilingz[0] = sector[i].ceilingz;
        /* only z-motion sectors have heights at both ends */
        int bZ = sector[i].type == kSectorZMotion || sector[i].type == kSectorZMotionSprite;
        m->floorz[1] = !bZ ? m->floorz[0] : x->state ? x->offFloorZ : x->onFloorZ;
        m->ceilingz[1] = !bZ ? m->ceilingz[0] : x->state ? x->offCeilZ : x->onCeilZ;
    }
    memset(aMoveSave, 0, sizeof(aMoveSave));
}

/* ---- movers ---- */

static void AddTrig(game_bot_mover_t *m, int nKind, int nWall, int nSprite, int nSector)
{
    for (int i = 0; i < m->ntrig; i++)
        if (m->trig_kind[i] == nKind && m->trig_wall[i] == nWall && m->trig_sprite[i] == nSprite && m->trig_sector[i] == nSector)
            return;
    if (m->ntrig >= GAME_BOT_MOVER_TRIGGERS)
        return;
    m->trig_kind[m->ntrig] = (uint8_t)nKind;
    m->trig_wall[m->ntrig] = (int16_t)nWall;
    m->trig_sprite[m->ntrig] = (int16_t)nSprite;
    m->trig_sector[m->ntrig] = (int16_t)nSector;
    m->ntrig++;
}

/* A sector's own trigger (the use key on its walls or in it, entering or
 * leaving it, shooting it, a self-repeating cycle). */
static int OwnTrigger(const XSECTOR *x)
{
    if (x->Wallpush || x->Push)
        return GAME_BOT_TRIG_USE;
    if (x->Enter || x->Exit)
        return GAME_BOT_TRIG_ENTER;
    if (x->Vector)
        return GAME_BOT_TRIG_SHOOT;
    if (x->reTriggerA && x->reTriggerB)
        return GAME_BOT_TRIG_TIMED;
    return GAME_BOT_TRIG_NONE;
}

/* What sends to channel nRx: walls, sprites, and sectors by their own
 * triggers, two sector links deep (evSend, triggers.c). */
static void Senders(game_bot_mover_t *m, int nRx, int nSelf, int nDepth)
{
    if (nRx < kChannelUser)
        return;
    for (int i = 0; i < numwalls; i++)
    {
        if (wall[i].extra <= 0 || xwall[wall[i].extra].txID != nRx)
            continue;
        XWALL *x = &xwall[wall[i].extra];
        if (x->triggerPush) AddTrig(m, GAME_BOT_TRIG_SWITCH, i, -1, -1);
        if (x->triggerVector) AddTrig(m, GAME_BOT_TRIG_SHOOT, i, -1, -1);
        if (x->triggerTouch) AddTrig(m, GAME_BOT_TRIG_ENTER, i, -1, -1);
    }
    for (int i = 0; i < kMaxSprites; i++)
    {
        spritetype *s = &sprite[i];
        if (s->statnum >= kMaxStatus || s->extra <= 0 || xsprite[s->extra].txID != nRx)
            continue;
        XSPRITE *x = &xsprite[s->extra];
        if (s->type == kGenTrigger)
            AddTrig(m, GAME_BOT_TRIG_TIMED, -1, i, -1);
        else if (s->type == kThingWallCrack)
            AddTrig(m, GAME_BOT_TRIG_BLAST, -1, i, -1);
        else if (s->type >= kThingBase && s->type < kThingMax)
            AddTrig(m, GAME_BOT_TRIG_SHOOT, -1, i, -1);
        else
        {
            if (x->Push) AddTrig(m, GAME_BOT_TRIG_SWITCH, -1, i, -1);
            if (x->Vector || x->Impact) AddTrig(m, GAME_BOT_TRIG_SHOOT, -1, i, -1);
            if (x->Touch || x->Proximity || x->Pickup) AddTrig(m, GAME_BOT_TRIG_ENTER, -1, i, -1);
        }
    }
    for (int i = 0; i < numsectors; i++)
    {
        if (i == nSelf || i == m->sector || sector[i].extra <= 0 || xsector[sector[i].extra].txID != nRx)
            continue;
        XSECTOR *x = &xsector[sector[i].extra];
        int nKind = OwnTrigger(x);
        if (nKind != GAME_BOT_TRIG_NONE)
            AddTrig(m, nKind, -1, -1, i);
        if (nDepth < 2 && x->rxID && x->rxID != nRx)
            Senders(m, x->rxID, i, nDepth+1);
    }
}

static void DescribeMover(const BOTMOVER *b, game_bot_mover_t *m)
{
    int nSector = b->nSector;
    XSECTOR *x = &xsector[sector[nSector].extra];
    memset(m, 0, sizeof(*m));
    m->sector = (int16_t)nSector;
    m->kind = b->nKind;
    m->trigger = (uint8_t)OwnTrigger(x);
    if (m->trigger == GAME_BOT_TRIG_NONE && x->rxID >= kChannelLevelStart && x->rxID <= kChannelLevelStartTeamsOnly)
        m->trigger = GAME_BOT_TRIG_START;
    if (x->rxID)
        Senders(m, x->rxID, nSector, 0);
    for (int k = 0; k < 2; k++)
    {
        m->floorz[k] = b->floorz[k];
        m->ceilingz[k] = b->ceilingz[k];
    }
    /* busy rate 65536/(busyTime*12) per 120 Hz unit, 4 units a tick */
    m->travel_ticks = (b->nState ? x->busyTimeB : x->busyTimeA)*3;
    /* the wait after reaching the other end (SetSectorState) */
    if (!b->nState && x->reTriggerA)
        m->return_ticks = x->waitTimeA*3;
    else if (b->nState && x->reTriggerB)
        m->return_ticks = x->waitTimeB*3;
    m->dest_sector = -1;
    if (b->nKind == GAME_BOT_MOVER_TELEPORT && (int)x->marker0 < kMaxSprites)
    {
        /* OperateTeleport: to the marker, the feet at its sector's floor */
        spritetype *d = &sprite[x->marker0];
        m->dest_x = d->x;
        m->dest_y = d->y;
        m->dest_sector = d->sectnum;
        m->dest_z = d->sectnum >= 0 ? sector[d->sectnum].floorz : 0;
    }
}

int32_t game_bot_movers(game_bot_mover_t *out, int32_t max)
{
    if (!out)
        return nMovers;
    int n = ClipHigh(nMovers, max);
    for (int i = 0; i < n; i++)
        DescribeMover(&aMovers[i], &out[i]);
    return n;
}

/* A slide or rotating sector at its start end (nEnd 0) or the other (1):
 * HDoorBusy's (slide) or RDoorBusy's (rotate: about marker0, by its angle)
 * TranslateSector from the end it is at to that one (busy 0 or 65536 by
 * the game's state at each end; every wave gives the ends unchanged),
 * without the busy record, ZTranslateSector, the link message,
 * SetSectorState or the sounds. Its walls (and the shared points of the
 * walls next to them) come from the base walls, so they land exactly; the
 * sprites it carries move by the difference, so going back to the start
 * end puts them back as they were before the first move. */
static void MoveTo(BOTMOVER *b, int nEnd)
{
    int nSector = b->nSector;
    if (b->nEnd == nEnd)
        return;
    int nBusyFrom = (b->nEnd ? !b->nState : b->nState)<<16;
    int nBusyTo = (nEnd ? !b->nState : b->nState)<<16;
    if (!b->nEnd)
        for (int i = headspritesect[nSector]; i >= 0; i = nextspritesect[i])
        {
            aMoveSave[i].x = sprite[i].x;
            aMoveSave[i].y = sprite[i].y;
            aMoveSave[i].ang = sprite[i].ang;
            aMoveSave[i].bSaved = 1;
        }
    sectortype *pSector = &sector[nSector];
    XSECTOR *x = &xsector[pSector->extra];
    spritetype *m0 = &sprite[x->marker0];
    if (b->nKind == GAME_BOT_MOVER_SLIDE)
    {
        spritetype *m1 = &sprite[x->marker1];
        TranslateSector(nSector, nBusyFrom, nBusyTo, m0->x, m0->y, m0->x, m0->y, m0->ang, m1->x, m1->y, m1->ang,
            pSector->type == kSectorSlide);
    }
    else
        TranslateSector(nSector, nBusyFrom, nBusyTo, m0->x, m0->y, m0->x, m0->y, 0, m0->x, m0->y, m0->ang,
            pSector->type == kSectorRotate);
    b->nEnd = (uint8_t)nEnd;
    if (!nEnd)
        for (int i = headspritesect[nSector]; i >= 0; i = nextspritesect[i])
        {
            if (!aMoveSave[i].bSaved)
                continue;
            sprite[i].x = aMoveSave[i].x;
            sprite[i].y = aMoveSave[i].y;
            sprite[i].ang = aMoveSave[i].ang;
            aMoveSave[i].bSaved = 0;
        }
}

void game_bot_mover_set(int32_t index, int32_t state)
{
    if (index < 0 || index >= nMovers || (state != 0 && state != 1))
        return;
    BOTMOVER *b = &aMovers[index];
    if (b->nKind == GAME_BOT_MOVER_DOOR || b->nKind == GAME_BOT_MOVER_LIFT)
    {
        sector[b->nSector].floorz = b->floorz[state];
        sector[b->nSector].ceilingz = b->ceilingz[state];
    }
    else if (b->nKind == GAME_BOT_MOVER_SLIDE || b->nKind == GAME_BOT_MOVER_ROTATE)
        MoveTo(b, state);
}

/* ---- self ---- */

void game_bot_self(int32_t player, game_bot_self_t *out)
{
    memset(out, 0, sizeof(*out));
    out->sprite = -1;
    if (player < 0 || player >= kMaxPlayers)
        return;
    PLAYER *p = &gPlayer[player];
    if (!p->pSprite || !p->pXSprite || p->pSprite->extra <= 0)
        return;
    out->sprite = (int16_t)p->nSprite;
    out->health = p->pXSprite->health>>4;
    out->alive = IsPlayerSprite(p->pSprite) && p->pXSprite->health > 0;
    out->health_max = p->pDudeInfo ? p->pDudeInfo->startHealth : 100;
    for (int k = 0; k < 3; k++)
        out->armor[k] = p->armor[k]>>4;
    out->weapon = p->curWeapon;
    /* WeaponProcess fires once the timer has run out and no change waits */
    out->weapon_ready = out->alive && p->curWeapon && !p->nextWeapon && !p->input.newWeapon && p->weaponTimer <= 0
        && (p->weaponAmmo < 0 || p->ammoCount[p->weaponAmmo] > 0);
    for (int w = 1; w < 13; w++)
        if (p->hasWeapon[w])
            out->weapons_owned |= 1u << w;
    for (int a = 0; a < 12; a++)
        out->ammo[a] = p->ammoCount[a];
    for (int k = 0; k < kPackMax; k++)
        out->inv[k] = p->packSlots[k].curAmount;
    /* power-up kind = the game's power-up index - 12 (feather fall 0 ..
     * asbestos armour 27); a pack item's counts only while switched on */
    for (int k = 12; k < kMaxPowerUps && k-12 < 32; k++)
        if (powerupCheck(p, k) > 0)
            out->powerups |= 1u << (k-12);
    for (int k = 1; k < 8; k++)
        if (p->hasKey[k])
            out->keys |= 1u << k;
    out->burning = p->pXSprite->burnTime/kTicsPerFrame;
    out->air = p->underwaterTime/kTicsPerFrame;
    out->look = p->q16look;
}

/* ---- spawns ---- */

int32_t game_bot_spawns(game_bot_pose_t *out, int32_t max)
{
    /* playerStart: co-op and single player start player n at zone n,
     * BloodBath and teams at a random one of the 8 */
    int nZones = gGameOptions.nGameType >= kGameTypeBloodBath ? kMaxPlayers : ClipRange(numplayers, 1, kMaxPlayers);
    if (!out)
        return nZones;
    int n = ClipHigh(nZones, max);
    for (int i = 0; i < n; i++)
    {
        ZONE *z = &gStartZone[i];
        memset(&out[i], 0, sizeof(out[i]));
        out[i].x = z->x;
        out[i].y = z->y;
        out[i].z = z->z;
        out[i].ang = fix16_from_int(z->ang);
        out[i].sector = z->sectnum;
        out[i].flags = GAME_BOT_POSE_GROUND;
    }
    return n;
}
