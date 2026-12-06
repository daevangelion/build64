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
#include "interp.h"
#include "parent.h"
#include "swmem.h"
#include "sounds.h"
#include "swsave.h"
#include "b64/game.h"

_Static_assert(SW_PLAYER_SLOTS == GAME_PLAYERS_MAX, "the game's player records are a match's players");

extern GAME_SET gs;
extern const GAME_SET gs_defaults;
extern BOOL NewGame, ExitLevel, FinishedLevel, QuitFlag, FinishAnim;
extern short Level, Skill;
extern char LevelName[20];
extern char UserMapName[80];
extern int movefifoplc;
extern TRACK Track[MAX_TRACKS];
extern unsigned char palette_data[256][3];
extern SHORT OrigCommPlayers;
VOID InitLevel(VOID);
VOID InitTimingVars(VOID);
VOID InitPlayerGameSettings(void);
VOID domovethings(VOID);
VOID FindLevelInfo(char *map_name, short *level);
void sw_packet_from_input(const game_input_t *in, PLAYERp pp, SW_PACKET *loc);
extern uint32_t sw_ticks, sw_draws_base;
unsigned sw_krand_draws(void);

static const game_map_t *mapNow;
/* A level ran since game_init: the next map start ends it first. */
static int levelLive;

/* TerminateLevel's part that is the game's own memory (the original ran it
 * before loading the next map; here the next map is bound already, so no
 * world table is touched): the players' records carried to the next level
 * (puser), the sprite and sector records, weapon pictures, track points,
 * the parental-lock lists, the interpolation lists; the game state row's
 * region then starts over, as after boot (a save's base, sw-save.md 5.1). */
static void SwLevelEnd(void)
{
    extern USER puser[SW_PLAYER_SLOTS];
    VOID JS_UnInitLockouts(void);
    int pnum;

    for (pnum = 0; pnum < numplayers; pnum++)
    {
        short s = Player[pnum].PlayerSprite;

        if (s >= 0 && s < MAXSPRITES && User[s])
            memcpy(&puser[pnum], User[s], sizeof(USER));
    }
    SwRecordsFree(1);
    // TerminateLevel's per-player part after pClearSpriteList: nothing of
    // the player records may point at the freed weapon pictures or sprites
    // (a restart keeps the records, NewGame FALSE)
    for (pnum = 0; pnum < SW_PLAYER_SLOTS; pnum++)
    {
        PLAYERp pp = Player + pnum;

        pp->DoPlayerAction = NULL;
        pp->SpriteP = NULL;
        pp->PlayerSprite = -1;
        pp->UnderSpriteP = NULL;
        pp->PlayerUnderSprite = -1;
        memset(pp->HasKey, 0, sizeof(pp->HasKey));
        pp->CurWpn = NULL;
        memset(pp->Wpn, 0, sizeof(pp->Wpn));
        memset(pp->InventorySprite, 0, sizeof(pp->InventorySprite));
        memset(pp->InventoryTics, 0, sizeof(pp->InventoryTics));
        pp->Killer = -1;
        // and the other weapon pictures the original left pointing at freed
        // memory
        pp->Chops = NULL;
        pp->InventorySelectionBox = NULL;
        pp->MiniBarHealthBox = NULL;
        pp->MiniBarAmmo = NULL;
        memset(pp->MiniBarHealthBoxDigit, 0, sizeof(pp->MiniBarHealthBoxDigit));
        memset(pp->MiniBarAmmoDigit, 0, sizeof(pp->MiniBarAmmoDigit));
    }
    JS_UnInitLockouts();
    numinterpolations = startofdynamicinterpolations = 0;
    short_numinterpolations = short_startofdynamicinterpolations = 0;
    sw_mem_level_end();
    // a new game's player records are the boot's (the original's new game
    // ran in a fresh program after its menus): nothing the last level left
    // there (talking, diving, flags) reaches the map start, so a save's base
    // is the first map start's
    if (NewGame)
    {
        memset(Player, 0, sizeof(PLAYER) * SW_PLAYER_SLOTS);
        for (pnum = 0; pnum < SW_PLAYER_SLOTS; pnum++)
            INITLIST(&Player[pnum].PanelSpriteList);
    }
}

UNIT_CODE(gstart) void SwLoadLevel(void)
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
    const void *pal;
    uint32_t palBytes;
    int i;

    build_set_variant(BUILD_VARIANT_3DR);
    build_set_spritelists(BUILD_LISTS_HEAD);
    // the tile bound, the game state row, the edition's tables, the sound
    // table's samples, the break tables: gstart's boot op
    eng_code_run("gstart", SW_GSTART_BOOT);
    gs = gs_defaults;
    numplayers = 1;
    myconnectindex = 0;
    connecthead = 0;
    connectpoint2[0] = -1;
    CommPlayers = 1;

    // InitGame's part that is not the PC's (InitPalette built the PC's
    // palette lookups only, colormap.c): palette_data is the base palette
    // as stored, as the PC's video palette was (pp->temp_pal copies it)
    pal = eng_res(ENG_RES_PALETTE, 0, &palBytes);
    if (pal && palBytes >= sizeof(palette_data))
        memcpy(palette_data, pal, sizeof(palette_data));
    parallaxyoffs = 0;
    parallaxtype = 1;
    parallaxyscale = 8192;
    memset(Track, 0, sizeof(Track));
    for (i = 0; i < SW_PLAYER_SLOTS; i++)
        INITLIST(&Player[i].PanelSpriteList);
}

/* game_session (b64/game.h): a route's session (engine/test, test builds
 * only). The god flag turns the game's god switch on after every map
 * start, as the save sets' harness does (sw-save.md 7.1), since a new
 * game (game_new) turns it off. */
static uint32_t sessionFlags;

void game_session(int32_t skill, uint32_t flags)
{
    Skill = (short)skill;
    sessionFlags = flags;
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

    if (n < 1 || n > SW_PLAYER_SLOTS)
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
    int i;

    mapNow = map;
    if (levelLive)
        SwLevelEnd();
    levelLive = 1;
    snprintf(name, sizeof(name), "%s.map", map->name);
    FinishAnim = 0; // the last level's boss cutscene was played (EndGameSequence's reset)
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
    InitNetVars(); // RunLevel's: the input queues from slot 0 (a level's base equal whatever ran before)
    InitTimingVars();
    SwSoundMapStart(); // its song and ambient sounds at the first tick (sounds.c)
    mapNow = NULL;
    sw_ticks = 0;
    sw_draws_base = sw_krand_draws();
    // the talking state as the reference's load leaves it (off, no voice):
    // whether a map start's sounds spoke follows the C library generator,
    // which no map start resets (sound only, R1), and a save's base must not
    for (i = 0; i < SW_PLAYER_SLOTS; i++)
    {
        Player[i].PlayerTalking = FALSE;
        Player[i].TalkVocnum = -1;
        Player[i].TalkVocHandle = -1;
    }
    SwSaveMapStart(); // the save's record slots (swsave.c)
    if (sessionFlags & GAME_SESSION_GOD)
        GodMode = TRUE;
}

/* One game tick with the packets already queued for it: totalclock is 3 x
 * the ticks done before and after it (sw-oracle-fixtures.md 1). */
static void sw_run_tick(void)
{
    domovethings();
    totalclock += synctics;
    ototalclock = totalclock;
}

/* One 40 Hz game tick (game_declare, sw-sim.md 1): each player's packet from
 * its input (swinput.c) into the queue slot the tick reads. */
void game_tick(const game_input_t *input, int32_t count)
{
    int i;

    sw_view_end(); // the tables the drawn view interpolated, back to the simulation's (b64view.c)
    for (i = 0; i < SW_PLAYER_SLOTS; i++)
    {
        SW_PACKET *loc = &Player[i].inputfifo[movefifoplc & (MOVEFIFOSIZ - 1)];

        if (i < count)
            sw_packet_from_input(&input[i], Player + i, loc);
        else
            memset(loc, 0, sizeof(*loc));
    }
    SwSoundTick();
    sw_run_tick();
    SwSoundLevelEnd();
    sw_ticks++;
}

