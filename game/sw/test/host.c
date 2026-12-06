/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* Headless host harness for the Shadow Warrior bring-up: reads the
 * player's SW.GRP at run time (math tables, palette, art headers, the map),
 * binds the world as the engine's loader does, starts the map through
 * b64/game.h and runs ticks with zero input, printing the state hash.
 * Usage: sw-host --data DIR [--grp FILE] [--loose DIR] [--map NAME]
 *        [--ticks N] [--every N] [--skill N] [--census]
 * --grp: the group file in DIR (SW.GRP; WT.GRP for Wanton Destruction).
 * --loose: a directory whose files take the place of the group's entries
 * of the same name (Twin Dragon: DIR/dragon, its maps and art).
 * --skill: single player's skill (0-3, default 2, the oracle's).
 * --census: print the map's actor census after the map start and stop.
 * More than one --input: a deathmatch of that many players with the
 * oracle's settings (docs/specs/sw-oracle-fixtures.md 1, the dmtank set:
 * WangBang, respawn with markers, no monsters, no limits). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include "b64/build.h"
#include "b64/game.h"
#include "engine/world/test/support.h"

/* The game's sprite pool and tile bound (b64sw.h MAXSPRITES, MAXTILES). */
enum { SW_POOL = 4096, SW_TILES = 6144, SW_CLIPLINES = 4096 };
extern uint8_t palette[768];
extern uint8_t *palookup[256];
extern int16_t numpalookups;
void sw_report(void);
void sw_census(void);
unsigned sw_krand_draws(void);
int sw_replay(const char *const *inputs, int players, const char *hashes, const char *trace, uint32_t draws_base);
extern int sw_replay_late;

typedef struct { char name[13]; uint32_t offset, size; } grp_entry_t;
static uint8_t *grp;
static grp_entry_t *entries;
static uint32_t entry_count;
static const char *loose_dir;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static int16_t le16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }

static void fail(const char *what)
{
    fprintf(stderr, "sw-host: %s\n", what);
    exit(1);
}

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
    if (!grp)
        fail("cannot open the group file");
    if (size < 16 || memcmp(grp, "KenSilverman", 12))
        fail("not a group file");
    entry_count = le32(grp + 12);
    entries = calloc(entry_count, sizeof(*entries));
    offset = 16 + 16 * entry_count;
    for (i = 0; i < entry_count; i++)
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

    if (loose_dir)
    {
        DIR *d = opendir(loose_dir);
        struct dirent *de;
        const uint8_t *found = NULL;

        while (d && (de = readdir(d)) != NULL)
            if (!strcasecmp(de->d_name, name))
            {
                char path[1024];

                snprintf(path, sizeof(path), "%s/%s", loose_dir, de->d_name);
                found = read_file(path, size);
                break;
            }
        if (d)
            closedir(d);
        if (found)
            return found;
    }
    for (i = 0; i < entry_count; i++)
        if (!strcasecmp(entries[i].name, name))
        {
            *size = entries[i].size;
            return grp + entries[i].offset;
        }
    return NULL;
}

/* TABLES.DAT: sines and arctangents, checked against the generated ones. */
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
}

/* PALETTE.DAT: 768 bytes of palette, a shade count, the shade tables. */
static void load_palette(void)
{
    uint32_t size;
    const uint8_t *p = grp_find("PALETTE.DAT", &size);

    if (!p || size < 770)
        fail("PALETTE.DAT missing");
    memcpy(palette, p, 768);
    numpalookups = le16(p + 768);
    palookup[0] = (uint8_t *)(p + 770);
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
        if (first < 0 || last >= SW_TILES || last < first || size < 16 + 8u * (uint32_t)(last - first + 1))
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
    return count;
}

/* A version 7 map file (docs/formats/src-map.md): the records are stored as
 * the engine's (little-endian host). */
static void load_map(const char *map_name, game_map_t *map)
{
    char name[32];
    uint32_t size, at;
    const uint8_t *p;
    int32_t sectors, walls, sprites, i;

    snprintf(name, sizeof(name), "%s.MAP", map_name);
    p = grp_find(name, &size);
    if (!p)
        fail("map not in SW.GRP");
    if (le32(p) != 7)
        fail("map version is not 7");
    memset(map, 0, sizeof(*map));
    map->version = 7;
    map->startx = (int32_t)le32(p + 4);
    map->starty = (int32_t)le32(p + 8);
    map->startz = (int32_t)le32(p + 12);
    map->startang = le16(p + 16);
    map->startsect = le16(p + 18);
    at = 20;
    sectors = (uint16_t)le16(p + at);
    at += 2;
    if (at + 40u * (uint32_t)sectors + 2 > size)
        fail("map truncated");
    walls = (uint16_t)le16(p + at + 40 * sectors);
    sprites = (uint16_t)le16(p + at + 40 * sectors + 2 + 32 * walls);
    if (at + 40u * sectors + 2 + 32u * walls + 2 + 44u * sprites > size)
        fail("map truncated");
    tw_world_new(sectors, walls, sprites, SW_POOL, SW_TILES, SW_CLIPLINES);
    memcpy(sector, p + at, 40u * (uint32_t)sectors);
    at += 40u * sectors + 2;
    memcpy(wall, p + at, 32u * (uint32_t)walls);
    at += 32u * walls + 2;
    memcpy(sprite, p + at, 44u * (uint32_t)sprites);
    for (i = 0; i < sprites; i++)
        if (sprite[i].statnum >= MAXSTATUS)
            fail("map sprite status out of range");
    tw_world_rebind(sprites);
    map->crc = Bcrc32(p, (int)size, 0);
    snprintf(map->name, sizeof(map->name), "%s", map_name);
    for (i = 0; map->name[i]; i++)
        if (map->name[i] >= 'A' && map->name[i] <= 'Z')
            map->name[i] = (char)(map->name[i] - 'A' + 'a');
}

int main(int argc, char **argv)
{
    const char *data = NULL, *map_name = "$bullet", *grp_name = "SW.GRP";
    const char *inputs[8], *hashes = NULL, *trace = NULL;
    int players = 0;
    int skill = 2, census = 0;
    long ticks = 600, every = 40, t;
    char path[1024];
    game_map_t map;
    game_input_t input;
    int32_t tiles;
    int i;

    setvbuf(stdout, NULL, _IONBF, 0);
    for (i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--data") && i + 1 < argc)
            data = argv[++i];
        else if (!strcmp(argv[i], "--grp") && i + 1 < argc)
            grp_name = argv[++i];
        else if (!strcmp(argv[i], "--loose") && i + 1 < argc)
            loose_dir = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc)
            map_name = argv[++i];
        else if (!strcmp(argv[i], "--ticks") && i + 1 < argc)
            ticks = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--every") && i + 1 < argc)
            every = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--input") && i + 1 < argc && players < 8)
            inputs[players++] = argv[++i];
        else if (!strcmp(argv[i], "--hashes") && i + 1 < argc)
            hashes = argv[++i];
        else if (!strcmp(argv[i], "--trace") && i + 1 < argc)
            trace = argv[++i];
        else if (!strcmp(argv[i], "--negative"))
            sw_replay_late = 1;
        else if (!strcmp(argv[i], "--skill") && i + 1 < argc)
            skill = (int)strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--census"))
            census = 1;
        else
            fail("usage: sw-host --data DIR [--grp FILE] [--loose DIR] [--map NAME] [--ticks N] [--every N]"
                 " [--skill N] [--census] [--input PACKETS]... [--hashes FILE [--trace FILE]]");
    }
    if (!data)
        fail("--data DIR required");
    snprintf(path, sizeof(path), "%s/%s", data, grp_name);
    grp_open(path);
    load_tables();
    load_palette();
    /* The test world binds fresh tile tables with the map: art after it.
     * The game's list discipline (game_init) is stock Build's. */
    tw_discipline = BUILD_LISTS_HEAD;
    load_map(map_name, &map);
    tiles = load_art();
    printf("sw-host: %u group entries, %ld tiles\n", (unsigned)entry_count, (long)tiles);
    game_init();
    if (players > 1)
    {
        game_match_t match;

        memset(&match, 0, sizeof(match));
        match.mode = GAME_MODE_BLOODBATH;
        match.players = players;
        match.skill = 2;
        match.monsters = 0;
        match.weapons = 3;
        match.items = 2;
        game_new_match(&match);
    }
    else
        game_new(0, skill);
    game_map_start(&map);
    printf("sw-host: %s started: %d sectors, %d walls, %ld sprites of %ld, hash %016llx\n", map.name,
        numsectors, numwalls, (long)Numsprites, (long)build_spritepool, (unsigned long long)game_state_hash());
    if (census)
    {
        sw_census();
        return 0;
    }
    if (hashes)
    {
        if (players == 0)
            fail("--hashes needs --input");
        return sw_replay(inputs, players, hashes, trace, sw_krand_draws()) ? 1 : 0;
    }
    memset(&input, 0, sizeof(input));
    for (t = 1; t <= ticks; t++)
    {
        game_stop_t stop;

        game_tick(&input, 1);
        game_stop_info(&stop);
        if (every > 0 && (t % every == 0 || t == ticks))
            printf("sw-host: tick %ld hash %016llx sprites %ld\n", t, (unsigned long long)game_state_hash(), (long)Numsprites);
        if (stop.reason != GAME_STOP_NONE)
        {
            printf("sw-host: tick %ld stop %ld\n", t, (long)stop.reason);
            break;
        }
    }
    printf("sw-host: %ld ticks, domain faults %u, clip line peak %u\n", ticks, build_domain_faults(), build_clipline_peak());
    sw_report();
    return 0;
}
