/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/blood.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The trace harness: loads a map through the host stand-in, runs a scripted
 * input file (fixtures/input, docs/specs/oracle-fixtures.md section 4) tick
 * by tick and compares the state after every tick with the oracle's trace
 * (section 8): the player fields, both generators, every live sprite's
 * block, sector heights and wall points. It prints the first differing
 * tick, record and field of each run.
 *
 * usage: blood-trace --fixtures DIR --data DIR [--map E1M1] [--pool N]
 *                    [--growth N] [--all] [--negative] [-v] RUN...
 * RUN is the name of trace/<map>/<RUN>.trace and input/<map>-<RUN>.txt.
 *        blood-trace --fixtures DIR --data DIR --long MAP SESSION [--negative] [-v]
 * runs one of the oracle's long play sessions against its per-tick hashes
 * and key records (sections 12 and 13); --camp MAP instead of --long runs
 * the map's campaign run (trace/MAP/camp.*, input/camp-MAP.txt, the same
 * settings); --game-hashes FILE also writes game_state_hash per tick in the
 * engine trace's `tick N <hash>` lines; --save-tables T1,T2,... checks the
 * save's free records at those ticks (LongRunOn, savecheck.c).
 *        blood-trace --data DIR --map M --play INPUT [--ticks N] --save-dump T1,T2,... OUT
 * writes the save stream after map start (OUT/M-t0.sav) and after each tick
 * Tk (OUT/M-tTk.sav) and checks it (SaveDump).
 *        blood-trace --data DIR [--map M] --new-game OUT
 * checks game_new (RunNewGame).
 *        blood-trace --data DIR --reset
 * checks a new game after any game against a boot's (reset.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "db.h"
#include "eventq.h"
#include "gamemem.h"
#include "loadsave.h"
#include "player.h"
#include "sfx.h"
#include "statehash.h"
#include "actor.h"
#include "ai.h"
#include "aicult.h"
#include "aiunit.h"
#include "gameutil.h"
#include "levels.h"
#include "route.h"
#include "savecheck.h"
#include "predict.h"
#include "netcheck.h"
#include "bots.h"

#define NP 48
#define BLOCK 64

typedef struct { int32_t c, f; int16_t ch, fh; } SECT;
typedef struct { int32_t x, y; } WALLPT;
typedef struct {
    int32_t tick, input[11], player[NP*GAME_PLAYERS_MAX];
    uint32_t wrand; int32_t krand, live;
    uint64_t hash;
} HEAD;

/* --mp-session: a record's player block holds NP fields for each of
 * nTracePlayers players (the oracle's multiplayer sessions). */
static int nTracePlayers = 1, bMpRules, bDropPacks;
/* --predict: the G1 prototype (predict.c) on a --camp, --long or
 * --mp-session run. */
static int bPredict;
/* --net-records, --net-thin, --net-slots, --net-reset, --net-links, --net-mixed, --net-alive, --net-bodies: the online
 * interface's checks (netcheck.c) on a --camp, --long or --mp-session run; --qw-cmdlog FILE: a server cmdlog's run. */
static int bNetRecords, bNetThin, bNetSlots, bNetReset, bNetLinks, bNetMixed, bNetAlive, bNetBodies;
static const char *pzQwCmdlog;

static const char *pzFixtures, *pzData, *pzMap = "E1M1";
/* nGrowth: the map pack's default extension-record growth (cook
 * n64_map.XSPRITE_GROWTH), so blood-camp runs with the cart's table. */
static int nPool = 2048, nGrowth = 576, bAll, bNegative, bMem, bLimits, bUnits, nSaveTick = -1;
static const char *pzPlay, *pzDrop;
static int nPlayTicks = 9000;
static const char *pzHashes;
static const char *pzLongMap;
static int nLongSession;
/* --view-between: game_view after every tick's records (the sector lighting
 * it applies must not reach the state: the records stay equal, and the
 * state hash right after the view equals the one before it). */
static int bViewBetween, nViewHashDiffs, nViewLit;
static const char *pzGameHashes;
static const char *pzMapInfo;
static const char *pzRoute, *pzPilot, *pzExpect;
static int nEvery, bExit, bRestart, bView, bReset, bSkill, bHostile;
static uint8_t saveBuffer[1u<<20];
static const char *pzSaveTicks, *pzSaveDir, *pzNewGameDir;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v>>8); p[2] = (uint8_t)(v>>16); p[3] = (uint8_t)(v>>24); }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v>>8); }

static uint8_t *ReadAll(const char *path, long *pSize)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc(n+1);
    if (fread(p, 1, n, f) != (size_t)n) { fprintf(stderr, "cannot read %s\n", path); exit(2); }
    fclose(f);
    p[n] = 0;
    *pSize = n;
    return p;
}

/* ---- input script ---- */
typedef struct { int32_t v[11]; } INPUT;
static INPUT *ReadInput(const char *path, int nTicks)
{
    long n;
    char *text = (char *)ReadAll(path, &n);
    INPUT *in = calloc(nTicks+2, sizeof(INPUT));
    int t = 0;
    for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n"))
    {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        long f[12];
        if (sscanf(line, "%ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6], &f[7], &f[8], &f[9], &f[10], &f[11]) != 12)
        { fprintf(stderr, "%s: bad line: %s\n", path, line); exit(2); }
        for (long c = 0; c < f[0] && t < nTicks; c++, t++)
            for (int i = 0; i < 11; i++) in[t+1].v[i] = (int32_t)f[i+1];
    }
    free(text);
    return in;
}

static void ToGameInput(const INPUT *in, game_input_t *g)
{
    memset(g, 0, sizeof(*g));
    g->forward = (int16_t)in->v[0];
    g->strafe = (int16_t)in->v[1];
    g->turn = in->v[2];
    g->look = in->v[3];
    if (in->v[4]) g->buttons |= GAME_IN_JUMP;
    if (in->v[5]) g->buttons |= GAME_IN_CROUCH;
    if (in->v[6]) g->buttons |= GAME_IN_FIRE;
    if (in->v[7]) g->buttons |= GAME_IN_ALTFIRE;
    if (in->v[8]) g->buttons |= GAME_IN_USE;
    g->weapon = (uint8_t)in->v[9];
    if (in->v[10]) g->buttons |= GAME_IN_RUN;
}

/* ---- the full state of one record ---- */
typedef struct {
    HEAD h;
    uint8_t *blocks;   /* [pool cap][BLOCK]; byte 0..3 = index, live[] says which */
    uint8_t *live;
    SECT *sect;
    WALLPT *wall;
    int nSprites, nSectors, nWalls;
} STATE;

static void StateInit(STATE *s, int nSprites, int nSectors, int nWalls)
{
    memset(s, 0, sizeof(*s));
    s->nSprites = nSprites; s->nSectors = nSectors; s->nWalls = nWalls;
    s->blocks = calloc(nSprites, BLOCK);
    s->live = calloc(nSprites, 1);
    s->sect = calloc(nSectors, sizeof(SECT));
    s->wall = calloc(nWalls, sizeof(WALLPT));
}

/* Apply one oracle record to the rebuilt state; returns the next offset. */
static long ApplyRecord(STATE *s, const uint8_t *b, long off)
{
    HEAD *h = &s->h;
    h->tick = (int32_t)le32(b+off); off += 4;
    for (int i = 0; i < 11; i++, off += 4) h->input[i] = (int32_t)le32(b+off);
    for (int i = 0; i < NP*nTracePlayers; i++, off += 4) h->player[i] = (int32_t)le32(b+off);
    h->wrand = le32(b+off); h->krand = (int32_t)le32(b+off+4); h->live = (int32_t)le32(b+off+8); off += 12;
    int c = (int)le32(b+off); off += 4;
    for (int i = 0; i < c; i++, off += BLOCK)
    {
        int idx = (int)le32(b+off);
        if (idx < 0 || idx >= s->nSprites) { fprintf(stderr, "oracle sprite %d outside the pool %d\n", idx, s->nSprites); exit(2); }
        memcpy(s->blocks+idx*BLOCK, b+off, BLOCK);
        s->live[idx] = 1;
    }
    int d = (int)le32(b+off); off += 4;
    for (int i = 0; i < d; i++, off += 4) s->live[le32(b+off)] = 0;
    int sc = (int)le32(b+off); off += 4;
    for (int i = 0; i < sc; i++, off += 16)
    {
        int idx = (int)le32(b+off);
        s->sect[idx].c = (int32_t)le32(b+off+4); s->sect[idx].f = (int32_t)le32(b+off+8);
        s->sect[idx].ch = (int16_t)(b[off+12]|(b[off+13]<<8)); s->sect[idx].fh = (int16_t)(b[off+14]|(b[off+15]<<8));
    }
    int wc = (int)le32(b+off); off += 4;
    for (int i = 0; i < wc; i++, off += 12)
    {
        int idx = (int)le32(b+off);
        s->wall[idx].x = (int32_t)le32(b+off+4); s->wall[idx].y = (int32_t)le32(b+off+8);
    }
    h->hash = (uint64_t)le32(b+off)|((uint64_t)le32(b+off+4)<<32); off += 8;
    return off;
}

/* The port's state in the same form. Extension indices: the oracle's table
 * has 16384 slots and the port's kMaxXSprites, both handed out from the top. */
static void Capture(STATE *s, int tick, const INPUT *in)
{
    s->h.tick = tick;
    for (int i = 0; i < 11; i++) s->h.input[i] = in ? in->v[i] : 0;
    for (int n = 0; n < nTracePlayers; n++)
    {
    PLAYER *p = &gPlayer[n];
    spritetype *ps = p->pSprite;
    int32_t *f = s->h.player+NP*n;
    f[0] = ps->x; f[1] = ps->y; f[2] = ps->z; f[3] = p->q16ang; f[4] = ps->sectnum;
    f[5] = xvel[p->nSprite]; f[6] = yvel[p->nSprite]; f[7] = zvel[p->nSprite];
    f[8] = p->zView; f[9] = p->zViewVel; f[10] = p->zWeapon; f[11] = p->zWeaponVel;
    f[12] = p->q16look; f[13] = p->q16horiz; f[14] = p->q16slopehoriz; f[15] = p->posture;
    f[16] = p->pXSprite->health; f[17] = p->curWeapon; f[18] = p->nextWeapon; f[19] = p->weaponState;
    f[20] = p->weaponTimer; f[21] = p->weaponQav; f[22] = p->weaponAmmo;
    for (int i = 0; i < 12; i++) f[23+i] = p->ammoCount[i];
    f[35] = 0;
    for (int i = 0; i < kWeaponMax; i++) if (p->hasWeapon[i]) f[35] |= 1<<i;
    f[36] = p->armor[0]; f[37] = p->armor[1]; f[38] = p->armor[2];
    f[39] = p->isUnderwater; f[40] = p->cantJump; f[41] = p->nSprite; f[42] = p->throwPower;
    f[43] = p->fuseTime; f[44] = p->qavCallback; f[45] = p->bobPhase; f[46] = p->swayPhase; f[47] = p->isRunning;
    }
    s->h.wrand = build_wrandstate; s->h.krand = randomseed;
    s->h.live = 0;
    memset(s->live, 0, s->nSprites);
    for (int i = 0; i < kMaxSprites; i++)
    {
        spritetype *sp = &sprite[i];
        if (sp->statnum >= kMaxStatus) continue;
        s->h.live++;
        s->live[i] = 1;
        uint8_t *b = s->blocks+i*BLOCK;
        put32(b, i);
        uint8_t *r = b+4;
        put32(r, sp->x); put32(r+4, sp->y); put32(r+8, sp->z); put16(r+12, sp->cstat); put16(r+14, sp->picnum);
        r[16] = (uint8_t)sp->shade; r[17] = sp->pal; r[18] = sp->clipdist; r[19] = sp->filler;
        r[20] = sp->xrepeat; r[21] = sp->yrepeat; r[22] = (uint8_t)sp->xoffset; r[23] = (uint8_t)sp->yoffset;
        put16(r+24, sp->sectnum); put16(r+26, sp->statnum); put16(r+28, sp->ang); put16(r+30, sp->owner);
        put16(r+32, sp->xvel); put16(r+34, sp->yvel); put16(r+36, sp->zvel); put16(r+38, sp->lotag); put16(r+40, sp->hitag);
        put16(r+42, sp->extra > 0 ? sp->extra+(kMaxXSpritesRef-kMaxXSprites) : sp->extra);
        put32(b+48, xvel[i]); put32(b+52, yvel[i]); put32(b+56, zvel[i]);
        put32(b+60, sp->extra > 0 ? (uint32_t)xsprite[sp->extra].health : 0xffffffffu);
    }
    for (int i = 0; i < numsectors; i++)
    {
        s->sect[i].c = sector[i].ceilingz; s->sect[i].f = sector[i].floorz;
        s->sect[i].ch = sector[i].ceilingheinum; s->sect[i].fh = sector[i].floorheinum;
    }
    for (int i = 0; i < numwalls; i++) { s->wall[i].x = wall[i].x; s->wall[i].y = wall[i].y; }
}

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) h = (h^b[i])*1099511628211ull;
    return h;
}

static uint64_t StateHash(const STATE *s)
{
    uint8_t t[16];
    uint64_t h = 14695981039346656037ull;
    put32(t, s->h.tick); h = fnv(h, t, 4);
    for (int i = 0; i < NP*nTracePlayers; i++) { put32(t, s->h.player[i]); h = fnv(h, t, 4); }
    put32(t, s->h.wrand); put32(t+4, s->h.krand); put32(t+8, s->h.live); h = fnv(h, t, 12);
    for (int i = 0; i < s->nSprites; i++) if (s->live[i]) h = fnv(h, s->blocks+i*BLOCK, BLOCK);
    for (int i = 0; i < s->nSectors; i++)
    {
        put32(t, s->sect[i].c); put32(t+4, s->sect[i].f); put16(t+8, s->sect[i].ch); put16(t+10, s->sect[i].fh);
        h = fnv(h, t, 12);
    }
    for (int i = 0; i < s->nWalls; i++) { put32(t, s->wall[i].x); put32(t+4, s->wall[i].y); h = fnv(h, t, 8); }
    return h;
}

static const char *const playerNames[NP] = {
    "x", "y", "z", "ang_q16", "sectnum", "vx", "vy", "vz", "view_z", "view_zvel", "weapon_z", "weapon_zvel",
    "look_q16", "horiz_q16", "slopehoriz_q16", "posture", "health", "weapon", "next_weapon", "weapon_state",
    "weapon_timer", "weapon_anim", "weapon_ammo_type", "ammo0", "ammo1", "ammo2", "ammo3", "ammo4", "ammo5",
    "ammo6", "ammo7", "ammo8", "ammo9", "ammo10", "ammo11", "has_weapon_mask", "armor0", "armor1", "armor2",
    "underwater", "cant_jump", "sprite", "throw_power", "fuse_time", "weapon_callback", "bob_phase",
    "sway_phase", "running"
};
static const struct { const char *name; int off, size, sign; } blockFields[] = {
    {"x", 4, 4, 1}, {"y", 8, 4, 1}, {"z", 12, 4, 1}, {"cstat", 16, 2, 0}, {"picnum", 18, 2, 1}, {"shade", 20, 1, 1},
    {"pal", 21, 1, 0}, {"clipdist", 22, 1, 0}, {"filler", 23, 1, 0}, {"xrepeat", 24, 1, 0}, {"yrepeat", 25, 1, 0},
    {"xoffset", 26, 1, 1}, {"yoffset", 27, 1, 1}, {"sectnum", 28, 2, 1}, {"statnum", 30, 2, 1}, {"ang", 32, 2, 1},
    {"owner", 34, 2, 1}, {"xvel", 36, 2, 1}, {"yvel", 38, 2, 1}, {"zvel", 40, 2, 1}, {"lotag", 42, 2, 1},
    {"hitag", 44, 2, 1}, {"extra", 46, 2, 1}, {"velx", 48, 4, 1}, {"vely", 52, 4, 1}, {"velz", 56, 4, 1},
    {"health", 60, 4, 1},
};

static int32_t FieldValue(const uint8_t *b, int k)
{
    const uint8_t *p = b+blockFields[k].off;
    switch (blockFields[k].size)
    {
    case 1: return blockFields[k].sign ? (int8_t)p[0] : p[0];
    case 2: return blockFields[k].sign ? (int16_t)(p[0]|(p[1]<<8)) : (p[0]|(p[1]<<8));
    default: return (int32_t)le32(p);
    }
}

/* Prints the first difference; returns 1 when the states differ. */
static int Compare(const STATE *port, const STATE *ora, const char *pzRun, int bPrint)
{
    char msg[256];
    msg[0] = 0;
    for (int i = 0; i < NP*nTracePlayers && !msg[0]; i++)
        if (port->h.player[i] != ora->h.player[i])
            snprintf(msg, sizeof(msg), "player %d %s: port %d oracle %d", i/NP, playerNames[i%NP], port->h.player[i], ora->h.player[i]);
    if (!msg[0] && port->h.wrand != ora->h.wrand)
        snprintf(msg, sizeof(msg), "wrand state: port %u oracle %u", port->h.wrand, ora->h.wrand);
    if (!msg[0] && port->h.krand != ora->h.krand)
        snprintf(msg, sizeof(msg), "randomseed: port %d oracle %d", port->h.krand, ora->h.krand);
    for (int i = 0; i < port->nSprites && !msg[0]; i++)
    {
        if (port->live[i] != ora->live[i])
        {
            snprintf(msg, sizeof(msg), "sprite %d: %s in the port, %s in the oracle", i, port->live[i] ? "live" : "free", ora->live[i] ? "live" : "free");
            break;
        }
        if (!port->live[i]) continue;
        const uint8_t *a = port->blocks+i*BLOCK, *b = ora->blocks+i*BLOCK;
        for (unsigned k = 0; k < sizeof(blockFields)/sizeof(blockFields[0]); k++)
            if (FieldValue(a, k) != FieldValue(b, k))
            {
                snprintf(msg, sizeof(msg), "sprite %d (type %d, statnum %d) %s: port %d oracle %d", i, FieldValue(b, 20), FieldValue(b, 14),
                    blockFields[k].name, FieldValue(a, k), FieldValue(b, k));
                break;
            }
    }
    if (!msg[0] && port->h.live != ora->h.live)
        snprintf(msg, sizeof(msg), "live sprites: port %d oracle %d", port->h.live, ora->h.live);
    for (int i = 0; i < port->nSectors && !msg[0]; i++)
        if (memcmp(&port->sect[i], &ora->sect[i], sizeof(SECT)))
            snprintf(msg, sizeof(msg), "sector %d heights/slopes: port %d %d %d %d oracle %d %d %d %d", i,
                port->sect[i].c, port->sect[i].f, port->sect[i].ch, port->sect[i].fh, ora->sect[i].c, ora->sect[i].f, ora->sect[i].ch, ora->sect[i].fh);
    for (int i = 0; i < port->nWalls && !msg[0]; i++)
        if (port->wall[i].x != ora->wall[i].x || port->wall[i].y != ora->wall[i].y)
            snprintf(msg, sizeof(msg), "wall %d point: port %d,%d oracle %d,%d", i, port->wall[i].x, port->wall[i].y, ora->wall[i].x, ora->wall[i].y);
    uint64_t h = StateHash(port);
    if (!msg[0] && h != ora->h.hash)
        snprintf(msg, sizeof(msg), "hash: port %016llx oracle %016llx", (unsigned long long)h, (unsigned long long)ora->h.hash);
    if (msg[0] && bPrint)
        printf("%s: first difference at tick %d: %s\n", pzRun, ora->h.tick, msg);
    return msg[0] != 0;
}

static int RunTrace(const char *pzRun)
{
    char path[1024], lower[32];
    long n;
    int i;
    for (i = 0; pzMap[i] && i < 31; i++) lower[i] = (char)(pzMap[i] >= 'A' && pzMap[i] <= 'Z' ? pzMap[i]+32 : pzMap[i]);
    lower[i] = 0;
    snprintf(path, sizeof(path), "%s/trace/%s/%s.trace", pzFixtures, lower, pzRun);
    uint8_t *b = ReadAll(path, &n);
    if (n < 32 || memcmp(b, "B64T", 4) || le32(b+16) != NP || le32(b+20) != BLOCK)
    { fprintf(stderr, "%s: not a version-1 trace\n", path); return 2; }
    int nSectors = (int)le32(b+8), nWalls = (int)le32(b+12), nRecords = (int)le32(b+24);
    snprintf(path, sizeof(path), "%s/input/%s-%s.txt", pzFixtures, lower, pzRun);
    INPUT *in = ReadInput(path, nRecords-1);
    if (bNegative)
    {
        /* Negative control through the production path: the same script
         * one tick late must be caught. */
        memmove(in+2, in+1, (nRecords-2)*sizeof(INPUT));
        memset(in+1, 0, sizeof(INPUT));
    }

    host_open(pzData);
    game_init();
    game_map_t map;
    host_load_map(pzMap, nPool, nGrowth, &map);
    game_map_start(&map);
    if (numsectors != nSectors || numwalls != nWalls)
    { fprintf(stderr, "%s: map has %d/%d sectors/walls, trace %d/%d\n", pzRun, numsectors, numwalls, nSectors, nWalls); return 2; }
    printf("%s: map %s pool %d, xsprite table %d (file %u + growth %d), game state %u of %u bytes, map pool %u of %u (world %u)\n",
        pzRun, pzMap, (int)build_spritepool, kMaxXSprites, (unsigned)map.xsprite_count, nGrowth,
        (unsigned)host_game_state_used(), HOST_GAME_STATE_BYTES, (unsigned)host_map_used(), HOST_MAP_BYTES, (unsigned)host_map_world_bytes());
    if (bMem)
    {
        int bVerbose = host_verbose;
        host_verbose = 1;
        gameMemReport();
        host_verbose = bVerbose;
    }

    STATE ora, port;
    int nPoolOracle = 16384;
    StateInit(&ora, nPoolOracle, nSectors, nWalls);
    StateInit(&port, nPoolOracle, nSectors, nWalls);
    long off = 32;
    int nEqual = 0, nFirst = -1, nDiffTicks = 0;
    /* --hashes: the state hash after map start (tick 0) and after every
     * tick, one line each, in the cart trace ROM's log format; compared
     * with the cart's log line by line (the M2 gate). */
    FILE *pHashes = NULL;
    if (pzHashes)
    {
        snprintf(path, sizeof(path), "%s/%s-%s.hashes", pzHashes, lower, pzRun);
        pHashes = fopen(path, "w");
        if (!pHashes) { perror(path); return 2; }
    }
    for (int k = 0; k < nRecords; k++)
    {
        off = ApplyRecord(&ora, b, off);
        if (k > 0)
        {
            game_input_t gi;
            ToGameInput(&in[k], &gi);
            game_tick(&gi, 1);
            game_stop_t stop;
            game_stop_info(&stop);
            if (k == nSaveTick)
            {
                /* D19: a load restores the saved state exactly. Checked:
                 * saving does not change the state; a load gives the saved
                 * state's hash, also after the tables were scrambled; and
                 * the run then continues and must stay equal to the
                 * oracle's uninterrupted run to its end. */
                uint64_t h0 = game_state_hash();
                uint32_t nBytes = game_save(saveBuffer, sizeof(saveBuffer));
                if (nBytes > sizeof(saveBuffer)) { fprintf(stderr, "%s: save needs %u bytes\n", pzRun, (unsigned)nBytes); return 2; }
                uint64_t hSaved = game_state_hash();
                if (hSaved != h0) { printf("%s: game_save changed the state hash\n", pzRun); return 1; }
                int nLoad1 = game_load(saveBuffer, nBytes);
                uint64_t h1 = game_state_hash();
                uint32_t nBytes2 = game_save(saveBuffer, sizeof(saveBuffer));
                memset(xsprite, 0x5a, sizeof(XSPRITE)*kMaxXSprites);
                memset(gPlayer, 0x5a, kMaxPlayers*sizeof(gPlayer[0]));
                memset(xvel, 0x5a, sizeof(xvel[0])*kMaxSprites);
                int nLoad2 = game_load(saveBuffer, nBytes2);
                uint64_t h2 = game_state_hash();
                int bPass = nLoad1 == 0 && nLoad2 == 0 && nBytes2 == nBytes && h1 == h0 && h2 == h0;
                printf("%s: save at tick %d: %u bytes; state hash %016llx, after a load %016llx, after a scrambled second load %016llx: %s\n",
                    pzRun, k, (unsigned)nBytes, (unsigned long long)h0, (unsigned long long)h1, (unsigned long long)h2,
                    bPass ? "PASS" : "FAIL");
                if (!bPass)
                    return 1;
            }
        }
        SaveCheckXCount(pzRun, k);
        if (pHashes)
        {
            uint64_t h = game_state_hash();
            fprintf(pHashes, "tick %d %08x%08x\n", k, (unsigned)(h>>32), (unsigned)h);
        }
        Capture(&port, k, k > 0 ? &in[k] : NULL);
        int bDiff = Compare(&port, &ora, pzRun, nFirst < 0);
        if (bDiff)
        {
            nDiffTicks++;
            if (nFirst < 0) nFirst = k;
            if (!bAll) break;
        }
        else if (nFirst < 0)
            nEqual++;
    }
    if (pHashes)
        fclose(pHashes);
    if (off != n && nFirst < 0)
    { fprintf(stderr, "%s: %ld bytes after the last record\n", pzRun, n-off); return 2; }
    if (nFirst < 0)
        printf("%s: %d of %d records equal (ticks 0..%d); last hash %016llx\n", pzRun, nEqual, nRecords, nRecords-1, (unsigned long long)ora.h.hash);
    else
        printf("%s: %d records equal before the first difference (tick %d)%s\n", pzRun, nEqual, nFirst,
            bAll ? "" : "; run stopped there");
    if (bAll && nFirst >= 0)
        printf("%s: %d of %d records differ\n", pzRun, nDiffTicks, nRecords);
    printf("%s: %u sound/music/message requests\n", pzRun, (unsigned)(host_request_count()+gSndRequests));
    printf("%s: extension records reused: %d; effects freed for a full pool: %d; zero-vector scans: %d; zero divisors: %d; walls with rest positions: %d of %d\n",
        pzRun, gXSpriteRecycled, gEffectsReused, gHitscanZeroVector, gZeroDivisor, gBaseWallCount, numwalls);
    int bXCount = SaveCheckXCountReport(pzRun);
    return nFirst < 0 && bXCount ? 0 : 1;
}

/* --limits: the rules for the reference's fatal limits (PORT.md section 3),
 * forced on the map: fill the sprite pool with effects (every fourth with
 * an extension record), spawn on the full pool (the oldest effect must be
 * freed and its slot used), spawn with extension records until the table
 * is full (one must be reused), scan with no horizontal direction (a
 * miss, counted), and a cultist chasing a target at distance 0 (thinkChase's
 * slope divides by the distance: taken as 1, counted). */
static int RunLimits(void)
{
    host_open(pzData);
    game_init();
    game_map_t map;
    host_load_map(pzMap, nPool, 0, &map);
    game_map_start(&map);
    spritetype *pAt = &sprite[gPlayer[0].nSprite];
    int nSect = pAt->sectnum, nFX = 0;
    while (headspritestat[kMaxStatus] >= 0)
    {
        actSpawnSprite(nSect, pAt->x, pAt->y, pAt->z, kStatFX, (nFX & 3) == 0);
        nFX++;
    }
    int nOldest = headspritestat[kStatFX];
    spritetype *p = actSpawnSprite(nSect, pAt->x, pAt->y, pAt->z, kStatDecoration, 0);
    int bPool = gEffectsReused == 1 && p->index == nOldest && p->statnum == kStatDecoration;
    int nSpawns = 0;
    while (nSpawns < 4096 && gXSpriteRecycled == 0)
    {
        p = actSpawnSprite(nSect, pAt->x, pAt->y, pAt->z, kStatDecoration, 1);
        nSpawns++;
    }
    int bXSprite = gXSpriteRecycled == 1 && p->extra > 0 && xsprite[p->extra].reference == p->index;
    int nHit = HitScan(pAt, pAt->z, 0, 0, 0x1000, CLIPMASK1, 0);
    int bScan = nHit == -1 && gHitscanZeroVector == 1;
    printf("limits: pool %d filled with %d effects; spawn on the full pool used the oldest effect's slot: %s\n",
        nPool, nFX, bPool ? "PASS" : "FAIL");
    printf("limits: extension table full after %d spawns; one record reused (%d effects freed in all): %s\n",
        nSpawns, gEffectsReused, bXSprite ? "PASS" : "FAIL");
    printf("limits: scan with no horizontal direction -> %d, counted %d: %s\n", nHit, gHitscanZeroVector, bScan ? "PASS" : "FAIL");
    spritetype *pCult = actSpawnDude(pAt, kDudeCultistShotgun, -1, -256);
    XSPRITE *pXCult = &xsprite[pCult->extra];
    if (pCult->sectnum != pAt->sectnum) /* the start is on a sector boundary */
        changespritesect(pCult->index, pAt->sectnum);
    pCult->ang = getangle(0, 0);
    pXCult->target = pAt->index;
    pXCult->medium = kMediumNormal;
    int nDivisions = gZeroDivisor;
    cultistChase.thinkFunc(pCult, pXCult);
    int nSlope = gDudeSlope[pCult->extra];
    int bChase = pCult->x == pAt->x && pCult->y == pAt->y && nDivisions == 0 && gZeroDivisor == 1
        && nSlope == divscale10(pAt->z-pCult->z, 1);
    printf("limits: cultist chasing a target at distance 0: slope %d (dz %d over 1), zero divisors %d: %s\n",
        nSlope, pAt->z-pCult->z, gZeroDivisor, bChase ? "PASS" : "FAIL");
    return bPool && bXSprite && bScan && bChase ? 0 : 1;
}

/* ---- code units (D18) ---- */
static void PrintFamilies(const char *pzWhat, uint32_t nMask)
{
    printf(" %s", pzWhat);
    int n = 0;
    for (int i = 0; i < kAiFamilyCount; i++)
        if (nMask & (1u << i))
            printf("%s%s", n++ ? "," : " ", aiFamilyName(i));
    if (!n)
        printf(" -");
}

static void PrintUnits(uint32_t nMask)
{
    printf(" units");
    const char *done[kAiFamilyCount];
    int nDone = 0;
    for (int i = 0; i < kAiFamilyCount; i++)
    {
        if (!(nMask & (1u << i)))
            continue;
        const char *pzUnit = aiFamilyUnit(i);
        int j = 0;
        while (j < nDone && strcmp(done[j], pzUnit) != 0)
            j++;
        if (j == nDone)
        {
            printf("%s%s", nDone ? "," : " ", pzUnit);
            done[nDone++] = pzUnit;
        }
    }
    if (!nDone)
        printf(" -");
}

/* --units: the closure of every map (one process per map). */
static int RunUnits(void)
{
    static char names[128][16];
    host_open(pzData);
    int nMaps = host_map_names(names, 128), nFailed = 0;
    for (int m = 0; m < nMaps; m++)
    {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            game_init();
            game_map_t map;
            host_load_map(names[m], nPool, nGrowth, &map);
            game_map_start(&map);
            printf("units: %s", names[m]);
            PrintFamilies("families", gAiFamilies);
            PrintUnits(gAiFamilies);
            printf("\n");
            fflush(stdout);
            _exit(0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        {
            printf("units: %s: map start failed (status %d)\n", names[m], status);
            nFailed++;
        }
    }
    printf("units: %d maps, %d failed\n", nMaps, nFailed);
    return nFailed ? 1 : 0;
}

/* The oracle's play sessions (test/oracle/play.py): skill 4, god mode,
 * every weapon, full ammunition and armour at tick 0 and every 1,800
 * ticks, level exits ignored; the game applies them (game_session). */
#define SESSION_FLAGS (GAME_SESSION_GOD|GAME_SESSION_GIVE1800|GAME_SESSION_NOEXIT)

/* ---- the save stream (loadsave.c, b64/game.h) ---- */
#define MAXPIECES 16384
typedef struct { uint32_t off, size; } PIECE;
typedef struct { uint8_t *pBuffer; uint32_t nCapacity, nPos; int nPieces; PIECE *pieces; } SINK;
static uint8_t sinkBuffer[1u<<20];
static PIECE sinkPieces[MAXPIECES], firstPieces[MAXPIECES];
static int nFirstPieces, bFirstSaved;
static uint32_t nFirstTail;

/* game_save_sink's pieces, concatenated, with their offsets and sizes. */
static void RecordSink(const uint8_t *pBytes, uint32_t nCount, void *pCtx)
{
    SINK *s = (SINK *)pCtx;
    if (s->nPieces < MAXPIECES)
    {
        s->pieces[s->nPieces].off = s->nPos;
        s->pieces[s->nPieces].size = nCount;
    }
    s->nPieces++;
    if (s->nPos+nCount <= s->nCapacity)
        memcpy(s->pBuffer+s->nPos, pBytes, nCount);
    s->nPos += nCount;
}

static int WriteFile(const char *pzPath, const uint8_t *pBytes, uint32_t nBytes)
{
    FILE *f = fopen(pzPath, "wb");
    if (!f || fwrite(pBytes, 1, nBytes, f) != nBytes || fclose(f) != 0)
    {
        fprintf(stderr, "cannot write %s\n", pzPath);
        return 0;
    }
    return 1;
}

/* --save-dump: the stream at this point into OUT/<map>-t<tick>.sav, with
 * three checks: game_save_sink's pieces concatenated are game_save's bytes;
 * the part before the variable tail (gSaveTailOffset) is the same pieces at
 * the same offsets as in the first dump; and saving left the state hash
 * alone. Then the save's tables (SaveCheckTables) and a load of the stream
 * with its free records zeroed (SaveCheckZeroLoad). With -v the first
 * dump's pieces are listed. */
static int SaveDump(int nTick)
{
    char path[1024];
    uint64_t h0 = game_state_hash();
    uint32_t nBytes = game_save(saveBuffer, sizeof(saveBuffer));
    if (nBytes > sizeof(saveBuffer))
    { fprintf(stderr, "save: needs %u bytes\n", (unsigned)nBytes); return 0; }
    uint32_t nTail = gSaveTailOffset;
    SINK s = { sinkBuffer, sizeof(sinkBuffer), 0, 0, sinkPieces };
    uint32_t nSink = game_save_sink(RecordSink, &s);
    int bSink = nSink == nBytes && s.nPos == nBytes && s.nPieces <= MAXPIECES && gSaveTailOffset == nTail
        && !memcmp(sinkBuffer, saveBuffer, nBytes);
    int nFixed = 0;
    while (nFixed < s.nPieces && sinkPieces[nFixed].off < nTail)
        nFixed++;
    int bLayout = 1;
    if (!bFirstSaved)
    {
        bFirstSaved = 1;
        nFirstTail = nTail;
        nFirstPieces = nFixed;
        memcpy(firstPieces, sinkPieces, sizeof(PIECE)*(size_t)nFixed);
        if (host_verbose)
            for (int i = 0; i < s.nPieces; i++)
                printf("save: piece %d offset %u size %u\n", i, (unsigned)sinkPieces[i].off, (unsigned)sinkPieces[i].size);
    }
    else
        bLayout = nTail == nFirstTail && nFixed == nFirstPieces && !memcmp(firstPieces, sinkPieces, sizeof(PIECE)*(size_t)nFixed);
    int bHash = game_state_hash() == h0;
    snprintf(path, sizeof(path), "%s/%s-t%d.sav", pzSaveDir, pzMap, nTick);
    if (!WriteFile(path, saveBuffer, nBytes))
        return 0;
    printf("save: %s tick %d: %u bytes, %d pieces, variable tail at offset %u (%u bytes, %u events); sink = game_save: %s; "
        "fixed part (%d pieces) as the first dump's: %s; state hash unchanged: %s\n", pzMap, nTick, (unsigned)nBytes, s.nPieces,
        (unsigned)nTail, (unsigned)(nBytes-nTail), (unsigned)evQueueCount(), bSink ? "PASS" : "FAIL", nFixed,
        bLayout ? "PASS" : "FAIL", bHash ? "PASS" : "FAIL");
    int bTables = SaveCheckTables(pzMap, nTick, saveBuffer, nBytes);
    int bZero = SaveCheckZeroLoad(saveBuffer, nBytes, h0, NULL, NULL, NULL);
    printf("save: %s tick %d: the stream with its free records zeroed loads to the same state hash: %s\n", pzMap, nTick,
        bZero ? "PASS" : "FAIL");
    return bSink && bLayout && bHash && bTables && bZero;
}

static int TickListed(const char *p, int nTick)
{
    while (p && *p)
    {
        if (atoi(p) == nTick)
            return 1;
        p = strchr(p, ',');
        if (p)
            p++;
    }
    return 0;
}

/* --play INPUT [--map M] [--ticks N] [--drop FAMILY]: the input on the map
 * as an oracle play session, with the unit guard on from map start: any
 * entry into a family outside the map's closure stops the run (exit 4)
 * naming the unit. --drop takes a family out of the closure after map
 * start (negative control). --drop-unit UNIT (any run): eng_code_run runs
 * the transient unit without loading it, which the guard must stop (exit 4,
 * negative control; test/host.c). */
static int RunPlay(void)
{
    /* With --save-dump an input that is not an oracle play session's
     * (play-*.txt), e.g. the E1M1 trace runs' e1m1-*.txt, runs with the
     * trace runs' settings: game_init's options (skill 2), no gifts. */
    const char *pzBase = strrchr(pzPlay, '/');
    pzBase = pzBase ? pzBase+1 : pzPlay;
    int bSession = !pzSaveDir || !strncmp(pzBase, "play-", 5);
    host_open(pzData);
    game_init();
    if (bSession)
        game_session(4, SESSION_FLAGS);
    if (pzSaveDir)
        printf("play: %s settings\n", bSession ? "play session (skill 4, gifts at ticks 1, 1801, ...)" : "trace run (skill 2, no gifts)");
    game_map_t map;
    host_load_map(pzMap, nPool, nGrowth, &map);
    host_guard_active = 1;
    host_guard_entered = 0;
    game_map_start(&map);
    if (pzDrop)
    {
        int i = 0;
        while (i < kAiFamilyCount && strcmp(aiFamilyName(i), pzDrop) != 0)
            i++;
        if (i == kAiFamilyCount)
        { fprintf(stderr, "no family %s\n", pzDrop); return 2; }
        gAiFamilies &= ~(1u << i);
    }
    INPUT *in = ReadInput(pzPlay, nPlayTicks);
    int nStops = 0, bSaves = 1;
    if (pzSaveDir)
        bSaves &= SaveDump(0);
    for (int nTick = 1; nTick <= nPlayTicks; nTick++)
    {
        game_input_t gi;
        ToGameInput(&in[nTick], &gi);
        game_tick(&gi, 1);
        game_stop_t stop;
        game_stop_info(&stop);
        if (stop.reason != GAME_STOP_NONE)
            nStops++; /* level exits ignored */
        if (pzSaveDir && TickListed(pzSaveTicks, nTick))
            bSaves &= SaveDump(nTick);
        SaveCheckXCount(pzMap, nTick);
    }
    nStops += gSessionExitTicks;
    printf("play: %s %s: %d ticks, %d level-stop ticks ignored, player health %d", pzMap, pzPlay, nPlayTicks, nStops,
        gPlayer[0].pXSprite ? gPlayer[0].pXSprite->health : -1);
    PrintFamilies("closure", gAiFamilies);
    PrintFamilies("entered", host_guard_entered);
    printf("; guard PASS\n");
    printf("play: extension records reused: %d (peak %d of %d); effects freed for a full pool: %d; zero-vector scans: %d; zero divisors: %d\n",
        gXSpriteRecycled, gXSpritePeak, kMaxXSprites-1, gEffectsReused, gHitscanZeroVector, gZeroDivisor);
    if (pzSaveDir)
        printf("save: %s: %s\n", pzMap, bSaves ? "PASS" : "FAIL");
    int bXCount = SaveCheckXCountReport(pzMap);
    return bSaves && bXCount ? 0 : 1;
}

/* ---- --new-game OUT: game_new (b64/game.h) ---- */
#define NEWGAME_EPISODE 0
#define NEWGAME_SKILL 3

static int NewGameStart(const char *pzName)
{
    game_new(NEWGAME_EPISODE, NEWGAME_SKILL);
    game_map_t map;
    host_load_map(pzName, nPool, nGrowth, &map);
    game_map_start(&map);
    return gGameOptions.nDifficulty == NEWGAME_SKILL && gSkill == NEWGAME_SKILL && !(gGameOptions.uGameFlags&kGameFlagContinuing);
}

/* The level played to its end with a player to carry (the --exit check's
 * harness steps: every weapon, full ammunition, armour, 77 health), the
 * end sent through the exit channel; *pStop names the next map. */
static int NewGamePlayToEnd(game_stop_t *pStop)
{
    PLAYER *p = &gPlayer[0];
    for (int i = 0; i < kWeaponMax; i++)
        p->hasWeapon[i] = 1;
    for (int i = 0; i < 12; i++)
        p->ammoCount[i] = gAmmoInfo[i].max;
    p->armor[0] = 50<<4;
    p->pXSprite->health = 77<<4;
    game_input_t gi;
    for (int i = 0; i < 90; i++)
    {
        memset(&gi, 0, sizeof(gi));
        gi.weapon = (uint8_t)(i == 0 ? kWeaponShotgun : 0);
        game_tick(&gi, 1);
    }
    evSend(p->nSprite, OBJ_SPRITE, kChannelLevelExitNormal, kCmdOn, p->nSprite);
    memset(&gi, 0, sizeof(gi));
    game_tick(&gi, 1);
    game_stop_info(pStop);
    return pStop->reason == GAME_STOP_EXIT_NORMAL;
}

static int NewGameSave(const char *pzPath)
{
    uint32_t nBytes = game_save(saveBuffer, sizeof(saveBuffer));
    return nBytes <= sizeof(saveBuffer) && WriteFile(pzPath, saveBuffer, nBytes);
}

/* The front end's level table and skills (b64/game.h), one line each. */
static void NewGameTable(void)
{
    for (int e = 0; e < game_episode_count(); e++)
    {
        printf("new game: episode %d \"%s\" first map %s, %d levels:", e, game_episode_title(e), game_episode_first_map(e),
            game_level_count(e));
        for (int l = 0; l < game_level_count(e); l++)
            printf(" %s \"%s\"", game_level_map(e, l), game_level_title(e, l));
        printf("\n");
    }
    printf("new game: %d skills:", game_skill_count());
    for (int s = 0; s < game_skill_count(); s++)
        printf(" \"%s\"", game_skill_name(s));
    printf("\n");
}

/* -1: both files hold the same bytes; else the first differing offset. */
static long NewGameCompare(const char *pzA, const char *pzB, long *pnBytes)
{
    long nA, nB;
    uint8_t *a = ReadAll(pzA, &nA), *b = ReadAll(pzB, &nB);
    long i = 0;
    while (i < nA && i < nB && a[i] == b[i])
        i++;
    *pnBytes = nA;
    free(a);
    free(b);
    return nA == nB && i == nA ? -1 : i;
}

typedef enum { kNewAfterEnd, kNewCarried, kNewFresh, kNewFreshNext, kNewCryptic } NEWRUN;

static int TextEqual(const char *pzText, const char *pzExpect)
{
    return pzText && !strcmp(pzText, pzExpect);
}

/* The front end's map name as the host's file name (upper case). */
static void NewGameLoadFirst(int nEpisode)
{
    char name[16];
    const char *pzMap = game_episode_first_map(nEpisode);
    int i = 0;
    for (; pzMap[i] && i < 15; i++)
        name[i] = pzMap[i] >= 'a' && pzMap[i] <= 'z' ? pzMap[i]-32 : pzMap[i];
    name[i] = 0;
    game_map_t map;
    host_load_map(name, nPool, nGrowth, &map);
    game_map_start(&map);
}

/* The front end's episodes run on from BLOOD.INI into CRYPTIC.INI: a new
 * game of the episode whose first map is CP01 starts it as CRYPTIC.INI's
 * episode 1 level 1; a new game of episode 0 then brings BLOOD.INI back. */
static int NewGameCryptic(void)
{
    int nEpisodes = game_episode_count(), nCryptic = -1;
    for (int e = 0; e < nEpisodes; e++)
        if (game_episode_first_map(e) && !strcmp(game_episode_first_map(e), "cp01"))
            nCryptic = e;
    int bPass = nEpisodes == 8 && nCryptic == 6 && !strcmp(game_episode_title(6), "Cryptic Passage")
        && !strcmp(game_episode_title(7), "Cryptic BloodBath") && game_level_count(6) == 10
        && !strcmp(game_level_map(6, 9), "cpsl") && !strcmp(game_level_title(6, 9), "Boggy Creek")
        && !strcmp(game_level_title(0, 0), "Cradle to Grave");
    printf("new game: %d episodes, CP01 first in episode %d (Cryptic Passage, 10 levels, Boggy Creek last; Cryptic BloodBath 7): %s\n",
        nEpisodes, nCryptic, bPass ? "PASS" : "FAIL");
    if (!bPass)
        return 0;
    game_new(nCryptic, NEWGAME_SKILL);
    NewGameLoadFirst(nCryptic);
    bPass = nINISelected == kIniCryptic && gGameOptions.nEpisode == 0 && gGameOptions.nLevel == 0 && TextEqual(levelGetTitle(), "Boat Docks")
        && game_episode_count() == 8 && !strcmp(game_level_map(0, 0), "e1m1");
    printf("new game: episode %d starts CP01 as CRYPTIC.INI episode 1 level 1 (Boat Docks), the list unchanged: %s\n", nCryptic,
        bPass ? "PASS" : "FAIL");
    if (!bPass)
        return 0;
    game_new(0, NEWGAME_SKILL);
    NewGameLoadFirst(0);
    bPass = nINISelected == kIniBlood && gGameOptions.nEpisode == 0 && gGameOptions.nLevel == 0 && TextEqual(levelGetTitle(), "Cradle to Grave");
    printf("new game: episode 0 after it starts E1M1 as BLOOD.INI episode 1 level 1: %s\n", bPass ? "PASS" : "FAIL");
    return bPass;
}

/* One boot per run, every map start after game_new(0, 3) but the carried
 * one. AfterEnd: M played to its end (its next map N in pzNextOut), N
 * started, then M started again. Carried: M played to its end, N started
 * without game_new (the player carried: the positive control). Fresh: M
 * started. FreshNext: N started. */
static int NewGameRun(NEWRUN nRun, const char *pzNext, char *pzNextOut)
{
    char path[1024];
    game_stop_t stop;
    game_init();
    switch (nRun)
    {
    case kNewAfterEnd:
    {
        if (!NewGameStart(pzMap) || !NewGamePlayToEnd(&stop))
            return 0;
        game_level_stats_t stats;
        game_level_stats(&stats);
        printf("new game: %s end: kills %d of %d, secrets %d of %d, super secrets %d, time %d ticks, par %d\n", pzMap,
            stats.kills, stats.total_kills, stats.secrets, stats.total_secrets, stats.super_secrets, stats.time_ticks,
            stats.par_ticks);
        memcpy(pzNextOut, stop.next_map, sizeof(stop.next_map));
        snprintf(path, sizeof(path), "%s/new-%s-after-end.sav", pzNewGameDir, stop.next_map);
        if (!NewGameStart(stop.next_map) || !NewGameSave(path))
            return 0;
        snprintf(path, sizeof(path), "%s/new-%s-again.sav", pzNewGameDir, pzMap);
        return NewGameStart(pzMap) && NewGameSave(path);
    }
    case kNewCarried:
    {
        if (!NewGameStart(pzMap) || !NewGamePlayToEnd(&stop))
            return 0;
        game_map_t map;
        host_load_map(stop.next_map, nPool, nGrowth, &map);
        game_map_start(&map);
        snprintf(path, sizeof(path), "%s/new-%s-carried.sav", pzNewGameDir, stop.next_map);
        return gPlayer[0].pXSprite->health == 77<<4 && NewGameSave(path);
    }
    case kNewFresh:
        NewGameTable();
        snprintf(path, sizeof(path), "%s/new-%s-fresh.sav", pzNewGameDir, pzMap);
        return NewGameStart(pzMap) && NewGameSave(path);
    case kNewFreshNext:
        snprintf(path, sizeof(path), "%s/new-%s-fresh.sav", pzNewGameDir, pzNext);
        return NewGameStart(pzNext) && NewGameSave(path);
    case kNewCryptic:
        return NewGameCryptic();
    }
    return 0;
}

static int NewGameCheck(const char *pzA, const char *pzB, int bEqual, const char *pzWhat)
{
    char a[1024], b[1024];
    long nBytes;
    snprintf(a, sizeof(a), "%s/%s.sav", pzNewGameDir, pzA);
    snprintf(b, sizeof(b), "%s/%s.sav", pzNewGameDir, pzB);
    long nAt = NewGameCompare(a, b, &nBytes);
    int bPass = (nAt < 0) == bEqual;
    if (nAt < 0)
        printf("new game: %s: %s and %s: %ld bytes, equal: %s\n", pzWhat, pzA, pzB, nBytes, bPass ? "PASS" : "FAIL");
    else
        printf("new game: %s: %s and %s differ from offset %ld: %s\n", pzWhat, pzA, pzB, nAt, bPass ? "PASS" : "FAIL");
    return bPass;
}

/* --new-game OUT: game_new(0, 3) then map start gives the same stream on
 * every boot, and after a level end with a player to carry. */
static int RunNewGame(void)
{
    char pzNext[16] = "";
    int pipefd[2];
    host_open(pzData);
    if (pipe(pipefd) != 0)
        return 2;
    const NEWRUN runs[] = { kNewAfterEnd, kNewCarried, kNewFresh, kNewFreshNext, kNewCryptic };
    for (unsigned r = 0; r < sizeof(runs)/sizeof(runs[0]); r++)
    {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            char next[16] = "";
            int bOk = NewGameRun(runs[r], pzNext, next);
            if (runs[r] == kNewAfterEnd && write(pipefd[1], next, sizeof(next)) != (ssize_t)sizeof(next))
                bOk = 0;
            fflush(stdout);
            _exit(bOk ? 0 : 1);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        {
            printf("new game: run %u failed (status %d): FAIL\n", r, status);
            return 1;
        }
        if (runs[r] == kNewAfterEnd && read(pipefd[0], pzNext, sizeof(pzNext)) != (ssize_t)sizeof(pzNext))
            return 2;
    }
    char fresh[32], again[32], freshNext[32], afterEnd[32], carried[32];
    snprintf(fresh, sizeof(fresh), "new-%s-fresh", pzMap);
    snprintf(again, sizeof(again), "new-%s-again", pzMap);
    snprintf(freshNext, sizeof(freshNext), "new-%s-fresh", pzNext);
    snprintf(afterEnd, sizeof(afterEnd), "new-%s-after-end", pzNext);
    snprintf(carried, sizeof(carried), "new-%s-carried", pzNext);
    int bPass = NewGameCheck(fresh, again, 1, "map start on a fresh boot and after a played game");
    bPass &= NewGameCheck(freshNext, afterEnd, 1, "map start on a fresh boot and after a level end with a carried player");
    bPass &= NewGameCheck(freshNext, carried, 0, "positive control: the carried player without game_new");
    printf("new game: %s\n", bPass ? "PASS" : "FAIL");
    return bPass ? 0 : 1;
}

/* Every difference between two full states, one line each: player fields,
 * generators, sprites (one line per sprite with all its differing fields),
 * live count, sectors, walls. At most nMax lines are printed, each after
 * pzWhat; the first difference is also written to pzFirst. Returns the
 * number of differing items. */
typedef struct { const char *pzWhat; int nMax, nDiff; char *pzFirst; size_t nFirstSize; } DIFFS;

static void Report(DIFFS *d, const char *msg)
{
    if (!d->nDiff && d->pzFirst)
        snprintf(d->pzFirst, d->nFirstSize, "%s", msg);
    if (d->nDiff < d->nMax)
        printf("%s%s\n", d->pzWhat, msg);
    d->nDiff++;
}

static int CompareAll(const STATE *a, const STATE *b, const char *pzA, const char *pzB, const char *pzWhat, int nMax,
    char *pzFirst, size_t nFirstSize)
{
    char msg[1024];
    DIFFS d = { pzWhat, nMax, 0, pzFirst, nFirstSize };
#define REPORT() Report(&d, msg)
    for (int i = 0; i < NP*nTracePlayers; i++)
        if (a->h.player[i] != b->h.player[i])
        {
            snprintf(msg, sizeof(msg), "player %d %s: %s %d %s %d", i/NP, playerNames[i%NP], pzA, a->h.player[i], pzB, b->h.player[i]);
            REPORT();
        }
    if (a->h.wrand != b->h.wrand)
    {
        snprintf(msg, sizeof(msg), "wrand state: %s %u %s %u", pzA, a->h.wrand, pzB, b->h.wrand);
        REPORT();
    }
    if (a->h.krand != b->h.krand)
    {
        snprintf(msg, sizeof(msg), "randomseed: %s %d %s %d", pzA, a->h.krand, pzB, b->h.krand);
        REPORT();
    }
    for (int i = 0; i < a->nSprites; i++)
    {
        if (a->live[i] != b->live[i])
        {
            const uint8_t *k = a->live[i] ? a->blocks+i*BLOCK : b->blocks+i*BLOCK;
            snprintf(msg, sizeof(msg), "sprite %d (type %d, statnum %d, picnum %d): live in the %s only", i, FieldValue(k, 20),
                FieldValue(k, 14), FieldValue(k, 4), a->live[i] ? pzA : pzB);
            REPORT();
            continue;
        }
        if (!a->live[i])
            continue;
        const uint8_t *pa = a->blocks+i*BLOCK, *pb = b->blocks+i*BLOCK;
        size_t nLen = 0;
        for (unsigned k = 0; k < sizeof(blockFields)/sizeof(blockFields[0]) && nLen < sizeof(msg)-64; k++)
        {
            if (FieldValue(pa, k) == FieldValue(pb, k))
                continue;
            if (!nLen)
                nLen = (size_t)snprintf(msg, sizeof(msg), "sprite %d (type %d, statnum %d, picnum %d):", i, FieldValue(pb, 20),
                    FieldValue(pb, 14), FieldValue(pb, 4));
            nLen += (size_t)snprintf(msg+nLen, sizeof(msg)-nLen, " %s %s %d %s %d;", blockFields[k].name, pzA, FieldValue(pa, k),
                pzB, FieldValue(pb, k));
        }
        if (nLen)
            REPORT();
    }
    if (a->h.live != b->h.live)
    {
        snprintf(msg, sizeof(msg), "live sprites: %s %d %s %d", pzA, a->h.live, pzB, b->h.live);
        REPORT();
    }
    for (int i = 0; i < a->nSectors; i++)
        if (memcmp(&a->sect[i], &b->sect[i], sizeof(SECT)))
        {
            snprintf(msg, sizeof(msg), "sector %d ceilingz floorz ceilingheinum floorheinum: %s %d %d %d %d %s %d %d %d %d", i,
                pzA, a->sect[i].c, a->sect[i].f, a->sect[i].ch, a->sect[i].fh, pzB, b->sect[i].c, b->sect[i].f, b->sect[i].ch, b->sect[i].fh);
            REPORT();
        }
    for (int i = 0; i < a->nWalls; i++)
        if (a->wall[i].x != b->wall[i].x || a->wall[i].y != b->wall[i].y)
        {
            snprintf(msg, sizeof(msg), "wall %d point: %s %d,%d %s %d,%d", i, pzA, a->wall[i].x, a->wall[i].y, pzB, b->wall[i].x, b->wall[i].y);
            REPORT();
        }
#undef REPORT
    if (nMax > 0 && d.nDiff > nMax)
        printf("%s... %d differences in all\n", pzWhat, d.nDiff);
    return d.nDiff;
}

/* --long MAP SESSION: one of the oracle's play sessions (oracle-fixtures.md
 * section 12, applied by game_session: skill 4, the gifts after map start, before
 * the tick-0 record, and again before ticks 1801, 3601, ... (the oracle's
 * record 1800 holds spent ammunition, its record 0 the full gifts), level
 * exits counted and ignored; input/play-MAP-sSESSION.txt) with the state
 * hash of section 8.4 compared after map start and after every tick with
 * trace/MAP/play-sSESSION.hashes. The port's full state is compared field
 * by field with every key record (section 13) on the way, so a key record's
 * hash and its fields must agree. At the first tick whose hash differs the
 * run continues to the next key record at or after it and prints every
 * difference there; with -v also what the port changed in the first
 * differing tick. The last line is the session's summary. */

/* --mp-session NAME (with --long's machinery): one of the oracle's
 * multiplayer sessions (fixtures/mp/README, manifest/mp.json): files
 * mp/NAME/mp.hashes, mp.k300 (NP fields per player in each record) and
 * input-pN.txt; 3,000 ticks, skill 2, level exits ignored. The name gives
 * the map and the game: MAP-coopN co-op with monsters, MAP-dmN BloodBath
 * and MAP-teams4 teams, both with weapons 2 and items 1 (the manifest's
 * netopts: respawn 0, friendly fire 1, keys 0). */
static const char *pzMpSession;

static int MpSessionMatch(game_match_t *m, char *pzUpper, size_t nUpper)
{
    /* MAP-KIND[N][-suffix]: map names have no '-' (e.g. bb1-dm4-gibs). */
    const char *pDash = strchr(pzMpSession, '-');
    if (!pDash || (size_t)(pDash-pzMpSession) >= nUpper)
        return 0;
    size_t n = (size_t)(pDash-pzMpSession);
    for (size_t i = 0; i < n; i++)
        pzUpper[i] = (char)(pzMpSession[i] >= 'a' && pzMpSession[i] <= 'z' ? pzMpSession[i]-32 : pzMpSession[i]);
    pzUpper[n] = 0;
    memset(m, 0, sizeof(*m));
    m->skill = 2;
    m->friendly_fire = 1;
    const char *pKind = pDash+1;
    if (!strncmp(pKind, "coop", 4))
        m->mode = GAME_MODE_COOP, m->monsters = 1, m->players = atoi(pKind+4);
    else if (!strncmp(pKind, "dm", 2))
        m->mode = GAME_MODE_BLOODBATH, m->weapons = 2, m->items = 1, m->players = atoi(pKind+2);
    else if (!strncmp(pKind, "teams", 5))
        m->mode = GAME_MODE_TEAMS, m->weapons = 2, m->items = 1, m->players = atoi(pKind+5);
    else
        return 0;
    return m->players >= 2 && m->players <= GAME_PLAYERS_MAX;
}

/* The -gibs sessions' gifts (section 17): every player gets every weapon
 * with full ammunition and full armour (the game's own cheats, no god
 * mode) at tick 0 and again after every 300 ticks: before ticks 1, 301,
 * 601, ... (the tick-0 record holds no gift). */
static void MpGiveAll(void)
{
    for (int p = connecthead; p >= 0; p = connectpoint2[p])
    {
        PLAYER *pPlayer = &gPlayer[p];
        for (int i = 0; i < kWeaponMax; i++)
            pPlayer->hasWeapon[i] = 1;
        for (int i = 0; i < 12; i++)
            pPlayer->ammoCount[i] = gAmmoInfo[i].max;
        for (int i = 0; i < 3; i++)
            pPlayer->armor[i] = 3200;
    }
}

/* One tick of RunLong's session: the gifts, then every player's input. */
static INPUT *const *pNetInputs;

static void LongTick(INPUT *const *inputs, int k, int nGiveEvery)
{
    if (nGiveEvery && (k-1) % nGiveEvery == 0)
        MpGiveAll();
    game_input_t gi[GAME_PLAYERS_MAX];
    for (int p = 0; p < nTracePlayers; p++)
        ToGameInput(&inputs[p][k], &gi[p]);
    if (bPredict)
        PredictBefore(gi, nTracePlayers);
    game_tick(gi, nTracePlayers);
    if (bPredict)
        PredictAfter();
    if (bNetRecords)
        NetRecordsTick();
}

static void NetInputOf(int k, game_input_t *gi)
{
    for (int p = 0; p < nTracePlayers; p++)
        ToGameInput(&pNetInputs[p][k], &gi[p]);
}

/* --save-tables T1,T2,...: at those ticks of a --long or --camp session,
 * game_save's stream against game_save_tables (SaveCheckTables); then that
 * stream with its free records zeroed is loaded in a child process, which
 * plays on for 600 ticks (the spec's proof: build-world.md "Free slots and
 * saved games"), to the next listed tick or to the end: its state hash
 * there must be the uninterrupted run's. */
static const char *pzTableTicks;
typedef struct { INPUT *const *inputs; int nFrom, nTo, nGiveEvery; } LONGRUN;

static uint64_t LongRunOn(void *pCtx)
{
    const LONGRUN *pRun = (const LONGRUN *)pCtx;
    for (int k = pRun->nFrom; k <= pRun->nTo; k++)
        LongTick(pRun->inputs, k, pRun->nGiveEvery);
    return game_state_hash();
}

static int RunLong(void)
{
    char path[1024], upper[32], first[1024], zName[48], zFile[32];
    long n;
    int i;
    game_match_t match;
    if (pzMpSession)
    {
        if (!MpSessionMatch(&match, upper, sizeof(upper)))
        { fprintf(stderr, "%s: not a session name MAP-coopN, MAP-dmN or MAP-teamsN\n", pzMpSession); return 2; }
        nTracePlayers = match.players;
        snprintf(zName, sizeof(zName), "%s", pzMpSession);
    }
    else
    {
        for (i = 0; pzLongMap[i] && i < 31; i++) upper[i] = (char)(pzLongMap[i] >= 'a' && pzLongMap[i] <= 'z' ? pzLongMap[i]-32 : pzLongMap[i]);
        upper[i] = 0;
    }
    /* Session 0: the campaign run (--camp; files camp.*, input/camp-MAP.txt). */
    if (pzMpSession)
        ;
    else if (nLongSession > 0)
    {
        snprintf(zName, sizeof(zName), "%s s%d", pzLongMap, nLongSession);
        snprintf(zFile, sizeof(zFile), "play-s%d", nLongSession);
    }
    else
    {
        snprintf(zName, sizeof(zName), "%s camp", pzLongMap);
        snprintf(zFile, sizeof(zFile), "camp");
    }
    if (pzMpSession)
        snprintf(path, sizeof(path), "%s/mp/%s/mp.hashes", pzFixtures, pzMpSession);
    else
        snprintf(path, sizeof(path), "%s/trace/%s/%s.hashes", pzFixtures, pzLongMap, zFile);
    char *text = (char *)ReadAll(path, &n);
    uint64_t *hashes = malloc(sizeof(uint64_t)*(size_t)(n/19+1));
    int nRecords = 0;
    for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n"))
    {
        int t;
        unsigned long long h;
        if (sscanf(line, "%d %16llx", &t, &h) != 2 || t != nRecords || nRecords > n/19)
        { fprintf(stderr, "%s: bad line %d: %s\n", path, nRecords, line); return 2; }
        hashes[nRecords++] = h;
    }
    free(text);
    if (pzMpSession)
        snprintf(path, sizeof(path), "%s/mp/%s/mp.k300", pzFixtures, pzMpSession);
    else
        snprintf(path, sizeof(path), "%s/trace/%s/%s.k300", pzFixtures, pzLongMap, zFile);
    uint8_t *kb = ReadAll(path, &n);
    if (n < 32 || memcmp(kb, "B64K", 4) || le32(kb+4) != 1 || le32(kb+16) != (uint32_t)(NP*nTracePlayers) || le32(kb+20) != BLOCK)
    { fprintf(stderr, "%s: not a version-1 key record file\n", path); return 2; }
    int nSectors = (int)le32(kb+8), nWalls = (int)le32(kb+12), nKeys = (int)le32(kb+24), nInterval = (int)le32(kb+28);
    if (nInterval <= 0 || (nKeys-1)*nInterval >= nRecords)
    { fprintf(stderr, "%s: %d records every %d ticks for %d hashes\n", path, nKeys, nInterval, nRecords); return 2; }
    INPUT *inputs[GAME_PLAYERS_MAX];
    for (int p = 0; p < nTracePlayers; p++)
    {
        if (pzMpSession)
            snprintf(path, sizeof(path), "%s/mp/%s/input-p%d.txt", pzFixtures, pzMpSession, p);
        else if (nLongSession > 0)
            snprintf(path, sizeof(path), "%s/input/play-%s-s%d.txt", pzFixtures, pzLongMap, nLongSession);
        else
            snprintf(path, sizeof(path), "%s/input/camp-%s.txt", pzFixtures, pzLongMap);
        inputs[p] = ReadInput(path, nRecords-1);
    }
    INPUT *in = inputs[0];
    if (bNegative)
    {
        /* Negative control: the same script one tick late must be caught
         * (in a match the last player's). */
        INPUT *pLate = inputs[nTracePlayers-1];
        memmove(pLate+2, pLate+1, (size_t)(nRecords-2)*sizeof(INPUT));
        memset(pLate+1, 0, sizeof(INPUT));
    }

    game_match_t thinMatch;
    if (pzMpSession)
        thinMatch = match;
    else
    {
        memset(&thinMatch, 0, sizeof(thinMatch));
        thinMatch.players = 1;
        thinMatch.skill = 4;
    }
    int nCode = 0;
    host_open(pzData);
    game_init();
    if (bNetReset && !NetReset(zName, upper, nPool, nGrowth, &thinMatch))
        nCode = 1;
    if (pzMpSession)
    {
        game_new_match(&match);
        game_session(2, GAME_SESSION_NOEXIT);
    }
    else
        game_session(4, SESSION_FLAGS);
    game_map_t map;
    host_load_map(upper, nPool, nGrowth, &map);
    game_map_start(&map);
    const int nGiveEvery = pzMpSession && strstr(pzMpSession, "-gibs") ? 300 : 0;
    if (bNetReset && !NetResetMapRow(zName))
        nCode = 1;
    if (numsectors != nSectors || numwalls != nWalls)
    { fprintf(stderr, "%s: map has %d/%d sectors/walls, key records %d/%d\n", zName, numsectors, numwalls, nSectors, nWalls); return 2; }
    printf("%s: map %s pool %d, xsprite table %d (file %u + growth %d), %d hashes, %d key records every %d ticks\n",
        zName, upper, (int)build_spritepool, kMaxXSprites, (unsigned)map.xsprite_count, nGrowth, nRecords,
        nKeys, nInterval);
    /* --game-hashes FILE: game_state_hash after map start and after every
     * tick, as the engine's trace mode logs it (test/run/trace-compare.py). */
    FILE *pGameHashes = pzGameHashes ? fopen(pzGameHashes, "w") : NULL;
    if (pzGameHashes && !pGameHashes)
    { fprintf(stderr, "cannot write %s\n", pzGameHashes); return 2; }

    STATE ora, port[2];
    StateInit(&ora, kMaxSpritesRef, nSectors, nWalls);
    StateInit(&port[0], kMaxSpritesRef, nSectors, nWalls);
    StateInit(&port[1], kMaxSpritesRef, nSectors, nWalls);
    long koff = 32;
    int nKey = 0, nFirst = -1, nStops = 0, nGibTick = 0;
    int nTableChecks = 0, nTableFails = 0, nZeroFrom = -1, nZeroTo = -1;
    uint64_t hZeroAfter = 0;
    first[0] = 0;
    pNetInputs = inputs;
    if (bNetSlots && pzMpSession && !NetSlotsAtStart(nTracePlayers, NetInputOf))
        nCode = 1;
    for (int k = 0; k < nRecords; k++)
    {
        if (k > 0)
        {
            LongTick(inputs, k, nGiveEvery);
            game_stop_t stop;
            game_stop_info(&stop);
            if (stop.reason != GAME_STOP_NONE)
                nStops++; /* level exits ignored */
            if (gGibsRecycled > 0 && nFirst < 0)
            {
                printf("%s: a gib piece was recycled in tick %d (%d so far): comparison ends there\n", zName, k, gGibsRecycled);
                nGibTick = k;
                break;
            }
            if (bNetThin && k % 250 == 100)
                NetThinSample(k, upper, nPool, nGrowth, &thinMatch);
            if (bNetLinks && k == 100 && !NetLinks(zName, k, upper, nPool, nGrowth, &thinMatch))
                nCode = 1;
            if (bNetMixed && k == 100 && !NetMixed(zName, k, upper, nPool, nGrowth, &thinMatch))
                nCode = 1;
            if (bNetBodies && pzMpSession && k == 100 && !NetBodies(zName, k, upper, nPool, nGrowth, &thinMatch))
                nCode = 1;
            if (bNetSlots && pzMpSession && k == 1000 && !NetSlots(k+1, nTracePlayers, NetInputOf))
                nCode = 1;
        }
        if (bNetAlive && pzMpSession)
            NetAliveTick();
        SaveCheckXCount(zName, k);
        if (k == nZeroTo)
        {
            int bOn = game_state_hash() == hZeroAfter;
            printf("%s: ticks %d..%d played on from the zeroed load: state hash %s the run's: %s\n", zName, nZeroFrom+1, k,
                bOn ? "equal to" : "differs from", bOn ? "PASS" : "FAIL");
            nTableFails += !bOn;
        }
        if (TickListed(pzTableTicks, k))
        {
            uint64_t h0 = game_state_hash();
            uint32_t nBytes = game_save(saveBuffer, sizeof(saveBuffer));
            int bSave = nBytes <= sizeof(saveBuffer) && game_state_hash() == h0;
            int bTables = bSave && SaveCheckTables(zName, k, saveBuffer, nBytes);
            LONGRUN run = { inputs, k+1, k+600 < nRecords-1 ? k+600 : nRecords-1, nGiveEvery };
            for (int j = k+1; j < run.nTo; j++)
                if (TickListed(pzTableTicks, j))
                    run.nTo = j;
            int bZero = bSave && SaveCheckZeroLoad(saveBuffer, nBytes, h0, LongRunOn, &run, &hZeroAfter);
            printf("%s: tick %d: %u bytes saved, state hash kept: %s; the stream with its free records zeroed loads to the same state hash: %s\n",
                zName, k, (unsigned)nBytes, bSave ? "PASS" : "FAIL", bZero ? "PASS" : "FAIL");
            nTableChecks++;
            nTableFails += !bTables || !bZero;
            nZeroFrom = k;
            nZeroTo = bZero && run.nTo > k ? run.nTo : -1;
        }
        STATE *cur = &port[k&1], *prev = &port[(k&1)^1];
        Capture(cur, k, k > 0 ? &in[k] : NULL);
        uint64_t h = StateHash(cur);
        if (pGameHashes)
        {
            uint64_t g = game_state_hash();
            fprintf(pGameHashes, "tick %d %08lx%08lx\n", k, (unsigned long)(uint32_t)(g>>32), (unsigned long)(uint32_t)g);
        }
        if (bViewBetween)
        {
            uint64_t g0 = game_state_hash();
            int nShades = 0;
            for (int i = 0; i < numsectors; i++)
                nShades += sector[i].floorshade + sector[i].ceilingshade;
            game_view_t v;
            game_view(0, GAME_LAYOUT_FULL, &v);
            for (int i = 0; i < numsectors; i++)
                nShades -= sector[i].floorshade + sector[i].ceilingshade;
            if (nShades)
                nViewLit++; /* the lighting is in the tables while the frame draws */
            if (game_state_hash() != g0)
                nViewHashDiffs++;
        }
        int bKey = nKey < nKeys && k == nKey*nInterval;
        if (bKey)
        {
            memset(ora.live, 0, ora.nSprites);
            koff = ApplyRecord(&ora, kb, koff);
            nKey++;
            if (ora.h.tick != k || StateHash(&ora) != ora.h.hash || ora.h.hash != hashes[k])
            {
                fprintf(stderr, "%s: key record at tick %d (tick field %d) does not hash to its stored value and the .hashes line\n",
                    zName, k, ora.h.tick);
                return 2;
            }
        }
        if (nFirst < 0 && h != hashes[k])
        {
            nFirst = k;
            printf("%s: first difference at tick %d: hash port %016llx oracle %016llx\n", zName, k,
                (unsigned long long)h, (unsigned long long)hashes[k]);
            if (k > 0 && host_verbose)
            {
                printf("%s: what the port changed in tick %d:\n", zName, k);
                CompareAll(cur, prev, "after", "before", "  ", 60, NULL, 0);
            }
        }
        if (bKey)
        {
            char at[1024];
            int bPrint = nFirst >= 0;
            if (bPrint)
                printf("%s: key record at tick %d, port against oracle:\n", zName, k);
            int nDiff = CompareAll(cur, &ora, "port", "oracle", "  ", bPrint ? 40 : 0, at, sizeof(at));
            if ((nDiff != 0) != (h != hashes[k]))
            {
                fprintf(stderr, "%s: at key tick %d the hash says %s and the fields say %d differences\n", zName, k,
                    h != hashes[k] ? "different" : "equal", nDiff);
                return 2;
            }
            if (bPrint)
            {
                if (k > nFirst)
                    snprintf(first, sizeof(first), "%.900s (key record %d)", at, k);
                else
                    snprintf(first, sizeof(first), "%.1000s", at);
                nCode = 1;
                break;
            }
        }
    }
    nStops += gSessionExitTicks;
    if (pGameHashes)
        fclose(pGameHashes);
    printf("%s: %d level-stop ticks ignored; extension records reused: %d (peak %d of %d); effects freed for a full pool: %d; zero-vector scans: %d; zero divisors: %d\n",
        zName, nStops, gXSpriteRecycled, gXSpritePeak, kMaxXSprites-1, gEffectsReused, gHitscanZeroVector, gZeroDivisor);
    if (bViewBetween)
    {
        printf("%s: game_view between ticks: %d frames drawn with sector lighting; %d state hashes changed by it: %s\n", zName,
            nViewLit, nViewHashDiffs, nViewHashDiffs ? "FAIL" : "PASS");
        if (nViewHashDiffs && !nCode)
            nCode = 1;
    }
    if (pzTableTicks)
        printf("%s: save tables checked at %d ticks, %d failed: %s\n", zName, nTableChecks, nTableFails,
            nTableFails ? "FAIL" : "PASS");
    if ((nTableFails || !SaveCheckXCountReport(zName)) && !nCode)
        nCode = 1;
    if (nGibTick)
        printf("%s: %d of %d equal (ticks 0..%d), then a gib recycle (D23)\n", zName, nGibTick, nRecords, nGibTick-1);
    else if (nFirst < 0)
        printf("%s: %d of %d equal\n", zName, nRecords, nRecords);
    else
        printf("%s: %d of %d equal, first difference at tick %d: %s\n", zName, nFirst, nRecords, nFirst, first);
    if (bPredict && !PredictReport(zName))
        nCode = 1;
    if (bNetRecords && !NetRecordsReport(zName))
        nCode = 1;
    if (bNetThin && !NetThinReport(zName))
        nCode = 1;
    if (bNetAlive && pzMpSession && !NetAliveReport(zName, nRecords-1, upper, nPool, nGrowth, &thinMatch))
        nCode = 1;
    return nCode;
}

int main(int argc, char **argv)
{
    int nRuns = 0, nResult = 0;
    const char *runs[16];
    const char *pzBotProbe = NULL, *pzBotMovers = NULL, *pzBotSwim = NULL, *pzBotWeapons = NULL, *pzBotApi = NULL;
    int nBotProbes = 10000;
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--fixtures") && i+1 < argc) pzFixtures = argv[++i];
        else if (!strcmp(argv[i], "--data") && i+1 < argc) pzData = argv[++i];
        else if (!strcmp(argv[i], "--map") && i+1 < argc) pzMap = argv[++i];
        else if (!strcmp(argv[i], "--pool") && i+1 < argc) nPool = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--growth") && i+1 < argc) nGrowth = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--all")) bAll = 1;
        else if (!strcmp(argv[i], "--negative")) bNegative = 1;
        else if (!strcmp(argv[i], "--mem")) bMem = 1;
        else if (!strcmp(argv[i], "--save") && i+1 < argc) nSaveTick = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--hashes") && i+1 < argc) pzHashes = argv[++i];
        else if (!strcmp(argv[i], "--limits")) bLimits = 1;
        else if (!strcmp(argv[i], "--units")) bUnits = 1;
        else if (!strcmp(argv[i], "--play") && i+1 < argc) pzPlay = argv[++i];
        else if (!strcmp(argv[i], "--ticks") && i+1 < argc) nPlayTicks = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--drop") && i+1 < argc) pzDrop = argv[++i];
        else if (!strcmp(argv[i], "--drop-unit") && i+1 < argc) host_drop_unit = argv[++i];
        else if (!strcmp(argv[i], "--long") && i+2 < argc) { pzLongMap = argv[++i]; nLongSession = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--camp") && i+1 < argc) { pzLongMap = argv[++i]; nLongSession = 0; }
        else if (!strcmp(argv[i], "--view-between")) bViewBetween = 1;
        else if (!strcmp(argv[i], "--game-hashes") && i+1 < argc) pzGameHashes = argv[++i];
        else if (!strcmp(argv[i], "--mapinfo") && i+1 < argc) pzMapInfo = argv[++i];
        else if (!strcmp(argv[i], "--route") && i+1 < argc) pzRoute = argv[++i];
        else if (!strcmp(argv[i], "--every") && i+1 < argc) nEvery = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--expect") && i+1 < argc) pzExpect = argv[++i];
        else if (!strcmp(argv[i], "--pilot") && i+1 < argc) pzPilot = argv[++i];
        else if (!strcmp(argv[i], "--exit")) bExit = 1;
        else if (!strcmp(argv[i], "--restart")) bRestart = 1;
        else if (!strcmp(argv[i], "--view")) bView = 1;
        else if (!strcmp(argv[i], "--reset")) bReset = 1;
        else if (!strcmp(argv[i], "--skill")) bSkill = 1;
        else if (!strcmp(argv[i], "--hostile")) bHostile = 1;
        else if (!strcmp(argv[i], "--save-dump") && i+2 < argc) { pzSaveTicks = argv[++i]; pzSaveDir = argv[++i]; }
        else if (!strcmp(argv[i], "--save-tables") && i+1 < argc) pzTableTicks = argv[++i];
        else if (!strcmp(argv[i], "--zero-live")) bSaveCheckZeroLive = 1;
        else if (!strcmp(argv[i], "--new-game") && i+1 < argc) pzNewGameDir = argv[++i];
        else if (!strcmp(argv[i], "--mp-rules")) bMpRules = 1;
        else if (!strcmp(argv[i], "--drop-packs")) bDropPacks = 1;
        else if (!strcmp(argv[i], "--mp-session") && i+1 < argc) pzMpSession = argv[++i];
        else if (!strcmp(argv[i], "--predict")) bPredict = 1;
        else if (!strcmp(argv[i], "--predict-api")) bPredict = bPredictApi = 1;
        else if (!strcmp(argv[i], "--net-records")) bNetRecords = 1;
        else if (!strcmp(argv[i], "--net-thin")) bNetThin = 1;
        else if (!strcmp(argv[i], "--net-slots")) bNetSlots = 1;
        else if (!strcmp(argv[i], "--net-reset")) bNetReset = 1;
        else if (!strcmp(argv[i], "--net-links")) bNetLinks = 1;
        else if (!strcmp(argv[i], "--net-mixed")) bNetMixed = 1;
        else if (!strcmp(argv[i], "--net-alive")) bNetAlive = 1;
        else if (!strcmp(argv[i], "--net-bodies")) bNetBodies = 1;
        else if (!strcmp(argv[i], "--qw-cmdlog") && i+1 < argc) pzQwCmdlog = argv[++i];
        else if (!strcmp(argv[i], "--bot-probe") && i+1 < argc) pzBotProbe = argv[++i];
        else if (!strcmp(argv[i], "--bot-movers") && i+1 < argc) pzBotMovers = argv[++i];
        else if (!strcmp(argv[i], "--bot-swim") && i+1 < argc) pzBotSwim = argv[++i];
        else if (!strcmp(argv[i], "--bot-weapons") && i+1 < argc) pzBotWeapons = argv[++i];
        else if (!strcmp(argv[i], "--bot-api") && i+1 < argc) pzBotApi = argv[++i];
        else if (!strcmp(argv[i], "--probes") && i+1 < argc) nBotProbes = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-v")) host_verbose = 1;
        else if (!strcmp(argv[i], "-vv")) host_verbose = 2;
        else if (nRuns < 16) runs[nRuns++] = argv[i];
    }
    if (pzQwCmdlog && pzData)
    {
        host_open(pzData);
        return NetCmdlog(pzQwCmdlog, nPool, nGrowth) ? 0 : 1;
    }
    if (pzBotProbe && pzData)
        return RunBotProbe(pzData, pzBotProbe, nBotProbes, nPool, nGrowth);
    if (pzBotMovers && pzData)
        return RunBotMovers(pzData, pzBotMovers, nPool, nGrowth);
    if (pzBotSwim && pzData)
        return RunBotSwim(pzData, pzBotSwim, nPool, nGrowth);
    if (pzBotWeapons && pzData)
        return RunBotWeapons(pzData, pzBotWeapons, nPool, nGrowth);
    if (pzBotApi && pzData)
        return RunBotApi(pzData, pzBotApi, nPool, nGrowth);
    if (pzMapInfo && pzData)
        return RunMapInfo(pzData, pzMapInfo, nPool, nGrowth);
    if (pzRoute && pzData)
        return RunRoute(pzData, pzRoute, nEvery, pzExpect, nPool, nGrowth);
    if (pzPilot && pzData)
        return RunPilot(pzData, pzPilot, nPool, nGrowth);
    if (bExit && pzData)
        return RunExitCheck(pzData, nPool, nGrowth);
    if (bRestart && pzData)
        return RunRestartCheck(pzData, nPool, nGrowth);
    if (bView && pzData)
        return RunViewCheck(pzData, nPool, nGrowth);
    if (bReset && pzData)
        return RunResetCheck(pzData, nPool, nGrowth);
    if (bMpRules && pzData)
        return RunMpRules(pzData, nPool, nGrowth);
    if (bDropPacks && pzData)
        return RunDropPacks(pzData, nPool, nGrowth);
    if (bSkill && pzData)
        return RunSkillCheck(pzData, nPool, nGrowth);
    if (bHostile && pzData)
        return RunHostileCheck(pzData, nPool, nGrowth);
    if (bLimits && pzData)
        return RunLimits();
    if (bUnits && pzData)
        return RunUnits();
    if (pzNewGameDir && pzData)
        return RunNewGame();
    if (pzPlay && pzData)
        return RunPlay();
    if (pzLongMap && pzFixtures && pzData)
        return RunLong();
    if (pzMpSession && pzFixtures && pzData)
        return RunLong();
    if (!pzFixtures || !pzData || !nRuns)
    {
        fprintf(stderr, "usage: %s --fixtures DIR --data DIR [--map NAME] [--pool N] [--growth N] [--all] [--negative] [--mem] [--save TICK] [--hashes DIR] [-v] RUN...\n"
            "       %s --fixtures DIR --data DIR --long MAP SESSION [--negative] [-v]\n", argv[0], argv[0]);
        return 2;
    }
    /* One process per run: every run starts from a fresh boot. */
    for (int r = 0; r < nRuns; r++)
    {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0)
        {
            int code = RunTrace(runs[r]);
            fflush(stdout);
            fflush(stderr);
            _exit(code);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 3;
        if (!WIFEXITED(status))
            printf("%s: crashed (signal %d)\n", runs[r], WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        if (code > nResult) nResult = code;
    }
    if (bNegative)
    {
        printf("negative control: %s\n", nResult == 1 ? "PASS (the delayed input was caught)" : "FAIL (not caught)");
        return nResult == 1 ? 0 : 1;
    }
    return nResult;
}
