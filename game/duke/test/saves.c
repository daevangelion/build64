/* SPDX-License-Identifier: GPL-2.0-only */
/* Written from docs/specs/duke-save.md 7.2; with section 5 (the port's save proof); see game/duke/LICENSE. */
/* duke-host --save-at T1,T2,...: the save proof of docs/specs/duke-save.md
 * 7.2 inside a replay (test/replay.c). At each point, after that tick's
 * hashes: the engine's save path as the cart takes it (engine/ui/ui.c
 * save_snapshot): S = game_save; the free records listed
 * (engine/save/save_free.c); the base rebuilt (the map loaded again,
 * game_new, game_map_start) and streamed XOR into S, the free records
 * cleared, coded (engine/save/save_codec.c); the base streamed XOR again,
 * game_load. The replay then goes on comparing every tick with the
 * uninterrupted run's hashes.
 * Checks per point: the rebuilt base equals the base of the first map
 * start (n64-save.md 3.1, a base whatever was played before), the stream
 * fits the arena's room (duke-save.md 5.4), the payload fits a slot
 * (49,024 bytes), game_load accepts it; at the first map start, the
 * compiled script's CRC-32 is the oracle's (section 3).
 * --save-neg phase|walls|free: the negative controls of 7.2.3, applied after
 * each load (the replay must then differ): the reference's every-other-tick
 * counter reset, its animated-wall rewrite, Blood's keep ranges for the
 * free slots (every free sprite and actor record as the base's but sectnum
 * and statnum). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "duke3d.h"
#include "dukecon.h"
#include "engine/save/call.h"

/* host.c: the map loaded again with its art, game_new, map start. */
void duke_host_rebuild_base(void);

/* The arena of the memory table (1,008 KiB) less the codec's work and the
 * largest payload (duke-save.md 5.4). */
enum { ROOM = 1008 * 1024 - 81792, PAYLOAD_MAX = 49024, CAP = 2 * 1024 * 1024 };
/* The compiled script's CRC-32 in the oracle's manifest (section 3). */
#define ORACLE_SCRIPT_CRC 1738266956u

const char *duke_save_points;
int duke_save_neg; /* 1 phase, 2 walls, 3 free */

static uint8_t *stream, *base0, *payload;
static uint8_t work[B64_SAVE_CODEC_WORK] __attribute__((aligned(16)));
static uint8_t scratch[16384] __attribute__((aligned(16)));
static uint32_t base0Bytes;
static int points, worstPayload;
static spritetype baseSprite[MAXSPRITES];
static struct weaponhit baseActor[MAXSPRITES];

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
void duke_save_fresh_base(void)
{
    xor_t x;

    stream = malloc(CAP);
    base0 = malloc(CAP);
    payload = malloc(CAP);
    x.buffer = base0;
    x.bytes = CAP;
    x.at = 0;
    base0Bytes = game_save_sink(copy_sink, &x);
    if (base0Bytes > CAP)
    {
        printf("duke-save: base stream %lu bytes over the harness's %d\n", (unsigned long)base0Bytes, CAP);
        exit(1);
    }
    printf("duke-save: base %lu bytes, script CRC-32 %lu%s\n", (unsigned long)base0Bytes,
        (unsigned long)duke_script_crc, duke_script_crc == ORACLE_SCRIPT_CRC ? " (the oracle's)" : " NOT THE ORACLE'S");
    if (duke_script_crc != ORACLE_SCRIPT_CRC)
        exit(1);
}

/* --god: the god switch on after the base (duke-save.md 7.1). */
void duke_save_god(void)
{
    ud.god = 1;
}

static int is_point(long tick)
{
    const char *p = duke_save_points;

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

static void negative(void)
{
    int i;

    switch (duke_save_neg)
    {
    case 1: /* the reference's load: the every-other-tick counter at 0 */
        everyothertime = 0;
        break;
    case 2: /* the reference's load: listed walls get their extra as picture */
        for (i = 0; i < numanimwalls; i++)
            if (wall[animwall[i].wallnum].extra >= 0)
                wall[animwall[i].wallnum].picnum = wall[animwall[i].wallnum].extra;
        break;
    case 3: /* Blood's keep ranges: a free slot as the base's but its lists */
        for (i = 0; i < MAXSPRITES; i++)
            if (sprite[i].statnum == MAXSTATUS)
            {
                short sect = sprite[i].sectnum, stat = sprite[i].statnum;

                sprite[i] = baseSprite[i];
                sprite[i].sectnum = sect;
                sprite[i].statnum = stat;
                hittype[i] = baseActor[i];
            }
        break;
    }
}

/* After tick `tick` of a replay: nonzero on a failed check. */
int duke_save_check(long tick)
{
    uint32_t n, b, i, changed = 0;
    int32_t freed, coded;
    int bad = 0;

    if (!is_point(tick))
        return 0;
    n = game_save(stream, CAP);
    if (n > CAP)
    {
        printf("duke-save: tick %ld stream %lu bytes over the harness's %d\n", tick, (unsigned long)n, CAP);
        return 1;
    }
    (void)free_scan(n, scratch, sizeof(scratch));
    duke_host_rebuild_base();
    memcpy(baseSprite, sprite, sizeof(baseSprite));
    memcpy(baseActor, hittype, sizeof(baseActor));
    {
        xor_t x = { payload, CAP, 0 };

        b = game_save_sink(copy_sink, &x);
    }
    if (b != base0Bytes || memcmp(payload, base0, b))
    {
        game_save_table_t t[2];
        uint32_t k, runs = 0, tables = (uint32_t)game_save_tables(t, 2);

        for (i = 0; i < b && i < base0Bytes && payload[i] == base0[i]; i++)
            ;
        for (k = i; k < b && k < base0Bytes; k++)
            if (payload[k] != base0[k])
            {
                uint32_t end = k;

                while (end + 1 < b && end + 1 < base0Bytes && payload[end + 1] != base0[end + 1])
                    end++;
                if (runs++ < 24)
                    printf("  bytes %lu..%lu differ (first: map start %02x, rebuilt %02x)\n", (unsigned long)k,
                        (unsigned long)end, base0[k], payload[k]);
                k = end;
            }
        printf("duke-save: tick %ld rebuilt base differs from the first map start's at byte %lu (%lu, %lu bytes;"
            " %lu runs; sprite table at %lu, actor records at %lu)\n", tick, (unsigned long)i, (unsigned long)b,
            (unsigned long)base0Bytes, (unsigned long)runs, tables == 2 ? (unsigned long)t[0].offset : 0ul,
            tables == 2 ? (unsigned long)t[1].offset : 0ul);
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
        printf("duke-save: tick %ld game_load refused the stream\n", tick);
        return 1;
    }
    negative();
    points++;
    if (coded > worstPayload)
        worstPayload = coded;
    printf("duke-save: tick %ld stream %lu (room %d) freed %ld changed %lu payload %ld (max %d)%s\n", tick,
        (unsigned long)n, ROOM, (long)freed, (unsigned long)changed, (long)coded, PAYLOAD_MAX,
        n > ROOM ? " STREAM OVER ROOM" : coded < 0 || coded > PAYLOAD_MAX ? " PAYLOAD OVER SLOT" : "");
    if (n > ROOM || coded < 0 || coded > PAYLOAD_MAX)
        bad = 1;
    return bad;
}

void duke_save_report(void)
{
    if (duke_save_points)
        printf("duke-save: %d points saved and loaded, worst payload %d\n", points, worstPayload);
}
