/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/loadsave.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --skill: the skill the front end's menu chose (game_new) is
 * the one the game plays at on every path from the menu: a new game, the
 * front end's save (the stream saved, game_new and the map started as its
 * base, game_load back), a load after a game at another skill, the next
 * level (kGameFlagContinuing) after that load and after a new game, and a
 * new game after quitting a game at another skill. At each: gSkill, the
 * three difficulties and the profile's skill; the player's damage table
 * (the reference's Handicap, set by playerSetRace: at map start through
 * playerStart, after a load by LoadGame) and an enemy's (DudeDifficulty,
 * actInit); and one known hit (a cultist's bullet of 20 points, no armour)
 * taken by the player, its health loss against the reference's scaling.
 * The tables' numbers are the reference's (player.cpp Handicap,
 * actor.cpp DudeDifficulty). Negative control: the player's table as a
 * load left it before game_load ended with playerSetRace (the enemies'
 * DudeDifficulty) must be caught at skill 0. */
#include <stdio.h>
#include <string.h>
#include "host.h"
#include "common_game.h"
#include "eventq.h"
#include "levels.h"
#include "loadsave.h"
#include "player.h"
#include "route.h"
#include "savecheck.h"

static const int kHandicap[5] = { 144, 208, 256, 304, 368 };
static const int kDudeDifficulty[5] = { 512, 384, 256, 208, 160 };
enum { kHitDamage = 20<<4, kPlayTicks = 30 };
static int nSkillPool, nSkillGrowth, nSkillFailed, nSkillChecks;
static uint8_t savedBytes[1u << 20];
static uint32_t nSavedBytes;

static void Start(const char *pzMap)
{
    char name[16];
    int i = 0;
    for (; pzMap[i] && i < 15; i++)
        name[i] = pzMap[i] >= 'a' && pzMap[i] <= 'z' ? pzMap[i]-32 : pzMap[i];
    name[i] = 0;
    game_map_t map;
    host_load_map(name, nSkillPool, nSkillGrowth, &map);
    game_map_start(&map);
}

static void PlayIdle(int nTicks)
{
    game_input_t gi;
    memset(&gi, 0, sizeof(gi));
    for (int i = 0; i < nTicks; i++)
        game_tick(&gi, 1);
}

/* The first enemy of the map (-1: none; the hit then comes from the player). */
static int FirstEnemy(void)
{
    for (int i = headspritestat[kStatDude]; i >= 0; i = nextspritestat[i])
        if (!IsPlayerSprite(&sprite[i]))
            return i;
    return -1;
}

/* The state at skill s after pzWhat; the hit leaves the player hurt. */
static int Check(const char *pzWhat, int s)
{
    PLAYER *p = &gPlayer[0];
    DUDEINFO *pPlayerInfo = &dudeInfo[kDudePlayer1-kDudeBase];
    DUDEINFO *pCultist = &dudeInfo[kDudeCultistTommy-kDudeBase];
    int bOptions = gSkill == s && gGameOptions.nDifficulty == s && gGameOptions.nDifficultyQuantity == s
        && gGameOptions.nDifficultyHealth == s && gProfile[0].skill == s;
    int bTables = p->pDudeInfo == pPlayerInfo && p->lifeMode == kModeHuman;
    for (int j = 0; j < kDamageMax; j++)
    {
        bTables &= pPlayerInfo->curDamage[j] == mulscale8(kHandicap[s], pPlayerInfo->startDamage[j]);
        bTables &= pCultist->curDamage[j] == mulscale8(kDudeDifficulty[s], pCultist->startDamage[j]);
    }
    int nEnemy = FirstEnemy();
    for (int i = 0; i < 3; i++)
        p->armor[i] = 0;
    p->pXSprite->health = 100<<4;
    actDamageSprite(nEnemy, p->pSprite, kDamageBullet, kHitDamage);
    int nLoss = (100<<4)-p->pXSprite->health;
    int nWant = mulscale8(kHitDamage, mulscale8(kHandicap[s], pPlayerInfo->startDamage[kDamageBullet]));
    int bPass = bOptions && bTables && nLoss == nWant;
    printf("skill %d: %s: gSkill %d, difficulty %d/%d/%d, profile %d; player bullet factor %d (want %d), cultist %d (want %d); "
        "hit %d from type %d: loss %d (want %d): %s\n", s, pzWhat, gSkill, gGameOptions.nDifficulty,
        gGameOptions.nDifficultyQuantity, gGameOptions.nDifficultyHealth, gProfile[0].skill,
        pPlayerInfo->curDamage[kDamageBullet], mulscale8(kHandicap[s], pPlayerInfo->startDamage[kDamageBullet]),
        pCultist->curDamage[kDamageBullet], mulscale8(kDudeDifficulty[s], pCultist->startDamage[kDamageBullet]),
        kHitDamage, nEnemy >= 0 ? sprite[nEnemy].type : -1, nLoss, nWant, bPass ? "PASS" : "FAIL");
    nSkillChecks++;
    nSkillFailed += !bPass;
    return bPass;
}

/* The level's end through its exit channel and the next map's start, the
 * player carried (kGameFlagContinuing: his health, 77, kept). */
static int NextLevel(void)
{
    PLAYER *p = &gPlayer[0];
    game_input_t gi;
    game_stop_t stop;
    p->pXSprite->health = 77<<4;
    evSend(p->nSprite, OBJ_SPRITE, kChannelLevelExitNormal, kCmdOn, p->nSprite);
    memset(&gi, 0, sizeof(gi));
    game_tick(&gi, 1);
    game_stop_info(&stop);
    if (stop.reason != GAME_STOP_EXIT_NORMAL)
        return 0;
    game_map_t map;
    host_load_map(stop.next_map, nSkillPool, nSkillGrowth, &map);
    game_map_start(&map);
    return gPlayer[0].pXSprite->health == 77<<4;
}

/* The front end's save (engine/ui: the base is a new game of the same map
 * at the same skill, then game_load of the saved stream). */
static void FrontSave(int s)
{
    nSavedBytes = game_save(savedBytes, sizeof(savedBytes));
    if (nSavedBytes > sizeof(savedBytes))
        sys_error("skill: save of %u bytes", (unsigned)nSavedBytes);
    game_new(0, s);
    Start("e1m1");
    if (game_load(savedBytes, nSavedBytes) != 0)
        sys_error("skill: game_load refused its own save");
    if (!SaveCheckXCount("skill: the front end's load", 0))
        sys_error("skill: extension records in use counted differently after the front end's load");
}

static void Skill(int s)
{
    int nOther = (s+2)%5;
    game_new(0, nOther); /* a game at another skill, quit to the title */
    Start("e1m1");
    PlayIdle(kPlayTicks);
    game_new(0, s);
    Start("e1m1");
    Check("new game E1M1 after a game at another skill", s);
    game_new(0, s);
    Start("e1m1");
    PlayIdle(kPlayTicks);
    FrontSave(s);
    Check("the front end's save at E1M1 tick 30", s);
    game_new(6, nOther);
    Start("cp01");
    PlayIdle(kPlayTicks);
    game_new(0, s);
    Start("e1m1");
    if (game_load(savedBytes, nSavedBytes) != 0)
        sys_error("skill: game_load refused the save");
    if (!SaveCheckXCount("skill: the load after CP01", 0))
        sys_error("skill: extension records in use counted differently after the load");
    Check("the save loaded after a CP01 game at another skill", s);
    if (!NextLevel())
        sys_error("skill: E1M1's exit did not start the next level");
    Check("E1M2 after the loaded E1M1's exit", s);
    game_new(0, s);
    Start("e1m1");
    if (!NextLevel())
        sys_error("skill: E1M1's exit did not start the next level");
    Check("E1M2 after a new game's E1M1 exit", s);
}

int RunSkillCheck(const char *pzData, int nPool, int nGrowth)
{
    nSkillPool = nPool;
    nSkillGrowth = nGrowth;
    setvbuf(stdout, NULL, _IOLBF, 0); /* the lines before a sys_error */
    host_open(pzData);
    game_init();
    for (int s = 0; s < 5; s++)
        Skill(s);
    int nFailed = nSkillFailed, nChecks = nSkillChecks;
    printf("skill: %d of %d checks equal to the reference: %s\n", nChecks-nFailed, nChecks, nFailed ? "FAIL" : "PASS");
    /* The negative control: a skill-0 game with the player's table the
     * enemies' (what game_load left before it ended with playerSetRace). */
    game_new(0, 0);
    Start("e1m1");
    DUDEINFO *pPlayerInfo = &dudeInfo[kDudePlayer1-kDudeBase];
    for (int j = 0; j < kDamageMax; j++)
        pPlayerInfo->curDamage[j] = mulscale8(kDudeDifficulty[0], pPlayerInfo->startDamage[j]);
    int bCaught = !Check("negative control: the player's table the enemies'", 0);
    printf("skill: negative control (player's table from DudeDifficulty at skill 0): %s\n", bCaught ? "PASS (caught)" : "FAIL (not caught)");
    return nFailed == 0 && bCaught ? 0 : 1;
}
