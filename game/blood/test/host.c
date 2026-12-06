/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/resource.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Host stand-in for the engine services (b64svc.h): resources from the
 * player's resource archive (docs/formats/src-rff.md), the world from the
 * source map (docs/formats/src-map.md, the file-reading half of the
 * reference's dbLoadMap), tiles from the art files through engine/world's
 * test reader, and the two pools at the cart's sizes. Host test code. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include "host.h"
#include "gameunit.h"
#include "engine/world/test/support.h"

int host_verbose;
typedef struct ENTRY { uint32_t offset, size; uint8_t flags; char type[4]; char name[9]; int32_t id; uint8_t *data; uint32_t datasize; } ENTRY;
typedef struct ARCHIVE { uint8_t *data; uint32_t size; ENTRY *entries; uint32_t count; } ARCHIVE;
static ARCHIVE blood, sounds;
static tw_art_t art;
/* The art holds Cryptic Passage's files (the last map was one of them). */
static int bArtCryptic;
/* ENG_RES_SURFACE: surface.dat as the cart's section holds it (n64_game.py),
 * its own size (4,096 B), not one byte per tile of the art. */
static uint8_t *pSurface;
static uint32_t nSurfaceBytes;
/* ENG_RES_INI: id 0 blood.ini, id 1 cryptic/CRYPTIC.INI (absent: NULL). */
static uint8_t *pIniText[2];
static uint32_t nIniBytes[2];
static uint8_t gameStatePool[HOST_GAME_STATE_BYTES] __attribute__((aligned(16)));
static uint8_t mapPool[HOST_MAP_BYTES] __attribute__((aligned(16)));
static uint32_t nGameStateUsed, nMapUsed, nMapWorld, nRequests;
static uint8_t *pXSectors, *pXWalls, *pXSprites;
static const char *pzHostData;
/* The data's CD tracks (eng_snd_music_tracks): its bloodNN.ogg files, none
 * in the shareware's. */
static int32_t nHostTracks;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static int le16(const uint8_t *p) { return (int16_t)(p[0]|(p[1]<<8)); }

static int NameEqual(const char *a, const char *b);

/* The path of pzDir/pzName in path, each component of pzName matched in
 * any case when the exact path is absent (the shareware extract has
 * BLOOD.INI, SOUNDS.RFF, TABLES.DAT and SURFACE.DAT where the retail one
 * has lower case); 0 when there is no such file. */
static int DataPath(const char *pzDir, const char *pzName, char *path, size_t nPath)
{
    snprintf(path, nPath, "%s/%s", pzDir, pzName);
    FILE *f = fopen(path, "rb");
    if (f)
    {
        fclose(f);
        return 1;
    }
    snprintf(path, nPath, "%s", pzDir);
    for (const char *p = pzName; *p;)
    {
        char part[256];
        size_t n = strcspn(p, "/");
        if (n >= sizeof(part))
            return 0;
        memcpy(part, p, n);
        part[n] = 0;
        p += n;
        if (*p == '/')
            p++;
        DIR *d = opendir(path);
        if (!d)
            return 0;
        struct dirent *de;
        while ((de = readdir(d)) != NULL && !NameEqual(de->d_name, part))
            ;
        size_t len = strlen(path);
        if (de)
            snprintf(path+len, nPath-len, "/%s", de->d_name);
        closedir(d);
        if (!de)
            return 0;
    }
    return 1;
}

static uint8_t *ReadFile(const char *pzDir, const char *pzName, uint32_t *pSize)
{
    char path[1024];
    FILE *f = DataPath(pzDir, pzName, path, sizeof(path)) ? fopen(path, "rb") : NULL;
    if (!f)
        sys_error("host: cannot open %s/%s", pzDir, pzName);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc(size ? size : 1);
    if (!p || fread(p, 1, size, f) != (size_t)size)
        sys_error("host: cannot read %s", path);
    fclose(f);
    *pSize = (uint32_t)size;
    return p;
}

/* ---- pools ---- */
void *eng_game_state_alloc(uint32_t bytes)
{
    bytes = (bytes+15)&~15u;
    if (bytes > HOST_GAME_STATE_BYTES-nGameStateUsed)
        sys_error("pool game state: %u bytes requested, %u of %u used", (unsigned)bytes, (unsigned)nGameStateUsed, (unsigned)HOST_GAME_STATE_BYTES);
    void *p = gameStatePool+nGameStateUsed;
    nGameStateUsed += bytes;
    return p;
}

void *eng_map_alloc(uint32_t bytes)
{
    bytes = (bytes+15)&~15u;
    if (bytes > HOST_MAP_BYTES-nMapUsed)
        sys_error("pool map: %u bytes requested, %u of %u used", (unsigned)bytes, (unsigned)nMapUsed, (unsigned)HOST_MAP_BYTES);
    void *p = mapPool+nMapUsed;
    memset(p, 0, bytes);
    nMapUsed += bytes;
    return p;
}

uint32_t host_game_state_used(void) { return nGameStateUsed; }

/* b64_mem_reset of the game state row (online thin mode, test/net.c): the
 * row is filled with a pattern, so a read of the old contents shows. */
void host_game_state_reset(void)
{
    memset(gameStatePool, 0xa5, HOST_GAME_STATE_BYTES);
    nGameStateUsed = 0;
}
uint32_t host_map_used(void) { return nMapUsed; }
uint32_t host_map_world_bytes(void) { return nMapWorld; }
uint32_t host_request_count(void) { return nRequests; }

void eng_log(const char *fmt, ...)
{
    if (!host_verbose)
        return;
    va_list arguments;
    va_start(arguments, fmt);
    vfprintf(stderr, fmt, arguments);
    fputc('\n', stderr);
    va_end(arguments);
}

/* ---- the resource archives (docs/formats/src-rff.md) ---- */
static int NameEqual(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
    {
        char ca = *a >= 'a' && *a <= 'z' ? *a-32 : *a, cb = *b >= 'a' && *b <= 'z' ? *b-32 : *b;
        if (ca != cb) return 0;
    }
    return *a == *b;
}

static ENTRY *Lookup(ARCHIVE *r, const char *pzType, const char *pzName, int32_t id)
{
    for (uint32_t i = 0; i < r->count; i++)
    {
        ENTRY *e = &r->entries[i];
        if (strcmp(e->type, pzType) != 0)
            continue;
        if (pzName ? NameEqual(e->name, pzName) : ((e->flags&1) && e->id == id))
            return e;
    }
    return NULL;
}

static const uint8_t *Body(ARCHIVE *r, ENTRY *e)
{
    if (!e->data)
    {
        e->data = malloc(e->size ? e->size : 1);
        memcpy(e->data, r->data+e->offset, e->size);
        if (e->flags&16)
            for (uint32_t i = 0; i < e->size && i < 256; i++)
                e->data[i] ^= (uint8_t)(i>>1);
        e->datasize = e->size;
    }
    return e->data;
}

static void OpenArchive(ARCHIVE *r, const char *pzDataDir, const char *pzName)
{
    r->data = ReadFile(pzDataDir, pzName, &r->size);
    if (r->size < 32 || memcmp(r->data, "RFF\x1a", 4) != 0)
        sys_error("host: %s is not a resource archive", pzName);
    uint32_t version = r->data[4]|(r->data[5]<<8), offset = le32(r->data+8);
    r->count = le32(r->data+12);
    if (offset > r->size || r->count > (r->size-offset)/48)
        sys_error("host: %s directory out of range", pzName);
    uint8_t *dir = malloc(48*r->count+1);
    memcpy(dir, r->data+offset, 48*r->count);
    if ((version>>8) == 3)
    {
        uint32_t key = (offset*(1+(version&0xff)))&0xffff;
        for (uint32_t i = 0; i < 48*r->count; i++)
            dir[i] ^= (uint8_t)(((key+i)&0xffff)>>1);
    }
    r->entries = calloc(r->count+1, sizeof(ENTRY));
    for (uint32_t i = 0; i < r->count; i++)
    {
        const uint8_t *d = dir+48*i;
        ENTRY *e = &r->entries[i];
        e->offset = le32(d+16);
        e->size = le32(d+20);
        e->flags = d[32];
        memcpy(e->type, d+33, 3);
        memcpy(e->name, d+36, 8);
        e->id = (int32_t)le32(d+44);
        if (e->offset > r->size || e->size > r->size-e->offset)
            sys_error("host: %s entry %u out of range", pzName, (unsigned)i);
    }
    free(dir);
}

void host_open(const char *pzDataDir)
{
    pzHostData = pzDataDir;
    char path[1024];
    OpenArchive(&blood, pzDataDir, "BLOOD.RFF");
    OpenArchive(&sounds, pzDataDir, "sounds.rff");
    if (!DataPath(pzDataDir, "tables.dat", path, sizeof(path)) || tw_tables_load(path))
        sys_error("host: cannot load %s/tables.dat", pzDataDir);
    if (tw_art_load(pzDataDir, NULL, &art))
        sys_error("host: cannot load the art files of %s", pzDataDir);
    pSurface = ReadFile(pzDataDir, "surface.dat", &nSurfaceBytes);
    pIniText[0] = ReadFile(pzDataDir, "blood.ini", &nIniBytes[0]);
    if (DataPath(pzDataDir, "cryptic/CRYPTIC.INI", path, sizeof(path)))
        pIniText[1] = ReadFile(pzDataDir, "cryptic/CRYPTIC.INI", &nIniBytes[1]);
    nHostTracks = 0;
    for (int i = 1; i < 100; i++)
    {
        char name[16];
        snprintf(name, sizeof(name), "blood%02d.ogg", i);
        nHostTracks += DataPath(pzDataDir, name, path, sizeof(path));
    }
}

/* docs/formats/src-sound.md section 2: effect id -> SFX record -> RAW by name. */
int32_t eng_snd_sample_bytes(int32_t sound)
{
    ENTRY *e = Lookup(&sounds, "SFX", NULL, sound);
    if (!e)
        return -1;
    const uint8_t *p = Body(&sounds, e);
    if (e->size < 21 || p[e->size-1] != 0)
        sys_error("host: SFX %d record", (int)sound);
    ENTRY *raw = Lookup(&sounds, "RAW", (const char *)p+20, 0);
    if (!raw)
        return -1;
    return (int32_t)raw->size;
}

const void *eng_res(uint32_t type, int32_t id, uint32_t *bytes)
{
    ENTRY *e = NULL;
    uint32_t size = 0;
    const uint8_t *p = NULL;
    switch (type)
    {
    case ENG_RES_SEQ:
        e = Lookup(&blood, "SEQ", NULL, id);
        if (e) { p = Body(&blood, e); size = e->size; }
        break;
    case ENG_RES_QAVSIM:
        e = Lookup(&blood, "QAV", NULL, id);
        if (e)
        {
            /* The simulation part: the 36-byte header, then bytes 0..11 of
             * each 204-byte frame. Built once, kept in the entry. */
            if (!e->data)
            {
                uint8_t *src = malloc(e->size ? e->size : 1);
                memcpy(src, blood.data+e->offset, e->size);
                if (e->flags&16)
                    for (uint32_t i = 0; i < e->size && i < 256; i++)
                        src[i] ^= (uint8_t)(i>>1);
                int nFrames = (int)le32(src+8);
                if (e->size < 36 || nFrames < 0 || e->size != 36u+204u*(uint32_t)nFrames)
                    sys_error("host: QAV %d has %u bytes for %d frames", (int)id, (unsigned)e->size, nFrames);
                e->datasize = 36+12*nFrames;
                e->data = malloc(e->datasize);
                memcpy(e->data, src, 36);
                for (int i = 0; i < nFrames; i++)
                    memcpy(e->data+36+12*i, src+36+204*i, 12);
                free(src);
            }
            p = e->data;
            size = e->datasize;
        }
        break;
    case ENG_RES_COSINE:
        e = Lookup(&blood, "DAT", "COSINE", 0);
        if (e) { p = Body(&blood, e); size = e->size; }
        break;
    case ENG_RES_SURFACE:
        p = pSurface;
        size = nSurfaceBytes;
        break;
    case ENG_RES_INI:
        if (id >= 0 && id < 2 && pIniText[id])
        {
            p = pIniText[id];
            size = nIniBytes[id];
        }
        break;
    }
    if (bytes)
        *bytes = size;
    return p;
}

void eng_tile_hint(int32_t tile) { (void)tile; }
void eng_tile_keep(int32_t tile) { (void)tile; }
int32_t eng_tile_model(int32_t tile) { (void)tile; return -1; }

/* ---- requests: counted, otherwise ignored (the oracle ran without sound) ---- */
/* Code units: the host has none; the guard (test/guard.c) checks the
 * families the game asked for, and the match unit `mp` against the last
 * list (host_unit_mp). */
int host_unit_mp;
void eng_code_units(const char *const *names, uint32_t count)
{
    host_unit_mp = 0;
    for (uint32_t i = 0; i < count; i++)
        if (!strcmp(names[i], "mp"))
            host_unit_mp = 1;
}

/* eng_code_run: as the engine's, a unit is called only from resident code
 * (a run inside a run is fatal); the unit is "loaded" for the call. */
int host_unit_running = -1;
const char *host_drop_unit;
static const struct { const char *pzName; uint32_t (*entry)(uint32_t); } hostUnits[] = {
#define X(u) { #u, b64_unit_##u },
    GAME_UNITS(X)
#undef X
};
uint32_t eng_code_run(const char *unit, uint32_t arg)
{
    const int nUnits = (int)(sizeof(hostUnits)/sizeof(hostUnits[0]));
    int i = 0;
    while (i < nUnits && strcmp(hostUnits[i].pzName, unit) != 0)
        i++;
    if (i == nUnits)
    {
        fprintf(stderr, "eng_code_run: unknown code unit %s\n", unit);
        exit(4);
    }
    if (host_unit_running != -1)
    {
        fprintf(stderr, "eng_code_run: code unit %s run while a unit executes\n", unit);
        exit(4);
    }
    host_unit_running = host_drop_unit && !strcmp(host_drop_unit, unit) ? nUnits : i;
    uint32_t nResult = hostUnits[i].entry(arg);
    host_unit_running = -1;
    return nResult;
}

/* Sound (b64/snd.h): counted; the harness hears nothing. A play of an
 * effect without a sample plays nothing, as on the cart. */
uint32_t host_snd_requests;
int32_t host_music_track = -1;
static int nSndHandle;
int32_t host_snd_listeners;
void eng_snd_listeners(const int32_t (*xyza)[4], int32_t count) { (void)xyza; host_snd_listeners = count; host_snd_requests++; }
int eng_snd_play(int32_t sfx_id, uint32_t owner, int32_t x, int32_t y, int32_t z, int32_t volume, int32_t pitch_q16, uint32_t flags)
{
    (void)owner; (void)x; (void)y; (void)z; (void)volume; (void)pitch_q16; (void)flags;
    host_snd_requests++;
    return eng_snd_sample_bytes(sfx_id) < 0 ? -1 : nSndHandle++;
}
void eng_snd_move(uint32_t owner, int32_t x, int32_t y, int32_t z) { (void)owner; (void)x; (void)y; (void)z; host_snd_requests++; }
void eng_snd_set_volume(uint32_t owner, int32_t volume) { (void)owner; (void)volume; host_snd_requests++; }
void eng_snd_stop(uint32_t owner) { (void)owner; host_snd_requests++; }
void eng_snd_end_loop(uint32_t owner) { (void)owner; host_snd_requests++; }
void eng_snd_stop_all(void) { host_snd_requests++; }
int eng_snd_playing(uint32_t owner) { (void)owner; return 0; }
int eng_snd_ambient(int32_t sfx_id, int32_t x, int32_t y, int32_t z, int32_t near, int32_t far, int32_t volume)
{
    (void)sfx_id; (void)x; (void)y; (void)z; (void)near; (void)far; (void)volume;
    host_snd_requests++;
    return -1;
}
void eng_snd_ambient_clear(void) { host_snd_requests++; }
void eng_snd_music(int32_t track, int32_t loop) { (void)loop; host_music_track = track; host_music_song[0] = 0; host_snd_requests++; }
int32_t eng_snd_music_tracks(void) { return nHostTracks; }
/* A song is BLOOD.RFF's MID entry of that name (any case, ".MID" left
 * out); playing one stops the CD track. */
char host_music_song[16];
int32_t eng_snd_song(const char *name, uint32_t flags)
{
    (void)flags;
    host_snd_requests++;
    size_t n = 0;
    while (name[n] && name[n] != '.' && n < sizeof(host_music_song)-1)
        n++;
    char song[16];
    memcpy(song, name, n);
    song[n] = 0;
    if (!Lookup(&blood, "MID", song, 0))
        return -1;
    memcpy(host_music_song, song, n+1);
    host_music_track = 0;
    return 0;
}
void eng_snd_volume(int32_t fx, int32_t music) { (void)fx; (void)music; host_snd_requests++; }

/* 2D: logged to host_2d_log when set (blood-trace --draw), counted. */
FILE *host_2d_log;
uint32_t host_2d_calls;
void (*host_2d_hook)(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle,
    int32_t picnum, int32_t shade, int32_t pal, int32_t stat);
void eng_rotatesprite(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle,
                      int32_t picnum, int32_t shade, int32_t pal, int32_t stat,
                      int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2)
{
    host_2d_calls++;
    if (host_2d_hook)
        host_2d_hook(layer, sx, sy, zoom, angle, picnum, shade, pal, stat);
    if (host_2d_log)
        fprintf(host_2d_log, "2d layer %d at %d.%04d,%d.%04d zoom %d ang %d tile %d shade %d pal %d stat %d clip %d,%d-%d,%d\n",
            (int)layer, (int)(sx>>16), (int)(((sx&0xffff)*10000)>>16), (int)(sy>>16), (int)(((sy&0xffff)*10000)>>16),
            (int)zoom, (int)angle, (int)picnum, (int)shade, (int)pal, (int)stat, (int)cx1, (int)cy1, (int)cx2, (int)cy2);
}
int32_t host_crosshair;
int32_t eng_crosshair(void) { return host_crosshair; }

/* Resources read on demand: the full QAV files of BLOOD.RFF. */
uint32_t eng_res_read(uint32_t type, int32_t id, uint32_t offset, void *dst, uint32_t bytes)
{
    if (type != ENG_RES_QAV)
        sys_error("host: eng_res_read type %u", (unsigned)type);
    ENTRY *e = Lookup(&blood, "QAV", NULL, id);
    if (!e || offset >= e->size)
        return 0;
    if (bytes > e->size-offset)
        bytes = e->size-offset;
    /* From the archive itself: the entry's cached data holds the
     * simulation part (ENG_RES_QAVSIM above). */
    uint8_t *out = (uint8_t *)dst;
    memcpy(out, blood.data+e->offset+offset, bytes);
    if (e->flags&16)
        for (uint32_t i = offset; i < offset+bytes && i < 256; i++)
            out[i-offset] ^= (uint8_t)(i>>1);
    return bytes;
}
void eng_music_stop(void) { nRequests++; }
/* The last message (blood-trace --view). */
char host_msg_text[128];
int32_t host_msg_pal, host_msg_priority;
uint32_t host_msg_count;
void eng_msg(const char *text, int32_t pal, int32_t priority)
{
    nRequests++;
    host_msg_count++;
    snprintf(host_msg_text, sizeof(host_msg_text), "%s", text);
    host_msg_pal = pal;
    host_msg_priority = priority;
    if (host_verbose && text[0])
        fprintf(stderr, "message: %s\n", text);
}

/* A message for one player's view: the last per player (blood-trace --mp). */
char host_msg_to_text[GAME_NET_PLAYERS_MAX][128];
uint32_t host_msg_to_count[GAME_NET_PLAYERS_MAX];
void eng_msg_to(int32_t player, const char *text, int32_t pal, int32_t priority)
{
    if (player < 0)
    {
        eng_msg(text, pal, priority);
        return;
    }
    nRequests++;
    if (player >= GAME_NET_PLAYERS_MAX)
        return;
    host_msg_to_count[player]++;
    snprintf(host_msg_to_text[player], sizeof(host_msg_to_text[player]), "%s", text);
    if (host_verbose && text[0])
        fprintf(stderr, "message to player %d: %s\n", (int)player, text);
}

/* eng_net_origin: nothing in local play; the harness counts the calls by
 * kind (an origin set, ENG_NET_ONLY, the end) and checks they pair. */
uint32_t host_net_origin_calls[3];
static int nNetOrigin = -1;
void eng_net_origin(int32_t player, uint32_t flags)
{
    if (player < 0)
    {
        if (nNetOrigin < 0)
            sys_error("host: eng_net_origin(-1) with no origin set");
        host_net_origin_calls[2]++;
        nNetOrigin = -1;
        return;
    }
    if (nNetOrigin >= 0)
        sys_error("host: eng_net_origin nested (player %d inside %d)", (int)player, nNetOrigin);
    if (player >= GAME_NET_PLAYERS_MAX)
        sys_error("host: eng_net_origin player %d", (int)player);
    host_net_origin_calls[(flags & ENG_NET_ONLY) ? 1 : 0]++;
    nNetOrigin = player;
}

/* ---- tiles ---- */
static int32_t TexelTransparent(int32_t tilenum, int32_t x, int32_t y)
{
    const uint8_t *pixels = art.pixels[tilenum];
    return !pixels || pixels[x*art.size[tilenum].y+y] == 255;
}

/* ---- the source map ---- */
static void Decode(uint8_t *p, uint32_t size, uint32_t key)
{
    for (uint32_t i = 0; i < size; i++)
        p[i] ^= (uint8_t)(key+i);
}

int host_map_names(char (*names)[16], int nMax)
{
    int n = 0;
    for (uint32_t i = 0; i < blood.count && n < nMax; i++)
        if (strcmp(blood.entries[i].type, "MAP") == 0)
            snprintf(names[n++], 16, "%s", blood.entries[i].name);
    char path[1024];
    snprintf(path, sizeof(path), "%s/cryptic", pzHostData);
    DIR *d = opendir(path);
    if (!d)
        return n;
    char found[64][16];
    int nFound = 0;
    for (struct dirent *de; (de = readdir(d)) != NULL && nFound < 64;)
    {
        size_t len = strlen(de->d_name);
        if (len > 4 && len < 16 && strcmp(de->d_name+len-4, ".MAP") == 0)
        {
            snprintf(found[nFound], 16, "%.*s", (int)(len-4), de->d_name);
            nFound++;
        }
    }
    closedir(d);
    /* readdir's order is the file system's: sort for stable reports */
    for (int i = 1; i < nFound; i++)
        for (int j = i; j > 0 && strcmp(found[j-1], found[j]) > 0; j--)
        {
            char t[16];
            memcpy(t, found[j], 16); memcpy(found[j], found[j-1], 16); memcpy(found[j-1], t, 16);
        }
    for (int i = 0; i < nFound && n < nMax; i++)
        memcpy(names[n++], found[i], 16);
    return n;
}

void host_load_map(const char *pzName, int nPool, int nXSpriteGrowth, game_map_t *pMap)
{
    if (nPool <= 0)
        sys_error("host: pool %d", nPool);
    /* Blood's maps are in BLOOD.RFF, Cryptic Passage's are files in
     * cryptic/ and run with the add-on's tiles: its ART files take the
     * place of the base game's files of the same name, as in the oracle
     * (docs/specs/oracle-fixtures.md section 10: 137 tiles of files 007
     * and 015 change size or offsets, and sizes and offsets are
     * simulation state through sprite extents and collision). */
    ENTRY *e = Lookup(&blood, "MAP", pzName, 0);
    uint32_t nSize;
    uint8_t *pData, *pRaw;
    if (e)
    {
        nSize = e->size;
        pRaw = malloc(nSize);
        memcpy(pRaw, Body(&blood, e), nSize);
        /* After a Cryptic Passage map the base game's art again, as the
         * engine binds each map's own tile set. */
        if (bArtCryptic)
        {
            if (tw_art_load(pzHostData, NULL, &art))
                sys_error("host: cannot load the art files of %s", pzHostData);
            bArtCryptic = 0;
        }
    }
    else
    {
        char name[64];
        snprintf(name, sizeof(name), "cryptic/%s.MAP", pzName);
        pRaw = ReadFile(pzHostData, name, &nSize);
        char path[1024];
        snprintf(path, sizeof(path), "%s/cryptic", pzHostData);
        if (tw_art_load(pzHostData, path, &art))
            sys_error("host: cannot load the art files of %s with %s", pzHostData, path);
        bArtCryptic = 1;
    }
    pData = malloc(nSize);
    memcpy(pData, pRaw, nSize);
    if (nSize < 6+37+4 || memcmp(pData, "BLM\x1a", 4) != 0)
        sys_error("host: map %s: bad signature", pzName);
    memset(pMap, 0, sizeof(*pMap));
    /* The pack's name: lower case (game_map_t.name). */
    for (int i = 0; i < (int)sizeof(pMap->name)-1 && pzName[i]; i++)
        pMap->name[i] = (char)(pzName[i] >= 'A' && pzName[i] <= 'Z' ? pzName[i]+32 : pzName[i]);
    pMap->version = (uint16_t)(pData[4]|(pData[5]<<8));
    int const bVersion7 = (pMap->version&0xff00) == 0x700;
    uint8_t *h = pData+6;
    uint32_t mark = le32(h+22);
    if (mark != 0 && mark != 0x7474614Du && mark != 0x4D617474u)
        Decode(h, 37, 0x4D);
    pMap->startx = (int32_t)le32(h);
    pMap->starty = (int32_t)le32(h+4);
    pMap->startz = (int32_t)le32(h+8);
    pMap->startang = le16(h+12);
    pMap->startsect = le16(h+14);
    pMap->pskybits = le16(h+16);
    pMap->visibility = (int32_t)le32(h+18);
    pMap->mark = le32(h+22);
    pMap->parallaxtype = h[26];
    pMap->revision = (int32_t)le32(h+27);
    int const nSectors = le16(h+31), nWalls = le16(h+33), nSprites = le16(h+35);
    uint8_t *p = h+37;
    if (bVersion7)
    {
        Decode(p, 128, nWalls);
        if (le32(p+64) != 56 || le32(p+68) != 24 || le32(p+72) != 60)
            sys_error("host: map %s: extension record sizes", pzName);
        p += 128;
    }
    if (pMap->pskybits < 0 || pMap->pskybits > 8)
        sys_error("host: map %s: pskybits", pzName);
    p += 2*(1<<pMap->pskybits);
    if (nPool < nSprites)
        sys_error("host: map %s has %d sprites, pool %d", pzName, nSprites, nPool);
    tw_world_new(nSectors, nWalls, 0, nPool, art.count, 4096);
    for (int32_t t = 0; t < art.count; t++)
    {
        tilesiz[t] = art.size[t];
        picanm[t] = art.anim[t];
        tileUpdatePicSiz(t);
    }
    build_bind_texel(TexelTransparent);
    free(pXSectors); free(pXWalls); free(pXSprites);
    pXSectors = malloc(60*(size_t)nSectors+1);
    pXWalls = malloc(24*(size_t)nWalls+1);
    pXSprites = malloc(56*(size_t)nSprites+1);
    uint8_t *pEnd = pData+nSize-4;
#define NEED(n) do { if ((size_t)(pEnd-p) < (size_t)(n)) sys_error("host: map %s is truncated", pzName); } while (0)
    for (int i = 0; i < nSectors; i++)
    {
        NEED(40);
        if (bVersion7)
            Decode(p, 40, pMap->revision*40);
        memcpy(&sector[i], p, 40);
        p += 40;
        if (sector[i].extra > 0)
        {
            NEED(60);
            memcpy(pXSectors+60*pMap->xsector_count++, p, 60);
            p += 60;
        }
    }
    for (int i = 0; i < nWalls; i++)
    {
        NEED(32);
        if (bVersion7)
            Decode(p, 32, (pMap->revision*40)|0x4D);
        memcpy(&wall[i], p, 32);
        p += 32;
        if (wall[i].extra > 0)
        {
            NEED(24);
            memcpy(pXWalls+24*pMap->xwall_count++, p, 24);
            p += 24;
        }
    }
    for (int i = 0; i < nSprites; i++)
    {
        NEED(44);
        if (bVersion7)
            Decode(p, 44, (pMap->revision*44)|0x4D);
        memcpy(&sprite[i], p, 44);
        p += 44;
        if (sprite[i].extra > 0)
        {
            NEED(56);
            memcpy(pXSprites+56*pMap->xsprite_count++, p, 56);
            p += 56;
        }
    }
#undef NEED
    if (p != pEnd)
        sys_error("host: map %s: %d bytes left over", pzName, (int)(pEnd-p));
    pMap->crc = le32(pEnd);
    if (Bcrc32(pRaw, (int)nSize-4, 0) != pMap->crc)
        sys_error("host: map %s does not match its checksum", pzName);
    free(pData);
    free(pRaw);
    pMap->xsector = pXSectors;
    pMap->xwall = pXWalls;
    pMap->xsprite = pXSprites;
    pMap->xsprite_growth = nXSpriteGrowth;
    tw_world_rebind(nSprites);
    /* The map row holds the world tables too. */
    build_counts_t counts = { nSectors, nWalls, nSprites, nPool };
    nMapWorld = ((40u*nSectors+15)&~15u)+((32u*(nWalls+1)+15)&~15u)+((44u*nPool+15)&~15u)+build_world_side_bytes(&counts);
    if (nMapWorld > HOST_MAP_BYTES)
        sys_error("pool map: world tables need %u of %u", (unsigned)nMapWorld, (unsigned)HOST_MAP_BYTES);
    nMapUsed = nMapWorld;
}
