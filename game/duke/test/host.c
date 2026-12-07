/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* Headless host harness for Duke Nukem 3D: reads the player's DUKE3D.GRP
 * at run time (math tables, palette, ART headers, the map) and the CON
 * image tool/con.c made, binds the world as the engine's loader does (pool
 * 2,048, head lists, the start sector by updatesector), starts the map
 * through b64/game.h and runs ticks, printing the state hash; or replays an
 * oracle set (test/replay.c).
 * Usage: duke-host --data DIR --con FILE [--map NAME] [--ticks N] [--every N]
 *        [--skill N] [--input PACKETS]... [--hashes FILE [--trace FILE]]
 *        [--negative] [--god] [--save-at T1,T2,... [--save-neg KIND]]
 * More than one --input: a dukematch of that many players with the
 * oracle's settings (duke-oracle-fixtures.md 1). --god: the god switch on
 * after the map start (the save sets' long runs, duke-save.md 7.1);
 * --save-at: a save and load at those ticks of a replay (test/saves.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "b64/game.h"
#include "engine/world/test/support.h"

enum { DUKE_HOST_POOL = 4096, DUKE_HOST_TILES = 5125, DUKE_HOST_CLIPLINES = 4096 };
int duke_replay(const char *const *inputs, int players, const char *hashes, const char *trace,
    void (*restart)(void));
extern int duke_replay_late;
void duke_fight_step(long t, game_input_t *in);
void duke_fight_measure(void);
void duke_fight_report(void);
void duke_undo_stop(void);
/* test/viewcheck.c: --view, --view-poison N, --pic DIR, --pic-shift N,
 * --view-record FILE (the checks run inside the replay). */
extern int duke_view_each_tick, duke_view_poison, duke_pic_shift;
extern const char *duke_pic_dir, *duke_view_record;
void duke_snd_host_off(void);
/* test/saves.c */
extern const char *duke_save_points;
extern int duke_save_neg;
void duke_save_fresh_base(void);
void duke_save_report(void);
void duke_save_god(void);
/* test/guard.c: --drop-closure, every closure empty (negative control). */
extern int duke_host_drop_closure;

typedef struct { char name[13]; uint32_t offset, size; } grp_entry_t;
static uint8_t *grp;
static grp_entry_t *entries;
static uint32_t entryCount;
static uint8_t *conImage;
static uint32_t conBytes;
static uint8_t resPalette[768];
static int32_t edition;
void duke_shareware_check(void);

int32_t eng_edition(void)
{
    return edition;
}

#ifndef HOST_GAME_STATE_BYTES
#define HOST_GAME_STATE_BYTES (1024 * 1024)
#endif
static uint8_t gameState[HOST_GAME_STATE_BYTES] __attribute__((aligned(16)));
static uint32_t gameStateUsed;
/* The map row's storage for the game's per-map tables (eng_map_alloc),
 * released by the next map load. */
#define HOST_MAP_BYTES (64 * 1024)
static uint8_t mapRow[HOST_MAP_BYTES] __attribute__((aligned(16)));
static uint32_t mapRowUsed;
uint32_t duke_mem_state_bytes(void);
uint32_t duke_mem_map_bytes(void);

void *eng_game_state_alloc(uint32_t bytes)
{
    void *p;

    bytes = (bytes + 15u) & ~15u;
    if (bytes > HOST_GAME_STATE_BYTES - gameStateUsed)
        sys_error("pool game state: %u bytes requested, %u of %u used", (unsigned)bytes, (unsigned)gameStateUsed,
            (unsigned)HOST_GAME_STATE_BYTES);
    p = gameState + gameStateUsed;
    gameStateUsed += bytes;
    return p;
}

void *eng_map_alloc(uint32_t bytes)
{
    void *p;

    bytes = (bytes + 15u) & ~15u;
    if (bytes > HOST_MAP_BYTES - mapRowUsed)
        sys_error("pool map: %u bytes requested, %u of %u used", (unsigned)bytes, (unsigned)mapRowUsed,
            (unsigned)HOST_MAP_BYTES);
    p = mapRow + mapRowUsed;
    mapRowUsed += bytes;
    return p;
}

/* The world tables, the tile tables and the game state and map rows, byte
 * for byte (test/viewcheck.c: unchanged by a drawn view). */
uint64_t duke_host_state_bytes(void)
{
    uint64_t h = 14695981039346656037ull;
    const uint8_t *parts[7];
    size_t sizes[7], i;
    int k;

    parts[0] = (const uint8_t *)sector, sizes[0] = sizeof(sectortype) * (size_t)numsectors;
    parts[1] = (const uint8_t *)wall, sizes[1] = sizeof(walltype) * (size_t)numwalls;
    parts[2] = (const uint8_t *)sprite, sizes[2] = sizeof(spritetype) * (size_t)build_spritepool;
    parts[3] = gameState, sizes[3] = gameStateUsed;
    parts[4] = mapRow, sizes[4] = mapRowUsed;
    parts[5] = (const uint8_t *)tilesiz, sizes[5] = sizeof(*tilesiz) * (size_t)numtiles;
    parts[6] = (const uint8_t *)picanm, sizes[6] = sizeof(*picanm) * (size_t)numtiles;
    for (k = 0; k < 7; k++)
        for (i = 0; i < sizes[k]; i++)
        {
            h ^= parts[k][i];
            h *= 1099511628211ull;
        }
    return h;
}

static void fail(const char *what)
{
    fprintf(stderr, "duke-host: %s\n", what);
    exit(1);
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static int16_t le16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }

static uint8_t *read_file(const char *path, uint32_t *bytes)
{
    FILE *f = fopen(path, "rb");
    long size;
    uint8_t *data;

    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc((size_t)size + 1);
    if (!data || fread(data, 1, (size_t)size, f) != (size_t)size)
        fail("cannot read a data file");
    fclose(f);
    *bytes = (uint32_t)size;
    return data;
}

static void grp_open(const char *path)
{
    uint32_t size, i, offset;

    grp = read_file(path, &size);
    if (!grp || size < 16 || memcmp(grp, "KenSilverman", 12))
        fail("not a group file");
    entryCount = le32(grp + 12);
    entries = calloc(entryCount, sizeof(*entries));
    offset = 16 + 16 * entryCount;
    for (i = 0; i < entryCount; i++)
    {
        memcpy(entries[i].name, grp + 16 + 16 * i, 12);
        entries[i].size = le32(grp + 28 + 16 * i);
        entries[i].offset = offset;
        offset += entries[i].size;
        if (offset > size)
            fail("group file entry past the end");
    }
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

/* The cook's resources the game reads: the CON image (type 11) and the
 * base palette. */
const void *eng_res(uint32_t type, int32_t id, uint32_t *bytes)
{
    const void *p = NULL;
    uint32_t n = 0;

    if (id == 0 && type == ENG_RES_CON)
        p = conImage, n = conBytes;
    else if (id == 0 && type == ENG_RES_PALETTE)
        p = resPalette, n = 768;
    if (bytes)
        *bytes = p ? n : 0;
    return p;
}

void eng_msg_to(int32_t player, const char *text, int32_t pal, int32_t priority)
{
    (void)player; (void)text; (void)pal; (void)priority;
}

void eng_msg(const char *text, int32_t pal, int32_t priority)
{
    eng_msg_to(-1, text, pal, priority);
}

void eng_tile_hint(int32_t tile)
{
    (void)tile;
}

static void load_tables(void)
{
    static int16_t sines[2048], arctans[640];
    uint32_t size;
    const uint8_t *p = grp_find("TABLES.DAT", &size);
    int i;

    if (!p || size < 5376)
        fail("TABLES.DAT missing");
    for (i = 0; i < 2048; i++)
        sines[i] = le16(p + 2 * i);
    for (i = 0; i < 640; i++)
        arctans[i] = le16(p + 4096 + 2 * i);
    if (tw_tables_generate() || !tw_tables_equal(sines, arctans))
        fail("TABLES.DAT differs from the generated tables");
    tw_tables_bind(sines, arctans);
    p = grp_find("PALETTE.DAT", &size);
    if (!p || size < 768)
        fail("PALETTE.DAT missing");
    memcpy(resPalette, p, 768);
}

/* The ART headers (docs/formats/src-art.md): sizes and picanm words. */
static int32_t load_art(void)
{
    int32_t count = 0, file;

    for (file = 0; file < 100; file++)
    {
        char name[16];
        uint32_t size;
        const uint8_t *p;
        int32_t first, last, t;

        snprintf(name, sizeof(name), "TILES%03d.ART", (int)file);
        p = grp_find(name, &size);
        if (!p)
            continue;
        first = (int32_t)le32(p + 8);
        last = (int32_t)le32(p + 12);
        if (first < 0 || last >= DUKE_HOST_TILES || last < first || size < 16 + 8u * (uint32_t)(last - first + 1))
            fail("ART header out of range");
        for (t = first; t <= last; t++)
        {
            int32_t n = last - first + 1, k = t - first;
            uint32_t word = le32(p + 16 + 4 * n + 4 * k);

            tilesiz[t].x = le16(p + 16 + 2 * k);
            tilesiz[t].y = le16(p + 16 + 2 * n + 2 * k);
            picanm[t].num = (uint8_t)(word & 63u);
            picanm[t].xofs = (int8_t)(uint8_t)(word >> 8);
            picanm[t].yofs = (int8_t)(uint8_t)(word >> 16);
            picanm[t].sf = (uint8_t)(((word >> 24) & 15u) | (word & 192u));
            picanm[t].extra = (uint8_t)(word >> 28);
            tileUpdatePicSiz(t);
        }
        if (last + 1 > count)
            count = last + 1;
    }
    /* the cook's tile table: tile 560 (the mirror) empty (duke-cook.md 9) */
    tilesiz[560].x = tilesiz[560].y = 0;
    tileUpdatePicSiz(560);
    return count;
}

/* A version 7 map file (docs/formats/src-map.md) as the engine's loader
 * binds it (duke-data.md 5.1): records as stored, the start sector by
 * updatesector from the file's start and sector. */
static void load_map(const char *map_name, game_map_t *map)
{
    char name[32];
    uint32_t size, at;
    const uint8_t *p;
    int32_t sectors, walls, sprites, i;
    int16_t sect;

    snprintf(name, sizeof(name), "%s.MAP", map_name);
    p = grp_find(name, &size);
    if (!p)
        fail("map not in DUKE3D.GRP");
    if (le32(p) != 7)
        fail("map version is not 7");
    memset(map, 0, sizeof(*map));
    map->version = 7;
    map->startx = (int32_t)le32(p + 4);
    map->starty = (int32_t)le32(p + 8);
    map->startz = (int32_t)le32(p + 12);
    map->startang = le16(p + 16);
    map->startsect = le16(p + 18);
    map->visibility = 512;
    at = 20;
    sectors = (uint16_t)le16(p + at);
    at += 2;
    if (at + 40u * (uint32_t)sectors + 2 > size)
        fail("map truncated");
    walls = (uint16_t)le16(p + at + 40 * sectors);
    sprites = (uint16_t)le16(p + at + 40 * sectors + 2 + 32 * walls);
    if (at + 40u * sectors + 2 + 32u * walls + 2 + 44u * sprites > size)
        fail("map truncated");
    tw_world_new(sectors, walls, sprites, DUKE_HOST_POOL, DUKE_HOST_TILES, DUKE_HOST_CLIPLINES);
    mapRowUsed = 0;
    memcpy(sector, p + at, 40u * (uint32_t)sectors);
    at += 40u * sectors + 2;
    memcpy(wall, p + at, 32u * (uint32_t)walls);
    at += 32u * walls + 2;
    memcpy(sprite, p + at, 44u * (uint32_t)sprites);
    for (i = 0; i < sprites; i++)
        if (sprite[i].statnum >= MAXSTATUS)
            fail("map sprite status out of range");
    tw_world_rebind(sprites);
    sect = map->startsect;
    updatesector(map->startx, map->starty, &sect);
    map->startsect = sect;
    map->crc = Bcrc32(p, (int)size, 0);
    snprintf(map->name, sizeof(map->name), "%s", map_name);
    for (i = 0; map->name[i]; i++)
        if (map->name[i] >= 'A' && map->name[i] <= 'Z')
            map->name[i] = (char)(map->name[i] - 'A' + 'a');
}

static const char *mapName;
static game_map_t mapNow;
static int baseSkill = 2;

/* The front end's restart (b64/game.h GAME_STOP_RESTART): the same map
 * loaded again and started, no new game. */
static void restart_map(void)
{
    load_map(mapName, &mapNow);
    load_art();
    game_map_start(&mapNow);
}

/* test/saves.c: the base again, as the cart rebuilds it for a save: the
 * map loaded again with its art, a new game, the map start. */
void duke_host_rebuild_base(void)
{
    load_map(mapName, &mapNow);
    load_art();
    game_new(0, baseSkill - 1);
    game_map_start(&mapNow);
}

int main(int argc, char **argv)
{
    const char *data = NULL, *con = NULL, *map_name = "e1l1";
    const char *inputs[GAME_PLAYERS_MAX], *hashes = NULL, *trace = NULL;
    int players = 0, skill = 2, i, restart = 0, guard_check = 0, fight = 0, god = 0, share_check = 0, r;
    long ticks = 600, every = 40, t;
    char path[1024];
    game_map_t map;
    game_input_t input;
    int32_t tiles;

    setvbuf(stdout, NULL, _IONBF, 0);
    for (i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--data") && i + 1 < argc)
            data = argv[++i];
        else if (!strcmp(argv[i], "--con") && i + 1 < argc)
            con = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc)
            map_name = argv[++i];
        else if (!strcmp(argv[i], "--ticks") && i + 1 < argc)
            ticks = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--every") && i + 1 < argc)
            every = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--skill") && i + 1 < argc)
            skill = (int)strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--input") && i + 1 < argc && players < GAME_PLAYERS_MAX)
            inputs[players++] = argv[++i];
        else if (!strcmp(argv[i], "--hashes") && i + 1 < argc)
            hashes = argv[++i];
        else if (!strcmp(argv[i], "--trace") && i + 1 < argc)
            trace = argv[++i];
        else if (!strcmp(argv[i], "--negative"))
            duke_replay_late = 1;
        else if (!strcmp(argv[i], "--restart"))
            restart = 1;
        else if (!strcmp(argv[i], "--guard-check"))
            guard_check = 1;
        else if (!strcmp(argv[i], "--view"))
            duke_view_each_tick = 1;
        else if (!strcmp(argv[i], "--view-poison") && i + 1 < argc)
            duke_view_each_tick = 1, duke_view_poison = (int)strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--pic") && i + 1 < argc)
            duke_pic_dir = argv[++i];
        else if (!strcmp(argv[i], "--pic-shift") && i + 1 < argc)
            duke_pic_shift = (int)strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--view-record") && i + 1 < argc)
            duke_view_record = argv[++i];
        else if (!strcmp(argv[i], "--fight"))
            fight = 1;
        else if (!strcmp(argv[i], "--no-sound"))
            duke_snd_host_off();
        else if (!strcmp(argv[i], "--shareware"))
            edition = 1;
        else if (!strcmp(argv[i], "--share-check"))
            share_check = 1;
        else if (!strcmp(argv[i], "--god"))
            god = 1;
        else if (!strcmp(argv[i], "--drop-closure"))
            duke_host_drop_closure = 1;
        else if (!strcmp(argv[i], "--save-at") && i + 1 < argc)
            duke_save_points = argv[++i];
        else if (!strcmp(argv[i], "--save-neg") && i + 1 < argc)
        {
            i++;
            duke_save_neg = !strcmp(argv[i], "phase") ? 1 : !strcmp(argv[i], "walls") ? 2 : !strcmp(argv[i], "free") ? 3 : 0;
            if (!duke_save_neg)
                fail("--save-neg phase|walls|free");
        }
        else
            fail("usage: duke-host --data DIR --con FILE [--map NAME] [--ticks N] [--every N] [--skill N]"
                 " [--input PACKETS]... [--hashes FILE [--trace FILE]] [--negative] [--restart] [--fight]"
                 " [--no-sound] [--view | --view-poison N] [--pic DIR [--pic-shift N]] [--view-record FILE]"
                 " [--god] [--save-at T1,T2,... [--save-neg phase|walls|free]] [--drop-closure]"
                 " [--shareware [--share-check]]");
    }
    if (!data || !con)
        fail("--data DIR and --con FILE required");
    snprintf(path, sizeof(path), "%s/DUKE3D.GRP", data);
    grp_open(path);
    conImage = read_file(con, &conBytes);
    if (!conImage)
        fail("cannot read the CON image");
    load_tables();
    tw_discipline = BUILD_LISTS_HEAD;
    tw_variant = BUILD_VARIANT_3DR;
    mapName = map_name;
    load_map(map_name, &map);
    tiles = load_art();
    printf("duke-host: %u group entries, %ld tiles\n", (unsigned)entryCount, (long)tiles);
    game_init();
    if (players > 1)
    {
        game_match_t match;

        memset(&match, 0, sizeof(match));
        match.mode = GAME_MODE_BLOODBATH;
        match.players = players;
        match.skill = 0;
        match.monsters = 0;
        match.items = 2;
        match.weapons = 3;
        match.friendly_fire = 1;
        game_new_match(&match);
    }
    else
        game_new(0, skill - 1); // the front end's skill index: the game's less 1
    baseSkill = skill;
    game_map_start(&map);
    printf("duke-host: %s started: %d sectors, %d walls, %ld sprites of %ld, hash %016llx\n", map.name,
        numsectors, numwalls, (long)Numsprites, (long)build_spritepool, (unsigned long long)game_state_hash());
    printf("duke-host: rows: game state %u B, map %u B\n", (unsigned)duke_mem_state_bytes(),
        (unsigned)duke_mem_map_bytes());
    {
        /* the engine's map row for this map: the sprite table (pool x 44)
         * and the side storage (lists, bit arrays, caches) */
        build_counts_t c;

        c.numsectors = numsectors, c.numwalls = numwalls, c.numsprites = 0, c.spritepool = build_spritepool;
        printf("duke-host: map row: sprites %u B (pool %ld), side %u B\n",
            (unsigned)(44u * (uint32_t)build_spritepool), (long)build_spritepool,
            (unsigned)build_world_side_bytes(&c));
    }
    if (guard_check)
    {
        /* the guard's negative control: map-start code (unit gstart)
         * entered from resident code, outside eng_code_run: must stop */
        void clearfrags(void);

        clearfrags();
        printf("duke-host: guard check: clearfrags ran outside its unit\n");
        return 0;
    }
    if (hashes)
    {
        if (players == 0)
            fail("--hashes needs --input");
        if (duke_save_points)
        {
            if (players > 1)
                fail("--save-at: saves are single player's");
            duke_save_fresh_base();
        }
        if (god)
            duke_save_god();
        r = duke_replay(inputs, players, hashes, trace, restart ? restart_map : NULL);
        duke_save_report();
        return r ? 1 : 0;
    }
    memset(&input, 0, sizeof(input));
    if (fight)
        duke_fight_measure();
    for (t = 1; t <= ticks; t++)
    {
        game_stop_t stop;

        if (fight)
            duke_fight_step(t, &input);
        game_tick(&input, 1);
        if (fight)
            duke_fight_measure();
        game_stop_info(&stop);
        if (every > 0 && (t % every == 0 || t == ticks))
            printf("duke-host: tick %ld hash %016llx sprites %ld\n", t, (unsigned long long)game_state_hash(),
                (long)Numsprites);
        if (stop.reason != GAME_STOP_NONE)
        {
            printf("duke-host: tick %ld stop %ld\n", t, (long)stop.reason);
            if (fight)
            {
                duke_undo_stop(); // the fight stays on its map, as the oracle's runs
                continue;
            }
            break;
        }
    }
    printf("duke-host: %ld ticks, domain faults %u, clip line peak %u\n", ticks, build_domain_faults(),
        build_clipline_peak());
    if (share_check)
        duke_shareware_check();
    if (fight)
        duke_fight_report();
    return 0;
}
