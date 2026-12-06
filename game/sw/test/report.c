/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* sw-host --report: the sizes of the game's records and tables and the
 * run-time allocations so far (PORT.md section 5), for the RAM budget. */
#include "build.h"
#include "names2.h"
#include "lists.h"
#include "panel.h"
#include "game.h"
#include "tags.h"
#include "track.h"
#include "sector.h"

extern unsigned sw_heap_live, sw_heap_peak, sw_heap_calls;

/* The 48 player fields of docs/specs/sw-oracle-fixtures.md 5. */
void sw_player_fields(int pnum, int32_t *f)
{
    PLAYERp pp = &Player[pnum];
    USERp u = pp->PlayerSprite >= 0 ? User[pp->PlayerSprite] : NULL;
    int i, keys = 0;

    memset(f, 0, 48 * sizeof(*f));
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

/* The game record part of a sprite block (sw-oracle-fixtures.md 4). */
void sw_sprite_game(int i, int32_t *f)
{
    USERp u = User[i];

    f[0] = u ? u->xchange : 0;
    f[1] = u ? u->ychange : 0;
    f[2] = u ? u->zchange : 0;
    f[3] = u ? u->Health : -1;
}

/* One packet into player pnum's input queue at the tick about to run. */
void sw_queue_packet(int pnum, int vel, int svel, int angvel, int aimvel, int32_t bits)
{
    extern int movefifoplc;
    SW_PACKET *p = &Player[pnum].inputfifo[movefifoplc & (MOVEFIFOSIZ - 1)];

    p->vel = (SHORT)vel;
    p->svel = (SHORT)svel;
    p->angvel = (CHAR)angvel;
    p->aimvel = (CHAR)aimvel;
    p->bits = bits;
}

unsigned sw_krand_draws(void)
{
    extern int krandcount;
    return (unsigned)krandcount;
}

/* sw-host --census: after the map start, the actor kinds the map holds
 * (game record ID of every live sprite that has one and is not a
 * player's, with counts), the actors waiting for a spawn trigger (their
 * map picnum), the spawn items that hatch a bunny (SpawnItemsMatch, tag 3
 * 90-92), the sector objects in use, and the game heap: for the code-fit
 * inventory (PORT.md 5). One line, `sw-census: ...`. */
void sw_census(void)
{
    static short ids[MAXSPRITES], counts[MAXSPRITES];
    int i, k, n = 0, sobjs = 0;
    extern unsigned sw_heap_live, sw_heap_peak;

    printf("sw-census:");
    for (i = 0; i < MAXSPRITES; i++)
        if (sprite[i].statnum < MAXSTATUS && User[i] && !User[i]->PlayerP)
        {
            for (k = 0; k < n && ids[k] != User[i]->ID; k++)
                ;
            if (k == n)
                ids[n++] = User[i]->ID, counts[k] = 0;
            counts[k]++;
        }
    for (k = 0; k < n; k++)
        printf(" U%d:%d", ids[k], counts[k]);
    for (i = headspritestat[STAT_SPAWN_TRIGGER]; i >= 0; i = nextspritestat[i])
        printf(" T%d", sprite[i].picnum);
    for (i = headspritestat[STAT_SPAWN_ITEMS]; i >= 0; i = nextspritestat[i])
        if (SP_TAG3(&sprite[i]) >= 90 && SP_TAG3(&sprite[i]) <= 92)
            printf(" Ibunny");
    for (i = 0; i < MAX_SECTOR_OBJECTS; i++)
        if (SectorObject[i].xmid != MAXLONG)
            sobjs++;
    printf(" so:%d heap:%u peak:%u\n", sobjs, sw_heap_live, sw_heap_peak);
}

void sw_report(void)
{
    int i, users = 0, sectusers = 0;
    unsigned user_extra = 0;

    for (i = 0; i < MAXSPRITES; i++)
        if (User[i])
        {
            users++;
            if (User[i]->rotator)
                user_extra += sizeof(*User[i]->rotator) + 8u * User[i]->rotator->num_walls;
            if (User[i]->WallShade)
                user_extra += (unsigned)User[i]->WallCount * sizeof(*User[i]->WallShade);
        }
    for (i = 0; i < numsectors; i++)
        if (SectUser[i])
            sectusers++;
    printf("sw-report: sizeof USER %u SECT_USER %u PLAYER %u SECTOR_OBJECT %u PANEL_SPRITE %u TRACK_POINT %u STATE %u\n",
        (unsigned)sizeof(USER), (unsigned)sizeof(SECT_USER), (unsigned)sizeof(PLAYER), (unsigned)sizeof(SECTOR_OBJECT),
        (unsigned)sizeof(PANEL_SPRITE), (unsigned)sizeof(TRACK_POINT), (unsigned)sizeof(STATE));
    printf("sw-report: tables Player %u SectorObject %u Track %u Anim %u User %u SectUser %u\n",
        (unsigned)sizeof(Player), (unsigned)sizeof(SectorObject), (unsigned)sizeof(Track), (unsigned)sizeof(Anim),
        (unsigned)sizeof(User), (unsigned)sizeof(SectUser));
    printf("sw-report: live USER %d (%u B + %u B rotators/shades), SECT_USER %d (%u B); heap live %u peak %u calls %u\n",
        users, (unsigned)(users * sizeof(USER)), user_extra, sectusers, (unsigned)(sectusers * sizeof(SECT_USER)),
        sw_heap_live, sw_heap_peak, sw_heap_calls);
}
