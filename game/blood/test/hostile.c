/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/db.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --hostile (host test code): crafted bad maps (custom maps,
 * game/blood/CUSTOMMAPS.md sections 3 and 4). A stock map is loaded, one
 * record is changed past a limit of the game's tables, and the map is
 * started in a process of its own. A map the game cannot run must be
 * refused through the fatal path with its own message (sys_error, exit 1;
 * never a failed assertion or a signal); a limit the game can live with
 * (a full event queue or sequence table, a message, gib or start-zone
 * number past its table) must drop the excess and play on. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "actor.h"
#include "db.h"
#include "dude.h"
#include "eventq.h"
#include "levels.h"
#include "player.h"
#include "seq.h"
#include "statehash.h"
#include "triggers.h"
#include "warp.h"
#include "route.h"

static int nHostilePool, nHostileGrowth;

/* Bits nBit.. of an extension record (the source layout, db.c's reader). */
static void PutBits(const uint8_t *pRecord, int nBit, int nBits, uint32_t nValue)
{
    uint8_t *p = (uint8_t *)pRecord;
    for (int i = 0; i < nBits; i++)
    {
        int b = nBit+i;
        if ((nValue >> i) & 1)
            p[b>>3] |= (uint8_t)(1u << (b&7));
        else
            p[b>>3] &= (uint8_t)~(1u << (b&7));
    }
}

/* The extension record of map sprite, wall or sector i: the k-th owner
 * with extra > 0. */
static const uint8_t *XSpriteRecord(const game_map_t *pMap, int nSprite)
{
    int k = 0;
    for (int i = 0; i < nSprite; i++)
        k += sprite[i].extra > 0;
    return pMap->xsprite + 56*k;
}

static const uint8_t *XWallRecord(const game_map_t *pMap, int nWall)
{
    int k = 0;
    for (int i = 0; i < nWall; i++)
        k += wall[i].extra > 0;
    return pMap->xwall + 24*k;
}

static const uint8_t *XSectorRecord(const game_map_t *pMap, int nSector)
{
    int k = 0;
    for (int i = 0; i < nSector; i++)
        k += sector[i].extra > 0;
    return pMap->xsector + 60*k;
}

/* The first map sprite on status list nStat with (bX) or without an
 * extension record, and of type nType when nType >= 0. */
static int FindSprite(int nStat, int bX, int nType)
{
    for (int i = 0; i < Numsprites; i++)
        if (sprite[i].statnum == nStat && (sprite[i].extra > 0) == bX && (nType < 0 || sprite[i].type == nType))
            return i;
    sys_error("hostile: no sprite on status %d%s", nStat, bX ? " with an extension record" : "");
}

static int FindXWall(void)
{
    for (int i = 0; i < numwalls; i++)
        if (wall[i].extra > 0)
            return i;
    sys_error("hostile: no wall with an extension record");
}

static int FindXSector(int bMarked)
{
    for (int i = 0; i < numsectors; i++)
    {
        int t = sector[i].type;
        int bTyped = t == kSectorTeleport || (t >= kSectorRotateStep && t <= kSectorRotate);
        if (sector[i].extra > 0 && bTyped == bMarked && (bMarked || t == 0 || t == kSectorZMotion))
            return i;
    }
    sys_error("hostile: no sector with an extension record");
}

/* ---- refusals: one record past a limit ---- */
static void BadStatus(game_map_t *m) { (void)m; sprite[FindSprite(kStatDecoration, 0, -1)].statnum = kStatFX; }
static void BadItem(game_map_t *m) { (void)m; sprite[FindSprite(kStatItem, 1, -1)].type = kItemMax; }
static void BadPlayer(game_map_t *m) { (void)m; sprite[FindSprite(kStatDude, 1, -1)].type = kDudePlayer1; }
static void BadThing(game_map_t *m) { (void)m; sprite[FindSprite(kStatThing, 1, -1)].type = kThingMax; }
static void BadDudeNoX(game_map_t *m)
{
    (void)m;
    int i = FindSprite(kStatDecoration, 0, -1);
    sprite[i].statnum = kStatDude;
    sprite[i].type = kDudeCultistTommy;
}
static void BadOwner(game_map_t *m) { (void)m; sprite[FindSprite(kStatItem, 1, -1)].owner = 5; }
static void BadSector(game_map_t *m) { (void)m; sprite[FindSprite(kStatItem, 1, -1)].sectnum = (int16_t)numsectors; }
static void BadTile(game_map_t *m) { (void)m; sprite[FindSprite(kStatItem, 1, -1)].picnum = (int16_t)numtiles; }
static void BadRunTime(game_map_t *m) { PutBits(XSpriteRecord(m, FindSprite(kStatItem, 1, -1)), 368, 16, 1); } /* burn source */
static void BadDrop(game_map_t *m) { PutBits(XSpriteRecord(m, FindSprite(kStatItem, 1, -1)), 96, 8, kItemMax); }
static void BadCommandSprite(game_map_t *m) { PutBits(XSpriteRecord(m, FindSprite(kStatItem, 1, -1)), 52, 8, kCmdCallback); }
static void BadCommandWall(game_map_t *m) { PutBits(XWallRecord(m, FindXWall()), 74, 8, kCmdCallback); }
static void BadCommandSector(game_map_t *m) { PutBits(XSectorRecord(m, FindXSector(0)), 74, 8, kCmdCallback); }
static void BadSpawn(game_map_t *m)
{
    int i = FindSprite(kStatDecoration, 1, -1);
    sprite[i].type = kMarkerDudeSpawn;
    PutBits(XSpriteRecord(m, i), 128, 16, kDudePlayer1);
}
static void BadSlope(game_map_t *m)
{
    (void)m;
    int nLast = 0;
    for (int i = 0; i < numsectors; i++)
        if (sector[i].wallptr > sector[nLast].wallptr)
            nLast = i;
    sector[nLast].fogpal = (uint8_t)(numwalls-sector[nLast].wallptr);
}
static void BadStart(game_map_t *m) { m->startsect = (int16_t)numsectors; }
static void BadSky(game_map_t *m) { m->pskybits = 9; }
static void BadMark(game_map_t *m) { m->mark = 5; }
static void BadXCount(game_map_t *m) { m->xsprite_count--; }
/* The marker a slide, rotation or teleport sector names, disowned (the
 * loader deletes it), so the sector keeps the file's stale number. */
static void BadMarker(game_map_t *m)
{
    (void)m;
    int s = FindXSector(1);
    for (int i = 0; i < Numsprites; i++)
        if (sprite[i].statnum == kStatMarker && sprite[i].owner == s)
            sprite[i].owner = -1;
}
/* A path sector whose path marker the map does not have. */
static void BadPath(game_map_t *m)
{
    int s = FindXSector(0);
    sector[s].type = kSectorPath;
    PutBits(XSectorRecord(m, s), 32, 16, 999);
}
static void None(game_map_t *m) { (void)m; }

typedef struct {
    const char *pzWhat, *pzMap;
    void (*pMutate)(game_map_t *);
    int nPool;              /* 0: the run's */
    const char *pzExpect;   /* in the refusal */
} REFUSAL;

static const REFUSAL refusals[] = {
    { "sprite on a status list no map sprite starts on", "E1M1", BadStatus, 0, "on status list 1" },
    { "item type past the item tables", "E1M1", BadItem, 0, "type 151 on status list 3" },
    { "enemy with a player's type", "E1M1", BadPlayer, 0, "type 231 on status list 6" },
    { "thing type past the thing table", "E1M1", BadThing, 0, "type 436 on status list 4" },
    { "enemy without an extension record", "E1M1", BadDudeNoX, 0, "without its extension record" },
    { "sprite owner other than -1", "E1M1", BadOwner, 0, "owner 5" },
    { "sprite sector past the sector table", "E1M1", BadSector, 0, "outside the map's 155 sectors" },
    { "sprite tile past the tile table", "E1M1", BadTile, 0, "outside the" },
    { "run-time state (burn source) in an extension record", "E1M1", BadRunTime, 0, "run-time state" },
    { "drop item past the item tables", "E1M1", BadDrop, 0, "drops type 151" },
    { "sprite trigger command = callback", "E1M1", BadCommandSprite, 0, "trigger command 20" },
    { "wall trigger command = callback", "E1M1", BadCommandWall, 0, "Map wall" },
    { "sector trigger command = callback", "E1M1", BadCommandSector, 0, "Map sector" },
    { "enemy spawn of a player's type", "E1M1", BadSpawn, 0, "spawns type 231" },
    { "slope wall past the wall table", "E1M1", BadSlope, 0, "slope wall" },
    { "start sector past the sector table", "E1M1", BadStart, 0, "start sector 155" },
    { "sky of 2^9 tiles", "E1M1", BadSky, 0, "sky of 2^9" },
    { "header mark", "E1M1", BadMark, 0, "Corrupted Map file" },
    { "more extension owners than records", "E1M1", BadXCount, 0, "more extension sprites than records" },
    { "slide/rotation/teleport sector without its marker", "E1M1", BadMarker, 0, "has no marker of type" },
    { "path sector without its path marker", "E1M1", BadPath, 0, "Unable to find path marker" },
    { "sprite pool past the game tables (2049)", "DM3", None, 2049, "exceeds the game tables" },
};

static int nFails;

static void Check(int bPass, const char *pzWhat)
{
    printf("hostile: %s: %s\n", pzWhat, bPass ? "PASS" : "FAIL");
    if (!bPass)
        nFails++;
}

/* nTicks ticks of zero input for every player. */
static void Ticks(int nTicks)
{
    game_input_t in[GAME_PLAYERS_MAX];
    memset(in, 0, sizeof(in));
    for (int t = 0; t < nTicks; t++)
        game_tick(in, numplayers);
}

static void Start(const char *pzMap, int nPool, int nGrowth, void (*pMutate)(game_map_t *))
{
    game_map_t map;
    host_load_map(pzMap, nPool, nGrowth, &map);
    pMutate(&map);
    game_map_start(&map);
}

/* ---- drops: the game plays on ---- */
/* A BloodBath start marker naming zone 1000 (the zone table holds 8). */
static void DropStartZone(void)
{
    game_match_t mt;
    memset(&mt, 0, sizeof(mt));
    mt.mode = GAME_MODE_BLOODBATH;
    mt.players = 2;
    mt.episode = 4;
    mt.skill = 2;
    game_new_match(&mt);
    game_map_t map;
    host_load_map("BB1", nHostilePool, nHostileGrowth, &map);
    int i = FindSprite(kStatDecoration, 1, kMarkerMPStart);
    int x = sprite[i].x, y = sprite[i].y;
    PutBits(XSpriteRecord(&map, i), 128, 16, 1000);
    game_map_start(&map);
    int bUsed = 0;
    for (int z = 0; z < kMaxPlayers; z++)
        bUsed |= gStartZone[z].x == x && gStartZone[z].y == y;
    Ticks(60);
    Check(!bUsed, "BloodBath start marker naming zone 1000: no zone written, 60 ticks played");
}

/* Message numbers past the level's 32 (trigger commands 96-255, lock
 * messages 32-255). */
static void DropMessage(void)
{
    Start("E1M1", nHostilePool, nHostileGrowth, None);
    int bNone = levelGetMessage(kMaxMessages) == NULL && levelGetMessage(255-kCmdNumberic) == NULL && levelGetMessage(-1) == NULL;
    trTextOver(255-kCmdNumberic);
    trTextOverTo(0, 200);
    Ticks(30);
    Check(bNone, "messages 32, 191 and -1: none shown, 30 ticks played");
}

/* 1,100 events posted at once for one sprite: the queue holds 1,024. */
static void DropEvents(void)
{
    Start("E1M1", nHostilePool, nHostileGrowth, None);
    int s = gPlayer[0].nSprite;
    unsigned nBefore = queueSpriteCount[s];
    for (int i = 0; i < 1100; i++)
        evPost(s, 3, 1000000, kCmdOn, kCauserGame);
    unsigned nKept = queueSpriteCount[s]-nBefore;
    evPost(s, 3, 1000000, kCmdOn, kCauserGame);
    int bFull = queueSpriteCount[s]-nBefore == nKept;
    printf("hostile: event queue: %u of 1100 events kept (queue of %d)\n", nKept, kPQueueSize);
    evKill(s, 3);
    Ticks(30);
    Check(nKept < 1100 && nKept > 0 && bFull, "event queue full: the excess dropped, 30 ticks played");
}

/* Sequences on 1,100 effects with extension records: the table holds
 * 1,024 playing. */
static void DropSequences(void)
{
    Start("DM3", nHostilePool, 1600, None);
    spritetype *pAt = &sprite[gPlayer[0].nSprite];
    int nSeq = dudeInfo[kDudeCultistTommy-kDudeBase].seqStartID;
    int nStarted = 0, nRefused = 0;
    for (int i = 0; i < 1100; i++)
    {
        spritetype *p = actSpawnSprite(pAt->sectnum, pAt->x, pAt->y, pAt->z, kStatDecoration, 1);
        if (!p || p->extra <= 0)
            break;
        seqSpawn(nSeq, 3, p->extra, -1);
        SEQINST *pInst = GetInstance(3, p->extra);
        if (pInst && pInst->isPlaying)
            nStarted++;
        else
            nRefused++;
    }
    printf("hostile: sequences: %d started, %d not started, %d playing (table of %d)\n", nStarted, nRefused,
        seqActiveCount(), kMaxSequences);
    Ticks(30);
    Check(seqActiveCount() <= kMaxSequences && nRefused > 0 && nStarted+nRefused == 1100,
        "sequence table full: the excess not started, 30 ticks played");
}

/* A gib wall with gib list 31 (lists 0..30). */
static void DropGibWall(void)
{
    Start("E1M1", nHostilePool, nHostileGrowth, None);
    int w = FindXWall();
    XWALL *pXWall = &xwall[wall[w].extra];
    wall[w].type = kWallGib;
    pXWall->data = 31;
    pXWall->state = 0;
    pXWall->locked = 0;
    EVENT event;
    memset(&event, 0, sizeof(event));
    event.index = w;
    event.cmd = kCmdOn;
    event.causer = kCauserGame;
    trMessageWall(w, event);
    Ticks(30);
    Check(pXWall->state == 1, "gib wall with gib list 31: switched on without gibs, 30 ticks played");
}

int RunHostileCheck(const char *pzData, int nPool, int nGrowth)
{
    nHostilePool = nPool;
    nHostileGrowth = nGrowth;
    host_open(pzData);
    game_init();
    int nCount = (int)(sizeof(refusals)/sizeof(refusals[0]));
    int nResult = 0;
    for (int c = 0; c < nCount; c++)
    {
        const REFUSAL *r = &refusals[c];
        int fd[2];
        if (pipe(fd) != 0)
            sys_error("hostile: pipe");
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            close(fd[0]);
            dup2(fd[1], 2);
            Start(r->pzMap, r->nPool ? r->nPool : nPool, nGrowth, r->pMutate);
            Ticks(30);
            _exit(0);
        }
        close(fd[1]);
        char text[1024];
        int n = 0, k;
        while (n < (int)sizeof(text)-1 && (k = (int)read(fd[0], text+n, sizeof(text)-1-n)) > 0)
            n += k;
        text[n] = 0;
        close(fd[0]);
        int status = 0;
        waitpid(pid, &status, 0);
        char *pEnd = strchr(text, '\n');
        if (pEnd)
            *pEnd = 0;
        int bRefused = WIFEXITED(status) && WEXITSTATUS(status) == 1 && !strncmp(text, "sys_error: ", 11)
            && strstr(text, r->pzExpect) && !strstr(text, "Assertion failed");
        if (WIFSIGNALED(status))
            printf("hostile: %s: crashed (signal %d)\n", r->pzWhat, WTERMSIG(status));
        else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
            printf("hostile: %s: the map started and played\n", r->pzWhat);
        printf("hostile: %s (%s): refused: %s: %s\n", r->pzWhat, r->pzMap, text[0] ? text : "-", bRefused ? "PASS" : "FAIL");
        if (!bRefused)
            nResult = 1;
    }
    static void (*const drops[])(void) = { DropStartZone, DropMessage, DropEvents, DropSequences, DropGibWall };
    for (int c = 0; c < (int)(sizeof(drops)/sizeof(drops[0])); c++)
    {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            drops[c]();
            fflush(stdout);
            _exit(nFails ? 1 : 0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        if (!WIFEXITED(status))
            printf("hostile: drop case %d crashed (signal %d)\n", c, WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
            nResult = 1;
    }
    printf("hostile: %d refusals, 5 drops: %s\n", nCount, nResult ? "FAIL" : "PASS");
    return nResult;
}
