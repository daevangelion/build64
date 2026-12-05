/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/blood.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --bot-probe / --bot-movers (host test code; docs/specs/
 * blood-bots.md section 9 step 1).
 *
 * --bot-probe MAP: a BloodBath match (the oracle sessions' options) at its
 * map start as the server makes it (4 slots out of play, 2 players back
 * in; the bodies the slots left still stand), first the bodies check (no
 * other player's body blocks a probe), then N (--probes, default 10,000)
 * game_bot_probe calls from
 * random standing poses (random sector, point, posture, angle) with random
 * input runs of 1-30 ticks. Each call must leave game_state_hash (world
 * tables, lists, both engine generators, every game table), the view-only
 * generator, the event queue and the engine's sound/music/message requests
 * as they were, and the same call again must give the same end pose. The
 * negative control runs game_net_predict alone (no restore) on probes that
 * moved: the hash must catch it. Exit 0 when all pass.
 *
 * --bot-movers MAP: every sector the game moves (sector types 600-617) and
 * what sets it off, for the spec's mover table; game_bot_mover_set on
 * doors, lifts, slides and rotating doors (a slide's or rotating door's
 * end checked against the game's own run of it). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "actor.h"
#include "blood.h"
#include "db.h"
#include "droppack.h"
#include "eventq.h"
#include "gameutil.h"
#include "player.h"
#include "seq.h"
#include "statehash.h"
#include "tile.h"
#include "trig.h"
#include "triggers.h"
#include "warp.h"
#include "bot.h"

extern unsigned int randSeed; /* globals.c: the view-only generator */

static uint32_t nRng = 1;
static uint32_t Rand(void)
{
    nRng ^= nRng << 13;
    nRng ^= nRng >> 17;
    nRng ^= nRng << 5;
    return nRng;
}
static int RandRange(int n) { return (int)(Rand() % (uint32_t)n); }

static int bDropPacks; /* --bot-api: the match drops packs on death */

static void StartBloodBath(const char *pzMap, int nPool, int nGrowth, int nPlayers)
{
    game_match_t m;
    memset(&m, 0, sizeof(m));
    m.mode = GAME_MODE_BLOODBATH;
    m.players = nPlayers;
    m.episode = 4;
    m.skill = 2;
    m.weapons = 2;
    m.items = 1;
    m.friendly_fire = 1;
    m.drop_packs = bDropPacks;
    game_new_match(&m);
    game_map_t map;
    host_load_map(pzMap, nPool, nGrowth, &map);
    game_map_start(&map);
}

/* The server's map start: after game_map_start every slot of the match
 * goes out of play, then its players come back in. The bodies the slots
 * left are posted to be freed at the next tick; until then they stand on
 * the start points they began on, where the server builds the walk graph. */
static void StartAsServer(const char *pzMap, int nPool, int nGrowth, int nSlots, int nIn)
{
    StartBloodBath(pzMap, nPool, nGrowth, nSlots);
    for (int k = 0; k < nSlots; k++)
        game_net_player_slot(k, 0, NULL);
    for (int k = 0; k < nIn; k++)
        game_net_player_slot(k, 1, "BOT");
}

/* Other players' bodies never block a probe (blood-bots.md 6.1): every
 * player body in the dude list but the probe's (the first live player),
 * those of the slots in play and those left by slots out of play. Each is
 * approached from 8 sides (512 units out, 30 ticks at a run): the probe
 * must end where it ends with the body's blocking bit cleared by hand. The
 * control makes the body a cultist for the probe's length (no player: it
 * blocks) and must change the end of at least one approach per body. */
static int BodiesCheck(const char *pzMap)
{
    PLAYER *pBody = NULL;
    for (int p = connecthead; p >= 0 && !pBody; p = connectpoint2[p])
        if (gPlayer[p].pXSprite && gPlayer[p].pXSprite->health > 0)
            pBody = &gPlayer[p];
    static game_input_t cmds[30];
    memset(cmds, 0, sizeof(cmds));
    for (int t = 0; t < 30; t++)
    {
        cmds[t].forward = 2048;
        cmds[t].buttons = GAME_IN_RUN;
    }
    int nBodies = 0, nLeft = 0, nAtStart = 0, nApproaches = 0, nDiffer = 0, nCaughtBodies = 0;
    for (int i = headspritestat[kStatDude]; i >= 0 && pBody; i = nextspritestat[i])
    {
        spritetype *s = &sprite[i];
        if (i == pBody->nSprite || !IsPlayerSprite(s))
            continue;
        int nSlot = s->type-kDudePlayer1, bInPlay = game_net_player_sprite(nSlot) == i, nZone = -1;
        for (int z = 0; z < kMaxPlayers; z++)
            if (gStartZone[z].x == s->x && gStartZone[z].y == s->y)
                nZone = z;
        nBodies++;
        nLeft += !bInPlay;
        nAtStart += nZone >= 0;
        int nCaught = 0, nSides = 0;
        for (int a = 0; a < 8; a++)
        {
            int nAng = a*256;
            game_bot_pose_t from, to, toClear, toCultist;
            memset(&from, 0, sizeof(from));
            from.x = s->x-mulscale30(512, Cos(nAng));
            from.y = s->y-mulscale30(512, Sin(nAng));
            short nSector = s->sectnum;
            updatesector(from.x, from.y, &nSector);
            if (nSector < 0)
                continue;
            from.sector = nSector;
            from.z = getflorzofslope(nSector, from.x, from.y);
            from.ang = nAng << 16;
            from.flags = GAME_BOT_POSE_GROUND;
            if (game_bot_probe(&from, cmds, 30, &to) < 0)
                continue;
            short nCstat = s->cstat, nType = s->type;
            s->cstat &= ~CSTAT_SPRITE_BLOCK;
            game_bot_probe(&from, cmds, 30, &toClear);
            s->cstat = nCstat;
            s->type = kDudeCultistTommy;
            game_bot_probe(&from, cmds, 30, &toCultist);
            s->type = nType;
            nSides++;
            nDiffer += memcmp(&to, &toClear, sizeof(to)) != 0;
            nCaught += memcmp(&toCultist, &toClear, sizeof(to)) != 0;
        }
        nApproaches += nSides;
        nCaughtBodies += nCaught > 0;
        printf("%s: body sprite %d (slot %d, %s) picnum %d statnum %d clipdist %d cstat %x, start point %d: %d approaches,"
            " control caught on %d\n", pzMap, i, nSlot, bInPlay ? "in play" : "left by its slot", s->picnum, s->statnum,
            s->clipdist, s->cstat, nZone, nSides, nCaught);
    }
    int bPass = pBody && nBodies > nLeft && nLeft > 0 && nDiffer == 0 && nCaughtBodies == nBodies;
    printf("%s: bodies: %d other player bodies (%d left by slots out of play, %d on start points), %d approaches:"
        " blocked %d; control (the body as a cultist) caught on %d of %d bodies: %s\n", pzMap, nBodies, nLeft, nAtStart,
        nApproaches, nDiffer, nCaughtBodies, nBodies, bPass ? "PASS" : "FAIL");
    return bPass ? 0 : 1;
}

/* A random point of a random sector, standing on its floor. */
static int RandomPose(game_bot_pose_t *pPose)
{
    int nSector = RandRange(numsectors);
    sectortype *pSector = &sector[nSector];
    int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (int w = pSector->wallptr; w < pSector->wallptr+pSector->wallnum; w++)
    {
        x0 = min(x0, wall[w].x); x1 = max(x1, wall[w].x);
        y0 = min(y0, wall[w].y); y1 = max(y1, wall[w].y);
    }
    if (x1 <= x0 || y1 <= y0)
        return -1;
    for (int k = 0; k < 16; k++)
    {
        int x = x0+RandRange(x1-x0), y = y0+RandRange(y1-y0);
        if (!inside(x, y, nSector))
            continue;
        memset(pPose, 0, sizeof(*pPose));
        pPose->x = x;
        pPose->y = y;
        pPose->z = getflorzofslope(nSector, x, y);
        pPose->sector = (int16_t)nSector;
        pPose->ang = RandRange(2048) << 16;
        pPose->flags = GAME_BOT_POSE_GROUND | (RandRange(8) == 0 ? GAME_BOT_POSE_CROUCH : 0);
        return 0;
    }
    return -1;
}

/* 1-30 ticks in runs of the same command: walk/run/strafe/turn/jump/crouch,
 * now and then fire, alt fire, use or a weapon request (the probe must
 * ignore them). */
static int RandomInput(game_input_t *pCmds)
{
    int nTicks = 1+RandRange(30);
    game_input_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    for (int t = 0; t < nTicks; t++)
    {
        if (t == 0 || RandRange(6) == 0)
        {
            static const int16_t aAxis[] = { -2048, -1024, 0, 0, 1024, 2048, 2048 };
            memset(&cmd, 0, sizeof(cmd));
            cmd.forward = aAxis[RandRange(7)];
            cmd.strafe = aAxis[RandRange(7)];
            if (RandRange(3) == 0)
                cmd.turn = (RandRange(129)-64) << 16;
            if (RandRange(4) == 0) cmd.buttons |= GAME_IN_JUMP;
            if (RandRange(6) == 0) cmd.buttons |= GAME_IN_CROUCH;
            if (RandRange(2) == 0) cmd.buttons |= GAME_IN_RUN;
            if (RandRange(8) == 0) cmd.buttons |= GAME_IN_FIRE;
            if (RandRange(12) == 0) cmd.buttons |= GAME_IN_ALTFIRE;
            if (RandRange(8) == 0) cmd.buttons |= GAME_IN_USE;
            if (RandRange(16) == 0) cmd.buttons |= GAME_IN_MEDKIT;
            if (RandRange(16) == 0) cmd.weapon = (uint8_t)(1+RandRange(12));
            if (RandRange(8) == 0) cmd.look = (RandRange(17)-8) << 16;
        }
        pCmds[t] = cmd;
    }
    return nTicks;
}

typedef struct
{
    uint64_t nHash;
    int32_t nRandom;
    uint32_t nWRand, nQRand, nRequests, nSounds, nEvents;
} WITNESS;

static void Witness(WITNESS *w)
{
    w->nHash = game_state_hash();
    w->nRandom = randomseed;
    w->nWRand = build_wrandstate;
    w->nQRand = randSeed;
    w->nRequests = host_request_count();
    w->nSounds = host_snd_requests;
    w->nEvents = evQueueCount();
}

static double Now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec+ts.tv_nsec*1e-9;
}

/* -v: which table a probe changed (copies of the tables a probe could
 * reach, taken before each probe). */
typedef struct { const char *pzName; void *pData; size_t nBytes; void *pCopy; } TABLE;
static TABLE aTables[16];
static int nTables;
static void TableAdd(const char *pzName, void *pData, size_t nBytes)
{
    TABLE *t = &aTables[nTables++];
    t->pzName = pzName; t->pData = pData; t->nBytes = nBytes; t->pCopy = malloc(nBytes);
}
static void TablesInit(void)
{
    TableAdd("sprite", sprite, sizeof(spritetype)*kMaxSprites);
    TableAdd("xsprite", xsprite, sizeof(XSPRITE)*kMaxXSprites);
    TableAdd("sector", sector, sizeof(sectortype)*numsectors);
    TableAdd("wall", wall, sizeof(walltype)*numwalls);
    TableAdd("xsector", xsector, sizeof(XSECTOR)*kMaxXSectors);
    TableAdd("xvel", xvel, sizeof(int)*kMaxSprites);
    TableAdd("yvel", yvel, sizeof(int)*kMaxSprites);
    TableAdd("zvel", zvel, sizeof(int)*kMaxSprites);
    TableAdd("headspritesect", headspritesect, sizeof(int16_t)*(numsectors+1));
    TableAdd("prevspritesect", prevspritesect, sizeof(int16_t)*kMaxSprites);
    TableAdd("nextspritesect", nextspritesect, sizeof(int16_t)*kMaxSprites);
    TableAdd("gSpriteHit", gSpriteHit, sizeof(SPRITEHIT)*kMaxXSprites);
    TableAdd("siSprite", siSprite, sizeof(SEQINST)*kMaxXSprites);
    TableAdd("activeList", activeList, sizeof(ACTIVE)*kMaxSequences);
    TableAdd("gPlayer", gPlayer, sizeof(PLAYER)*kMaxPlayers);
}
static void TablesTake(void)
{
    for (int i = 0; i < nTables; i++)
        memcpy(aTables[i].pCopy, aTables[i].pData, aTables[i].nBytes);
}
static void TablesDiff(void)
{
    for (int i = 0; i < nTables; i++)
    {
        const uint8_t *a = aTables[i].pCopy, *b = aTables[i].pData;
        for (size_t k = 0; k < aTables[i].nBytes; k++)
            if (a[k] != b[k])
            {
                printf("  %s differs at byte %u: %u -> %u\n", aTables[i].pzName, (unsigned)k, a[k], b[k]);
                break;
            }
    }
}

int RunBotProbe(const char *pzData, const char *pzMap, int nProbes, int nPool, int nGrowth)
{
    host_open(pzData);
    game_init();
    StartAsServer(pzMap, nPool, nGrowth, 4, 2);
    int nBodiesFail = BodiesCheck(pzMap);
    nRng = 0x9e3779b9u ^ (uint32_t)numsectors;
    game_bot_body_t body;
    game_bot_body(&body);
    printf("%s: body radius %d height %d/%d eye %d/%d step %d jump %d run %d fall %d\n", pzMap, body.radius,
        body.height_stand, body.height_crouch, body.eye_stand, body.eye_crouch, body.step_up, body.jump_up,
        body.run_speed, body.fall_safe);
    static game_input_t cmds[32];
    if (host_verbose)
        TablesInit();
    long nDone = 0, nInvalid = 0, nHashBad = 0, nGenBad = 0, nReqBad = 0, nEvBad = 0, nNotSame = 0;
    long nInvalidBad = 0, nFlag[6] = { 0 }, nSectorChange = 0, nTicks = 0, nMoved = 0;
    double fTime = 0, fDist = 0;
    while (nDone < nProbes)
    {
        game_bot_pose_t from, to, to2;
        if (RandomPose(&from) < 0)
            continue;
        int n = RandomInput(cmds);
        WITNESS w0, w1, w2;
        if (host_verbose)
            TablesTake();
        Witness(&w0);
        double t0 = Now();
        int r = game_bot_probe(&from, cmds, n, &to);
        double t1 = Now();
        Witness(&w1);
        if (r < 0)
        {
            nInvalid++;
            nInvalidBad += memcmp(&w0, &w1, sizeof(w0)) != 0;
            continue;
        }
        nDone++;
        fTime += t1-t0;
        nTicks += n;
        nHashBad += w0.nHash != w1.nHash;
        nGenBad += w0.nRandom != w1.nRandom || w0.nWRand != w1.nWRand || w0.nQRand != w1.nQRand;
        nReqBad += w0.nRequests != w1.nRequests || w0.nSounds != w1.nSounds;
        nEvBad += w0.nEvents != w1.nEvents;
        game_bot_probe(&from, cmds, n, &to2);
        Witness(&w2);
        nHashBad += w0.nHash != w2.nHash;
        nNotSame += memcmp(&to, &to2, sizeof(to)) != 0;
        for (int f = 0; f < 6; f++)
            nFlag[f] += (to.flags >> f) & 1;
        nSectorChange += to.sector != from.sector;
        int d = approxDist(to.x-from.x, to.y-from.y);
        fDist += d;
        nMoved += d > 0;
        if (host_verbose && (to.flags & GAME_BOT_POSE_HURT))
        {
            printf("hurt: sector %d -> %d (type %d, damage type %d, surface %d, velFloor %d) ticks %d damage %d flags %x\n", from.sector,
                to.sector, sector[to.sector].type, sector[to.sector].extra > 0 ? xsector[sector[to.sector].extra].damageType : -1,
                tileGetSurfType(to.sector, 0x4000), velFloor[to.sector], n, to.damage, to.flags);
            for (int k = 1; k <= n && host_verbose > 1; k++)
            {
                game_bot_pose_t p;
                game_bot_probe(&from, cmds, k, &p);
                printf("  tick %d: (%d,%d,%d) zvel %d sector %d floor %d flags %x damage %d cmd %d/%d %x\n", k, p.x, p.y,
                    p.z, p.zvel, p.sector, getflorzofslope(p.sector, p.x, p.y), p.flags, p.damage, cmds[k-1].forward,
                    cmds[k-1].strafe, cmds[k-1].buttons);
            }
        }
        if (host_verbose && (w0.nHash != w1.nHash || memcmp(&to, &to2, sizeof(to))))
        {
            printf("probe %ld: sector %d (%d,%d,%d) ticks %d: hash %s, end pose %s\n", nDone, from.sector, from.x,
                from.y, from.z, n, w0.nHash == w1.nHash ? "kept" : "CHANGED", memcmp(&to, &to2, sizeof(to)) ? "DIFFERS" : "same");
            TablesDiff();
        }
    }
    /* the fixed part of the cost: probes of 0 ticks (pose, save, restore) */
    double fFixed = 0;
    int nFixed = 0;
    while (nFixed < 1000)
    {
        game_bot_pose_t from, to;
        if (RandomPose(&from) < 0)
            continue;
        double t0 = Now();
        int r = game_bot_probe(&from, cmds, 0, &to);
        double t1 = Now();
        if (r < 0)
            continue;
        fFixed += t1-t0;
        nFixed++;
    }
    printf("%s: 0-tick probes: %.1f us each\n", pzMap, fFixed*1e6/nFixed);
    /* negative control: the movement without the probe's restore */
    long nControl = 0, nCaught = 0;
    PLAYER *pBody = NULL;
    for (int p = connecthead; p >= 0 && !pBody; p = connectpoint2[p])
        if (gPlayer[p].pXSprite && gPlayer[p].pXSprite->health > 0)
            pBody = &gPlayer[p];
    for (int k = 0; k < 20 && pBody; k++)
    {
        game_input_t cmd;
        memset(&cmd, 0, sizeof(cmd));
        cmd.forward = 2048;
        cmd.turn = (k*37) << 16;
        uint64_t h0 = game_state_hash();
        game_net_predict(pBody->nPlayer, &cmd, 0);
        nControl++;
        nCaught += game_state_hash() != h0;
    }
    int bPass = nHashBad == 0 && nGenBad == 0 && nReqBad == 0 && nEvBad == 0 && nNotSame == 0 && nInvalidBad == 0
        && nControl > 0 && nCaught == nControl && nMoved > nProbes/2 && !nBodiesFail;
    printf("%s: probes %ld (%ld poses refused), ticks %ld: hash changed %ld, generators %ld, sound/messages %ld, events %ld,"
        " repeat differs %ld, refused changed %ld; ground %ld water %ld crouch %ld hurt %ld dead %ld blocked %ld,"
        " sector changed %ld, moved %ld, mean move %.0f; cost %.1f us per probe, %.2f us per tick;"
        " control (predict without restore) caught %ld of %ld: %s\n",
        pzMap, nDone, nInvalid, nTicks, nHashBad, nGenBad, nReqBad, nEvBad, nNotSame, nInvalidBad, nFlag[0], nFlag[1],
        nFlag[2], nFlag[3], nFlag[4], nFlag[5], nSectorChange, nMoved, nDone ? fDist/nDone : 0.0,
        nDone ? fTime*1e6/nDone : 0.0, nTicks ? fTime*1e6/nTicks : 0.0, nCaught, nControl, bPass ? "PASS" : "FAIL");
    return bPass ? 0 : 1;
}

/* ---- movers ---- */

static const char *const aKindName[] = { "door", "lift", "slide", "rotate", "path", "teleport", "other" };
static const char *const aTrigName[] = { "none", "enter", "use", "switch", "shoot", "blast", "timed", "start" };

/* What a slide's or rotating door's end 1 holds: every wall's point, the
 * sector's sprites. */
typedef struct
{
    int32_t *pWall;  /* x, y by wall */
    uint8_t *pMoved; /* walls game_bot_mover_set moved, or the sector's */
    int nSprites;
    int16_t aSprite[256];
    int32_t aSpriteXY[256][3]; /* x, y, ang */
    int32_t floorz, ceilingz;
} SLIDEEND;

static void SlideEndTake(SLIDEEND *e, int nSector)
{
    for (int i = 0; i < numwalls; i++)
    {
        e->pWall[i*2] = wall[i].x;
        e->pWall[i*2+1] = wall[i].y;
    }
    e->nSprites = 0;
    for (int i = headspritesect[nSector]; i >= 0 && e->nSprites < 256; i = nextspritesect[i])
    {
        if (IsPlayerSprite(&sprite[i]))
            continue;
        e->aSprite[e->nSprites] = (int16_t)i;
        e->aSpriteXY[e->nSprites][0] = sprite[i].x;
        e->aSpriteXY[e->nSprites][1] = sprite[i].y;
        e->aSpriteXY[e->nSprites][2] = sprite[i].ang;
        e->nSprites++;
    }
    e->floorz = sector[nSector].floorz;
    e->ceilingz = sector[nSector].ceilingz;
}

/* The forked copy: the game's run of slide or rotating door nSector to the
 * end other than its start; exit 0 when it lands where game_bot_mover_set
 * put it. */
static int SlideByGame(const char *pzMap, const game_bot_mover_t *m, const SLIDEEND *e)
{
    int nSector = m->sector;
    XSECTOR *x = &xsector[sector[nSector].extra];
    int nStart = x->state, nTicks = 0;
    x->locked = 0;
    x->isTriggered = 0;
    x->decoupled = 0;
    trTriggerSector(nSector, x, nStart ? kCmdOff : kCmdOn, kCauserGame);
    game_input_t in[2];
    memset(in, 0, sizeof(in));
    while (nTicks < m->travel_ticks+60 && !((x->busy&0xffff) == 0 && (int)(x->busy>>16) == !nStart))
    {
        game_tick(in, 2);
        nTicks++;
    }
    int bArrived = (x->busy&0xffff) == 0 && (int)(x->busy>>16) == !nStart;
    int nWalls = 0, nWallsOff = 0, nSpritesOff = 0;
    for (int i = 0; i < numwalls; i++)
    {
        if (!e->pMoved[i])
            continue;
        nWalls++;
        nWallsOff += wall[i].x != e->pWall[i*2] || wall[i].y != e->pWall[i*2+1];
    }
    for (int k = 0; k < e->nSprites; k++)
    {
        spritetype *s = &sprite[e->aSprite[k]];
        nSpritesOff += s->x != e->aSpriteXY[k][0] || s->y != e->aSpriteXY[k][1] || s->ang != e->aSpriteXY[k][2];
    }
    int bHeights = sector[nSector].floorz == e->floorz && sector[nSector].ceilingz == e->ceilingz;
    int bOk = bArrived && !nWallsOff && !nSpritesOff && bHeights;
    printf("%s: %s sec%d by the game: %s after %dt, walls %d (%d differ), sprites %d (%d differ), heights %s: %s\n",
        pzMap, aKindName[m->kind], nSector, bArrived ? "arrived" : "NOT ARRIVED", nTicks, nWalls, nWallsOff, e->nSprites,
        nSpritesOff, bHeights ? "equal" : "DIFFER", bOk ? "PASS" : "FAIL");
    return bOk ? 0 : 1;
}

/* --bot-movers MAP: game_bot_movers' table, one line a mover, then a
 * summary; game_bot_mover_set puts every door, lift, slide and rotating
 * door into each end state and back, one at a time, then all at once (all
 * to 1, then all to 0: neighbouring slides and the two leaves of a door
 * share wall points), and the state hash must be the map start's after
 * each; its controls (one door or lift, one slide and one rotating door,
 * left at state 1) must change the hash. Door and lift heights must be the
 * table's. A slide's or rotating door's end 1 must be where the game takes
 * it: in a forked copy the sector is unlocked and operated (OperateDoor
 * through trTriggerSector) and ticked until its busy reaches that end;
 * every wall game_bot_mover_set moved, the sector's walls, its sprites
 * other than players and its heights must then equal what
 * game_bot_mover_set gave. No rotating door may be a step-rotating sector
 * (those turn on and on: PATH). Teleport destinations must lie in their
 * sectors. */
int RunBotMovers(const char *pzData, const char *pzMap, int nPool, int nGrowth)
{
    host_open(pzData);
    game_init();
    StartBloodBath(pzMap, nPool, nGrowth, 2);
    static game_bot_mover_t aMover[1024];
    int n = game_bot_movers(NULL, 0);
    int nGot = game_bot_movers(aMover, 1024);
    int nKind[7] = { 0 }, nTrig[8] = { 0 }, nNone = 0, nBack = 0, nFails = n != nGot;
    for (int i = 0; i < nGot; i++)
    {
        game_bot_mover_t *m = &aMover[i];
        char z[2048];
        int k = 0;
        z[0] = 0;
        uint32_t nKinds = m->trigger != GAME_BOT_TRIG_NONE ? 1u << m->trigger : 0;
        for (int t = 0; t < m->ntrig && k < (int)sizeof(z)-32; t++)
        {
            nKinds |= 1u << m->trig_kind[t];
            k += snprintf(z+k, sizeof(z)-k, " %s:", aTrigName[m->trig_kind[t]]);
            if (m->trig_wall[t] >= 0) k += snprintf(z+k, sizeof(z)-k, "w%d", m->trig_wall[t]);
            if (m->trig_sprite[t] >= 0) k += snprintf(z+k, sizeof(z)-k, "s%d", m->trig_sprite[t]);
            if (m->trig_sector[t] >= 0) k += snprintf(z+k, sizeof(z)-k, "sec%d", m->trig_sector[t]);
        }
        nKind[m->kind]++;
        for (int t = 0; t < 8; t++)
            nTrig[t] += (nKinds >> t) & 1;
        nNone += !nKinds;
        nBack += m->return_ticks > 0;
        printf("%s: mover sec%d %s own %s travel %dt returns %dt floor %d/%d ceiling %d/%d", pzMap, m->sector,
            aKindName[m->kind], aTrigName[m->trigger], m->travel_ticks, m->return_ticks, m->floorz[0], m->floorz[1],
            m->ceilingz[0], m->ceilingz[1]);
        if (m->kind == GAME_BOT_MOVER_TELEPORT)
        {
            int bIn = m->dest_sector >= 0 && m->dest_sector < numsectors && inside(m->dest_x, m->dest_y, m->dest_sector);
            printf(" to (%d,%d,%d) sec%d %s", m->dest_x, m->dest_y, m->dest_z, m->dest_sector, bIn ? "inside" : "OUTSIDE");
            nFails += !bIn;
        }
        printf(";%s\n", z);
    }
    printf("%s: %d movers:", pzMap, nGot);
    for (int k = 0; k < 7; k++)
        if (nKind[k])
            printf(" %s %d", aKindName[k], nKind[k]);
    printf("; triggered by");
    for (int k = 1; k < 8; k++)
        if (nTrig[k])
            printf(" %s %d", aTrigName[k], nTrig[k]);
    printf(", none %d; self-returning %d\n", nNone, nBack);
    /* both end states and back */
    uint64_t h0 = game_state_hash();
    int nSet = 0, nHeights = 0, nControl = -1, nTurnFails = 0, nTurnStill = 0;
    int nTurns[2] = { 0, 0 }, nTurnControl[2] = { -1, -1 }; /* [0] slides, [1] rotating doors */
    SLIDEEND e;
    e.pWall = malloc(sizeof(int32_t)*2*numwalls);
    e.pMoved = malloc(numwalls);
    int32_t *pWall0 = malloc(sizeof(int32_t)*2*numwalls);
    for (int i = 0; i < nGot; i++)
    {
        game_bot_mover_t *m = &aMover[i];
        if (m->kind == GAME_BOT_MOVER_SLIDE || m->kind == GAME_BOT_MOVER_ROTATE)
        {
            int bRotate = m->kind == GAME_BOT_MOVER_ROTATE;
            /* end 1 against end 0, then the game's run of it */
            for (int w = 0; w < numwalls; w++)
            {
                pWall0[w*2] = wall[w].x;
                pWall0[w*2+1] = wall[w].y;
            }
            game_bot_mover_set(i, 1);
            SlideEndTake(&e, m->sector);
            int nMoved = 0, nCarried = 0;
            for (int w = 0; w < numwalls; w++)
            {
                int bMoved = e.pWall[w*2] != pWall0[w*2] || e.pWall[w*2+1] != pWall0[w*2+1];
                nMoved += bMoved;
                e.pMoved[w] = bMoved || (w >= sector[m->sector].wallptr && w < sector[m->sector].wallptr+sector[m->sector].wallnum);
            }
            game_bot_mover_set(i, 0);
            for (int k = 0; k < e.nSprites; k++)
            {
                spritetype *s = &sprite[e.aSprite[k]];
                nCarried += s->x != e.aSpriteXY[k][0] || s->y != e.aSpriteXY[k][1] || s->ang != e.aSpriteXY[k][2];
            }
            int bBack = game_state_hash() == h0;
            XSECTOR *x = &xsector[sector[m->sector].extra];
            printf("%s: %s sec%d type %d drag %d markers ang %d/%d: set 1 moves %d walls, %d of %d sprites; set 0: state hash %s\n",
                pzMap, aKindName[m->kind], m->sector, sector[m->sector].type, x->Drag, sprite[x->marker0].ang,
                bRotate ? -1 : sprite[x->marker1].ang, nMoved, nCarried, e.nSprites, bBack ? "kept" : "CHANGED");
            /* a slide that moves nothing is a fault (sprite-only slides
             * such as BB4's 54-56 move sprites, not walls); a rotating
             * sector may: its marker's angle 0 (BB6 80-87 and 140-147, a
             * timed cycle that turns by 0), or no wall marked to turn and
             * nothing standing on it to drag (CPBB02 1). The game's own run
             * below shows whether its walls stay. */
            nTurnStill += !nMoved && !nCarried;
            nTurnFails += !bBack || (!bRotate && !nMoved && !nCarried) || sector[m->sector].type == kSectorRotateStep;
            fflush(stdout);
            pid_t pid = fork();
            if (pid == 0)
            {
                int nCode = SlideByGame(pzMap, m, &e);
                fflush(stdout);
                _exit(nCode);
            }
            int status = 1;
            waitpid(pid, &status, 0);
            nTurnFails += !WIFEXITED(status) || WEXITSTATUS(status) != 0;
            nTurns[bRotate]++;
            if (nTurnControl[bRotate] < 0 && (nMoved || nCarried))
                nTurnControl[bRotate] = i;
            continue;
        }
        if (m->kind != GAME_BOT_MOVER_DOOR && m->kind != GAME_BOT_MOVER_LIFT)
            continue;
        for (int s = 1; s >= 0; s--)
        {
            game_bot_mover_set(i, s);
            nHeights += sector[m->sector].floorz != m->floorz[s] || sector[m->sector].ceilingz != m->ceilingz[s];
        }
        nSet++;
        if (nControl < 0)
            nControl = i;
    }
    int bKept = game_state_hash() == h0, bCaught = 1, bTurnCaught[2] = { 1, 1 };
    /* all at once: every door, lift, slide and rotating door to 1, then all to 0 */
    for (int s = 1; s >= 0; s--)
        for (int i = 0; i < nGot; i++)
            game_bot_mover_set(i, s);
    int bAllKept = game_state_hash() == h0;
    if (nControl >= 0)
    {
        game_bot_mover_set(nControl, 1);
        bCaught = game_state_hash() != h0;
        game_bot_mover_set(nControl, 0);
        bCaught &= game_state_hash() == h0;
    }
    for (int k = 0; k < 2; k++)
        if (nTurnControl[k] >= 0)
        {
            game_bot_mover_set(nTurnControl[k], 1);
            bTurnCaught[k] = game_state_hash() != h0;
            game_bot_mover_set(nTurnControl[k], 0);
            bTurnCaught[k] &= game_state_hash() == h0;
        }
    free(e.pWall);
    free(e.pMoved);
    free(pWall0);
    nFails += !bKept || !bAllKept || !bCaught || !bTurnCaught[0] || !bTurnCaught[1] || nHeights || nTurnFails;
    printf("%s: mover_set: %d doors and lifts, %d slides and %d rotating doors to both ends and back, heights wrong %d,"
        " slides and rotating doors failed %d (still %d), state hash %s, all at once %s; controls %s, slide %s, rotate %s: %s\n",
        pzMap, nSet, nTurns[0], nTurns[1], nHeights, nTurnFails, nTurnStill, bKept ? "kept" : "CHANGED",
        bAllKept ? "kept" : "CHANGED", bCaught ? "caught" : "NOT CAUGHT",
        nTurnControl[0] < 0 ? "none" : bTurnCaught[0] ? "caught" : "NOT CAUGHT",
        nTurnControl[1] < 0 ? "none" : bTurnCaught[1] ? "caught" : "NOT CAUGHT",
        nFails ? "FAIL" : "PASS");
    /* hazards: floors that hurt (actTouchFloor) */
    int nDamaging = 0, nLava = 0, nUnderwater = 0;
    for (int i = 0; i < numsectors; i++)
    {
        XSECTOR *x = sector[i].extra > 0 ? &xsector[sector[i].extra] : NULL;
        nDamaging += x && (sector[i].type == kSectorDamage || x->damageType > 0);
        nLava += tileGetSurfType(i, 0x4000) == kSurfLava;
        nUnderwater += x && x->Underwater;
    }
    printf("%s: hazards: %d damage sectors, %d lava floors, %d underwater sectors\n", pzMap, nDamaging, nLava, nUnderwater);
    return nFails ? 1 : 0;
}

/* ---- swimming (--bot-swim MAP) ----
 * The probe's moves in water (spec 3.2's swim up and down). Every
 * underwater sector: a body floating at a point inside it (feet a third of
 * the way up from the floor), 30 ticks of nothing, of JUMP and of CROUCH:
 * CROUCH must end lower than nothing (or at the floor), JUMP higher where
 * there is room (nothing's end at least a standing body's height and 1,024
 * below the ceiling; lower sectors are tunnels). Where the sector's
 * ceiling is a water link, JUMP held must take the body out of the water
 * (into the sector above, not swimming) within 300 ticks: the first probe
 * length, in steps of 5 ticks, that ends out; the end of the first tick
 * above the surface (feet still below its floor) must be a pose the probe
 * takes for 10 more ticks. Every water surface (a
 * sector whose floor links down into water): a body standing on it must
 * be in the water after 60 ticks of nothing or of CROUCH. The state hash
 * must be the map start's after it all. */
static int IsWaterLink(int nLink, int bUpper)
{
    if (nLink < 0)
        return 0;
    int nType = sprite[nLink].type;
    return bUpper ? nType == kMarkerUpWater || nType == kMarkerUpGoo : nType == kMarkerLowWater || nType == kMarkerLowGoo;
}

/* Try k of a point inside the sector: the middle of its box first, then
 * random points. */
static int InsidePoint(int nSector, int k, int *px, int *py)
{
    sectortype *pSector = &sector[nSector];
    int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (int w = pSector->wallptr; w < pSector->wallptr+pSector->wallnum; w++)
    {
        x0 = min(x0, wall[w].x); x1 = max(x1, wall[w].x);
        y0 = min(y0, wall[w].y); y1 = max(y1, wall[w].y);
    }
    if (x1 <= x0 || y1 <= y0)
        return -1;
    *px = x0+(x1-x0)/2;
    *py = y0+(y1-y0)/2;
    if (k == 0 && inside(*px, *py, nSector))
        return 0;
    for (int n = 0; n < 64; n++)
    {
        *px = x0+RandRange(x1-x0);
        *py = y0+RandRange(y1-y0);
        if (inside(*px, *py, nSector))
            return 0;
    }
    return -1;
}

static void SwimRun(const game_bot_pose_t *from, uint32_t nButtons, int nTicks, game_bot_pose_t *to)
{
    static game_input_t aCmd[300];
    memset(aCmd, 0, sizeof(aCmd));
    for (int t = 0; t < nTicks; t++)
        aCmd[t].buttons = nButtons;
    if (game_bot_probe(from, aCmd, nTicks, to) < 0)
        to->sector = -1;
}

static const char *Where(const game_bot_pose_t *p)
{
    static char z[4][64];
    static int n;
    char *s = z[n++ & 3];
    if (p->sector < 0)
        snprintf(s, 64, "refused");
    else
        snprintf(s, 64, "sec%d z %d%s%s", p->sector, p->z, IsUnderwaterSector(p->sector) ? " under" : "",
            (p->flags & GAME_BOT_POSE_WATER) ? " WATER" : (p->flags & GAME_BOT_POSE_GROUND) ? " ground" : " air");
    return s;
}

int RunBotSwim(const char *pzData, const char *pzMap, int nPool, int nGrowth)
{
    host_open(pzData);
    game_init();
    StartBloodBath(pzMap, nPool, nGrowth, 2);
    uint64_t h0 = game_state_hash();
    game_bot_body_t body;
    game_bot_body(&body);
    int nWater = 0, nPosed = 0, nRoom = 0, nUp = 0, nDown = 0, nLinked = 0, nOut = 0, nOutTicks = 0, nGoo = 0, nChain = 0;
    int nSurface = 0, nSurfacePosed = 0, nIdleIn = 0, nCrouchIn = 0, nFails = 0;
    for (int i = 0; i < numsectors; i++)
    {
        int x, y;
        if (IsUnderwaterSector(i))
        {
            nWater++;
            int bLinked = IsWaterLink(gLowerLink[i], 0);
            nLinked += bLinked;
            nGoo += bLinked && sprite[gLowerLink[i]].type == kMarkerLowGoo;
            if (InsidePoint(i, 0, &x, &y) < 0)
            {
                printf("%s: swim sec%d: no inside point\n", pzMap, i);
                continue;
            }
            game_bot_pose_t from, idle, up, down, out;
            memset(&from, 0, sizeof(from));
            int32_t cz, fz;
            getzsofslope(i, x, y, &cz, &fz);
            from.x = x;
            from.y = y;
            from.z = fz-(fz-cz)/3;
            from.sector = (int16_t)i;
            from.flags = GAME_BOT_POSE_WATER;
            SwimRun(&from, 0, 30, &idle);
            if (idle.sector < 0)
            {
                printf("%s: swim sec%d: pose refused\n", pzMap, i);
                continue;
            }
            nPosed++;
            SwimRun(&from, GAME_IN_JUMP, 30, &up);
            SwimRun(&from, GAME_IN_CROUCH, 30, &down);
            int bRoom = idle.z-body.height_stand-cz >= 1024;
            int bUp = up.sector >= 0 && (up.z < idle.z || !IsUnderwaterSector(up.sector));
            int bDown = down.sector >= 0 && (down.z > idle.z
                || down.z >= getflorzofslope(down.sector, down.x, down.y)-256);
            /* out: from this point, else from other points (a ceiling
             * near the point, as a ledge beside it, can hold the body
             * under) */
            int nOutAt = 0, nOutTry = 0;
            game_bot_pose_t outFrom = from;
            memset(&out, 0, sizeof(out));
            out.sector = -1;
            for (int k = 0; bLinked && k < 16 && !nOutAt; k++)
            {
                game_bot_pose_t at = from;
                if (k > 0)
                {
                    int32_t cz2, fz2;
                    if (InsidePoint(i, k, &x, &y) < 0)
                        break;
                    getzsofslope(i, x, y, &cz2, &fz2);
                    at.x = x;
                    at.y = y;
                    at.z = fz2-(fz2-cz2)/3;
                }
                nOutTry = k;
                outFrom = at;
                for (int t = 5; t <= 300 && !nOutAt; t += 5)
                {
                    SwimRun(&at, GAME_IN_JUMP, t, &out);
                    if (out.sector >= 0 && !IsUnderwaterSector(out.sector) && !(out.flags & GAME_BOT_POSE_WATER))
                        nOutAt = t;
                }
            }
            int bOut = nOutAt > 0;
            /* the first tick above the surface (feet still below its
             * floor) must be a pose the probe takes again */
            int nCrossAt = 0, bChain = 1;
            game_bot_pose_t cross, after;
            for (int t = 1; bOut && t <= nOutAt && !nCrossAt; t++)
            {
                SwimRun(&outFrom, GAME_IN_JUMP, t, &cross);
                if (cross.sector >= 0 && !IsUnderwaterSector(cross.sector))
                    nCrossAt = t;
            }
            if (nCrossAt)
            {
                SwimRun(&cross, 0, 10, &after);
                bChain = after.sector >= 0;
                nChain += bChain;
            }
            nRoom += bRoom;
            nUp += bRoom && bUp;
            nDown += bDown;
            nOut += bLinked && bOut;
            nOutTicks = max(nOutTicks, nOutAt);
            int bOk = (!bRoom || bUp) && bDown && (!bLinked || bOut) && bChain;
            nFails += !bOk;
            printf("%s: swim sec%d floor %d ceiling %d%s%s: from z %d; 30t nothing %s, JUMP %s, CROUCH %s", pzMap, i, fz,
                cz, bRoom ? "" : " (tunnel)", bLinked ? " (surface above)" : "", from.z, Where(&idle), Where(&up),
                Where(&down));
            if (bLinked)
                printf("; JUMP held: %s after %dt (point %d), above the surface after %dt at %s, 10t on from there %s",
                    bOut ? Where(&out) : "NOT OUT", nOutAt, nOutTry, nCrossAt, nCrossAt ? Where(&cross) : "-",
                    nCrossAt ? Where(&after) : "-");
            printf(": %s\n", bOk ? "PASS" : "FAIL");
        }
        if (IsWaterLink(gUpperLink[i], 1))
        {
            nSurface++;
            game_bot_pose_t from, idle, crouch;
            idle.sector = -1;
            /* a point a body can stand on */
            for (int k = 0; k < 16 && idle.sector < 0; k++)
            {
                if (InsidePoint(i, k, &x, &y) < 0)
                    break;
                memset(&from, 0, sizeof(from));
                from.x = x;
                from.y = y;
                from.z = getflorzofslope(i, x, y);
                from.sector = (int16_t)i;
                from.flags = GAME_BOT_POSE_GROUND;
                SwimRun(&from, 0, 60, &idle);
            }
            if (idle.sector < 0)
            {
                printf("%s: surface sec%d: no standing pose (floor %d ceiling %d, a standing body %d)\n", pzMap, i,
                    sector[i].floorz, sector[i].ceilingz, body.height_stand);
                continue;
            }
            nSurfacePosed++;
            SwimRun(&from, GAME_IN_CROUCH, 60, &crouch);
            int bIdleIn = (idle.flags & GAME_BOT_POSE_WATER) != 0;
            int bCrouchIn = crouch.sector >= 0 && (crouch.flags & GAME_BOT_POSE_WATER);
            nIdleIn += bIdleIn;
            nCrouchIn += bCrouchIn;
            nFails += !bIdleIn || !bCrouchIn;
            printf("%s: surface sec%d: 60t nothing %s, CROUCH %s: %s\n", pzMap, i, Where(&idle), Where(&crouch),
                bIdleIn && bCrouchIn ? "PASS" : "FAIL");
        }
    }
    int bKept = game_state_hash() == h0;
    nFails += !bKept;
    printf("%s: bot swim: %d underwater sectors (%d goo), %d posed: CROUCH sinks %d, JUMP rises %d of %d with room;"
        " %d with a surface above, JUMP held takes out %d (within %dt), probed on from the first tick above %d;"
        " %d surfaces, %d posed: in the water after 60t nothing %d, CROUCH %d; state hash %s: %s\n",
        pzMap, nWater, nGoo, nPosed, nDown, nUp, nRoom, nLinked, nOut, nOutTicks, nChain, nSurface, nSurfacePosed,
        nIdleIn, nCrouchIn, bKept ? "kept" : "CHANGED", nFails ? "FAIL" : "PASS");
    return nFails ? 1 : 0;
}

/* ---- weapons (--bot-weapons MAP) ----
 * Per weapon and fire mode, in a 2-player BloodBath: player 0 holds every
 * weapon with full ammunition and faces player 1 (no armour, health raised
 * so that nothing kills him) 1,024 units away on open floor. One shot: the
 * first entry into a fire function, then the button is let go; 90 ticks
 * later the target's and the shooter's health loss, the projectile's
 * speed (its first two ticks) and the explosion it made. Then 150 ticks of
 * the button held (guns) or pressed every other tick (thrown weapons): the
 * ticks between fire-function entries. */
void FirePitchfork(int, void *); void FireSpray(int, void *); void ThrowCan(int, void *); void DropCan(int, void *);
void ExplodeCan(int, void *); void ThrowBundle(int, void *); void DropBundle(int, void *); void ExplodeBundle(int, void *);
void ThrowProx(int, void *); void DropProx(int, void *); void ThrowRemote(int, void *); void DropRemote(int, void *);
void FireRemote(int, void *); void FireShotgun(int, void *); void FireTommy(int, void *); void FireSpread(int, void *);
void AltFireSpread(int, void *); void AltFireSpread2(int, void *); void FireFlare(int, void *); void AltFireFlare(int, void *);
void FireVoodoo(int, void *); void AltFireVoodoo(int, void *); void DropVoodooQav(int, void *); void FireTesla(int, void *);
void AltFireTesla(int, void *); void FireNapalm(int, void *); void FireNapalm2(int, void *); void AltFireNapalm(int, void *);
void FireLifeLeech(int, void *); void AltFireLifeLeech(int, void *);

static const struct { void (*pFn)(int, void *); const char *pzName; } aFire[] = {
#define F(f) { f, #f }
    F(FirePitchfork), F(FireSpray), F(ThrowCan), F(DropCan), F(ExplodeCan), F(ThrowBundle), F(DropBundle), F(ExplodeBundle),
    F(ThrowProx), F(DropProx), F(ThrowRemote), F(DropRemote), F(FireRemote), F(FireShotgun), F(FireTommy), F(FireSpread),
    F(AltFireSpread), F(AltFireSpread2), F(FireFlare), F(AltFireFlare), F(FireVoodoo), F(AltFireVoodoo), F(DropVoodooQav),
    F(FireTesla), F(AltFireTesla), F(FireNapalm), F(FireNapalm2), F(AltFireNapalm), F(FireLifeLeech), F(AltFireLifeLeech),
#undef F
};
enum { kFires = sizeof(aFire)/sizeof(aFire[0]) };
static int nWTick, nFireCount, aFireTick[256], nFirst = -1, nVectors;

static void WeaponEnter(void *pFunction)
{
    if (pFunction == (void *)actFireVector)
        nVectors++;
    for (int i = 0; i < kFires; i++)
        if (pFunction == (void *)aFire[i].pFn)
        {
            if (nFirst < 0)
                nFirst = i;
            if (nFireCount < 256)
                aFireTick[nFireCount++] = nWTick;
        }
}

static void WTick(PLAYER *p0, uint32_t nButtons, int nWeapon)
{
    game_input_t in[2];
    memset(in, 0, sizeof(in));
    in[p0->nPlayer].buttons = nButtons;
    in[p0->nPlayer].weapon = (uint8_t)nWeapon;
    nWTick++;
    game_tick(in, 2);
}

static void WeaponCase(int nWeapon, int bAlt)
{
    PLAYER *p0 = &gPlayer[0], *p1 = &gPlayer[1];
    for (int w = 1; w < 13; w++)
        p0->hasWeapon[w] = 1;
    for (int a = 0; a < 12; a++)
        p0->ammoCount[a] = gAmmoInfo[a].max;
    /* the target: 1,024 ahead on open floor (a direction whose line is clear) */
    spritetype *s0 = p0->pSprite, *s1 = p1->pSprite;
    int bPlaced = 0;
    for (int a = 0; a < 2048 && !bPlaced; a += 32)
    {
        int x = s0->x+mulscale30(1024, Cos(a)), y = s0->y+mulscale30(1024, Sin(a));
        int nSector = s0->sectnum;
        if (!FindSector(x, y, &nSector))
            continue;
        int fz = getflorzofslope(nSector, x, y), fz0 = getflorzofslope(s0->sectnum, s0->x, s0->y);
        if (klabs(fz-fz0) > 1024 || getceilzofslope(nSector, x, y) > fz-20000)
            continue;
        if (!cansee(s0->x, s0->y, fz0-12000, s0->sectnum, x, y, fz-12000, nSector))
            continue;
        int top, bottom;
        GetSpriteExtents(s1, &top, &bottom);
        ChangeSpriteSect(s1->index, nSector);
        s1->x = x; s1->y = y; s1->z = fz-(bottom-s1->z);
        s0->ang = (short)a;
        p0->q16ang = fix16_from_int(a);
        p0->angold = a;
        bPlaced = 1;
    }
    if (!bPlaced)
    {
        printf("weapon %d%s: no clear line from the start\n", nWeapon, bAlt ? " alt" : "");
        return;
    }
    for (int t = 0; t < 60; t++)
        WTick(p0, 0, t == 0 ? nWeapon : 0);
    p1->pXSprite->health = 2000<<4;
    p0->pXSprite->health = 2000<<4;
    for (int k = 0; k < 3; k++)
        p1->armor[k] = 0;
    int h1 = p1->pXSprite->health, h0 = p0->pXSprite->health;
    uint32_t nButton = bAlt ? GAME_IN_ALTFIRE : GAME_IN_FIRE;
    int bThrown = nWeapon == kWeaponTNT || nWeapon == kWeaponProxyTNT || nWeapon == kWeaponRemoteTNT || (nWeapon == kWeaponSprayCan && bAlt);
    int nHeld = p0->curWeapon;
    /* sprites before the shot */
    static uint8_t bOld[16384];
    for (int i = 0; i < kMaxSprites; i++)
        bOld[i] = sprite[i].statnum < kMaxStatus;
    host_probe_enter = WeaponEnter;
    nFireCount = 0; nFirst = -1; nVectors = 0;
    int nShotStart = nWTick;
    /* a thrown weapon is held 10 ticks (the throw's strength), then let go */
    for (int t = 0; t < 90 && nFireCount == 0; t++)
        WTick(p0, bThrown && t >= 10 ? 0 : nButton, 0);
    int nShotTick = nWTick-nShotStart, nVectorsShot = nVectors;
    int nMissile = -1, nMissileType = -1, x1 = 0, y1 = 0, nSpeed = -1, nExplosion = -1;
    for (int k = -1; k < 90 && nFireCount; k++)
    {
        if (k >= 0)
            WTick(p0, 0, 0);
        for (int i = 0; i < kMaxSprites; i++)
        {
            spritetype *s = &sprite[i];
            if (s->statnum >= kMaxStatus || bOld[i] || i == s0->index)
                continue;
            if (nMissile < 0 && (s->statnum == kStatProjectile || s->statnum == kStatThing) && k < 1
                && actSpriteOwnerToSpriteId(s) == s0->index)
            {
                nMissile = i; nMissileType = s->type; x1 = s->x; y1 = s->y;
            }
            if (s->statnum == kStatExplosion && nExplosion < 0)
                nExplosion = s->type;
        }
        if (k == 0 && nMissile >= 0 && sprite[nMissile].statnum < kMaxStatus && sprite[nMissile].type == nMissileType)
            nSpeed = approxDist(sprite[nMissile].x-x1, sprite[nMissile].y-y1);
    }
    int nDamage = (h1-p1->pXSprite->health)>>4, nSelf = (h0-p0->pXSprite->health)>>4;
    int nShotFire = nFirst;
    /* refire: 150 ticks held, or pressed every other tick */
    p1->pXSprite->health = 2000<<4;
    p0->pXSprite->health = 2000<<4;
    for (int a = 0; a < 12; a++)
        p0->ammoCount[a] = gAmmoInfo[a].max;
    nFireCount = 0; nFirst = -1;
    for (int k = 0; k < 150; k++)
        WTick(p0, bThrown && (k & 1) ? 0 : nButton, 0);
    host_probe_enter = NULL;
    int nHoldDamage = ((2000<<4)-p1->pXSprite->health)>>4, nHoldSelf = ((2000<<4)-p0->pXSprite->health)>>4;
    int nGaps = 0, nGapSum = 0, nGapMin = 1 << 30;
    for (int i = 1; i < nFireCount; i++)
    {
        int g = aFireTick[i]-aFireTick[i-1];
        if (g <= 0)
            continue;
        nGaps++; nGapSum += g; nGapMin = min(nGapMin, g);
    }
    printf("weapon %d%s (held %d): fire %s at tick %d (%s, %d vectors); target -%d self -%d; projectile type %d speed %d"
        " (table %d); explosion %d radius %d;"
        " refire %d shots in 150t, mean %.1ft min %dt; 150t: target -%d self -%d\n", nWeapon, bAlt ? " alt" : "",
        nHeld, nShotFire >= 0 ? aFire[nShotFire].pzName : "none", nShotTick, nVectorsShot ? "hitscan" : "no vector",
        nVectorsShot, nDamage, nSelf, nMissileType, nSpeed,
        nMissileType >= kMissileBase && nMissileType < kMissileMax ? missileInfo[nMissileType-kMissileBase].velocity>>12 : -1, nExplosion,
        nExplosion >= 0 ? explodeInfo[nExplosion].radius : -1, nFireCount,
        nGaps ? (double)nGapSum/nGaps : 0.0, nGaps ? nGapMin : 0, nHoldDamage, nHoldSelf);
}

int RunBotWeapons(const char *pzData, const char *pzMap, int nPool, int nGrowth)
{
    host_open(pzData);
    game_init();
    for (int w = 1; w <= 12; w++)
        for (int bAlt = 0; bAlt < 2; bAlt++)
        {
            fflush(stdout);
            pid_t pid = fork();
            if (pid == 0)
            {
                StartBloodBath(pzMap, nPool, nGrowth, 2);
                WeaponCase(w, bAlt);
                fflush(stdout);
                _exit(0);
            }
            int status = 0;
            waitpid(pid, &status, 0);
        }
    for (int v = 0; v < kVectorMax; v++)
        printf("vector %d: damage %d type %d range %d\n", v, gVectorData[v].dmg, gVectorData[v].dmgType, gVectorData[v].maxDist);
    for (int m = kMissileBase; m < kMissileMax; m++)
        printf("missile %d: speed %d per tick\n", m, missileInfo[m-kMissileBase].velocity>>12);
    for (int e = 0; e < 11; e++)
        printf("explosion %d: radius %d damage %d+%d type %d burn %d\n", e, explodeInfo[e].radius, explodeInfo[e].dmg,
            explodeInfo[e].dmgRng, explodeInfo[e].dmgType, explodeInfo[e].burnTime);
    return 0;
}

/* ---- the rest of the interface (--bot-api MAP) ---- */

static const char *const aClassName[] = { "weapon", "ammo", "health", "armour", "power-up", "inventory", "key", "flag", "pack" };

/* A plan of at most 8 actions from `facts` that gives the goal (breadth
 * first over the action table, as the engine's planner may search it);
 * its length, or -1. */
static int PlanLength(uint64_t facts, const game_bot_goal_t *g)
{
    int nActions;
    const game_bot_action_t *a = game_bot_actions(&nActions);
    static uint64_t aQueue[4096];
    static uint8_t aDepth[4096];
    int nHead = 0, nTail = 0;
    aQueue[nTail] = facts; aDepth[nTail++] = 0;
    while (nHead < nTail)
    {
        uint64_t s = aQueue[nHead];
        int d = aDepth[nHead++];
        if ((s & g->want_set) == g->want_set && !(s & g->want_clear))
            return d;
        if (d == 8)
            continue;
        for (int i = 0; i < nActions; i++)
        {
            if ((s & a[i].pre_set) != a[i].pre_set || (s & a[i].pre_clear))
                continue;
            uint64_t t = (s | a[i].eff_set) & ~a[i].eff_clear;
            int bSeen = 0;
            for (int k = 0; k < nTail && !bSeen; k++)
                bSeen = aQueue[k] == t;
            if (!bSeen && nTail < 4096)
            {
                aQueue[nTail] = t;
                aDepth[nTail++] = (uint8_t)(d+1);
            }
        }
    }
    return -1;
}

/* Facts, scores and the best goal's plan for player 0 with `view`; the
 * count of wanted goals (score > 0) without a plan. */
static int Brain(const char *pzMap, const char *pzCase, const game_bot_view_t *view)
{
    int nGoals;
    const game_bot_goal_t *g = game_bot_goals(&nGoals);
    uint64_t f = game_bot_facts(0, view);
    int32_t aScore[32];
    game_bot_scores(0, view, f, aScore);
    int nBest = 0, nNoPlan = 0;
    printf("%s: brain %s: facts %016llx;", pzMap, pzCase, (unsigned long long)f);
    for (int i = 0; i < nGoals; i++)
    {
        int n = aScore[i] > 0 ? PlanLength(f, &g[i]) : 0;
        if (aScore[i] > 0)
            printf(" %s %d (plan %d)", g[i].name, aScore[i], n);
        nNoPlan += aScore[i] > 0 && n < 0;
        if (aScore[i] > aScore[nBest])
            nBest = i;
    }
    printf("; chosen %s\n", g[nBest].name);
    return nNoPlan;
}

static void TickAll(uint32_t nButtons0)
{
    game_input_t in[2];
    memset(in, 0, sizeof(in));
    in[0].buttons = nButtons0;
    game_tick(in, 2);
}

int RunBotApi(const char *pzData, const char *pzMap, int nPool, int nGrowth)
{
    host_open(pzData);
    game_init();
    bDropPacks = 1;
    StartBloodBath(pzMap, nPool, nGrowth, 2);
    int nFails = 0;
    uint64_t h0 = game_state_hash();
    game_bot_body_t body;
    game_bot_body(&body);
    printf("%s: body radius %d height %d/%d eye %d/%d step %d jump %d run %d fall %d use %d air %dt\n", pzMap, body.radius,
        body.height_stand, body.height_crouch, body.eye_stand, body.eye_crouch, body.step_up, body.jump_up,
        body.run_speed, body.fall_safe, body.use_reach, body.air_ticks);
    /* spawns: in their sectors, and a probe can start from each */
    game_bot_pose_t aSpawn[16], to;
    int nSpawns = game_bot_spawns(aSpawn, 16), nSpawnOk = 0;
    for (int i = 0; i < nSpawns; i++)
        nSpawnOk += aSpawn[i].sector >= 0 && aSpawn[i].sector < numsectors
            && inside(aSpawn[i].x, aSpawn[i].y, aSpawn[i].sector) && game_bot_probe(&aSpawn[i], NULL, 0, &to) == 0;
    printf("%s: spawns %d (count call %d), valid poses %d\n", pzMap, nSpawns, game_bot_spawns(NULL, 0), nSpawnOk);
    nFails += nSpawns != game_bot_spawns(NULL, 0) || nSpawnOk != nSpawns;
    /* items */
    static game_bot_item_t aItem[2048];
    int nItems = game_bot_items(aItem, 2048), nPresent = 0, nClass[9] = { 0 }, nWorth[9] = { 0 }, nRespawn[9] = { 0 };
    for (int i = 0; i < nItems; i++)
    {
        nPresent += aItem[i].present;
        nClass[aItem[i].cls]++;
        nWorth[aItem[i].cls] += game_bot_item_value(0, i) > 0;
        nRespawn[aItem[i].cls] += aItem[i].respawn_ticks > 0;
    }
    printf("%s: items %d (count call %d), present %d:", pzMap, nItems, game_bot_items(NULL, 0), nPresent);
    for (int c = 0; c < 9; c++)
        if (nClass[c])
            printf(" %s %d (worth to player 0: %d, respawn: %d)", aClassName[c], nClass[c], nWorth[c], nRespawn[c]);
    printf("\n");
    nFails += nPresent != nItems || nItems != game_bot_items(NULL, 0);
    /* self, weapons */
    game_bot_self_t self;
    game_bot_self(0, &self);
    printf("%s: self 0: alive %d health %d/%d armour %d/%d/%d weapon %d ready %d owned %x inv %d/%d/%d/%d/%d sprite %d look %d air %d\n",
        pzMap, self.alive, self.health, self.health_max, self.armor[0], self.armor[1], self.armor[2], self.weapon,
        self.weapon_ready, self.weapons_owned, self.inv[0], self.inv[1], self.inv[2], self.inv[3], self.inv[4], self.sprite,
        self.look, self.air);
    nFails += !self.alive || self.sprite != gPlayer[0].nSprite;
    for (int w = 1; w <= 12; w++)
        for (int a = 0; a < 2; a++)
        {
            game_bot_weapon_t wp;
            game_bot_weapon(w, a, &wp);
            if (host_verbose && wp.valid)
                printf("%s: weapon %d%s: ammo %d hitscan %d thrown %d detonate %d self %d range %d speed %d splash %d"
                    " refire %d damage %d rating %d\n", pzMap, w, a ? " alt" : "", wp.ammo_type, wp.hitscan, wp.thrown,
                    wp.detonate, wp.self_splash, wp.range, wp.speed, wp.splash, wp.refire_ticks, wp.damage, wp.rating);
        }
    /* the brain: every present item known (path cost = distance / run speed) */
    game_bot_view_t view;
    memset(&view, 0, sizeof(view));
    spritetype *s0 = gPlayer[0].pSprite;
    for (int i = 0; i < nItems && view.items < 64; i++)
        if (aItem[i].present)
        {
            view.item_index[view.items] = (int16_t)i;
            view.item_cost[view.items++] = approxDist(aItem[i].x-s0->x, aItem[i].y-s0->y)/ClipLow(body.run_speed, 1);
        }
    int nNoPlan = Brain(pzMap, "map start", &view);
    /* inventory is a goal of its own, scored by the best item's worth: at
     * map start (nothing carried) it is wanted and plannable when an
     * inventory item in the view is worth something */
    {
        int nGoals, nInvGoal = -1, nInView = 0;
        const game_bot_goal_t *g = game_bot_goals(&nGoals);
        for (int k = 0; k < nGoals; k++)
            if (!strcmp(g[k].name, "inventory"))
                nInvGoal = k;
        for (int k = 0; k < view.items; k++)
            nInView += aItem[view.item_index[k]].cls == GAME_BOT_ITEM_INVENTORY && game_bot_item_value(0, view.item_index[k]) > 0;
        uint64_t fInv = game_bot_facts(0, &view);
        int32_t aInvScore[32];
        game_bot_scores(0, &view, fInv, aInvScore);
        int nScore = nInvGoal >= 0 ? aInvScore[nInvGoal] : -1;
        int nPlan = nInvGoal >= 0 && nScore > 0 ? PlanLength(fInv, &g[nInvGoal]) : -1;
        int bInv = nInvGoal >= 0 && (nInView ? nScore > 0 && nPlan >= 1 : nScore == 0);
        printf("%s: inventory goal: items worth something %d (%d in the view), score %d, plan %d: %s\n", pzMap,
            nWorth[GAME_BOT_ITEM_INVENTORY], nInView, nScore, nPlan, bInv ? "PASS" : "FAIL");
        nFails += !bInv;
    }
    view.enemies = 1;
    view.enemy_player[0] = 1;
    view.enemy_dist[0] = 1000;
    view.enemy_visible[0] = 1;
    nNoPlan += Brain(pzMap, "enemy in sight", &view);
    gPlayer[0].pXSprite->health = 30<<4;
    view.damage_recent = 40;
    nNoPlan += Brain(pzMap, "hurt under fire", &view);
    gPlayer[0].pXSprite->health = 100<<4;
    view.damage_recent = 0;
    view.enemies = 0;
    printf("%s: brain: wanted goals without a plan: %d\n", pzMap, nNoPlan);
    nFails += nNoPlan > 0;
    int bKept = game_state_hash() == h0;
    printf("%s: the interface's calls left the state hash: %s\n", pzMap, bKept ? "kept" : "CHANGED");
    nFails += !bKept;
    /* take an item that respawns: it goes, its worth drops to 0, and it is
     * back after respawn_ticks (an item standing on a ledge or a sprite is
     * not reached by putting the body on its sector's floor: the next one) */
    int nTake = -1, nTried = 0;
    for (int i = 0; i < nItems && nTried < 8; i++)
    {
        if (!aItem[i].present || aItem[i].respawn_ticks <= 0 || game_bot_item_value(0, i) <= 0)
            continue;
        /* a spot a body can stand on and live (the probe says) */
        game_bot_pose_t at, end;
        game_input_t still;
        memset(&at, 0, sizeof(at));
        memset(&still, 0, sizeof(still));
        at.x = aItem[i].x;
        at.y = aItem[i].y;
        at.sector = aItem[i].sector;
        at.z = getflorzofslope(at.sector, at.x, at.y);
        at.flags = GAME_BOT_POSE_GROUND;
        if (game_bot_probe(&at, &still, 1, &end) < 0 || end.damage)
            continue;
        nTried++;
        int nSector = aItem[i].sector, top, bottom;
        GetSpriteExtents(s0, &top, &bottom);
        ChangeSpriteSect(s0->index, nSector);
        s0->x = aItem[i].x;
        s0->y = aItem[i].y;
        s0->z = getflorzofslope(nSector, s0->x, s0->y)-(bottom-s0->z);
        int t = 0, nGone = -1, nBack = -1;
        game_bot_item_t it;
        for (; t < 30 && nGone < 0; t++)
        {
            TickAll(0);
            botItemDescribe(i, &it);
            if (!it.present)
                nGone = t+1;
        }
        int nWorthGone = game_bot_item_value(0, i);
        if (host_verbose)
            printf("%s: try item %d (%s, sector %d): gone %d, player 0 health %d\n", pzMap, i, aClassName[aItem[i].cls],
                nSector, nGone, gPlayer[0].pXSprite->health>>4);
        /* away from the spawn, so it is not taken again */
        ChangeSpriteSect(s0->index, aSpawn[0].sector);
        s0->x = aSpawn[0].x;
        s0->y = aSpawn[0].y;
        s0->z = aSpawn[0].z-(bottom-s0->z);
        if (nGone < 0)
            continue;
        nTake = i;
        for (t = 0; t < aItem[nTake].respawn_ticks+200 && nBack < 0; t++)
        {
            TickAll(0);
            botItemDescribe(nTake, &it);
            if (it.present)
                nBack = t+1;
        }
        int bOk = nGone > 0 && nWorthGone == 0 && nBack > 0 && klabs(nBack-aItem[nTake].respawn_ticks) <= 2;
        printf("%s: took item %d (%s %d): gone after %d ticks, worth then %d, back after %d ticks (respawn_ticks %d): %s\n",
            pzMap, nTake, aClassName[aItem[nTake].cls], aItem[nTake].id, nGone, nWorthGone, nBack,
            aItem[nTake].respawn_ticks, bOk ? "PASS" : "FAIL");
        nFails += !bOk;
        break;
    }
    if (nTake < 0)
    {
        printf("%s: no item taken in %d tries: FAIL\n", pzMap, nTried);
        nFails++;
    }
    /* death: the facts say dead, respawning wins; use brings the body back.
     * Armed, the body leaves a pack: listed after the spawns, worth
     * something to player 1, known to his facts when in his view. */
    gPlayer[0].hasWeapon[kWeaponShotgun] = gPlayer[0].hasWeapon[kWeaponTommy] = 1;
    gPlayer[0].ammoCount[2] = gPlayer[0].ammoCount[3] = 50;
    /* player 1 may have died meanwhile (on BB1 he has): respawn him */
    for (int t = 0; t < 300 && !(gPlayer[1].pXSprite && gPlayer[1].pXSprite->health > 0); t++)
    {
        game_input_t in[2];
        memset(in, 0, sizeof(in));
        in[1].buttons = t & 1 ? GAME_IN_USE : 0;
        game_tick(in, 2);
    }
    int nBefore = game_bot_items(NULL, 0);
    actDamageSprite(gPlayer[1].nSprite, gPlayer[0].pSprite, kDamageBullet, 1000<<4);
    TickAll(0);
    int nAfter = game_bot_items(aItem, 2048), nPack = nAfter-1;
    int nWorth1 = game_bot_item_value(1, nPack);
    int bPack = nAfter == nBefore+1 && aItem[nPack].cls == GAME_BOT_ITEM_PACK && aItem[nPack].present
        && aItem[nPack].amount == dropPackValue(aItem[nPack].sprite) && aItem[nPack].amount > 0 && nWorth1 > 0;
    game_bot_view_t pview;
    memset(&pview, 0, sizeof(pview));
    pview.items = 1;
    pview.item_index[0] = (int16_t)nPack;
    pview.item_cost[0] = 30;
    uint64_t fPack = game_bot_facts(1, &pview);
    int32_t aPackScore[32], nGoals;
    const game_bot_goal_t *pGoals = game_bot_goals(&nGoals);
    game_bot_scores(1, &pview, fPack, aPackScore);
    int nPackGoal = -1;
    for (int g = 0; g < nGoals; g++)
        if (!strcmp(pGoals[g].name, "get pack"))
            nPackGoal = g;
    int nPackPlan = nPackGoal >= 0 ? PlanLength(fPack, &pGoals[nPackGoal]) : -1;
    /* a player who has all of it: worth 0 (dropPackTake would leave it) */
    static PLAYER saved;
    saved = gPlayer[1];
    for (int w = 1; w <= 12; w++)
        gPlayer[1].hasWeapon[w] = 1;
    for (int a = 0; a < 12; a++)
        gPlayer[1].ammoCount[a] = gAmmoInfo[a].max;
    for (int k = 0; k < kPackMax; k++)
        gPlayer[1].packSlots[k].curAmount = 100;
    int nWorthFull = game_bot_item_value(1, nPack);
    gPlayer[1] = saved;
    bPack = bPack && (fPack & (1ull << 20)) && nPackGoal >= 0 && aPackScore[nPackGoal] > 0 && nPackPlan >= 1
        && nWorthFull == 0;
    printf("%s: pack: items %d -> %d, last %s value %d, worth to player 1 %d (with everything: %d), player 1 knows it %d,"
        " get-pack score %d plan %d: %s\n", pzMap, nBefore, nAfter, aClassName[aItem[nPack].cls], aItem[nPack].amount,
        nWorth1, nWorthFull, (int)((fPack >> 20) & 1), nPackGoal >= 0 ? aPackScore[nPackGoal] : -1, nPackPlan,
        bPack ? "PASS" : "FAIL");
    nFails += !bPack;
    /* picked up: player 1 on the pack takes it; the list drops it */
    {
        spritetype *s1 = gPlayer[1].pSprite;
        int top, bottom, nGot = -1;
        GetSpriteExtents(s1, &top, &bottom);
        ChangeSpriteSect(s1->index, aItem[nPack].sector);
        s1->x = aItem[nPack].x;
        s1->y = aItem[nPack].y;
        s1->z = getflorzofslope(aItem[nPack].sector, s1->x, s1->y)-(bottom-s1->z);
        for (int t = 0; t < 30 && nGot < 0; t++)
        {
            TickAll(0);
            if (game_bot_items(NULL, 0) == nBefore)
                nGot = t+1;
        }
        int bTaken = nGot > 0;
        printf("%s: pack picked up by player 1 after %d ticks, items back to %d: %s\n", pzMap, nGot, game_bot_items(NULL, 0),
            bTaken ? "PASS" : "FAIL");
        nFails += !bTaken;
    }
    uint64_t f = game_bot_facts(0, &view);
    int32_t aScore[32];
    game_bot_scores(0, &view, f, aScore);
    int nUse = -1;
    for (int t = 0; t < 300 && nUse < 0; t++)
    {
        TickAll(t & 1 ? GAME_IN_USE : 0);
        game_bot_self(0, &self);
        if (self.alive)
            nUse = t+1;
    }
    int bDead = (f & 2) && aScore[0] >= 10000 && nUse > 0;
    printf("%s: death: facts %016llx, respawn score %d, alive again after %d ticks of use presses: %s\n", pzMap,
        (unsigned long long)f, aScore[0], nUse, bDead ? "PASS" : "FAIL");
    nFails += !bDead;
    /* expiry: an untouched pack leaves the list after its lifetime
     * (kDropPackTicks) */
    {
        gPlayer[0].hasWeapon[kWeaponShotgun] = 1;
        gPlayer[0].ammoCount[2] = 50;
        /* player 1 to the start farthest from player 0, so nobody takes it */
        spritetype *s0b = gPlayer[0].pSprite, *s1 = gPlayer[1].pSprite;
        int nFar = 0, top, bottom;
        for (int k = 1; k < nSpawns; k++)
            if (approxDist(aSpawn[k].x-s0b->x, aSpawn[k].y-s0b->y) > approxDist(aSpawn[nFar].x-s0b->x, aSpawn[nFar].y-s0b->y))
                nFar = k;
        GetSpriteExtents(s1, &top, &bottom);
        ChangeSpriteSect(s1->index, aSpawn[nFar].sector);
        s1->x = aSpawn[nFar].x;
        s1->y = aSpawn[nFar].y;
        s1->z = aSpawn[nFar].z-(bottom-s1->z);
        int nBase = game_bot_items(NULL, 0), nGone = -1;
        actDamageSprite(gPlayer[1].nSprite, gPlayer[0].pSprite, kDamageBullet, 1000<<4);
        TickAll(0);
        int nDropped = game_bot_items(NULL, 0);
        if (host_verbose)
            printf("%s: expiry: player 0 health %d, distance to player 1 %d\n", pzMap, gPlayer[0].pXSprite->health>>4,
                approxDist(gPlayer[0].pSprite->x-gPlayer[1].pSprite->x, gPlayer[0].pSprite->y-gPlayer[1].pSprite->y));
        for (int t = 0; t < kDropPackTicks+60 && nGone < 0; t++)
        {
            TickAll(0);
            if (game_bot_items(NULL, 0) == nBase)
                nGone = t+2; /* ticks since the death tick */
        }
        int bExpired = nDropped == nBase+1 && nGone >= kDropPackTicks-2 && nGone <= kDropPackTicks+2;
        printf("%s: pack expiry: items %d -> %d, gone %d ticks after the death (lifetime %d): %s\n", pzMap, nBase, nDropped,
            nGone, kDropPackTicks, bExpired ? "PASS" : "FAIL");
        nFails += !bExpired;
    }
    printf("%s: bot api: %s\n", pzMap, nFails ? "FAIL" : "PASS");
    return nFails ? 1 : 0;
}
