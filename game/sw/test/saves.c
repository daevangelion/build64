/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* sw-host --save-at T1,T2,...: the save proof of docs/specs/sw-save.md 7.2
 * inside a replay (test/replay.c). At each point, after that tick: the
 * engine's save path as the cart takes it (engine/ui/ui.c save_snapshot):
 * S = game_save; the free records listed (engine/save/save_free.c); the
 * live picanm table kept (the engine's picanm records, n64-save.md 3.1);
 * the base rebuilt (the map loaded again, its art's picanm the cooked
 * table, game_new, game_map_start) and streamed XOR into S, the free
 * records cleared, coded (engine/save/save_codec.c); the base streamed XOR
 * again, game_load, the picanm table written back. The replay then goes on
 * comparing every tick with the uninterrupted run's hashes.
 * Checks per point: the rebuilt base equals the base of the first map
 * start (n64-save.md 3.1, a base whatever was played before), the stream
 * fits the arena's room (sw-save.md 5.4), the payload fits a slot (49,024
 * bytes), game_load accepts it. --save-neg seed|timing|filler: the
 * negative controls of 7.2.3, applied after each load (the replay must
 * then differ). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/build.h"
#include "b64/game.h"
#include "engine/save/call.h"

/* host.c: the map loaded again with its cooked art, game_new, map start. */
void sw_host_rebuild_base(void);

/* The arena of the memory table (1,008 KiB) less the codec's work and the
 * largest payload (sw-save.md 5.4). */
enum { ROOM = 1008 * 1024 - 81792, PAYLOAD_MAX = 49024, CAP = 2 * 1024 * 1024 };

const char *sw_save_points;
int sw_save_neg; /* 1 seed, 2 timing, 3 filler */

static uint8_t *stream, *base0, *payload, *picSaved;
static uint8_t work[B64_SAVE_CODEC_WORK] __attribute__((aligned(16)));
static uint8_t scratch[16384] __attribute__((aligned(16)));
static uint32_t base0Bytes;
static int points, worstPayload;

typedef struct { uint8_t *buffer; uint32_t bytes, at; } xor_t;

static void xor_sink(const uint8_t *bytes, uint32_t count, void *ctx)
{
    xor_t *x = ctx;
    uint32_t i;

    for (i = 0; i < count && x->at + i < x->bytes; i++)
        x->buffer[x->at + i] ^= bytes[i];
    x->at += count;
}

static uint32_t xor_base(uint8_t *buffer, uint32_t bytes)
{
    xor_t x = { buffer, bytes, 0 };

    return game_save_sink(xor_sink, &x);
}

static void copy_sink(const uint8_t *bytes, uint32_t count, void *ctx)
{
    xor_t *x = ctx;

    if (x->at + count <= x->bytes)
        memcpy(x->buffer + x->at, bytes, count);
    x->at += count;
}

/* The base of the first map start (before the god switch, as the oracle). */
void sw_save_fresh_base(void)
{
    xor_t x;

    stream = malloc(CAP);
    base0 = malloc(CAP);
    payload = malloc(CAP);
    picSaved = malloc(sizeof(*picanm) * (size_t)numtiles);
    x.buffer = base0;
    x.bytes = CAP;
    x.at = 0;
    base0Bytes = game_save_sink(copy_sink, &x);
    if (base0Bytes > CAP)
    {
        printf("sw-save: base stream %lu bytes over the harness's %d\n", (unsigned long)base0Bytes, CAP);
        exit(1);
    }
    printf("sw-save: base %lu bytes\n", (unsigned long)base0Bytes);
}

static int is_point(long tick)
{
    const char *p = sw_save_points;

    while (p && *p)
    {
        char *end;
        long t = strtol(p, &end, 10);

        if (end == p)
            break;
        if (t == tick)
            return 1;
        p = *end == ',' ? end + 1 : end;
    }
    return 0;
}

static void negative(const int16_t *baseFiller)
{
    extern int totalsynctics, ototalclock;
    extern unsigned char MoveSkip2, MoveSkip4, MoveSkip8;
    extern unsigned int MoveThingsCount;
    int i;

    switch (sw_save_neg)
    {
    case 1: /* the reference's generator reset */
        randomseed = 17;
        break;
    case 2: /* the reference's timing reset, the generator kept */
        totalsynctics = 0;
        totalclock = 0;
        ototalclock = 0;
        MoveSkip2 = 0;
        MoveSkip4 = 1;
        MoveSkip8 = 2;
        MoveThingsCount = 0;
        break;
    case 3: /* the free slots' filler as at map start */
        for (i = 0; i < build_spritepool; i++)
            if (sprite[i].statnum == MAXSTATUS)
                sprite[i].filler = (uint8_t)baseFiller[i];
        break;
    }
}

/* After tick `tick` of a replay: nonzero on a failed check. */
int sw_save_check(long tick)
{
    static int16_t baseFiller[8192];
    uint32_t n, b, i, changed = 0;
    int32_t freed, coded, k;
    int bad = 0;

    if (!is_point(tick))
        return 0;
    n = game_save(stream, CAP);
    if (n > CAP)
    {
        printf("sw-save: tick %ld stream %lu bytes over the harness's %d\n", tick, (unsigned long)n, CAP);
        return 1;
    }
    (void)free_scan(n, scratch, sizeof(scratch));
    memcpy(picSaved, picanm, sizeof(*picanm) * (size_t)numtiles);
    sw_host_rebuild_base();
    for (k = 0; k < build_spritepool && k < 8192; k++)
        baseFiller[k] = sprite[k].filler;
    {
        xor_t x = { payload, CAP, 0 };

        b = game_save_sink(copy_sink, &x);
    }
    if (b != base0Bytes || memcmp(payload, base0, b))
    {
        game_save_table_t t[2];
        uint32_t k2, last;

        for (i = 0; i < b && i < base0Bytes && payload[i] == base0[i]; i++)
            ;
        for (last = i, k2 = i; k2 < b && k2 < base0Bytes; k2++)
            if (payload[k2] != base0[k2])
            {
                if (k2 < i + 64)
                    printf("  byte %lu: first map start %02x, rebuilt %02x\n", (unsigned long)k2, base0[k2], payload[k2]);
                last = k2;
            }
        printf("  last differing byte %lu\n", (unsigned long)last);
        printf("sw-save: tick %ld rebuilt base differs from the first map start's at byte %lu (%lu, %lu bytes;"
            " sprite table at %lu, record slots at %lu)\n", tick, (unsigned long)i, (unsigned long)b,
            (unsigned long)base0Bytes, game_save_tables(t, 2) == 2 ? (unsigned long)t[0].offset : 0ul,
            (unsigned long)t[1].offset);
        bad = 1;
    }
    xor_base(stream, n); // over the bytes both streams have (engine/ui/ui.c)
    freed = free_apply(stream, n, scratch);
    for (i = 0; i < n; i++)
        changed += stream[i] != 0;
    coded = codec_encode(stream, n, payload, CAP, work);
    xor_base(stream, n);
    if (game_load(stream, n))
    {
        printf("sw-save: tick %ld game_load refused the stream\n", tick);
        return 1;
    }
    memcpy(picanm, picSaved, sizeof(*picanm) * (size_t)numtiles);
    negative(baseFiller);
    points++;
    if (coded > worstPayload)
        worstPayload = coded;
    printf("sw-save: tick %ld stream %lu (room %d) freed %ld changed %lu payload %ld (max %d)%s\n", tick,
        (unsigned long)n, ROOM, (long)freed, (unsigned long)changed, (long)coded, PAYLOAD_MAX,
        n > ROOM ? " STREAM OVER ROOM" : coded < 0 || coded > PAYLOAD_MAX ? " PAYLOAD OVER SLOT" : "");
    if (n > ROOM || coded < 0 || coded > PAYLOAD_MAX)
        bad = 1;
    return bad;
}

void sw_save_report(void)
{
    if (sw_save_points)
        printf("sw-save: %d points saved and loaded, worst payload %d\n", points, worstPayload);
}
