/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/blood.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --reset: a new game starts as on a fresh boot after any game.
 * The reference run: a boot, game_new(0, 2), E1M1 started and played
 * kAfterTicks ticks of a fixed input (its stream and hash at map start, its
 * hash after every tick, a save at tick kSaveTick). Then per map of the
 * front end's list (every level of the eight episodes: BLOOD.INI's 54,
 * CRYPTIC.INI's 14) and per skill of kSkills: game_new(episode, skill),
 * the map started and played kDirtyTicks ticks, then game_new(0, 2) and
 * E1M1 started: its stream must be the reference's byte for byte (the save
 * base, docs/formats/n64-save.md 3.1), its hash the reference's at map start
 * and after each of the same kAfterTicks ticks. Then the save of the
 * engine's front end (n64-save.md 3.3): at the save, game_new(0, 2), E1M1
 * started (the base: the reference's stream) and game_load of the saved
 * stream; then a CP01 game (episode 6, skill 4) played; then the load:
 * game_new(0, 2), E1M1 started, its base the save's (accepted), game_load,
 * the loaded hash the saved one and the next ticks the reference's. The
 * negative control: an E3M1 game (skill 1, as in the front end's menu
 * scene that found the leak) with the hit record game_new clears
 * (gHitInfo) put back after game_new must be caught. One process per case,
 * forked from the booted reference. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "gameutil.h"
#include "levels.h"
#include "loadsave.h"
#include "route.h"
#include "savecheck.h"

enum { kDirtyTicks = 90, kAfterTicks = 60, kSaveTick = 30, kMaxPieces = 1 << 16 };
/* Every map at every skill (the menu scene's eight games used all five). */
static const int kSkills[] = { 0, 1, 2, 3, 4 };
static int nResetPool, nResetGrowth;

typedef struct { uint8_t *pBuffer; uint32_t nCapacity, nPos, nPieces; uint32_t *pPiece; } STREAM;
static uint8_t freshBytes[1u << 20], nowBytes[1u << 20], savedBytes[1u << 20];
static uint32_t freshPiece[kMaxPieces], nowPiece[kMaxPieces];
static STREAM fresh = { freshBytes, sizeof(freshBytes), 0, 0, freshPiece };
static STREAM now = { nowBytes, sizeof(nowBytes), 0, 0, nowPiece };
static uint32_t nSavedBytes;
static uint64_t freshHash[kAfterTicks+1];

static void StreamSink(const uint8_t *pBytes, uint32_t nCount, void *pCtx)
{
    STREAM *s = (STREAM *)pCtx;
    if (s->nPieces < kMaxPieces)
        s->pPiece[s->nPieces] = s->nPos;
    s->nPieces++;
    if (s->nPos+nCount <= s->nCapacity)
        memcpy(s->pBuffer+s->nPos, pBytes, nCount);
    s->nPos += nCount;
}

static void StreamTake(STREAM *s)
{
    s->nPos = 0;
    s->nPieces = 0;
    game_save_sink(StreamSink, s);
    if (s->nPos > s->nCapacity || s->nPieces > kMaxPieces)
        sys_error("reset: stream of %u bytes in %u pieces", (unsigned)s->nPos, (unsigned)s->nPieces);
}

/* The input of every played tick: forward, turning, firing and using, a
 * jump, a weapon request. */
static void Input(int nTick, game_input_t *gi)
{
    memset(gi, 0, sizeof(*gi));
    gi->forward = nTick % 40 < 30 ? 2048 : -1024;
    gi->strafe = nTick % 50 < 10 ? 1024 : 0;
    gi->turn = (nTick % 60 < 30 ? 6 : -9) << 16;
    if (nTick % 7 < 3)
        gi->buttons |= GAME_IN_FIRE;
    if (nTick % 23 == 11)
        gi->buttons |= GAME_IN_ALTFIRE;
    if (nTick % 9 == 4)
        gi->buttons |= GAME_IN_USE;
    if (nTick % 31 == 17)
        gi->buttons |= GAME_IN_JUMP|GAME_IN_RUN;
    if (nTick == 45)
        gi->weapon = 2;
}

static void Play(int nFirst, int nLast)
{
    game_input_t gi;
    for (int nTick = nFirst; nTick <= nLast; nTick++)
    {
        Input(nTick, &gi);
        game_tick(&gi, 1);
    }
}

/* The host's file name of a front-end map (upper case). */
static void Start(const char *pzMap)
{
    char name[16];
    int i = 0;
    for (; pzMap[i] && i < 15; i++)
        name[i] = pzMap[i] >= 'a' && pzMap[i] <= 'z' ? pzMap[i]-32 : pzMap[i];
    name[i] = 0;
    game_map_t map;
    host_load_map(name, nResetPool, nResetGrowth, &map);
    game_map_start(&map);
}

static void NewE1M1(void)
{
    game_new(0, 2);
    Start("e1m1");
}

/* The piece (one LoadSave_Write) of the fresh stream that holds nAt. */
static uint32_t PieceOf(uint32_t nAt)
{
    uint32_t lo = 0, hi = fresh.nPieces;
    while (hi-lo > 1)
    {
        uint32_t mid = (lo+hi)/2;
        if (freshPiece[mid] <= nAt)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

/* The stream now against the fresh one: 1 when equal; else up to four runs
 * of differing bytes, each by piece (write call number in SaveAll's order),
 * the piece's offset and the bytes. */
static int StreamEqual(const char *pzWhat)
{
    if (now.nPos == fresh.nPos && now.nPieces == fresh.nPieces && !memcmp(nowBytes, freshBytes, fresh.nPos))
        return 1;
    uint32_t nDiff = 0, nRuns = 0, n = now.nPos < fresh.nPos ? now.nPos : fresh.nPos;
    printf("reset: %s: stream %u bytes in %u pieces, fresh %u in %u", pzWhat, (unsigned)now.nPos, (unsigned)now.nPieces,
        (unsigned)fresh.nPos, (unsigned)fresh.nPieces);
    for (uint32_t i = 0; i < n; i++)
    {
        if (nowBytes[i] == freshBytes[i])
            continue;
        nDiff++;
        if (i > 0 && nowBytes[i-1] != freshBytes[i-1])
            continue;
        if (nRuns++ < 4)
        {
            uint32_t p = PieceOf(i);
            printf("; byte %u: piece %u (at %u, %u bytes) +%u now %02x fresh %02x", (unsigned)i, (unsigned)p,
                (unsigned)freshPiece[p], (unsigned)((p+1 < fresh.nPieces ? freshPiece[p+1] : fresh.nPos)-freshPiece[p]),
                (unsigned)(i-freshPiece[p]), nowBytes[i], freshBytes[i]);
        }
    }
    printf("; %u bytes differ in %u runs\n", (unsigned)nDiff, (unsigned)nRuns);
    return 0;
}

/* Hash at map start and after each of ticks nFirst..kAfterTicks equal to
 * the reference's. */
static int HashesEqual(const char *pzWhat, int nFirst)
{
    uint64_t h = game_state_hash();
    if (h != freshHash[nFirst-1])
    {
        printf("reset: %s: hash at tick %d %016llx, fresh %016llx\n", pzWhat, nFirst-1, (unsigned long long)h,
            (unsigned long long)freshHash[nFirst-1]);
        return 0;
    }
    game_input_t gi;
    for (int nTick = nFirst; nTick <= kAfterTicks; nTick++)
    {
        Input(nTick, &gi);
        game_tick(&gi, 1);
        h = game_state_hash();
        if (h != freshHash[nTick])
        {
            printf("reset: %s: hash at tick %d %016llx, fresh %016llx\n", pzWhat, nTick, (unsigned long long)h,
                (unsigned long long)freshHash[nTick]);
            return 0;
        }
    }
    return 1;
}

/* After a game of pzMap: a new E1M1 as the fresh one. bKeepHit: the
 * negative control, the last game's hit (gHitInfo, which game_new clears)
 * put back after game_new. */
static int AfterGame(int nEpisode, const char *pzMap, int nSkill, int bKeepHit)
{
    game_new(nEpisode, nSkill);
    Start(pzMap);
    Play(1, kDirtyTicks);
    HITINFO hit = gHitInfo;
    game_new(0, 2);
    if (bKeepHit)
        gHitInfo = hit;
    Start("e1m1");
    char what[64];
    snprintf(what, sizeof(what), "%sE1M1 after %s skill %d", bKeepHit ? "negative control: " : "", pzMap, nSkill);
    StreamTake(&now);
    int bStream = StreamEqual(what);
    return HashesEqual(what, 1) && bStream;
}

/* The front end's save at kSaveTick, a CP01 game, the load. */
static int SaveLoad(void)
{
    NewE1M1(); /* the save: its base */
    StreamTake(&now);
    if (!StreamEqual("the save's base"))
        return 0;
    if (game_load(savedBytes, nSavedBytes) != 0)
    {
        printf("reset: the save's game_load refused\n");
        return 0;
    }
    if (!SaveCheckXCount("reset: the save's load", kSaveTick))
        return 0;
    if (!HashesEqual("play on after the save", kSaveTick+1))
        return 0;
    game_new(6, 4);
    Start("cp01");
    Play(1, kDirtyTicks);
    NewE1M1(); /* the load: the base again */
    StreamTake(&now);
    if (!StreamEqual("the load's base after CP01"))
        return 0;
    if (game_load(savedBytes, nSavedBytes) != 0)
    {
        printf("reset: the load's game_load refused\n");
        return 0;
    }
    if (!SaveCheckXCount("reset: the load after CP01", kSaveTick))
        return 0;
    return HashesEqual("the loaded game after CP01", kSaveTick+1);
}

/* The cases run as child processes of the booted reference, kJobs at a
 * time; each prints only its failure. Exit 0 pass, 1 fail, else broken. */
enum { kJobs = 4 };
typedef enum { kCaseAfter, kCaseNegative, kCaseSaveLoad } CASEKIND;
static int nRunning, nBroken, nFailedCases;

static void Reap(void)
{
    int status = 0;
    pid_t pid = wait(&status);
    if (pid < 0)
        return;
    nRunning--;
    if (!WIFEXITED(status) || WEXITSTATUS(status) > 1)
    {
        printf("reset: a case broke (status %d)\n", status);
        nBroken++;
    }
    else
        nFailedCases += WEXITSTATUS(status);
}

static void Case(CASEKIND nKind, int nEpisode, int nLevel, int nSkill)
{
    while (nRunning >= kJobs)
        Reap();
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        int bPass = nKind == kCaseSaveLoad ? SaveLoad()
            : AfterGame(nEpisode, game_level_map(nEpisode, nLevel), nSkill, nKind == kCaseNegative);
        fflush(stdout);
        _exit(bPass ? 0 : 1);
    }
    nRunning++;
}

/* Runs the cases queued so far to their end; the failures among them. */
static int Drain(void)
{
    while (nRunning > 0)
        Reap();
    int n = nFailedCases;
    nFailedCases = 0;
    return n;
}

int RunResetCheck(const char *pzData, int nPool, int nGrowth)
{
    nResetPool = nPool;
    nResetGrowth = nGrowth;
    host_open(pzData);
    game_init();
    NewE1M1();
    StreamTake(&fresh);
    freshHash[0] = game_state_hash();
    game_input_t gi;
    for (int nTick = 1; nTick <= kAfterTicks; nTick++)
    {
        Input(nTick, &gi);
        game_tick(&gi, 1);
        freshHash[nTick] = game_state_hash();
        if (nTick == kSaveTick)
            nSavedBytes = game_save(savedBytes, sizeof(savedBytes));
    }
    if (nSavedBytes > sizeof(savedBytes))
        sys_error("reset: save of %u bytes", (unsigned)nSavedBytes);
    printf("reset: fresh E1M1 skill 2: stream %u bytes, hash %016llx, %d ticks\n", (unsigned)fresh.nPos,
        (unsigned long long)freshHash[0], kAfterTicks);
    int nMaps = 0, nCases = 0;
    for (int e = 0; e < game_episode_count(); e++)
    {
        for (int l = 0; l < game_level_count(e); l++, nMaps++)
        {
            for (unsigned s = 0; s < sizeof(kSkills)/sizeof(kSkills[0]); s++, nCases++)
                Case(kCaseAfter, e, l, kSkills[s]);
        }
    }
    int nFailed = Drain();
    printf("reset: new game E1M1 after %d games (%d maps x %d skills, %d ticks each): %d equal to the fresh boot: %s\n",
        nCases, nMaps, (int)(sizeof(kSkills)/sizeof(kSkills[0])), kDirtyTicks, nCases-nFailed,
        nFailed == 0 && nMaps == 68 ? "PASS" : "FAIL");
    Case(kCaseSaveLoad, 0, 0, 0);
    int nSaveFailed = Drain();
    printf("reset: save at E1M1 tick %d, CP01 played, load: base accepted, loaded hash and %d ticks after it equal: %s\n",
        kSaveTick, kAfterTicks-kSaveTick, nSaveFailed == 0 ? "PASS" : "FAIL");
    /* E3M1 (episode 2) at skill 1 with its hit kept. */
    Case(kCaseNegative, 2, 0, 1);
    int nNegativeFailed = Drain();
    printf("reset: negative control (the last game's hit kept over game_new): %s\n",
        nNegativeFailed == 1 ? "PASS (caught)" : "FAIL (not caught)");
    if (nBroken)
        return 2;
    return nFailed == 0 && nMaps == 68 && nSaveFailed == 0 && nNegativeFailed == 1 ? 0 : 1;
}
