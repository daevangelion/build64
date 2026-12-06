/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* duke-host --fight: a fight-heavy run for the sprite pool's peak
 * (duke-sim.md 5.2). Player 0 is invulnerable (the god switch) and holds
 * every weapon with full ammunition; every 150 ticks it is put 1,024 units
 * in front of the next live enemy (awake or asleep), facing it; it presses
 * fire on 3 ticks of 4 (thrown weapons throw on the release), and every
 * 45 ticks it switches to the next weapon key (1-10), so the shots,
 * explosions, debris and gibs of every weapon take sprites. The peak live
 * count and the highest live index over the run are printed. */
#include <stdio.h>
#include <string.h>
#include "duke3d.h"

static int target = -1;
static int32_t peakLive, peakIndex;
static short level, volume, fromBonus;

static void Arm(void)
{
    struct player_struct *p = &ps[0];
    int w;

    ud.god = 1;
    for (w = 0; w < MAX_WEAPONS; w++)
    {
        p->gotweapon[w] = 1;
        p->ammo_amount[w] = max_ammo_amount[w];
    }
}

static void NextTarget(void)
{
    struct player_struct *p = &ps[0];
    int k, i;

    for (k = 1; k <= MAXSPRITES; k++)
    {
        int16_t sect;
        int32_t x, y, z;

        i = (target + k + MAXSPRITES) % MAXSPRITES;
        if ((sprite[i].statnum != 1 && sprite[i].statnum != 2) || !badguy(&sprite[i]) || sprite[i].extra <= 0)
            continue;
        x = sprite[i].x - (sintable[(sprite[i].ang + 1024 + 512) & 2047] >> 4);
        y = sprite[i].y - (sintable[(sprite[i].ang + 1024) & 2047] >> 4);
        sect = sprite[i].sectnum;
        updatesector(x, y, &sect);
        if (sect < 0)
            x = sprite[i].x, y = sprite[i].y, sect = sprite[i].sectnum;
        z = getflorzofslope(sect, x, y) - PHEIGHT;
        target = i;
        p->posx = p->oposx = p->bobposx = x;
        p->posy = p->oposy = p->bobposy = y;
        p->posz = p->oposz = z;
        p->cursectnum = sect;
        setsprite(p->i, x, y, z + PHEIGHT);
        return;
    }
}

/* The packet of tick t (1-based), after the map start. */
void duke_fight_step(long t, game_input_t *in)
{
    struct player_struct *p = &ps[0];
    unsigned bits = t % 4 ? 1u << 2 : 0;

    if (t == 1)
    {
        Arm();
        level = ud.level_number, volume = ud.volume_number, fromBonus = ud.from_bonus;
    }
    if ((t - 1) % 150 == 0 || target < 0 || (sprite[target].statnum != 1 && sprite[target].statnum != 2) ||
        sprite[target].extra <= 0)
        NextTarget();
    if (target >= 0)
        p->ang = (short)(getangle(sprite[target].x - p->posx, sprite[target].y - p->posy) & 2047);
    if (t % 45 == 1)
        bits |= (unsigned)(1 + (t / 45) % 10) << 8;
    if (t % 600 == 0)
        Arm();
    memset(in, 0, sizeof(*in));
    in->packet_bytes = 10;
    in->packet[6] = (uint8_t)bits;
    in->packet[7] = (uint8_t)(bits >> 8);
    in->packet[8] = (uint8_t)(bits >> 16);
    in->packet[9] = (uint8_t)(bits >> 24);
}

/* A level exit or restart is undone and the fight goes on on its map, as
 * the oracle undoes them (duke-oracle-fixtures.md 1). */
void duke_undo_stop(void)
{
    int i;

    for (i = 0; i < ud.multimode; i++)
        ps[i].gm = MODE_GAME;
    ud.level_number = ud.m_level_number = level;
    ud.volume_number = ud.m_volume_number = volume;
    ud.from_bonus = fromBonus;
}

void duke_fight_measure(void)
{
    int32_t i, live = 0;

    for (i = 0; i < MAXSPRITES; i++)
        if (sprite[i].statnum < MAXSTATUS)
        {
            live++;
            if (i > peakIndex)
                peakIndex = i;
        }
    if (live > peakLive)
        peakLive = live;
}

void duke_fight_report(void)
{
    printf("duke-fight: peak live sprites %ld, highest live index %ld, pool %d\n", (long)peakLive, (long)peakIndex,
        MAXSPRITES);
}
