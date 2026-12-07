/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/player.c at 55c5f95; see game/duke/LICENSE. */
#include "duke3d.h"

static void expect_exit(int reason, const char *map)
{
    game_input_t in = { 0 };
    game_stop_t stop;

    game_tick(&in, 1);
    game_stop_info(&stop);
    if (stop.reason != reason || strcmp(stop.next_map, map))
        sys_error("duke-share: exit got reason %d and map '%s', expected %d and '%s'",
            (int)stop.reason, stop.next_map, reason, map);
}

/* Start from the actual map, then advance the last tick of its exit
 * animation. The secret nuke destinations are from E1L4/E1L6's map tags. */
void duke_shareware_check(void)
{
    struct player_struct *p = &ps[myconnectindex];
    int i, level = ud.last_level - 1;

    if (!VOLUMEONE || conversion != 13 || game_episode_count() != 1 ||
        strcmp(game_episode_title(0), "L.A. MELTDOWN") || game_episode_title(1)[0] ||
        game_level_count(0) != 6 || game_level_count(1) || game_level_map(0, 6)[0] ||
        game_level_title(0, 6)[0] || strcmp(game_episode_first_map(0), "e1l1"))
        sys_error("duke-share: wrong v1.3d edition or episode/level table");
    for (i = 0; i < 6; i++)
    {
        char name[] = "e1l1";

        name[3] += i;
        if (strcmp(game_level_map(0, i), name) || !game_level_title(0, i)[0])
            sys_error("duke-share: missing map or title for '%s'", name);
    }
    switch (level)
    {
        case 0:
            p->fist_incs = 42;
            expect_exit(GAME_STOP_EXIT_NORMAL, "e1l2");
            break;
        case 1:
            p->timebeforeexit = 2;
            expect_exit(GAME_STOP_EXIT_NORMAL, "e1l3");
            break;
        case 2:
            sector[p->cursectnum].lotag = -1;
            expect_exit(GAME_STOP_EXIT_NORMAL, "e1l4");
            break;
        case 3:
            p->fist_incs = 42;
            p->buttonpalette = 14;
            ud.secretlevel = 6;
            expect_exit(GAME_STOP_EXIT_SECRET, "e1l6");
            break;
        case 4:
            /* Return from E1L6's secret nuke on the normal episode path. */
            ud.from_bonus = 6;
            p->fist_incs = 42;
            expect_exit(GAME_STOP_EPISODE_END, "");
            break;
        case 5:
            /* Leaving E1L6 after the E1L4 secret path returns to E1L5. */
            ud.from_bonus = 4;
            p->fist_incs = 42;
            expect_exit(GAME_STOP_EXIT_NORMAL, "e1l5");
            p->gm = MODE_GAME;
            ud.level_number = ud.m_level_number = level;
            /* The ending CON command sets eog and starts a countdown. */
            ud.eog = 1;
            p->timebeforeexit = 2;
            expect_exit(GAME_STOP_EPISODE_END, "");
            break;
        default:
            sys_error("duke-share: bad level index");
    }
    printf("duke-share: E1L%d v1.3d and exit PASS\n", level + 1);
}
