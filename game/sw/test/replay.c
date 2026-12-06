/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* sw-host --replay: feed an oracle set's packets (docs/specs/sw-oracle-
 * fixtures.md 3) one per tick through game_tick as recorded packets
 * (game_input_t.packet, sw-sim.md 2.2) and compare the state hash of every tick
 * with the set's .hashes (section 4, the rule of oracle-fixtures.md 8.4).
 * On the first mismatch the .trace is rebuilt up to that record and the
 * differing parts are printed. Written from the specs only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/build.h"
#include "b64/game.h"

void sw_player_fields(int pnum, int32_t *f);
void sw_sprite_game(int i, int32_t *f);
unsigned sw_krand_draws(void);

typedef struct { int32_t count, vel, svel, angvel, aimvel, bits; } packet_t;
typedef struct { packet_t *p; int n, at, left; } stream_t;

/* A fixture packet in the game's portable bytes (sw-sim.md 2.1). */
static void packet_input(const packet_t *p, game_input_t *in)
{
    uint32_t bits = (uint32_t)p->bits;

    memset(in, 0, sizeof(*in));
    in->packet_bytes = 10;
    in->packet[0] = (uint8_t)p->vel;
    in->packet[1] = (uint8_t)(p->vel >> 8);
    in->packet[2] = (uint8_t)p->svel;
    in->packet[3] = (uint8_t)(p->svel >> 8);
    in->packet[4] = (uint8_t)p->angvel;
    in->packet[5] = (uint8_t)p->aimvel;
    in->packet[6] = (uint8_t)bits;
    in->packet[7] = (uint8_t)(bits >> 8);
    in->packet[8] = (uint8_t)(bits >> 16);
    in->packet[9] = (uint8_t)(bits >> 24);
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

        if (line[0] == '#' || sscanf(line, "%d %d %d %d %d %d", &p.count, &p.vel, &p.svel, &p.angvel, &p.aimvel, &p.bits) != 6)
            continue;
        if (s->n == cap)
            s->p = realloc(s->p, sizeof(packet_t) * (size_t)(cap = cap ? cap * 2 : 64));
        s->p[s->n++] = p;
    }
    fclose(f);
    s->left = s->n ? s->p[0].count : 0;
    return 1;
}

static const packet_t *next_packet(stream_t *s)
{
    static const packet_t none;
    const packet_t *p;

    while (s->at < s->n && s->left == 0)
        if (++s->at < s->n)
            s->left = s->p[s->at].count;
    if (s->at >= s->n)
        return &none;
    p = &s->p[s->at];
    s->left--;
    return p;
}

/* ---- the hashed state (one record's full state) ---- */
typedef struct {
    int32_t tick, np;
    int32_t player[48 * 8];
    uint32_t draws;
    int32_t seed, live;
    uint8_t (*block)[64]; /* [4096], block[i][0..3] = index; live[i] */
    uint8_t *alive;
    int32_t (*sect)[3];   /* ceilingz, floorz, heinums packed (ceil | floor << 16) */
    int32_t (*wallxy)[2];
    int32_t sectors, walls;
} state_t;

static void put32(uint8_t *p, int32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static int32_t get32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)); }

static void state_alloc(state_t *s, int sectors, int walls, int np)
{
    memset(s, 0, sizeof(*s));
    s->block = calloc(4096, 64);
    s->alive = calloc(4096, 1);
    s->sect = calloc((size_t)sectors, sizeof(*s->sect));
    s->wallxy = calloc((size_t)walls, sizeof(*s->wallxy));
    s->sectors = sectors;
    s->walls = walls;
    s->np = np;
}

/* The port's state now. Records are stored little-endian as on the host. */
static void state_take(state_t *s, int32_t tick, int players, uint32_t draws_base)
{
    int i;

    s->tick = tick;
    for (i = 0; i < players; i++)
        sw_player_fields(i, &s->player[48 * i]);
    s->draws = sw_krand_draws() - draws_base;
    s->seed = randomseed;
    s->live = 0;
    memset(s->alive, 0, 4096);
    for (i = 0; i < build_spritepool && i < 4096; i++)
        if (sprite[i].statnum < MAXSTATUS)
        {
            int32_t g[4];

            s->alive[i] = 1;
            s->live++;
            put32(s->block[i], i);
            memcpy(s->block[i] + 4, &sprite[i], 44);
            sw_sprite_game(i, g);
            put32(s->block[i] + 48, g[0]);
            put32(s->block[i] + 52, g[1]);
            put32(s->block[i] + 56, g[2]);
            put32(s->block[i] + 60, g[3]);
        }
    for (i = 0; i < numsectors; i++)
    {
        s->sect[i][0] = sector[i].ceilingz;
        s->sect[i][1] = sector[i].floorz;
        s->sect[i][2] = (int32_t)(uint16_t)sector[i].ceilingheinum | ((int32_t)sector[i].floorheinum << 16);
    }
    for (i = 0; i < numwalls; i++)
    {
        s->wallxy[i][0] = wall[i].x;
        s->wallxy[i][1] = wall[i].y;
    }
}

static uint64_t fnv(uint64_t h, const void *data, size_t n)
{
    const uint8_t *p = data;

    while (n--)
        h = (h ^ *p++) * 1099511628211ull;
    return h;
}

static uint64_t state_hash(const state_t *s)
{
    uint64_t h = 14695981039346656037ull;
    uint8_t b[16];
    int i, k;

    put32(b, s->tick);
    h = fnv(h, b, 4);
    for (k = 0; k < s->np; k++)
    {
        put32(b, s->player[k]);
        h = fnv(h, b, 4);
    }
    put32(b, (int32_t)s->draws);
    put32(b + 4, s->seed);
    put32(b + 8, s->live);
    h = fnv(h, b, 12);
    for (i = 0; i < 4096; i++)
        if (s->alive[i])
            h = fnv(h, s->block[i], 64);
    for (i = 0; i < s->sectors; i++)
    {
        put32(b, s->sect[i][0]);
        put32(b + 4, s->sect[i][1]);
        b[8] = (uint8_t)s->sect[i][2];
        b[9] = (uint8_t)(s->sect[i][2] >> 8);
        b[10] = (uint8_t)(s->sect[i][2] >> 16);
        b[11] = (uint8_t)(s->sect[i][2] >> 24);
        h = fnv(h, b, 12);
    }
    for (i = 0; i < s->walls; i++)
    {
        put32(b, s->wallxy[i][0]);
        put32(b + 4, s->wallxy[i][1]);
        h = fnv(h, b, 8);
    }
    return h;
}

/* ---- the oracle's trace, rebuilt up to record `upto` ---- */
static int trace_rebuild(const char *path, int upto, state_t *o)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    long size, at;
    int32_t sectors, walls, np, ni, records, r;

    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = malloc((size_t)size);
    if (fread(d, 1, (size_t)size, f) != (size_t)size)
        return 0;
    fclose(f);
    if (memcmp(d, "B64T", 4) || get32(d + 4) != 2)
        return 0;
    sectors = get32(d + 8);
    walls = get32(d + 12);
    np = get32(d + 16);
    records = get32(d + 24);
    ni = get32(d + 28);
    state_alloc(o, sectors, walls, np);
    at = 32;
    for (r = 0; r < records && r <= upto; r++)
    {
        int32_t c, i, n;

        o->tick = get32(d + at);
        at += 4 + 4 * ni;
        for (i = 0; i < np; i++)
            o->player[i] = get32(d + at + 4 * i);
        at += 4 * np;
        o->draws = (uint32_t)get32(d + at);
        o->seed = get32(d + at + 4);
        o->live = get32(d + at + 8);
        at += 12;
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += 64)
        {
            n = get32(d + at);
            memcpy(o->block[n], d + at, 64);
            o->alive[n] = 1;
        }
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += 4)
            o->alive[get32(d + at)] = 0;
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += 16)
        {
            n = get32(d + at);
            o->sect[n][0] = get32(d + at + 4);
            o->sect[n][1] = get32(d + at + 8);
            o->sect[n][2] = get32(d + at + 12);
        }
        c = get32(d + at);
        at += 4;
        for (i = 0; i < c; i++, at += 12)
        {
            n = get32(d + at);
            o->wallxy[n][0] = get32(d + at + 4);
            o->wallxy[n][1] = get32(d + at + 8);
        }
        at += 16; /* state hash, world hash */
    }
    free(d);
    return r > upto;
}

static void state_diff(const state_t *a, const state_t *o)
{
    int i, shown = 0;

    for (i = 0; i < a->np; i++)
        if (a->player[i] != o->player[i])
            printf("  player %d field %d: port %ld oracle %ld\n", i / 48, i % 48, (long)a->player[i], (long)o->player[i]);
    if (a->draws != o->draws || a->seed != o->seed || a->live != o->live)
        printf("  draws %u/%u seed %ld/%ld live %ld/%ld (port/oracle)\n", a->draws, o->draws,
            (long)a->seed, (long)o->seed, (long)a->live, (long)o->live);
    for (i = 0; i < 4096 && shown < 12; i++)
    {
        if (a->alive[i] != o->alive[i])
        {
            printf("  sprite %d: live port %d oracle %d", i, a->alive[i], o->alive[i]);
            if (o->alive[i])
                printf(" (oracle stat %d pic %d)", (int16_t)(o->block[i][4 + 26] | (o->block[i][4 + 27] << 8)),
                    (int16_t)(o->block[i][4 + 14] | (o->block[i][4 + 15] << 8)));
            printf("\n");
            shown++;
        }
        else if (a->alive[i] && memcmp(a->block[i], o->block[i], 64))
        {
            int k;

            printf("  sprite %d differs at bytes", i);
            for (k = 0; k < 64; k++)
                if (a->block[i][k] != o->block[i][k])
                    printf(" %d(%02x/%02x)", k, a->block[i][k], o->block[i][k]);
            printf("\n");
            shown++;
        }
    }
    for (i = 0; i < a->sectors && shown < 24; i++)
        if (memcmp(a->sect[i], o->sect[i], sizeof(a->sect[i])))
        {
            printf("  sector %d: port %ld %ld %08lx oracle %ld %ld %08lx\n", i, (long)a->sect[i][0], (long)a->sect[i][1],
                (unsigned long)a->sect[i][2], (long)o->sect[i][0], (long)o->sect[i][1], (unsigned long)o->sect[i][2]);
            shown++;
        }
    for (i = 0; i < a->walls && shown < 36; i++)
        if (memcmp(a->wallxy[i], o->wallxy[i], sizeof(a->wallxy[i])))
        {
            printf("  wall %d: port %ld %ld oracle %ld %ld\n", i, (long)a->wallxy[i][0], (long)a->wallxy[i][1],
                (long)o->wallxy[i][0], (long)o->wallxy[i][1]);
            shown++;
        }
}

/* Negative control: every packet one tick late (the replay must fail). */
int sw_replay_late;

/* test/viewcheck.c: each player's view drawn after every tick (--view);
 * nonzero when the view changed the state. */
extern int sw_view_each_tick;
int sw_view_frame(int players, long tick);
/* test/saves.c: the save proof at the --save-at points (after the tick's check). */
int sw_save_check(long tick);

/* Returns the number of mismatching ticks (0 = every tick equal). */
int sw_replay(const char *const *inputs, int players, const char *hashes, const char *trace, uint32_t draws_base)
{
    stream_t in[8];
    state_t me;
    FILE *hf = fopen(hashes, "r");
    char line[128];
    int i, bad = 0, checked = 0;

    if (!hf)
    {
        printf("sw-replay: cannot open %s\n", hashes);
        return 1;
    }
    for (i = 0; i < players; i++)
        if (!read_packets(inputs[i], &in[i]))
        {
            printf("sw-replay: cannot open %s\n", inputs[i]);
            return 1;
        }
    state_alloc(&me, numsectors, numwalls, 48 * players);
    while (fgets(line, sizeof(line), hf))
    {
        long tick;
        unsigned long long want, world;

        if (sscanf(line, "%ld %llx %llx", &tick, &want, &world) != 3)
            continue;
        if (tick > 0)
        {
            game_input_t inputs[8];

            for (i = 0; i < players; i++)
            {
                static const packet_t none;
                const packet_t *p = sw_replay_late && tick == 1 ? &none : next_packet(&in[i]);

                packet_input(p, &inputs[i]);
            }
            game_tick(inputs, players);
        }
        // a load (test/saves.c) keeps the draws since map start over the
        // rebuilt base's count: the base moves with it
        {
            extern uint32_t sw_draws_base;
            draws_base = sw_draws_base;
        }
        state_take(&me, (int32_t)tick, players, draws_base);
        checked++;
        if (state_hash(&me) != game_state_hash())
        {
            printf("sw-replay: tick %ld game_state_hash %016llx, the harness's own %016llx\n", tick,
                (unsigned long long)game_state_hash(), (unsigned long long)state_hash(&me));
            bad++;
            break;
        }
        if (game_state_hash() != want)
        {
            state_t o;

            bad++;
            printf("sw-replay: tick %ld state hash %016llx, oracle %016llx\n", tick,
                (unsigned long long)state_hash(&me), want);
            if (trace && trace_rebuild(trace, (int)tick, &o))
            {
                o.np = me.np;
                printf("  (oracle record rebuilt: hash %016llx)\n", (unsigned long long)state_hash(&o));
                state_diff(&me, &o);
            }
            break;
        }
        // the tick's frame, drawn after the tick as the engine does; the
        // next tick's state is checked against the oracle again
        if (sw_view_each_tick && sw_view_frame(players, tick))
        {
            bad++;
            break;
        }
        if (sw_save_check(tick))
        {
            bad++;
            break;
        }
    }
    fclose(hf);
    printf("sw-replay: %d ticks checked, %s\n", checked, bad ? "MISMATCH" : "all state hashes equal");
    return bad;
}
