/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* make sw-derived: the palette swaps the game builds at boot, written for
 * the cook (docs/specs/sw-data.md 2).
 *
 *     sw-derived GRP OUTDIR
 *
 * Reads PALETTE.DAT of the GRP (768 bytes of 6-bit RGB, u16 shade count,
 * the shade table, the 256 x 256 translucency table), runs the game's own
 * InitPalette (colormap.c, built with SW_DERIVED) over the lookup maker
 * (lookup.c), and writes OUTDIR/palookup.bin (SWPL: u16 rows, u16 count,
 * per table u16 pal and its rows; every built table, pal 0 first) and
 * OUTDIR/transluc.bin (the translucency table as loaded). The make target
 * checks both against their SHA-256 (sw-derived/manifest.json's). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void InitPalette(void);

uint8_t palette[768];
uint8_t *palookup[256];
int32_t numpalookups;

/* lookup maker: game/sw/tool/lookup.c, from docs/specs/sw-data.md 2.1 */

static uint8_t *ReadFile(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data = NULL;

    if (f && !fseek(f, 0, SEEK_END) && (*size = ftell(f)) > 0 && !fseek(f, 0, SEEK_SET) &&
        (data = malloc((size_t)*size)) && fread(data, 1, (size_t)*size, f) != (size_t)*size)
    {
        free(data);
        data = NULL;
    }
    if (f)
        fclose(f);
    return data;
}

static uint32_t U32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* PALETTE.DAT of a GRP ("KenSilverman", u32 count, count x (12-byte name,
 * u32 size), the files in that order). */
static const uint8_t *GrpFile(const uint8_t *grp, long size, const char *name, uint32_t *bytes)
{
    uint32_t n, k, at;

    if (size < 16 || memcmp(grp, "KenSilverman", 12))
        return NULL;
    n = U32(grp + 12);
    if (n > (uint32_t)(size - 16) / 16)
        return NULL;
    at = 16 + n * 16;
    for (k = 0; k < n; k++)
    {
        const uint8_t *e = grp + 16 + k * 16;
        uint32_t len = U32(e + 12);

        if (len > (uint32_t)size - at)
            return NULL;
        if (!strncmp((const char *)e, name, 12))
        {
            *bytes = len;
            return grp + at;
        }
        at += len;
    }
    return NULL;
}

static int WriteFile(const char *dir, const char *name, const uint8_t *data, size_t bytes)
{
    char path[4096];
    FILE *f;
    int ok;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
    f = fopen(path, "wb");
    ok = f && fwrite(data, 1, bytes, f) == bytes;
    if (f && fclose(f))
        ok = 0;
    if (!ok)
        fprintf(stderr, "sw-derived: cannot write %s\n", path);
    return ok;
}

int main(int argc, char **argv)
{
    const uint8_t *pal;
    uint8_t *grp, *out, *p;
    uint32_t bytes, count = 0, k;
    long size = 0;

    if (argc != 3)
    {
        fprintf(stderr, "usage: sw-derived GRP OUTDIR\n");
        return 2;
    }
    if (!(grp = ReadFile(argv[1], &size)) || !(pal = GrpFile(grp, size, "PALETTE.DAT", &bytes)))
    {
        fprintf(stderr, "sw-derived: no PALETTE.DAT in %s\n", argv[1]);
        return 1;
    }
    numpalookups = bytes >= 770 ? pal[768] | pal[769] << 8 : 0;
    if (numpalookups < 1 || numpalookups > 32 || bytes != 770u + 256u * (uint32_t)numpalookups + 65536u)
    {
        fprintf(stderr, "sw-derived: PALETTE.DAT: %u bytes for %d shades\n", (unsigned)bytes, (int)numpalookups);
        return 1;
    }
    for (k = 0; k < 768; k++)
        if (pal[k] > 63)
        {
            fprintf(stderr, "sw-derived: PALETTE.DAT: the palette is not 6-bit\n");
            return 1;
        }
    memcpy(palette, pal, 768);
    palookup[0] = (uint8_t *)pal + 770;
    InitPalette();
    for (k = 0; k < 256; k++)
        count += palookup[k] != NULL;
    if (!(out = malloc(8 + count * (2 + 256u * (uint32_t)numpalookups))))
        return 1;
    memcpy(out, "SWPL", 4);
    out[4] = (uint8_t)numpalookups;
    out[5] = 0;
    out[6] = (uint8_t)count;
    out[7] = (uint8_t)(count >> 8);
    for (p = out + 8, k = 0; k < 256; k++)
        if (palookup[k])
        {
            p[0] = (uint8_t)k;
            p[1] = 0;
            memcpy(p + 2, palookup[k], 256u * (uint32_t)numpalookups);
            p += 2 + 256u * (uint32_t)numpalookups;
        }
    if (!WriteFile(argv[2], "palookup.bin", out, (size_t)(p - out)) ||
        !WriteFile(argv[2], "transluc.bin", pal + 770 + 256 * numpalookups, 65536))
        return 1;
    printf("sw-derived: %u tables of %d rows, %s/palookup.bin and transluc.bin\n", (unsigned)count, (int)numpalookups,
           argv[2]);
    return 0;
}
