/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/player.c at 55c5f95 (getinput); see game/duke/LICENSE. */
/* The game's declaration and its per-tick packet from the engine's input
 * (docs/specs/duke-sim.md 1.1, 2.1, 2.2): a recorded packet is used as it
 * is; pad input becomes the packet the original's getinput would have
 * built from the same controls, with the player's angle for the world-axis
 * momentum and the conveyor push the last tick left (fricxv, fricyv). */
#include "duke3d.h"
#include "dukeinput.h"

#define DUKE_PACKET_BYTES 10
#define DUKE_KEYMOVE 80  /* the original's running key speed */
#define DUKE_MAXVEL 90   /* (NORMALKEYMOVE*2)+10 */
#define DUKE_MAXANGVEL 127

void game_declare(game_decl_t *out)
{
    out->tick_hz = 30;
    out->pad_layout = GAME_PAD_DUKE;
    out->packet_bytes = DUKE_PACKET_BYTES;
    out->tile_numbers = 0; /* the cook's tile table: 5,125 entries (duke-sim.md 3.3) */
    out->crosshair = 0; /* the original's option is off by default (duke-view.md 11.5) */
    out->save_unit = "gsave"; /* dukesave.c's stream: with save, front unloaded (architecture 6) */
    out->play_units = "view"; /* the closure of every map start (dukeunit.h, game_map_start) */
}

static int Clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void duke_packet_from_input(const game_input_t *in, int snum, input *loc)
{
    static const struct { uint32_t button; int bit; } map[] = {
        { GAME_IN_JUMP, 0 }, { GAME_IN_CROUCH, 1 }, { GAME_IN_FIRE, 2 }, { GAME_IN_AIMUP, 3 },
        { GAME_IN_AIMDOWN, 4 }, { GAME_IN_RUN, 5 }, { GAME_IN_LOOKLEFT, 6 }, { GAME_IN_LOOKRIGHT, 7 },
        { GAME_IN_LOOKUP, 13 }, { GAME_IN_LOOKDOWN, 14 }, { GAME_IN_LOOKCENTER, 18 }, { GAME_IN_HOLSTER, 19 },
        { GAME_IN_PREVITEM, 20 }, { GAME_IN_QUICKKICK, 22 }, { GAME_IN_NEXTITEM, 27 },
        { GAME_IN_SPIN180, 28 }, { GAME_IN_USE, 29 }, { GAME_IN_USEITEM, 30 },
    };
    /* game_input_t.item -> the inventory hot-key bit (duke-sim.md 2.2) */
    static const int itemBit[6] = { -1, 16, 12, 24, 25, 15 };
    const struct player_struct *p = &ps[snum];
    const uint8_t *b = in->packet;
    int v, s, a, weapon = 0;
    unsigned i;

    if (in->packet_bytes)
    {
        if (in->packet_bytes != DUKE_PACKET_BYTES)
            sys_error("duke: input packet of %u bytes, the game's is %d", (unsigned)in->packet_bytes,
                DUKE_PACKET_BYTES);
        loc->fvel = (short)(uint16_t)(b[0] | b[1] << 8);
        loc->svel = (short)(uint16_t)(b[2] | b[3] << 8);
        loc->avel = (signed char)b[4];
        loc->horz = (signed char)b[5];
        loc->bits = (unsigned)b[6] | (unsigned)b[7] << 8 | (unsigned)b[8] << 16 | (unsigned)b[9] << 24;
        return;
    }
    memset(loc, 0, sizeof(*loc));
    v = Clamp(in->forward * DUKE_KEYMOVE / 2048, -DUKE_MAXVEL, DUKE_MAXVEL);
    s = Clamp(in->strafe * DUKE_KEYMOVE / 2048, -DUKE_MAXVEL, DUKE_MAXVEL);
    a = p->ang;
    loc->fvel = (short)(mulscale9(v, sintable[(a + 512) & 2047]) + mulscale9(s, sintable[a & 2047]) + fricxv);
    loc->svel = (short)(mulscale9(v, sintable[a & 2047]) + mulscale9(s, sintable[(a + 1536) & 2047]) + fricyv);
    loc->avel = (signed char)Clamp(in->turn / 65536, -DUKE_MAXANGVEL, DUKE_MAXANGVEL);
    loc->horz = 0;
    for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (in->buttons & map[i].button)
            loc->bits |= 1u << map[i].bit;
    if (in->weapon)
        weapon = in->weapon;
    else if (in->buttons & GAME_IN_NEXTWEAPON)
        weapon = 12;
    else if (in->buttons & GAME_IN_PREVWEAPON)
        weapon = 11;
    loc->bits |= (unsigned)(weapon & 15) << 8;
    if (in->item > 0 && in->item < 6)
        loc->bits |= 1u << itemBit[in->item];
}
