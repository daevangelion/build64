/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/tile.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "tile.h"

const char *surfType;
int nSurfTypes;

/* The reference loads SURFACE.DAT into surfType[kMaxTiles]; here it is the
 * resident resource, read through tileSurf. Every ginit op runs this, also
 * after a map bound its tile set (game_set_mode, the thin map start), so
 * the table is not checked against the bound set's tile count. */
UNIT_CODE(ginit) void tileInit(void)
{
    uint32_t nSize;
    surfType = eng_res(ENG_RES_SURFACE, 0, &nSize);
    if (!surfType || !nSize)
        ThrowError("Surface table not found");
    nSurfTypes = (int)nSize;
}

void tilePreloadTile(int nTile)
{
    tilePrecacheTile(nTile, 1);
}

/* The reference marks the tile and its animation frames for its cache;
 * here each one is a hint to the engine's tile cache. */
UNIT_CODE(gstart) void tilePrecacheTile(int nTile, int nType)
{
    int n = 1;
    UNREFERENCED_PARAMETER(nType);
    if (nTile < 0 || nTile >= kMaxTiles)
        return;
    switch (picanm[nTile].extra & 7)
    {
    case 0:
        n = 1;
        break;
    case 1:
        n = 5;
        break;
    case 2:
        n = 8;
        break;
    case 3:
        n = 2;
        break;
    case 6:
    case 7:
        break;
    }
    while(n--)
    {
        if (nTile >= kMaxTiles)
            break;
        if (picanm[nTile].sf&PICANM_ANIMTYPE_MASK)
        {
            for (int frame = picanm[nTile].num; frame >= 0; frame--)
            {
                int tile;
                if ((picanm[nTile].sf&PICANM_ANIMTYPE_MASK) == PICANM_ANIMTYPE_BACK)
                    tile = nTile-frame;
                else
                    tile = nTile+frame;
                eng_tile_hint(tile);
            }
        }
        else
        {
            eng_tile_hint(nTile);
        }
        nTile += 1+picanm[nTile].num;
    }
}

char tileGetSurfType(int hit, int nType)
{
    int n = hit & 0x3fff;
    if (nType == 0) // no type supplied, get type from hit index
        nType = hit & 0xc000;

    switch (nType)
    {
    case 0x4000:
        return tileSurf(sector[n].floorpicnum);
    case 0x6000:
        return tileSurf(sector[n].ceilingpicnum);
    case 0x8000:
        return tileSurf(wall[n].picnum);
    case 0xc000:
        return tileSurf(sprite[n].picnum);
    }
    return 0;
}
