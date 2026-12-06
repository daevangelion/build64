/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/light.h at befcdd0; see game/sw/LICENSE. */
//-------------------------------------------------------------------------
/*
Copyright (C) 1997, 2005 - 3D Realms Entertainment

This file is part of Shadow Warrior version 1.2

Shadow Warrior is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

Original Source: 1997 - Frank Maddin and Jim Norwood
Prepared for public release: 03/28/2005 - Charlie Wiederhold, 3D Realms
*/
//-------------------------------------------------------------------------


void SectorLightShade(SPRITEp sp, short intensity);
VOID DiffuseLighting(SPRITEp sp);
VOID DoLightingMatch(short match, short state);
VOID InitLighting(VOID);
VOID DoLighting(VOID);

// Descriptive Light variables mapped from other variables

#define LIGHT_Match(sp)         (SP_TAG2((sp)))
#define LIGHT_Type(sp)          (SP_TAG3((sp)))
#define LIGHT_MaxTics(sp)       (SP_TAG4((sp)))
#define LIGHT_MaxBright(sp)     (SP_TAG5((sp)))
#define LIGHT_MaxDark(sp)       (SP_TAG6((sp)))
#define LIGHT_ShadeInc(sp)      (SP_TAG7((sp)))

#define LIGHT_Dir(sp)           (!!(TEST((sp)->extra, SPRX_BOOL10)))
#define LIGHT_DirChange(sp)     (FLIP((sp)->extra, SPRX_BOOL10))

#define LIGHT_Shade(sp)         ((sp)->shade)
#define LIGHT_FloorShade(sp)    ((sp)->xoffset)
#define LIGHT_CeilingShade(sp)  ((sp)->yoffset)
#define LIGHT_Tics(sp)          ((sp)->z)

#define LIGHT_DiffuseNum(sp) (SP_TAG3((sp)))
#define LIGHT_DiffuseMult(sp) (SP_TAG4((sp)))

enum LightTypes {LIGHT_CONSTANT, LIGHT_FLICKER, LIGHT_FADE, LIGHT_FLICKER_ON, LIGHT_FADE_TO_ON_OFF};

/* b64: a light (a LIGHTING or LIGHTING_DIFFUSE marker) has no USER. After
 * map start the game reads only three members of the USER the original
 * gave it (WallShade, WallCount, spal); its record holds them and the
 * values SpawnUser put in that USER at map start, so the USER can be
 * rebuilt exactly (LightUser, sw_light_user). The records are found by
 * sprite number in a table sorted by it (LightRec). */
typedef struct
    {
    int ox, oy;                 // the sprite's x, y at map start (its z was 0, LIGHT_Tics)
    int hiz, loz;               // its sector's ceiling and floor z at map start
    short SpriteNum;
    short sectnum;              // its sector at map start (hi_sectp, lo_sectp)
    short tgt;                  // Player[0].SpriteP at map start, a sprite number (-1 none)
    short WallCount;
    char spal;
    CHAR WallShade[];           // WallCount original wall shades
    } LIGHT_REC, *LIGHT_RECp;

/* SpriteSetup: the last level's records freed (LightsFree), room for the
 * lights the map can make. */
VOID LightReserve(VOID);
/* SpriteSetup: SpriteNum's record (shades zeroed), as SpawnUser at map start. */
LIGHT_RECp SpawnLight(short SpriteNum, short WallCount);
/* SpriteNum's record, NULL when it is not a light. */
LIGHT_RECp LightRec(short SpriteNum);
/* KillSprite: frees SpriteNum's record if it has one; TRUE if it had. */
BOOL KillLight(short SpriteNum);
/* Every record and the table freed (a level's end, the next map start). */
VOID LightsFree(VOID);
/* A light given a USER where the original read its USER (a sector object
 * taking it): User[SpriteNum] becomes the USER it would hold. */
USERp LightUser(short SpriteNum);
/* User[SpriteNum] for a reader that only reads: for a light without a USER,
 * the USER it would hold (rebuilt in one static record each call). */
USERp UserOrLight(short SpriteNum);
/* The save (game/sw/swsave.c): 1 and `out` the USER the original holds for
 * the light `sprite_num` (WallShade pointing at the record's shades), 0
 * when `sprite_num` is not a light. */
int sw_light_user(short sprite_num, USER *out);
/* The load: `sprite_num`'s record from its saved USER and shades. */
void sw_light_load(short sprite_num, const USER *u, const CHAR *shades);
