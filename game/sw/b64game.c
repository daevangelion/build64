/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/game.c at befcdd0 (InitGame, InitRunLevel, the level loop); see game/sw/LICENSE. */
/* What the engine calls in the game (b64/game.h), for Shadow Warrior.
 * Bring-up stage (PORT.md section 2): start a map, run ticks, hash. */
#include "build.h"
#include "names2.h"
#include "lists.h"
#include "panel.h"
#include "game.h"
#include "tags.h"
#include "player.h"
#include "net.h"
#include "track.h"
#include "parent.h"

extern GAME_SET gs;
extern const GAME_SET gs_defaults;
extern BOOL NewGame, ExitLevel, FinishedLevel, QuitFlag;
extern short Level, Skill;
extern char LevelName[20];
extern char UserMapName[80];
extern char PlaxBits;
extern int movefifoplc;
extern TRACK Track[MAX_TRACKS];
extern unsigned char palette_data[256][3];
extern SHORT OrigCommPlayers;
extern ParentalStruct aVoxelArray[MAXTILES];
VOID InitLevel(VOID);
VOID InitPalette(VOID);
VOID SortBreakInfo(VOID);
VOID InitTimingVars(VOID);
VOID InitPlayerGameSettings(void);
VOID domovethings(VOID);
VOID FindLevelInfo(char *map_name, short *level);

static const game_map_t *mapNow;

void SwLoadLevel(void)
{
    PLAYERp pp = Player;

    if (!mapNow)
        sys_error("sw: InitLevel outside game_map_start");
    pp->posx = mapNow->startx;
    pp->posy = mapNow->starty;
    pp->posz = mapNow->startz;
    pp->pang = mapNow->startang;
    pp->cursectnum = mapNow->startsect;
    visibility = mapNow->visibility;
}

void game_init(void)
{
    int i;

    build_set_spritelists(BUILD_LISTS_HEAD);
    sw_tiles_bound();
    gs = gs_defaults;
    numplayers = 1;
    myconnectindex = 0;
    connecthead = 0;
    connectpoint2[0] = -1;
    CommPlayers = 1;

    // InitGame's part that is not the PC's
    memcpy(palette_data, palette, 768);
    InitPalette();
    SortBreakInfo();
    parallaxyoffs = 0;
    parallaxtype = 1;
    pskyoff[0] = 0;
    pskybits = PlaxBits;
    parallaxyscale = 8192;
    memset(Track, 0, sizeof(Track));
    memset(Player, 0, sizeof(Player));
    for (i = 0; i < MAX_SW_PLAYERS; i++)
        INITLIST(&Player[i].PanelSpriteList);
    // LoadKVXFromScript's start (scrip2.c): no tile has a voxel or a
    // parental-lock replacement until the cook's tables (S8) fill them.
    // Left at 0, map start made an original-tile record for every wall and
    // sector (JS_InitLockouts; 159 KB of heap on $yamato).
    memset(aVoxelArray, -1, sizeof(aVoxelArray));
}

void game_session(int32_t skill, uint32_t flags)
{
    (void)flags;
    Skill = (short)skill;
}

void game_new(int32_t episode, int32_t skill)
{
    (void)episode;
    Skill = (short)skill;
    NewGame = TRUE;
}

/* A local match: the players as the game's start-up connects them
 * (InitGame after initmultiplayers: numplayers, the connect list,
 * CommPlayers) with CommEnabled off, as no network code runs (so auto-aim
 * is gs.AutoAim for player 0 only, InitPlayerGameSettings; the oracle's
 * dmtank agrees), then the game settings as its multiplayer menu's Start
 * Game sets them (menus.c MNU_StartNetGame: Skill is the monsters setting
 * - 1, so no monsters is -1; gNet from gs). Mapping of b64/game.h's
 * fields: PORT.md 3.14. */
void game_new_match(const game_match_t *match)
{
    int i, n = match->players;

    if (n < 1 || n > MAX_SW_PLAYERS)
        sys_error("sw: match players out of range");
    numplayers = (short)n;
    myconnectindex = 0;
    connecthead = 0;
    for (i = 0; i < n; i++)
        connectpoint2[i] = (short)(i + 1 < n ? i + 1 : -1);
    CommPlayers = (BYTE)n;
    OrigCommPlayers = (SHORT)n;
    CommEnabled = FALSE;
    memset(&gNet, 0, sizeof(gNet));
    Skill = (short)(match->mode != GAME_MODE_SP && match->monsters == 0 ? -1 : match->skill);
    if (match->mode != GAME_MODE_SP)
    {
        gNet.AutoAim = gs.AutoAim;
        gNet.SpawnMarkers = match->weapons == 3 || match->items == 2;
        gNet.HurtTeammate = match->friendly_fire != 0;
        gNet.Nuke = gs.NetNuke;
        gNet.KillLimit = match->frag_limit;
        gNet.TimeLimit = match->time_limit_ticks * 4; // 30 Hz ticks in 120ths of a second
        gNet.TimeLimitClock = gNet.TimeLimit;
        gNet.TeamPlay = match->mode == GAME_MODE_TEAMS;
        gNet.MultiGameType = match->mode == GAME_MODE_COOP ? MULTI_GAME_COOPERATIVE : MULTI_GAME_COMMBAT;
        gNet.NoRespawn = match->mode != GAME_MODE_COOP && match->weapons == 0;
    }
    NewGame = TRUE;
}

void game_map_start(const game_map_t *map)
{
    char name[24];
    short level = 0;

    mapNow = map;
    snprintf(name, sizeof(name), "%s.map", map->name);
    FindLevelInfo(name, &level);
    if (level > 0)
    {
        Level = level;
        UserMapName[0] = 0;
    }
    else
    {
        Level = 0;
        snprintf(UserMapName, sizeof(UserMapName), "%s", name);
    }
    ExitLevel = FALSE;
    InitLevel();
    // InitRunLevel's part that is not the PC's
    InitPlayerGameSettings();
    InitTimingVars();
    mapNow = NULL;
}

/* One game tick with the packets already queued for it: totalclock is 3 x
 * the ticks done before and after it (sw-oracle-fixtures.md 1). */
void sw_run_tick(void)
{
    domovethings();
    totalclock += synctics;
    ototalclock = totalclock;
}

/* Bring-up: one game tick (40 Hz in the original) per engine tick (30 Hz),
 * PORT.md S-question on the tick rate. Input: none yet (zero packets). */
void game_tick(const game_input_t *input, int32_t count)
{
    int i;

    (void)input;
    for (i = 0; i < count && i < MAX_SW_PLAYERS; i++)
        memset(&Player[i].inputfifo[movefifoplc & (MOVEFIFOSIZ - 1)], 0, sizeof(SW_PACKET));
    sw_run_tick();
}

/* Bring-up hash: the world tables and the players' positions (FNV-1a over
 * the records; host only until a member-wise hash is written). */
static uint64_t hash_bytes(uint64_t h, const void *data, size_t n)
{
    const uint8_t *p = data;

    while (n--)
    {
        h ^= *p++;
        h *= 1099511628211ull;
    }
    return h;
}

uint64_t game_state_hash(void)
{
    uint64_t h = 14695981039346656037ull;
    int i;

    h = hash_bytes(h, sector, sizeof(sectortype) * (size_t)numsectors);
    h = hash_bytes(h, wall, sizeof(walltype) * (size_t)numwalls);
    for (i = 0; i < build_spritepool; i++)
        if (sprite[i].statnum < MAXSTATUS)
            h = hash_bytes(h, &sprite[i], sizeof(spritetype));
    for (i = 0; i < numplayers; i++)
    {
        h = hash_bytes(h, &Player[i].posx, sizeof(Player[i].posx) * 3);
        h = hash_bytes(h, &Player[i].pang, sizeof(Player[i].pang));
    }
    h = hash_bytes(h, &randomseed, sizeof(randomseed));
    return h;
}

void game_stop_info(game_stop_t *out)
{
    memset(out, 0, sizeof(*out));
    if (ExitLevel)
        out->reason = FinishedLevel ? GAME_STOP_EXIT_NORMAL : GAME_STOP_RESTART;
}
