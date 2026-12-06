/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/game.c at befcdd0 (getinput); see game/sw/LICENSE. */
/* The game's declaration and its per-tick packet from the engine's input
 * (docs/specs/sw-sim.md 1.1 and 2.2): a recorded packet is used as it is;
 * pad input becomes the packet the original's getinput would have built,
 * with the player's own state (its angle for the world-axis momentum, the
 * weapons held for next and previous). */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "player.h"
#include "b64/game.h"

/* The packet's portable bytes (sw-sim.md 2.1): vel, svel (i16), angvel,
 * aimvel (i8), bits (i32), little endian. */
#define SW_PACKET_BYTES 10
#define SW_KEYMOVE 70   /* the original's running key speed */
#define SW_MAXVEL 80
#define SW_MAXANGVEL 100

void game_declare(game_decl_t *out)
{
    out->tick_hz = 40;
    out->pad_layout = GAME_PAD_SW;
    out->packet_bytes = SW_PACKET_BYTES;
    out->tile_numbers = MAXTILES; /* 6144: the run-time mirror labels 6000-6063 (sw-sim.md 5.2) */
    out->save_unit = "gsave"; /* swsave.c's stream: with save, front unloaded (architecture 6) */
    out->crosshair = 1; /* the original's option is on by default (sw-view.md 11) */
}

static int Clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* getinput's next weapon: the next one held with ammunition, past the last
 * the game's own index 13; from the fist the game's 14. */
static int NextWeapon(PLAYERp pp)
{
    USERp u = User[pp->PlayerSprite];
    int i;

    if (u->WeaponNum == WPN_FIST)
        return 14;
    for (i = u->WeaponNum == WPN_SWORD ? WPN_STAR : u->WeaponNum + 1; ; i++)
    {
        if (i >= MAX_WEAPONS_KEYS)
            return 13;
        if (TEST(pp->WpnFlags, BIT(i)) && pp->WpnAmmo[i])
            return i;
    }
}

/* getinput's previous weapon: from the sword the game's 13, from the
 * shuriken 14, else the previous one held with ammunition, wrapping to the
 * heart. */
static int PrevWeapon(PLAYERp pp)
{
    USERp u = User[pp->PlayerSprite];
    int i;

    if (u->WeaponNum == WPN_SWORD)
        return 13;
    if (u->WeaponNum == WPN_STAR)
        return 14;
    for (i = u->WeaponNum - 1; ; i--)
    {
        if (i <= -1)
            i = WPN_HEART;
        if (TEST(pp->WpnFlags, BIT(i)) && pp->WpnAmmo[i])
            return i;
    }
}

void sw_packet_from_input(const game_input_t *in, PLAYERp pp, SW_PACKET *loc)
{
    static const struct { uint32_t button; int bit; } map[] = {
        { GAME_IN_FIRE, SK_SHOOT }, { GAME_IN_JUMP, SK_JUMP }, { GAME_IN_CROUCH, SK_CRAWL },
        { GAME_IN_RUN, SK_RUN }, { GAME_IN_USE, SK_OPERATE }, { GAME_IN_USE, SK_SPACE_BAR },
        { GAME_IN_LOOKUP, SK_LOOK_UP }, { GAME_IN_LOOKDOWN, SK_LOOK_DOWN },
        { GAME_IN_LOOKCENTER, SK_CENTER_VIEW }, { GAME_IN_AIMUP, SK_SNAP_UP },
        { GAME_IN_AIMDOWN, SK_SNAP_DOWN }, { GAME_IN_SPIN180, SK_TURN_180 },
        { GAME_IN_HOLSTER, SK_HIDE_WEAPON }, { GAME_IN_PREVITEM, SK_INV_LEFT },
        { GAME_IN_NEXTITEM, SK_INV_RIGHT }, { GAME_IN_USEITEM, SK_INV_USE },
        { GAME_IN_CRAWLLOCK, SK_CRAWL_LOCK }, { GAME_IN_RUNLOCK, SK_RUN_LOCK },
    };
    const uint8_t *b = in->packet;
    int v, s, weapon = 0;
    unsigned i;

    if (in->packet_bytes)
    {
        if (in->packet_bytes != SW_PACKET_BYTES)
            sys_error("sw: input packet of %u bytes, the game's is %d", (unsigned)in->packet_bytes, SW_PACKET_BYTES);
        loc->vel = (SHORT)(uint16_t)(b[0] | b[1] << 8);
        loc->svel = (SHORT)(uint16_t)(b[2] | b[3] << 8);
        loc->angvel = (CHAR)b[4];
        loc->aimvel = (CHAR)b[5];
        loc->bits = (LONG)((uint32_t)b[6] | (uint32_t)b[7] << 8 | (uint32_t)b[8] << 16 | (uint32_t)b[9] << 24);
        return;
    }
    memset(loc, 0, sizeof(*loc));
    if (pp->PlayerSprite < 0 || !User[pp->PlayerSprite])
        return;
    v = Clamp(in->forward * SW_KEYMOVE / 2048, -SW_MAXVEL, SW_MAXVEL);
    s = Clamp(in->strafe * SW_KEYMOVE / 2048, -SW_MAXVEL, SW_MAXVEL);
    loc->vel = (SHORT)(mulscale9(v, sintable[NORM_ANGLE(pp->pang + 512)]) + mulscale9(s, sintable[NORM_ANGLE(pp->pang)]));
    loc->svel = (SHORT)(mulscale9(v, sintable[NORM_ANGLE(pp->pang)]) + mulscale9(s, sintable[NORM_ANGLE(pp->pang + 1536)]));
    loc->angvel = (CHAR)Clamp(in->turn / 65536, -SW_MAXANGVEL, SW_MAXANGVEL);
    for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (in->buttons & map[i].button)
            SET(loc->bits, BIT(map[i].bit));
    if (in->weapon)
        weapon = in->weapon;
    else if (in->buttons & GAME_IN_NEXTWEAPON)
        weapon = NextWeapon(pp) + 1;
    else if (in->buttons & GAME_IN_PREVWEAPON)
        weapon = PrevWeapon(pp) + 1;
    else if (in->buttons & GAME_IN_WEAPONMODE)
        weapon = User[pp->PlayerSprite]->WeaponNum + 1;
    SET(loc->bits, weapon & 15);
    SET(loc->bits, (in->item & 7) << SK_INV_HOTKEY_BIT0);
}
