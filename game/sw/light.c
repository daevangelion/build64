/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/light.c at befcdd0; see game/sw/LICENSE. */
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
#include "build.h"

#include "names2.h"
#include "game.h"
#include "light.h"
#include "swunit.h"

/* #define LIGHT_Match(sp)         (SP_TAG2((sp)))                      */
/* #define LIGHT_Type(sp)          (SP_TAG3((sp)))                      */
/* #define LIGHT_MaxTics(sp)       (SP_TAG4((sp)))                      */
/* #define LIGHT_MaxBright(sp)     (SP_TAG5((sp)))                      */
/* #define LIGHT_MaxDark(sp)       (SP_TAG6((sp)))                      */
/* #define LIGHT_ShadeInc(sp)      (SP_TAG7((sp)))                      */
/*                                                                      */
/* #define LIGHT_Dir(sp)           (!!(TEST((sp)->extra, SPRX_BOOL10))) */
/* #define LIGHT_DirChange(sp)     (FLIP((sp)->extra, SPRX_BOOL10))     */
/*                                                                      */
/* #define LIGHT_Shade(sp)         ((sp)->shade)                        */
/* #define LIGHT_FloorShade(sp)    ((sp)->xoffset)                      */
/* #define LIGHT_CeilingShade(sp)  ((sp)->yoffset)                      */
/* #define LIGHT_Tics(sp)          ((sp)->z)                            */
/*                                                                      */
/* #define LIGHT_DiffuseNum(sp) (SP_TAG3((sp)))                         */
/* #define LIGHT_DiffuseMult(sp) (SP_TAG4((sp)))                        */

void SectorLightShade(SPRITEp sp, short intensity)
    {
    short w, startwall, endwall;
    CHARp wall_shade;
    short base_shade;
    short wallcount;

    if (TEST_BOOL8(sp))
        intensity = -intensity;

    if (!TEST_BOOL2(sp))
        {
        if (!TEST_BOOL6(sp))
            sector[sp->sectnum].floorpal = sp->pal;
        sector[sp->sectnum].floorshade = LIGHT_FloorShade(sp) + intensity;     // floor change
        }

    if (!TEST_BOOL3(sp))
        {
        if (!TEST_BOOL6(sp))
            sector[sp->sectnum].ceilingpal = sp->pal;
        sector[sp->sectnum].ceilingshade = LIGHT_CeilingShade(sp) + intensity;   // ceiling change
        }

    // change wall
    if (!TEST_BOOL4(sp))
        {
        ASSERT(LightRec(sp - sprite));
        wall_shade = LightRec(sp - sprite)->WallShade;

        startwall = sector[sp->sectnum].wallptr;
        endwall = startwall + sector[sp->sectnum].wallnum - 1;

        for (w = startwall, wallcount = 0; w <= endwall; w++)
            {
            base_shade = wall_shade[wallcount];
            wall[w].shade = base_shade + intensity;
            if (!TEST_BOOL6(sp))
                wall[w].pal = sp->pal;
            wallcount++;

            if (TEST(sp->extra, SPRX_BOOL5) && wall[w].nextwall >= 0)
                {
                base_shade = wall_shade[wallcount];
                wall[wall[w].nextwall].shade = base_shade + intensity;
                if (!TEST_BOOL6(sp))
                    wall[wall[w].nextwall].pal = sp->pal;
                wallcount++;
                }
            }
        }
    }


VOID DiffuseLighting(SPRITEp sp)
    {
    short i, nexti;
    short count;
    short shade;
    SPRITEp dsp;

    // diffused lighting
    count = 0;
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_LIGHTING_DIFFUSE],i,nexti)
        {
        dsp = &sprite[i];

        // make sure matchs match
        if (LIGHT_Match(dsp) != LIGHT_Match(sp))
            continue;

        shade = sp->shade + ((LIGHT_DiffuseNum(dsp) + 1) * LIGHT_DiffuseMult(dsp));

        if (shade > LIGHT_MaxDark(sp))
            shade = LIGHT_MaxDark(sp);

        if (!TEST_BOOL6(dsp))
            dsp->pal = sp->pal;

        SectorLightShade(dsp, shade);

        count++;
        }
    }

VOID DoLightingMatch(short match, short state)
    {
    short i,nexti;
    SPRITEp sp;

    TRAVERSE_SPRITE_STAT(headspritestat[STAT_LIGHTING],i,nexti)
        {
        sp = &sprite[i];

        if (LIGHT_Match(sp) != match)
            continue;

        switch (LIGHT_Type(sp))
            {
            case LIGHT_CONSTANT:

                // initialized
                SET_BOOL9(sp);

                // toggle
                if (state == -1)
                    state = !TEST_BOOL1(sp);

                if (state == ON)
                    {
                    SET_BOOL1(sp);
                    sp->shade = -LIGHT_MaxBright(sp);
                    sp->pal = LightRec(sp-sprite)->spal; // on
                    SectorLightShade(sp, sp->shade);
                    DiffuseLighting(sp);
                    }
                else
                    {
                    RESET_BOOL1(sp);
                    sp->shade = LIGHT_MaxDark(sp);
                    sp->pal = 0; // off
                    SectorLightShade(sp, sp->shade);
                    DiffuseLighting(sp);
                    }
                break;

            case LIGHT_FLICKER:
            case LIGHT_FADE:
                // initialized
                SET_BOOL9(sp);

                // toggle
                if (state == -1)
                    state = !TEST_BOOL1(sp);

                if (state == ON)
                    {
                    // allow fade or flicker
                    SET_BOOL1(sp);
                    }
                else
                    {
                    RESET_BOOL1(sp);
                    sp->shade = LIGHT_MaxDark(sp);
                    SectorLightShade(sp, sp->shade);
                    DiffuseLighting(sp);
                    }
                break;

            case LIGHT_FADE_TO_ON_OFF:

                // initialized
                SET_BOOL9(sp);

                // toggle
                //if (state == -1)
                //    state = !TEST_BOOL1(sp);

                if (state == ON)
                    {
                    if (LIGHT_Dir(sp) == 1)
                        {
                        LIGHT_DirChange(sp);
                        }
                    }
                else
                if (state == OFF)
                    {
                    if (LIGHT_Dir(sp) == 0)
                        {
                        LIGHT_DirChange(sp);
                        }
                    }

                // allow fade or flicker
                SET_BOOL1(sp);
                break;

            case LIGHT_FLICKER_ON:

                // initialized
                SET_BOOL9(sp);

                // toggle
                if (state == -1)
                    state = !TEST_BOOL1(sp);

                if (state == ON)
                    {
                    // allow fade or flicker
                    SET_BOOL1(sp);
                    }
                else
                    {
                    // turn it off till next switch
                    short spal = sp->pal;
                    RESET_BOOL1(sp);
                    sp->pal = 0;
                    sp->shade = LIGHT_MaxDark(sp);
                    SectorLightShade(sp, sp->shade);
                    DiffuseLighting(sp);
                    sp->pal = spal;
                    }
                break;
            }
        }
    }

UNIT_CODE(gspawn) VOID InitLighting(VOID)
    {
    short i,nexti;
    SPRITEp sp;


    // processed on level startup
    // puts lights in correct state
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_LIGHTING],i,nexti)
        {
        sp = &sprite[i];

        if (!TEST_BOOL9(sp))
            {
            DoLightingMatch(LIGHT_Match(sp), !!TEST_BOOL1(sp));
            }
        }
    }

VOID DoLighting(VOID)
    {
    short i,nexti;
    SPRITEp sp;


    TRAVERSE_SPRITE_STAT(headspritestat[STAT_LIGHTING],i,nexti)
        {
        sp = &sprite[i];

        // on/off test
        if (TEST_BOOL1(sp) == OFF)
            continue;

        switch (LIGHT_Type(sp))
            {
            case LIGHT_CONSTANT:
                break;

            case LIGHT_FLICKER:

                LIGHT_Tics(sp) += synctics;
                while (LIGHT_Tics(sp) >= LIGHT_MaxTics(sp))
                    {
                    LIGHT_Tics(sp) -= LIGHT_MaxTics(sp);

                    if ((RANDOM_P2(128 << 8) >> 8) > 64)
                        {
                        sp->shade = -LIGHT_MaxBright(sp) + RANDOM_RANGE(LIGHT_MaxBright(sp) + LIGHT_MaxDark(sp));
                        SectorLightShade(sp, sp->shade);
                        DiffuseLighting(sp);
                        }
                    else
                        {
                        // turn off lighting - even colored lighting
                        short spal = sp->pal;
                        sp->pal = 0;
                        sp->shade = LIGHT_MaxDark(sp);
                        SectorLightShade(sp, sp->shade);
                        DiffuseLighting(sp);
                        sp->pal = spal;
                        }
                    }

                break;

            case LIGHT_FADE:

                LIGHT_Tics(sp) += synctics;

                while (LIGHT_Tics(sp) >= LIGHT_MaxTics(sp))
                    {
                    LIGHT_Tics(sp) -= LIGHT_MaxTics(sp);

                    if (LIGHT_Dir(sp) == 1)
                        {
                        sp->shade += LIGHT_ShadeInc(sp);
                        if (sp->shade >= LIGHT_MaxDark(sp))
                            LIGHT_DirChange(sp);
                        }
                    else
                        {
                        sp->shade -= LIGHT_ShadeInc(sp);
                        if (sp->shade <= -LIGHT_MaxBright(sp))
                            LIGHT_DirChange(sp);
                        }

                    SectorLightShade(sp, sp->shade);
                    DiffuseLighting(sp);
                    }

                break;

            case LIGHT_FADE_TO_ON_OFF:

                LIGHT_Tics(sp) += synctics;

                while (LIGHT_Tics(sp) >= LIGHT_MaxTics(sp))
                    {
                    LIGHT_Tics(sp) -= LIGHT_MaxTics(sp);

                    if (LIGHT_Dir(sp) == 1)
                        {
                        sp->shade += LIGHT_ShadeInc(sp);
                        if (sp->shade >= LIGHT_MaxDark(sp))
                            {
                            sp->pal = 0; // off
                            LIGHT_DirChange(sp);
                            // stop it until switch is hit
                            RESET_BOOL1(sp);
                            }
                        }
                    else
                        {
                        sp->shade -= LIGHT_ShadeInc(sp);
                        sp->pal = LightRec(sp-sprite)->spal; // on
                        if (sp->shade <= -LIGHT_MaxBright(sp))
                            {
                            LIGHT_DirChange(sp);
                            // stop it until switch is hit
                            RESET_BOOL1(sp);
                            }
                        }

                    SectorLightShade(sp, sp->shade);
                    DiffuseLighting(sp);
                    }

                break;

            case LIGHT_FLICKER_ON:

                LIGHT_Tics(sp) += synctics;

                while (LIGHT_Tics(sp) >= LIGHT_MaxTics(sp))
                    {
                    LIGHT_Tics(sp) -= LIGHT_MaxTics(sp);

                    if ((RANDOM_P2(128 << 8) >> 8) > 64)
                        {
                        sp->shade = -LIGHT_MaxBright(sp) + RANDOM_RANGE(LIGHT_MaxBright(sp) + LIGHT_MaxDark(sp));
                        SectorLightShade(sp, sp->shade);
                        DiffuseLighting(sp);
                        }
                    else
                        {
                        // turn off lighting - even colored lighting
                        short spal = sp->pal;
                        sp->pal = 0;
                        sp->shade = LIGHT_MaxDark(sp);
                        SectorLightShade(sp, sp->shade);
                        DiffuseLighting(sp);
                        sp->pal = spal;
                        }

                    if ((RANDOM_P2(128 << 8) >> 8) < 8)
                        {
                        // set to full brightness
                        sp->shade = -LIGHT_MaxBright(sp);
                        SectorLightShade(sp, sp->shade);
                        DiffuseLighting(sp);
                        // turn it off until a swith happens
                        RESET_BOOL1(sp);
                        }
                    }
                break;
            }
        }
    }

// b64: the light records (light.h), in a table sorted by sprite number.
static LIGHT_RECp *Lights;
static short NumLights, LightCap, LightRoom;

UNIT_CODE(gspawn) VOID LightReserve(VOID)
    {
    short i, nexti;

    // a level's records end with it: whatever a level left goes before this
    // map's lights are made (a restart after death starts the same map again)
    LightsFree();

    // an upper bound: SpriteSetup makes a light of each of these it keeps
    LightRoom = 0;
    TRAVERSE_SPRITE_STAT(headspritestat[0], i, nexti)
        {
        if (sprite[i].picnum == ST1 && (sprite[i].hitag == LIGHTING || sprite[i].hitag == LIGHTING_DIFFUSE))
            LightRoom++;
        }
    }

// the first entry whose sprite number is not below SpriteNum
static short LightFind(short SpriteNum)
    {
    short lo = 0, hi = NumLights, mid;

    while (lo < hi)
        {
        mid = (short)((lo + hi) >> 1);
        if (Lights[mid]->SpriteNum < SpriteNum)
            lo = mid + 1;
        else
            hi = mid;
        }
    return lo;
    }

LIGHT_RECp LightRec(short SpriteNum)
    {
    short n = LightFind(SpriteNum);

    return (n < NumLights && Lights[n]->SpriteNum == SpriteNum) ? Lights[n] : NULL;
    }

static VOID LightInsert(LIGHT_RECp lr)
    {
    short n = LightFind(lr->SpriteNum);

    PRODUCTION_ASSERT(n == NumLights || Lights[n]->SpriteNum != lr->SpriteNum);
    if (NumLights == LightCap)
        {
        LightCap = LightCap ? LightCap * 2 : (LightRoom ? LightRoom : 16);
        Lights = (LIGHT_RECp *)ReAllocMem(Lights, LightCap * (int)sizeof(*Lights));
        }
    memmove(&Lights[n + 1], &Lights[n], (NumLights - n) * sizeof(*Lights));
    Lights[n] = lr;
    NumLights++;
    }

static LIGHT_RECp LightAlloc(short SpriteNum, short WallCount)
    {
    LIGHT_RECp lr = (LIGHT_RECp)CallocMem((int)(sizeof(LIGHT_REC) + WallCount * sizeof(CHAR)), 1);

    lr->SpriteNum = SpriteNum;
    lr->WallCount = WallCount;
    LightInsert(lr);
    return lr;
    }

UNIT_CODE(gspawn) LIGHT_RECp SpawnLight(short SpriteNum, short WallCount)
    {
    SPRITEp sp = &sprite[SpriteNum];
    LIGHT_RECp lr = LightAlloc(SpriteNum, WallCount);

    // what SpawnUser put in the light's USER
    lr->ox = sp->x;
    lr->oy = sp->y;
    lr->sectnum = sp->sectnum;
    lr->loz = sector[sp->sectnum].floorz;
    lr->hiz = sector[sp->sectnum].ceilingz;
    lr->tgt = Player[0].SpriteP ? (short)(Player[0].SpriteP - sprite) : -1;
    return lr;
    }

BOOL KillLight(short SpriteNum)
    {
    short n = LightFind(SpriteNum);

    if (n == NumLights || Lights[n]->SpriteNum != SpriteNum)
        return FALSE;
    FreeMem(Lights[n]);
    NumLights--;
    memmove(&Lights[n], &Lights[n + 1], (NumLights - n) * sizeof(*Lights));
    if (!NumLights)
        {
        // the last one: the table goes too (the region starts over when empty)
        FreeMem(Lights);
        Lights = NULL;
        LightCap = 0;
        }
    return TRUE;
    }

UNIT_CODE(gspawn) VOID LightsFree(VOID)
    {
    // the last record's KillLight frees the table too
    while (NumLights)
        KillLight(Lights[NumLights - 1]->SpriteNum);
    }

int sw_light_user(short sprite_num, USER *u)
    {
    LIGHT_RECp lr = LightRec(sprite_num);

    if (!lr)
        return 0;
    // SpawnUser(sprite_num, 0, NULL) at map start, then SpriteSetup's light
    memset(u, 0, sizeof(*u));
    u->ID = 0;
    u->Health = 100;
    u->WpnGoal = -1;
    u->Attach = -1;
    u->track = -1;
    u->tgt_sp = lr->tgt >= 0 ? &sprite[lr->tgt] : NULL;
    u->Radius = 220;
    u->Sibling = -1;
    u->flame = -1;
    u->SpriteP = &sprite[sprite_num];
    u->SpriteNum = sprite_num;
    u->OverlapZ = Z(4);
    u->motion_blur_dist = 256;
    u->ox = lr->ox;
    u->oy = lr->oy;
    u->oz = 0;
    u->active_range = MIN_ACTIVE_RANGE;
    u->floor_dist = Z(48) - Z(28);
    u->ceiling_dist = Z(8);
    u->loz = lr->loz;
    u->hiz = lr->hiz;
    u->lo_sectp = &sector[lr->sectnum];
    u->hi_sectp = &sector[lr->sectnum];
    u->WallCount = lr->WallCount;
    u->WallShade = lr->WallShade;
    u->spal = lr->spal;
    return 1;
    }

UNIT_CODE(sobj) USERp LightUser(short SpriteNum)
    {
    USERp u = User[SpriteNum];

    if (!u)
        {
        u = (USERp)CallocMem(sizeof(USER), 1);
        PRODUCTION_ASSERT(sw_light_user(SpriteNum, u));
        User[SpriteNum] = u;
        }
    return u;
    }

USERp UserOrLight(short SpriteNum)
    {
    static USER lu;

    if (User[SpriteNum] || !sw_light_user(SpriteNum, &lu))
        return User[SpriteNum];
    return &lu;
    }

void sw_light_load(short sprite_num, const USER *u, const CHAR *shades)
    {
    LIGHT_RECp lr = LightRec(sprite_num);

    if (lr && lr->WallCount != u->WallCount)
        {
        KillLight(sprite_num);
        lr = NULL;
        }
    if (!lr)
        lr = LightAlloc(sprite_num, (short)u->WallCount);
    lr->ox = u->ox;
    lr->oy = u->oy;
    lr->hiz = u->hiz;
    lr->loz = u->loz;
    lr->sectnum = (short)(u->lo_sectp - sector);
    lr->tgt = u->tgt_sp ? (short)(u->tgt_sp - sprite) : -1;
    lr->spal = u->spal;
    memcpy(lr->WallShade, shades, lr->WallCount * sizeof(CHAR));
    }
