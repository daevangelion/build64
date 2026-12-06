/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* sw-host --levels: the front end's tables and the level flow of the
 * loaded edition (swlevels.c): every level of every episode names a map the
 * game data holds, and the stop after a finished level names the next level
 * of the episode; the serpent's end of slot 4 and Zilla's of slot 20 end
 * the episode, the sumo's of slot 11 goes on to 12, a death restarts.
 * The shareware: every boss's end ends the episode, an exit past slot 4
 * goes to slot 1 ($bullet), a death restarts.
 * --levels-break checks the map names with ".map" kept (the negative
 * control: every name must be missing). One line per failure, then a
 * summary. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "b64/game.h"

extern BOOL ExitLevel, FinishedLevel, FinishAnim;
extern short Level, PlayingLevel;

static int Stop(int level, int finished, int anim, game_stop_t *out)
{
    Level = (short)level;
    ExitLevel = TRUE;
    FinishedLevel = (BOOL)finished;
    FinishAnim = (BOOL)anim;
    game_stop_info(out);
    return out->reason;
}

/* The level table's slot of a map name (the engine's form, no ".map"). */
static int Slot(const char *map)
{
    size_t n = strlen(map);
    int slot;

    for (slot = 1; slot <= MAX_LEVELS_REG; slot++)
        if (LevelInfo[slot].LevelName && !strncasecmp(LevelInfo[slot].LevelName, map, n) &&
            LevelInfo[slot].LevelName[n] == '.')
            return slot;
    return 0;
}

int sw_levels_check(int (*exists)(const char *map), int broken)
{
    short level = Level, playing = PlayingLevel;
    int e, l, maps = 0, fails = 0;
    char name[32];
    game_stop_t st;

    for (e = 0; e < game_episode_count(); e++)
    {
        int sp = !(game_episode_flags(e) & GAME_EP_BLOODBATH_ONLY);

        printf("sw-levels: episode %d \"%s\"%s, %d levels\n", e, game_episode_title(e), sp ? "" : " (multiplayer)",
            game_level_count(e));
        for (l = 0; l < game_level_count(e); l++)
        {
            snprintf(name, sizeof(name), "%s%s", game_level_map(e, l), broken ? ".map" : "");
            maps++;
            if (!exists(name))
            {
                printf("sw-levels: FAIL episode %d level %d: no map %s (%s)\n", e, l, name, game_level_title(e, l));
                fails++;
            }
            if (!sp || l + 1 >= game_level_count(e))
                continue;
            /* A finished level whose exit names the next level's slot. */
            PlayingLevel = (short)Slot(game_level_map(e, l));
            if (Stop(Slot(game_level_map(e, l + 1)), 1, 0, &st) != GAME_STOP_EXIT_NORMAL ||
                strcmp(st.next_map, game_level_map(e, l + 1)) || st.next_episode != e || st.next_level != l + 1)
            {
                printf("sw-levels: FAIL episode %d level %d: exit to %s gives reason %ld map %s (%ld, %ld)\n", e, l,
                    game_level_map(e, l + 1), (long)st.reason, st.next_map, (long)st.next_episode, (long)st.next_level);
                fails++;
            }
        }
    }
    /* The bosses and a death. */
    PlayingLevel = 4;
    if (Stop(4, 1, 1, &st) != GAME_STOP_EPISODE_END)
        printf("sw-levels: FAIL the serpent's end of slot 4: reason %ld\n", (long)st.reason), fails++;
    if (SW_SHAREWARE)
    {
        PlayingLevel = 2;
        if (Stop(2, 1, 1, &st) != GAME_STOP_EPISODE_END)
            printf("sw-levels: FAIL a boss's end of slot 2 (shareware): reason %ld\n", (long)st.reason), fails++;
        PlayingLevel = 4;
        if (Stop(5, 1, 0, &st) != GAME_STOP_EXIT_NORMAL || strcasecmp(st.next_map, "$bullet") ||
            st.next_episode != 0 || st.next_level != 0)
            printf("sw-levels: FAIL the exit past slot 4 (shareware): reason %ld map %s\n", (long)st.reason,
                st.next_map), fails++;
    }
    else
    {
        PlayingLevel = 20;
        if (Stop(20, 1, 1, &st) != GAME_STOP_EPISODE_END)
            printf("sw-levels: FAIL Zilla's end of slot 20: reason %ld\n", (long)st.reason), fails++;
        PlayingLevel = 11;
        if (Stop(11, 1, 1, &st) != GAME_STOP_EXIT_NORMAL || strcasecmp(st.next_map, "$bath"))
            printf("sw-levels: FAIL the sumo's end of slot 11: reason %ld map %s\n", (long)st.reason, st.next_map),
                fails++;
    }
    PlayingLevel = 3;
    if (Stop(3, 0, 0, &st) != GAME_STOP_RESTART)
        printf("sw-levels: FAIL a death on slot 3: reason %ld\n", (long)st.reason), fails++;
    Level = level;
    PlayingLevel = playing;
    ExitLevel = FinishedLevel = FinishAnim = FALSE;
    printf("sw-levels: %d maps checked, %d failures\n", maps, fails);
    return fails;
}
