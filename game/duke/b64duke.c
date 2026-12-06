/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* The older forms of engine calls and the support library's helpers the
 * game is written against, on the engine's own (b64/build.h). See
 * b64duke.h. */
#include "b64duke.h"
#undef hitscan
#undef neartag
#undef rotatepoint
#undef dragpoint
#undef setsprite
#undef clipinsidebox
#undef krand

uint32_t duke_krand_draws;

int32_t duke_krand(void)
{
    duke_krand_draws++;
    return krand();
}

int32_t duke_hitscan(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int32_t vx, int32_t vy, int32_t vz,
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

void duke_neartag(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int16_t ange,
    int16_t *neartagsector, int16_t *neartagwall, int16_t *neartagsprite, int32_t *neartaghitdist,
    int32_t neartagrange, uint8_t tagsearch)
{
    neartag(xs, ys, zs, sectnum, ange, neartagsector, neartagwall, neartagsprite, neartaghitdist,
        neartagrange, tagsearch, NULL);
}

void duke_rotatepoint(int32_t xpivot, int32_t ypivot, int32_t x, int32_t y, int16_t daang, int32_t *x2, int32_t *y2)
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

/* The original's three-argument dragpoint is the engine's with no flags
 * (duke-sim.md 3.2). */
void duke_dragpoint(int16_t wallnum, int32_t x, int32_t y)
{
    dragpoint(wallnum, x, y, 0);
}

int32_t duke_setsprite(int16_t spritenum, int32_t x, int32_t y, int32_t z)
{
    vec3_t pos;

    pos.x = x;
    pos.y = y;
    pos.z = z;
    return setsprite(spritenum, &pos);
}

int32_t duke_clipinsidebox(int32_t x, int32_t y, int16_t wallnum, int32_t walldist)
{
    vec2_t xy;

    xy.x = x;
    xy.y = y;
    return clipinsidebox(xy, wallnum, walldist);
}

