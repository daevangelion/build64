/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* The older forms of engine calls the game is written against, on the
 * engine's own (b64/build.h). See b64sw.h. */
#include "b64sw.h"
#undef hitscan
#undef neartag
#undef rotatepoint
#undef dragpoint
#undef setsprite

int16_t sw_tilesizx[MAXTILES], sw_tilesizy[MAXTILES];

void sw_tiles_bound(void)
{
    int32_t i;

    if (numtiles > MAXTILES)
        sys_error("sw: %ld tiles, the game's tables hold %d", (long)numtiles, MAXTILES);
    memset(sw_tilesizx, 0, sizeof(sw_tilesizx));
    memset(sw_tilesizy, 0, sizeof(sw_tilesizy));
    for (i = 0; i < numtiles; i++)
    {
        sw_tilesizx[i] = tilesiz[i].x;
        sw_tilesizy[i] = tilesiz[i].y;
    }
}

int32_t sw_hitscan(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int32_t vx, int32_t vy, int32_t vz,
    int16_t *hitsect, int16_t *hitwall, int16_t *hitsprite, int32_t *hitx, int32_t *hity, int32_t *hitz,
    uint32_t cliptype)
{
    vec3_t start;
    hitdata_t hit;
    int32_t result;

    start.x = xs;
    start.y = ys;
    start.z = zs;
    result = hitscan(&start, sectnum, vx, vy, vz, &hit, cliptype);
    *hitsect = hit.sect;
    *hitwall = hit.wall;
    *hitsprite = hit.sprite;
    *hitx = hit.x;
    *hity = hit.y;
    *hitz = hit.z;
    return result;
}

void sw_neartag(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int16_t ange,
    int16_t *neartagsector, int16_t *neartagwall, int16_t *neartagsprite, int32_t *neartaghitdist,
    int32_t neartagrange, uint8_t tagsearch)
{
    neartag(xs, ys, zs, sectnum, ange, neartagsector, neartagwall, neartagsprite, neartaghitdist,
        neartagrange, tagsearch, NULL);
}

void sw_rotatepoint(int32_t xpivot, int32_t ypivot, int32_t x, int32_t y, int16_t daang, int32_t *x2, int32_t *y2)
{
    vec2_t pivot, point, out;

    pivot.x = xpivot;
    pivot.y = ypivot;
    point.x = x;
    point.y = y;
    rotatepoint(pivot, point, daang, &out);
    *x2 = out.x;
    *y2 = out.y;
}

/* PORT.md S-question: the original's three-argument dragpoint is taken as
 * the engine's with no flags. */
void sw_dragpoint(int16_t wallnum, int32_t x, int32_t y)
{
    dragpoint(wallnum, x, y, 0);
}

int32_t sw_setsprite(int16_t spritenum, int32_t x, int32_t y, int32_t z)
{
    vec3_t pos;

    pos.x = x;
    pos.y = y;
    pos.z = z;
    return setsprite(spritenum, &pos);
}

/* Stub (PORT.md section 3): the engine has no setspritez. Taken as setsprite
 * with the sector found by updatesectorz from the sprite's sector. */
int32_t setspritez(int16_t spritenum, int32_t x, int32_t y, int32_t z)
{
    int16_t sect = sprite[spritenum].sectnum;

    sprite[spritenum].x = x;
    sprite[spritenum].y = y;
    sprite[spritenum].z = z;
    updatesectorz(x, y, z, &sect);
    if (sect < 0)
        return -1;
    if (sect != sprite[spritenum].sectnum)
        changespritesect(spritenum, sect);
    return 0;
}

/* The approximate distances of docs/specs/sw-support.md 1: 32-bit wrapping
 * arithmetic (the absolute value of -2^31 stays -2^31). */
static int32_t abs_wrap(int32_t a)
{
    return a < 0 ? (int32_t)(0u - (uint32_t)a) : a;
}

int32_t FindDistance2D(int32_t x, int32_t y)
{
    int32_t a = abs_wrap(x), b = abs_wrap(y);
    int32_t big = a > b ? a : b, small = a > b ? b : a;
    int32_t t = (int32_t)((uint32_t)small + (uint32_t)(small >> 1));

    return (int32_t)((uint32_t)big - (uint32_t)(big >> 5) - (uint32_t)(big >> 7) + (uint32_t)(t >> 2) + (uint32_t)(t >> 6));
}

int32_t FindDistance3D(int32_t x, int32_t y, int32_t z)
{
    int32_t a = abs_wrap(x), b = abs_wrap(y), c = abs_wrap(z), big, t;

    if (a >= b && a >= c)
        big = a, t = (int32_t)((uint32_t)b + (uint32_t)c);
    else if (b >= c)
        big = b, t = (int32_t)((uint32_t)a + (uint32_t)c);
    else
        big = c, t = (int32_t)((uint32_t)a + (uint32_t)b);
    return (int32_t)((uint32_t)big - (uint32_t)(big >> 4) + (uint32_t)(t >> 2) + (uint32_t)(t >> 3));
}

char *Bstrlwr(char *s)
{
    char *p;

    for (p = s; *p; p++)
        *p = (char)tolower((unsigned char)*p);
    return s;
}

char *Bstrupr(char *s)
{
    char *p;

    for (p = s; *p; p++)
        *p = (char)toupper((unsigned char)*p);
    return s;
}
