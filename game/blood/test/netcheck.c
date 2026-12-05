/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Host checks of the game's online interface (net.c, game.h's online
 * section; NET.md section 9), run inside blood-trace's --camp, --long and
 * --mp-session runs:
 *   --net-records  after every tick: every player's move and HUD record, the
 *                  global record, every present sprite's and every sector's
 *                  extra: get, set, get gives the same bytes and leaves the
 *                  state hash (set on the server's own values changes
 *                  nothing); words changed per tick; a negative control
 *                  (one byte changed before the set must show)
 *   --net-thin     every 250th tick, in a child process: the full game's
 *                  game_view, game_view_sprites and game_draw_2d for each
 *                  player, then a thin client built from the map alone
 *                  (the client's reset, game_set_mode,
 *                  game_net_thin_map_start), the server's
 *                  world tables as a join gives them, its extras and that
 *                  player's records (game_net_set_*), game_net_client_tick:
 *                  the same three outputs
 *   --net-slots    (a match) at tick 1000, in a child process: slots emptied
 *                  and filled mid-match (game_net_player_slot), a slot past
 *                  the match's players, play on with the rest
 *   --net-reset    right after game_init: a thin map start after the
 *                  client's reset, then the reset back to local mode
 *                  (game_set_mode(GAME_RUN_LOCAL)); the run that follows
 *                  plays from that state */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "actor.h"
#include "db.h"
#include "gameutil.h"
#include "globals.h"
#include "player.h"
#include "view.h"
#include "warp.h"
#include "weapon.h"
#include "netcheck.h"

extern unsigned int randSeed; /* globals.c: the view generator */

enum { kMove = 120, kHud = 164, kGlobal = 224 };

/* The engine's own part of the game state row on a client (NetEngine's
 * client state): taken at the row's front after the reset, before the
 * game's thin tables. */
enum { kEngineNetBytes = 48*1024 };

/* The client's map load where the mode changes (game.h, net-qw.md 9.5),
 * with the map already bound: the row reset (to a pattern), the engine's
 * part, the mode. */
static uint8_t *ClientReset(int nMode)
{
    uint8_t *pEngine = NULL;
    host_game_state_reset();
    if (nMode == GAME_RUN_THIN)
    {
        pEngine = eng_game_state_alloc(kEngineNetBytes);
        memset(pEngine, 0x5a, kEngineNetBytes);
    }
    game_set_mode(nMode);
    return pEngine;
}

/* ---- --net-records ---- */
static long nRecordChecks, nRecordFails, nRecordTicks, nStateFails;
static long nMoveChanged, nHudChanged, nGlobalChanged, nRecordSamples;
static int nMoveMax, nHudMax, nGlobalMax;
static uint8_t prevMove[GAME_NET_PLAYERS_MAX][kMove], prevHud[GAME_NET_PLAYERS_MAX][kHud], prevGlobal[kGlobal];
static int bPrev, nControl = -1;

static int Changed(const uint8_t *a, const uint8_t *b, int n)
{
    int c = 0;
    for (int i = 0; i < n; i += 4)
        c += memcmp(a+i, b+i, 4) != 0;
    return c;
}

/* get, set, get; 1 when equal. bControl: a byte changed before the set. */
static int RoundTrip(uint32_t (*get)(int32_t, uint8_t *), void (*set)(int32_t, const uint8_t *), int32_t n,
    int nBytes, uint8_t *pFirst, int bControl)
{
    uint8_t a[256], b[256];
    get(n, a);
    memcpy(pFirst, a, nBytes);
    if (bControl)
        a[nBytes/2] ^= 0x10;
    set(n, a);
    get(n, b);
    if (bControl)
    {
        a[nBytes/2] ^= 0x10;
        set(n, a);
    }
    return !memcmp(pFirst, b, nBytes);
}

static uint32_t GlobalGet(int32_t n, uint8_t *out) { (void)n; return game_net_global_record(out); }
static void GlobalSet(int32_t n, const uint8_t *in) { (void)n; game_net_set_global_record(in); }
static uint32_t SpriteGet(int32_t n, uint8_t *out) { game_net_sprite_extra(n, out); return 4; }
static uint32_t SectorGet(int32_t n, uint8_t *out) { game_net_sector_extra(n, out); return 12; }

void NetRecordsTick(void)
{
    uint64_t h0 = game_state_hash();
    uint8_t first[256];
    nRecordTicks++;
    for (int p = connecthead; p >= 0; p = connectpoint2[p])
    {
        uint8_t mv[kMove], hud[kHud];
        nRecordChecks += 2;
        nRecordFails += !RoundTrip(game_net_move_record, game_net_set_move_record, p, kMove, mv, 0);
        nRecordFails += !RoundTrip(game_net_hud_record, game_net_set_hud_record, p, kHud, hud, 0);
        if (bPrev)
        {
            int m = Changed(mv, prevMove[p], kMove), h = Changed(hud, prevHud[p], kHud);
            nMoveChanged += m;
            nHudChanged += h;
            nMoveMax = max(nMoveMax, m);
            nHudMax = max(nHudMax, h);
            nRecordSamples++;
        }
        memcpy(prevMove[p], mv, kMove);
        memcpy(prevHud[p], hud, kHud);
    }
    nRecordChecks++;
    nRecordFails += !RoundTrip(GlobalGet, GlobalSet, 0, kGlobal, first, 0);
    if (bPrev)
    {
        int g = Changed(first, prevGlobal, kGlobal);
        nGlobalChanged += g;
        nGlobalMax = max(nGlobalMax, g);
    }
    memcpy(prevGlobal, first, kGlobal);
    bPrev = 1;
    for (int i = 0; i < kMaxSprites; i++)
    {
        if (sprite[i].statnum >= kMaxStatus)
            continue;
        nRecordChecks++;
        nRecordFails += !RoundTrip(SpriteGet, game_net_set_sprite_extra, i, 4, first, 0);
    }
    for (int i = 0; i < numsectors; i++)
    {
        nRecordChecks++;
        nRecordFails += !RoundTrip(SectorGet, game_net_set_sector_extra, i, 12, first, 0);
    }
    if (game_state_hash() != h0)
        nStateFails++;
    /* negative control, once: a changed byte must come back changed */
    if (nControl < 0 && connecthead >= 0)
        nControl = !RoundTrip(game_net_move_record, game_net_set_move_record, connecthead, kMove, first, 1);
}

int NetRecordsReport(const char *pzName)
{
    int bPass = nRecordFails == 0 && nStateFails == 0 && nControl == 1;
    printf("%s: net records: %ld round trips on %ld ticks, %ld differ, state hash changed by a set on %ld ticks; "
        "negative control (a changed byte): %s: %s\n", pzName, nRecordChecks, nRecordTicks, nRecordFails, nStateFails,
        nControl == 1 ? "caught" : "NOT caught", bPass ? "PASS" : "FAIL");
    if (nRecordSamples)
        printf("%s: net records: words changed per tick: move mean %.2f max %d, HUD mean %.2f max %d, global mean %.2f max %d\n",
            pzName, (double)nMoveChanged/nRecordSamples, nMoveMax, (double)nHudChanged/nRecordSamples, nHudMax,
            (double)nGlobalChanged/(nRecordTicks > 1 ? nRecordTicks-1 : 1), nGlobalMax);
    return bPass;
}

/* ---- --net-thin ---- */
typedef struct { int32_t layer, sx, sy, zoom, angle, picnum, shade, pal, stat; } CALL2D;
enum { kMaxCalls = 1024 };
static CALL2D calls[2][kMaxCalls];
static int nCalls[2], nCallSide;

static void Hook2D(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle, int32_t picnum, int32_t shade,
    int32_t pal, int32_t stat)
{
    if (nCalls[nCallSide] < kMaxCalls)
        calls[nCallSide][nCalls[nCallSide]++] = (CALL2D){ layer, sx, sy, zoom, angle, picnum, shade, pal, stat };
}

typedef struct {
    game_view_t view;
    spritetype *tsprite;
    int nTSprites;
} OUTPUTS;

/* game_view, game_view_sprites on every present sprite (the renderer's
 * copies: owner = slot), game_draw_2d; the view generator seeded alike. */
static void Outputs(int nPlayer, int nSide, OUTPUTS *o)
{
    randSeed = 0x2468ace1u;
    game_view(nPlayer, GAME_LAYOUT_FULL, &o->view);
    int n = 0;
    for (int i = 0; i < kMaxSprites; i++)
    {
        if (sprite[i].statnum >= kMaxStatus || sprite[i].sectnum < 0)
            continue;
        o->tsprite[n] = sprite[i];
        o->tsprite[n].owner = (int16_t)i;
        n++;
    }
    randSeed = 0x13579bdfu;
    o->nTSprites = game_view_sprites(o->tsprite, n, kMaxSprites+1024, &o->view);
    nCallSide = nSide;
    nCalls[nSide] = 0;
    host_2d_hook = Hook2D;
    randSeed = 0x0badf00du;
    game_draw_2d(&o->view);
    host_2d_hook = NULL;
}

static long nThinSamples, nThinEqual, nThinSkipped;
static uint32_t nThinRow;

/* The server's world tables (clean: no view ran since the tick) and one
 * player's bytes, as a join gives them to that player's client. */
typedef struct {
    int nSectors, nWalls, nPool;
    sectortype *pSectors;
    walltype *pWalls;
    spritetype *pSprites;
    int16_t *pLists;
    int32_t nNumsprites;
    uint8_t mv[kMove], hud[kHud], glob[kGlobal];
    uint8_t *pSpriteExtra, *pSectorExtra;
} SERVER;

static void ServerTake(SERVER *s, int nPlayer)
{
    s->nSectors = numsectors, s->nWalls = numwalls, s->nPool = build_spritepool;
    s->pSectors = malloc(sizeof(sectortype)*s->nSectors);
    s->pWalls = malloc(sizeof(walltype)*s->nWalls);
    s->pSprites = malloc(sizeof(spritetype)*s->nPool);
    s->pLists = malloc(sizeof(int16_t)*((s->nSectors+1)+(MAXSTATUS+1)+4*s->nPool));
    memcpy(s->pSectors, sector, sizeof(sectortype)*s->nSectors);
    memcpy(s->pWalls, wall, sizeof(walltype)*s->nWalls);
    memcpy(s->pSprites, sprite, sizeof(spritetype)*s->nPool);
    int16_t *l = s->pLists;
    memcpy(l, headspritesect, sizeof(int16_t)*(s->nSectors+1)); l += s->nSectors+1;
    memcpy(l, headspritestat, sizeof(int16_t)*(MAXSTATUS+1)); l += MAXSTATUS+1;
    memcpy(l, prevspritesect, sizeof(int16_t)*s->nPool); l += s->nPool;
    memcpy(l, nextspritesect, sizeof(int16_t)*s->nPool); l += s->nPool;
    memcpy(l, prevspritestat, sizeof(int16_t)*s->nPool); l += s->nPool;
    memcpy(l, nextspritestat, sizeof(int16_t)*s->nPool);
    s->nNumsprites = Numsprites;
    s->pSpriteExtra = calloc(s->nPool, 4);
    s->pSectorExtra = calloc(s->nSectors, 12);
    game_net_move_record(nPlayer, s->mv);
    game_net_hud_record(nPlayer, s->hud);
    game_net_global_record(s->glob);
    for (int i = 0; i < s->nPool; i++)
        if (sprite[i].statnum < kMaxStatus)
            game_net_sprite_extra(i, s->pSpriteExtra+4*i);
    for (int i = 0; i < s->nSectors; i++)
        game_net_sector_extra(i, s->pSectorExtra+12*i);
}

/* A thin client of nPlayer from the map alone, then the join's tables,
 * extras and records, then the client tick. 0 built, 1 the map's tables
 * differ in size from the server's (printed). */
static int ThinBuild(const SERVER *s, int nPlayer, int nTick, const char *pzMap, int nPool, int nGrowth,
    const game_match_t *pMatch)
{
    game_map_t map;
    host_load_map(pzMap, nPool, nGrowth, &map);
    ClientReset(GAME_RUN_THIN);
    game_net_thin_map_start(&map, pMatch, nPlayer);
    nThinRow = host_game_state_used()-kEngineNetBytes;
    if (numsectors != s->nSectors || numwalls != s->nWalls || build_spritepool != s->nPool)
    {
        printf("thin: the map's tables differ in size from the server's\n");
        return 1;
    }
    memcpy(sector, s->pSectors, sizeof(sectortype)*s->nSectors);
    memcpy(wall, s->pWalls, sizeof(walltype)*s->nWalls);
    memcpy(sprite, s->pSprites, sizeof(spritetype)*s->nPool);
    const int16_t *l = s->pLists;
    memcpy(headspritesect, l, sizeof(int16_t)*(s->nSectors+1)); l += s->nSectors+1;
    memcpy(headspritestat, l, sizeof(int16_t)*(MAXSTATUS+1)); l += MAXSTATUS+1;
    memcpy(prevspritesect, l, sizeof(int16_t)*s->nPool); l += s->nPool;
    memcpy(nextspritesect, l, sizeof(int16_t)*s->nPool); l += s->nPool;
    memcpy(prevspritestat, l, sizeof(int16_t)*s->nPool); l += s->nPool;
    memcpy(nextspritestat, l, sizeof(int16_t)*s->nPool);
    Numsprites = s->nNumsprites;
    build_walls_moved();
    build_sprites_restored();
    for (int i = 0; i < s->nPool; i++)
        if (sprite[i].statnum < kMaxStatus)
            game_net_set_sprite_extra(i, s->pSpriteExtra+4*i);
    for (int i = 0; i < s->nSectors; i++)
        game_net_set_sector_extra(i, s->pSectorExtra+12*i);
    game_net_set_move_record(nPlayer, s->mv);
    game_net_set_hud_record(nPlayer, s->hud);
    game_net_set_global_record(s->glob);
    game_net_client_tick((uint32_t)nTick);
    return 0;
}

/* In a child: the full game's outputs for nPlayer, then a thin client's.
 * Exit 0 equal, 1 different (printed), 2 skipped (view state with history:
 * the delirium roll or the choking hand). */
static int ThinChild(int nPlayer, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    PLAYER *pView = &gPlayer[nPlayer];
    if (powerupCheck(pView, kPwUpDeliriumShroom) || gScreenTilt || deliriumTurn || deliriumPitch || pView->hand)
        return 2;
    SERVER srv;
    ServerTake(&srv, nPlayer);
    int nSectors = srv.nSectors, nWalls = srv.nWalls;
    const sectortype *pSectors = srv.pSectors;
    const walltype *pWalls = srv.pWalls;

    OUTPUTS full, thin;
    full.tsprite = malloc(sizeof(spritetype)*(kMaxSprites+1024));
    thin.tsprite = malloc(sizeof(spritetype)*(kMaxSprites+1024));
    Outputs(nPlayer, 0, &full);
    game_net_unview();
    /* N1 (NET.md): game_view again outside a drawn frame, then unview: the
     * tables are the server's again; the camera is the same unless the view
     * shakes (flicker or quake: the shake draws from the view generator) */
    int nN1 = 0;
    if (memcmp(sector, pSectors, sizeof(sectortype)*nSectors) || memcmp(wall, pWalls, sizeof(walltype)*nWalls))
        nN1 |= 1;
    game_view_t v2;
    game_view(nPlayer, GAME_LAYOUT_FULL, &v2);
    game_net_unview();
    if (memcmp(sector, pSectors, sizeof(sectortype)*nSectors) || memcmp(wall, pWalls, sizeof(walltype)*nWalls))
        nN1 |= 1;
    if (memcmp(&v2, &full.view, sizeof(game_view_t)))
        nN1 |= pView->flickerEffect || pView->quakeEffect ? 2 : 4;

    if (ThinBuild(&srv, nPlayer, nTick, pzMap, nPool, nGrowth, pMatch))
        return 1;
    Outputs(nPlayer, 1, &thin);

    int bView = !memcmp(&full.view, &thin.view, sizeof(game_view_t));
    int bSprites = full.nTSprites == thin.nTSprites
        && !memcmp(full.tsprite, thin.tsprite, sizeof(spritetype)*full.nTSprites);
    int bCalls = nCalls[0] == nCalls[1] && !memcmp(calls[0], calls[1], sizeof(CALL2D)*nCalls[0]);
    if (bView && bSprites && bCalls)
    {
        printf("thin: tick %d player %d: equal (view, %d sprites, %d 2D calls; state row %u B, map row %u B)\n", nTick,
            nPlayer, thin.nTSprites, nCalls[1], (unsigned)nThinRow, (unsigned)host_map_used());
        return nN1 << 2;
    }
    printf("thin: tick %d player %d: view %s, sprites %s (%d/%d), 2D %s (%d/%d calls)\n", nTick, nPlayer,
        bView ? "equal" : "DIFFERS", bSprites ? "equal" : "DIFFER", full.nTSprites, thin.nTSprites,
        bCalls ? "equal" : "DIFFER", nCalls[0], nCalls[1]);
    if (!bView)
    {
        const int32_t *a = (const int32_t *)&full.view, *b = (const int32_t *)&thin.view;
        for (int i = 0; i < (int)(sizeof(game_view_t)/4); i++)
            if (a[i] != b[i])
                printf("thin:   view word %d: full %d thin %d\n", i, a[i], b[i]);
    }
    if (!bSprites)
    {
        for (int i = 0; i < full.nTSprites && i < thin.nTSprites; i++)
            if (memcmp(&full.tsprite[i], &thin.tsprite[i], sizeof(spritetype)))
            {
                const spritetype *a = &full.tsprite[i], *b = &thin.tsprite[i];
                printf("thin:   tsprite %d (owner %d/%d, type %d): picnum %d/%d shade %d/%d pal %d/%d cstat %d/%d xr %d/%d z %d/%d\n",
                    i, a->owner, b->owner, a->type, a->picnum, b->picnum, a->shade, b->shade, a->pal, b->pal, a->cstat, b->cstat,
                    a->xrepeat, b->xrepeat, a->z, b->z);
                break;
            }
    }
    if (!bCalls)
    {
        for (int i = 0; i < nCalls[0] && i < nCalls[1]; i++)
            if (memcmp(&calls[0][i], &calls[1][i], sizeof(CALL2D)))
            {
                printf("thin:   2D call %d: picnum %d/%d x %d/%d y %d/%d shade %d/%d pal %d/%d\n", i, calls[0][i].picnum,
                    calls[1][i].picnum, calls[0][i].sx, calls[1][i].sx, calls[0][i].sy, calls[1][i].sy, calls[0][i].shade,
                    calls[1][i].shade, calls[0][i].pal, calls[1][i].pal);
                break;
            }
    }
    return 1 | nN1 << 2;
}

/* N1 tallies: samples, tables not restored, second view different with
 * shake, without */
static long nN1Samples, nN1Tables, nN1Shake, nN1Other;

void NetThinSample(int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    for (int p = connecthead; p >= 0; p = connectpoint2[p])
    {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            int nCode = ThinChild(p, nTick, pzMap, nPool, nGrowth, pMatch);
            fflush(stdout);
            _exit(nCode);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        int nCode = WIFEXITED(status) ? WEXITSTATUS(status) : 3;
        if (nCode == 3)
            printf("thin: tick %d player %d: the child crashed (signal %d)\n", nTick, p,
                WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        if (nCode != 3 && (nCode & 3) != 2)
        {
            nN1Samples++;
            nN1Tables += (nCode >> 2) & 1;
            nN1Shake += ((nCode >> 3) & 1);
            nN1Other += ((nCode >> 4) & 1);
            nCode &= 3;
        }
        if (nCode == 2)
            nThinSkipped++;
        else
        {
            nThinSamples++;
            nThinEqual += nCode == 0;
        }
    }
}

int NetThinReport(const char *pzName)
{
    int bPass = nThinSamples > 0 && nThinEqual == nThinSamples;
    printf("%s: net thin: %ld of %ld samples equal (game_view, game_view_sprites, game_draw_2d), %ld skipped "
        "(delirium roll or choking hand): %s\n", pzName, nThinEqual, nThinSamples, nThinSkipped, bPass ? "PASS" : "FAIL");
    printf("%s: N1: game_view twice outside a drawn frame on %ld samples: tables back to the server's after "
        "game_net_unview on all but %ld; second camera different on %ld with the view shaking, %ld without: %s\n",
        pzName, nN1Samples, nN1Tables, nN1Shake, nN1Other, nN1Tables == 0 && nN1Other == 0 ? "PASS" : "FAIL");
    bPass &= nN1Tables == 0 && nN1Other == 0;
    return bPass;
}

/* ---- --net-links ---- */
static bool IsLinkMarker(int nType)
{
    return nType == kMarkerUpLink || nType == kMarkerUpWater || nType == kMarkerUpStack || nType == kMarkerUpGoo
        || nType == kMarkerLowLink || nType == kMarkerLowWater || nType == kMarkerLowStack || nType == kMarkerLowGoo;
}

/* In a child: nPlayer's body put just past the plane of link nMarker
 * (sector nSector, upper or lower), one game_net_predict on the full game,
 * then on a thin client whose sprite table holds no link marker (each one
 * deleted, its record overwritten: the server's visible set left it out);
 * before that, the thin client's markers (warpMarker) against the server's.
 * Exit 0 equal and through the link, 4 equal and not through it, 1
 * different (printed). */
static int LinkChild(int nPlayer, int nTick, int nSector, int nMarker, bool bUpper, const char *pzMap, int nPool,
    int nGrowth, const game_match_t *pMatch)
{
    int nBody = game_net_player_sprite(nPlayer);
    spritetype *pBody = &sprite[nBody];
    const spritetype *pMarker = &sprite[nMarker];
    int nOther = sprite[pMarker->owner & 0x3fff].sectnum;
    int x = pMarker->x, y = pMarker->y, z;
    if (bUpper)
        z = (pMarker->type == kMarkerUpLink ? pMarker->z : getflorzofslope(nSector, x, y))+256;
    else
        z = (pMarker->type == kMarkerLowLink ? pMarker->z : getceilzofslope(nSector, x, y))-256;
    ChangeSpriteSect(nBody, nSector);
    pBody->x = x, pBody->y = y, pBody->z = z;
    SERVER srv;
    ServerTake(&srv, nPlayer);
    game_input_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    game_net_predict(nPlayer, &cmd, 0);
    spritetype full = sprite[nBody];

    if (ThinBuild(&srv, nPlayer, nTick, pzMap, nPool, nGrowth, pMatch))
        return 1;
    int nMarkers = 0, nCopiesDiffer = 0;
    for (int i = 0; i < srv.nPool; i++)
    {
        const spritetype *s = &srv.pSprites[i];
        if (s->statnum >= kMaxStatus || !IsLinkMarker(s->type) || (gUpperLink[s->sectnum] != i && gLowerLink[s->sectnum] != i))
            continue;
        const spritetype *c = warpMarker(i);
        nMarkers++;
        if (c->x != s->x || c->y != s->y || c->z != s->z || c->sectnum != s->sectnum || c->type != s->type
            || c->owner != s->owner)
        {
            printf("links: marker %d: thin x %d y %d z %d sector %d type %d owner %d, server %d %d %d %d %d %d\n", i, c->x,
                c->y, c->z, c->sectnum, c->type, c->owner, s->x, s->y, s->z, s->sectnum, s->type, s->owner);
            nCopiesDiffer++;
        }
    }
    for (int i = 0; i < srv.nPool; i++)
    {
        if (sprite[i].statnum >= kMaxStatus || !IsLinkMarker(sprite[i].type))
            continue;
        deletesprite((int16_t)i);
        int16_t nStat = sprite[i].statnum, nSect = sprite[i].sectnum;
        memset(&sprite[i], 0xa5, sizeof(spritetype));
        sprite[i].statnum = nStat, sprite[i].sectnum = nSect;
    }
    game_net_predict(nPlayer, &cmd, 0);
    const spritetype *pThin = &sprite[nBody];
    int bEqual = pThin->x == full.x && pThin->y == full.y && pThin->z == full.z && pThin->sectnum == full.sectnum;
    if (!bEqual || nCopiesDiffer)
    {
        printf("links: sector %d %s link (marker %d): full x %d y %d z %d sector %d, thin %d %d %d %d; %d of %d markers differ\n",
            nSector, bUpper ? "upper" : "lower", nMarker, full.x, full.y, full.z, full.sectnum, pThin->x, pThin->y,
            pThin->z, pThin->sectnum, nCopiesDiffer, nMarkers);
        return 1;
    }
    return full.sectnum == nOther ? 0 : 4;
}

/* In a child: a thin client of nPlayer; its link tables against the
 * server's. Exit 0 equal, 1 different (printed). */
static int LinkTablesChild(int nPlayer, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    int nSectors = numsectors;
    int16_t *pUpper = malloc(sizeof(int16_t)*2*nSectors), *pLower = pUpper+nSectors;
    for (int s = 0; s < nSectors; s++)
        pUpper[s] = gUpperLink[s], pLower[s] = gLowerLink[s];
    SERVER srv;
    ServerTake(&srv, nPlayer);
    if (ThinBuild(&srv, nPlayer, nTick, pzMap, nPool, nGrowth, pMatch))
        return 1;
    int nDiffer = 0;
    for (int s = 0; s < nSectors; s++)
    {
        if (gUpperLink[s] == pUpper[s] && gLowerLink[s] == pLower[s])
            continue;
        if (nDiffer++ < 8)
            printf("links: sector %d: thin upper %d lower %d, server %d %d\n", s, gUpperLink[s], gLowerLink[s], pUpper[s],
                pLower[s]);
    }
    return nDiffer != 0;
}

/* In a child: a thin client of nPlayer whose body is absent from its
 * sprite table (the engine's removal: off the lists, no sector, no status)
 * while the move record still names it, in the order of the engine's
 * reconciliation: a frame (game_view, game_view_sprites, game_draw_2d: the
 * camera of the frame before, when the body was there), then
 * game_net_predict (nothing written). Exit 0 as stated, 1 not (printed). */
static int AbsentBodyChild(int nPlayer, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    SERVER srv;
    ServerTake(&srv, nPlayer);
    if (ThinBuild(&srv, nPlayer, nTick, pzMap, nPool, nGrowth, pMatch))
        return 1;
    int nBody = game_net_player_sprite(nPlayer);
    OUTPUTS before, absent;
    before.tsprite = malloc(sizeof(spritetype)*(kMaxSprites+1024));
    absent.tsprite = malloc(sizeof(spritetype)*(kMaxSprites+1024));
    Outputs(nPlayer, 0, &before);
    game_net_unview();
    deletesprite((int16_t)nBody);
    sprite[nBody].sectnum = -1;
    spritetype body = sprite[nBody];
    Outputs(nPlayer, 1, &absent);
    game_net_unview();
    int bView = !memcmp(&before.view, &absent.view, sizeof(game_view_t));
    uint8_t mv[kMove], mv2[kMove];
    game_net_move_record(nPlayer, mv);
    game_input_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.forward = 1000;
    game_net_predict(nPlayer, &cmd, 0);
    game_net_move_record(nPlayer, mv2);
    int bPredict = !memcmp(&body, &sprite[nBody], sizeof(spritetype)) && !memcmp(mv, mv2, kMove);
    if (bPredict && bView)
        return 0;
    printf("links: absent body %d: game_net_predict %s, game_view %s\n", nBody, bPredict ? "wrote nothing" : "WROTE",
        bView ? "kept the camera" : "MOVED the camera");
    return 1;
}

int NetLinks(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    int nPlayer = connecthead;
    if (game_net_player_sprite(nPlayer) < 0)
    {
        printf("%s: net links: player %d has no body at tick %d: FAIL\n", pzName, nPlayer, nTick);
        return 0;
    }
    int nLinks = 0, nThrough = 0, nEqual = 0, nCrashed = 0;
    fflush(stdout);
    pid_t pidTables = fork();
    if (pidTables == 0)
    {
        int nCode = LinkTablesChild(nPlayer, nTick, pzMap, nPool, nGrowth, pMatch);
        fflush(stdout);
        _exit(nCode);
    }
    int nTablesStatus = 0;
    waitpid(pidTables, &nTablesStatus, 0);
    int bTables = WIFEXITED(nTablesStatus) && WEXITSTATUS(nTablesStatus) == 0;
    fflush(stdout);
    pid_t pidAbsent = fork();
    if (pidAbsent == 0)
    {
        int nCode = AbsentBodyChild(nPlayer, nTick, pzMap, nPool, nGrowth, pMatch);
        fflush(stdout);
        _exit(nCode);
    }
    int nAbsentStatus = 0;
    waitpid(pidAbsent, &nAbsentStatus, 0);
    int bAbsent = WIFEXITED(nAbsentStatus) && WEXITSTATUS(nAbsentStatus) == 0;
    if (!WIFEXITED(nAbsentStatus))
        printf("links: absent body: the child crashed (signal %d)\n", WIFSIGNALED(nAbsentStatus) ? WTERMSIG(nAbsentStatus) : 0);
    for (int s = 0; s < numsectors; s++)
    {
        for (int u = 0; u < 2; u++)
        {
            int nMarker = u ? gUpperLink[s] : gLowerLink[s];
            if (nMarker < 0)
                continue;
            nLinks++;
            fflush(stdout);
            pid_t pid = fork();
            if (pid == 0)
            {
                int nCode = LinkChild(nPlayer, nTick, s, nMarker, u != 0, pzMap, nPool, nGrowth, pMatch);
                fflush(stdout);
                _exit(nCode);
            }
            int status = 0;
            waitpid(pid, &status, 0);
            if (!WIFEXITED(status))
            {
                printf("links: sector %d: the child crashed (signal %d)\n", s, WIFSIGNALED(status) ? WTERMSIG(status) : 0);
                nCrashed++;
                continue;
            }
            int nCode = WEXITSTATUS(status);
            nEqual += nCode == 0 || nCode == 4;
            nThrough += nCode == 0;
        }
    }
    int bPass = bTables && bAbsent && nEqual == nLinks;
    printf("%s: net links: the thin client's link tables %s the server's; its body absent from its table: %s; tick %d, player %d put past each of %d link "
        "planes, the thin client's link markers absent from its sprite table: game_net_predict equal to the full "
        "game's on %d (%d through the link), %d crashed: %s\n", pzName, bTables ? "equal to" : "DIFFER from",
        bAbsent ? "no prediction, camera kept" : "FAULT", nTick, nPlayer, nLinks, nEqual, nThrough, nCrashed,
        bPass ? "PASS" : "FAIL");
    return bPass;
}

/* ---- --net-alive ---- */
static uint8_t *pAliveGlobal, *pAliveMask;
static int nAliveTicks, nAliveCap, nAliveDeaths, nAliveRespawns;

void NetAliveTick(void)
{
    if (nAliveTicks == nAliveCap)
    {
        nAliveCap = nAliveCap ? 2*nAliveCap : 4096;
        pAliveGlobal = realloc(pAliveGlobal, (size_t)nAliveCap*kGlobal);
        pAliveMask = realloc(pAliveMask, (size_t)nAliveCap);
    }
    uint8_t nMask = 0;
    for (int p = 0; p < kMaxPlayers; p++)
        nMask |= (uint8_t)((game_net_player_alive(p) != 0) << p);
    if (nAliveTicks > 0)
    {
        uint8_t nPrev = pAliveMask[nAliveTicks-1];
        for (int p = 0; p < kMaxPlayers; p++)
        {
            nAliveDeaths += (nPrev >> p & 1) && !(nMask >> p & 1);
            nAliveRespawns += !(nPrev >> p & 1) && (nMask >> p & 1);
        }
    }
    game_net_global_record(pAliveGlobal+(size_t)nAliveTicks*kGlobal);
    pAliveMask[nAliveTicks++] = nMask;
}

/* In a child: a thin client of the local player connecthead given the
 * server's global record of every tick in order: game_net_player_alive of
 * every slot against the server's. Exit 0 equal on every tick, 1 not. */
static int AliveChild(int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    int nPlayer = connecthead;
    SERVER srv;
    ServerTake(&srv, nPlayer);
    if (ThinBuild(&srv, nPlayer, nTick, pzMap, nPool, nGrowth, pMatch))
        return 1;
    int nDiffer = 0;
    for (int k = 0; k < nAliveTicks; k++)
    {
        game_net_set_global_record(pAliveGlobal+(size_t)k*kGlobal);
        uint8_t nMask = 0;
        for (int p = 0; p < kMaxPlayers; p++)
            nMask |= (uint8_t)((game_net_player_alive(p) != 0) << p);
        if (nMask != pAliveMask[k] && nDiffer++ < 4)
            printf("alive: tick %d: thin %02x server %02x\n", k, nMask, pAliveMask[k]);
    }
    return nDiffer != 0;
}

int NetAliveReport(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        int nCode = AliveChild(nTick, pzMap, nPool, nGrowth, pMatch);
        fflush(stdout);
        _exit(nCode);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    int bThin = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    int bPass = bThin && nAliveDeaths > 0 && nAliveRespawns > 0;
    printf("%s: net alive: %d ticks, %d deaths and %d respawns on the server (game_net_player_alive 1 -> 0, 0 -> 1); "
        "a thin client given each tick's global record %s: %s\n", pzName, nAliveTicks, nAliveDeaths,
        nAliveRespawns, bThin ? "agrees on every tick" : "DISAGREES", bPass ? "PASS" : "FAIL");
    return bPass;
}

/* ---- --net-bodies, --qw-cmdlog ---- */
/* Usercmds a body check predicts on each client. */
enum { kBodyPredicts = 30 };

/* The own body's sequence frame and sequence (move record words 3 and 27). */
static uint32_t SeqState(int nPlayer)
{
    uint8_t mv[kMove];
    game_net_move_record(nPlayer, mv);
    return (uint32_t)mv[14] | (uint32_t)(mv[108] | mv[109]<<8) << 8;
}

/* StaleBody's modes: nOther's alive bit cleared in the first global
 * record; the stale slot present (an update not applied yet) rather than
 * absent (removed). */
enum { kStaleDead = 1, kStalePresent = 2 };

/* What a body check's client ends with. */
typedef struct {
    spritetype body;
    uint8_t mv[kMove];
    int bKept, bLink, nAdvanced;
} BODYRUN;

/* One thin client of nPlayer (body nBody) after tick nTick, its slots
 * reserved as the engine's client reserves them (keys in slot order): the
 * other body's slot nOtherBody removed (unless kStalePresent) and holding
 * *pSlot, the global record pGlobal, one prediction (usercmd forward), then
 * the body's arrival (the server's sprite and extra, in a frame without a
 * global record: the record is sent when it changes) and kBodyPredicts-1
 * predictions more. */
static int BodyRun(const SERVER *s, int nPlayer, int nBody, int nOtherBody, const spritetype *pSlot,
    const uint8_t *pGlobal, int nMode, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch,
    BODYRUN *r)
{
    const spritetype *pArrived = &s->pSprites[nOtherBody];
    if (ThinBuild(s, nPlayer, nTick, pzMap, nPool, nGrowth, pMatch))
        return 1;
    static uint32_t *pKeys;
    pKeys = realloc(pKeys, sizeof(uint32_t)*build_spritepool);
    for (int i = 0; i < build_spritepool; i++)
        pKeys[i] = (uint32_t)i;
    build_net_reserve(build_spritepool, pKeys);
    if (!(nMode & kStalePresent))
        build_net_sprite_clear((int16_t)nOtherBody);
    spritetype t = *pSlot;
    t.statnum = sprite[nOtherBody].statnum;
    t.sectnum = sprite[nOtherBody].sectnum;
    sprite[nOtherBody] = t;
    int nX = sprite[nBody].extra;
    XSPRITE before = xsprite[nX];
    game_net_set_global_record(pGlobal);
    r->bKept = !memcmp(&before, &xsprite[nX], sizeof(XSPRITE));
    game_input_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.forward = 1000;
    r->nAdvanced = 0;
    for (int k = 0; k < kBodyPredicts; k++)
    {
        if (k == 1)
        {
            build_net_sprite_set((int16_t)nOtherBody, pArrived->sectnum, pArrived->statnum);
            sprite[nOtherBody] = *pArrived;
            game_net_set_sprite_extra(nOtherBody, s->pSpriteExtra+4*nOtherBody);
        }
        uint32_t nSeq = SeqState(nPlayer);
        game_net_predict(nPlayer, &cmd, 0);
        r->nAdvanced += SeqState(nPlayer) != nSeq;
    }
    r->body = sprite[nBody];
    game_net_move_record(nPlayer, r->mv);
    r->bLink = xsprite[nX].reference == nBody;
    return 0;
}

/* In a child, after tick nTick: two thin clients of nPlayer (BodyRun). The
 * clean one's removed slot holds the body's own content and its global
 * record is the true one. The other's slot holds an earlier occupant's
 * content (*pStale: in the cases checked, with the record index of the own
 * body), its first global record names that body (kStaleDead: nOther
 * dead). A failed dassert ends the child. Exit 0 when the own body's
 * extension record was left alone by the stale body's binding, links back
 * to the own body at the end, the own sequence advanced (seq.c's
 * UpdateSprite ran) and both clients predicted the same sprite and move
 * record; 1 not (printed). */
static int StaleBodyChild(int nPlayer, int nOther, const spritetype *pStale, int nMode, int nTick, const char *pzMap,
    int nPool, int nGrowth, const game_match_t *pMatch)
{
    SERVER srv;
    ServerTake(&srv, nPlayer);
    int nBody = game_net_player_sprite(nPlayer), nOtherBody = game_net_player_sprite(nOther);
    uint8_t glob[kGlobal];
    memcpy(glob, srv.glob, kGlobal);
    if (nMode & kStaleDead)
        glob[4*(8+6*nOther+1)] &= (uint8_t)~1u;
    BODYRUN clean, stale;
    if (BodyRun(&srv, nPlayer, nBody, nOtherBody, &srv.pSprites[nOtherBody], srv.glob, nMode, nTick, pzMap, nPool,
        nGrowth, pMatch, &clean) || BodyRun(&srv, nPlayer, nBody, nOtherBody, pStale, glob, nMode, nTick, pzMap, nPool,
        nGrowth, pMatch, &stale))
        return 1;
    int bSame = !memcmp(&clean.body, &stale.body, sizeof(spritetype)) && !memcmp(clean.mv, stale.mv, kMove);
    int bKept = stale.bKept, bLink = stale.bLink, nAdvanced = stale.nAdvanced;
    if (bKept && bLink && bSame && nAdvanced > 0)
        return 0;
    printf("bodies: tick %d, player %d, player %d's body %d %s holding record %d: own record %s, link back %s, "
        "own sequence advanced %d times, prediction %s the clean client's\n", nTick, nPlayer, nOther, nOtherBody,
        nMode & kStalePresent ? "present" : "absent", pStale->extra, bKept ? "kept" : "WRITTEN", bLink ? "kept" : "LOST",
        nAdvanced, bSame ? "equal to" : "DIFFERENT from");
    return 1;
}

/* StaleBodyChild in a child process; 0 passed, 1 failed, 2 crashed
 * (printed). */
static int StaleBody(int nPlayer, int nOther, const spritetype *pStale, int nMode, int nTick, const char *pzMap,
    int nPool, int nGrowth, const game_match_t *pMatch)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        int nCode = StaleBodyChild(nPlayer, nOther, pStale, nMode, nTick, pzMap, nPool, nGrowth, pMatch);
        fflush(stdout);
        _exit(nCode);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) <= 1)
        return WEXITSTATUS(status);
    printf("bodies: tick %d, player %d, player %d's body %s: the child ended (exit %d, signal %d)\n", nTick, nPlayer,
        nOther, nMode & kStalePresent ? "present" : "absent", WIFEXITED(status) ? WEXITSTATUS(status) : -1,
        WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    return 2;
}

int NetBodies(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    int nPlayer = connecthead, nOther = connectpoint2[connecthead];
    int nBody = game_net_player_sprite(nPlayer), nOtherBody = nOther >= 0 ? game_net_player_sprite(nOther) : -1;
    if (nBody < 0 || nOtherBody < 0)
    {
        printf("%s: net bodies: players %d and %d need bodies at tick %d: FAIL\n", pzName, nPlayer, nOther, nTick);
        return 0;
    }
    spritetype stale = sprite[nOtherBody];
    stale.extra = sprite[nBody].extra;
    int nAbsent = StaleBody(nPlayer, nOther, &stale, kStaleDead, nTick, pzMap, nPool, nGrowth, pMatch);
    int nPresent = StaleBody(nPlayer, nOther, &stale, kStaleDead|kStalePresent, nTick, pzMap, nPool, nGrowth, pMatch);
    int bPass = nAbsent == 0 && nPresent == 0;
    printf("%s: net bodies: tick %d, a thin client of player %d given player %d's body slot with an earlier occupant's "
        "content holding the own body's record index, absent (removed) %s, present (not updated) %s, the player dead, "
        "then the body's arrival; %d predictions: own record kept, linked back, sequence run, prediction equal to a "
        "clean client's: %s\n", pzName, nTick, nPlayer, nOther, nAbsent == 0 ? "passed" : "FAILED",
        nPresent == 0 ? "passed" : "FAILED", (int)kBodyPredicts, bPass ? "PASS" : "FAIL");
    return bPass;
}

/* --qw-cmdlog: the server's game run again from its cmdlog (engine/net/
 * qws_main.c: header, `slot`, `cmd` and `hash` lines; no map change),
 * every tick's state hash against the log's. Every sprite's content when
 * it was last present is kept: what a client holds in that slot when the
 * frames since are not applied yet (removed: absent; reused in the last
 * tick: present). When a player's body moves to a slot whose kept content
 * has another player's body's record index, a thin client of that other
 * player is given the slot as kept, then the body (StaleBody). The log is
 * read whole first: a child's exit() would move a shared file offset.
 * 1 = every hash equal and every such client passed. */
int NetCmdlog(const char *pzPath, int nPool, int nGrowth)
{
    FILE *f = fopen(pzPath, "r");
    if (!f)
    {
        printf("qw-cmdlog: cannot open %s\n", pzPath);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long nBytes = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *pText = malloc((size_t)nBytes+1);
    pText[fread(pText, 1, (size_t)nBytes, f)] = 0;
    fclose(f);
    char *line = pText, *pNext = strchr(line, '\n'), zMap[16], zUpper[16];
    unsigned long nSeed;
    long nSlots, m[13];
    game_match_t match;
    if (!pNext || sscanf(line, "qwlog 1 seed=%lu slots=%ld map=%15s match=%ld,%ld,%ld,%ld,%ld,%ld,"
        "%ld,%ld,%ld,%ld,%ld,%ld,%ld", &nSeed, &nSlots, zMap, &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &m[6], &m[7],
        &m[8], &m[9], &m[10], &m[11], &m[12]) != 16 || nSlots < 1 || nSlots > GAME_NET_PLAYERS_MAX)
    {
        printf("qw-cmdlog: %s is not a cmdlog\n", pzPath);
        free(pText);
        return 0;
    }
    int32_t *pm = &match.mode;
    for (int i = 0; i < 13; i++)
        pm[i] = (int32_t)m[i];
    for (int i = 0; i < 16; i++)
        zUpper[i] = (char)(zMap[i] >= 'a' && zMap[i] <= 'z' ? zMap[i]-32 : zMap[i]);
    game_init();
    game_new_match(&match);
    game_map_t map;
    host_load_map(zUpper, nPool, nGrowth, &map);
    game_map_start(&map);
    for (int k = 0; k < nSlots; k++)
        game_net_player_slot(k, 0, NULL);
    spritetype *kept = calloc(kMaxSprites, sizeof(spritetype));
    uint8_t *bWas = calloc(kMaxSprites, 1);
    int nBodyWas[GAME_NET_PLAYERS_MAX];
    for (int k = 0; k < GAME_NET_PLAYERS_MAX; k++)
        nBodyWas[k] = -1;
    game_input_t in[GAME_NET_PLAYERS_MAX];
    memset(in, 0, sizeof(in));
    long nTicks = 0, nHashDiffer = 0, nFirstDiffer = -1;
    int nHazards = 0, nPassed = 0;
    for (line = pNext+1; *line; line = pNext ? pNext+1 : line+strlen(line))
    {
        pNext = strchr(line, '\n');
        if (pNext)
            *pNext = 0;
        unsigned long g, lo, hi, buttons;
        long k, a, fw, st, tu, lk, wp;
        char hx[40], name[16];
        if (sscanf(line, "slot %lu %ld %ld %39s", &g, &k, &a, hx) == 4 && k >= 0 && k < nSlots)
        {
            memset(name, 0, sizeof(name));
            for (int i = 0; i < 15 && hx[2*i] && hx[2*i+1] && strcmp(hx, "-"); i++)
            {
                unsigned v;
                if (sscanf(hx+2*i, "%2x", &v) == 1)
                    name[i] = (char)v;
            }
            game_net_player_slot((int32_t)k, (int32_t)a, a ? name : NULL);
        }
        else if (sscanf(line, "cmd %lu %ld %ld %ld %ld %ld %lu %ld", &g, &k, &fw, &st, &tu, &lk, &buttons, &wp) == 8
            && k >= 0 && k < nSlots)
        {
            in[k].forward = (int16_t)fw, in[k].strafe = (int16_t)st, in[k].turn = (int32_t)tu, in[k].look = (int32_t)lk;
            in[k].buttons = (uint32_t)buttons, in[k].weapon = (uint8_t)wp;
        }
        else if (sscanf(line, "hash %lu %8lx%8lx", &g, &hi, &lo) == 3)
        {
            game_tick(in, (int32_t)nSlots);
            memset(in, 0, sizeof(in));
            nTicks++;
            uint64_t h = game_state_hash();
            if ((uint32_t)(h>>32) != (uint32_t)hi || (uint32_t)h != (uint32_t)lo)
            {
                if (nFirstDiffer < 0)
                    nFirstDiffer = (long)g;
                nHashDiffer++;
            }
            for (int p = 0; p < nSlots; p++)
            {
                int n = game_net_player_sprite(p);
                if (n == nBodyWas[p])
                    continue;
                nBodyWas[p] = n;
                if (n < 0 || kept[n].extra <= 0)
                    continue;
                for (int q = 0; q < nSlots; q++)
                {
                    int nQ = game_net_player_sprite(q);
                    if (q == p || nQ < 0 || sprite[nQ].extra != kept[n].extra)
                        continue;
                    nHazards++;
                    int nCode = StaleBody(q, p, &kept[n], bWas[n] ? kStalePresent : 0, (int)g, zUpper, nPool, nGrowth, &match);
                    nPassed += nCode == 0;
                    printf("qw-cmdlog: tick %lu: player %d's new body %d held record %d (%s), player %d's body's: %s\n", g,
                        p, n, kept[n].extra, bWas[n] ? "present the tick before" : "removed", q,
                        nCode == 0 ? "PASS" : nCode == 1 ? "FAIL" : "FAIL (the child ended)");
                }
            }
            for (int i = 0; i < kMaxSprites; i++)
            {
                bWas[i] = sprite[i].statnum < kMaxStatus;
                if (bWas[i])
                    kept[i] = sprite[i];
            }
        }
    }
    free(pText);
    free(kept);
    free(bWas);
    int bPass = nTicks > 0 && nHashDiffer == 0 && nPassed == nHazards;
    printf("qw-cmdlog: %s: %ld ticks, state hashes %s (%ld differ, first at %ld); %d bodies placed where an earlier "
        "occupant had left another body's record index, %d passed: %s\n", pzPath, nTicks, nHashDiffer ? "DIFFER" : "equal",
        nHashDiffer, nFirstDiffer, nHazards, nPassed, bPass ? "PASS" : "FAIL");
    return bPass;
}

/* ---- --net-mixed ---- */
/* In a child: a thin client of nPlayer given records whose words are of
 * different server ticks, as the engine's word-by-word delivery can leave
 * them: the move record's sequence frame (word 3) one past the end of its
 * sequence (word 27), playing; the HUD record's weapon timer (word 12)
 * longer than its QAV (word 11). Then game_net_predict and a frame (view,
 * sprites, 2D), then the true records again: the records read back equal
 * to the server's. Exit 0 as stated, 1 not (printed). */
static int MixedChild(int nPlayer, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    SERVER srv;
    ServerTake(&srv, nPlayer);
    if (ThinBuild(&srv, nPlayer, nTick, pzMap, nPool, nGrowth, pMatch))
        return 1;
    uint8_t mv[kMove], hud[kHud], back[kHud];
    memcpy(mv, srv.mv, kMove);
    memcpy(hud, srv.hud, kHud);
    uint32_t w3 = (uint32_t)mv[12]|(uint32_t)mv[13]<<8|(uint32_t)mv[14]<<16|(uint32_t)mv[15]<<24;
    int nSeq = (int)((uint32_t)mv[108]|(uint32_t)mv[109]<<8|(uint32_t)mv[110]<<16|(uint32_t)mv[111]<<24);
    const uint8_t *pSeq = eng_res(ENG_RES_SEQ, nSeq, NULL);
    if (!pSeq)
    {
        printf("mixed: player %d's sequence %d is not a resource\n", nPlayer, nSeq);
        return 1;
    }
    int nFrames = pSeq[6]|pSeq[7]<<8;
    w3 = (w3&~(255u<<16)) | (uint32_t)(nFrames < 255 ? nFrames : 255)<<16 | 1u<<12;
    mv[12] = (uint8_t)w3, mv[13] = (uint8_t)(w3>>8), mv[14] = (uint8_t)(w3>>16), mv[15] = (uint8_t)(w3>>24);
    int nQav = (int8_t)hud[46];
    if (nQav < 0 || nQav >= kQAVEnd)
        hud[46] = (uint8_t)(nQav = 0);
    uint32_t nTimer = 2*(uint32_t)weaponQAV[nQav]->at10+weaponQAV[nQav]->ticksPerFrame;
    hud[48] = (uint8_t)nTimer, hud[49] = (uint8_t)(nTimer>>8), hud[50] = (uint8_t)(nTimer>>16), hud[51] = (uint8_t)(nTimer>>24);
    game_net_set_move_record(nPlayer, mv);
    game_net_set_hud_record(nPlayer, hud);
    game_input_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    game_net_predict(nPlayer, &cmd, 0);
    OUTPUTS o;
    o.tsprite = malloc(sizeof(spritetype)*(kMaxSprites+1024));
    Outputs(nPlayer, 0, &o);
    game_net_unview();
    game_net_set_move_record(nPlayer, srv.mv);
    game_net_set_hud_record(nPlayer, srv.hud);
    game_net_move_record(nPlayer, mv);
    game_net_hud_record(nPlayer, back);
    if (!memcmp(mv, srv.mv, kMove) && !memcmp(back, srv.hud, kHud))
        return 0;
    printf("mixed: player %d: the true records read back %s (move), %s (HUD)\n", nPlayer,
        memcmp(mv, srv.mv, kMove) ? "DIFFERENT" : "equal", memcmp(back, srv.hud, kHud) ? "DIFFERENT" : "equal");
    return 1;
}

int NetMixed(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    int nPlayer = connecthead;
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        int nCode = MixedChild(nPlayer, nTick, pzMap, nPool, nGrowth, pMatch);
        fflush(stdout);
        _exit(nCode);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    int bPass = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    printf("%s: net mixed: tick %d, player %d, records with words of different ticks (sequence frame past its "
        "sequence, weapon timer past its QAV), then game_net_predict and a frame, then the true records: %s\n",
        pzName, nTick, nPlayer, bPass ? "PASS" : WIFEXITED(status) ? "FAIL" : "FAIL (crashed)");
    return bPass;
}

/* ---- --net-reset ---- */
/* The game's bytes in the map row after the thin map start (NetReset). */
static uint32_t nThinMapBytes;

int NetReset(const char *pzName, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch)
{
    uint32_t nBoot = host_game_state_used();
    game_map_t map;
    host_load_map(pzMap, nPool, nGrowth, &map);
    uint8_t *pEngine = ClientReset(GAME_RUN_THIN);
    game_net_thin_map_start(&map, pMatch, 0);
    uint32_t nThin = host_game_state_used()-kEngineNetBytes;
    nThinMapBytes = host_map_used()-host_map_world_bytes();
    int bEngine = 1;
    for (int i = 0; i < kEngineNetBytes; i++)
        bEngine &= pEngine[i] == 0x5a;
    ClientReset(GAME_RUN_LOCAL);
    uint32_t nLocal = host_game_state_used();
    int bPass = bEngine && nLocal == nBoot;
    printf("%s: net reset: thin map start after the reset, behind the engine's %d B: thin state %u B, the engine's "
        "part %s; local mode after the reset: state %u B (game_init's %u B): %s; the run plays on from it\n", pzName,
        (int)kEngineNetBytes, (unsigned)nThin, bEngine ? "untouched" : "WRITTEN", (unsigned)nLocal, (unsigned)nBoot,
        bPass ? "PASS" : "FAIL");
    return bPass;
}

/* The map row: the engine's part before the game's tables is the same in
 * both modes (the map, its pictures and records), and local play's map
 * start fits the cart's row on every map (the cart scenes), so the thin
 * map start fits when the game takes no more of the row than local play's
 * map start on the same map. After the run's game_map_start. */
int NetResetMapRow(const char *pzName)
{
    uint32_t nLocal = host_map_used()-host_map_world_bytes();
    int bPass = nThinMapBytes <= nLocal;
    printf("%s: net reset: the game's map row after the thin map start %u B, after local play's map start %u B: %s\n",
        pzName, (unsigned)nThinMapBytes, (unsigned)nLocal, bPass ? "PASS" : "FAIL (more than local play)");
    return bPass;
}

/* ---- --net-slots ---- */
static int Check(const char *pzWhat, int bOk)
{
    printf("slots: %s: %s\n", pzWhat, bOk ? "PASS" : "FAIL");
    return bOk;
}

static uint32_t ActiveMask(void)
{
    uint32_t n = 0;
    for (int p = connecthead; p >= 0; p = connectpoint2[p])
        n |= 1u << p;
    return n;
}

static void Play(NETINPUT pInput, int nFrom, int nTicks, int nCount)
{
    for (int k = nFrom; k < nFrom+nTicks; k++)
    {
        game_input_t gi[GAME_NET_PLAYERS_MAX];
        memset(gi, 0, sizeof(gi));
        pInput(k, gi);
        /* a player past the session's: the first player's input */
        for (int p = 4; p < nCount; p++)
            gi[p] = gi[0];
        game_tick(gi, nCount);
    }
}

static int SlotsChild(int nTick, int nPlayers, NETINPUT pInput)
{
    int nPass = 1;
    /* 1. a slot in the middle emptied */
    int nBody = game_net_player_sprite(2);
    game_net_player_slot(2, 0, NULL);
    nPass &= Check("slot 2 emptied: out of the connect list, no body reported",
        ActiveMask() == (((1u << nPlayers)-1) & ~4u) && game_net_player_sprite(2) == -1 && gNetPlayers == nPlayers-1);
    Play(pInput, nTick, 300, nPlayers);
    nPass &= Check("slot 2's body deleted by the next tick (actPostSprite)", sprite[nBody].statnum == kMaxStatus
        || sprite[nBody].type != kDudePlayer1+2);
    int x0 = sprite[game_net_player_sprite(3)].x, y0 = sprite[game_net_player_sprite(3)].y;
    Play(pInput, nTick+300, 120, nPlayers);
    nPass &= Check("300 + 120 ticks with players 0, 1, 3; player 3 moves", sprite[game_net_player_sprite(3)].x != x0
        || sprite[game_net_player_sprite(3)].y != y0);
    /* 2. the global record with a gap: a round trip */
    uint8_t a[kGlobal], b[kGlobal];
    game_net_global_record(a);
    game_net_set_global_record(a);
    game_net_global_record(b);
    nPass &= Check("global record round trip with slot 2 empty", !memcmp(a, b, kGlobal) && ActiveMask() == (((1u << nPlayers)-1) & ~4u));
    /* 3. slot 2 filled again */
    game_net_player_slot(2, 1, "Joiner");
    int n2 = game_net_player_sprite(2);
    nPass &= Check("slot 2 filled: in the list, a new body (player type, full health), the name",
        ActiveMask() == (1u << nPlayers)-1 && n2 >= 0 && sprite[n2].statnum == kStatDude && sprite[n2].type == kDudePlayer1+2
        && xsprite[sprite[n2].extra].health == 100<<4 && !strcmp(gProfile[2].name, "Joiner") && gPlayer[2].fragCount == 0);
    x0 = sprite[n2].x;
    y0 = sprite[n2].y;
    Play(pInput, nTick+420, 300, nPlayers);
    n2 = game_net_player_sprite(2);
    nPass &= Check("300 ticks with slot 2 back; it moves", n2 >= 0 && (sprite[n2].x != x0 || sprite[n2].y != y0));
    /* 4. slot 0 (the server's gMe) emptied and filled */
    game_net_player_slot(0, 0, NULL);
    Play(pInput, nTick+720, 120, nPlayers);
    nPass &= Check("slot 0 emptied, 120 ticks", ActiveMask() == (((1u << nPlayers)-1) & ~1u) && game_net_player_sprite(0) == -1);
    game_net_player_slot(0, 1, "Back");
    Play(pInput, nTick+840, 120, nPlayers);
    nPass &= Check("slot 0 filled, 120 ticks", ActiveMask() == (1u << nPlayers)-1 && game_net_player_sprite(0) >= 0);
    /* 5. a slot past the match's players */
    game_net_player_slot(5, 1, "Sixth");
    int n5 = game_net_player_sprite(5);
    nPass &= Check("slot 5 filled in a 4-player match", n5 >= 0 && sprite[n5].type == kDudePlayer1+5 && numplayers == 6
        && gNetPlayers == nPlayers+1);
    x0 = sprite[n5].x;
    y0 = sprite[n5].y;
    Play(pInput, nTick+960, 300, 6);
    n5 = game_net_player_sprite(5);
    nPass &= Check("300 ticks with 5 players, slot 5 moves", n5 >= 0 && (sprite[n5].x != x0 || sprite[n5].y != y0));
    game_match_stats_t st;
    game_match_stats(&st);
    nPass &= Check("match statistics list slot 5", st.players == 6);
    /* 6. an emptied slot ignores calls; a filled one ignores a second fill */
    game_net_player_slot(4, 0, NULL);
    int nBefore = game_net_player_sprite(5);
    game_net_player_slot(5, 1, "Again");
    nPass &= Check("emptying an empty slot, filling a filled one: no change but the name",
        ActiveMask() == (((1u << nPlayers)-1) | 32u) && game_net_player_sprite(5) == nBefore && !strcmp(gProfile[5].name, "Again"));
    return nPass ? 0 : 1;
}

int NetSlots(int nTick, int nPlayers, NETINPUT pInput)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        int nCode = SlotsChild(nTick, nPlayers, pInput);
        fflush(stdout);
        _exit(nCode);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    int bPass = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (!WIFEXITED(status))
        printf("slots: the child crashed (signal %d)\n", WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    printf("net slots: %s\n", bPass ? "PASS" : "FAIL");
    return bPass;
}

/* After game_map_start: slots without a client emptied at tick 0. */
int NetSlotsAtStart(int nPlayers, NETINPUT pInput)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        int nPass = 1;
        int nBody = game_net_player_sprite(nPlayers-1);
        game_net_player_slot(nPlayers-1, 0, NULL);
        Play(pInput, 1, 300, nPlayers);
        nPass &= Check("the last slot emptied after map start; 300 ticks; its body gone",
            game_net_player_sprite(nPlayers-1) == -1 && (sprite[nBody].statnum == kMaxStatus || sprite[nBody].type != kDudePlayer1+nPlayers-1));
        fflush(stdout);
        _exit(nPass ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    int bPass = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    printf("net slots at map start: %s\n", bPass ? "PASS" : "FAIL");
    return bPass;
}
