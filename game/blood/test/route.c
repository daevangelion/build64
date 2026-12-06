/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/levels.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The level-flow modes of blood-trace (host test code):
 *   --mapinfo MAP   the map's start, sectors, walls and sprites with their
 *                   extension records, one line each, for planning routes
 *   --route FILE    a play route (`at T pad ...` events) as the engine's play
 *                   scene runs it: level stops followed; stops, key pickups
 *                   and kills reported with their ticks
 *   --pilot PLAN    steers the player through a plan (goto, use, fight ...)
 *                   and prints the pad events that do it, as route lines
 *   --exit          the level flow of every level of BLOOD.INI and
 *                   CRYPTIC.INI from the game's level tables: each level's
 *                   start, its normal and secret exit (next level with the
 *                   player carried, or the episode's end), a negative control
 *   --restart       game over: a dead player's use, and the restart key,
 *                   restart the level with a fresh player
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "b64/in.h"
#include "engine/core/sys.h"
#include "common_game.h"
#include "actor.h"
#include "db.h"
#include "endgame.h"
#include "eventq.h"
#include "gameutil.h"
#include "levels.h"
#include "player.h"
#include "route.h"

int RunMapInfo(const char *pzData, const char *pzMap, int nPool, int nGrowth)
{
    host_open(pzData);
    game_init();
    game_map_t map;
    host_load_map(pzMap, nPool, nGrowth, &map);
    game_map_start(&map);
    spritetype *pPlayer = gPlayer[0].pSprite;
    printf("map %s episode %d level %d title %s\n", pzMap, gGameOptions.nEpisode, gGameOptions.nLevel,
        levelGetTitle() ? levelGetTitle() : "-");
    printf("start %d %d %d ang %d sect %d\n", pPlayer->x, pPlayer->y, pPlayer->z, pPlayer->ang, pPlayer->sectnum);
    for (int i = 0; i < numsectors; i++)
    {
        sectortype *pSector = &sector[i];
        printf("sector %d walls %d %d floorz %d ceilingz %d type %d", i, pSector->wallptr, pSector->wallnum,
            pSector->floorz, pSector->ceilingz, pSector->type);
        printf(" slope %d %d", pSector->floorstat & CSTAT_SECTOR_SLOPE ? pSector->floorheinum : 0,
            pSector->ceilingstat & CSTAT_SECTOR_SLOPE ? pSector->ceilingheinum : 0);
        if (pSector->extra > 0)
        {
            XSECTOR *x = &xsector[pSector->extra];
            printf(" x tx %d rx %d cmd %d state %d key %d busy %d wait %d on %d off %d push %d wallpush %d enter %d exit %d"
                " offfloor %d onfloor %d offceil %d onceil %d locked %d once %d wind %d ang %d always %d marker %d %d",
                x->txID, x->rxID, x->command, x->state, x->Key, x->busyTimeA, x->waitTimeA, x->triggerOn, x->triggerOff,
                x->Push, x->Wallpush, x->Enter, x->Exit, x->offFloorZ, x->onFloorZ, x->offCeilZ, x->onCeilZ, x->locked,
                x->triggerOnce, x->windVel, x->windAng, x->windAlways, x->marker0, x->marker1);
        }
        printf("\n");
    }
    for (int i = 0; i < numwalls; i++)
    {
        walltype *pWall = &wall[i];
        printf("wall %d %d %d point2 %d next %d %d cstat %d type %d", i, pWall->x, pWall->y, pWall->point2,
            pWall->nextsector, pWall->nextwall, pWall->cstat, pWall->type);
        /* floor and ceiling at the wall's middle on both sides (slopes included) */
        int nSect = sectorofwall(i), mx = (pWall->x+wall[pWall->point2].x)/2, my = (pWall->y+wall[pWall->point2].y)/2;
        printf(" mid sect %d fz %d cz %d", nSect, getflorzofslope(nSect, mx, my), getceilzofslope(nSect, mx, my));
        if (pWall->nextsector >= 0)
            printf(" nfz %d ncz %d", getflorzofslope(pWall->nextsector, mx, my), getceilzofslope(pWall->nextsector, mx, my));
        if (pWall->extra > 0)
        {
            XWALL *x = &xwall[pWall->extra];
            printf(" x tx %d rx %d cmd %d state %d key %d push %d vector %d touch %d on %d off %d locked %d once %d",
                x->txID, x->rxID, x->command, x->state, x->key, x->triggerPush, x->triggerVector, x->triggerTouch,
                x->triggerOn, x->triggerOff, x->locked, x->triggerOnce);
        }
        printf("\n");
    }
    for (int i = 0; i < kMaxSprites; i++)
    {
        spritetype *pSprite = &sprite[i];
        if (pSprite->statnum >= kMaxStatus)
            continue;
        printf("sprite %d %d %d %d sect %d stat %d type %d pic %d cstat %d ang %d", i, pSprite->x, pSprite->y, pSprite->z,
            pSprite->sectnum, pSprite->statnum, pSprite->type, pSprite->picnum, pSprite->cstat, pSprite->ang);
        if (pSprite->extra > 0)
        {
            XSPRITE *x = &xsprite[pSprite->extra];
            printf(" x tx %d rx %d cmd %d state %d key %d push %d touch %d prox %d sight %d impact %d vector %d pickup %d"
                " on %d off %d locked %d once %d health %d d1 %d d2 %d d3 %d drop %d",
                x->txID, x->rxID, x->command, x->state, x->key, x->Push, x->Touch, x->Proximity, x->Sight, x->Impact,
                x->Vector, x->Pickup, x->triggerOn, x->triggerOff, x->locked, x->triggerOnce, x->health, x->data1,
                x->data2, x->data3, x->dropMsg);
        }
        printf("\n");
    }
    return 0;
}

/* engine/in/in.c's b64_input_read reads the pads; the harness has none. */
void sys_pad_read(unsigned port, b64_pad_t *pad)
{
    (void)port;
    memset(pad, 0, sizeof(*pad));
}

uint32_t sys_pad_connected(void)
{
    return 1u; /* port 0 */
}

/* ---- a play route (tools/routec/routec.py: map, maps, ticks, `at T pad
 * BUTTONS X Y`, `session SKILL [god] [give1800] [noexit]`; the rest is the
 * engine's) ---- */
#define ROUTE_MAX_EVENTS 4096
typedef struct { int tick; b64_input_t pad; } PADEVENT;
typedef struct
{
    char map[16];
    char maps[16][16];
    int nMaps, ticks;
    /* the session line: game_session(skill, flags) after game_init */
    bool bSession;
    int nSkill;
    uint32_t nSessionFlags;
    PADEVENT ev[ROUTE_MAX_EVENTS];
    int nEv;
} ROUTE;

/* routec.py's session line: SKILL 0..4, then god, give1800, noexit
 * (GAME_SESSION_*), each at most once; one line per route. */
static void ReadSession(const char *pzPath, ROUTE *r, char **w, int n)
{
    static const char *const zFlags[] = { "god", "give1800", "noexit" };
    static const uint32_t nFlags[] = { GAME_SESSION_GOD, GAME_SESSION_GIVE1800, GAME_SESSION_NOEXIT };
    if (r->bSession || strlen(w[1]) != 1 || w[1][0] < '0' || w[1][0] > '4')
    {
        fprintf(stderr, "%s: session: SKILL 0..4 and god/give1800/noexit, once\n", pzPath);
        exit(2);
    }
    r->bSession = true;
    r->nSkill = w[1][0]-'0';
    r->nSessionFlags = 0;
    for (int i = 2; i < n; i++)
    {
        int j;
        for (j = 0; j < 3 && strcmp(w[i], zFlags[j]); j++)
            ;
        if (j == 3 || (r->nSessionFlags & nFlags[j]))
        {
            fprintf(stderr, "%s: session: SKILL 0..4 and god/give1800/noexit, once\n", pzPath);
            exit(2);
        }
        r->nSessionFlags |= nFlags[j];
    }
}

/* As the engine's game scene: once after game_init. */
static void RouteSession(const ROUTE *r)
{
    if (!r->bSession)
        return;
    game_session(r->nSkill, r->nSessionFlags);
    printf("route: session skill %d flags %u\n", r->nSkill, (unsigned)r->nSessionFlags);
}

static void ReadRoute(const char *pzPath, ROUTE *r)
{
    FILE *f = fopen(pzPath, "r");
    if (!f) { fprintf(stderr, "cannot open %s\n", pzPath); exit(2); }
    memset(r, 0, sizeof(*r));
    char line[512];
    while (fgets(line, sizeof(line), f))
    {
        char *c = strchr(line, '#');
        if (c) *c = 0;
        char *w[8];
        int n = 0;
        for (char *t = strtok(line, " \t\r\n"); t && n < 8; t = strtok(NULL, " \t\r\n"))
            w[n++] = t;
        if (n == 2 && !strcmp(w[0], "map"))
            snprintf(r->map, sizeof(r->map), "%s", w[1]);
        else if (n == 2 && !strcmp(w[0], "ticks"))
            r->ticks = (int)strtol(w[1], NULL, 0);
        else if (n >= 2 && !strcmp(w[0], "maps"))
            for (int i = 1; i < n && r->nMaps < 16; i++)
                snprintf(r->maps[r->nMaps++], 16, "%s", w[i]);
        else if (n >= 2 && !strcmp(w[0], "session"))
            ReadSession(pzPath, r, w, n);
        else if (n == 6 && !strcmp(w[0], "at") && !strcmp(w[2], "pad") && r->nEv < ROUTE_MAX_EVENTS)
        {
            PADEVENT *e = &r->ev[r->nEv++];
            e->tick = (int)strtol(w[1], NULL, 0);
            e->pad.buttons = (uint16_t)strtol(w[3], NULL, 0);
            e->pad.x = (int8_t)strtol(w[4], NULL, 0);
            e->pad.y = (int8_t)strtol(w[5], NULL, 0);
            if (r->nEv > 1 && e->tick <= e[-1].tick) { fprintf(stderr, "%s: events must strictly increase\n", pzPath); exit(2); }
        }
    }
    fclose(f);
    if (!r->map[0] || r->ticks <= 0) { fprintf(stderr, "%s: no map or ticks\n", pzPath); exit(2); }
}

/* The engine's play scene (engine/test/trace.c, engine/test/route.c): route
 * tick i's pad, the last event at or before i, is game tick i+1's input
 * through b64_input_game with the previous tick's buttons held; after each
 * tick the game's stop is followed: the next map of an exit (it must be in
 * the route's pack), the current map on a restart, the route's map after
 * an episode end. */
typedef struct
{
    const ROUTE *pRoute;
    int nPool, nGrowth;
    char current[16];
    uint16_t held;
    int nExits, nStarts, nRestarts, nEpisodeEnds;
    /* episode ends through the normal exit (levelExitType), the tick of the last */
    int nEpisodeEndsNormal, nEpisodeEndTick;
    char lastExit[16];
} PLAY;

static void PrintPlayer(const char *pzWhat, int nTick)
{
    PLAYER *p = &gPlayer[0];
    spritetype *s = p->pSprite;
    printf("%s tick %d: %s at %d %d %d ang %d sect %d health %d armor %d %d %d weapon %d keys ", pzWhat, nTick,
        gGameOptions.zLevelName, s->x, s->y, s->z, s->ang, s->sectnum, p->pXSprite->health>>4, p->armor[0]>>4,
        p->armor[1]>>4, p->armor[2]>>4, p->curWeapon);
    for (int i = 1; i < 8; i++)
        putchar(p->hasKey[i] ? '0'+i : '-');
    printf(" ammo");
    for (int i = 0; i < 12; i++)
        if (p->ammoCount[i])
            printf(" %d:%d", i, p->ammoCount[i]);
    printf(" kills %d/%d", gKillMgr.at4, gKillMgr.at0);
    /* view states for picture routes: under water, delirium, a hand's choke */
    printf(" under %d delirium %d hand %d\n", p->isUnderwater, p->pwUpTime[kPwUpDeliriumShroom], p->hand);
}

/* The limit counters of PORT.md section 3 (since the last map start). */
static void PrintCounters(const char *pzWho)
{
    printf("%s last map: extension records reused: %d (peak %d of %d); effects freed for a full pool: %d; zero-vector scans: %d; zero divisors: %d\n",
        pzWho, gXSpriteRecycled, gXSpritePeak, kMaxXSprites-1, gEffectsReused, gHitscanZeroVector, gZeroDivisor);
}

/* What changed in the last tick: keys picked up, dudes killed (each
 * printed once, with the tick). */
static bool bWasAlive[kMaxSpritesRef], bHadKey[8];

static bool DudeAlive(int nSprite)
{
    spritetype *s = &sprite[nSprite];
    return s->statnum == kStatDude && s->extra > 0 && xsprite[s->extra].health > 0 && nSprite != gPlayer[0].nSprite;
}

static void TrackReset(void)
{
    for (int i = 0; i < kMaxSprites; i++)
        bWasAlive[i] = DudeAlive(i);
    for (int i = 0; i < 8; i++)
        bHadKey[i] = gPlayer[0].hasKey[i];
}

static void TrackTick(int nTick)
{
    for (int i = 0; i < kMaxSprites; i++)
    {
        bool bAlive = DudeAlive(i);
        if (bWasAlive[i] && !bAlive)
            printf("route: tick %d: dude %d (type %d) killed at %d %d sect %d\n", nTick, i, sprite[i].type, sprite[i].x,
                sprite[i].y, sprite[i].sectnum);
        bWasAlive[i] = bAlive;
    }
    for (int i = 1; i < 8; i++)
    {
        if (gPlayer[0].hasKey[i] && !bHadKey[i])
            printf("route: tick %d: key %d picked up at %d %d\n", nTick, i, gPlayer[0].pSprite->x, gPlayer[0].pSprite->y);
        bHadKey[i] = gPlayer[0].hasKey[i];
    }
}

static void PlayLoad(PLAY *p, const char *pzName, int nTick)
{
    char upper[16];
    int i;
    for (i = 0; pzName[i] && i < 15; i++)
        upper[i] = (char)(pzName[i] >= 'a' && pzName[i] <= 'z' ? pzName[i]-32 : pzName[i]);
    upper[i] = 0;
    if (pzName != p->current)
        snprintf(p->current, sizeof(p->current), "%s", pzName);
    game_map_t map;
    host_load_map(upper, p->nPool, p->nGrowth, &map);
    game_map_start(&map);
    p->nStarts++;
    printf("route: tick %d: map %s started: episode %d level %d (%s) track %d song %s\n", nTick, map.name, gGameOptions.nEpisode,
        gGameOptions.nLevel, levelGetTitle() ? levelGetTitle() : "-", host_music_track, host_music_song[0] ? host_music_song : "-");
    PrintPlayer("route:", nTick);
    TrackReset();
}

static bool InPack(const ROUTE *r, const char *pzName)
{
    if (!strcmp(r->map, pzName))
        return true;
    for (int i = 0; i < r->nMaps; i++)
        if (!strcmp(r->maps[i], pzName))
            return true;
    return false;
}

static int PlayTick(PLAY *p, int nTick, b64_input_t pad)
{
    game_input_t gi;
    b64_input_game(pad, p->held, &gi);
    p->held = pad.buttons;
    game_tick(&gi, 1);
    TrackTick(nTick);
    game_stop_t stop;
    memset(&stop, 0, sizeof(stop));
    game_stop_info(&stop);
    switch (stop.reason)
    {
    case GAME_STOP_NONE:
        break;
    case GAME_STOP_RESTART:
        printf("route: tick %d: restart map %s\n", nTick, p->current);
        p->nRestarts++;
        PlayLoad(p, p->current, nTick);
        break;
    case GAME_STOP_EPISODE_END:
        printf("route: tick %d: episode end (%s exit), back to map %s\n", nTick,
            levelExitType() == kLevelExitSecret ? "secret" : "normal", p->pRoute->map);
        PrintPlayer("route: at the episode end", nTick);
        p->nEpisodeEnds++;
        if (levelExitType() == kLevelExitNormal)
            p->nEpisodeEndsNormal++;
        p->nEpisodeEndTick = nTick;
        PlayLoad(p, p->pRoute->map, nTick);
        break;
    case GAME_STOP_EXIT_NORMAL:
    case GAME_STOP_EXIT_SECRET:
    {
        char next[16];
        int i;
        for (i = 0; stop.next_map[i] && i < 15; i++)
            next[i] = (char)(stop.next_map[i] >= 'A' && stop.next_map[i] <= 'Z' ? stop.next_map[i]+32 : stop.next_map[i]);
        next[i] = 0;
        printf("route: tick %d: %s exit to map %s (episode %d level %d)\n", nTick,
            stop.reason == GAME_STOP_EXIT_SECRET ? "secret" : "normal", next, stop.next_episode, stop.next_level);
        PrintPlayer("route: at the exit", nTick);
        if (!InPack(p->pRoute, next))
        {
            printf("route: map: the pack has no map %s\n", next);
            exit(1);
        }
        p->nExits++;
        snprintf(p->lastExit, sizeof(p->lastExit), "%s", next);
        PlayLoad(p, next, nTick);
        break;
    }
    default:
        printf("route: tick %d: stop reason %d\n", nTick, stop.reason);
        exit(1);
    }
    return stop.reason;
}

/* ROUTE_DRAW=1: after every tick the display path runs as in the engine's
 * play scene (game_view, the sprite pass on copies of the live sprites
 * near the camera, game_draw_2d), so that a display-side effect on the
 * simulation shows as a hash difference against a run without it. */
static void DrawFrame(void)
{
    static spritetype tsprite[512];
    game_view_t v;
    game_view(0, GAME_LAYOUT_FULL, &v);
    int n = 0;
    for (int i = 0; i < kMaxSprites && n < 384; i++)
    {
        if (sprite[i].statnum >= kMaxStatus || (sprite[i].cstat & 0x8000))
            continue;
        int dx = (sprite[i].x - v.x) >> 4, dy = (sprite[i].y - v.y) >> 4;
        if (dx*dx + dy*dy > 2048*2048)
            continue;
        tsprite[n] = sprite[i];
        tsprite[n].owner = (int16_t)i;
        n++;
    }
    game_view_sprites(tsprite, n, 512, &v);
    game_draw_2d(&v);
}

/* --route FILE [--every N] [--expect MAP | --expect episode-end]: the
 * route on the host, the player every N ticks; with --expect MAP, PASS
 * when the route ends the level to MAP, MAP starts and the player is alive
 * at the end; with --expect episode-end, PASS when the route ends its
 * episode exactly once, through a normal exit, with no restart. */
int RunRoute(const char *pzData, const char *pzRoute, int nEvery, const char *pzExpect, int nPool, int nGrowth)
{
    static ROUTE r;
    ReadRoute(pzRoute, &r);
    host_open(pzData);
    game_init();
    RouteSession(&r);
    PLAY p;
    memset(&p, 0, sizeof(p));
    p.pRoute = &r;
    p.nPool = nPool;
    p.nGrowth = nGrowth;
    PlayLoad(&p, r.map, 0);
    b64_input_t pad;
    memset(&pad, 0, sizeof(pad));
    int e = 0;
    /* ROUTE_HASHES=1: the state hash after every tick, as the engine's
     * trace logs it (`tick N HASH`), to compare with a scene's trace.txt */
    bool bHashes = getenv("ROUTE_HASHES") != NULL;
    bool bDraw = getenv("ROUTE_DRAW") != NULL;
    if (bHashes)
        printf("tick 0 %016llx\n", (unsigned long long)game_state_hash());
    for (int k = 1; k <= r.ticks; k++)
    {
        while (e < r.nEv && r.ev[e].tick == k-1)
            pad = r.ev[e++].pad;
        PlayTick(&p, k, pad);
        if (bDraw)
            DrawFrame();
        if (bHashes)
            printf("tick %d %016llx\n", k, (unsigned long long)game_state_hash());
        if (nEvery > 0 && k % nEvery == 0)
            PrintPlayer("route:", k);
    }
    PrintPlayer("route: end", r.ticks);
    printf("route: %d ticks, %d pad events, %d level exits, %d restarts, %d episode ends, %d map starts\n", r.ticks, r.nEv,
        p.nExits, p.nRestarts, p.nEpisodeEnds, p.nStarts);
    PrintCounters("route:");
    if (!pzExpect)
        return 0;
    if (!strcmp(pzExpect, "episode-end"))
    {
        bool bEnd = p.nEpisodeEnds == 1 && p.nEpisodeEndsNormal == 1 && !p.nRestarts;
        printf("route: episode end at tick %d through the normal exit, once, no restart: %s\n", p.nEpisodeEndTick,
            bEnd ? "PASS" : "FAIL");
        return bEnd ? 0 : 1;
    }
    bool bPass = p.nExits == 1 && !p.nRestarts && !p.nEpisodeEnds && !strcmp(p.lastExit, pzExpect)
        && !strcmp(gGameOptions.zLevelName, pzExpect) && gPlayer[0].pXSprite->health > 0;
    printf("route: level end to %s, %s started, player alive: %s\n", pzExpect, pzExpect, bPass ? "PASS" : "FAIL");
    return bPass ? 0 : 1;
}

/* ---- the pilot: a plan's steps played by steering, the pad events
 * printed. Steps, one a line (# comments):
 *   goto X Y [R]      run to within R (default 256) of X,Y, or past it
 *   run X Y [R]       the same with C-left (strafe) held, the player
 *                     turned 45 degrees right of the point: forward and
 *                     strafe add, about 1.4 times goto's speed
 *   face X Y          turn in place towards X,Y
 *   use               press A and B together (B: use; A: the jump the
 *                     routes made with use before the pad split them,
 *                     docs/controls.md, kept so they play as recorded)
 *   attack SPRITE N   face the sprite and fire (Z) until it is dead, at most N ticks
 *   fight SPRITE N [H] fire, dodge or run as a lookahead search over H ticks
 *                     finds best (PilotFight) until the sprite is dead, at
 *                     most N ticks
 *   fire N            hold Z N ticks
 *   wait N            stick centred, N ticks
 *   next              press D-pad right (next weapon)
 *   weapon W          press D-pad right until weapon W is in hand
 *   arm W             the same, each press waited out until the next
 *                     weapon is up (from a full arsenal, e.g. `session N god`)
 *   pad B X Y N       the pad as given (buttons, stick) N ticks
 *   shot NAME         a picture of the next tick
 *   ticks N           the route's length (the rest waits)
 *   at T pad B X Y    a fixed event (an earlier pilot's output), played by:
 *   replay T          the fixed events up to tick T
 * Every step prints where the player is; a step that cannot finish (dead,
 * no progress for 5 s, too long) stops the plan. ---- */
typedef struct
{
    PLAY play;
    ROUTE out;
    int k;
    b64_input_t pad;
    int nShots;
    int shotTick[100];
    char shotName[100][40];
} PILOT;

static void PilotTick(PILOT *a, uint16_t buttons, int x, int y)
{
    b64_input_t pad;
    pad.buttons = buttons;
    pad.x = (int8_t)x;
    pad.y = (int8_t)y;
    if (pad.buttons != a->pad.buttons || pad.x != a->pad.x || pad.y != a->pad.y)
    {
        ROUTE *r = &a->out;
        if (r->nEv && r->ev[r->nEv-1].tick == a->k)
            r->ev[r->nEv-1].pad = pad;
        else if (r->nEv < ROUTE_MAX_EVENTS)
        {
            r->ev[r->nEv].tick = a->k;
            r->ev[r->nEv++].pad = pad;
        }
        a->pad = pad;
    }
    a->k++;
    PlayTick(&a->play, a->k, pad);
    static int nWatch = -1;
    if (nWatch < 0)
        nWatch = getenv("PILOT_WATCH") ? atoi(getenv("PILOT_WATCH")) : 0;
    if (nWatch > 0 && a->k % nWatch == 0)
    {
        spritetype *s = gPlayer[0].pSprite;
        printf("watch tick %d: player %d %d health %d weapon %d ammo flares %d |", a->k, s->x, s->y,
            gPlayer[0].pXSprite->health>>4, gPlayer[0].curWeapon, gPlayer[0].ammoCount[1]);
        for (int i = headspritestat[kStatDude]; i >= 0; i = nextspritestat[i])
        {
            spritetype *t = &sprite[i];
            if (t == s || t->extra <= 0)
                continue;
            int d = (int)hypot((double)(t->x-s->x), (double)(t->y-s->y));
            if (d < 8000)
                printf(" %d:%d at %d,%d hp %d d %d;", i, t->type, t->x, t->y, xsprite[t->extra].health>>4, d);
        }
        for (int i = headspritestat[kStatItem]; i >= 0; i = nextspritestat[i])
            if (sprite[i].type >= kItemKeyBase && sprite[i].type <= kItemHealthRedPotion)
                printf(" %s item %d:%d at %d,%d;", sprite[i].type < kItemKeyMax ? "key" : "health", i, sprite[i].type,
                    sprite[i].x, sprite[i].y);
        printf("\n");
    }
}

static bool PilotDead(void)
{
    return gPlayer[0].pXSprite->health == 0;
}

/* The q16 angle from the player to X,Y minus the player's: -1024..1024 << 16. */
static int PilotError(int X, int Y)
{
    spritetype *s = gPlayer[0].pSprite;
    int nTarget = getangle(X-s->x, Y-s->y)<<16;
    int nErr = (nTarget-gPlayer[0].q16ang)&0x7ffffff;
    if (nErr >= (1024<<16))
        nErr -= 2048<<16;
    return nErr;
}

/* A turn of nErr (q16) in the fewest ticks at one stick value: x x 26214 a
 * tick (in.c), |x| 8..80 (the dead zone). */
static void PilotTurnPlan(int nErr, int *pX, int *pTicks)
{
    int nTicks = (int)ceil(fabs((double)nErr)/(80.0*26214.0));
    if (nTicks < 1)
        nTicks = 1;
    int x = (int)lrint((double)nErr/(26214.0*nTicks));
    if (x > 80) x = 80;
    if (x < -80) x = -80;
    if (x > -8 && x < 8)
        x = 0;
    *pX = x;
    *pTicks = nTicks;
}

static int PilotFace(PILOT *a, int X, int Y, uint16_t buttons)
{
    int x, n;
    PilotTurnPlan(PilotError(X, Y), &x, &n);
    if (x)
        for (int i = 0; i < n; i++)
            PilotTick(a, buttons, x, 0);
    return 0;
}

static double PilotDistance(int X, int Y)
{
    spritetype *s = gPlayer[0].pSprite;
    return hypot((double)(X-s->x), (double)(Y-s->y));
}

/* What one held pad does from here, tried in a child process (fork: the
 * whole game state copied, the parent's untouched): the closest approach
 * to X,Y within nMax ticks and its tick (stopping at R, at death, or 10
 * ticks past the closest). */
typedef struct { double fMiss; int nTick; } TRIAL;

static TRIAL PilotTry(PILOT *a, uint16_t buttons, int x, int y, int X, int Y, int R, int nMax)
{
    TRIAL t = { 1e30, 0 };
    int fd[2];
    if (pipe(fd))
        exit(2);
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0)
    {
        close(fd[0]);
        if (!freopen("/dev/null", "w", stdout))
            _exit(2);
        for (int i = 1; i <= nMax; i++)
        {
            PilotTick(a, buttons, x, y);
            double d = PilotDistance(X, Y);
            if (d < t.fMiss)
            {
                t.fMiss = d;
                t.nTick = i;
            }
            if (d <= R || PilotDead() || i > t.nTick+10)
                break;
        }
        if (write(fd[1], &t, sizeof(t)) != sizeof(t))
            _exit(2);
        _exit(0);
    }
    close(fd[1]);
    if (read(fd[0], &t, sizeof(t)) != sizeof(t))
        exit(2);
    close(fd[0]);
    waitpid(pid, NULL, 0);
    return t;
}

/* To within R of X,Y with as few pad changes as can be found: turn in
 * place when the point is more than 60 degrees off, then the one stick
 * value (run forward, turning at a constant rate) whose trial comes
 * closest; it is held to the point when it gets there, else for half the
 * way to its closest approach and searched again. With strafe (`run`),
 * C-left is held with the stick and the player's heading is aimed nOff
 * (q16) right of the point, the way forward plus strafe moves. */
static int PilotGoto(PILOT *a, int X, int Y, int R, uint16_t strafe, int nOff)
{
    int nStart = a->k, nFailed = 0, nImproved = a->k;
    double fBest = PilotDistance(X, Y);
    for (;;)
    {
        double fDist = PilotDistance(X, Y);
        if (fDist <= R)
            return 0;
        if (PilotDead())
            return -1;
        if (fDist < fBest-64)
        {
            fBest = fDist;
            nImproved = a->k;
        }
        /* no progress for 5 s, or too long: stuck */
        if (a->k-nStart > 1800 || a->k-nImproved > 150)
            return -2;
        int nErr = PilotError(X, Y)+nOff, x, n;
        if (nErr >= (1024<<16))
            nErr -= 2048<<16;
        else if (nErr < -(1024<<16))
            nErr += 2048<<16;
        if (fabs((double)nErr)/65536.0 > 340 || (nFailed && fabs((double)nErr)/65536.0 > 8))
        {
            PilotTurnPlan(nErr, &x, &n);
            for (int i = 0; i < n && x; i++)
                PilotTick(a, 0, x, 0);
            if (!nFailed)
                continue;
        }
        int nMax = (int)(fDist/100)+30;
        TRIAL best = { 1e30, 0 };
        int xBest = 0;
        /* the held value first (no event), then coarse, then fine */
        int xHeld = a->pad.y == 80 && a->pad.buttons == strafe ? a->pad.x : 0;
        TRIAL t = PilotTry(a, strafe, xHeld, 80, X, Y, R, nMax);
        best = t;
        xBest = xHeld;
        if (best.fMiss > R)
        {
            for (x = -80; x <= 80; x += 8)
            {
                t = PilotTry(a, strafe, x, 80, X, Y, R, nMax);
                if (t.fMiss < best.fMiss-1)
                {
                    best = t;
                    xBest = x;
                }
            }
            int xCoarse = xBest;
            for (x = xCoarse-7; x <= xCoarse+7; x++)
            {
                if (x < -80 || x > 80 || x == xCoarse || (x > -8 && x < 8 && x != 0))
                    continue;
                t = PilotTry(a, strafe, x, 80, X, Y, R, nMax);
                if (t.fMiss < best.fMiss-1)
                {
                    best = t;
                    xBest = x;
                }
            }
        }
        if (best.fMiss <= R)
        {
            for (int i = 0; i < best.nTick; i++)
                PilotTick(a, strafe, xBest, 80);
            nFailed = 0;
            continue;
        }
        if (best.nTick < 2)
        {
            /* nothing gets closer: face the point, wait for the slide to
             * stop and try again; twice is stuck */
            if (nFailed++)
                return -2;
            for (int i = 0; i < 8; i++)
                PilotTick(a, 0, 0, 0);
            continue;
        }
        nFailed = 0;
        for (int i = 0; i < best.nTick/2; i++)
            PilotTick(a, strafe, xBest, 80);
    }
}

static bool SpriteAlive(int nSprite)
{
    spritetype *s = &sprite[nSprite];
    return s->statnum == kStatDude && s->extra > 0 && xsprite[s->extra].health > 0;
}

static int PilotAttack(PILOT *a, int nSprite, int nMax)
{
    int nStart = a->k;
    while (SpriteAlive(nSprite))
    {
        if (PilotDead())
            return -1;
        if (a->k-nStart > nMax)
            return -2;
        spritetype *t = &sprite[nSprite];
        int nErr = PilotError(t->x, t->y), x, n;
        if (fabs((double)nErr)/65536.0 > 24)
        {
            PilotTurnPlan(nErr, &x, &n);
            for (int i = 0; i < n && x; i++)
                PilotTick(a, B64_PAD_Z, x, 0);
            if (!x)
                PilotTick(a, B64_PAD_Z, 0, 0);
        }
        else
            PilotTick(a, B64_PAD_Z, 0, 0);
    }
    return 0;
}

/* A fight: every 6 ticks the move whose trial (fork, H ticks, default 60)
 * scores best is played for 6 ticks. A move: fire held for its first 0, 3
 * or all ticks (and, with TNT in hand, 12, 24 or 36 ticks: light, hold,
 * throw), stick forward/back/centred, strafe left/right/none, facing the
 * target; or run, not firing, towards one of 8 compass points. Score: the
 * target's health lost (and the burn it carries) against 4 x the player's
 * health lost and the ammunition used; a kill scores high, sooner higher;
 * the player's death only when nothing else is left. */
typedef struct { uint16_t buttons; int nFire, y, nDir; } FIGHTMOVE;

static int FightTurn(int X, int Y)
{
    int nErr = PilotError(X, Y);
    if (fabs((double)nErr)/65536.0 < 24)
        return 0;
    int x = (int)lrint((double)nErr/26214.0);
    if (x > 80) x = 80;
    if (x < -80) x = -80;
    if (x > -8 && x < 8)
        x = x < 0 ? -8 : 8;
    return x;
}

/* Tick i (from 0) of move m. */
static void FightStep(PILOT *a, const FIGHTMOVE *m, int nSprite, int i)
{
    spritetype *s = gPlayer[0].pSprite, *t = &sprite[nSprite];
    int X = t->x, Y = t->y;
    if (m->nDir >= 0)
    {
        /* Build angles: 0 east, 512 south (+y) */
        X = s->x+(int)lrint(8192.0*cos(m->nDir*0.7853981633974483));
        Y = s->y+(int)lrint(8192.0*sin(m->nDir*0.7853981633974483));
    }
    PilotTick(a, (uint16_t)(m->buttons|(i < m->nFire ? B64_PAD_Z : 0)), FightTurn(X, Y), m->y);
}

static int AmmoTotal(void)
{
    int n = 0;
    for (int i = 0; i < 12; i++)
        n += gPlayer[0].ammoCount[i];
    return n;
}

static double FightTry(PILOT *a, const FIGHTMOVE *m, int nSprite, int nHorizon)
{
    double fScore = -1e30;
    int fd[2];
    if (pipe(fd))
        exit(2);
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0)
    {
        close(fd[0]);
        if (!freopen("/dev/null", "w", stdout))
            _exit(2);
        int nHealth = gPlayer[0].pXSprite->health, nAmmo = AmmoTotal();
        int nTarget = SpriteAlive(nSprite) ? xsprite[sprite[nSprite].extra].health : 0;
        int nKill = -1;
        for (int i = 0; i < nHorizon && !PilotDead(); i++)
        {
            if (nKill < 0 && SpriteAlive(nSprite))
                FightStep(a, m, nSprite, i);
            else
                PilotTick(a, 0, 0, 0);
            if (nKill < 0 && !SpriteAlive(nSprite))
                nKill = i;
        }
        if (PilotDead())
            fScore = -1e12+gPlayer[0].pXSprite->health;
        else
        {
            int nLeft = 0, nBurn = 0;
            if (SpriteAlive(nSprite))
            {
                nLeft = xsprite[sprite[nSprite].extra].health;
                nBurn = xsprite[sprite[nSprite].extra].burnTime;
            }
            fScore = (nTarget-nLeft)+(nBurn < 600 ? nBurn : 600)*0.5-4.0*(nHealth-gPlayer[0].pXSprite->health)
                -20.0*(nAmmo-AmmoTotal());
            if (nKill >= 0)
                fScore += 100000-100*nKill;
        }
        if (write(fd[1], &fScore, sizeof(fScore)) != sizeof(fScore))
            _exit(2);
        _exit(0);
    }
    close(fd[1]);
    if (read(fd[0], &fScore, sizeof(fScore)) != sizeof(fScore))
        exit(2);
    close(fd[0]);
    waitpid(pid, NULL, 0);
    return fScore;
}

static int PilotFight(PILOT *a, int nSprite, int nMax, int nHorizon)
{
    static const int ys[3] = { 0, 80, -80 };
    static const uint16_t strafes[3] = { 0, B64_PAD_C_LEFT, B64_PAD_C_RIGHT };
    static const int fires[6] = { 0, 3, 1000000, 12, 24, 36 };
    int nStart = a->k;
    while (SpriteAlive(nSprite))
    {
        if (PilotDead())
            return -1;
        if (a->k-nStart > nMax)
            return -2;
        FIGHTMOVE moves[80];
        int nMoves = 0;
        int nFires = gPlayer[0].curWeapon == kWeaponTNT ? 6 : 3;
        for (int f = 0; f < nFires; f++)
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                {
                    FIGHTMOVE m = { strafes[j], fires[f], ys[i], -1 };
                    moves[nMoves++] = m;
                }
        for (int d = 0; d < 8; d++)
        {
            FIGHTMOVE m = { 0, 0, 80, d };
            moves[nMoves++] = m;
        }
        int nBest = 0;
        double fBest = -1e300;
        for (int i = 0; i < nMoves; i++)
        {
            double f = FightTry(a, &moves[i], nSprite, nHorizon);
            if (f > fBest)
            {
                fBest = f;
                nBest = i;
            }
        }
        for (int i = 0; i < 6 && SpriteAlive(nSprite) && !PilotDead(); i++)
            FightStep(a, &moves[nBest], nSprite, i);
    }
    return 0;
}

int RunPilot(const char *pzData, const char *pzPlan, int nPool, int nGrowth)
{
    static PILOT a;
    FILE *f = fopen(pzPlan, "r");
    if (!f) { fprintf(stderr, "cannot open %s\n", pzPlan); return 2; }
    ReadRoute(pzPlan, &a.out);
    a.out.nEv = 0;
    host_open(pzData);
    game_init();
    RouteSession(&a.out);
    a.play.pRoute = &a.out;
    a.play.nPool = nPool;
    a.play.nGrowth = nGrowth;
    PlayLoad(&a.play, a.out.map, 0);
    char line[512];
    int nLine = 0, nResult = 0, nPre = 0, iPre = 0;
    static PADEVENT pre[ROUTE_MAX_EVENTS];
    while (!nResult && fgets(line, sizeof(line), f))
    {
        nLine++;
        char *c = strchr(line, '#');
        if (c) *c = 0;
        char *w[8];
        int n = 0;
        for (char *t = strtok(line, " \t\r\n"); t && n < 8; t = strtok(NULL, " \t\r\n"))
            w[n++] = t;
        if (!n || !strcmp(w[0], "map") || !strcmp(w[0], "maps") || !strcmp(w[0], "ticks") || !strcmp(w[0], "session"))
            continue;
        if (n == 6 && !strcmp(w[0], "at") && !strcmp(w[2], "pad"))
        {
            /* a fixed event, played by `replay` */
            if (nPre < ROUTE_MAX_EVENTS)
            {
                pre[nPre].tick = atoi(w[1]);
                pre[nPre].pad.buttons = (uint16_t)strtol(w[3], NULL, 0);
                pre[nPre].pad.x = (int8_t)atoi(w[4]);
                pre[nPre++].pad.y = (int8_t)atoi(w[5]);
            }
            continue;
        }
        if (n == 4 && !strcmp(w[0], "at") && !strcmp(w[2], "shot"))
            continue;
        int v1 = n > 1 ? atoi(w[1]) : 0, v2 = n > 2 ? atoi(w[2]) : 0, v3 = n > 3 ? atoi(w[3]) : 0;
        if (!strcmp(w[0], "replay") && n == 2)
        {
            while (a.k < v1)
            {
                while (iPre < nPre && pre[iPre].tick <= a.k)
                    iPre++;
                b64_input_t pad = iPre ? pre[iPre-1].pad : a.pad;
                PilotTick(&a, pad.buttons, pad.x, pad.y);
            }
        }
        else if (!strcmp(w[0], "goto") && n >= 3)
            nResult = PilotGoto(&a, v1, v2, n > 3 ? v3 : 256, 0, 0);
        else if (!strcmp(w[0], "run") && n >= 3)
            nResult = PilotGoto(&a, v1, v2, n > 3 ? v3 : 256, B64_PAD_C_LEFT, 256<<16);
        else if (!strcmp(w[0], "face") && n == 3)
            nResult = PilotFace(&a, v1, v2, 0);
        else if (!strcmp(w[0], "use"))
        {
            PilotTick(&a, B64_PAD_A|B64_PAD_B, 0, 0);
            PilotTick(&a, 0, 0, 0);
        }
        else if (!strcmp(w[0], "attack") && n == 3)
            nResult = PilotAttack(&a, v1, v2);
        else if (!strcmp(w[0], "fight") && n >= 3)
            nResult = PilotFight(&a, v1, v2, n > 3 ? v3 : 60);
        else if (!strcmp(w[0], "fire") && n == 2)
            for (int i = 0; i < v1; i++)
                PilotTick(&a, B64_PAD_Z, 0, 0);
        else if (!strcmp(w[0], "wait") && n == 2)
            for (int i = 0; i < v1; i++)
                PilotTick(&a, 0, 0, 0);
        else if (!strcmp(w[0], "next"))
        {
            PilotTick(&a, B64_PAD_RIGHT, 0, 0);
            PilotTick(&a, 0, 0, 0);
        }
        else if (!strcmp(w[0], "weapon") && n == 2)
        {
            /* D-pad right until the weapon in hand is W (at most 14 presses) */
            for (int i = 0; i < 14 && gPlayer[0].curWeapon != v1; i++)
            {
                int nWas = gPlayer[0].curWeapon;
                PilotTick(&a, B64_PAD_RIGHT, 0, 0);
                for (int j = 0; j < 40 && gPlayer[0].curWeapon == nWas; j++)
                    PilotTick(&a, 0, 0, 0);
            }
            if (gPlayer[0].curWeapon != v1)
                nResult = -2;
        }
        else if (!strcmp(w[0], "arm") && n == 2)
        {
            for (int i = 0; i < 14 && gPlayer[0].curWeapon != v1; i++)
            {
                int nWas = gPlayer[0].curWeapon;
                PilotTick(&a, B64_PAD_RIGHT, 0, 0);
                for (int j = 0; j < 60 && (gPlayer[0].curWeapon == nWas || !gPlayer[0].curWeapon); j++)
                    PilotTick(&a, 0, 0, 0);
            }
            if (gPlayer[0].curWeapon != v1)
                nResult = -2;
        }
        else if (!strcmp(w[0], "pad") && n == 5)
            for (int i = 0; i < atoi(w[4]); i++)
                PilotTick(&a, (uint16_t)strtol(w[1], NULL, 0), v2, v3);
        else if (!strcmp(w[0], "shot") && n == 2 && a.nShots < 100)
        {
            a.shotTick[a.nShots] = a.k;
            snprintf(a.shotName[a.nShots++], 40, "%s", w[1]);
        }
        else
        {
            fprintf(stderr, "%s:%d: bad step\n", pzPlan, nLine);
            return 2;
        }
        char what[80];
        snprintf(what, sizeof(what), "pilot: line %d %s%s, %d events,", nLine, w[0],
            nResult ? (nResult == -1 ? " DEAD" : " STUCK") : "", a.out.nEv);
        PrintPlayer(what, a.k);
    }
    fclose(f);
    while (!nResult && a.k < a.out.ticks)
        PilotTick(&a, 0, 0, 0);
    printf("pilot: %d ticks, %d pad events, %d shots, %d level exits, %d restarts, %d episode ends\n", a.k, a.out.nEv,
        a.nShots, a.play.nExits, a.play.nRestarts, a.play.nEpisodeEnds);
    PrintCounters("pilot:");
    int s = 0;
    for (int i = 0; i < a.out.nEv; i++)
    {
        while (s < a.nShots && a.shotTick[s] < a.out.ev[i].tick)
            printf("at %d shot %s\n", a.shotTick[s], a.shotName[s]), s++;
        printf("at %d pad %d %d %d\n", a.out.ev[i].tick, a.out.ev[i].pad.buttons, a.out.ev[i].pad.x, a.out.ev[i].pad.y);
    }
    for (; s < a.nShots; s++)
        printf("at %d shot %s\n", a.shotTick[s], a.shotName[s]);
    return nResult ? 1 : 0;
}

/* ---- --exit: the level flow on the host, every level and exit of
 * BLOOD.INI and CRYPTIC.INI as the game's level tables (levels.c) read
 * them; --restart: game over and restart ---- */
static int nExitChecks, nExitFailed;
static const char *pzExitMode = "exit";

static bool ExitCheck(bool bPass, const char *pzWhat)
{
    nExitChecks++;
    if (!bPass)
        nExitFailed++;
    printf("%s: %s: %s\n", pzExitMode, pzWhat, bPass ? "PASS" : "FAIL");
    return bPass;
}

/* The map by its INI file name (any case), as the engine loads it. */
static void ExitLoad(const char *pzMap, int nPool, int nGrowth)
{
    char upper[16];
    int i;
    for (i = 0; pzMap[i] && i < 15; i++)
        upper[i] = (char)(pzMap[i] >= 'a' && pzMap[i] <= 'z' ? pzMap[i]-32 : pzMap[i]);
    upper[i] = 0;
    game_map_t map;
    host_load_map(upper, nPool, nGrowth, &map);
    game_map_start(&map);
    printf("%s: map %s started: INI %d episode %d level %d (%s) track %d, health %d weapon %d\n", pzExitMode, map.name, nINISelected,
        gGameOptions.nEpisode, gGameOptions.nLevel, levelGetTitle() ? levelGetTitle() : "-", host_music_track,
        gPlayer[0].pXSprite->health>>4, gPlayer[0].curWeapon);
}

/* nTicks ticks with nButtons (GAME_IN_*) held and weapon nWeapon requested
 * on the first, up to the first level stop; returns the ticks run. */
static int ExitTicks(int nTicks, uint32_t nButtons, int nWeapon, game_stop_t *pStop)
{
    memset(pStop, 0, sizeof(*pStop));
    for (int i = 0; i < nTicks; i++)
    {
        game_input_t gi;
        memset(&gi, 0, sizeof(gi));
        gi.buttons = nButtons;
        gi.weapon = (uint8_t)(i == 0 ? nWeapon : 0);
        game_tick(&gi, 1);
        game_stop_info(pStop);
        if (pStop->reason != GAME_STOP_NONE)
        {
            printf("%s: stop %d after tick %d: next episode %d level %d map %s\n", pzExitMode, pStop->reason, i+1,
                pStop->next_episode, pStop->next_level, pStop->next_map);
            return i+1;
        }
    }
    return nTicks;
}

static bool TextIs(const char *pzText, const char *pzExpect)
{
    return pzExpect ? pzText && !strcmp(pzText, pzExpect) : pzText == NULL;
}

/* The level's end through its event channel, as the exit switch sends it
 * (eventq.c evSend: kChannelLevelExitNormal / Secret -> levelEndLevel). */
static void ExitSend(int nChannel)
{
    evSend(gPlayer[0].nSprite, OBJ_SPRITE, nChannel, kCmdOn, gPlayer[0].nSprite);
}

/* One INI's level table as levels.c holds it after levelLoadDefaults
 * (gEpisodeCount, nLevels, levelGetInfoPtr: file, Track, EndingA, EndingB);
 * the title as the front end reads it (game_level_title of the front
 * episode nFront+e: BLOOD.INI's episodes, then CRYPTIC.INI's), which is
 * the Title key as levelGetTitle gives it. */
typedef struct { char file[16], title[32]; int track, endingA, endingB; } EXITLEVEL;
typedef struct { int nIni, nEpisodes, nLevels[kMaxEpisodes]; EXITLEVEL level[kMaxEpisodes][kMaxLevels]; bool bFront; } EXITINI;

static void ExitTable(int nIni, int nFront, EXITINI *t)
{
    nINISelected = nIni;
    levelLoadDefaults();
    memset(t, 0, sizeof(*t));
    t->nIni = nIni;
    t->nEpisodes = gEpisodeCount;
    t->bFront = true;
    for (int e = 0; e < t->nEpisodes; e++)
    {
        t->nLevels[e] = gEpisodeInfo[e].nLevels;
        t->bFront &= game_level_count(nFront+e) == t->nLevels[e];
        for (int l = 0; l < t->nLevels[e]; l++)
        {
            LEVELINFO *pInfo = levelGetInfoPtr(e, l);
            EXITLEVEL *L = &t->level[e][l];
            snprintf(L->file, sizeof(L->file), "%s", pInfo->Filename);
            const char *pzTitle = game_level_title(nFront+e, l), *pzMap = game_level_map(nFront+e, l);
            snprintf(L->title, sizeof(L->title), "%s", pzTitle ? pzTitle : "");
            t->bFront &= pzMap && !strcmp(pzMap, L->file);
            L->track = pInfo->SongId;
            L->endingA = pInfo->EndingA;
            L->endingB = pInfo->EndingB;
        }
    }
}

typedef struct { int reason, episode, level; const char *map; } EXITWANT;

/* The stop a level end of type nType gives, by levels.cpp's rules
 * (levelGetNextLevels, levelEndLevel) and the end screen's Finish
 * (endgame.cpp: levelSetupOptions(nEpisode, gNextLevel)): the Ending key
 * less one (a missing key is -1 and stays -1; 0 gives -1); -1 ends the
 * episode (credits, then the title: EPISODE_END), except a secret exit in
 * the INI's last episode: it only sets kGameFlagContinuing, and the next
 * level is gNextLevel as the last level end left it (nNextLevel). */
static EXITWANT ExitWant(const EXITINI *t, int e, int l, int nType, int nNextLevel)
{
    const EXITLEVEL *L = &t->level[e][l];
    int nEnding = nType == kLevelExitSecret ? L->endingB : L->endingA;
    if (nEnding >= 0)
        nEnding--;
    EXITWANT w;
    w.episode = e;
    w.map = NULL;
    if (nEnding >= 0)
    {
        w.reason = nType == kLevelExitSecret ? GAME_STOP_EXIT_SECRET : GAME_STOP_EXIT_NORMAL;
        w.level = nEnding;
    }
    else if (nType == kLevelExitNormal || e+1 < t->nEpisodes)
    {
        w.reason = GAME_STOP_EPISODE_END;
        w.episode = 0;
        w.level = 0;
    }
    else
    {
        w.reason = GAME_STOP_EXIT_SECRET;
        w.level = nNextLevel;
    }
    if (w.reason != GAME_STOP_EPISODE_END && w.level >= 0 && w.level < t->nLevels[e])
        w.map = t->level[e][w.level].file;
    return w;
}

static bool ExitStopIs(const game_stop_t *s, const EXITWANT *w)
{
    if (s->reason != w->reason || s->next_episode != w->episode || s->next_level != w->level)
        return false;
    return w->reason == GAME_STOP_EPISODE_END ? !s->next_map[0] : w->map && !strcmp(s->next_map, w->map);
}

/* The map started as episode e level l of table t: the INI, the level's
 * file, title and Track (a level without one stops the music: track 0),
 * the level-end flags cleared. */
static bool ExitStarted(const EXITINI *t, int e, int l)
{
    const EXITLEVEL *L = &t->level[e][l];
    return nINISelected == t->nIni && gGameOptions.nEpisode == e && gGameOptions.nLevel == l
        && !strcmp(gGameOptions.zLevelName, L->file) && TextIs(levelGetTitle(), L->title)
        && gGameOptions.nTrackNumber == L->track && host_music_track == (L->track > 0 ? L->track : 0)
        && !(gGameOptions.uGameFlags&(kGameFlagContinuing|kGameFlagEnding));
}

/* The map's objects whose txID is the normal (n[0]) or secret (n[1]) exit
 * channel: what can end the level in play. */
static void ExitSenders(int n[2])
{
    n[0] = n[1] = 0;
    for (int i = 0; i < kMaxSprites; i++)
        if (sprite[i].statnum < kMaxStatus && sprite[i].extra > 0)
        {
            int tx = xsprite[sprite[i].extra].txID;
            n[0] += tx == kChannelLevelExitNormal;
            n[1] += tx == kChannelLevelExitSecret;
        }
    for (int i = 0; i < numwalls; i++)
        if (wall[i].extra > 0)
        {
            int tx = xwall[wall[i].extra].txID;
            n[0] += tx == kChannelLevelExitNormal;
            n[1] += tx == kChannelLevelExitSecret;
        }
    for (int i = 0; i < numsectors; i++)
        if (sector[i].extra > 0)
        {
            int tx = xsector[sector[i].extra].txID;
            n[0] += tx == kChannelLevelExitNormal;
            n[1] += tx == kChannelLevelExitSecret;
        }
}

/* The player's statistics. A level end carries (blood.cpp StartLevel with
 * kGameFlagContinuing) the health and the weapon in hand with its state;
 * the weapons, ammunition and armour stay in the player record; the keys
 * do not (playerStart). A new start has what playerInit gives. */
typedef struct
{
    int health, curWeapon, weaponQav, weaponState, ammo[12], armor[3];
    bool hasWeapon[kWeaponMax], hasKey[8];
} CARRY;

static void CarryGet(CARRY *c)
{
    PLAYER *p = &gPlayer[0];
    memset(c, 0, sizeof(*c));
    c->health = p->pXSprite->health;
    c->curWeapon = p->curWeapon;
    c->weaponQav = p->weaponQav;
    c->weaponState = p->weaponState;
    memcpy(c->ammo, p->ammoCount, sizeof(c->ammo));
    memcpy(c->armor, p->armor, sizeof(c->armor));
    memcpy(c->hasWeapon, p->hasWeapon, sizeof(c->hasWeapon));
    memcpy(c->hasKey, p->hasKey, sizeof(c->hasKey));
}

static bool CarryEqual(const CARRY *a, const CARRY *b)
{
    return a->health == b->health && a->curWeapon == b->curWeapon && a->weaponQav == b->weaponQav
        && a->weaponState == b->weaponState && !memcmp(a->ammo, b->ammo, sizeof(a->ammo))
        && !memcmp(a->armor, b->armor, sizeof(a->armor)) && !memcmp(a->hasWeapon, b->hasWeapon, sizeof(a->hasWeapon));
}

static bool CarryFresh(const CARRY *a, const CARRY *fresh)
{
    return CarryEqual(a, fresh) && !memcmp(a->hasKey, fresh->hasKey, sizeof(a->hasKey));
}

/* Statistics to carry (harness steps, like the oracle's cheats): every
 * weapon, full ammunition, armour 50/60/70, 77 health; then the sawed-off
 * requested and 45 ticks played (its raise under way or done). */
static void ExitGive(void)
{
    PLAYER *p = &gPlayer[0];
    for (int i = 0; i < kWeaponMax; i++)
        p->hasWeapon[i] = 1;
    for (int i = 0; i < 12; i++)
        p->ammoCount[i] = gAmmoInfo[i].max;
    p->armor[0] = 50<<4;
    p->armor[1] = 60<<4;
    p->armor[2] = 70<<4;
    p->pXSprite->health = 77<<4;
}

int RunExitCheck(const char *pzData, int nPool, int nGrowth)
{
    host_open(pzData);
    game_init();
    static EXITINI ini[kIniCount];
    static const char *const zIni[kIniCount] = { "BLOOD.INI", "CRYPTIC.INI" };
    char what[256];
    uint32_t nBytes;
    if (!ExitCheck(eng_res(ENG_RES_INI, kIniCryptic, &nBytes) != NULL, "CRYPTIC.INI is in the data (eng_res ENG_RES_INI 1)"))
        return 1;
    /* The tables as levelLoadDefaults reads them; then BLOOD.INI selected
     * again as at boot: the first CRYPTIC.INI map switches the INI by its
     * name (levelSelectMap). */
    ExitTable(kIniBlood, 0, &ini[kIniBlood]);
    ExitTable(kIniCryptic, ini[kIniBlood].nEpisodes, &ini[kIniCryptic]);
    nINISelected = kIniBlood;
    levelLoadDefaults();
    snprintf(what, sizeof(what), "the front end's level table (game_episode_count %d, game_level_map, game_level_count) is"
        " BLOOD.INI's %d episodes, then CRYPTIC.INI's %d", (int)game_episode_count(), ini[kIniBlood].nEpisodes,
        ini[kIniCryptic].nEpisodes);
    ExitCheck(ini[kIniBlood].bFront && ini[kIniCryptic].bFront
        && game_episode_count() == ini[kIniBlood].nEpisodes+ini[kIniCryptic].nEpisodes, what);
    ExitLoad("E1M1", nPool, nGrowth);
    ExitCheck(TextIs(levelGetTitle(), "Cradle to Grave") && TextIs(levelGetMessage(1), "Hit the switch to end the level.")
        && TextIs(levelGetMessage(10), "It is sealed shut.") && TextIs(levelGetMessage(0), NULL) && TextIs(levelGetMessage(3), NULL),
        "E1M1 title, Message2 and Message11; Message1 empty and Message4 commented out give NULL");
    int nLevels[kIniCount] = { 0, 0 }, nUnreached = 0;
    bool bNegativeDone = false, bNegativeCaught = false;
    for (int k = 0; k < kIniCount; k++)
    {
        const EXITINI *t = &ini[k];
        for (int e = 0; e < t->nEpisodes; e++)
            for (int l = 0; l < t->nLevels[e]; l++)
            {
                const EXITLEVEL *L = &t->level[e][l];
                CARRY fresh;
                int nSenders[2];
                nLevels[k]++;
                for (int nType = kLevelExitNormal; nType <= kLevelExitSecret; nType++)
                {
                    const char *pzType = nType == kLevelExitSecret ? "secret" : "normal";
                    ExitLoad(L->file, nPool, nGrowth);
                    if (nType == kLevelExitNormal)
                    {
                        ExitSenders(nSenders);
                        CarryGet(&fresh);
                        snprintf(what, sizeof(what), "%s %s starts as episode %d level %d: \"%s\", CD track %d (objects sending the"
                            " normal/secret exit: %d/%d)", zIni[k], L->file, e+1, l+1, L->title, L->track > 0 ? L->track : 0,
                            nSenders[0], nSenders[1]);
                        ExitCheck(ExitStarted(t, e, l), what);
                    }
                    EXITWANT w = ExitWant(t, e, l, nType, gNextLevel);
                    int nEnding = nType == kLevelExitSecret ? L->endingB : L->endingA;
                    if (w.reason == GAME_STOP_EXIT_SECRET && !w.map)
                    {
                        /* No EndingB in the INI's last episode: the end
                         * screen's Finish goes on to gNextLevel, here not a
                         * level of the episode: its file name is empty, the
                         * reference's map load fails and it quits
                         * (StartLevel: gQuitGame). */
                        printf("exit: %s %s secret exit: no EndingB in the last episode, gNextLevel %d is not one of its %d levels:"
                            " the reference loads an empty map name and quits; %d objects send the secret exit: not checked\n",
                            zIni[k], L->file, w.level, t->nLevels[e], nSenders[1]);
                        nUnreached++;
                        continue;
                    }
                    game_stop_t stop;
                    ExitGive();
                    ExitTicks(45, 0, kWeaponShotgun, &stop);
                    ExitSend(nType == kLevelExitSecret ? kChannelLevelExitSecret : kChannelLevelExitNormal);
                    ExitTicks(1, 0, 0, &stop);
                    CARRY c;
                    CarryGet(&c);
                    if (w.reason == GAME_STOP_EPISODE_END)
                        snprintf(what, sizeof(what), "%s %s %s exit (Ending%c %d): EPISODE_END%s", zIni[k], L->file, pzType,
                            nType == kLevelExitSecret ? 'B' : 'A', nEnding,
                            nType == kLevelExitSecret ? " (not the last episode)" : "");
                    else
                        snprintf(what, sizeof(what), "%s %s %s exit (Ending%c %d%s): %s to %s (episode %d level %d)", zIni[k], L->file,
                            pzType, nType == kLevelExitSecret ? 'B' : 'A', nEnding,
                            nEnding > 0 ? "" : ", the last episode: gNextLevel", w.reason == GAME_STOP_EXIT_SECRET ?
                            "EXIT_SECRET" : "EXIT_NORMAL", w.map, e+1, w.level+1);
                    bool bStop = ExitCheck(ExitStopIs(&stop, &w), what);
                    if (!bNegativeDone && w.reason == GAME_STOP_EXIT_NORMAL && w.level+1 < t->nLevels[e])
                    {
                        /* The negative control: the same stop against a
                         * wrong next level must not pass; it is not counted. */
                        EXITWANT wrong = w;
                        wrong.level++;
                        wrong.map = t->level[e][wrong.level].file;
                        bNegativeCaught = !ExitStopIs(&stop, &wrong);
                        bNegativeDone = true;
                        printf("exit: negative control: %s %s normal exit expected to %s (episode %d level %d, wrong): %s\n",
                            zIni[k], L->file, wrong.map, e+1, wrong.level+1, bNegativeCaught ? "FAIL" : "PASS");
                    }
                    if (!bStop)
                    {
                        /* nothing to follow: start the next level as a new game */
                        game_new(0, gSkill);
                        continue;
                    }
                    CARRY next;
                    if (w.reason == GAME_STOP_EPISODE_END)
                    {
                        ExitLoad(L->file, nPool, nGrowth);
                        CarryGet(&next);
                        snprintf(what, sizeof(what), "after the episode end %s starts a new game: health %d, weapons, ammunition,"
                            " armour and keys as at its first start", L->file, next.health>>4);
                        ExitCheck(ExitStarted(t, e, l) && CarryFresh(&next, &fresh), what);
                        continue;
                    }
                    ExitLoad(w.map, nPool, nGrowth);
                    CarryGet(&next);
                    snprintf(what, sizeof(what), "%s starts as episode %d level %d: \"%s\", CD track %d, the player carried:"
                        " health %d, weapon %d (qav %d, state %d), weapons, ammunition, armour", w.map, e+1, w.level+1,
                        t->level[e][w.level].title, t->level[e][w.level].track > 0 ? t->level[e][w.level].track : 0,
                        next.health>>4, next.curWeapon, next.weaponQav, next.weaponState);
                    ExitCheck(ExitStarted(t, e, w.level) && CarryEqual(&next, &c) && next.hasWeapon[kWeaponTNT], what);
                }
            }
    }
    ExitLoad("E2M5", nPool, nGrowth);
    ExitCheck(nINISelected == kIniBlood && gGameOptions.nEpisode == 1 && gGameOptions.nLevel == 4 && host_music_track == 6,
        "after CRYPTIC.INI, E2M5 brings BLOOD.INI back by its name: episode 2 level 5, track 6");
    printf("exit: %d of %d checks PASS: %d levels of BLOOD.INI, %d of CRYPTIC.INI, both exits of each; %d secret exits"
        " not reachable, not checked; negative control (a wrong next level, not counted): %s\n", nExitChecks-nExitFailed,
        nExitChecks, nLevels[kIniBlood], nLevels[kIniCryptic], nUnreached,
        bNegativeDone && bNegativeCaught ? "PASS, reported FAIL" : "FAIL, not caught");
    return !nExitFailed && bNegativeDone && bNegativeCaught ? 0 : 1;
}

/* --restart: in single player a dead player's use restarts the level
 * (player.cpp: keyFlags.restart once the death sequence is over; the next
 * ProcessFrame calls levelRestart: GAME_STOP_RESTART), and so does the
 * restart key (GAME_IN_RESTART, keyFlags.restart: ProcessFrame acts on it
 * in every game type). The restarted map is a new start: the player as at
 * the level's first start, also after a level end carried him there. */
int RunRestartCheck(const char *pzData, int nPool, int nGrowth)
{
    pzExitMode = "restart";
    host_open(pzData);
    game_init();
    PLAYER *p = &gPlayer[0];
    game_stop_t stop;
    CARRY fresh, c;
    char what[256];
    ExitLoad("E1M2", nPool, nGrowth);
    CarryGet(&fresh);
    ExitLoad("E1M1", nPool, nGrowth);
    ExitGive();
    ExitTicks(45, 0, kWeaponShotgun, &stop);
    ExitSend(kChannelLevelExitNormal);
    ExitTicks(1, 0, 0, &stop);
    ExitCheck(stop.reason == GAME_STOP_EXIT_NORMAL && !strcmp(stop.next_map, "e1m2"), "E1M1 level end with the gifts: EXIT_NORMAL to e1m2");
    ExitLoad("E1M2", nPool, nGrowth);
    CarryGet(&c);
    snprintf(what, sizeof(what), "E1M2 starts with the player carried: health %d, weapon %d (its first start: health %d, weapon %d)",
        c.health>>4, c.curWeapon, fresh.health>>4, fresh.curWeapon);
    ExitCheck(gGameOptions.nLevel == 1 && c.hasWeapon[kWeaponTNT] && !CarryEqual(&c, &fresh), what);

    /* Death: damage beyond the health, from the player's own sprite. */
    actDamageSprite(p->nSprite, p->pSprite, kDamageExplode, 4000<<4);
    int nDead = ExitTicks(150, 0, 0, &stop);
    snprintf(what, sizeof(what), "the player dies (health %d) and lies dead %d ticks without use: no stop", p->pXSprite->health, nDead);
    ExitCheck(p->pXSprite->health == 0 && stop.reason == GAME_STOP_NONE && nDead == 150, what);
    int nLevelTime = gLevelTime;
    int nUse = ExitTicks(1, GAME_IN_USE, 0, &stop);
    int nAfter = stop.reason == GAME_STOP_NONE ? ExitTicks(30, 0, 0, &stop) : 0;
    snprintf(what, sizeof(what), "use (one tick) after the death: GAME_STOP_RESTART %d tick(s) after the use, on E1M2 (episode 1 level 2)",
        nUse+nAfter-1);
    ExitCheck(stop.reason == GAME_STOP_RESTART && stop.next_episode == 0 && stop.next_level == 1 && nUse+nAfter <= 2
        && gLevelTime == nLevelTime+nUse+nAfter-1, what);
    ExitLoad("E1M2", nPool, nGrowth);
    CarryGet(&c);
    snprintf(what, sizeof(what), "E1M2 restarted fresh: health %d, weapon %d, weapons, ammunition, armour and keys as at its first start",
        c.health>>4, c.curWeapon);
    ExitCheck(gGameOptions.nEpisode == 0 && gGameOptions.nLevel == 1 && !strcmp(gGameOptions.zLevelName, "e1m2")
        && c.health == 100<<4 && !c.hasWeapon[kWeaponShotgun] && CarryFresh(&c, &fresh), what);

    /* The restart key, alive, with the gifts. */
    ExitGive();
    ExitTicks(45, 0, kWeaponShotgun, &stop);
    nLevelTime = gLevelTime;
    int nKey = ExitTicks(1, GAME_IN_RESTART, 0, &stop);
    snprintf(what, sizeof(what), "the restart key (GAME_IN_RESTART) with the player alive: GAME_STOP_RESTART on that tick, which runs"
        " no simulation (gLevelTime %d -> %d)", nLevelTime, gLevelTime);
    ExitCheck(stop.reason == GAME_STOP_RESTART && nKey == 1 && gLevelTime == nLevelTime && p->pXSprite->health > 0, what);
    ExitLoad("E1M2", nPool, nGrowth);
    CarryGet(&c);
    snprintf(what, sizeof(what), "E1M2 restarted by the key fresh: health %d, weapon %d, as at its first start", c.health>>4, c.curWeapon);
    ExitCheck(gGameOptions.nLevel == 1 && CarryFresh(&c, &fresh), what);
    ExitTicks(300, 0, 0, &stop);
    ExitCheck(stop.reason == GAME_STOP_NONE && p->pXSprite->health > 0, "the restarted E1M2 runs 300 ticks");
    printf("restart: %d of %d checks PASS\n", nExitChecks-nExitFailed, nExitChecks);
    return nExitFailed ? 1 : 0;
}
