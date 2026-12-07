/* SPDX-License-Identifier: GPL-2.0-only */
/* Written from docs/specs/duke-oracle-fixtures.md 4; with sections 1 and 3 (the replay of an oracle set); see game/duke/LICENSE. */
/* duke-host --hashes: feed an oracle set's packets (DOF 3) one per player
 * per tick through game_tick as recorded packets, take every tick's three
 * hashes (DOF 4.2) and compare them with the set's hash lines. On the first
 * mismatch the trace (DOF 4) is rebuilt to that record and the differing
 * players, globals, sprite blocks, sectors and walls are printed. Level
 * exits and single-player restarts are undone as the oracle undoes them
 * (DOF 1). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "duke3d.h"
#include "dukehash.h"

typedef struct { int32_t count, fvel, svel, avel, horz; uint32_t bits; } packet_t;
typedef struct { packet_t *p; int n, at, left; } stream_t;

/* Negative control: every packet one tick late (the replay must fail). */
int duke_replay_late;
/* test/viewcheck.c: nonzero when the views drawn after the tick failed. */
int duke_view_frame(int players, long tick);
/* test/saves.c: the save proof at the --save-at points (after the tick's hashes). */
int duke_save_check(long tick);

static void packet_input(const packet_t *p, game_input_t *in)
{
    memset(in, 0, sizeof(*in));
    in->packet_bytes = 10;
    in->packet[0] = (uint8_t)p->fvel;
    in->packet[1] = (uint8_t)(p->fvel >> 8);
    in->packet[2] = (uint8_t)p->svel;
    in->packet[3] = (uint8_t)(p->svel >> 8);
    in->packet[4] = (uint8_t)p->avel;
    in->packet[5] = (uint8_t)p->horz;
    in->packet[6] = (uint8_t)p->bits;
    in->packet[7] = (uint8_t)(p->bits >> 8);
    in->packet[8] = (uint8_t)(p->bits >> 16);
    in->packet[9] = (uint8_t)(p->bits >> 24);
}

static int read_packets(const char *path, stream_t *s)
{
    FILE *f = fopen(path, "r");
    char line[256];
    int cap = 0;

    if (!f)
        return 0;
    memset(s, 0, sizeof(*s));
    while (fgets(line, sizeof(line), f))
    {
        packet_t p;
        unsigned long bits;
        int a, b, c, d, e;

        if (line[0] == '#' || sscanf(line, "%d %d %d %d %d %lu", &a, &b, &c, &d, &e, &bits) != 6)
            continue;
        p.count = a, p.fvel = b, p.svel = c, p.avel = d, p.horz = e, p.bits = (uint32_t)bits;
        if (s->n == cap)
        {
            cap = cap ? 2 * cap : 256;
            s->p = realloc(s->p, (size_t)cap * sizeof(*s->p));
        }
        s->p[s->n++] = p;
    }
    fclose(f);
    s->left = s->n ? s->p[0].count : 0;
    return 1;
}

static packet_t next_packet(stream_t *s)
{
    packet_t z;

    while (s->at < s->n && s->left <= 0)
        if (++s->at < s->n)
            s->left = s->p[s->at].count;
    if (s->at >= s->n)
    {
        memset(&z, 0, sizeof(z));
        return z;
    }
    s->left--;
    return s->p[s->at];
}

/* ---- the oracle's trace, rebuilt up to a record ---- */
typedef struct {
    int32_t np, ng, sectors, walls;
    int32_t *player, *global, live;
    uint8_t (*block)[DUKE_SPRITE_BLOCK];
    uint8_t *alive;
    uint8_t (*sect)[40];
    uint8_t (*wal)[32];
} state_t;

enum { POOL = 4096 };

static int32_t get32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static void state_alloc(state_t *s, int sectors, int walls, int np)
{
    s->np = np;
    s->ng = DUKE_GLOBALS;
    s->sectors = sectors;
    s->walls = walls;
    s->player = calloc((size_t)np, 4);
    s->global = calloc(DUKE_GLOBALS, 4);
    s->block = calloc(POOL, DUKE_SPRITE_BLOCK);
    s->alive = calloc(POOL, 1);
    s->sect = calloc((size_t)sectors, 40);
    s->wal = calloc((size_t)walls, 32);
}

static void state_take(state_t *s, int players)
{
    int i;

    for (i = 0; i < players; i++)
        duke_player_fields(i, &s->player[DUKE_PLAYER_FIELDS * i]);
    duke_globals(s->global);
    s->live = duke_live_count();
    memset(s->alive, 0, POOL);
    for (i = 0; i < MAXSPRITES; i++)
        if (sprite[i].statnum < MAXSTATUS)
        {
            s->alive[i] = 1;
            duke_sprite_block(i, s->block[i]);
        }
    for (i = 0; i < numsectors && i < s->sectors; i++)
        duke_sector_bytes(i, s->sect[i]);
    for (i = 0; i < numwalls && i < s->walls; i++)
        duke_wall_bytes(i, s->wal[i]);
}

static int trace_rebuild(const char *path, int upto, state_t *o)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    long size, at;
    int32_t np, ni, ng, records, r;

    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = malloc((size_t)size);
    if (fread(d, 1, (size_t)size, f) != (size_t)size)
        return 0;
    fclose(f);
    if (memcmp(d, "B64T", 4) || get32(d + 4) != 3 || get32(d + 20) != DUKE_SPRITE_BLOCK)
        return 0;
    np = get32(d + 16);
    records = get32(d + 24);
    ni = get32(d + 28);
    ng = get32(d + 32);
    if (ng != DUKE_GLOBALS)
        return 0;
    state_alloc(o, get32(d + 8), get32(d + 12), np);
    at = 36;
    for (r = 0; r < records && r <= upto; r++)
    {
        int32_t c, i, n;

        at += 4 + 4 * ni;
        for (i = 0; i < np; i++)
            o->player[i] = get32(d + at + 4 * i);
        at += 4 * np;
        for (i = 0; i < ng; i++)
            o->global[i] = get32(d + at + 4 * i);
        at += 4 * ng;
        o->live = get32(d + at);
        at += 4;
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += DUKE_SPRITE_BLOCK)
        {
            n = get32(d + at);
            memcpy(o->block[n], d + at, DUKE_SPRITE_BLOCK);
            o->alive[n] = 1;
        }
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += 4)
            o->alive[get32(d + at)] = 0;
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += 44)
            memcpy(o->sect[get32(d + at)], d + at + 4, 40);
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += 36)
            memcpy(o->wal[get32(d + at)], d + at + 4, 32);
        at += 24;
    }
    free(d);
    return r > upto;
}

/* Names of the sprite block's parts by byte offset (DOF 7). */
static const char *block_part(int at)
{
    static const struct { int at; const char *name; } part[] = {
        { 4, "x" }, { 8, "y" }, { 12, "z" }, { 16, "cstat" }, { 18, "picnum" }, { 20, "shade" }, { 21, "pal" },
        { 22, "clipdist" }, { 23, "filler" }, { 24, "xrepeat" }, { 25, "yrepeat" }, { 26, "xoffset" },
        { 27, "yoffset" }, { 28, "sectnum" }, { 30, "statnum" }, { 32, "ang" }, { 34, "owner" }, { 36, "xvel" },
        { 38, "yvel" }, { 40, "zvel" }, { 42, "lotag" }, { 44, "hitag" }, { 46, "extra" }, { 48, "h.cgg" },
        { 50, "h.picnum" }, { 52, "h.ang" }, { 54, "h.extra" }, { 56, "h.owner" }, { 58, "h.movflag" },
        { 60, "h.tempang" }, { 62, "h.actorstayput" }, { 64, "h.timetosleep" }, { 66, "h.floorz" },
        { 70, "h.ceilingz" }, { 74, "h.lastvx" }, { 78, "h.lastvy" }, { 82, "h.bposx" }, { 86, "h.bposy" },
        { 90, "h.bposz" }, { 94, "T1" }, { 98, "T2" }, { 102, "T3" }, { 106, "T4" }, { 110, "T5" }, { 114, "T6" },
        { 118, "pad" },
    };
    int k;

    for (k = (int)(sizeof(part) / sizeof(part[0])) - 1; k > 0 && part[k].at > at; k--)
        ;
    return part[k].name;
}

static int state_diff(const state_t *a, const state_t *o)
{
    int i, k, shown = 0;

    for (i = 0; i < o->np; i++)
        if (a->player[i] != o->player[i] && shown++ < 40)
            printf("  player %d field %d: port %ld oracle %ld\n", i / DUKE_PLAYER_FIELDS, i % DUKE_PLAYER_FIELDS,
                (long)a->player[i], (long)o->player[i]);
    for (i = 0; i < o->ng; i++)
        if (a->global[i] != o->global[i] && shown++ < 40)
            printf("  global %d: port %ld oracle %ld\n", i, (long)a->global[i], (long)o->global[i]);
    if (a->live != o->live)
        printf("  live: port %ld oracle %ld\n", (long)a->live, (long)o->live), shown++;
    for (i = 0; i < POOL; i++)
    {
        if (a->alive[i] != o->alive[i])
        {
            if (shown++ < 60)
                printf("  sprite %d: %s\n", i, a->alive[i] ? "live in the port only" : "live in the oracle only");
            continue;
        }
        if (!a->alive[i])
            continue;
        for (k = 4; k < DUKE_SPRITE_BLOCK; k++)
            if (a->block[i][k] != o->block[i][k])
            {
                if (shown++ < 60)
                    printf("  sprite %d (pic %d) %s differs at byte %d: port %02x oracle %02x\n", i,
                        (int)(int16_t)(o->block[i][18] | o->block[i][19] << 8), block_part(k), k, a->block[i][k],
                        o->block[i][k]);
                break;
            }
    }
    for (i = 0; i < o->sectors; i++)
        for (k = 0; k < 40; k++)
            if (a->sect[i][k] != o->sect[i][k])
            {
                if (shown++ < 80)
                    printf("  sector %d differs at byte %d: port %02x oracle %02x\n", i, k, a->sect[i][k], o->sect[i][k]);
                break;
            }
    for (i = 0; i < o->walls; i++)
        for (k = 0; k < 32; k++)
            if (a->wal[i][k] != o->wal[i][k])
            {
                if (shown++ < 80)
                    printf("  wall %d differs at byte %d: port %02x oracle %02x\n", i, k, a->wal[i][k], o->wal[i][k]);
                break;
            }
    return shown;
}

static void report(long tick, const char *trace, int players)
{
    state_t a, o;

    if (!trace || !trace_rebuild(trace, (int)tick, &o))
    {
        printf("  (no trace record %ld)\n", tick);
        return;
    }
    state_alloc(&a, o.sectors, o.walls, o.np);
    state_take(&a, players);
    if (!state_diff(&a, &o))
        printf("  the hashed parts agree: the game tables (game hash) or the engine lists (world hash) differ\n");
}

/* Returns the number of mismatching records (0 = every record equal).
 * restart: NULL, or the front end's restart (the map loaded again and
 * started, DOF 1 `restart 1`) for a single player's restart stop. */
int duke_replay(const char *const *inputs, int players, const char *hashes, const char *trace,
    void (*restart)(void))
{
    stream_t in[GAME_PLAYERS_MAX];
    game_input_t gin[GAME_PLAYERS_MAX];
    FILE *hf = fopen(hashes, "r");
    char line[256];
    long tick = 0, exits = 0, restarts = 0;
    int p, bad = 0;

    if (!hf)
        sys_error("duke-host: cannot open %s", hashes);
    for (p = 0; p < players; p++)
        if (!read_packets(inputs[p], &in[p]))
            sys_error("duke-host: cannot read %s", inputs[p]);
    while (fgets(line, sizeof(line), hf))
    {
        unsigned long long hs, hw, hg, ms, mw, mg;
        long t;

        if (sscanf(line, "%ld %llx %llx %llx", &t, &hs, &hw, &hg) != 4)
            continue;
        while (tick < t)
        {
            int16_t lev = ud.level_number, mlev = ud.m_level_number, vol = ud.volume_number;
            int16_t mvol = ud.m_volume_number, bonus = ud.from_bonus;
            unsigned char gm = ps[myconnectindex].gm;
            int i;

            for (p = 0; p < players; p++)
            {
                packet_t pk;

                if (duke_replay_late && tick == 20)
                    memset(&pk, 0, sizeof(pk));
                else
                    pk = next_packet(&in[p]);
                packet_input(&pk, &gin[p]);
            }
            game_tick(gin, players);
            tick++;
            /* the oracle's undo (DOF 1): a level exit is counted and the game
             * mode and level numbers are put back; a restart is counted and
             * the player stays dead */
            for (i = 0; i < players; i++)
                if (ps[i].gm & MODE_EOL)
                {
                    exits++;
                    for (p = 0; p < players; p++)
                        ps[p].gm = gm;
                    ud.level_number = lev, ud.m_level_number = mlev, ud.volume_number = vol;
                    ud.m_volume_number = mvol, ud.from_bonus = bonus;
                    break;
                }
            if (ps[myconnectindex].gm & MODE_RESTART)
            {
                restarts++;
                if (restart)
                    restart();
                else
                    ps[myconnectindex].gm = gm;
            }
        }
        /* test/viewcheck.c: each player's view drawn after the tick (--view),
         * the picture fixtures' cameras at their ticks (--pic) */
        if (duke_view_frame(players, tick))
        {
            bad++;
            break;
        }
        ms = duke_hash_state((int32_t)tick);
        mw = duke_hash_world();
        mg = duke_hash_game();
        if (ms != hs || mw != hw || mg != hg)
        {
            printf("duke-replay: tick %ld differs: state %s world %s game %s\n", tick, ms == hs ? "ok" : "DIFF",
                mw == hw ? "ok" : "DIFF", mg == hg ? "ok" : "DIFF");
            report(tick, trace, players);
            bad++;
            break;
        }
        if (duke_save_check(tick))
        {
            bad++;
            break;
        }
    }
    fclose(hf);
    printf("duke-replay: %ld ticks, %s, level exits undone %ld, restarts undone %ld%s\n", tick,
        bad ? "MISMATCH" : "every record equal", exits, restarts, duke_replay_late ? " (negative control)" : "");
    return bad;
}
