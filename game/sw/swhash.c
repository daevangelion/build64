/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* game_state_hash: the oracle's state hash of docs/specs/sw-oracle-
 * fixtures.md 4 (the rule of oracle-fixtures.md 8.4), computed member by
 * member in little-endian bytes, so the host and the cart give the same
 * value and both compare with the oracle's .hashes: FNV-1a 64 over the
 * game ticks since map start, the 48 fields of every player, the
 * generator's draws since map start and its seed, the live sprite count,
 * every live sprite's block (index, the 44-byte record, its game part),
 * every sector's ceiling and floor heights and slopes, every wall's x and
 * y. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "light.h"

#define SW_PLAYER_FIELDS 48

uint32_t sw_ticks;      /* game ticks since map start (b64game.c) */
uint32_t sw_draws_base; /* the generator's draws at map start */

/* The 48 player fields of sw-oracle-fixtures.md 5. */
void sw_player_fields(int pnum, int32_t *f)
{
    PLAYERp pp = &Player[pnum];
    USERp u = pp->PlayerSprite >= 0 ? User[pp->PlayerSprite] : NULL;
    int i, keys = 0;

    memset(f, 0, SW_PLAYER_FIELDS * sizeof(*f));
    f[0] = pp->posx; f[1] = pp->posy; f[2] = pp->posz;
    f[3] = pp->pang; f[4] = pp->cursectnum;
    f[5] = pp->horiz; f[6] = pp->horizbase; f[7] = pp->horizoff;
    f[8] = pp->xvect; f[9] = pp->yvect;
    f[10] = pp->jump_speed; f[11] = pp->jump_count; f[12] = pp->z_speed;
    f[13] = pp->hiz; f[14] = pp->loz;
    f[15] = pp->lo_sectp ? (int32_t)(pp->lo_sectp - sector) : -1;
    f[16] = pp->hi_sectp ? (int32_t)(pp->hi_sectp - sector) : -1;
    f[17] = pp->lo_sp ? (int32_t)(pp->lo_sp - sprite) : -1;
    f[18] = pp->hi_sp ? (int32_t)(pp->hi_sp - sprite) : -1;
    f[19] = pp->Flags; f[20] = pp->Flags2;
    f[21] = u ? u->Health : 0;
    f[22] = pp->MaxHealth; f[23] = pp->Armor; f[24] = pp->WpnFlags;
    f[25] = u ? u->WeaponNum : 0;
    f[26] = pp->WeaponType; f[27] = pp->WpnFirstType; f[28] = pp->InventoryNum;
    for (i = 0; i < NUM_KEYS; i++)
        if (pp->HasKey[i])
            keys |= 1 << i;
    f[29] = keys; f[30] = pp->Kills; f[31] = pp->DiveTics;
    f[32] = pp->PlayerSprite; f[33] = pp->bob_z;
    for (i = 0; i < 14 && i < MAX_WEAPONS; i++)
        f[34 + i] = pp->WpnAmmo[i];
}

/* The game part of a sprite block (sw-oracle-fixtures.md 4). */
void sw_sprite_game(int i, int32_t *f)
{
    USERp u = User[i];

    if (!u && LightRec((short)i))
    {
        // a light: the USER it had (light.h) never changes these from SpawnUser's
        f[0] = f[1] = f[2] = 0;
        f[3] = 100;
        return;
    }
    f[0] = u ? u->xchange : 0;
    f[1] = u ? u->ychange : 0;
    f[2] = u ? u->zchange : 0;
    f[3] = u ? u->Health : -1;
}

unsigned sw_krand_draws(void)
{
    extern int krandcount;
    return (unsigned)krandcount;
}

typedef struct { uint64_t h; } fnv_t;

static void Byte(fnv_t *s, uint32_t b)
{
    s->h = (s->h ^ (b & 0xFFu)) * 1099511628211ull;
}

static void Put16(fnv_t *s, int32_t v)
{
    Byte(s, (uint32_t)v);
    Byte(s, (uint32_t)v >> 8);
}

static void Put32(fnv_t *s, int32_t v)
{
    Put16(s, v);
    Put16(s, (int32_t)((uint32_t)v >> 16));
}

static void PutSprite(fnv_t *s, const spritetype *sp)
{
    Put32(s, sp->x); Put32(s, sp->y); Put32(s, sp->z);
    Put16(s, sp->cstat); Put16(s, sp->picnum);
    Byte(s, (uint32_t)sp->shade); Byte(s, sp->pal); Byte(s, sp->clipdist); Byte(s, sp->filler);
    Byte(s, sp->xrepeat); Byte(s, sp->yrepeat); Byte(s, (uint32_t)sp->xoffset); Byte(s, (uint32_t)sp->yoffset);
    Put16(s, sp->sectnum); Put16(s, sp->statnum); Put16(s, sp->ang); Put16(s, sp->owner);
    Put16(s, sp->xvel); Put16(s, sp->yvel); Put16(s, sp->zvel);
    Put16(s, sp->lotag); Put16(s, sp->hitag); Put16(s, sp->extra);
}

uint64_t game_state_hash(void)
{
    fnv_t s = { 14695981039346656037ull };
    int32_t f[SW_PLAYER_FIELDS];
    int i, k, live = 0;

    Put32(&s, (int32_t)sw_ticks);
    for (i = 0; i < numplayers; i++)
    {
        sw_player_fields(i, f);
        for (k = 0; k < SW_PLAYER_FIELDS; k++)
            Put32(&s, f[k]);
    }
    for (i = 0; i < build_spritepool; i++)
        if (sprite[i].statnum < MAXSTATUS)
            live++;
    Put32(&s, (int32_t)(sw_krand_draws() - sw_draws_base));
    Put32(&s, randomseed);
    Put32(&s, live);
    for (i = 0; i < build_spritepool; i++)
        if (sprite[i].statnum < MAXSTATUS)
        {
            Put32(&s, i);
            PutSprite(&s, &sprite[i]);
            sw_sprite_game(i, f);
            for (k = 0; k < 4; k++)
                Put32(&s, f[k]);
        }
    for (i = 0; i < numsectors; i++)
    {
        Put32(&s, sector[i].ceilingz);
        Put32(&s, sector[i].floorz);
        Put16(&s, sector[i].ceilingheinum);
        Put16(&s, sector[i].floorheinum);
    }
    for (i = 0; i < numwalls; i++)
    {
        Put32(&s, wall[i].x);
        Put32(&s, wall[i].y);
    }
    return s.h;
}
