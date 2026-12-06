/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/blood.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --mp-rules (host test code): the local match of D23 in
 * scripted situations, each with the case that must fail it. A match's
 * set-up (players, names, the BloodBath episode flag), each pad to its own
 * player, the per-view camera and 2D layer in every layout (drawing
 * changes no state), every player a sound listener, messages to the right
 * view, saving refused, the frag and time limits (BloodBath and teams)
 * ending the match with its statistics, and a long BloodBath whose gibs
 * would fill the tables (the oldest are recycled instead of the
 * reference's fatal "Out of free XSprites"). One process per case. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "actor.h"
#include "blood.h"
#include "db.h"
#include "levels.h"
#include "player.h"
#include "view.h"
#include "route.h"

static int nRulesPool, nRulesGrowth, nFails;

static void Check(int bPass, const char *pzWhat)
{
    printf("mp-rules: %s: %s\n", pzWhat, bPass ? "PASS" : "FAIL");
    if (!bPass)
        nFails++;
}

static void StartMatch(int nMode, int nPlayers, const char *pzMap, int nFragLimit, int nTimeLimit)
{
    game_match_t m;
    memset(&m, 0, sizeof(m));
    m.mode = nMode;
    m.players = nPlayers;
    m.episode = nMode >= GAME_MODE_BLOODBATH ? 4 : 0;
    m.skill = 2;
    m.monsters = nMode == GAME_MODE_COOP;
    m.friendly_fire = 1;
    m.frag_limit = nFragLimit;
    m.time_limit_ticks = nTimeLimit;
    game_new_match(&m);
    game_map_t map;
    host_load_map(pzMap, nRulesPool, nRulesGrowth, &map);
    game_map_start(&map);
}

/* nTicks ticks of zero input for every player; the first stop. */
static int Ticks(int nTicks, game_stop_t *pStop)
{
    game_input_t in[GAME_PLAYERS_MAX];
    memset(in, 0, sizeof(in));
    for (int t = 0; t < nTicks; t++)
    {
        game_tick(in, numplayers);
        game_stop_info(pStop);
        if (pStop->reason != GAME_STOP_NONE)
            return t+1;
    }
    return nTicks;
}

/* Player nKiller blows up player nVictim, then the victim respawns (use
 * after the death wait). */
static void Frag(int nKiller, int nVictim)
{
    game_stop_t stop;
    actDamageSprite(gPlayer[nKiller].nSprite, gPlayer[nVictim].pSprite, kDamageExplode, 1000<<4);
    Ticks(1, &stop);
    Ticks(120, &stop);
    game_input_t in[GAME_PLAYERS_MAX];
    memset(in, 0, sizeof(in));
    in[nVictim].buttons = GAME_IN_USE;
    game_tick(in, numplayers);
    Ticks(2, &stop);
}

static void CaseSetup(void)
{
    StartMatch(GAME_MODE_BLOODBATH, 4, "BB1", 0, 0);
    int bNames = 1, bSprites = 1;
    for (int i = 0; i < 4; i++)
    {
        char name[16];
        snprintf(name, sizeof(name), "Player %d", i+1);
        bNames &= !strcmp(gProfile[i].name, name) && gProfile[i].skill == 2;
        bSprites &= gPlayer[i].pSprite != NULL && gPlayer[i].pSprite->type == kDudePlayer1+i;
    }
    printf("mp-rules: BB1 4 players: game type %d, numplayers %d, episode %d level %d\n", gGameOptions.nGameType, numplayers,
        gGameOptions.nEpisode, gGameOptions.nLevel);
    Check(numplayers == 4 && gGameOptions.nGameType == kGameTypeBloodBath && bSprites, "a BloodBath match of 4 players starts each player");
    Check(bNames, "players are named Player 1..4 at skill 2");
    Check(game_episode_flags(4) == GAME_EP_BLOODBATH_ONLY && game_episode_flags(0) == 0,
        "game_episode_flags: BLOOD.INI's Episode5 is BloodBath only, Episode1 is not");
    uint8_t buffer[64];
    Check(game_save(buffer, sizeof(buffer)) == 0xFFFFFFFFu, "game_save refuses in a match");
    Check(host_unit_mp, "a match's map start names the code unit mp");
    game_new(0, 2);
    game_map_t map;
    host_load_map("E1M1", nRulesPool, nRulesGrowth, &map);
    game_map_start(&map);
    Check(numplayers == 1 && game_save(buffer, sizeof(buffer)) > sizeof(buffer),
        "negative: game_new after a match is single player again and saves (bytes needed)");
    Check(!host_unit_mp, "a single-player map start drops the code unit mp");
}

/* The guard's negative control: a BloodBath tick with the unit mp taken
 * out of the list must stop naming it (exit 4). */
static void CaseUnitNegative(void)
{
    StartMatch(GAME_MODE_BLOODBATH, 2, "BB1", 0, 0);
    host_unit_mp = 0;
    game_stop_t stop;
    Ticks(1, &stop);
    printf("mp-rules: a tick without the unit ran on\n");
}

/* Each pad drives its own player: player 2 runs forward, the rest stand. */
static void CaseInput(void)
{
    StartMatch(GAME_MODE_COOP, 4, "E1M1", 0, 0);
    int x0[4], y0[4];
    for (int i = 0; i < 4; i++)
        x0[i] = gPlayer[i].pSprite->x, y0[i] = gPlayer[i].pSprite->y;
    game_input_t in[GAME_PLAYERS_MAX];
    memset(in, 0, sizeof(in));
    in[2].forward = 2048;
    in[2].buttons = GAME_IN_RUN;
    for (int t = 0; t < 30; t++)
        game_tick(in, 4);
    int moved[4];
    for (int i = 0; i < 4; i++)
        moved[i] = gPlayer[i].pSprite->x != x0[i] || gPlayer[i].pSprite->y != y0[i];
    printf("mp-rules: coop E1M1 starts: %d,%d %d,%d %d,%d %d,%d; moved %d %d %d %d\n", x0[0], y0[0], x0[1], y0[1], x0[2], y0[2],
        x0[3], y0[3], moved[0], moved[1], moved[2], moved[3]);
    Check(moved[2] && !moved[0] && !moved[1] && !moved[3], "pad 2's input moves player 2 only");
    Check(host_snd_listeners == 4, "every player is a sound listener (eng_snd_listeners count 4)");
    /* negative: the same input given to player 0 moves player 0 */
    memset(in, 0, sizeof(in));
    in[0].forward = 2048;
    int x = gPlayer[0].pSprite->x, y = gPlayer[0].pSprite->y;
    for (int t = 0; t < 30; t++)
        game_tick(in, 4);
    Check(gPlayer[0].pSprite->x != x || gPlayer[0].pSprite->y != y, "negative: pad 0's input moves player 0");
}

/* The crosshair in split views (blood-view.md 5.5, N64 note): one mark per
 * view, blended, mapped like the weapon (the view layer at half scale):
 * (160, 90) zoom 65536 becomes (160, 45) in a half view's 320x100 and
 * (80, 45) in a quarter view's 160x100, zoom 32768. */
static int nMarks, nMarksAt;
static int32_t nMarkX, nMarkY;
static void MarkHook(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle, int32_t picnum, int32_t shade,
    int32_t pal, int32_t stat)
{
    (void)angle; (void)shade; (void)pal;
    if (picnum != 2319)
        return;
    nMarks++;
    nMarksAt += layer == (ENG_2D_VIEW|ENG_2D_BLEND50) && sx == nMarkX<<16 && sy == nMarkY<<16 && zoom == 32768 && stat == 2;
}

static void CheckSplitCrosshair(void)
{
    host_crosshair = 1;
    host_2d_hook = MarkHook;
    for (int nLayout = GAME_LAYOUT_HALF; nLayout <= GAME_LAYOUT_QUARTER; nLayout++)
    {
        nMarks = nMarksAt = 0;
        nMarkX = nLayout == GAME_LAYOUT_QUARTER ? 80 : 160, nMarkY = 45;
        for (int p = 0; p < 4; p++)
        {
            game_view_t v;
            game_view(p, nLayout, &v);
            game_draw_2d(&v);
        }
        printf("mp-rules: crosshair on, %s views: %d marks, %d at (%d, 45) zoom 32768 blended\n",
            nLayout == GAME_LAYOUT_QUARTER ? "quarter" : "half", nMarks, nMarksAt, (int)nMarkX);
        Check(nMarks == 4 && nMarksAt == 4, nLayout == GAME_LAYOUT_QUARTER ?
            "crosshair on: each quarter view's own mark at (80, 45), zoom 32768, blended" :
            "crosshair on: each half view's own mark at (160, 45), zoom 32768, blended");
    }
    host_crosshair = 0;
    nMarks = 0;
    for (int p = 0; p < 4; p++)
    {
        game_view_t v;
        game_view(p, GAME_LAYOUT_QUARTER, &v);
        game_draw_2d(&v);
    }
    host_2d_hook = NULL;
    Check(nMarks == 0, "crosshair off: no mark in any view");
}

/* Each view's camera is its player's; drawing every view in every layout
 * leaves the state hash as it was. */
static void CaseViews(void)
{
    StartMatch(GAME_MODE_BLOODBATH, 4, "BB1", 0, 0);
    game_stop_t stop;
    Ticks(10, &stop);
    uint64_t h0 = game_state_hash();
    int bCamera = 1;
    uint32_t nCalls[3];
    static spritetype tsprite[512];
    for (int nLayout = GAME_LAYOUT_FULL; nLayout <= GAME_LAYOUT_QUARTER; nLayout++)
    {
        uint32_t n0 = host_2d_calls;
        for (int p = 0; p < 4; p++)
        {
            game_view_t v;
            game_view(p, nLayout, &v);
            bCamera &= v.player == p && v.layout == nLayout && v.x == gPlayer[p].pSprite->x;
            int n = 0;
            for (int i = 0; i < kMaxSprites && n < 256; i++)
                if (sprite[i].statnum < kMaxStatus)
                    tsprite[n] = sprite[i], tsprite[n].owner = (int16_t)i, n++;
            game_view_sprites(tsprite, n, 512, &v);
            game_draw_2d(&v);
        }
        nCalls[nLayout] = host_2d_calls-n0;
    }
    printf("mp-rules: 2D calls for 4 views: full %u, half %u, quarter %u\n", (unsigned)nCalls[0], (unsigned)nCalls[1], (unsigned)nCalls[2]);
    Check(bCamera, "game_view(p, layout) gives player p's camera with its player and layout");
    Check(game_state_hash() == h0, "drawing 12 views changes no state");
    CheckSplitCrosshair();
    /* SplitPerf's budget (each 2D call costs 35-70 us on the cart): at most
     * 10 calls per quarter view and 15 per half view. */
    Check(nCalls[2] <= 4*10 && nCalls[1] <= 4*15, "2D calls per view: quarter <= 10, half <= 15");
    /* The same with a full HUD: every armour, a pack item, the tommy gun
     * with ammunition, 3 frags (co-op keys: one row of up to 6 more). */
    for (int p = 0; p < 4; p++)
    {
        PLAYER *pPlayer = &gPlayer[p];
        for (int i = 0; i < 3; i++)
            pPlayer->armor[i] = 3200;
        pPlayer->packSlots[kPackMedKit].curAmount = 100;
        pPlayer->packItemId = kPackMedKit;
        pPlayer->hasWeapon[kWeaponTommy] = 1;
        pPlayer->ammoCount[3] = 100;
        pPlayer->fragCount = 3;
    }
    game_input_t in[GAME_PLAYERS_MAX];
    memset(in, 0, sizeof(in));
    for (int p = 0; p < 4; p++)
        in[p].weapon = kWeaponTommy;
    game_tick(in, 4);
    Ticks(60, &stop);
    for (int nLayout = GAME_LAYOUT_HALF; nLayout <= GAME_LAYOUT_QUARTER; nLayout++)
    {
        uint32_t n0 = host_2d_calls;
        for (int p = 0; p < 4; p++)
        {
            game_view_t v;
            game_view(p, nLayout, &v);
            game_draw_2d(&v);
        }
        nCalls[nLayout] = host_2d_calls-n0;
    }
    printf("mp-rules: 2D calls for 4 views, full HUD (weapon %d): half %u, quarter %u\n", gPlayer[0].curWeapon,
        (unsigned)nCalls[1], (unsigned)nCalls[2]);
    Check(nCalls[2] <= 4*10 && nCalls[1] <= 4*15, "full HUD, 2D calls per view: quarter <= 10, half <= 15");
    Ticks(1, &stop);
    Check(gView == gMe, "the next tick's view is player 0's again (the reference's gView)");
}

/* Messages: a suicide reads "You killed yourself!" in the victim's view
 * and the gSuicide line naming the victim in the others. */
static void CaseMessages(void)
{
    StartMatch(GAME_MODE_BLOODBATH, 3, "BB1", 0, 0);
    game_stop_t stop;
    Ticks(5, &stop);
    memset(host_msg_to_text, 0, sizeof(host_msg_to_text));
    actDamageSprite(gPlayer[1].nSprite, gPlayer[1].pSprite, kDamageExplode, 1000<<4);
    Ticks(1, &stop);
    printf("mp-rules: suicide of player 2: view 1 \"%s\", view 2 \"%s\", view 3 \"%s\"\n", host_msg_to_text[0], host_msg_to_text[1],
        host_msg_to_text[2]);
    Check(!strcmp(host_msg_to_text[1], "You killed yourself!") && strstr(host_msg_to_text[0], "Player 2")
        && !strcmp(host_msg_to_text[0], host_msg_to_text[2]), "the victim's view and the others' read their own suicide lines");
    Check(gPlayer[1].fragCount == -1, "a BloodBath suicide costs a frag");
}

/* The frag limit ends a BloodBath match; the statistics count it. */
static void CaseFragLimit(int nLimit)
{
    StartMatch(GAME_MODE_BLOODBATH, 2, "BB1", nLimit, 0);
    game_stop_t stop;
    Ticks(5, &stop);
    Frag(0, 1);
    game_stop_info(&stop);
    int bAfterOne = stop.reason == GAME_STOP_NONE;
    Frag(0, 1);
    game_stop_info(&stop);
    game_match_stats_t s;
    game_match_stats(&s);
    printf("mp-rules: frag limit %d: stop %d next map %s; frags %d %d, frag_info[0][1] %d, deaths %d %d, time %d\n", nLimit,
        stop.reason, stop.next_map, s.frags[0], s.frags[1], s.frag_info[0][1], s.deaths[0], s.deaths[1], s.time_ticks);
    if (nLimit == 2)
    {
        Check(bAfterOne && stop.reason == GAME_STOP_MATCH_END && !strcasecmp(stop.next_map, "BB1"),
            "frag limit 2: the second frag ends the match, its map next");
        Check(s.players == 2 && s.mode == GAME_MODE_BLOODBATH && s.frags[0] == 2 && s.frag_info[0][1] == 2 && s.deaths[1] == 2,
            "game_match_stats: 2 frags of player 1 over player 2, 2 deaths of player 2");
        uint8_t buffer[64];
        Check(game_save(buffer, sizeof(buffer)) == 0xFFFFFFFFu, "game_save still refuses at the match end");
    }
    else
        Check(stop.reason == GAME_STOP_NONE, "negative: no frag limit, no match end after 2 frags");
}

static void CaseTimeLimit(void)
{
    StartMatch(GAME_MODE_TEAMS, 2, "BB1", 0, 90);
    game_stop_t stop;
    int n = Ticks(200, &stop);
    printf("mp-rules: teams, time limit 90: stop %d after %d ticks (level time %d)\n", stop.reason, n, gLevelTime);
    Check(stop.reason == GAME_STOP_MATCH_END && n == 90, "teams: the time limit ends the match at tick 90");
    StartMatch(GAME_MODE_COOP, 2, "E1M1", 5, 30);
    n = Ticks(60, &stop);
    Check(stop.reason == GAME_STOP_NONE, "negative: co-op has no frag or time limit");
    StartMatch(GAME_MODE_TEAMS, 2, "BB1", 1, 0);
    Ticks(5, &stop);
    Frag(0, 1);
    game_stop_info(&stop);
    printf("mp-rules: teams, frag limit 1: team scores %d %d, stop %d\n", gPlayerScores[0], gPlayerScores[1], stop.reason);
    Check(stop.reason == GAME_STOP_MATCH_END && gPlayerScores[gPlayer[0].teamId] == 1, "teams: a team's score at the frag limit ends the match");
}

/* A long BloodBath (MpGame's measurement: at growth 576 the reference's
 * rule stops after 80-115 explosive deaths, then the sprite pool): with
 * recycling every death completes; the oldest gibs go. */
static void CaseGibs(const char *pzMap, int nDeaths)
{
    StartMatch(GAME_MODE_BLOODBATH, 4, pzMap, 0, 0);
    int nFirstGib = 0;
    for (int d = 1; d <= nDeaths; d++)
    {
        Frag(0, 1 + d % 3);
        if (!nFirstGib && gGibsRecycled)
            nFirstGib = d;
    }
    int nGibs = 0, nLive = 0;
    for (int i = headspritestat[kStatThing]; i >= 0; i = nextspritestat[i])
        nGibs += sprite[i].type == kThingBloodBits || sprite[i].type == kThingBloodChunks;
    for (int i = 0; i < kMaxSprites; i++)
        nLive += sprite[i].statnum < kMaxStatus;
    printf("mp-rules: %s %d explosive deaths: first gib recycled at death %d; gibs recycled %d, extension records reused %d, "
        "effects freed %d; live sprites %d of %d, gib pieces %d, frags of player 1 %d\n", pzMap, nDeaths, nFirstGib, gGibsRecycled,
        gXSpriteRecycled, gEffectsReused, nLive, kMaxSprites, nGibs, gPlayer[0].fragCount);
    Check(gGibsRecycled > 0 && gPlayer[0].fragCount == nDeaths, "every death completes; the oldest gibs are recycled");
}

int RunMpRules(const char *pzData, int nPool, int nGrowth)
{
    nRulesPool = nPool;
    nRulesGrowth = nGrowth;
    host_open(pzData);
    game_init();
    static void (*const cases[])(void) = { CaseSetup, CaseInput, CaseViews, CaseMessages, CaseTimeLimit };
    int nCases = (int)(sizeof(cases)/sizeof(cases[0]));
    int nResult = 0;
    for (int c = 0; c < nCases+6; c++)
    {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            if (c < nCases)
                cases[c]();
            else if (c == nCases)
                CaseFragLimit(2);
            else if (c == nCases+1)
                CaseFragLimit(0);
            else if (c == nCases+2)
                CaseGibs("BB1", 400);
            else if (c == nCases+3)
                CaseGibs("DM1", 400);
            else if (c == nCases+4)
                CaseGibs("CPBB03", 400);
            else
                CaseUnitNegative();
            fflush(stdout);
            _exit(nFails ? 1 : 0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 3;
        if (!WIFEXITED(status))
            printf("mp-rules: case %d crashed (signal %d)\n", c, WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        if (c == nCases+5)
        {
            printf("mp-rules: negative: a match tick without the unit mp stops in the guard: %s\n", code == 4 ? "PASS" : "FAIL");
            code = code == 4 ? 0 : 1;
        }
        if (code > nResult)
            nResult = code;
    }
    printf("mp-rules: %s\n", nResult ? "FAIL" : "PASS");
    return nResult;
}
