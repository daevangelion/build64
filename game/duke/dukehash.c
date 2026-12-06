/* SPDX-License-Identifier: GPL-2.0-only */
/* Written from docs/specs/duke-oracle-fixtures.md 4.2; with sections 5, 6 and 7 (the oracle's hashes); see game/duke/LICENSE. */
/* The oracle's three hashes (DOF 4.2), member by member in little-endian
 * bytes, so host and cart agree: the state hash (tick, 72 fields per
 * player, 16 globals, the live sprites' 120-byte blocks, every sector and
 * wall record), the world hash (the engine tables and lists) and the game
 * hash (DOF 7.1's tables). The members are the oracle's (OracleDuke,
 * 2026-12-06): signed members sign-extend, unsigned ones zero-extend. */
#include "duke3d.h"
#include "dukehash.h"

uint32_t duke_ticks;      /* ticks since map start (b64game.c) */
uint32_t duke_draws_base; /* duke_krand_draws at the end of map start */

void duke_player_fields(int p, int32_t *f)
{
    const struct player_struct *pp = &ps[p];
    int k, n = 0;
    int32_t mask = 0;

    f[n++] = pp->posx;
    f[n++] = pp->posy;
    f[n++] = pp->posz;
    f[n++] = pp->ang;
    f[n++] = pp->cursectnum;
    f[n++] = pp->horiz;
    f[n++] = pp->horizoff;
    f[n++] = pp->posxv;
    f[n++] = pp->posyv;
    f[n++] = pp->poszv;
    f[n++] = pp->jumping_counter;
    f[n++] = pp->jumping_toggle;
    f[n++] = pp->on_ground;
    f[n++] = pp->hard_landing;
    f[n++] = pp->falling_counter;
    f[n++] = pp->truefz;
    f[n++] = pp->truecz;
    f[n++] = pp->i >= 0 && pp->i < MAXSPRITES ? sprite[pp->i].extra : -1;
    f[n++] = pp->last_extra;
    f[n++] = pp->i;
    f[n++] = pp->curr_weapon;
    f[n++] = pp->last_weapon;
    f[n++] = pp->kickback_pic;
    f[n++] = pp->weapon_pos;
    for (k = 0; k < MAX_WEAPONS; k++)
        if (pp->gotweapon[k])
            mask |= 1 << k;
    f[n++] = mask;
    f[n++] = pp->holster_weapon;
    f[n++] = pp->inven_icon;
    f[n++] = pp->got_access;
    f[n++] = pp->firstaid_amount;
    f[n++] = pp->steroids_amount;
    f[n++] = pp->holoduke_amount;
    f[n++] = pp->jetpack_amount;
    f[n++] = pp->heat_amount;
    f[n++] = pp->scuba_amount;
    f[n++] = pp->boot_amount;
    f[n++] = pp->shield_amount;
    f[n++] = pp->holoduke_on;
    f[n++] = pp->jetpack_on;
    f[n++] = pp->scuba_on;
    f[n++] = pp->heat_on;
    f[n++] = pp->dead_flag;
    f[n++] = pp->frag;
    f[n++] = pp->fraggedself;
    f[n++] = pp->actors_killed;
    f[n++] = pp->secret_rooms;
    f[n++] = pp->look_ang;
    f[n++] = pp->rotscrnang;
    f[n++] = pp->newowner;
    f[n++] = pp->on_crane;
    f[n++] = pp->spritebridge;
    f[n++] = pp->airleft;
    f[n++] = pp->hurt_delay;
    f[n++] = pp->one_eighty_count;
    f[n++] = pp->wackedbyactor;
    f[n++] = pp->quick_kick;
    f[n++] = pp->return_to_center;
    f[n++] = pp->knee_incs;
    f[n++] = pp->access_incs;
    f[n++] = pp->fist_incs;
    f[n++] = pp->transporter_hold;
    for (k = 0; k < MAX_WEAPONS; k++)
        f[n++] = pp->ammo_amount[k];
}

void duke_globals(int32_t *g)
{
    g[0] = (int32_t)(duke_krand_draws - duke_draws_base);
    g[1] = randomseed;
    g[2] = global_random;
    g[3] = lockclock;
    g[4] = everyothertime;
    g[5] = earthquaketime;
    g[6] = animatecnt;
    g[7] = numcyclers;
    g[8] = spriteqloc;
    g[9] = camsprite;
    g[10] = numplayersprites;
    g[11] = ud.eog;
    g[12] = fricxv;
    g[13] = fricyv;
    g[14] = ud.camerasprite;
    g[15] = ud.multimode;
}

static void put16(uint8_t *p, int32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, int32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* OF 5's 44-byte sprite record, little endian. */
static void sprite_bytes(const spritetype *s, uint8_t *p)
{
    put32(p, s->x);
    put32(p + 4, s->y);
    put32(p + 8, s->z);
    put16(p + 12, s->cstat);
    put16(p + 14, s->picnum);
    p[16] = (uint8_t)s->shade;
    p[17] = s->pal;
    p[18] = s->clipdist;
    p[19] = s->filler;
    p[20] = s->xrepeat;
    p[21] = s->yrepeat;
    p[22] = (uint8_t)s->xoffset;
    p[23] = (uint8_t)s->yoffset;
    put16(p + 24, s->sectnum);
    put16(p + 26, s->statnum);
    put16(p + 28, s->ang);
    put16(p + 30, s->owner);
    put16(p + 32, s->xvel);
    put16(p + 34, s->yvel);
    put16(p + 36, s->zvel);
    put16(p + 38, s->lotag);
    put16(p + 40, s->hitag);
    put16(p + 42, s->extra);
}

void duke_sprite_block(int i, uint8_t *b)
{
    const struct weaponhit *h = &hittype[i];
    int k;

    put32(b, i);
    sprite_bytes(&sprite[i], b + 4);
    put16(b + 48, h->cgg);
    put16(b + 50, h->picnum);
    put16(b + 52, h->ang);
    put16(b + 54, h->extra);
    put16(b + 56, h->owner);
    put16(b + 58, h->movflag);
    put16(b + 60, h->tempang);
    put16(b + 62, h->actorstayput);
    put16(b + 64, h->timetosleep);
    put32(b + 66, h->floorz);
    put32(b + 70, h->ceilingz);
    put32(b + 74, h->lastvx);
    put32(b + 78, h->lastvy);
    put32(b + 82, h->bposx);
    put32(b + 86, h->bposy);
    put32(b + 90, h->bposz);
    for (k = 0; k < 6; k++)
        put32(b + 94 + 4 * k, h->temp_data[k]);
    put16(b + 118, 0);
}

void duke_sector_bytes(int s, uint8_t *p)
{
    const sectortype *q = &sector[s];

    put16(p, q->wallptr);
    put16(p + 2, q->wallnum);
    put32(p + 4, q->ceilingz);
    put32(p + 8, q->floorz);
    put16(p + 12, q->ceilingstat);
    put16(p + 14, q->floorstat);
    put16(p + 16, q->ceilingpicnum);
    put16(p + 18, q->ceilingheinum);
    p[20] = (uint8_t)q->ceilingshade;
    p[21] = q->ceilingpal;
    p[22] = q->ceilingxpanning;
    p[23] = q->ceilingypanning;
    put16(p + 24, q->floorpicnum);
    put16(p + 26, q->floorheinum);
    p[28] = (uint8_t)q->floorshade;
    p[29] = q->floorpal;
    p[30] = q->floorxpanning;
    p[31] = q->floorypanning;
    p[32] = q->visibility;
    p[33] = q->filler;
    put16(p + 34, q->lotag);
    put16(p + 36, q->hitag);
    put16(p + 38, q->extra);
}

void duke_wall_bytes(int w, uint8_t *p)
{
    const walltype *q = &wall[w];

    put32(p, q->x);
    put32(p + 4, q->y);
    put16(p + 8, q->point2);
    put16(p + 10, q->nextwall);
    put16(p + 12, q->nextsector);
    put16(p + 14, q->cstat);
    put16(p + 16, q->picnum);
    put16(p + 18, q->overpicnum);
    p[20] = (uint8_t)q->shade;
    p[21] = q->pal;
    p[22] = q->xrepeat;
    p[23] = q->yrepeat;
    p[24] = q->xpanning;
    p[25] = q->ypanning;
    put16(p + 26, q->lotag);
    put16(p + 28, q->hitag);
    put16(p + 30, q->extra);
}

typedef struct { uint64_t h; } fnv_t;

static void fnv_bytes(fnv_t *s, const uint8_t *p, uint32_t n)
{
    while (n--)
    {
        s->h ^= *p++;
        s->h *= 1099511628211ull;
    }
}

static void fnv16(fnv_t *s, int32_t v)
{
    uint8_t b[2];

    put16(b, v);
    fnv_bytes(s, b, 2);
}

static void fnv32(fnv_t *s, int32_t v)
{
    uint8_t b[4];

    put32(b, v);
    fnv_bytes(s, b, 4);
}

int32_t duke_live_count(void)
{
    int32_t i, n = 0;

    for (i = 0; i < MAXSPRITES; i++)
        n += sprite[i].statnum < MAXSTATUS;
    return n;
}

uint64_t duke_hash_state(int32_t tick)
{
    fnv_t s = { 14695981039346656037ull };
    int32_t f[DUKE_PLAYER_FIELDS], g[DUKE_GLOBALS];
    uint8_t b[DUKE_SPRITE_BLOCK];
    int i, k;

    fnv32(&s, tick);
    for (i = 0; i < ud.multimode; i++)
    {
        duke_player_fields(i, f);
        for (k = 0; k < DUKE_PLAYER_FIELDS; k++)
            fnv32(&s, f[k]);
    }
    duke_globals(g);
    for (k = 0; k < DUKE_GLOBALS; k++)
        fnv32(&s, g[k]);
    fnv32(&s, duke_live_count());
    for (i = 0; i < MAXSPRITES; i++)
        if (sprite[i].statnum < MAXSTATUS)
        {
            duke_sprite_block(i, b);
            fnv_bytes(&s, b, DUKE_SPRITE_BLOCK);
        }
    for (i = 0; i < numsectors; i++)
    {
        duke_sector_bytes(i, b);
        fnv_bytes(&s, b, 40);
    }
    for (i = 0; i < numwalls; i++)
    {
        duke_wall_bytes(i, b);
        fnv_bytes(&s, b, 32);
    }
    return s.h;
}

uint64_t duke_hash_world(void)
{
    fnv_t s = { 14695981039346656037ull };
    uint8_t b[44];
    int i;

    for (i = 0; i < numsectors; i++)
    {
        duke_sector_bytes(i, b);
        fnv_bytes(&s, b, 40);
    }
    for (i = 0; i < numwalls; i++)
    {
        duke_wall_bytes(i, b);
        fnv_bytes(&s, b, 32);
    }
    for (i = 0; i < MAXSPRITES; i++)
        if (sprite[i].statnum < MAXSTATUS)
        {
            fnv32(&s, i);
            sprite_bytes(&sprite[i], b);
            fnv_bytes(&s, b, 44);
        }
    for (i = 0; i < numsectors; i++)
        fnv16(&s, headspritesect[i]);
    for (i = 0; i <= MAXSTATUS; i++)
        fnv16(&s, headspritestat[i]);
    for (i = 0; i < MAXSPRITES; i++)
        if (sprite[i].statnum < MAXSTATUS)
        {
            fnv16(&s, prevspritesect[i]);
            fnv16(&s, nextspritesect[i]);
            fnv16(&s, prevspritestat[i]);
            fnv16(&s, nextspritestat[i]);
        }
    for (i = headspritestat[MAXSTATUS]; i >= 0; i = nextspritestat[i])
        fnv16(&s, i);
    /* The oracle's pool is 4,096 slots (DOF 1); slots from MAXSPRITES up are
     * never taken (DOF 2's peaks are below 2,048), so its free list ends
     * with them in index order, after the slots the port's list holds. */
    for (i = MAXSPRITES; i < DUKE_ORACLE_POOL; i++)
        fnv16(&s, i);
    return s.h;
}

/* The record and field a moving surface (animateptr) points at, as DOF 7.1
 * names them: kind 0 a sector field (byte offset 4 ceilingz, 8 floorz),
 * kind 1 a wall field (0 x, 4 y; sliding doors), the record's index and the
 * field's byte offset in it. */
static void animate_target(int i, int32_t *kind, int32_t *index, int32_t *offset)
{
    const uint8_t *p = (const uint8_t *)animateptr[i];
    const uint8_t *s = (const uint8_t *)sector, *w = (const uint8_t *)wall;
    ptrdiff_t d;

    if (p >= s && p < s + (size_t)numsectors * sizeof(sectortype))
    {
        d = p - s;
        *kind = 0;
        *index = (int32_t)(d / (ptrdiff_t)sizeof(sectortype));
        *offset = (int32_t)(d % (ptrdiff_t)sizeof(sectortype));
        return;
    }
    if (p < w || p >= w + (size_t)numwalls * sizeof(walltype))
        sys_error("duke: moving surface %d points at neither a sector nor a wall", i);
    d = p - w;
    *kind = 1;
    *index = (int32_t)(d / (ptrdiff_t)sizeof(walltype));
    *offset = (int32_t)(d % (ptrdiff_t)sizeof(walltype));
}

uint64_t duke_hash_game(void)
{
    fnv_t s = { 14695981039346656037ull };
    int i, j, n;

    fnv32(&s, animatecnt);
    for (i = 0; i < animatecnt; i++)
    {
        int32_t kind, index, offset;

        animate_target(i, &kind, &index, &offset);
        fnv16(&s, animatesect[i]);
        fnv16(&s, kind);
        fnv32(&s, index);
        fnv32(&s, offset);
        fnv32(&s, animategoal[i]);
        fnv32(&s, animatevel[i]);
    }
    fnv32(&s, numcyclers);
    for (i = 0; i < numcyclers; i++)
        for (j = 0; j < 6; j++)
            fnv16(&s, cyclers[i][j]);
    fnv32(&s, numanimwalls);
    for (i = 0; i < numanimwalls; i++)
    {
        fnv16(&s, animwall[i].wallnum);
        fnv32(&s, animwall[i].tag);
    }
    fnv32(&s, spriteqamount);
    fnv32(&s, spriteqloc);
    n = spriteqamount < 1024 ? spriteqamount : 1024;
    for (i = 0; i < n; i++)
        fnv16(&s, spriteq[i]);
    fnv32(&s, ud.multimode);
    for (i = 0; i < ud.multimode; i++)
        for (j = 0; j < ud.multimode; j++)
            fnv16(&s, frags[i][j]);
    for (i = 0; i < 2048; i++)
    {
        fnv32(&s, msx[i]);
        fnv32(&s, msy[i]);
    }
    return s.h;
}

/* b64/game.h: the three hashes of the state after the last tick, folded
 * into one. */
uint64_t game_state_hash(void)
{
    fnv_t s = { 14695981039346656037ull };
    uint64_t h[3];
    int k;

    h[0] = duke_hash_state((int32_t)duke_ticks);
    h[1] = duke_hash_world();
    h[2] = duke_hash_game();
    for (k = 0; k < 3; k++)
    {
        fnv32(&s, (int32_t)h[k]);
        fnv32(&s, (int32_t)(h[k] >> 32));
    }
    return s.h;
}
