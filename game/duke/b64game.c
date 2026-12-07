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

enum { DUKE_SHARE_LEVELS = 6 };

static const game_map_t *mapNow;
/* game_new or game_new_match ran: the next map start is a new game's
 * (newgame, then enterlevel(MODE_GAME)). */
static int newPending;
/* The mode enterlevel starts the map in (the unit's argument's partner). */
static unsigned char levelMode;
/* The settings a session (game_session) asks for. */
static uint32_t sessionFlags;

extern int lastvisinc;

/* A new game's state: the state the original starts from in a new process
 * (the oracle's runs; the base a save is made against, duke-save.md 5.1,
 * whatever was played before). */
static void FreshGame(void)
{
    duke_mem_fresh();
    lastvisinc = 0;
    cameradist = cameraclock = 0;
    ud.god = 0; // a session's god switch comes after the map start (game_session)
    ps[myconnectindex].palette = DUKE_PAL_BASE;
}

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
    /* Section 42: absent means Atomic; the shareware edition word is 1. */
    gametype = eng_edition();
    if (gametype != GAMEGRP_GAME_DUKE && gametype != GAMEGRP_GAME_DUKESW)
        sys_error("duke: unknown pack edition %d", gametype);
    eng_code_run("gstart", DUKE_GSTART_BOOT); // the rows, the CON image

    // checkcommandline's defaults
    ud.fta_on = 1;
    // the configuration's view settings (duke-view.md 11, 5.5, 8 step 5;
    // the oracle's screen size 8): status bar, screen tilting and shadows
    // on; the simulation never reads them
    ud.screen_size = 8;
    ud.screen_tilting = 1;
    ud.shadows = 1;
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
    // skill: the front end's index of game_skill_name (0..3); the game's own
    // skill is one more (1..4, duke-save.md 5.5)
    skill++;
    FreshGame();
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
    FreshGame();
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
    for (i = 0; i < (VOLUMEONE ? DUKE_SHARE_LEVELS : 44); i++)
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
    {
        // the closure: the view's unit while the map is loaded (dukeunit.h)
        static const char *const closure[] = {
#define X(u) #u,
            DUKE_CLOSURE_UNITS(X)
#undef X
        };

        eng_code_units(closure, sizeof(closure) / sizeof(closure[0]));
    }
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
    duke_snd_tick(); // the sound layer's per-tick upkeep (sounds.c; reads the state, writes none)
}

void game_stop_info(game_stop_t *out)
{
    int gm = ps[myconnectindex].gm;

    memset(out, 0, sizeof(*out));
    if (gm & MODE_EOL)
    {
        /* The 1.3d CON also names unavailable maps. The final boss,
         * missing next slot, or a sector exit wrapping from the last
         * slot ends the episode; valid secret routes still advance. */
        if (VOLUMEONE && (ud.eog || (unsigned)ud.level_number >= DUKE_SHARE_LEVELS ||
            (ud.last_level == DUKE_SHARE_LEVELS && ud.level_number == 0 && !ud.from_bonus)))
        {
            out->reason = GAME_STOP_EPISODE_END;
            return;
        }
        out->reason = ud.eog ? GAME_STOP_EPISODE_END : ud.from_bonus ? GAME_STOP_EXIT_SECRET : GAME_STOP_EXIT_NORMAL;
        // an episode's end plays its cutscene (duke-audio.md 7: the anim numbers of N9)
        if (ud.eog)
            out->cutscene = ud.volume_number == 1 ? 1 : ud.volume_number == 2 ? 2 : ud.volume_number == 3 ? 8 : 0;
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

/* ---- the front end's services (b64/game.h; docs/specs/duke-ui.md 4.2,
 * 4.3, 1.6) ----
 * Episodes and skills are the CON's (4.2). The levels of an episode are its
 * slots with a map in the data the single player plays in order: E1L1..E1L7
 * (E1L8 is the user map slot, E1L9..E1L11 have no maps, 4.3), E2..E4 all
 * eleven. A level's map is its CON file name without ".map", lower case,
 * as the pack names it. */
static const int8_t kLevels[4] = { 7, 11, 11, 11 };
static char levelMap[44][13];

static int Slot(int32_t episode, int32_t level)
{
    return level >= 0 && level < game_level_count(episode) ? (int)episode * 11 + (int)level : -1;
}

int32_t game_episode_count(void) { return VOLUMEONE ? 1 : 4; }

const char *game_episode_title(int32_t episode)
{
    return episode >= 0 && episode < game_episode_count() ? volume_names[episode] : "";
}

int32_t game_episode_flags(int32_t episode)
{
    (void)episode;
    return 0;
}

int32_t game_level_count(int32_t episode)
{
    if (episode < 0 || episode >= game_episode_count())
        return 0;
    return VOLUMEONE ? DUKE_SHARE_LEVELS : kLevels[episode];
}

const char *game_level_map(int32_t episode, int32_t level)
{
    int s = Slot(episode, level);
    char *dot;

    if (s < 0)
        return "";
    if (!levelMap[s][0])
    {
        snprintf(levelMap[s], sizeof(levelMap[s]), "%s", level_file_names[s]);
        if ((dot = strrchr(levelMap[s], '.')) != NULL)
            *dot = 0;
        Bstrlwr(levelMap[s]);
    }
    return levelMap[s];
}

const char *game_episode_first_map(int32_t episode)
{
    return game_level_map(episode, 0);
}

const char *game_level_title(int32_t episode, int32_t level)
{
    int s = Slot(episode, level);

    return s < 0 ? "" : level_names[s];
}

int32_t game_skill_count(void) { return 4; }

const char *game_skill_name(int32_t skill)
{
    return skill >= 0 && skill < 4 ? skill_names[skill] : "";
}

/* The level played or just ended (enterlevel's last_level, 1.6): kills and
 * the level's enemies, secrets, the play time and par in engine ticks
 * (30 Hz) of the original's seconds (its counts are 26 a second: ticks x
 * 30 / 26); no par for E1L7 and the user map slot, whose times are 0:00
 * and 99:99 (5.6's proposal). */
void game_level_stats(game_level_stats_t *out)
{
    const struct player_struct *p = &ps[myconnectindex];
    int s = ud.last_level >= 1 ? ud.volume_number * 11 + ud.last_level - 1 : -1;

    memset(out, 0, sizeof(*out));
    out->kills = p->actors_killed;
    out->total_kills = p->max_actors_killed > p->actors_killed ? p->max_actors_killed : p->actors_killed;
    out->secrets = p->secret_rooms;
    out->total_secrets = p->max_secret_rooms;
    out->time_ticks = p->player_par * 30 / 26;
    out->par_ticks = s >= 0 && s < 44 && s != 6 && s != 7 ? partime[s] * 30 / 26 : -1;
}
