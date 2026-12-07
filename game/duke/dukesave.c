/* SPDX-License-Identifier: GPL-2.0-only */
/* Written from docs/specs/duke-save.md 5.2; with sections 2, 3, 4 and 5.3 (game.c saveplayer's parts); see game/duke/LICENSE. */
/* Saved games (docs/specs/duke-save.md, D30): game_save, game_save_sink,
 * game_load, game_save_tables and game_save_free on the engine's save path
 * (Blood's scheme: the stream S, XORed with the base the cart rebuilds after
 * game_new and the map start, free records cleared, coded).
 *
 * One stream, three uses: count (the layout, game_save_tables), write (a
 * sink) and read (game_load). A save is for the build that wrote it: records
 * are their in-memory bytes. The game's records hold no pointers (the
 * player's palette is an id; an actor's script positions are the
 * reference's word offsets, section 3); the two tables of pointers into the
 * world are written as 4-byte tokens: kind << 28 | index << 8 | byte offset
 * of the member in its record (kind 0 sector, 1 wall, 2 sprite), NULL
 * 0xFFFFFFFF.
 *
 * Layout, every part fixed by the map's counts (numsectors, numwalls) and
 * by constants, none by play (5.2):
 *   header (8 words: magic, the compiled script's CRC-32 (refused on
 *   mismatch), numsectors, numwalls, pool, players, spriteqamount, 0);
 *   the globals (the generators and the draws since map start, the
 *   every-other-tick counter, the ticks since map start (totalclock is 4
 *   times them), the conveyor friction, the counters and level state the
 *   simulation reads; section 2's rule: put back as saved);
 *   the settings (user_defs, the front end's options kept at a load);
 *   the player records (one per player), the 16 start records, the
 *   connection list, the frag table;
 *   the cyclers, animated walls, effector points, sprite queue, mirrors,
 *   clouds, the 64 sector animations (targets as tokens, those past the
 *   count zero), the interpolation list (targets as tokens, past the count
 *   zero);
 *   sectors, walls; the sprite table (pool records, game_save_tables'
 *   table 0: a free slot keeps picnum, filler, sectnum and statnum, 4.1),
 *   Numsprites and the six list arrays (the free list's order); the 2D
 *   map's sector bits; the actor records (table 1: a free record keeps its
 *   hit angle, floorz and ceilingz, 4.1).
 * A load rewrites no wall and resets no timing state (section 2's rule);
 * the effects stop and the level's song starts again (duke-audio.md 6.2). */
#include "duke3d.h"
#include "dukecon.h"
#include "dukehash.h"

typedef char DukeSaveRecords[sizeof(struct weaponhit) == 72 ? 1 : -1];

extern int lastvisinc;

#define DUKE_SAVE_MAGIC 0x444B5031u /* "DKP1" */
#define DUKE_SAVE_NULL 0xFFFFFFFFu

enum { kCount, kWrite, kRead };
static int nMode;
static const uint8_t *pIn;
static uint32_t nPos, nSize;
static void (*pSink)(const uint8_t *, uint32_t, void *);
static void *pSinkCtx;
static int bBad; /* a read token named nothing, or the stream ran short */

enum { kTableSprite, kTableActor, kTables };
static uint32_t layout[kTables];

static UNIT_CODE(gsave) void Io(void *p, uint32_t n)
{
    if (nMode == kWrite && n)
        pSink((const uint8_t *)p, n, pSinkCtx);
    else if (nMode == kRead)
    {
        if (nPos + n > nSize)
        {
            bBad = 1;
            memset(p, 0, n);
            nPos = nSize;
            return;
        }
        memcpy(p, pIn + nPos, n);
    }
    nPos += n;
}

/* The stream reached table t: in count mode its offset is recorded, when
 * writing it must be where the count put it. */
static UNIT_CODE(gsave) void Mark(int t)
{
    if (nMode == kCount)
        layout[t] = nPos;
    else if (nMode == kWrite && nPos != layout[t])
        sys_error("duke save: table %d at %lu, not %lu", t, (unsigned long)nPos, (unsigned long)layout[t]);
}

/* ---- tokens (section 3) ---- */

static UNIT_CODE(gsave) uint32_t Token(const int *p)
{
    const uint8_t *b = (const uint8_t *)p;
    const uint8_t *s = (const uint8_t *)sector, *w = (const uint8_t *)wall, *sp = (const uint8_t *)sprite;
    uint32_t d;

    if (!p)
        return DUKE_SAVE_NULL;
    if (b >= s && b < s + sizeof(sectortype) * (size_t)numsectors)
        return d = (uint32_t)(b - s), 0u << 28 | (d / sizeof(sectortype)) << 8 | d % sizeof(sectortype);
    if (b >= w && b < w + sizeof(walltype) * (size_t)numwalls)
        return d = (uint32_t)(b - w), 1u << 28 | (d / sizeof(walltype)) << 8 | d % sizeof(walltype);
    if (b >= sp && b < sp + sizeof(spritetype) * (size_t)build_spritepool)
        return d = (uint32_t)(b - sp), 2u << 28 | (d / sizeof(spritetype)) << 8 | d % sizeof(spritetype);
    sys_error("duke save: a pointer into no world table");
    return DUKE_SAVE_NULL;
}

static UNIT_CODE(gsave) int *Untoken(uint32_t t)
{
    uint32_t kind = t >> 28, index = (t >> 8) & 0xFFFFFu, off = t & 0xFFu;

    if (t == DUKE_SAVE_NULL)
        return NULL;
    if (off & 3u)
        bBad = 1;
    else if (kind == 0 && index < (uint32_t)numsectors && off < sizeof(sectortype))
        return (int *)((uint8_t *)&sector[index] + off);
    else if (kind == 1 && index < (uint32_t)numwalls && off < sizeof(walltype))
        return (int *)((uint8_t *)&wall[index] + off);
    else if (kind == 2 && index < (uint32_t)build_spritepool && off < sizeof(spritetype))
        return (int *)((uint8_t *)&sprite[index] + off);
    else
        bBad = 1;
    return NULL;
}

/* `count` pointers of `ptrs` as tokens, those from `live` on zero
 * (written as NULL). */
static UNIT_CODE(gsave) void Pointers(int **ptrs, int count, int live)
{
    int i;

    for (i = 0; i < count; i++)
    {
        uint32_t t = nMode == kWrite && i < live ? Token(ptrs[i]) : DUKE_SAVE_NULL;

        Io(&t, sizeof(t));
        if (nMode == kRead)
            ptrs[i] = i < live ? Untoken(t) : NULL;
    }
}

/* `count` elements of `bytes` each at p, those from `live` on written as
 * zeros and cleared by a load. */
static UNIT_CODE(gsave) void Live(void *p, uint32_t bytes, int count, int live)
{
    uint8_t *b = p;
    int i;

    if (live < 0)
        live = 0;
    if (live > count)
        live = count;
    Io(b, bytes * (uint32_t)live);
    for (i = live; i < count; i++)
    {
        if (nMode == kRead)
            Io(b + bytes * (uint32_t)i, bytes);
        else
        {
            uint8_t zero[16];
            uint32_t k;

            memset(zero, 0, sizeof(zero));
            for (k = 0; k < bytes; k += sizeof(zero))
                Io(zero, bytes - k < sizeof(zero) ? bytes - k : sizeof(zero));
        }
    }
}

/* ---- the stream ---- */

/* The generator's draws since the map start (the state hash's count,
 * dukehash.c): saved as a difference, so the base's absolute count (which
 * follows whatever ran before) stays out of the stream. */
static UNIT_CODE(gsave) void Draws(void)
{
    int32_t d = (int32_t)(duke_krand_draws - duke_draws_base);

    Io(&d, sizeof(d));
    if (nMode == kRead)
        duke_krand_draws = duke_draws_base + (uint32_t)d;
}

/* The globals the simulation reads (section 4, the timing state of 2). */
#define G(v) { &(v), sizeof(v) }
static const struct { void *p; uint32_t n; } kGlobals[] = {
    G(randomseed), G(global_random), G(lockclock), G(everyothertime), G(duke_ticks), G(movefifoplc),
    G(fricxv), G(fricyv), G(earthquaketime), G(camsprite), G(numplayersprites), G(lastvisinc),
    G(cameradist), G(cameraclock), G(tempwallptr), G(spriteqloc),
    G(connecthead), G(connectpoint2),
    G(numcyclers), G(numanimwalls), G(mirrorcnt), G(mirrorwall), G(mirrorsector),
    G(numclouds), G(clouds), G(cloudx), G(cloudy),
    G(animatecnt), G(numinterpolations), G(startofdynamicinterpolations) };
#undef G

static UNIT_CODE(gsave) void Globals(void)
{
    uint32_t k;

    for (k = 0; k < sizeof(kGlobals) / sizeof(kGlobals[0]); k++)
        Io(kGlobals[k].p, kGlobals[k].n);
    Draws();
    if (nMode == kRead)
        ototalclock = totalclock = 4 * (int32_t)duke_ticks;
}

/* The settings: the saved ones but the front end's options, which a load
 * keeps (the parental lock, as the reference's save leaves it out; the
 * player's view and control options). */
static UNIT_CODE(gsave) void Settings(void)
{
    struct user_defs keep;

    if (nMode != kRead)
    {
        Io(&ud, sizeof(ud));
        return;
    }
    keep = ud;
    Io(&ud, sizeof(ud));
    ud.lockout = keep.lockout;
    memcpy(ud.pwlockout, keep.pwlockout, sizeof(ud.pwlockout));
    ud.auto_run = keep.auto_run;
    ud.crosshair = keep.crosshair;
    ud.screen_size = keep.screen_size;
    ud.brightness = keep.brightness;
    ud.detail = keep.detail;
    ud.mouseflip = keep.mouseflip;
}

/* The game's tables (the state row's and the globals' arrays). */
static UNIT_CODE(gsave) void Tables(void)
{
    int i;

    Io(ps, sizeof(*ps) * (uint32_t)ud.multimode);
    Io(po, sizeof(*po) * MAXPLAYERS);
    Io(frags, sizeof(*frags) * MAXPLAYERS);
    Live(cyclers, sizeof(*cyclers), MAXCYCLERS, numcyclers);
    Live(animwall, sizeof(*animwall), MAXANIMWALLS, numanimwalls);
    Io(msx, sizeof(*msx) * 2048);
    Io(msy, sizeof(*msy) * 2048);
    Io(spriteq, sizeof(*spriteq) * 1024);
    Live(animatesect, sizeof(animatesect[0]), MAXANIMATES, animatecnt);
    Live(animategoal, sizeof(animategoal[0]), MAXANIMATES, animatecnt);
    Live(animatevel, sizeof(animatevel[0]), MAXANIMATES, animatecnt);
    Pointers(animateptr, MAXANIMATES, animatecnt);
    Live(oldipos, sizeof(*oldipos), MAXINTERPOLATIONS, numinterpolations);
    Pointers(curipos, MAXINTERPOLATIONS, numinterpolations);
    if (nMode == kRead)
        for (i = 0; i < MAXINTERPOLATIONS; i++)
            bakipos[i] = 0;
}

/* The world tables and their sprite lists, the 2D map's sector bits. */
static UNIT_CODE(gsave) void World(void)
{
    Io(sector, sizeof(sectortype) * (uint32_t)numsectors);
    Io(wall, sizeof(walltype) * (uint32_t)numwalls);
    Mark(kTableSprite);
    Io(sprite, sizeof(spritetype) * (uint32_t)build_spritepool);
    Io(&Numsprites, sizeof(Numsprites));
    Io(headspritesect, sizeof(headspritesect[0]) * (uint32_t)(numsectors + 1));
    Io(headspritestat, sizeof(headspritestat[0]) * (MAXSTATUS + 1));
    Io(prevspritesect, sizeof(prevspritesect[0]) * (uint32_t)build_spritepool);
    Io(nextspritesect, sizeof(nextspritesect[0]) * (uint32_t)build_spritepool);
    Io(prevspritestat, sizeof(prevspritestat[0]) * (uint32_t)build_spritepool);
    Io(nextspritestat, sizeof(nextspritestat[0]) * (uint32_t)build_spritepool);
    Io(show2dsector, bitmap_size(numsectors));
    Mark(kTableActor);
    Io(hittype, sizeof(*hittype) * (uint32_t)build_spritepool);
}

static UNIT_CODE(gsave) void Header(uint32_t *h)
{
    h[0] = DUKE_SAVE_MAGIC;
    h[1] = duke_script_crc;
    h[2] = (uint32_t)numsectors;
    h[3] = (uint32_t)numwalls;
    h[4] = (uint32_t)build_spritepool;
    h[5] = (uint32_t)ud.multimode;
    h[6] = (uint32_t)spriteqamount;
    h[7] = 0;
}

static UNIT_CODE(gsave) void Stream(void)
{
    Globals();
    Settings();
    Tables();
    World();
}

static UNIT_CODE(gsave) uint32_t SaveAll(void)
{
    uint32_t h[8];

    Header(h);
    nMode = kCount;
    nPos = 0;
    Io(h, sizeof(h));
    Stream();
    nMode = kWrite;
    nPos = 0;
    Io(h, sizeof(h));
    Stream();
    return nPos;
}

static UNIT_CODE(gsave) int LoadAll(void)
{
    uint32_t h[8], want[8];

    Io(h, sizeof(h));
    Header(want);
    if (bBad || memcmp(h, want, sizeof(h)))
        return -1;
    Stream();
    /* the world tables were read back (b64/build.h) */
    build_walls_moved();
    build_sprites_restored();
    if (bBad || nPos != nSize)
        return -1;
    return 0;
}

UNIT_CODE(gsave) uint32_t b64_unit_gsave(uint32_t op)
{
    if (op == DUKE_GSAVE_SINK)
        return SaveAll();
    return (uint32_t)LoadAll();
}

/* ---- b64/game.h ---- */

uint32_t game_save_sink(void (*sink)(const uint8_t *bytes, uint32_t count, void *ctx), void *ctx)
{
    pSink = sink;
    pSinkCtx = ctx;
    return eng_code_run("gsave", DUKE_GSAVE_SINK);
}

typedef struct { uint8_t *buffer; uint32_t capacity, at; } save_buffer_t;

static void BufferSink(const uint8_t *bytes, uint32_t count, void *ctx)
{
    save_buffer_t *b = ctx;

    if (b->at < b->capacity)
        memcpy(b->buffer + b->at, bytes, count < b->capacity - b->at ? count : b->capacity - b->at);
    b->at += count;
}

uint32_t game_save(uint8_t *buffer, uint32_t capacity)
{
    save_buffer_t b;

    /* the reference saves matches too; the cart offers saves in single
     * player only (duke-save.md 5.6) */
    if (ud.multimode > 1)
        return 0xFFFFFFFFu;
    b.buffer = buffer;
    b.capacity = capacity;
    b.at = 0;
    return game_save_sink(BufferSink, &b);
}

int game_load(const uint8_t *buffer, uint32_t bytes)
{
    int r, i;

    nMode = kRead;
    pIn = buffer;
    nPos = 0;
    nSize = bytes;
    bBad = 0;
    r = (int)eng_code_run("gsave", DUKE_GSAVE_LOAD);
    if (r)
        return r;
    // the view's own state follows the loaded records (duke-view.md 12)
    for (i = 0; i < MAXSPRITES; i++)
        duke_view_dispic(i, hittype[i].dispicnum);
    duke_view_loaded();
    // the effects stop, the level's song again (duke-audio.md 6.2)
    FX_StopAllSounds();
    if (music_select < 44)
        playmusic(music_fn[music_select / 11][music_select % 11]);
    return 0;
}

/* The two tables whose free records a save need not keep (5.3), at the
 * offsets the last save's count pass found (they follow from the map's
 * counts alone); none before a save. Resident, no unit: the engine asks
 * from its own save unit. */
int32_t game_save_tables(game_save_table_t *out, int32_t max)
{
    int32_t n;

    if (!layout[kTableActor])
        return 0;
    for (n = 0; n < kTables && n < max; n++)
    {
        game_save_table_t *t = &out[n];

        memset(t, 0, sizeof(*t));
        t->offset = layout[n];
        t->count = (uint32_t)build_spritepool;
        if (n == kTableSprite)
        {
            t->record_bytes = sizeof(spritetype);
            t->nkeep = 4;
            t->keep[0].off = offsetof(spritetype, picnum);
            t->keep[0].len = sizeof(sprite[0].picnum);
            t->keep[1].off = offsetof(spritetype, filler);
            t->keep[1].len = sizeof(sprite[0].filler);
            t->keep[2].off = offsetof(spritetype, sectnum);
            t->keep[2].len = sizeof(sprite[0].sectnum);
            t->keep[3].off = offsetof(spritetype, statnum);
            t->keep[3].len = sizeof(sprite[0].statnum);
        }
        else
        {
            t->record_bytes = sizeof(struct weaponhit);
            t->nkeep = 2;
            t->keep[0].off = offsetof(struct weaponhit, ang);
            t->keep[0].len = sizeof(hittype[0].ang);
            t->keep[1].off = offsetof(struct weaponhit, floorz);
            t->keep[1].len = sizeof(hittype[0].floorz) + sizeof(hittype[0].ceilingz);
        }
    }
    return n;
}

int32_t game_save_free(int32_t table, int32_t record)
{
    if ((table == kTableSprite || table == kTableActor) && record >= 0 && record < build_spritepool)
        return sprite[record].statnum == MAXSTATUS;
    return 0;
}
