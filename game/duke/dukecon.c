/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/gamedef.c at 55c5f95 (the compiler's result as a resource); see game/duke/LICENSE. */
/* The compiled CON image (duke-cook.md 4; resource ENG_RES_CON 0, section
 * 43): what the game's compiler leaves at boot (gamedef.c loadefs), made on
 * the host by tool/con.c with the game's own compiler and read here at
 * game_init. It holds only what the run time reads: the compiler's label
 * names and values are never carried.
 *
 * Layout (version 2), all integers big endian, every part 4-aligned:
 *   0    "DCON"
 *   4    u32 version (DUKE_CON_VERSION)
 *   8    SHA-256 of GAME.CON, DEFS.CON, USER.CON (3 x 32 bytes)
 *   104  u32 total bytes
 *   108  u32 script words W, u32 actors A, u32 fields F
 *   120  W x i32: the script words, positions encoded as the compiler
 *        writes them (gamedef.c encodescriptptr: INT_MIN + word offset)
 *   then A x 8 bytes, ascending by tile: u16 tile, u8 actor type, u8 0,
 *        i32 the actor's entry as a word offset (the tiles with an actor:
 *        207 of 5,125 with the Atomic scripts)
 *   then per field of conFields its elements (1, 2 or 4 bytes each),
 *        padded to 4: the compiler's numbers
 *   then the string tables, in conStrings order, each: u16 n, u16 blob
 *        bytes B, n x u16 offset into the blob, the blob (NUL-terminated
 *        strings; offset 0 is the empty string), padded to 4.
 * The cook stores the image unchanged and checks the magic, version and
 * hashes (DukeCook, 2026-12-06). */
#include "duke3d.h"
#include "dukecon.h"

/* A field of the image: copied to p (the numbers). */
typedef struct { void *p; uint8_t size; uint32_t bytes; } con_field_t;

#define F1(x) { (void *)(x), 1, (uint32_t)sizeof(x) }
#define F2(x) { (void *)(x), 2, (uint32_t)sizeof(x) }
#define F4(x) { (void *)(x), 4, (uint32_t)sizeof(x) }
#define V1(x) { (void *)&(x), 1, (uint32_t)sizeof(x) }
#define V2(x) { (void *)&(x), 2, (uint32_t)sizeof(x) }
#define V4(x) { (void *)&(x), 4, (uint32_t)sizeof(x) }

/* The numbers the compiler writes (gamedef.c parsecommand), in image
 * order. */
static const con_field_t conFields[] = {
    F4(partime), F4(designertime), F2(soundps), F2(soundpe), F1(soundpr), F1(soundm), F2(soundvo),
    V4(conversion), V4(ud.const_visibility), V4(impact_damage), V4(max_player_health),
    V4(max_armour_amount), V4(respawnactortime), V4(respawnitemtime), V4(dukefriction), V4(gc),
    V4(rpgblastradius), V4(pipebombblastradius), V4(shrinkerblastradius), V4(tripbombblastradius),
    V4(morterblastradius), V4(bouncemineblastradius), V4(seenineblastradius),
    F4(max_ammo_amount), V1(camerashitable), V4(numfreezebounces), V1(freezerhurtowner),
    V2(spriteqamount), V1(lasermode),
};
#define CON_FIELDS ((uint32_t)(sizeof(conFields) / sizeof(conFields[0])))

/* The compiler's string tables, in image order: name, entries, the
 * compiler's fixed entry size. The game reads them through tables of
 * pointers into the image (names) or copies them (the message slots, which
 * play writes, and betaname). */
#define CON_STRINGS(X) \
    X(volume_names, 4, 33) X(skill_names, 5, 33) X(level_names, 44, 33) X(level_file_names, 44, 128) \
    X(sounds, NUM_SOUNDS, 14) X(music_fn, 44, 13) X(env_music_fn, 4, 13) X(fta_quotes, NUMOFFIRSTTIMEACTIVE, 64) \
    X(betaname, 1, 80)

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t be16(const uint8_t *p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

static uint32_t pad4(uint32_t n)
{
    return (n + 3u) & ~3u;
}

#ifdef DUKE_CON_TOOL
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

/* One string table at out + at (or only its size with out NULL): n entries
 * of `size` bytes each in `table`. */
static uint32_t put_strings(uint8_t *out, uint32_t at, const char *table, uint32_t n, uint32_t size)
{
    uint32_t i, blob = 1, start = at + 4 + 2 * n;

    for (i = 0; i < n; i++)
    {
        const char *s = table + i * size;
        uint32_t len = (uint32_t)strnlen(s, size);

        if (out)
        {
            put16(out + at + 4 + 2 * i, len ? blob : 0);
            memcpy(out + start + blob, s, len);
            out[start + blob + len] = 0;
        }
        if (len)
            blob += len + 1;
    }
    if (out)
    {
        put16(out + at, n);
        put16(out + at + 2, blob);
        out[start] = 0;
    }
    if (blob > 0xFFFF)
        sys_error("duke-con: a string table exceeds 64 KiB");
    return pad4(4 + 2 * n + blob);
}

uint32_t duke_con_write(uint8_t *out, uint32_t capacity, const uint8_t sha[3][32])
{
    uint32_t words = (uint32_t)(scriptptr - script), actors = 0, at, f, i, need;

    for (i = 0; i < MAXTILES; i++)
        actors += actorscrptr[i] != NULL;
    need = DUKE_CON_HEADER + 4 * words + 8 * actors;
    for (f = 0; f < CON_FIELDS; f++)
        need += pad4(conFields[f].bytes);
#define X(name, n, size) need += put_strings(NULL, 0, (const char *)name, n, size);
    CON_STRINGS(X)
#undef X
    if (need > capacity)
        return need;
    memset(out, 0, need);
    memcpy(out, "DCON", 4);
    put32(out + 4, DUKE_CON_VERSION);
    memcpy(out + 8, sha, 96);
    put32(out + 104, need);
    put32(out + 108, words);
    put32(out + 112, actors);
    put32(out + 116, CON_FIELDS);
    at = DUKE_CON_HEADER;
    for (i = 0; i < words; i++, at += 4)
        put32(out + at, (uint32_t)script[i]);
    for (i = 0; i < MAXTILES; i++)
        if (actorscrptr[i])
        {
            put16(out + at, i);
            out[at + 2] = (uint8_t)actortype[i];
            put32(out + at + 4, (uint32_t)(actorscrptr[i] - script));
            at += 8;
        }
    for (f = 0; f < CON_FIELDS; f++)
    {
        const con_field_t *c = &conFields[f];
        const uint8_t *src = c->p;

        for (i = 0; i < c->bytes; i += c->size)
        {
            if (c->size == 1)
                out[at + i] = src[i];
            else if (c->size == 2)
            {
                uint16_t v;

                memcpy(&v, src + i, 2);
                put16(out + at + i, v);
            }
            else
            {
                uint32_t v;

                memcpy(&v, src + i, 4);
                put32(out + at + i, v);
            }
        }
        at += pad4(c->bytes);
    }
#define X(name, n, size) at += put_strings(out, at, (const char *)name, n, size);
    CON_STRINGS(X)
#undef X
    return need;
}
#else
#if !B_BIG_ENDIAN
/* The host's copy of the words in its own byte order; the cart runs the
 * resource's words in place. */
static int hostScript[MAXSCRIPTSIZE + 16];
#endif
/* The actor list in the image (8-byte records, ascending by tile). */
static const uint8_t *conActors;
static uint32_t conActorCount;
uint32_t duke_script_crc;

/* The list record of tile t, NULL for a tile without an actor: a binary
 * search of the list. */
static const uint8_t *ActorRecord(int t)
{
    uint32_t lo = 0, hi = conActorCount;

    while (lo < hi)
    {
        uint32_t mid = (lo + hi) / 2, tile = be16(conActors + 8 * mid);

        if (tile == (uint32_t)t)
            return conActors + 8 * mid;
        if (tile < (uint32_t)t)
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

int *duke_actor_script(int t)
{
    const uint8_t *r = ActorRecord(t);

    return r ? script + be32(r + 4) : NULL;
}

unsigned char duke_actor_type(int t)
{
    const uint8_t *r = ActorRecord(t);

    return r ? r[2] : 0;
}

/* One string table: its pointers (into the image) set in `table`. */
static uint32_t get_strings(const uint8_t *img, uint32_t at, char **table, uint32_t n)
{
    uint32_t i, blob;
    const char *base;

    if (be16(img + at) != n)
        sys_error("duke: CON image string table of %lu entries, the game's has %lu", (unsigned long)be16(img + at),
            (unsigned long)n);
    blob = be16(img + at + 2);
    base = (const char *)img + at + 4 + 2 * n;
    for (i = 0; i < n; i++)
        table[i] = (char *)(uintptr_t)(base + be16(img + at + 4 + 2 * i));
    return pad4(4 + 2 * n + blob);
}

/* A copied string table (the message slots, betaname): n entries of `size`
 * bytes. */
static uint32_t copy_strings(const uint8_t *img, uint32_t at, char *dst, uint32_t n, uint32_t size)
{
    uint32_t i, blob = be16(img + at + 2);
    const char *base = (const char *)img + at + 4 + 2 * n;

    if (be16(img + at) != n)
        sys_error("duke: CON image string table of %lu entries, the game's has %lu", (unsigned long)be16(img + at),
            (unsigned long)n);
    for (i = 0; i < n; i++)
    {
        strncpy(dst + i * size, base + be16(img + at + 4 + 2 * i), size - 1);
        dst[i * size + size - 1] = 0;
    }
    return pad4(4 + 2 * n + blob);
}

UNIT_CODE(gstart) void duke_con_load(void)
{
    uint32_t bytes, words, fields, at = DUKE_CON_HEADER, f, i;
    const uint8_t *img = eng_res(ENG_RES_CON, 0, &bytes);

    if (!img || bytes < DUKE_CON_HEADER || memcmp(img, "DCON", 4))
        sys_error("duke: no compiled CON image (ENG_RES_CON 0)");
    if (be32(img + 4) != DUKE_CON_VERSION)
        sys_error("duke: CON image version %lu, the game reads %d", (unsigned long)be32(img + 4), DUKE_CON_VERSION);
    words = be32(img + 108);
    conActorCount = be32(img + 112);
    fields = be32(img + 116);
    if (be32(img + 104) != bytes || fields != CON_FIELDS || words > MAXSCRIPTSIZE || conActorCount > MAXTILES)
        sys_error("duke: CON image of %lu bytes, %lu words, %lu actors, %lu fields does not fit the game's tables",
            (unsigned long)bytes, (unsigned long)words, (unsigned long)conActorCount, (unsigned long)fields);
#if B_BIG_ENDIAN
    script = (int *)(uintptr_t)(img + at);
#else
    for (i = 0; i < words; i++)
        hostScript[i] = (int)be32(img + at + 4 * i);
    script = hostScript;
#endif
    for (i = 0, duke_script_crc = 0; i < words; i++)
    {
        const uint8_t *w = img + at + 4 * i;
        uint8_t le[4] = { w[3], w[2], w[1], w[0] };

        duke_script_crc = Bcrc32(le, 4, duke_script_crc);
    }
    at += 4 * words;
    conActors = img + at;
    at += 8 * conActorCount;
    for (f = 0; f < CON_FIELDS; f++)
    {
        const con_field_t *c = &conFields[f];
        uint8_t *dst = c->p;

        for (i = 0; i < c->bytes; i += c->size)
        {
            if (c->size == 1)
                dst[i] = img[at + i];
            else if (c->size == 2)
            {
                uint16_t v = (uint16_t)be16(img + at + i);

                memcpy(dst + i, &v, 2);
            }
            else
            {
                uint32_t v = be32(img + at + i);

                memcpy(dst + i, &v, 4);
            }
        }
        at += pad4(c->bytes);
    }
    if (conversion != (VOLUMEONE ? 13 : 14))
        sys_error("duke: CON conversion %d does not match edition %d", conversion, gametype);
    at += get_strings(img, at, volume_names, 4);
    at += get_strings(img, at, skill_names, 5);
    at += get_strings(img, at, level_names, 44);
    at += get_strings(img, at, level_file_names, 44);
    at += get_strings(img, at, sounds, NUM_SOUNDS);
    at += get_strings(img, at, &music_fn[0][0], 44);
    at += get_strings(img, at, env_music_fn, 4);
    at += copy_strings(img, at, &fta_quotes[0][0], NUMOFFIRSTTIMEACTIVE, 64);
    at += copy_strings(img, at, betaname, 1, 80);
    if (at != bytes)
        sys_error("duke: CON image of %lu bytes read to %lu", (unsigned long)bytes, (unsigned long)at);
}
#endif
