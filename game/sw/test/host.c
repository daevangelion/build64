/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* Headless host harness for the Shadow Warrior bring-up: reads the
 * player's SW.GRP at run time (math tables, palette, art headers, the map),
 * binds the world as the engine's loader does, starts the map through
 * b64/game.h and runs ticks with zero input, printing the state hash.
 * Usage: sw-host --data DIR [--grp FILE] [--loose DIR] [--map NAME]
 *        [--ticks N] [--every N] [--skill N] [--census] [--no-cook]
 * --grp: the group file in DIR (SW.GRP; WT.GRP for Wanton Destruction).
 * --loose: a directory whose files take the place of the group's entries
 * of the same name (Twin Dragon: DIR/dragon, its maps and art).
 * --skill: single player's skill (0-3, default 2, the oracle's).
 * --census: print the map's actor census after the map start and stop.
 * --no-cook: the map's sector groups as stored (the harness otherwise moves
 * them as the cook does, docs/specs/sw-cook.md 2; the game moves nothing).
 * --drop UNIT: code unit UNIT is left out of every closure and never run
 * (test/guard.c: an entry into it stops the run, exit 4).
 * --god: the game's god switch on after the map start (the save sets'
 * long runs, docs/specs/sw-save.md 7.1). --save-at T1,T2,... [--save-neg
 * seed|timing|filler]: a save and load at those ticks of a replay
 * (test/saves.c).
 * More than one --input: a deathmatch of that many players with the
 * oracle's settings (docs/specs/sw-oracle-fixtures.md 1, the dmtank set:
 * WangBang, respawn with markers, no monsters, no limits). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "b64/game.h"
#include "engine/world/test/support.h"

/* The game's sprite pool and tile bound (b64sw.h MAXSPRITES, MAXTILES). */
/* SW_POOL: the sprite pool of every cart (Main 2026-12-06, provisional). */
enum { SW_POOL = 3072, SW_TILES = 6144, SW_CLIPLINES = 4096 };
void sw_report(void);
void sw_census(void);
void sw_heap_start(void);
void sw_heap_tick(void);
unsigned sw_krand_draws(void);
int sw_replay(const char *const *inputs, int players, const char *hashes, const char *trace, uint32_t draws_base);
extern int sw_replay_late;

typedef struct { char name[13]; uint32_t offset, size; } grp_entry_t;
static uint8_t *grp;
static grp_entry_t *entries;
static uint32_t entry_count;
static const char *loose_dir;
/* --no-cook: the map as stored, without the cook's sector-group shift (the
 * negative control of the map start that moves nothing, sw-cook.md 2.2). */
static int no_cook;
/* --heap-cap N: the game state row's dynamic region ends at N bytes after
 * map start (swmem.c sw_mem_cap): the run must stop naming the pool. */
static long heap_cap;
void sw_mem_cap(uint32_t bytes);
/* --pad-check [--pad-flip]: test/padcheck.c after map start. */
static int pad_check, pad_flip;
int sw_pad_check(int flip);

/* test/saves.c */
extern const char *sw_save_points;
extern int sw_save_neg;
void sw_save_fresh_base(void);
void sw_save_report(void);
extern int GodMode;
static const char *base_map;
static int base_skill;

/* The pack's edition (b64/eng.h eng_edition): Twin Dragon with --loose,
 * Wanton Destruction with --grp WT.GRP, the shareware for a group holding
 * SHADSW.BIN (the original's DetectShareware), else Shadow Warrior. */
static int32_t edition;
int32_t eng_edition(void) { return edition; }

/* --levels [--levels-break]: test/levels.c after map start. */
static int levels_check, levels_break;
int sw_levels_check(int (*exists)(const char *map), int broken);
/* --fight: report.c's fight-heavy scenario before every tick. */
static int fight;
void sw_fight_step(long t);
/* --play: test/play.c: the scripted player. */
static int play;
void sw_play_step(long t, game_input_t *in);
/* --restart: a restart stop (the player died, single play) starts the map
 * again as the front end does (engine/test/trace.c b64_play_carry: the map
 * loaded, game_map_start, no new game) and the run goes on. --then MAP:
 * after the run, MAP is loaded and started in the same process (a new game,
 * as the front end's next new game) and run as many ticks. */
static int restart_on_stop;
static const char *then_map;
/* --die-at T: before tick T player 0 takes a lethal hit (report.c
 * sw_kill_player), then presses use every other tick until the game stops
 * (DoPlayerDeathCheckKeys: single play restarts the level). */
static long die_at;
void sw_kill_player(void);
int sw_view_frame(int players, long tick);
/* test/guard.c */
extern const char *host_drop_unit;

/* --view / --view-poison N (test/viewcheck.c): every replayed tick draws
 * each player's view and the state must be unchanged by it; --pic SET:
 * the picture fixtures' view records (sw-view.md 9). */
extern int sw_view_each_tick, sw_view_poison, sw_pic_shift, sw_pic_voxels_off;
int sw_pic_check(const char *dir);
static const char *pic_dir;

/* The engine's game state pool (b64/eng.h): a bump allocator over one row,
 * fatal naming the pool when it is full. The row's size here is the host's
 * bound, not a budget: the game checks its own (swmem.c). */
#ifndef HOST_GAME_STATE_BYTES
#define HOST_GAME_STATE_BYTES (1024 * 1024)
#endif
static uint8_t gameState[HOST_GAME_STATE_BYTES] __attribute__((aligned(16)));
static uint32_t gameStateUsed;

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

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static int16_t le16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }

static void fail(const char *what)
{
    fprintf(stderr, "sw-host: %s\n", what);
    exit(1);
}

/* The cook's resources the game reads (docs/formats/n64-game.md, ids
 * 40-41), built from the group file as tools/cook/shadow does:
 * PALETTE.DAT's first 768 bytes; SWPLOCK.TXT as big-endian u16 pairs
 * (tile, replacement) in ascending tile order; and the voxel model of a
 * tile (eng_tile_model) from SWVOXFIL.TXT, model k = the k-th distinct
 * file name, upper case, in order of first appearance (sw-cook.md 5). */
static uint8_t resPalette[768];
static const uint8_t *grp_find(const char *name, uint32_t *size);
static uint32_t resPaletteBytes;
static uint8_t resPlock[4 * 1024];
static uint32_t resPlockBytes;
static int16_t tileModel[SW_TILES];
/* eng_view_frac's answer (sw-sim.md 1.4): 0 in a scene that draws after
 * every game tick, as the oracle's pictures. */
int32_t sw_host_view_frac;

static int script_line(const uint8_t **p, const uint8_t *end, char *line, size_t cap)
{
    size_t n = 0;

    if (*p >= end)
        return 0;
    while (*p < end && **p != '\n')
    {
        if (n + 1 < cap && **p != '\r')
            line[n++] = (char)**p;
        (*p)++;
    }
    if (*p < end)
        (*p)++;
    line[n] = 0;
    return 1;
}

static void load_resources(void)
{
    uint32_t size, i, n = 0, pairs[1024][2];
    const uint8_t *p, *end;
    char line[256], files[128][16];
    int nfiles = 0;

    p = grp_find("PALETTE.DAT", &size);
    if (!p || size < 768)
        fail("PALETTE.DAT missing");
    memcpy(resPalette, p, 768);
    resPaletteBytes = 768;

    p = grp_find("SWPLOCK.TXT", &size);
    if (!p)
        fail("SWPLOCK.TXT missing");
    for (end = p + size; script_line(&p, end, line, sizeof(line));)
    {
        unsigned a, b;

        if (line[0] == '#' || sscanf(line, "%u %u", &a, &b) != 2)
            continue;
        if (n == 1024)
            fail("SWPLOCK.TXT: more than 1024 pairs");
        pairs[n][0] = a;
        pairs[n][1] = b;
        n++;
    }
    for (i = 1; i < n; i++)
    {
        uint32_t a = pairs[i][0], b = pairs[i][1], j = i;

        for (; j > 0 && pairs[j - 1][0] > a; j--)
        {
            pairs[j][0] = pairs[j - 1][0];
            pairs[j][1] = pairs[j - 1][1];
        }
        pairs[j][0] = a;
        pairs[j][1] = b;
    }
    for (i = 0; i < n; i++)
    {
        resPlock[4 * i] = (uint8_t)(pairs[i][0] >> 8);
        resPlock[4 * i + 1] = (uint8_t)pairs[i][0];
        resPlock[4 * i + 2] = (uint8_t)(pairs[i][1] >> 8);
        resPlock[4 * i + 3] = (uint8_t)pairs[i][1];
    }
    resPlockBytes = 4 * n;

    for (i = 0; i < SW_TILES; i++)
        tileModel[i] = -1;
    p = grp_find("SWVOXFIL.TXT", &size);
    if (!p)
        fail("SWVOXFIL.TXT missing");
    for (end = p + size; script_line(&p, end, line, sizeof(line));)
    {
        unsigned tile, num;
        char file[64];
        int k;

        if (line[0] == '#' || sscanf(line, "%u %u %63s", &tile, &num, file) != 3 || tile >= SW_TILES)
            continue;
        for (k = 0; file[k]; k++)
            if (file[k] >= 'a' && file[k] <= 'z')
                file[k] = (char)(file[k] - 'a' + 'A');
        for (k = 0; k < nfiles && strcmp(files[k], file); k++)
            ;
        if (k == nfiles)
        {
            if (nfiles == 128)
                fail("SWVOXFIL.TXT: more than 128 files");
            snprintf(files[nfiles++], sizeof(files[0]), "%s", file);
        }
        tileModel[tile] = (int16_t)k;
    }
    printf("sw-host: resources: palette, %u parental-lock pairs, %d voxel models\n", (unsigned)n, nfiles);
}

const void *eng_res(uint32_t type, int32_t id, uint32_t *bytes)
{
    const void *p = NULL;
    uint32_t n = 0;

    if (id == 0 && type == ENG_RES_PALETTE)
        p = resPalette, n = resPaletteBytes;
    else if (id == 0 && type == ENG_RES_PLOCK && resPlockBytes)
        p = resPlock, n = resPlockBytes;
    if (bytes)
        *bytes = p ? n : 0;
    return p;
}

int32_t eng_tile_model(int32_t tile)
{
    return tile >= 0 && tile < SW_TILES ? tileModel[tile] : -1;
}

int32_t eng_view_frac(void)
{
    return sw_host_view_frac;
}

/* The engine's message line (b64/eng.h): nothing is drawn on the host. */
void eng_msg_to(int32_t player, const char *text, int32_t pal, int32_t priority)
{
    (void)player; (void)text; (void)pal; (void)priority;
}

void eng_msg(const char *text, int32_t pal, int32_t priority)
{
    eng_msg_to(-1, text, pal, priority);
}

/* The CROSSHAIR option (b64/eng.h): no front end on the host, so the
 * game's declared default, as a cart with no settings record. */
int32_t eng_crosshair(void)
{
    game_decl_t decl;

    memset(&decl, 0, sizeof(decl));
    game_declare(&decl);
    return decl.crosshair != 0;
}

/* A host sound engine for the game's sound layer (include/b64/snd.h's
 * Shadow Warrior part; sw-audio.md): every name is a sample, 8 voices by
 * the engine's voice rule (a free voice, else the lowest priority, the
 * oldest of equals, if not above the new one, else refused), a voice plays
 * until stopped or taken (no clock: the gates hold as long as they can),
 * music tracks remembered. The simulation must not see any of it (R1): the
 * oracle's hashes are kept with it on. Counts: `sw-snd:` after the run.
 * --no-sound: no sample directory (every request plays nothing). */
enum { HOST_VOICES = 8 };
static int hostNoSound;
static struct { int32_t handle, priority; uint32_t age; } hostVoice[HOST_VOICES];
static uint32_t hostVoiceAge, hostPlays, hostRefused, hostStops, hostMoves;
static int32_t hostTrack, hostHandles;
static char hostSong[16];               /* the last song asked (eng_snd_song) */
static uint32_t hostSongs;

int32_t eng_snd_sample(const char *name)
{
    uint32_t h = 0;

    if (hostNoSound)
        return -1;
    while (*name)
        h = h * 31u + (uint8_t)*name++;
    return (int32_t)(h & 0x7fff);
}

int32_t eng_snd_voice_play(int32_t sample, int32_t left, int32_t right, int32_t pitch_q16, int32_t priority,
                           uint32_t flags)
{
    int k, take = -1;

    (void)left; (void)right; (void)pitch_q16; (void)flags;
    if (sample < 0)
        return -1;
    for (k = 0; k < HOST_VOICES && take < 0; k++)
        if (!hostVoice[k].handle)
            take = k;
    if (take < 0)
    {
        int low = 0;

        for (k = 1; k < HOST_VOICES; k++)
            if (hostVoice[k].priority < hostVoice[low].priority ||
                (hostVoice[k].priority == hostVoice[low].priority && hostVoice[k].age < hostVoice[low].age))
                low = k;
        if (hostVoice[low].priority > priority)
        {
            hostRefused++;
            return -1;
        }
        take = low;
    }
    hostVoice[take].handle = ++hostHandles * HOST_VOICES + take;
    hostVoice[take].priority = priority;
    hostVoice[take].age = ++hostVoiceAge;
    hostPlays++;
    return hostVoice[take].handle;
}

static int hostVoiceOf(int32_t handle)
{
    int k = handle >= 0 ? handle % HOST_VOICES : -1;

    return k >= 0 && hostVoice[k].handle == handle ? k : -1;
}

void eng_snd_voice_levels(int32_t handle, int32_t left, int32_t right)
{
    (void)left; (void)right;
    hostMoves += hostVoiceOf(handle) >= 0;
}

void eng_snd_voice_pitch(int32_t handle, int32_t pitch_q16)
{
    (void)pitch_q16;
    hostMoves += hostVoiceOf(handle) >= 0;
}

void eng_snd_voice_stop(int32_t handle)
{
    int k = hostVoiceOf(handle);

    if (k >= 0)
    {
        hostVoice[k].handle = 0;
        hostStops++;
    }
}

int32_t eng_snd_voice_playing(int32_t handle)
{
    return hostVoiceOf(handle) >= 0;
}

int32_t eng_snd_voices_used(void)
{
    int k, n = 0;

    for (k = 0; k < HOST_VOICES; k++)
        n += hostVoice[k].handle != 0;
    return n;
}

int32_t eng_snd_voice_count(void)
{
    return hostNoSound ? 0 : HOST_VOICES;
}

void eng_snd_stop_all(void)
{
    memset(hostVoice, 0, sizeof(hostVoice));
}

void eng_snd_music_play(int32_t track, uint32_t flags)
{
    (void)flags;
    hostTrack = track > 0 && !hostNoSound ? track : 0;
}

void eng_snd_music_pause(int32_t paused)
{
    (void)paused;
}

int32_t eng_snd_music_playing(void)
{
    return hostTrack;
}

/* The cart's songs (b64/snd.h): the shareware pack (edition 3) has no CD
 * track and its MIDI songs; the others their tracks. A song plays as index
 * 0 (256 + index, as the engine's), not checked against a song list. */
int32_t eng_snd_music_tracks(void)
{
    return hostNoSound || edition == 3 ? 0 : 14;
}

int32_t eng_snd_song(const char *name, uint32_t flags)
{
    (void)flags;
    if (hostNoSound || !name || !*name)
        return -1;
    hostTrack = 256;
    hostSong[0] = 0;
    strncat(hostSong, name, sizeof(hostSong) - 1);
    hostSongs++;
    return 0;
}

/* No cutscenes on the host (no pack). */
int32_t eng_cut_frames(int32_t anim)
{
    (void)anim;
    return -1;
}

int32_t eng_cut_start(int32_t anim, const uint16_t *hold, uint32_t skip, const uint8_t *ramp,
                      void (*cue)(int32_t frame, void *ctx), void *ctx)
{
    (void)anim; (void)hold; (void)skip; (void)ramp; (void)cue; (void)ctx;
    return -1;
}

static void sw_snd_report(void)
{
    printf("sw-snd: plays %u refused %u stops %u level/pitch changes %u voices now %ld track %ld song %s (%u)%s\n",
           (unsigned)hostPlays, (unsigned)hostRefused, (unsigned)hostStops, (unsigned)hostMoves,
           (long)eng_snd_voices_used(), (long)hostTrack, hostSong[0] ? hostSong : "-", (unsigned)hostSongs,
           hostNoSound ? " (--no-sound)" : "");
}

/* The world tables, the tile tables and the game state row, byte for byte
 * (test/viewcheck.c: unchanged by a drawn view). */
uint64_t sw_host_state_bytes(void)
{
    uint64_t h = 14695981039346656037ull;
    const uint8_t *parts[6];
    size_t sizes[6];
    int k;
    size_t i;

    parts[0] = (const uint8_t *)sector, sizes[0] = sizeof(sectortype) * (size_t)numsectors;
    parts[1] = (const uint8_t *)wall, sizes[1] = sizeof(walltype) * (size_t)numwalls;
    parts[2] = (const uint8_t *)sprite, sizes[2] = sizeof(spritetype) * (size_t)build_spritepool;
    parts[3] = gameState, sizes[3] = gameStateUsed;
    parts[4] = (const uint8_t *)tilesiz, sizes[4] = sizeof(*tilesiz) * (size_t)numtiles;
    parts[5] = (const uint8_t *)picanm, sizes[5] = sizeof(*picanm) * (size_t)numtiles;
    for (k = 0; k < 6; k++)
        for (i = 0; i < sizes[k]; i++)
        {
            h ^= parts[k][i];
            h *= 1099511628211ull;
        }
    return h;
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

/* A map of this name (the engine's form) in the group or the loose files. */
static int map_exists(const char *map)
{
    char name[48];
    uint32_t size;

    snprintf(name, sizeof(name), "%s.MAP", map);
    return grp_find(name, &size) != NULL;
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

/* The cook's transforms of a map's records (docs/specs/sw-cook.md 2 and 3),
 * so that the harness hands the game what a cooked map pack holds. */
enum { SW_MARKER_TILE = 2307, SW_MARKER_BASE = 202, SW_MARKER_OFFSET = 203, SW_MARKER_SLOTS = 32,
       SW_SECTORS = 1024 /* b64sw.h MAXSECTORS */ };

static void cook_shift_groups(game_map_t *map, int32_t sprites)
{
    static int16_t group[SW_SECTORS];
    static uint8_t in_group[SW_SECTORS];
    int32_t slot_sprite[SW_MARKER_SLOTS];
    int32_t i, s, base = 0;

    if (numsectors > SW_SECTORS)
        fail("map has more sectors than the game's tables");
    for (s = 0; s < SW_MARKER_SLOTS; s++)
        slot_sprite[s] = -1;
    /* Of two markers in one slot the lower sprite index counts. */
    for (i = sprites - 1; i >= 0; i--)
        if (sprite[i].picnum == SW_MARKER_TILE && sprite[i].statnum == 0 &&
            (sprite[i].hitag == SW_MARKER_BASE || sprite[i].hitag == SW_MARKER_OFFSET))
        {
            if (sprite[i].lotag < 0 || sprite[i].lotag >= SW_MARKER_SLOTS)
                fail("map marker slot out of range");
            slot_sprite[sprite[i].lotag] = i;
        }
    for (s = 0; s < SW_MARKER_SLOTS; s++)
    {
        int32_t m = slot_sprite[s], dx, dy, head = 0, tail = 1;

        if (m < 0)
            continue;
        if (sprite[m].hitag == SW_MARKER_BASE)
        {
            base = s;
            continue;
        }
        if (slot_sprite[base] < 0)
            fail("map offset marker without a marker in the base slot");
        dx = sprite[slot_sprite[base]].x - sprite[m].x;
        dy = sprite[slot_sprite[base]].y - sprite[m].y;
        memset(in_group, 0, (size_t)numsectors);
        group[0] = sprite[m].sectnum;
        in_group[group[0]] = 1;
        while (head < tail)
        {
            int32_t sect = group[head++], w;

            for (w = sector[sect].wallptr; w < sector[sect].wallptr + sector[sect].wallnum; w++)
            {
                int32_t next = wall[w].nextsector;

                wall[w].x += dx;
                wall[w].y += dy;
                if (next >= 0 && !in_group[next])
                {
                    in_group[next] = 1;
                    group[tail++] = (int16_t)next;
                }
            }
        }
        for (i = 0; i < sprites; i++)
            if (sprite[i].sectnum >= 0 && sprite[i].sectnum < numsectors && in_group[sprite[i].sectnum])
            {
                sprite[i].x += dx;
                sprite[i].y += dy;
            }
        if (map->startsect >= 0 && map->startsect < numsectors && in_group[map->startsect])
        {
            map->startx += dx;
            map->starty += dy;
        }
    }
}

static void cook_align48(int32_t sprites)
{
    int32_t i;

    for (i = 0; i < sprites; i++)
        if ((sprite[i].cstat & 48) == 48)
            sprite[i].cstat &= ~48;
}

/* A version 7 map file (docs/formats/src-map.md): the records are stored as
 * the engine's (little-endian host), then the cook's transforms. */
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
    cook_align48(sprites);
    if (!no_cook)
        cook_shift_groups(map, sprites);
    tw_world_rebind(sprites);
    map->crc = Bcrc32(p, (int)size, 0);
    snprintf(map->name, sizeof(map->name), "%s", map_name);
    for (i = 0; map->name[i]; i++)
        if (map->name[i] >= 'A' && map->name[i] <= 'Z')
            map->name[i] = (char)(map->name[i] - 'A' + 'a');
}

/* test/saves.c: the base again, as the cart rebuilds it for a save: the
 * map loaded with its cooked art (picanm as stored), a new game, the map
 * start. */
void sw_host_rebuild_base(void)
{
    static game_map_t map;

    load_map(base_map, &map);
    load_art();
    game_new(0, base_skill);
    game_map_start(&map);
}

int main(int argc, char **argv)
{
    const char *data = NULL, *map_name = "$bullet", *grp_name = "SW.GRP";
    const char *inputs[8], *hashes = NULL, *trace = NULL;
    int players = 0;
    int skill = 2, census = 0;
    int god = 0;
    long ticks = 600, every = 40, t;
    char path[1024];
    game_map_t map;
    game_input_t input;
    int32_t tiles;
    uint32_t shadsw;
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
        else if (!strcmp(argv[i], "--no-cook"))
            no_cook = 1;
        else if (!strcmp(argv[i], "--heap-cap") && i + 1 < argc)
            heap_cap = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--pad-check"))
            pad_check = 1;
        else if (!strcmp(argv[i], "--pad-flip"))
            pad_flip = 1;
        else if (!strcmp(argv[i], "--levels"))
            levels_check = 1;
        else if (!strcmp(argv[i], "--levels-break"))
            levels_check = levels_break = 1;
        else if (!strcmp(argv[i], "--fight"))
            fight = 1;
        else if (!strcmp(argv[i], "--play"))
            play = 1;
        else if (!strcmp(argv[i], "--restart"))
            restart_on_stop = 1;
        else if (!strcmp(argv[i], "--then") && i + 1 < argc)
            then_map = argv[++i];
        else if (!strcmp(argv[i], "--die-at") && i + 1 < argc)
            die_at = atol(argv[++i]);
        else if (!strcmp(argv[i], "--no-sound"))
            hostNoSound = 1;
        else if (!strcmp(argv[i], "--drop") && i + 1 < argc)
            host_drop_unit = argv[++i];
        else if (!strcmp(argv[i], "--view"))
            sw_view_each_tick = 1;
        else if (!strcmp(argv[i], "--view-poison") && i + 1 < argc)
            sw_view_each_tick = 1, sw_view_poison = (int)strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--pic") && i + 1 < argc)
            pic_dir = argv[++i];
        else if (!strcmp(argv[i], "--pic-shift") && i + 1 < argc)
            sw_pic_shift = (int)strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--pic-voxels-off"))
            sw_pic_voxels_off = 1;
        else if (!strcmp(argv[i], "--god"))
            god = 1;
        else if (!strcmp(argv[i], "--save-at") && i + 1 < argc)
            sw_save_points = argv[++i];
        else if (!strcmp(argv[i], "--save-neg") && i + 1 < argc)
        {
            i++;
            sw_save_neg = !strcmp(argv[i], "seed") ? 1 : !strcmp(argv[i], "timing") ? 2 : !strcmp(argv[i], "filler") ? 3 : 0;
            if (!sw_save_neg)
                fail("--save-neg seed|timing|filler");
        }
        else
            fail("usage: sw-host --data DIR [--grp FILE] [--loose DIR] [--map NAME] [--ticks N] [--every N]"
                 " [--skill N] [--census] [--no-cook] [--heap-cap N] [--pad-check [--pad-flip]] [--levels[-break]]"
                 " [--drop UNIT] [--input PACKETS]... [--hashes FILE [--trace FILE]] [--view | --view-poison N]"
                 " [--pic DIR [--pic-shift N] [--pic-voxels-off]] [--god] [--save-at T1,T2,... [--save-neg KIND]]"
                 " [--restart] [--then MAP]");
    }
    if (!data)
        fail("--data DIR required");
    snprintf(path, sizeof(path), "%s/%s", data, grp_name);
    grp_open(path);
    edition = loose_dir ? 1 : !strcasecmp(grp_name, "WT.GRP") ? 2 : grp_find("SHADSW.BIN", &shadsw) ? 3 : 0;
    load_tables();
    load_resources();
    /* The test world binds fresh tile tables with the map: art after it.
     * The game's list discipline (game_init) is stock Build's. */
    tw_discipline = BUILD_LISTS_HEAD;
    tw_variant = BUILD_VARIANT_3DR;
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
    base_map = map_name;
    base_skill = skill;
    if (sw_save_points)
    {
        if (players > 1)
            fail("--save-at: saves are single player's");
        sw_save_fresh_base();
    }
    if (god)
        GodMode = 1;
    sw_heap_start();
    if (heap_cap > 0)
        sw_mem_cap((uint32_t)heap_cap);
    if (pad_check)
        return sw_pad_check(pad_flip) ? 1 : 0;
    if (levels_check)
        return sw_levels_check(map_exists, levels_break) ? 1 : 0;
    if (pic_dir)
        return sw_pic_check(pic_dir) ? 1 : 0;
    if (census)
    {
        sw_census();
        return 0;
    }
    if (hashes)
    {
        int bad;

        if (players == 0)
            fail("--hashes needs --input");
        bad = sw_replay(inputs, players, hashes, trace, sw_krand_draws());
        sw_snd_report();
        sw_save_report();
        return bad ? 1 : 0;
    }
    memset(&input, 0, sizeof(input));
run:
    for (t = 1; t <= ticks; t++)
    {
        game_stop_t stop;

        if (fight)
            sw_fight_step(t);
        if (play)
            sw_play_step(t, &input);
        if (die_at > 0 && t >= die_at)
        {
            if (t == die_at)
                sw_kill_player();
            else
                input.buttons = (t & 1) ? GAME_IN_USE : 0;
        }
        game_tick(&input, 1);
        if (play && sw_view_each_tick && sw_view_frame(1, t))
            return 1;
        sw_heap_tick();
        game_stop_info(&stop);
        if (every > 0 && (t % every == 0 || t == ticks))
            printf("sw-host: tick %ld hash %016llx sprites %ld\n", t, (unsigned long long)game_state_hash(), (long)Numsprites);
        if (stop.reason != GAME_STOP_NONE)
        {
            printf("sw-host: tick %ld stop %ld\n", t, (long)stop.reason);
            if (restart_on_stop && stop.reason == GAME_STOP_RESTART)
            {
                die_at = 0;
                memset(&input, 0, sizeof(input));
                load_map(map_name, &map);
                load_art();
                game_map_start(&map);
                printf("sw-host: %s restarted: %ld sprites, hash %016llx\n", map.name, (long)Numsprites,
                    (unsigned long long)game_state_hash());
                continue;
            }
            break;
        }
    }
    printf("sw-host: %ld ticks, domain faults %u, clip line peak %u\n", ticks, build_domain_faults(), build_clipline_peak());
    if (then_map)
    {
        map_name = then_map;
        then_map = NULL;
        load_map(map_name, &map);
        load_art();
        game_new(0, skill);
        game_map_start(&map);
        printf("sw-host: %s started: %d sectors, %d walls, %ld sprites of %ld, hash %016llx\n", map.name,
            numsectors, numwalls, (long)Numsprites, (long)build_spritepool, (unsigned long long)game_state_hash());
        memset(&input, 0, sizeof(input));
        goto run;
    }
    sw_report();
    sw_snd_report();
    return 0;
}
