/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6 (the pick-up rules a pack follows); see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --drop-packs (host test code): docs/specs/blood-droppack.md
 * 3 item 1 on BB1. A player with a known kit dies with the option on: the
 * pack holds the kit without armour, power-ups and keys, with the picture
 * of his weapon; another player takes it and gets exactly what fits; the
 * respawned owner takes it back (and the picture of a pitchfork death is
 * the last weapon held); an untaken pack is there 899 ticks after the
 * death and gone after 900; a pack saved and loaded at tick 300 keeps its
 * contents and its 600 remaining ticks; a map start clears the packs; a
 * player with the pitchfork alone drops nothing; with the option off no
 * pack and no entry. Negative control: the kit check with one ammo count
 * of the pack altered must fail. One process per case. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "actor.h"
#include "blood.h"
#include "db.h"
#include "droppack.h"
#include "levels.h"
#include "player.h"
#include "route.h"

static int nPackPool, nPackGrowth, nFails;

static void Check(int bPass, const char *pzWhat)
{
    printf("drop-packs: %s: %s\n", pzWhat, bPass ? "PASS" : "FAIL");
    if (!bPass)
        nFails++;
}

static void StartMatch(int nPlayers, const char *pzMap, int bDropPacks)
{
    game_match_t m;
    memset(&m, 0, sizeof(m));
    m.mode = GAME_MODE_BLOODBATH;
    m.players = nPlayers;
    m.episode = 4;
    m.skill = 2;
    m.friendly_fire = 1;
    m.drop_packs = bDropPacks;
    game_new_match(&m);
    game_map_t map;
    host_load_map(pzMap, nPackPool, nPackGrowth, &map);
    game_map_start(&map);
}

static void Ticks(int nTicks, int nUsePlayer)
{
    game_input_t in[GAME_PLAYERS_MAX];
    memset(in, 0, sizeof(in));
    if (nUsePlayer >= 0)
        in[nUsePlayer].buttons = GAME_IN_USE;
    for (int t = 0; t < nTicks; t++)
        game_tick(in, numplayers);
}

static void Kill(int nVictim)
{
    actDamageSprite(gPlayer[nVictim == 0].nSprite, gPlayer[nVictim].pSprite, kDamageExplode, 1000<<4);
}

/* The victim's kit: four weapons (tommy gun in hand), four ammo types,
 * medkit 60, a full crystal ball, jump boots at half; armour, a power-up
 * and a key the pack must not hold. */
static void GiveKit(PLAYER *p, int nWeapon)
{
    p->hasWeapon[kWeaponShotgun] = p->hasWeapon[kWeaponTommy] = p->hasWeapon[kWeaponNapalm] = p->hasWeapon[kWeaponTNT] = 1;
    p->curWeapon = (char)nWeapon;
    p->ammoCount[2] = 40; p->ammoCount[3] = 300; p->ammoCount[4] = 20; p->ammoCount[5] = 7;
    p->packSlots[kPackMedKit].curAmount = 60;
    p->packSlots[kPackCrystalBall].curAmount = 100;
    p->pwUpTime[kPwUpCrystalBall] = gPowerUpInfo[kPwUpCrystalBall].bonusTime;
    p->packSlots[kPackJumpBoots].curAmount = 50;
    p->pwUpTime[kPwUpJumpBoots] = gPowerUpInfo[kPwUpJumpBoots].bonusTime/2;
    p->armor[0] = 100; p->armor[1] = 50; p->armor[2] = 25;
    p->pwUpTime[kPwUpShadowCloak] = 600;
    p->hasKey[1] = 1;
}

/* The one live pack (entry and sprite), or NULL; *pCount the live entries. */
static DROPPACK *OnlyPack(int *pCount)
{
    DROPPACK *pFound = NULL;
    *pCount = 0;
    for (int i = 0; i < kDropPackMax; i++)
    {
        if (!gDropPacks->pack[i].nTicks)
            continue;
        (*pCount)++;
        pFound = &gDropPacks->pack[i];
    }
    return *pCount == 1 ? pFound : NULL;
}

static int PackSprites(void)
{
    int n = 0;
    for (int i = headspritestat[kStatItem]; i >= 0; i = nextspritestat[i])
        n += sprite[i].type == kItemDropPack;
    return n;
}

/* The pack has the kit of GiveKit: no armour, power-up or key. */
static int PackIsKit(const DROPPACK *p)
{
    int bOk = p->weapons == ((1u<<kWeaponShotgun)|(1u<<kWeaponTommy)|(1u<<kWeaponNapalm)|(1u<<kWeaponTNT));
    static const short ammo[kDropPackAmmo] = { 0, 0, 40, 300, 20, 7 };
    for (int a = 0; a < kDropPackAmmo; a++)
        bOk &= p->ammo[a] == ammo[a];
    bOk &= p->packAmount[kPackMedKit] == 60 && p->packTime[kPackMedKit] == 0;
    bOk &= p->packAmount[kPackDivingSuit] == 0 && p->packTime[kPackDivingSuit] == 0;
    bOk &= p->packAmount[kPackCrystalBall] == 100 && p->packTime[kPackCrystalBall] == gPowerUpInfo[kPwUpCrystalBall].bonusTime;
    bOk &= p->packAmount[kPackBeastVision] == 0 && p->packTime[kPackBeastVision] == 0;
    bOk &= p->packAmount[kPackJumpBoots] == 50 && p->packTime[kPackJumpBoots] == gPowerUpInfo[kPwUpJumpBoots].bonusTime/2;
    return bOk;
}

static void PrintPack(const DROPPACK *p)
{
    printf("drop-packs: pack sprite %d, %d ticks left, weapons 0x%04x, ammo", p->nSprite, p->nTicks, p->weapons);
    for (int a = 0; a < kDropPackAmmo; a++)
        printf(" %d", p->ammo[a]);
    printf(", items");
    for (int s = 0; s < kPackMax; s++)
        printf(" %d/%d", p->packAmount[s], p->packTime[s]);
    printf(", picture %d\n", sprite[p->nSprite].picnum);
}

/* The pack's sprite onto player nPlayer's feet (in his sector). */
static void PackTo(const DROPPACK *p, int nPlayer)
{
    const spritetype *s = gPlayer[nPlayer].pSprite;
    spritetype *pPack = &sprite[p->nSprite];
    pPack->x = s->x; pPack->y = s->y; pPack->z = s->z;
    changespritesect(p->nSprite, s->sectnum);
}

/* No item but the pack within player nPlayer's pick-up reach (CheckPickUp's
 * box), so one tick there takes the pack alone. */
static int PackAloneInReach(int nPlayer, int nPack)
{
    const spritetype *s = gPlayer[nPlayer].pSprite;
    for (int i = headspritestat[kStatItem]; i >= 0; i = nextspritestat[i])
        if (i != nPack && klabs(s->x-sprite[i].x)>>4 <= 48 && klabs(s->y-sprite[i].y)>>4 <= 48)
            return 0;
    return 1;
}

static void CaseKit(int bNegative)
{
    StartMatch(2, "BB1", 1);
    Ticks(5, -1);
    GiveKit(&gPlayer[1], kWeaponTommy);
    Kill(1);
    int nCount;
    DROPPACK *p = OnlyPack(&nCount);
    Check(p != NULL && PackSprites() == 1, "one pack at the death");
    if (!p)
        return;
    PrintPack(p);
    if (bNegative)
        p->ammo[3]++;
    Check(PackIsKit(p), "the pack holds the kit without armour, power-ups and keys");
    if (bNegative)
        return;
    Check(sprite[p->nSprite].picnum == gWeaponItemData[kItemWeaponTommygun-kItemWeaponBase].picnum,
        "its picture is the tommy gun's pickup");
    Check(dropPackIsLive(p->nSprite) && dropPackValue(p->nSprite) > 0, "the bots' calls see a live pack of some value");
    /* Player 1 takes it: what fits. */
    PLAYER *q = &gPlayer[0];
    q->hasWeapon[kWeaponShotgun] = 1;
    q->ammoCount[2] = 90; q->ammoCount[3] = 0; q->ammoCount[4] = 95; q->ammoCount[5] = 50;
    q->packSlots[kPackMedKit].curAmount = 70;
    q->packSlots[kPackJumpBoots].curAmount = 100;
    q->pwUpTime[kPwUpJumpBoots] = gPowerUpInfo[kPwUpJumpBoots].bonusTime;
    q->armor[0] = q->armor[1] = q->armor[2] = 10;
    bool keys[8];
    memcpy(keys, q->hasKey, sizeof(keys));
    int nPack = p->nSprite;
    PackTo(p, 0);
    Check(PackAloneInReach(0, nPack), "no other item within player 1's reach");
    memset(host_msg_to_text, 0, sizeof(host_msg_to_text));
    Ticks(1, -1);
    printf("drop-packs: player 1 after: weapons");
    for (int w = 0; w < kWeaponMax; w++)
        if (q->hasWeapon[w])
            printf(" %d", w);
    printf(", ammo %d %d %d %d, medkit %d, crystal ball %d/%d, jump boots %d/%d, armour %d %d %d, message \"%s\"\n",
        q->ammoCount[2], q->ammoCount[3], q->ammoCount[4], q->ammoCount[5], q->packSlots[kPackMedKit].curAmount,
        q->packSlots[kPackCrystalBall].curAmount, q->pwUpTime[kPwUpCrystalBall], q->packSlots[kPackJumpBoots].curAmount,
        q->pwUpTime[kPwUpJumpBoots], q->armor[0], q->armor[1], q->armor[2], host_msg_to_text[0]);
    int bWeapons = 1;
    for (int w = kWeaponFlare; w <= kWeaponRemoteTNT; w++)
        bWeapons &= q->hasWeapon[w] == (w == kWeaponShotgun || w == kWeaponTommy || w == kWeaponNapalm || w == kWeaponTNT);
    Check(bWeapons, "the taker gets the weapons he lacked");
    Check(q->ammoCount[2] == 100 && q->ammoCount[3] == 300 && q->ammoCount[4] == 100 && q->ammoCount[5] == 50,
        "ammo up to the limits (shells 90+40 -> 100, bullets 300, gasoline 95+20 -> 100, TNT full stays 50)");
    Check(q->packSlots[kPackMedKit].curAmount == 100 && q->packSlots[kPackCrystalBall].curAmount == 100
        && q->pwUpTime[kPwUpCrystalBall] == gPowerUpInfo[kPwUpCrystalBall].bonusTime
        && q->packSlots[kPackJumpBoots].curAmount == 100 && q->pwUpTime[kPwUpJumpBoots] == gPowerUpInfo[kPwUpJumpBoots].bonusTime,
        "items up to the limits (medkit 70+60 -> 100, a crystal ball, full jump boots unchanged)");
    Check(q->armor[0] == 10 && q->armor[1] == 10 && q->armor[2] == 10 && !q->pwUpTime[kPwUpShadowCloak]
        && !memcmp(keys, q->hasKey, sizeof(keys)),
        "no armour, power-up or key from the pack");
    Check(!strcmp(host_msg_to_text[0], "Picked up a pack"), "the message to the taker");
    Check(PackSprites() == 0 && sprite[nPack].statnum != kStatItem && !OnlyPack(&nCount) && nCount == 0,
        "the pack is removed");
}

static void CaseOwner(void)
{
    StartMatch(2, "BB1", 1);
    Ticks(5, -1);
    /* player 1 out of the way (dead, not respawned): he stands by player
     * 2's start and would take the pack */
    Kill(0);
    GiveKit(&gPlayer[1], kWeaponPitchfork);
    Kill(1);
    int nCount;
    DROPPACK *p = OnlyPack(&nCount);
    Check(p != NULL, "one pack at the pitchfork death");
    if (!p)
        return;
    int nPack = p->nSprite;
    Check(gWeaponItemData[kItemWeaponTNT-kItemWeaponBase].type == kWeaponTNT
        && sprite[nPack].picnum == gWeaponItemData[kItemWeaponTNT-kItemWeaponBase].picnum,
        "pitchfork in hand: the picture of the last weapon held in the game's order (TNT)");
    Ticks(120, -1);
    Ticks(1, 1);
    Ticks(2, -1);
    PLAYER *q = &gPlayer[1];
    Check(q->pXSprite->health > 0 && !q->hasWeapon[kWeaponTommy] && !q->ammoCount[3], "the owner respawned with nothing");
    p = dropPackOf(nPack);
    Check(p != NULL, "the pack is still there");
    if (!p)
        return;
    PackTo(p, 1);
    Check(PackAloneInReach(1, nPack), "no other item within player 2's reach");
    Ticks(1, -1);
    int bWeapons = 1;
    for (int w = kWeaponFlare; w <= kWeaponRemoteTNT; w++)
        bWeapons &= q->hasWeapon[w] == (w == kWeaponShotgun || w == kWeaponTommy || w == kWeaponNapalm || w == kWeaponTNT);
    printf("drop-packs: owner after: ammo %d %d %d %d, medkit %d, crystal ball %d/%d, jump boots %d/%d, armour %d\n",
        q->ammoCount[2], q->ammoCount[3], q->ammoCount[4], q->ammoCount[5], q->packSlots[kPackMedKit].curAmount,
        q->packSlots[kPackCrystalBall].curAmount, q->pwUpTime[kPwUpCrystalBall], q->packSlots[kPackJumpBoots].curAmount,
        q->pwUpTime[kPwUpJumpBoots], q->armor[0]);
    Check(bWeapons && q->ammoCount[2] == 40 && q->ammoCount[3] == 300 && q->ammoCount[4] == 20 && q->ammoCount[5] == 7
        && q->packSlots[kPackMedKit].curAmount == 60 && q->packSlots[kPackCrystalBall].curAmount == 100
        && q->pwUpTime[kPwUpCrystalBall] == gPowerUpInfo[kPwUpCrystalBall].bonusTime
        && q->packSlots[kPackJumpBoots].curAmount == 50 && q->pwUpTime[kPwUpJumpBoots] == gPowerUpInfo[kPwUpJumpBoots].bonusTime/2
        && !q->armor[0] && !q->pwUpTime[kPwUpShadowCloak],
        "the respawned owner gets his kit back, without armour and power-ups");
    Check(PackSprites() == 0 && sprite[nPack].statnum != kStatItem, "the pack is removed");
}

/* Both players dead (player 1 with the pitchfork alone: no pack), nobody
 * to take player 2's. */
static DROPPACK *TwoDeaths(void)
{
    StartMatch(2, "BB1", 1);
    Ticks(5, -1);
    Kill(0);
    int nCount;
    OnlyPack(&nCount);
    Check(nCount == 0 && PackSprites() == 0, "the pitchfork alone, no ammo, no items: no pack");
    GiveKit(&gPlayer[1], kWeaponTommy);
    Kill(1);
    return OnlyPack(&nCount);
}

static void CaseLifetime(void)
{
    DROPPACK *p = TwoDeaths();
    Check(p != NULL, "one pack");
    if (!p)
        return;
    int nPack = p->nSprite;
    Ticks(899, -1);
    int nLeft = p->nTicks, bLive = sprite[nPack].statnum == kStatItem && sprite[nPack].type == kItemDropPack;
    Ticks(1, -1);
    int nCount;
    OnlyPack(&nCount);
    printf("drop-packs: after 899 ticks: %d left, sprite live %d; after 900: sprite statnum %d, entries %d\n", nLeft, bLive,
        sprite[nPack].statnum, nCount);
    Check(bLive && nLeft == 1, "an untaken pack is there 899 ticks after the death");
    Check(nCount == 0 && PackSprites() == 0 && sprite[nPack].statnum != kStatItem, "and gone after 900");
}

static uint8_t *pSave;
static uint32_t nSave;

static void SaveSink(const uint8_t *pBytes, uint32_t nCount, void *pCtx)
{
    (void)pCtx;
    memcpy(pSave+nSave, pBytes, nCount);
    nSave += nCount;
}

static void CaseSave(void)
{
    DROPPACK *p = TwoDeaths();
    Check(p != NULL, "one pack");
    if (!p)
        return;
    int nPack = p->nSprite;
    Ticks(300, -1);
    DROPPACK saved = *p;
    uint64_t h0 = game_state_hash();
    pSave = malloc(4u<<20);
    nSave = 0;
    game_save_sink(SaveSink, NULL);
    Ticks(10, -1);
    uint64_t h10 = game_state_hash();
    int nLoad = game_load(pSave, nSave);
    int nCount;
    p = OnlyPack(&nCount);
    printf("drop-packs: saved at tick 300 (%u bytes), %d ticks left; loaded: %d, hash %s\n", (unsigned)nSave, saved.nTicks, nLoad,
        game_state_hash() == h0 ? "equal" : "differs");
    Check(nLoad == 0 && h10 != h0 && game_state_hash() == h0, "the match's stream loads back to the saved state hash");
    Check(p != NULL && !memcmp(p, &saved, sizeof(saved)) && PackIsKit(p) && p->nTicks == 600,
        "the loaded pack keeps its contents and its 600 remaining ticks");
    Ticks(599, -1);
    int bLive = sprite[nPack].statnum == kStatItem && dropPackOf(nPack) != NULL;
    Ticks(1, -1);
    Check(bLive && !dropPackOf(nPack) && sprite[nPack].statnum != kStatItem, "after the load it is there 599 ticks, gone at 600");
}

static void CaseMapChange(void)
{
    DROPPACK *p = TwoDeaths();
    Check(p != NULL, "one pack");
    game_map_t map;
    host_load_map("BB2", nPackPool, nPackGrowth, &map);
    game_map_start(&map);
    int nCount;
    OnlyPack(&nCount);
    Check(nCount == 0 && PackSprites() == 0 && gDropPacks->bOn, "a map start clears the packs (the option stays)");
}

static void CaseOff(void)
{
    StartMatch(2, "BB1", 0);
    Ticks(5, -1);
    GiveKit(&gPlayer[1], kWeaponTommy);
    Kill(1);
    Ticks(2, -1);
    int nCount;
    OnlyPack(&nCount);
    Check(!gDropPacks->bOn && nCount == 0 && PackSprites() == 0, "option off: no pack");
}

int RunDropPacks(const char *pzData, int nPool, int nGrowth)
{
    nPackPool = nPool;
    nPackGrowth = nGrowth;
    host_open(pzData);
    game_init();
    static void (*const cases[])(void) = { CaseOwner, CaseLifetime, CaseSave, CaseMapChange, CaseOff };
    int nCases = (int)(sizeof(cases)/sizeof(cases[0]));
    int nResult = 0;
    for (int c = 0; c < nCases+2; c++)
    {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            if (c < nCases)
                cases[c]();
            else
                CaseKit(c == nCases+1);
            fflush(stdout);
            _exit(nFails ? 1 : 0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 3;
        if (!WIFEXITED(status))
            printf("drop-packs: case %d crashed (signal %d)\n", c, WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        if (c == nCases+1)
        {
            printf("drop-packs: negative: the kit check with one ammo count of the pack altered fails: %s\n",
                code == 1 ? "PASS" : "FAIL");
            code = code == 1 ? 0 : 1;
        }
        if (code > nResult)
            nResult = code;
    }
    printf("drop-packs: %s\n", nResult ? "FAIL" : "PASS");
    return nResult;
}
