/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Online play (D26): the game half of include/b64/game.h's online section,
 * docs/specs/blood-net.md, game/blood/NET.md. The server is the game in
 * local play plus the records, extras and slots below; a client runs in thin
 * mode (game_set_mode, game_net_thin_map_start): the tables the view, the
 * HUD and the player's prediction read, filled from the server's records and
 * extras. The prediction is the server's movement code behind gNetPredict
 * (player.c, actormove.c, seq.c). */
#include "common_game.h"
#include "actor.h"
#include "aihand.h"
#include "blood.h"
#include "config.h"
#include "controls.h"
#include "db.h"
#include "dude.h"
#include "endgame.h"
#include "gameunit.h"
#include "globals.h"
#include "levels.h"
#include "player.h"
#include "sectorfx.h"
#include "seq.h"
#include "view.h"
#include "warp.h"
#include "weapon.h"

extern int gChokeCounter[kMaxPlayers]; /* blood.c */

enum { kMoveWords = 30, kHudWords = 41, kGlobalWords = 56, kSlotWords = 6 };

/* the thin client's local player; -1 in local play and on the server */
static int nNetLocal = -1;
/* a thin client's game_net_player_alive: the applied global record's alive
 * bits (slot word 1, bit 0) */
static uint8_t bNetAlive[kMaxPlayers];

static void Put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v>>8); p[2] = (uint8_t)(v>>16); p[3] = (uint8_t)(v>>24);
}

static uint32_t Get32(const uint8_t *p)
{
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}

static void PutWords(uint8_t *out, const uint32_t *w, int n)
{
    for (int i = 0; i < n; i++)
        Put32(out+4*i, w[i]);
}

static void GetWords(const uint8_t *in, uint32_t *w, int n)
{
    for (int i = 0; i < n; i++)
        w[i] = Get32(in+4*i);
}

/* An 8-bit or 16-bit signed field back from its bits. */
static int S8(uint32_t v) { return (int)(int8_t)(uint8_t)v; }
static int S16(uint32_t v) { return (int)(int16_t)(uint16_t)v; }

void game_net_layout(game_net_layout_t *out)
{
    memset(out, 0, sizeof(*out));
    out->move_bytes = kMoveWords*4;
    out->hud_bytes = kHudWords*4;
    out->global_bytes = kGlobalWords*4;
    out->sprite_extra = 4;
    out->sector_extra = 12;
    out->wall_extra = 0;
    out->tags = 0;
    out->excl_sprite = (1u << 18) | (1u << 19); /* yvel, zvel (inittype) */
    out->client_sprites = 0;
    out->oneshot_buttons = GAME_IN_USE | GAME_IN_PREVITEM | GAME_IN_NEXTITEM | GAME_IN_USEITEM | GAME_IN_PREVWEAPON
        | GAME_IN_NEXTWEAPON | GAME_IN_HOLSTER | GAME_IN_LOOKCENTER | GAME_IN_SPIN180 | GAME_IN_LASTWEAPON
        | GAME_IN_BEASTVISION | GAME_IN_CRYSTALBALL | GAME_IN_JUMPBOOTS | GAME_IN_MEDKIT;
    out->strip_buttons = GAME_IN_PAUSE | GAME_IN_RESTART;
}

/* The player's body: its sprite, extension record, and the record's link
 * back (the client binds them from the records; equal values on the
 * server). On a thin client a body absent from the table keeps the
 * player's last record: the slot holds what the removal of an earlier
 * occupant left, whose record index the server may have given to another
 * sprite since (BB1 under loss, tick 15710: player 3's new body 1296 was
 * not sent yet and still held 393, the index of an effect removed there at
 * tick 14205, the own body's since 14341). A table whose sprites can be of
 * different ticks can likewise show another player's body with the own
 * body's record index: that binding is refused too. Only the own body's
 * record links back: seq.c's UpdateSprite reads the link, for the own
 * body's sequence alone on a thin client. True when the player's record is
 * its body's. */
static bool BindBody(PLAYER *pPlayer, int nSprite)
{
    if (nSprite < 0 || nSprite >= kMaxSprites)
        return false;
    pPlayer->nSprite = nSprite;
    pPlayer->pSprite = &sprite[nSprite];
    if (nNetLocal >= 0 && !viewBodyPresent(pPlayer))
        return false;
    int nXSprite = sprite[nSprite].extra;
    if (nXSprite <= 0 || nXSprite >= kMaxXSprites)
        return false;
    if (nNetLocal >= 0 && pPlayer->nPlayer != nNetLocal)
    {
        if (gPlayer[nNetLocal].pXSprite == &xsprite[nXSprite])
            return false;
        pPlayer->pXSprite = &xsprite[nXSprite];
        return true;
    }
    pPlayer->pXSprite = &xsprite[nXSprite];
    xsprite[nXSprite].reference = nSprite;
    return true;
}

static bool HasBody(const PLAYER *pPlayer)
{
    return pPlayer->pSprite && pPlayer->pXSprite && pPlayer->pSprite->extra > 0;
}

/* ---- the move record (blood-net.md 3; NET.md G3), 30 words ---- */
uint32_t game_net_move_record(int32_t player, uint8_t *out)
{
    uint32_t w[kMoveWords];
    memset(w, 0, sizeof(w));
    PLAYER *pPlayer = &gPlayer[player];
    if (HasBody(pPlayer))
    {
        spritetype *pSprite = pPlayer->pSprite;
        int n = pSprite->index, nX = pSprite->extra;
        XSPRITE *pXSprite = pPlayer->pXSprite;
        SEQINST *pInst = &siSprite[nX];
        w[0] = (uint32_t)xvel[n];
        w[1] = (uint32_t)yvel[n];
        w[2] = (uint32_t)zvel[n];
        w[3] = (uint32_t)(pPlayer->posture&3) | (uint32_t)(pPlayer->lifeMode&3)<<2 | (uint32_t)(pPlayer->isRunning?1:0)<<4
            | (uint32_t)(pPlayer->isUnderwater?1:0)<<5 | (uint32_t)(pPlayer->cantJump?1:0)<<6
            | (uint32_t)(pPlayer->fallScream?1:0)<<7 | (uint32_t)(pPlayer->input.keyFlags.lookCenter?1:0)<<8
            | (uint32_t)(pPlayer->packSlots[kPackJumpBoots].isActive?1:0)<<9 | (uint32_t)(pXSprite->medium&3)<<10
            | (uint32_t)(pInst->isPlaying?1:0)<<12 | (uint32_t)pInst->frameIndex<<16;
        w[4] = (uint32_t)pPlayer->bobPhase;
        w[5] = (uint32_t)pPlayer->bobAmp;
        w[6] = (uint32_t)pPlayer->bobHeight;
        w[7] = (uint32_t)pPlayer->bobWidth;
        w[8] = (uint32_t)pPlayer->swayAmp;
        w[9] = (uint32_t)pPlayer->swayHeight;
        w[10] = (uint32_t)pPlayer->swayWidth;
        w[11] = (uint32_t)pPlayer->zView;
        w[12] = (uint32_t)pPlayer->zViewVel;
        w[13] = (uint32_t)pPlayer->zWeapon;
        w[14] = (uint32_t)pPlayer->zWeaponVel;
        w[15] = (uint32_t)pPlayer->q16look;
        w[16] = (uint32_t)pPlayer->q16horiz;
        w[17] = (uint32_t)pPlayer->q16slopehoriz;
        w[18] = (uint32_t)pPlayer->slope;
        w[19] = (uint32_t)pPlayer->q16ang;
        w[20] = (uint32_t)pPlayer->angold;
        w[21] = (uint32_t)pPlayer->spin;
        w[22] = (uint32_t)pPlayer->deathTime;
        w[23] = (uint32_t)pXSprite->height;
        w[24] = (uint32_t)gSpriteHit[nX].hit;
        w[25] = (uint32_t)gSpriteHit[nX].ceilhit;
        w[26] = (uint32_t)gSpriteHit[nX].florhit;
        w[27] = (uint32_t)pInst->nSeq;
        w[28] = (uint32_t)(uint16_t)pInst->timeCount | (uint32_t)(uint16_t)pInst->nCallbackID<<16;
        w[29] = (uint32_t)(uint16_t)(pPlayer->fraggerId+1) | (uint32_t)(uint16_t)(n+1)<<16;
    }
    PutWords(out, w, kMoveWords);
    return kMoveWords*4;
}

void game_net_set_move_record(int32_t player, const uint8_t *bytes)
{
    uint32_t w[kMoveWords];
    GetWords(bytes, w, kMoveWords);
    PLAYER *pPlayer = &gPlayer[player];
    BindBody(pPlayer, (int)(w[29]>>16)-1);
    if (!HasBody(pPlayer))
        return;
    spritetype *pSprite = pPlayer->pSprite;
    int n = pSprite->index, nX = pSprite->extra;
    XSPRITE *pXSprite = pPlayer->pXSprite;
    xvel[n] = (int)w[0];
    yvel[n] = (int)w[1];
    zvel[n] = (int)w[2];
    pPlayer->posture = (int)(w[3]&3);
    pPlayer->lifeMode = (int)((w[3]>>2)&3);
    pPlayer->isRunning = (w[3]>>4)&1;
    pPlayer->isUnderwater = (w[3]>>5)&1;
    pPlayer->cantJump = (w[3]>>6)&1;
    pPlayer->fallScream = (w[3]>>7)&1;
    pPlayer->input.keyFlags.lookCenter = (w[3]>>8)&1;
    pPlayer->packSlots[kPackJumpBoots].isActive = (w[3]>>9)&1;
    pXSprite->medium = (w[3]>>10)&3;
    pPlayer->bobPhase = (int)w[4];
    pPlayer->bobAmp = (int)w[5];
    pPlayer->bobHeight = (int)w[6];
    pPlayer->bobWidth = (int)w[7];
    pPlayer->swayAmp = (int)w[8];
    pPlayer->swayHeight = (int)w[9];
    pPlayer->swayWidth = (int)w[10];
    pPlayer->zView = (int)w[11];
    pPlayer->zViewVel = (int)w[12];
    pPlayer->zWeapon = (int)w[13];
    pPlayer->zWeaponVel = (int)w[14];
    pPlayer->q16look = (fix16_t)w[15];
    pPlayer->q16horiz = (fix16_t)w[16];
    pPlayer->q16slopehoriz = (fix16_t)w[17];
    pPlayer->slope = (int)w[18];
    pPlayer->q16ang = (fix16_t)w[19];
    pPlayer->angold = (int)w[20];
    pPlayer->spin = (int)w[21];
    pPlayer->deathTime = (int)w[22];
    pXSprite->height = w[23];
    gSpriteHit[nX].hit = (int)w[24];
    gSpriteHit[nX].ceilhit = (int)w[25];
    gSpriteHit[nX].florhit = (int)w[26];
    seqSetInstance(3, nX, (int)w[27], (int)((w[3]>>16)&255), S16(w[28]), S16(w[28]>>16), (w[3]>>12)&1);
    pPlayer->fraggerId = (int)(w[29]&0xffff)-1;
}

/* ---- the HUD record (NET.md G4), 41 words ---- */
static const int kHudPowerUps[14] = {
    kPwUpFeatherFall, kPwUpShadowCloak, kPwUpDeathMask, kPwUpTwoGuns, kPwUpDivingSuit, kPwUpGasMask,
    kPwUpDoppleganger, kPwUpReflectShots, kPwUpBeastVision, kPwUpShadowCloakUseless, kPwUpDeliriumShroom,
    kPwUpGrowShroom, kPwUpShrinkShroom, kPwUpAsbestArmor
};

uint32_t game_net_hud_record(int32_t player, uint8_t *out)
{
    uint32_t w[kHudWords];
    memset(w, 0, sizeof(w));
    PLAYER *pPlayer = &gPlayer[player];
    int k = 0;
    if (pPlayer->pXSprite)
    {
        w[0] = pPlayer->pXSprite->health;
        w[1] = pPlayer->pXSprite->burnTime;
    }
    k = 2;
    for (int i = 0; i < 3; i++)
        w[k++] = (uint32_t)pPlayer->armor[i];
    for (int i = 0; i < 12; i += 2)
        w[k++] = (uint32_t)(uint16_t)pPlayer->ammoCount[i] | (uint32_t)(uint16_t)pPlayer->ammoCount[i+1]<<16;
    w[k++] = (uint32_t)(uint8_t)pPlayer->curWeapon | (uint32_t)(uint8_t)pPlayer->weaponAmmo<<8
        | (uint32_t)(uint8_t)pPlayer->weaponQav<<16 | (uint32_t)(uint8_t)pPlayer->weaponState<<24;
    w[k++] = (uint32_t)pPlayer->weaponTimer;
    w[k++] = (uint32_t)pPlayer->throwPower;
    for (int i = 0; i < 14; i++)
        w[k++] = (uint32_t)pPlayer->pwUpTime[kHudPowerUps[i]];
    uint32_t nActive = 0;
    for (int i = 0; i < kPackMax; i++)
        nActive |= (uint32_t)(pPlayer->packSlots[i].isActive?1:0) << i;
    w[k++] = (uint32_t)(uint8_t)pPlayer->packSlots[0].curAmount | (uint32_t)(uint8_t)pPlayer->packSlots[1].curAmount<<8
        | (uint32_t)(uint8_t)pPlayer->packSlots[2].curAmount<<16 | (uint32_t)(uint8_t)pPlayer->packSlots[3].curAmount<<24;
    w[k++] = (uint32_t)(uint8_t)pPlayer->packSlots[4].curAmount | nActive<<8 | (uint32_t)(uint8_t)pPlayer->packItemId<<16;
    w[k++] = (uint32_t)pPlayer->packItemTime;
    uint32_t nKeys = 0;
    for (int i = 0; i < 8; i++)
        nKeys |= (uint32_t)(pPlayer->hasKey[i]?1:0) << i;
    w[k++] = nKeys | (uint32_t)(pPlayer->hand?1:0)<<8 | (uint32_t)(pPlayer->flashEffect?1:0)<<9
        | (uint32_t)(pPlayer->teamId&7)<<10 | (uint32_t)(pPlayer->nWaterPal&255)<<16;
    w[k++] = (uint32_t)pPlayer->painEffect;
    w[k++] = (uint32_t)pPlayer->pickupEffect;
    w[k++] = (uint32_t)pPlayer->blindEffect;
    w[k++] = (uint32_t)pPlayer->chokeEffect;
    w[k++] = (uint32_t)pPlayer->flickerEffect;
    w[k++] = (uint32_t)pPlayer->quakeEffect;
    w[k++] = (uint32_t)pPlayer->tiltEffect;
    w[k++] = (uint32_t)pPlayer->visibility;
    int nCur = (unsigned char)pPlayer->curWeapon < kWeaponMax ? (unsigned char)pPlayer->curWeapon : 0;
    w[k++] = (uint32_t)(uint8_t)pPlayer->nextWeapon | (uint32_t)(uint8_t)pPlayer->weaponMode[nCur]<<8
        | (uint32_t)(pPlayer->qavLoop?1:0)<<16 | (uint32_t)(uint8_t)pPlayer->qavCallback<<24;
    dassert(k == kHudWords);
    PutWords(out, w, kHudWords);
    return kHudWords*4;
}

void game_net_set_hud_record(int32_t player, const uint8_t *bytes)
{
    uint32_t w[kHudWords];
    GetWords(bytes, w, kHudWords);
    PLAYER *pPlayer = &gPlayer[player];
    if (pPlayer->pXSprite)
    {
        pPlayer->pXSprite->health = w[0];
        pPlayer->pXSprite->burnTime = w[1];
    }
    int k = 2;
    for (int i = 0; i < 3; i++)
        pPlayer->armor[i] = (int)w[k++];
    for (int i = 0; i < 12; i += 2, k++)
    {
        pPlayer->ammoCount[i] = (int)(w[k]&0xffff);
        pPlayer->ammoCount[i+1] = (int)(w[k]>>16);
    }
    pPlayer->curWeapon = (char)(w[k]&255);
    pPlayer->weaponAmmo = S8(w[k]>>8);
    pPlayer->weaponQav = S8(w[k]>>16);
    pPlayer->weaponState = S8(w[k]>>24);
    k++;
    pPlayer->weaponTimer = (int)w[k++];
    /* the QAV (word 11) and its timer (word 12) can be of different server
     * ticks (NET.md 9): the timer stays in the QAV WeaponDraw reads */
    if (pPlayer->weaponQav >= 0 && pPlayer->weaponQav < kQAVEnd)
        pPlayer->weaponTimer = ClipRange(pPlayer->weaponTimer, 0, weaponQAV[pPlayer->weaponQav]->at10);
    pPlayer->throwPower = (int)w[k++];
    for (int i = 0; i < 14; i++)
        pPlayer->pwUpTime[kHudPowerUps[i]] = (int)w[k++];
    for (int i = 0; i < 4; i++)
        pPlayer->packSlots[i].curAmount = (int)((w[k]>>(8*i))&255);
    k++;
    pPlayer->packSlots[4].curAmount = (int)(w[k]&255);
    for (int i = 0; i < kPackMax; i++)
        pPlayer->packSlots[i].isActive = (w[k]>>(8+i))&1;
    pPlayer->packItemId = S8(w[k]>>16);
    k++;
    pPlayer->packItemTime = (int)w[k++];
    for (int i = 0; i < 8; i++)
        pPlayer->hasKey[i] = (w[k]>>i)&1;
    pPlayer->hand = (w[k]>>8)&1;
    pPlayer->flashEffect = (w[k]>>9)&1;
    pPlayer->teamId = (int)((w[k]>>10)&7);
    pPlayer->nWaterPal = (int)((w[k]>>16)&255);
    k++;
    pPlayer->painEffect = (int)w[k++];
    pPlayer->pickupEffect = (int)w[k++];
    pPlayer->blindEffect = (int)w[k++];
    pPlayer->chokeEffect = (int)w[k++];
    pPlayer->flickerEffect = (int)w[k++];
    pPlayer->quakeEffect = (int)w[k++];
    pPlayer->tiltEffect = (int)w[k++];
    pPlayer->visibility = (int)w[k++];
    pPlayer->nextWeapon = (char)(w[k]&255);
    int nCur = (unsigned char)pPlayer->curWeapon < kWeaponMax ? (unsigned char)pPlayer->curWeapon : 0;
    pPlayer->weaponMode[nCur] = (int)((w[k]>>8)&255);
    pPlayer->qavLoop = (w[k]>>16)&1;
    pPlayer->qavCallback = S8(w[k]>>24);
}

/* ---- the global record (NET.md 4), 56 words: team scores, the co-op
 * counters, flags and active slots, then per slot frags, body and what the
 * view shows of that player (game_view_sprites), fragInfo ---- */
static const int kLookPowerUps[4] = { kPwUpShadowCloak, kPwUpDeathMask, kPwUpDoppleganger, kPwUpReflectShots };

uint32_t game_net_global_record(uint8_t *out)
{
    uint32_t w[kGlobalWords];
    memset(w, 0, sizeof(w));
    w[0] = (uint32_t)gPlayerScores[0];
    w[1] = (uint32_t)gPlayerScores[1];
    w[2] = (uint32_t)gKillMgr.at0;
    w[3] = (uint32_t)gKillMgr.at4;
    w[4] = (uint32_t)gSecretMgr.nAllSecrets;
    w[5] = (uint32_t)gSecretMgr.nNormalSecretsFound;
    w[6] = (uint32_t)gSecretMgr.nSuperSecretsFound;
    w[7] = (uint32_t)(gBlueFlagDropped?1:0) | (uint32_t)(gRedFlagDropped?1:0)<<1;
    for (int p = 0; p < kMaxPlayers; p++)
    {
        PLAYER *pPlayer = &gPlayer[p];
        uint32_t *s = &w[8+kSlotWords*p];
        bool bActive = playerSlotActive(p);
        if (bActive)
            w[7] |= 1u << (8+p);
        s[0] = (uint32_t)(uint16_t)pPlayer->fragCount;
        if (bActive && HasBody(pPlayer))
            s[0] |= (uint32_t)(uint16_t)(pPlayer->nSprite+1)<<16;
        s[1] = (uint32_t)game_net_player_alive(p);
        s[1] |= (uint32_t)(pPlayer->teamId&7)<<1 | (uint32_t)(pPlayer->hasFlag&3)<<4
            | (uint32_t)((unsigned char)pPlayer->curWeapon&15)<<6 | (uint32_t)(pPlayer->posture&3)<<10
            | (uint32_t)(pPlayer->lifeMode&3)<<12 | (uint32_t)(pPlayer->flashEffect?1:0)<<14;
        for (int i = 0; i < 4; i++)
            s[1] |= (uint32_t)(pPlayer->pwUpTime[kLookPowerUps[i]] != 0) << (15+i);
        for (int i = 0; i < kMaxPlayers; i += 2)
            s[2+i/2] = (uint32_t)(uint16_t)pPlayer->fragInfo[i] | (uint32_t)(uint16_t)pPlayer->fragInfo[i+1]<<16;
    }
    PutWords(out, w, kGlobalWords);
    return kGlobalWords*4;
}

/* The connect list of the active slots, in slot order. */
static void SetActiveSlots(uint32_t nMask)
{
    int nLast = -1, nCount = 0;
    connecthead = -1;
    for (int p = 0; p < kMaxPlayers; p++)
    {
        if (!(nMask & (1u << p)))
            continue;
        if (nLast < 0)
            connecthead = p;
        else
            connectpoint2[nLast] = p;
        connectpoint2[p] = -1;
        nLast = p;
        nCount++;
    }
    gNetPlayers = nCount;
}

void game_net_set_global_record(const uint8_t *bytes)
{
    uint32_t w[kGlobalWords];
    GetWords(bytes, w, kGlobalWords);
    gPlayerScores[0] = (int)w[0];
    gPlayerScores[1] = (int)w[1];
    gKillMgr.at0 = (int)w[2];
    gKillMgr.at4 = (int)w[3];
    gSecretMgr.nAllSecrets = (int)w[4];
    gSecretMgr.nNormalSecretsFound = (int)w[5];
    gSecretMgr.nSuperSecretsFound = (int)w[6];
    gBlueFlagDropped = w[7]&1;
    gRedFlagDropped = (w[7]>>1)&1;
    uint32_t nActive = (w[7]>>8)&255;
    uint32_t nNow = 0;
    for (int p = 0; p < kMaxPlayers; p++)
        if (playerSlotActive(p))
            nNow |= 1u << p;
    if (nNow != nActive)
        SetActiveSlots(nActive);
    /* a thin client's own body first: the others' are checked against its record */
    if (nNetLocal >= 0)
        BindBody(&gPlayer[nNetLocal], (int)(w[8+kSlotWords*nNetLocal]>>16)-1);
    for (int p = 0; p < kMaxPlayers; p++)
    {
        PLAYER *pPlayer = &gPlayer[p];
        const uint32_t *s = &w[8+kSlotWords*p];
        pPlayer->fragCount = S16(s[0]);
        bool bBound = BindBody(pPlayer, (int)(s[0]>>16)-1);
        bNetAlive[p] = (uint8_t)(s[1]&1);
        if (bBound)
        {
            /* alive or not; the HUD record has the viewed player's health */
            if ((s[1]&1) && pPlayer->pXSprite->health == 0)
                pPlayer->pXSprite->health = 1;
            else if (!(s[1]&1))
                pPlayer->pXSprite->health = 0;
        }
        pPlayer->teamId = (int)((s[1]>>1)&7);
        pPlayer->hasFlag = (char)((s[1]>>4)&3);
        pPlayer->curWeapon = (char)((s[1]>>6)&15);
        pPlayer->posture = (int)((s[1]>>10)&3);
        pPlayer->lifeMode = (int)((s[1]>>12)&3);
        pPlayer->flashEffect = (s[1]>>14)&1;
        for (int i = 0; i < 4; i++)
        {
            int *pTime = &pPlayer->pwUpTime[kLookPowerUps[i]];
            if (((s[1]>>(15+i))&1) && !*pTime)
                *pTime = 1;
            else if (!((s[1]>>(15+i))&1))
                *pTime = 0;
        }
        for (int i = 0; i < kMaxPlayers; i += 2)
        {
            pPlayer->fragInfo[i] = S16(s[2+i/2]);
            pPlayer->fragInfo[i+1] = S16(s[2+i/2]>>16);
        }
    }
}

/* ---- extras (NET.md G8) ----
 * Sprite, 4 bytes, what game_view_sprites reads of a sprite's extension:
 * bits 0-13 target + 1 (0: none or out of range), 14 state, 15 the hand's
 * choking state, 16 the last move's floor hit non-zero, 17 burning,
 * 18-19 respawnPending, 20 data2 non-zero, 21-24 the detail level
 * (qsprite_filler, at most 15), 25-31 data1 (0..127: a switch's frame, a
 * saw's). Sector, 12 bytes: busy (17 bits) and state, the floor's and the
 * ceiling's velocity. Wall: none. Setting writes only what differs from what
 * the bits say, so the server's own bytes change nothing. */
static int Clip7(int n) { return ClipRange(n, 0, 127); }

void game_net_sprite_extra(int32_t nSprite, uint8_t *out)
{
    uint32_t v = (uint32_t)ClipHigh((unsigned char)qsprite_filler[nSprite], 15) << 21;
    int nXSprite = sprite[nSprite].extra;
    if (nXSprite > 0 && nXSprite < kMaxXSprites)
    {
        XSPRITE *pXSprite = &xsprite[nXSprite];
        int nTarget = pXSprite->target;
        if (nTarget >= -1 && nTarget < 0x3fff-1)
            v |= (uint32_t)(nTarget+1);
        v |= (uint32_t)(pXSprite->state&1) << 14;
        v |= (uint32_t)(pXSprite->aiState == &hand13A3B4) << 15;
        v |= (uint32_t)(gSpriteHit[nXSprite].florhit != 0) << 16;
        v |= (uint32_t)(pXSprite->burnTime > 0) << 17;
        v |= (uint32_t)(pXSprite->respawnPending&3) << 18;
        v |= (uint32_t)(pXSprite->data2 != 0) << 20;
        v |= (uint32_t)Clip7(pXSprite->data1) << 25;
    }
    Put32(out, v);
}

void game_net_set_sprite_extra(int32_t nSprite, const uint8_t *bytes)
{
    uint32_t v = Get32(bytes);
    if (ClipHigh((unsigned char)qsprite_filler[nSprite], 15) != (int)((v>>21)&15))
        qsprite_filler[nSprite] = (char)((v>>21)&15);
    int nXSprite = sprite[nSprite].extra;
    if (nXSprite <= 0 || nXSprite >= kMaxXSprites)
        return;
    XSPRITE *pXSprite = &xsprite[nXSprite];
    if (v & 0x3fff)
        pXSprite->target = (int)(v&0x3fff)-1;
    else if (pXSprite->target < -1 || pXSprite->target >= 0x3fff-1)
        ; /* out of the extra's range: kept */
    else
        pXSprite->target = -1;
    pXSprite->state = (v>>14)&1;
    if ((v>>15)&1)
        pXSprite->aiState = &hand13A3B4;
    else if (pXSprite->aiState == &hand13A3B4)
        pXSprite->aiState = NULL;
    if (!((v>>16)&1))
        gSpriteHit[nXSprite].florhit = 0;
    else if (!gSpriteHit[nXSprite].florhit)
        gSpriteHit[nXSprite].florhit = 0x4000 | sprite[nSprite].sectnum;
    if (!((v>>17)&1))
        pXSprite->burnTime = 0;
    else if (!pXSprite->burnTime)
        pXSprite->burnTime = 1;
    pXSprite->respawnPending = (v>>18)&3;
    if (!((v>>20)&1))
        pXSprite->data2 = 0;
    else if (!pXSprite->data2)
        pXSprite->data2 = 1;
    if (Clip7(pXSprite->data1) != (int)((v>>25)&127))
        pXSprite->data1 = (int)((v>>25)&127);
}

void game_net_sector_extra(int32_t nSector, uint8_t *out)
{
    int nXSector = sector[nSector].extra;
    uint32_t v = 0;
    if (nXSector > 0 && nXSector < kMaxXSectors)
        v = (uint32_t)xsector[nXSector].busy | (uint32_t)xsector[nXSector].state<<17;
    Put32(out, v);
    Put32(out+4, (uint32_t)velFloor[nSector]);
    Put32(out+8, (uint32_t)velCeil[nSector]);
}

void game_net_set_sector_extra(int32_t nSector, const uint8_t *bytes)
{
    int nXSector = sector[nSector].extra;
    uint32_t v = Get32(bytes);
    if (nXSector > 0 && nXSector < kMaxXSectors)
    {
        xsector[nXSector].busy = v & 0x1ffff;
        xsector[nXSector].state = (v>>17)&1;
    }
    velFloor[nSector] = (int)Get32(bytes+4);
    velCeil[nSector] = (int)Get32(bytes+8);
}

void game_net_wall_extra(int32_t nWall, uint8_t *out)
{
    (void)nWall;
    (void)out;
}

void game_net_set_wall_extra(int32_t nWall, const uint8_t *bytes)
{
    (void)nWall;
    (void)bytes;
}

int32_t game_net_player_sprite(int32_t player)
{
    if (player < 0 || player >= kMaxPlayers || !playerSlotActive(player) || !gPlayer[player].pSprite)
        return -1;
    return gPlayer[player].nSprite;
}

/* Dead from the killing blow (health 0) until playerStart's respawn gives
 * the new body its health, which is also when its input moves it again. */
int32_t game_net_player_alive(int32_t player)
{
    if (player < 0 || player >= kMaxPlayers)
        return 0;
    if (nNetLocal >= 0)
        return bNetAlive[player];
    const PLAYER *pPlayer = &gPlayer[player];
    return playerSlotActive(player) && HasBody(pPlayer) && pPlayer->pXSprite->health > 0;
}

int32_t game_net_player_angle(int32_t player)
{
    if (player < 0 || player >= kMaxPlayers)
        return 0;
    return gPlayer[player].q16ang;
}

/* ---- server: slots (NET.md G5) ---- */
static void SlotName(int nPlayer, const char *pzName)
{
    char *pName = gProfile[nPlayer].name;
    memset(pName, 0, MAXPLAYERNAME);
    for (int i = 0; pzName && pzName[i] && i < MAXPLAYERNAME-1; i++)
        pName[i] = pzName[i];
}

void game_net_player_slot(int32_t player, int32_t active, const char *name)
{
    if (player < 0 || player >= kMaxPlayers)
        return;
    PLAYER *pPlayer = &gPlayer[player];
    bool bActive = playerSlotActive(player);
    if (!active)
    {
        if (!bActive)
            return;
        /* the reference's netPlayerQuit, keeping numplayers (the slots) */
        if (pPlayer->hasFlag & 1)
            playerDropFlag(pPlayer, kItemFlagA);
        if (pPlayer->hasFlag & 2)
            playerDropFlag(pPlayer, kItemFlagB);
        if (pPlayer->pSprite && pPlayer->pSprite->extra > 0)
            seqKill(3, pPlayer->pSprite->extra);
        if (pPlayer->pSprite && pPlayer->pSprite->statnum < kMaxStatus)
            actPostSprite(pPlayer->nSprite, kStatFree);
        uint32_t nMask = 0;
        for (int p = connecthead; p >= 0; p = connectpoint2[p])
            if (p != player)
                nMask |= 1u << p;
        SetActiveSlots(nMask);
        if (gView == pPlayer)
            gView = gMe;
        return;
    }
    if (name)
        SlotName(player, name);
    if (bActive)
        return;
    uint32_t nMask = 1u << player;
    for (int p = connecthead; p >= 0; p = connectpoint2[p])
        nMask |= 1u << p;
    SetActiveSlots(nMask);
    if (player >= numplayers)
        numplayers = player+1;
    PROFILE *pProfile = &gProfile[player];
    pProfile->skill = gSkill;
    pProfile->nAutoAim = gAutoAim;
    pProfile->nWeaponSwitch = gWeaponSwitch;
    /* playerInit: a new player in the slot, with no frags either way */
    memset(pPlayer, 0, sizeof(PLAYER));
    pPlayer->nPlayer = player;
    pPlayer->teamId = gGameOptions.nGameType == kGameTypeTeams ? (player&1) : player;
    for (int p = 0; p < kMaxPlayers; p++)
        gPlayer[p].fragInfo[player] = 0;
    playerReset(pPlayer);
    playerStart(player, 0);
    gChokeCounter[player] = 0;
}

/* ---- client: thin mode ---- */
void game_set_mode(int32_t mode)
{
    gThinMarker = NULL; /* the link markers' copies are thin mode's, per map */
    if (mode == GAME_RUN_LOCAL)
    {
        nNetLocal = -1;
        game_init();
    }
}

void game_net_thin_map_start(const game_map_t *map, const game_match_t *match, int32_t player)
{
    eng_code_run("ginit", kGInitThin);
    MatchStartThin(match);
    for (int p = 0; p < kMaxPlayers; p++)
    {
        PLAYER *pPlayer = &gPlayer[p];
        memset(pPlayer, 0, sizeof(PLAYER));
        pPlayer->nPlayer = p;
        pPlayer->nSprite = -1;
        pPlayer->pDudeInfo = &dudeInfo[kDudePlayer1 + p - kDudeBase];
        playerResetPosture(pPlayer);
        pPlayer->teamId = gGameOptions.nGameType == kGameTypeTeams ? (p&1) : p;
        pPlayer->weaponQav = -1;
        pPlayer->qavCallback = -1;
        pPlayer->fraggerId = -1;
        pPlayer->packItemId = -1;
        pPlayer->voodooTarget = -1;
    }
    nNetLocal = ClipRange(player, 0, kMaxPlayers-1);
    memset(bNetAlive, 0, sizeof(bNetAlive));
    myconnectindex = nNetLocal;
    gMe = gView = &gPlayer[nNetLocal];
    StartLevelThin(map);
    const char *names[1] = { "mp" };
    eng_code_units(names, gGameOptions.nGameType != kGameTypeSinglePlayer ? 1 : 0);
}

void game_net_predict(int32_t player, const game_input_t *cmd, int32_t first)
{
    PLAYER *pPlayer = &gPlayer[player];
    if (!HasBody(pPlayer) || !viewBodyPresent(pPlayer))
        return;
    GINPUT g;
    ToGINPUT(cmd, &g);
    gNetPredict = 1;
    gNetPredictFirst = first != 0;
    playerLatchInput(pPlayer, &g);
    playerProcess(pPlayer);
    spritetype *pSprite = pPlayer->pSprite;
    seqProcessOne(3, pSprite->extra, kTicsPerFrame);
    if (!(pSprite->flags & 32))
        actMoveDudeStep(pSprite);
    gNetPredict = gNetPredictFirst = 0;
}

void game_net_unview(void)
{
    SectorLightingUndo();
}

void game_net_event(const void *bytes, uint32_t n)
{
    const uint8_t *b = (const uint8_t *)bytes;
    if (n < 18 || b[0] != GAME_NET_EV_NAME || b[1] >= kMaxPlayers)
        return;
    char zName[MAXPLAYERNAME];
    memcpy(zName, b+2, MAXPLAYERNAME);
    zName[MAXPLAYERNAME-1] = 0;
    SlotName(b[1], zName);
}

/* The clocks as local play leaves them for the view after tick `tick`: the
 * frame clock and level time advanced by it, the real-time clock where
 * game_tick set it for that tick (its start). */
void game_net_client_tick(uint32_t tick)
{
    gFrame = (int)tick;
    gLevelTime = (int)tick;
    gFrameClock = (ClockTicks)tick*kTicsPerFrame;
    totalclock = tick ? (ClockTicks)(tick-1)*kTicsPerFrame : 0;
    viewUpdateDelirium();
    viewUpdateShake();
}
