/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/game.c at 55c5f95 (app_main, Startup, checkcommandline's defaults, moveloop); see game/duke/LICENSE. */
/* What the engine calls in the game (b64/game.h), for Duke Nukem 3D: boot,
 * a new game or match, the map start, one tick, why the level stopped. */
#include "duke3d.h"
#include "dukecon.h"
#include "dukehash.h"
#include "dukeinput.h"
#include "dukemem.h"

_Static_assert(MAXSPRITES == 4096, "the sprite pool of duke-sim.md 5.2");

/* The edition (game.c, from the PC's group scan): the registered game. */
int gametype = GAMEGRP_GAME_DUKE;

static const game_map_t *mapNow;
/* game_new or game_new_match ran: the next map start is a new game's
 * (newgame, then enterlevel(MODE_GAME)). */
static int newPending;
/* The mode enterlevel starts the map in (the unit's argument's partner). */
static unsigned char levelMode;
/* The settings a session (game_session) asks for. */
static uint32_t sessionFlags;

/* Inside enterlevel, in place of loadboard: the start of the bound map. */
void duke_load_level(void)
{
    if (!mapNow)
        sys_error("duke: enterlevel outside game_map_start");
    ps[0].posx = mapNow->startx;
    ps[0].posy = mapNow->starty;
    ps[0].posz = mapNow->startz;
    ps[0].ang = mapNow->startang;
    ps[0].cursectnum = mapNow->startsect;
}

/* The player options every player has (duke-oracle-fixtures.md 1: auto-aim
 * on, mouse aiming off, weapon switching 3, auto-run off). */
static void PlayerOptions(void)
{
    int i;

    ud.mouseaiming = 0;
    ud.weaponswitch = 3;
    ud.auto_run = 0;
    for (i = 0; i < MAXPLAYERS; i++)
    {
        ps[i].aim_mode = 0;
        ps[i].auto_aim = 1;
        ps[i].weaponswitch = ud.weaponswitch;
    }
}

void game_init(void)
{
    if (build_spritepool && build_spritepool != MAXSPRITES)
        sys_error("duke: sprite pool %ld, the game's is %d", (long)build_spritepool, MAXSPRITES);
    build_set_variant(BUILD_VARIANT_3DR);
    build_set_spritelists(BUILD_LISTS_HEAD);
    gametype = GAMEGRP_GAME_DUKE;
    eng_code_run("gstart", DUKE_GSTART_BOOT); // the rows, the CON image

    // checkcommandline's defaults
    ud.fta_on = 1;
    ud.god = 0;
    ud.m_respawn_items = 0;
    ud.m_respawn_monsters = 0;
    ud.m_respawn_inventory = 0;
    ud.warp_on = 0;
    ud.cashman = 0;
    ud.m_player_skill = ud.player_skill = 2;
    ud.wchoice[0][0] = 3;
    ud.wchoice[0][1] = 4;
    ud.wchoice[0][2] = 5;
    ud.wchoice[0][3] = 7;
    ud.wchoice[0][4] = 8;
    ud.wchoice[0][5] = 6;
    ud.wchoice[0][6] = 0;
    ud.wchoice[0][7] = 2;
    ud.wchoice[0][8] = 9;
    ud.wchoice[0][9] = 1;

    // Startup's part that is not the PC's
    tilesiz[MIRROR].x = tilesiz[MIRROR].y = 0;
    numplayers = 1;
    myconnectindex = 0;
    connecthead = 0;
    connectpoint2[0] = -1;
    screenpeek = myconnectindex;
    ps[myconnectindex].palette = DUKE_PAL_BASE;

    // app_main's
    ud.multimode = numplayers;
    ud.last_level = -1;
    PlayerOptions();
}

void game_session(int32_t skill, uint32_t flags)
{
    ud.m_player_skill = ud.player_skill = skill;
    sessionFlags = flags;
}

void game_new(int32_t episode, int32_t skill)
{
    numplayers = 1;
    ud.multimode = 1;
    connecthead = 0;
    connectpoint2[0] = -1;
    ud.m_volume_number = episode;
    ud.m_level_number = 0;
    ud.m_player_skill = skill;
    ud.m_respawn_monsters = skill == 4; // the menu's rule: the hardest skill respawns monsters
    ud.m_coop = 0;
    ud.m_monsters_off = 0;
    ud.m_respawn_items = ud.m_respawn_inventory = 0;
    ud.m_marker = 0;
    ud.m_ffire = 0;
    PlayerOptions();
    newPending = 1;
}

/* A local match: the players as the game's fake multiplayer inserts them
 * (app_main with CommandFakeMulti: ud.multimode players in one process,
 * monsters off and skill 0 unless warped), then the match settings. */
void game_new_match(const game_match_t *match)
{
    int i, n = match->players;

    if (n < 1 || n > GAME_PLAYERS_MAX)
        sys_error("duke: match players out of range");
    numplayers = 1;
    ud.multimode = n;
    connecthead = 0;
    for (i = 0; i < n; i++)
        connectpoint2[i] = i + 1 < n ? i + 1 : -1;
    playerswhenstarted = (unsigned char)n;
    ud.m_volume_number = match->episode;
    ud.m_level_number = match->level;
    ud.m_coop = match->mode == GAME_MODE_COOP;
    ud.m_monsters_off = match->mode != GAME_MODE_COOP && match->monsters == 0;
    ud.m_player_skill = match->mode == GAME_MODE_SP ? match->skill : ud.m_monsters_off ? 0 : match->skill;
    ud.m_respawn_monsters = match->monsters == 2;
    ud.m_respawn_items = match->items != 0;
    ud.m_respawn_inventory = match->items != 0;
    ud.m_marker = match->items == 2 || match->weapons == 3;
    ud.m_ffire = match->friendly_fire != 0;
    PlayerOptions();
    newPending = 1;
}

/* The level slot (episode x 11 + level) whose file is the map's. */
static int LevelSlot(const char *name)
{
    char file[24];
    int i;

    snprintf(file, sizeof(file), "%s.map", name);
    for (i = 0; i < 44; i++)
        if (!strcasecmp(level_file_names[i], file))
            return i;
    return -1;
}

void game_map_start(const game_map_t *map)
{
    unsigned char g;
    int slot = LevelSlot(map->name);

    if (build_spritepool != MAXSPRITES)
        sys_error("duke: sprite pool %ld, the game's is %d", (long)build_spritepool, MAXSPRITES);
    if (slot < 0)
        sys_error("duke: map %s is in no level slot", map->name);
    mapNow = map;
    duke_mem_map();
    ud.m_volume_number = slot / 11;
    ud.m_level_number = slot % 11;
    if (newPending)
    {
        g = MODE_GAME;
    }
    else
    {
        g = ps[myconnectindex].gm & (MODE_EOL | MODE_RESTART) ? ps[myconnectindex].gm : MODE_GAME;
        ud.volume_number = ud.m_volume_number;
        ud.level_number = ud.m_level_number;
    }
    levelMode = g;
    if (eng_code_run("gstart", DUKE_GSTART_LEVEL))
        sys_error("duke: map %s did not start", map->name);
    newPending = 0;
    if (sessionFlags & GAME_SESSION_GOD)
        ud.god = 1;
    mapNow = NULL;
    duke_ticks = 0;
    // the oracle counts the generator's draws from the end of a map's first
    // start: a restart of the map keeps counting (DOF 6 global 0; measured
    // on the `long` set, whose two restarts keep all 10,001 records)
    if (!(g & MODE_RESTART))
        duke_draws_base = duke_krand_draws;
    totalclock = 0;
}

/* The transient unit gstart (dukeunit.h): game_init's rows and CON image;
 * a map start: newgame for a new game, then enterlevel. */
UNIT_CODE(gstart) uint32_t b64_unit_gstart(uint32_t op)
{
    if (op == DUKE_GSTART_BOOT)
    {
        duke_mem_boot();
        duke_con_load();
        return 0;
    }
    if (newPending)
        newgame(ud.m_volume_number, ud.m_level_number, ud.m_player_skill);
    return (uint32_t)enterlevel(levelMode);
}

/* One 30 Hz tick (game_declare, duke-sim.md 1): each player's packet into
 * the queue slot the tick reads, totalclock 4 x the ticks done before and
 * after it (duke-oracle-fixtures.md 1). */
void game_tick(const game_input_t *in, int32_t count)
{
    int i;

    for (i = 0; i < MAXPLAYERS; i++)
    {
        input *loc = &inputfifo[movefifoplc & (MOVEFIFOSIZ - 1)][i];

        if (i < count && i < ud.multimode)
            duke_packet_from_input(&in[i], i, loc);
        else
            memset(loc, 0, sizeof(*loc));
    }
    totalclock = 4 * (int32_t)duke_ticks;
    domovethings();
    duke_ticks++;
    totalclock = 4 * (int32_t)duke_ticks;
    ototalclock = totalclock;
}

void game_stop_info(game_stop_t *out)
{
    int gm = ps[myconnectindex].gm;

    memset(out, 0, sizeof(*out));
    if (gm & MODE_EOL)
    {
        out->reason = ud.eog ? GAME_STOP_EPISODE_END : ud.from_bonus ? GAME_STOP_EXIT_SECRET : GAME_STOP_EXIT_NORMAL;
        out->next_episode = ud.volume_number;
        out->next_level = ud.level_number;
        snprintf(out->next_map, sizeof(out->next_map), "%s", level_file_names[ud.volume_number * 11 + ud.level_number]);
        {
            char *dot = strrchr(out->next_map, '.');

            if (dot)
                *dot = 0;
            Bstrlwr(out->next_map);
        }
    }
    else if (gm & MODE_RESTART)
        out->reason = GAME_STOP_RESTART;
}
