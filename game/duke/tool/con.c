/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/game.c at 55c5f95 (compilecons and the group-file reads it makes); see game/duke/LICENSE. */
/* The CON tool (duke-cook.md 4): runs the game's own compiler (gamedef.c
 * built with DUKE_CON_COMPILER) on GAME.CON, with the DEFS.CON and
 * USER.CON it includes, read from the group file, and writes
 *   OUT/con.bin        the compiled image (dukecon.c's layout)
 *   OUT/con-names.txt  the files the compiled tables name: sounds, songs
 *                      and maps, upper case, sorted, one per line.
 *   OUT/con-sounds.txt the sound table as the compiler leaves it: per defined
 *                      sound one line `number FILE pitchstart pitchend
 *                      priority flags` (decimal; flags as the game's bit
 *                      byte), in number order (the cook's UI sound records).
 * Usage: duke-con GRP OUT */
#include <stdarg.h>
#include "duke3d.h"
#include "dukecon.h"
#undef exit

/* ---- what the compiler reaches outside gamedef.c ---- */
char duke3dgrp[BMAX_PATH + 1] = "DUKE3D.GRP";

void gameexit(const char *t)
{
    fprintf(stderr, "duke-con: %s\n", t);
    exit(1);
}

void buildprintf(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

int wm_ynbox(const char *name, const char *fmt, ...)
{
    (void)name; (void)fmt;
    return 0;
}

void sys_error(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    fprintf(stderr, "duke-con: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

/* ---- the group file (duke-data.md 1) ---- */
typedef struct { char name[13]; uint32_t offset, size; } grp_entry_t;
static uint8_t *grp;
static grp_entry_t *entries;
static uint32_t entryCount;
static struct { const uint8_t *p; uint32_t size, at; int used; } files[8];

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static const uint8_t *grp_find(const char *name, uint32_t *size)
{
    uint32_t i;

    for (i = 0; i < entryCount; i++)
        if (!strcasecmp(entries[i].name, name))
        {
            *size = entries[i].size;
            return grp + entries[i].offset;
        }
    return NULL;
}

int kopen4load(const char *filename, char searchfirst)
{
    int h;
    uint32_t size;
    const uint8_t *p;

    (void)searchfirst;
    p = grp_find(filename, &size);
    if (!p)
        return -1;
    for (h = 0; h < 8 && files[h].used; h++)
        ;
    if (h == 8)
        gameexit("too many open files");
    files[h].p = p;
    files[h].size = size;
    files[h].at = 0;
    files[h].used = 1;
    return h;
}

int32_t kread(int h, void *buffer, int32_t leng)
{
    uint32_t n = files[h].size - files[h].at;

    if ((uint32_t)leng < n)
        n = (uint32_t)leng;
    memcpy(buffer, files[h].p + files[h].at, n);
    files[h].at += n;
    return (int32_t)n;
}

int32_t kfilelength(int h)
{
    return (int32_t)files[h].size;
}

void kclose(int h)
{
    if (h >= 0 && h < 8)
        files[h].used = 0;
}

/* ---- SHA-256 (FIPS 180-4) of the three CON files ---- */
static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(uint32_t h[8], const uint8_t *b)
{
    uint32_t w[64], a, bb, c, d, e, f, g, hh, t1, t2;
    int i;

    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
    for (i = 16; i < 64; i++)
        w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7] +
               (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
    a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (i = 0; i < 64; i++)
    {
        t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & bb) ^ (a & c) ^ (bb & c));
        hh = g, g = f, f = e, e = d + t1, d = c, c = bb, bb = a, a = t1 + t2;
    }
    h[0] += a, h[1] += bb, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
}

static void sha256(const uint8_t *data, uint32_t n, uint8_t out[32])
{
    uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    uint8_t tail[128];
    uint32_t i, rest = n & 63u, tn = rest < 56 ? 64 : 128;
    uint64_t bits = (uint64_t)n * 8;

    for (i = 0; i + 64 <= n; i += 64)
        sha256_block(h, data + i);
    memset(tail, 0, sizeof(tail));
    memcpy(tail, data + i, rest);
    tail[rest] = 0x80;
    for (i = 0; i < 8; i++)
        tail[tn - 1 - i] = (uint8_t)(bits >> (8 * i));
    for (i = 0; i < tn; i += 64)
        sha256_block(h, tail + i);
    for (i = 0; i < 32; i++)
        out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

/* ---- the names list ---- */
static char names[600][16];
static int nameCount;

static void add_name(const char *s)
{
    char n[16];
    int i;

    for (i = 0; s[i] && i < 15; i++)
        n[i] = (char)toupper((unsigned char)s[i]);
    n[i] = 0;
    if (!n[0])
        return;
    for (i = 0; i < nameCount; i++)
        if (!strcmp(names[i], n))
            return;
    if (nameCount == 600)
        gameexit("more than 600 names");
    strcpy(names[nameCount++], n);
}

static int cmp_name(const void *a, const void *b)
{
    return strcmp(a, b);
}

static uint8_t image[512 * 1024];

int main(int argc, char **argv)
{
    static const char *const cons[3] = { "GAME.CON", "DEFS.CON", "USER.CON" };
    uint8_t sha[3][32];
    uint32_t size, i, bytes;
    FILE *f;
    char path[1024];
    long fsize;
    int k, j;

    if (argc != 3)
    {
        fprintf(stderr, "usage: duke-con GRP OUT\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f)
        gameexit("cannot open the group file");
    fseek(f, 0, SEEK_END);
    fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    grp = malloc((size_t)fsize);
    if (!grp || fread(grp, 1, (size_t)fsize, f) != (size_t)fsize || fsize < 16 || memcmp(grp, "KenSilverman", 12))
        gameexit("not a group file");
    fclose(f);
    entryCount = le32(grp + 12);
    entries = calloc(entryCount, sizeof(*entries));
    for (i = 0, size = 16 + 16 * entryCount; i < entryCount; i++)
    {
        memcpy(entries[i].name, grp + 16 + 16 * i, 12);
        entries[i].size = le32(grp + 28 + 16 * i);
        entries[i].offset = size;
        size += entries[i].size;
        if (size > (uint32_t)fsize)
            gameexit("group file entry past the end");
    }
    for (k = 0; k < 3; k++)
    {
        const uint8_t *p = grp_find(cons[k], &size);

        if (!p)
            gameexit("a CON file is missing from the group file");
        sha256(p, size, sha[k]);
    }

    /* compilecons */
    loadfromgrouponly = 1;
    label = calloc(MAXLABELS, MAXLABELLEN);
    labelcode = calloc(MAXLABELS, sizeof(int));
    labeltype = calloc(MAXLABELS, sizeof(char));
    loadefs("GAME.CON");
    if (error)
        gameexit("the CON files did not compile");

    bytes = duke_con_write(image, sizeof(image), (const uint8_t (*)[32])sha);
    if (bytes > sizeof(image))
        gameexit("the image exceeds the tool's buffer");
    snprintf(path, sizeof(path), "%s/con.bin", argv[2]);
    f = fopen(path, "wb");
    if (!f || fwrite(image, 1, bytes, f) != bytes || fclose(f))
        gameexit("cannot write con.bin");

    for (k = 0; k < NUM_SOUNDS; k++)
        add_name(sounds[k]);
    for (k = 0; k < 4; k++)
        for (j = 0; j < 11; j++)
            add_name(music_fn[k][j]);
    for (k = 0; k < 4; k++)
        add_name(env_music_fn[k]);
    for (k = 0; k < 44; k++)
        add_name(level_file_names[k]);
    qsort(names, (size_t)nameCount, sizeof(names[0]), cmp_name);
    snprintf(path, sizeof(path), "%s/con-names.txt", argv[2]);
    f = fopen(path, "w");
    if (!f)
        gameexit("cannot write con-names.txt");
    for (k = 0; k < nameCount; k++)
        fprintf(f, "%s\n", names[k]);
    if (fclose(f))
        gameexit("cannot write con-names.txt");
    snprintf(path, sizeof(path), "%s/con-sounds.txt", argv[2]);
    f = fopen(path, "w");
    if (!f)
        gameexit("cannot write con-sounds.txt");
    for (j = 0, k = 0; k < NUM_SOUNDS; k++)
        if (sounds[k][0])
        {
            char upper[16];
            int c;

            for (c = 0; sounds[k][c] && c < 15; c++)
                upper[c] = (char)toupper((unsigned char)sounds[k][c]);
            upper[c] = 0;
            fprintf(f, "%d %s %d %d %d %d\n", k, upper, soundps[k], soundpe[k], soundpr[k], soundm[k]);
            j++;
        }
    if (fclose(f))
        gameexit("cannot write con-sounds.txt");
    printf("duke-con: %u script words, %d labels, %u image bytes, %d names, %d sounds\n",
        (unsigned)(scriptptr - script), labelcnt, (unsigned)bytes, nameCount, j);
    return 0;
}
