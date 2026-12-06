/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* sw-host --pad-check: the pad's path into the game's packet (swinput.c,
 * docs/specs/sw-sim.md 2.2) played from map start: stick forward moves the
 * player along its facing, C-left (strafe +2048) to its left (the facing
 * minus 512), a positive turn turns it to larger angles, next weapon
 * selects the next weapon held with ammunition, and use sets the
 * original's two operate bits. --pad-flip feeds the strafe with its sign
 * turned (the negative control: must fail). One line per check. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "b64/game.h"

void sw_packet_from_input(const game_input_t *in, PLAYERp pp, SW_PACKET *loc);

static int Run(const game_input_t *in, int ticks)
{
    int t;

    for (t = 0; t < ticks; t++)
        game_tick(in, 1);
    return 0;
}

/* The displacement's component along angle a (Build units, 2048 a turn). */
static int64_t Along(int32_t dx, int32_t dy, int a)
{
    return (int64_t)dx * sintable[NORM_ANGLE(a + 512)] + (int64_t)dy * sintable[NORM_ANGLE(a)];
}

static int Check(const char *what, int ok, int64_t value)
{
    printf("sw-pad: %s %s (%lld)\n", what, ok ? "ok" : "FAIL", (long long)value);
    return ok ? 0 : 1;
}

int sw_pad_check(int flip)
{
    PLAYERp pp = Player;
    USERp u;
    game_input_t in;
    SW_PACKET loc;
    int32_t x, y, a, fails = 0, from, want, i;

    memset(&in, 0, sizeof(in));
    x = pp->posx, y = pp->posy, a = pp->pang;
    in.forward = 2048;
    Run(&in, 8);
    fails += Check("forward along the facing", Along(pp->posx - x, pp->posy - y, a) > 0,
        Along(pp->posx - x, pp->posy - y, a));

    memset(&in, 0, sizeof(in));
    x = pp->posx, y = pp->posy, a = pp->pang;
    in.strafe = (int16_t)(flip ? -2048 : 2048);
    Run(&in, 8);
    fails += Check("strafe to the left (facing - 512)", Along(pp->posx - x, pp->posy - y, a - 512) > 0,
        Along(pp->posx - x, pp->posy - y, a - 512));

    memset(&in, 0, sizeof(in));
    a = pp->pang;
    in.turn = 28 * 65536;
    Run(&in, 4);
    fails += Check("turn to larger angles", ((pp->pang - a) & 2047) > 0 && ((pp->pang - a) & 2047) < 1024,
        (pp->pang - a) & 2047);

    /* The next weapon by the original's rule, from the weapons held. */
    memset(&in, 0, sizeof(in));
    in.buttons = GAME_IN_NEXTWEAPON;
    u = User[pp->PlayerSprite];
    from = u->WeaponNum;
    want = from == WPN_FIST ? 14 : 13;
    if (from != WPN_FIST)
        for (i = from == WPN_SWORD ? WPN_STAR : from + 1; i < MAX_WEAPONS_KEYS; i++)
            if (TEST(pp->WpnFlags, BIT(i)) && pp->WpnAmmo[i])
            {
                want = i;
                break;
            }
    sw_packet_from_input(&in, pp, &loc);
    fails += Check("next weapon request", (loc.bits & 15) == want + 1, loc.bits & 15);

    memset(&in, 0, sizeof(in));
    in.buttons = GAME_IN_USE;
    sw_packet_from_input(&in, pp, &loc);
    fails += Check("use sets operate and bit 31", (uint32_t)loc.bits == (BIT(SK_OPERATE) | (uint32_t)BIT(SK_SPACE_BAR)),
        (uint32_t)loc.bits);
    printf("sw-pad: %d of 5 checks failed\n", fails);
    return fails;
}
