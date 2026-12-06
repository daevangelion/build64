/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's host harness); see game/sw/LICENSE. */
/* sw-host --play: a scripted player (heap and weapon stress; with
 * --fight): every weapon held with full ammunition (refilled every 120
 * ticks), walking forward and turning,
 * fire held 90 of every 120 ticks, the next weapon key (1..10) pressed for
 * 2 ticks every 120 ticks; with --view the view drawn after every tick
 * (test/viewcheck.c sw_view_frame). */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "b64/game.h"

void sw_play_step(long t, game_input_t *in)
{
    PLAYERp pp = Player;
    int w;

    memset(in, 0, sizeof(*in));
    if ((t - 1) % 120 == 0)
        for (w = 0; w < MAX_WEAPONS; w++)
        {
            SET(pp->WpnFlags, BIT(w));
            if (DamageData[w].max_ammo > 0)
                pp->WpnAmmo[w] = DamageData[w].max_ammo;
        }
    in->forward = 1024;
    in->turn = 3 << 16;
    if ((t - 1) % 120 < 90)
        in->buttons |= GAME_IN_FIRE;
    if ((t - 1) % 120 < 2)
        in->weapon = (uint8_t)(1 + (t - 1) / 120 % 10);
}
