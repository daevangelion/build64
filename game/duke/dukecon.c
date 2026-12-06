/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/gamedef.c at 55c5f95 (the compiler's result as a resource); see game/duke/LICENSE. */
/* The compiled CON image (duke-cook.md 4; resource ENG_RES_CON 0, section
 * 43): what the game's compiler leaves at boot (gamedef.c loadefs), made on
 * the host by tool/con.c with the game's own compiler and read here at
 * game_init. One table of the compiler's globals (conFields) serves the
 * writer and the reader, so the layout has one definition.
 *
 * Layout, all integers big endian:
 *   0    "DCON"
 *   4    u32 version (DUKE_CON_VERSION)
 *   8    SHA-256 of GAME.CON, DEFS.CON, USER.CON (3 x 32 bytes)
 *   104  u32 total bytes
 *   108  u32 script words W, u32 tiles T (MAXTILES), u32 fields F
 *   120  W x i32: the script words, positions encoded as the compiler
 *        writes them (gamedef.c encodescriptptr: INT_MIN + word offset)
 *   then T x i32: per tile the actor entry as a word offset (-1 none)
 *   then T bytes: per tile the actor type, padded to 4
 *   then per field of conFields its elements (1, 2 or 4 bytes each),
 *        padded to 4.
 * The cook stores the image unchanged and checks the magic, version and
 * hashes (DukeCook, 2026-12-06). */
#include "duke3d.h"
#include "dukecon.h"

/* A field of the image: the bytes are copied to p, or (game build, byte
 * tables only) *place is set to them in the image, read in place. */
typedef struct { void *p; uint8_t size; uint32_t bytes; void **place; } con_field_t;

#define F1(x) { (void *)(x), 1, (uint32_t)sizeof(x), NULL }
#define F2(x) { (void *)(x), 2, (uint32_t)sizeof(x), NULL }
#define F4(x) { (void *)(x), 4, (uint32_t)sizeof(x), NULL }
#define V1(x) { (void *)&(x), 1, (uint32_t)sizeof(x), NULL }
#define V2(x) { (void *)&(x), 2, (uint32_t)sizeof(x), NULL }
#define V4(x) { (void *)&(x), 4, (uint32_t)sizeof(x), NULL }
#ifdef DUKE_CON_TOOL
#define P1(x, n) { (void *)(x), 1, (uint32_t)(n), NULL }
#else
#define P1(x, n) { NULL, 1, (uint32_t)(n), (void **)&(x) }
#endif

/* Every global the compiler writes (gamedef.c parsecommand, loadefs), in
 * image order; the message slots are in the game state row in the game
 * (dukemem.c), so the table is made when it is used. */
#define CON_FIELDS 38u
static void con_fields(con_field_t *out)
{
    const con_field_t f[CON_FIELDS] = {
    P1(volume_names, 4 * 33), P1(skill_names, 5 * 33), P1(level_names, 44 * 33), P1(level_file_names, 44 * 128),
    F4(partime), F4(designertime), { (void *)fta_quotes, 1, NUMOFFIRSTTIMEACTIVE * 64u, NULL },
    P1(sounds, NUM_SOUNDS * 14),
    F2(soundps), F2(soundpe), F1(soundpr), F1(soundm), F2(soundvo),
    P1(music_fn, 4 * 11 * 13), P1(env_music_fn, 4 * 13), F1(betaname),
    V4(conversion), V4(ud.const_visibility), V4(impact_damage), V4(max_player_health),
    V4(max_armour_amount), V4(respawnactortime), V4(respawnitemtime), V4(dukefriction), V4(gc),
    V4(rpgblastradius), V4(pipebombblastradius), V4(shrinkerblastradius), V4(tripbombblastradius),
    V4(morterblastradius), V4(bouncemineblastradius), V4(seenineblastradius),
    F4(max_ammo_amount), V1(camerashitable), V4(numfreezebounces), V1(freezerhurtowner),
    V2(spriteqamount), V1(lasermode),
    };

    memcpy(out, f, sizeof(f));
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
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

uint32_t duke_con_write(uint8_t *out, uint32_t capacity, const uint8_t sha[3][32])
{
    uint32_t words = (uint32_t)(scriptptr - script), at = DUKE_CON_HEADER, f, i, need;
    con_field_t conFields[CON_FIELDS];

    con_fields(conFields);
    need = DUKE_CON_HEADER + 4 * words + 4 * MAXTILES + pad4(MAXTILES);
    for (f = 0; f < CON_FIELDS; f++)
        need += pad4(conFields[f].bytes);
    if (need > capacity)
        return need;
    memset(out, 0, need);
    memcpy(out, "DCON", 4);
    put32(out + 4, DUKE_CON_VERSION);
    memcpy(out + 8, sha, 96);
    put32(out + 104, need);
    put32(out + 108, words);
    put32(out + 112, MAXTILES);
    put32(out + 116, CON_FIELDS);
    for (i = 0; i < words; i++, at += 4)
        put32(out + at, (uint32_t)script[i]);
    for (i = 0; i < MAXTILES; i++, at += 4)
        put32(out + at, actorscrptr[i] ? (uint32_t)(actorscrptr[i] - script) : 0xFFFFFFFFu);
    for (i = 0; i < MAXTILES; i++)
        out[at + i] = (uint8_t)actortype[i];
    at += pad4(MAXTILES);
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
                out[at + i] = (uint8_t)(v >> 8);
                out[at + i + 1] = (uint8_t)v;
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
    return need;
}
#else
#if !B_BIG_ENDIAN
/* The host's copy of the words in its own byte order; the cart runs the
 * resource's words and per-tile entries in place. */
static int hostScript[MAXSCRIPTSIZE + 16];
static int32_t hostEntry[MAXTILES];
#endif
const int32_t *duke_actor_entry;
const unsigned char *actortype;

UNIT_CODE(gstart) void duke_con_load(void)
{
    uint32_t bytes, words, tiles, fields, at = DUKE_CON_HEADER, f, i;
    const uint8_t *img = eng_res(ENG_RES_CON, 0, &bytes);
    con_field_t conFields[CON_FIELDS];

    con_fields(conFields);
    if (!img || bytes < DUKE_CON_HEADER || memcmp(img, "DCON", 4))
        sys_error("duke: no compiled CON image (ENG_RES_CON 0)");
    if (be32(img + 4) != DUKE_CON_VERSION)
        sys_error("duke: CON image version %lu, the game reads %d", (unsigned long)be32(img + 4), DUKE_CON_VERSION);
    words = be32(img + 108);
    tiles = be32(img + 112);
    fields = be32(img + 116);
    if (be32(img + 104) != bytes || tiles != MAXTILES || fields != CON_FIELDS || words > MAXSCRIPTSIZE)
        sys_error("duke: CON image of %lu bytes, %lu words, %lu tiles, %lu fields does not fit the game's tables",
            (unsigned long)bytes, (unsigned long)words, (unsigned long)tiles, (unsigned long)fields);
#if B_BIG_ENDIAN
    script = (int *)(uintptr_t)(img + at);
    duke_actor_entry = (const int32_t *)(img + at + 4 * words);
#else
    for (i = 0; i < words; i++)
        hostScript[i] = (int)be32(img + at + 4 * i);
    script = hostScript;
    for (i = 0; i < MAXTILES; i++)
        hostEntry[i] = (int32_t)be32(img + at + 4 * words + 4 * i);
    duke_actor_entry = hostEntry;
#endif
    at += 4 * words + 4 * MAXTILES;
    actortype = img + at;
    at += pad4(MAXTILES);
    for (f = 0; f < CON_FIELDS; f++)
    {
        const con_field_t *c = &conFields[f];
        uint8_t *dst = c->p;

        if (c->place)
        {
            *c->place = (void *)(uintptr_t)(img + at);
            at += pad4(c->bytes);
            continue;
        }
        for (i = 0; i < c->bytes; i += c->size)
        {
            if (c->size == 1)
                dst[i] = img[at + i];
            else if (c->size == 2)
            {
                uint16_t v = (uint16_t)(img[at + i] << 8 | img[at + i + 1]);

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
}
#endif
