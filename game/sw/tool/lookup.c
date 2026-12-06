/* SPDX-License-Identifier: GPL-2.0-only */
/* Written from docs/specs/sw-data.md 2.1; part of the Shadow Warrior port, see game/sw/LICENSE. */
/* make sw-derived's lookup maker: the two engine calls colormap.c's
 * InitPalette makes to build its pal tables, over the palette, pal 0 table
 * and row count derived.c loads from PALETTE.DAT. Integers only. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void initfastcolorlookup(int32_t rscale, int32_t gscale, int32_t bscale);
void makepalookup(int32_t palnum, uint8_t *remapbuf, int8_t r, int8_t g, int8_t b, uint8_t dastat);

extern uint8_t palette[768];
extern uint8_t *palookup[256];
extern int32_t numpalookups;

/* Distance weights (w_r, w_g, w_b). SW never sets them (colormap.c's
 * initfastcolorlookup(1,1,1) is under #if 0), so its tables use these
 * defaults: (30, 59, 11), the only weights that reproduce the measured
 * export's fog tables (pal 1, 5, 9) byte for byte [measured: fit]. */
static int32_t weight[3] = {30, 59, 11};

void initfastcolorlookup(int32_t rscale, int32_t gscale, int32_t bscale)
{
    weight[0] = rscale;
    weight[1] = gscale;
    weight[2] = bscale;
}

/* The palette by cell L(c) = 64 (r div 8) + 8 (g div 8) + (b div 8): the
 * colours of cell L are member[start[L]] .. member[start[L + 1] - 1],
 * ascending palette index. */
static uint16_t start[513];
static uint8_t member[256];

static int32_t Cell(int32_t r, int32_t g, int32_t b)
{
    return 64 * (r >> 3) + 8 * (g >> 3) + (b >> 3);
}

static void BuildCells(void)
{
    int32_t fill[512];
    int32_t i, c;

    memset(start, 0, sizeof(start));
    for (i = 0; i < 256; i++)
        start[Cell(palette[i * 3], palette[i * 3 + 1], palette[i * 3 + 2]) + 1]++;
    for (c = 0; c < 512; c++)
    {
        start[c + 1] += start[c];
        fill[c] = start[c];
    }
    for (i = 0; i < 256; i++)
        member[fill[Cell(palette[i * 3], palette[i * 3 + 1], palette[i * 3 + 2])]++] = (uint8_t)i;
}

static int32_t Distance(const int32_t *t, int32_t i)
{
    int32_t dr = t[0] - palette[i * 3], dg = t[1] - palette[i * 3 + 1], db = t[2] - palette[i * 3 + 2];

    return weight[0] * dr * dr + weight[1] * dg * dg + weight[2] * db * db;
}

/* The near cells' offsets 64a + 8b + e in search order: offset code
 * k = 9(a+1) + 3(b+1) + (e+1) as 13, 25 down to 14, 26, 12 down to 0. */
static int32_t order[27];

static void BuildOrder(void)
{
    int32_t n = 0, k;

    order[n++] = 13;
    for (k = 25; k >= 14; k--)
        order[n++] = k;
    order[n++] = 26;
    for (k = 12; k >= 0; k--)
        order[n++] = k;
    for (n = 0; n < 27; n++)
    {
        k = order[n];
        order[n] = 64 * (k / 9 - 1) + 8 * (k / 3 % 3 - 1) + (k % 3 - 1);
    }
}

/* C(t): the closest colour to target t (each channel 0..63). */
static uint8_t Closest(const int32_t *t)
{
    static const int32_t q[8] = {0, 1, 2, 3, 4, 3, 2, 1};
    int32_t best, bound, d, c, n, at, i, home;
    int32_t pick = -1;

    bound = -1;
    for (c = 0; c < 3; c++)
    {
        d = 8 + q[t[c] & 7];
        d = weight[c] * d * d;
        if (bound < 0 || d < bound)
            bound = d;
    }
    best = bound + 1;
    home = Cell(t[0], t[1], t[2]);
    for (n = 0; n < 27; n++)
    {
        c = home + order[n];
        if (c < 0 || c >= 512)
            continue;
        for (at = start[c]; at < start[c + 1]; at++)
        {
            i = member[at];
            d = Distance(t, i);
            if (d < best)
            {
                best = d;
                pick = i;
            }
        }
    }
    if (pick >= 0)
        return (uint8_t)pick;
    best = Distance(t, 0);
    pick = 0;
    for (i = 1; i < 256; i++)
        if ((d = Distance(t, i)) <= best)
        {
            best = d;
            pick = i;
        }
    return (uint8_t)pick;
}

/* floor(n / 65536), towards minus infinity. */
static int32_t Floor16(int32_t n)
{
    return n >= 0 ? n / 65536 : -((-n + 65535) / 65536);
}

void makepalookup(int32_t palnum, uint8_t *remapbuf, int8_t r, int8_t g, int8_t b, uint8_t dastat)
{
    const int32_t fog[3] = {r, g, b};
    uint8_t *table;
    int32_t s, j, c, t[3];

    (void)dastat;
    if (palnum < 0 || palnum > 255 || numpalookups < 1 || !palookup[0])
        abort();
    if (!palookup[palnum] && !(palookup[palnum] = malloc(256u * (uint32_t)numpalookups)))
        abort();
    table = palookup[palnum];
    if (!r && !g && !b)
    {
        for (s = 0; s < numpalookups; s++)
            for (j = 0; j < 256; j++)
                table[s * 256 + j] = palookup[0][s * 256 + remapbuf[j]];
        return;
    }
    BuildCells();
    BuildOrder();
    for (s = 0; s < numpalookups; s++)
        for (j = 0; j < 256; j++)
        {
            for (c = 0; c < 3; c++)
            {
                int32_t p = palette[remapbuf[j] * 3 + c];

                t[c] = p + Floor16((fog[c] - p) * 2048 * s);
            }
            table[s * 256 + j] = Closest(t);
        }
}
