/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/game.c at befcdd0 (the level tables, EndGameSequence, the level loop); see game/sw/LICENSE. */
/* The front end's view of the game's levels and the level flow
 * (b64/game.h; docs/specs/sw-sim.md 4.1, 4.2): episodes, levels and skills
 * per edition, and the map the engine loads after a stop.
 *
 * Shadow Warrior and Wanton Destruction: the shareware episode (slots 1-4)
 * and the second (5-22), from the game's level table (Wanton Destruction's
 * titles and episode names, as the original's start-up swaps them in);
 * Twin Dragon: one episode from slot 5, its 16 maps' own names (sw-sim.md
 * 4.1) and Shadow Warrior's for the slots it does not replace. Every
 * edition: a multiplayer episode (GAME_EP_BLOODBATH_ONLY) with slots 23-28
 * and, on the Wanton Destruction cart, the four maps outside the table
 * (sw-data.md 6), entered by name.
 * The shareware (edition 3): GameVariant is the original's shareware one,
 * so every SW_SHAREWARE rule of the game applies (MAX_LEVELS 4,
 * MAX_SW_PLAYERS 4, the weapons, items and cheats it leaves out); episode
 * 1 (slots 1-4), episode 2 listed with no levels (the original's episode
 * menu shows it disabled, MNU_ShareWareCheck; its order text is not
 * ported) and the multiplayer episode with slots 1-4 (the original's
 * network level choice, SLDR_NETLEVELMAX_SW). */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "b64/game.h"
#include "swunit.h"

extern LEVEL_INFO LevelInfoWanton[MAX_LEVELS_REG + 2];
extern char EpisodeNamesWanton[2][MAX_EPISODE_NAME_LEN + 2];
extern char EpisodeSubtitles[2][MAX_EPISODE_SUBTITLE_LEN + 1];
extern char EpisodeSubtitlesWanton[2][MAX_EPISODE_SUBTITLE_LEN + 1];
extern BOOL NewGame, ExitLevel, FinishedLevel, FinishAnim;
extern short Level, PlayingLevel, Skill, LevelSecrets, TotalKillable;
extern int PlayClock;

enum { SW_ED_SW, SW_ED_TD, SW_ED_WT, SW_ED_SH };
#define SW_EP_MAX 3
#define SW_EP_LEVELS 18
/* A level: a table slot (1..28), or -1 - k for the k-th map outside it. */
typedef struct { const char *title; int32_t flags, count; int16_t level[SW_EP_LEVELS]; } sw_episode_t;

static const char *const outside[] = { "wdctf", "wddm01", "wddm02", "wddm03" };
static const char *const tdNames[][2] = {
    { "$whirl", "Home Sweet Home" }, { "$tank", "City of Dispair" }, { "$boat", "Emergency Room" },
    { "$garden", "Hide and Seek" }, { "$outpost", "Warehouse Madness" }, { "$hidtemp", "Weapons Research Center" },
    { "$plax1", "Toxic Waste Facility" }, { "$bath", "Silver Bullet" }, { "$airport", "Fishing Village" },
    { "$refiner", "Secret Garden" }, { "$newmine", "Hung Lo's Fortress" }, { "$volcano", "Hung Lo's Palace" },
    { "$shore", "Prison Camp (secret level)" }, { "tank", "Ninja Training Camp (deathmatch)" },
    { "$dmwoods", "The Morgue (deathmatch)" }, { "$dmshrin", "Island Caves (deathmatch)" },
};

static sw_episode_t episodes[SW_EP_MAX];
static int32_t episodeCount, edition;
static char names[SW_EP_MAX][MAX_EPISODE_NAME_LEN + 2];
/* LevelInfo's file names without ".map", the engine's map names. */
static char slotMap[MAX_LEVELS_REG + 1][16];

static UNIT_CODE(gstart) void Range(sw_episode_t *e, const char *title, int first, int last)
{
    int s;

    e->title = title;
    e->flags = 0;
    e->count = 0;
    for (s = first; s <= last; s++)
        e->level[e->count++] = (int16_t)s;
}

/* game_init (gstart's boot op): the edition's tables. */
UNIT_CODE(gstart) void sw_levels_init(void)
{
    int s, k;

    edition = eng_edition();
    if (edition < SW_ED_SW || edition > SW_ED_SH)
        sys_error("sw: edition %ld", (long)edition);
    GameVariant = edition == SW_ED_WT ? GRPFILE_GAME_WD : edition == SW_ED_TD ? GRPFILE_GAME_TD :
        edition == SW_ED_SH ? GRPFILE_GAME_SHARE : GRPFILE_GAME_REG;
    if (edition == SW_ED_WT)
    {
        // the original's start-up for Wanton Destruction
        memcpy(LevelInfo, LevelInfoWanton, sizeof(LevelInfo));
        memcpy(EpisodeNames, EpisodeNamesWanton, sizeof(EpisodeNames));
        memcpy(EpisodeSubtitles, EpisodeSubtitlesWanton, sizeof(EpisodeSubtitles));
    }
    for (s = 1; s <= MAX_LEVELS_REG; s++)
    {
        const char *n = LevelInfo[s].LevelName ? LevelInfo[s].LevelName : "";

        for (k = 0; n[k] && n[k] != '.' && k < 15; k++)
            slotMap[s][k] = (char)tolower((unsigned char)n[k]);
        slotMap[s][k] = 0;
    }
    for (k = 0; k < 2; k++)
        snprintf(names[k], sizeof(names[k]), "%s", EpisodeNames[k] + (EpisodeNames[k][0] == '^'));
    episodeCount = 0;
    if (edition == SW_ED_TD)
        Range(&episodes[episodeCount++], "Twin Dragon", 5, 22);
    else if (edition == SW_ED_SH)
    {
        Range(&episodes[episodeCount++], names[0], 1, MAX_LEVELS_SW);
        Range(&episodes[episodeCount++], names[1], 1, 0);
    }
    else
    {
        Range(&episodes[episodeCount++], names[0], 1, 4);
        Range(&episodes[episodeCount++], names[1], 5, 22);
    }
    if (edition == SW_ED_SH)
        Range(&episodes[episodeCount], "Multiplayer", 1, MAX_LEVELS_SW); // menus.h SLDR_NETLEVELMAX_SW
    else
        Range(&episodes[episodeCount], "Multiplayer", 23, 28);
    episodes[episodeCount].flags = GAME_EP_BLOODBATH_ONLY;
    if (edition == SW_ED_WT)
        for (k = 0; k < (int)(sizeof(outside) / sizeof(outside[0])); k++)
            episodes[episodeCount].level[episodes[episodeCount].count++] = (int16_t)(-1 - k);
    episodeCount++;
}

static const sw_episode_t *EpisodeAt(int32_t e)
{
    return e >= 0 && e < episodeCount ? &episodes[e] : NULL;
}

static int SlotAt(int32_t e, int32_t l)
{
    const sw_episode_t *ep = EpisodeAt(e);

    return ep && l >= 0 && l < ep->count ? ep->level[l] : 0;
}

int32_t game_episode_count(void) { return episodeCount; }

const char *game_episode_title(int32_t episode)
{
    const sw_episode_t *ep = EpisodeAt(episode);

    return ep ? ep->title : "";
}

int32_t game_episode_flags(int32_t episode)
{
    const sw_episode_t *ep = EpisodeAt(episode);

    return ep ? ep->flags : 0;
}

int32_t game_level_count(int32_t episode)
{
    const sw_episode_t *ep = EpisodeAt(episode);

    return ep ? ep->count : 0;
}

const char *game_level_map(int32_t episode, int32_t level)
{
    int s = SlotAt(episode, level);

    return s > 0 ? slotMap[s] : s < 0 ? outside[-1 - s] : "";
}

const char *game_episode_first_map(int32_t episode)
{
    return game_level_map(episode, 0);
}

const char *game_level_title(int32_t episode, int32_t level)
{
    int s = SlotAt(episode, level);
    unsigned k;

    if (s < 0)
        return outside[-1 - s];
    if (s == 0)
        return "";
    if (edition == SW_ED_TD)
        for (k = 0; k < sizeof(tdNames) / sizeof(tdNames[0]); k++)
            if (!strcmp(tdNames[k][0], slotMap[s]))
                return tdNames[k][1];
    return LevelInfo[s].Description;
}

int32_t game_skill_count(void) { return 4; }

const char *game_skill_name(int32_t skill)
{
    if (skill < 0 || skill > 3)
        return "";
    return SkillNames[skill] + (SkillNames[skill][0] == '^');
}

void game_new(int32_t episode, int32_t skill)
{
    int s = SlotAt(episode, 0);
    extern int GodMode;

    Level = (short)(s > 0 ? s : 0);
    Skill = (short)skill;
    NewGame = TRUE;
    // b64: a new game starts without the god cheat, so a save's base is
    // the same whatever was played before (sw-save.md 5.1); a load puts
    // back the saved switch
    GodMode = FALSE;
}

/* One "%d" as sscanf reads it: blanks, a sign, digits. NULL without digits.
 * (sscanf would link the C library's scanner with its float reader, 25.7 KB
 * on the cart.) */
static const char *ParNumber(const char *t, int *v)
{
    int neg = 0, n = 0;

    while (isspace((unsigned char)*t))
        t++;
    if (*t == '+' || *t == '-')
        neg = *t++ == '-';
    if (!isdigit((unsigned char)*t))
        return NULL;
    while (isdigit((unsigned char)*t))
        n = n * 10 + (*t++ - '0');
    *v = neg ? -n : n;
    return t;
}

/* "m : s" of the level table (the original's sscanf "%d : %d"), in 30 Hz
 * engine ticks; -1 when absent. */
static int32_t ParTicks(const char *t)
{
    int m, s;

    if (!t || !(t = ParNumber(t, &m)))
        return -1;
    while (isspace((unsigned char)*t))
        t++;
    if (*t++ != ':' || !ParNumber(t, &s))
        return -1;
    return (m * 60 + s) * 30;
}

void game_level_stats(game_level_stats_t *out)
{
    memset(out, 0, sizeof(*out));
    out->kills = Player[myconnectindex].Kills;
    out->total_kills = TotalKillable;
    out->secrets = Player[myconnectindex].SecretsFound;
    out->total_secrets = LevelSecrets;
    out->time_ticks = PlayClock / 4; // 120 Hz units to 30 Hz engine ticks
    out->par_ticks = Level > 0 ? ParTicks(LevelInfo[Level].ParTime) : -1;
}

/* After a stop: the original's level loop. An exit has set Level to the
 * next slot (the exit's own slot number, or the next one); a death in
 * single player leaves it (a restart of the map started, PlayingLevel; a
 * cheat's warp changes it without finishing). A boss's end (FinishAnim) goes on as
 * EndGameSequence does: past slot 4 (the serpent) or 20 (Zilla) the episode
 * is over, else the next slot (the sumo, 11 to 12); in the shareware every
 * boss's end is the episode's. The shareware's exit past its last slot
 * goes to slot 1, as InitLevel puts Level > MAX_LEVELS back to 1. */
void game_stop_info(game_stop_t *out)
{
    int next = Level;

    memset(out, 0, sizeof(*out));
    if (!ExitLevel)
        return;
    if (FinishAnim)
        next = SW_SHAREWARE || Level == 4 || Level == 20 ? 0 : Level + 1;
    else if (SW_SHAREWARE && next > MAX_LEVELS)
        next = 1;
    if (FinishedLevel && next <= 0)
    {
        out->reason = GAME_STOP_EPISODE_END;
#if B64_SW
        out->cutscene = (int8_t)FinishAnim; // the serpent's and Zilla's (sw-audio.md 7.1)
#endif
        return;
    }
    out->reason = !FinishedLevel && next == PlayingLevel ? GAME_STOP_RESTART : GAME_STOP_EXIT_NORMAL;
#if B64_SW
    // the sumo's end plays its cutscene before the statistics (sw-audio.md 7.1)
    if (out->reason == GAME_STOP_EXIT_NORMAL)
        out->cutscene = (int8_t)FinishAnim;
#endif
    if (next < 1 || next > MAX_LEVELS_REG || out->reason == GAME_STOP_RESTART)
    {
        // the same map again (a map outside the table only comes back so)
        out->reason = GAME_STOP_RESTART;
        return;
    }
    snprintf(out->next_map, sizeof(out->next_map), "%s", slotMap[next]);
    for (out->next_episode = 0; out->next_episode < episodeCount; out->next_episode++)
        for (out->next_level = 0; out->next_level < episodes[out->next_episode].count; out->next_level++)
            if (episodes[out->next_episode].level[out->next_level] == next)
                return;
    out->next_episode = out->next_level = -1;
}
