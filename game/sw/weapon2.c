/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/weapon.c (part 2) at befcdd0; see game/sw/LICENSE. */
// b64: part of weapon.c (weapon_p.h); the include lines and the
// preprocessor directives of the parts before it, replayed
#include "build.h"
#include "keys.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "swentry.h"
#include "tags.h"
#include "mathutil.h"
#include "break.h"
#include "quake.h"
#include "net.h"
#include "pal.h"
#include "vis.h"
#include "ai.h"
#include "weapon.h"
#include "anim.h"
#include "sector.h"
#include "sprite.h"
#include "actor.h"
#include "track.h"
#include "player.h"
#include "weapon_p.h"
#include "light.h"
#define DAMAGE_TABLE
#undef  DAMAGE_TABLE
#define BREAK_LIGHT_RATE 18
#define BREAK_BARREL_RATE 18
#define BREAK_PEDISTAL_RATE 28
#define BREAK_BOTTLE1_RATE 18
#define BREAK_BOTTLE2_RATE 18
#define PUFF_RATE 8
#define RAIL_PUFF_R0 3969
#define RAIL_PUFF_R1 3985
#define RAIL_PUFF_R2 4001
#define RAIL_PUFF_RATE 6
#define LASER_PUFF 3201
#define LASER_PUFF_RATE 8
#define TRACER 3201
#define TRACER_RATE 6
#define EMP 2058
#define EMP_RATE 6
#define TANK_SHELL 3201
#define TANK_SHELL_RATE 6
#define VEHICLE_SMOKE_RATE 18
#define WATER_SMOKE_RATE 18
#define UZI_SPARK_REPEAT 24
#define UZI_SMOKE_REPEAT 24 // Was 32
#define UZI_SMOKE_RATE 16 // Was 9
#define SHOTGUN_SMOKE_RATE 16
#define SHOTGUN_SMOKE_REPEAT 18 // Was 32
#define SHOTGUN_SMOKE UZI_SMOKE+1
#define UZI_BULLET_RATE 100
#define UZI_BULLET 717 // actually a bubble
#define UZI_SPARK_RATE 8
#define BUBBLE 716
#define BUBBLE_RATE 100
#define SPLASH 772
#define SPLASH_RATE 10
#define CROSSBOLT 2230
#define CROSSBOLT_RATE 100
#undef STAR
#define STAR 2102
#define STAR_RATE 6
#define STAR_DOWN 2066
#define LAVA_BOULDER_RATE 6
#define LAVA_SHARD (LAVA_BOULDER+1)
#if 0
#undef GRENADE
#define GRENADE 5000
#define GRENADE_RATE 8
#else
#define GRENADE_FRAMES 1
#define GRENADE_R0 2110
#define GRENADE_R1 GRENADE_R0 + (GRENADE_FRAMES * 1)
#define GRENADE_R2 GRENADE_R0 + (GRENADE_FRAMES * 2)
#define GRENADE_R3 GRENADE_R0 + (GRENADE_FRAMES * 3)
#define GRENADE_R4 GRENADE_R0 + (GRENADE_FRAMES * 4)
#undef GRENADE
#define GRENADE GRENADE_R0
#define GRENADE_RATE 8
#endif
#undef MINE
#define MINE 2223
#define MINE_SHRAP 5011
#define MINE_RATE 16
#define METEOR_R0 2098
#define METEOR_R1 2090
#define METEOR_R2 2094
#define METEOR_R3 2090
#define METEOR_R4 2098
#define METEOR STAR
#define METEOR_RATE 8
#define METEOR_EXP 2115
#define METEOR_EXP_RATE 7
#define MIRV_METEOR METEOR_R0
#define SERP_METEOR METEOR_R0+1
#define SPEAR_RATE 8
#define ROCKET_FRAMES 1
#define ROCKET_R0 2206
#define ROCKET_R1 ROCKET_R0 + (ROCKET_FRAMES * 2)
#define ROCKET_R2 ROCKET_R0 + (ROCKET_FRAMES * 3)
#define ROCKET_R3 ROCKET_R0 + (ROCKET_FRAMES * 4)
#define ROCKET_R4 ROCKET_R0 + (ROCKET_FRAMES * 1)
#define ROCKET_RATE 8
#define BUNNYROCKET_FRAMES 5
#define BUNNYROCKET_R0 4550
#define BUNNYROCKET_R1 BUNNYROCKET_R0 + (BUNNYROCKET_FRAMES * 1)
#define BUNNYROCKET_R2 BUNNYROCKET_R0 + (BUNNYROCKET_FRAMES * 2)
#define BUNNYROCKET_R3 BUNNYROCKET_R0 + (BUNNYROCKET_FRAMES * 3)
#define BUNNYROCKET_R4 BUNNYROCKET_R0 + (BUNNYROCKET_FRAMES * 4)
#define BUNNYROCKET_RATE 8
#define RAIL_RATE 8
#define LASER_RATE 8
#define MICRO_FRAMES 1
#define MICRO_R0 2206
#define MICRO_R1 MICRO_R0 + (MICRO_FRAMES * 2)
#define MICRO_R2 MICRO_R0 + (MICRO_FRAMES * 3)
#define MICRO_R3 MICRO_R0 + (MICRO_FRAMES * 4)
#define MICRO_R4 MICRO_R0 + (MICRO_FRAMES * 1)
#define MICRO_RATE 8
#if 0
#define PUFF 1748
#define PUFF_RATE 8
#endif
#define BOLT_THINMAN_RATE 8
#define BOLT_SEEKER_RATE 8
#define BOLT_FATMAN STAR
#define BOLT_FATMAN_RATE 8
#define BOLT_SHRAPNEL STAR
#define BOLT_SHRAPNEL_RATE 8
#define COOLG_FIRE 2430
#define COOLG_FIRE_RATE 8
#define COOLG_FIRE_DONE 2410
#define COOLG_FIRE_DONE_RATE 3
#define COOLG_DRIP 1720
#define GORE_FLOOR_SPLASH_RATE 8
#define GORE_FLOOR_SPLASH 1710
#define GORE_SPLASH_RATE 8
#define GORE_SPLASH 2410
#define PLASMA 1562 //2058
#define PLASMA_FOUNTAIN 2058+1
#define PLASMA_RATE 8
#define PLASMA_FOUNTAIN_TIME (3*120);
#define PLASMA_Drip 1562 //2420
#define PLASMA_Drip_RATE 12
#define PLASMA_DONE 2061
#define PLASMA_DONE_RATE 15
#define TELEPORT_EFFECT 3240
#define TELEPORT_EFFECT_RATE 6
#define ELECTRO_SNAKE 2073
#define ELECTRO_PLAYER (ELECTRO)
#define ELECTRO_ENEMY (ELECTRO + 1)
#define ELECTRO_SHARD (ELECTRO + 2)
#define GRENADE_EXP 3121
#define MINE_EXP GRENADE_EXP+1
#define GRENADE_EXP_RATE 6
#if 0
#else
#endif
#define MINE_EXP GRENADE_EXP+1
#define EXP_RATE 7
#define BOLT_EXP EXP
#define FIREBALL_EXP EXP+1
#define BASIC_EXP EXP+2
#define SECTOR_EXP EXP+3
#define MICRO_EXP EXP+5
#define TRACER_EXP EXP+6
#define TANK_SHELL_EXP EXP+7
#define MICRO_EXP_RATE 3
#define BIG_GUN_FLAME_RATE 15
#define TRACER_EXP_RATE 4
#define EXP_RATE 7
#define FIREBALL_DISS 3196
#define FIREBALL_DISS_RATE 8
#define NAP_EXP (3072)
#define NAP_EXP_RATE 6
#define FLAME_RATE 6
#define FLAME_RATE 6
#if 1
#define FIREBALL_RATE 8
#define GORO_FIREBALL FIREBALL+1
#else
#define GORO_FIREBALL FIREBALL_R0
#define FIREBALL_RATE 6
#endif
#if 0
#else
#endif
#if 1
#define BLOOD_WORM 2106
#else
#define BLOOD_WORM FIREBALL+5
#endif
#if 1
#define PLASMA_EXP BLOOD_WORM+1
#define PLASMA_EXP_RATE 8
#else
#define PLASMA_EXP (NAP_EXP+1)
#define PLASMA_EXP_RATE 4
#endif
#define Vomit1 1719
#define Vomit2 1721
#define VomitSplash 1711
#define Vomit_RATE 16
#define GORE_Head 1670
#define GORE_Head_RATE 16
#define GORE_Leg 1689
#define GORE_Leg_RATE 16
#define GORE_Eye 1692
#define GORE_Eye_RATE 16
#define GORE_Torso 1696
#define GORE_Torso_RATE 16
#define GORE_Arm 1550
#define GORE_Arm_RATE 16
#define GORE_Lung 903
#define GORE_Lung_RATE 16
#define GORE_Liver 918
#define GORE_Liver_RATE 16
#define GORE_SkullCap 933
#define GORE_SkullCap_RATE 16
#define GORE_ChunkS 2430
#define GORE_ChunkS_RATE 16
#define GORE_Drip 1562 //2430
#define GORE_Drip_RATE 16
#define GORE_Flame 847
#define GORE_Flame_RATE 8
#define UZI_SHELL 2152
#define UZISHELL_RATE 8
#define SHOT_SHELL 2180
#define SHOTSHELL_RATE 8
#define GORE_FlameChunkA 839
#define GORE_FlameChunkA_RATE 8
#define GORE_FlameChunkB 843
#define GORE_FlameChunkB_RATE 8
#define COIN_SHRAP 2530
#define CoinShrap_RATE 12
#define MARBEL 5096
#define Marbel_RATE 12
#define GLASS_SHRAP_A 3864
#define GlassShrapA_RATE 12
#define GLASS_SHRAP_B 3872
#define GlassShrapB_RATE 12
#define GLASS_SHRAP_C 3880
#define GlassShrapC_RATE 12
#define WOOD_SHRAP_A 3924
#define WoodShrapA_RATE 12
#define WOOD_SHRAP_B 3932
#define WoodShrapB_RATE 12
#define WOOD_SHRAP_C 3941
#define WoodShrapC_RATE 12
#define STONE_SHRAP_A 3840
#define StoneShrapA_RATE 12
#define STONE_SHRAP_B 3848
#define StoneShrapB_RATE 12
#define STONE_SHRAP_C 3856
#define StoneShrapC_RATE 12
#define METAL_SHRAP_A 3888
#define MetalShrapA_RATE 12
#define METAL_SHRAP_B 3896
#define MetalShrapB_RATE 12
#define METAL_SHRAP_C 3904
#define MetalShrapC_RATE 12
#define PAPER_SHRAP_A 3924
#define PaperShrapA_RATE 12
#define PAPER_SHRAP_B 3932
#define PaperShrapB_RATE 12
#define PAPER_SHRAP_C 3941
#define PaperShrapC_RATE 12
#if 1
    #if 0
    #endif
#endif
#if 0
#define USER_PIC 0
#define USER_RATE 12
#endif
    #if 0
    #endif
    #define WALL_FLOOR_SHRAP 4097
                        #if 0
                        #endif
#if 1
#else
#endif
                    #if 1
                    #else
                    #endif
    #if 1
    #else
    #endif
        #if DEBUG
        #endif
    #if 0
    #endif
        #if 0
        #endif
            #if 0
            #endif
        #define DEATH2_HEALTH_VALUE 15
            #if 1 // Problematic code, REMOVED.
            #endif
#if 0
#endif
    #if 0
            #if 0
            #endif
            #if 0
            #endif
        #endif
#if 1
#endif
// b64: end of the replay

int
DoDamageTest(short Weapon)
    {
    SPRITEp wp = &sprite[Weapon];
    USERp wu = User[Weapon];

    USERp u;
    SPRITEp sp;
    short i, nexti;
    unsigned stat;
    int dist, tx, ty;
    int tmin;

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            sp = &sprite[i];
            u = User[i];


            DISTANCE(sp->x, sp->y, wp->x, wp->y, dist, tx, ty, tmin);
            if ((unsigned)dist > wu->Radius + u->Radius)
                continue;

            if (sp == wp)
                continue;

            if (!TEST(sp->cstat, CSTAT_SPRITE_BLOCK))
                continue;

            // !JIM! Put in a cansee so that you don't take damage through walls and such
            // For speed's sake, try limiting check only to radius weapons!
            if(wu->Radius > 200)
                {
                if(!FAFcansee(sp->x,sp->y, SPRITEp_UPPER(sp), sp->sectnum,wp->x,wp->y,wp->z,wp->sectnum))
                    continue;
                }

            if (wp->owner != i && SpriteOverlap(Weapon, i))
                {
                DoDamage(i, Weapon);
                }
            }
        }

    return (0);
    }

int
DoHitscanDamage(short Weapon, short hitsprite)
    {
    unsigned stat;

    // this routine needs some sort of sprite generated from the hitscan
    // such as a smoke or spark sprite - reason is because of DoDamage()

    // b64: a hit without a sprite read sprite[-1] (PORT.md section 4)
    if (hitsprite < 0)
        return (0);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        if (sprite[hitsprite].statnum == StatDamageList[stat])
            {
            DoDamage(hitsprite, Weapon);
            break;
            }
        }

    return (0);
    }

int
DoFlamesDamageTest(short Weapon)
    {
    SPRITEp wp = &sprite[Weapon];
    USERp wu = User[Weapon];

    USERp u;
    SPRITEp sp;
    short i, nexti;
    unsigned stat;
    int dist, tx, ty;
    int tmin;

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            sp = &sprite[i];
            u = User[i];

            switch(u->ID)
                {
                case TRASHCAN:
                case PACHINKO1:
                case PACHINKO2:
                case PACHINKO3:
                case PACHINKO4:
                case 623:
                    continue;
                }

            DISTANCE(sp->x, sp->y, wp->x, wp->y, dist, tx, ty, tmin);

//          //DSPRINTF(ds,"radius = %ld, distance = %ld",wu->Radius+u->Radius,dist);
//          MONO_PRINT(ds);

            if ((unsigned)dist > wu->Radius + u->Radius)
                continue;

            if (sp == wp)
                continue;

            if (!TEST(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN))
                continue;

            if(TEST(wp->cstat, CSTAT_SPRITE_INVISIBLE))
                continue;

            if(wu->Radius > 200) // Note: No weaps have bigger radius than 200 cept explosion stuff
                {
                if(FAFcansee(sp->x,sp->y,SPRITEp_MID(sp),sp->sectnum,wp->x,wp->y,SPRITEp_MID(wp),wp->sectnum))
                    {
                    DoDamage(i, Weapon);
                    }
                }
            else
            if (SpriteOverlap(Weapon, i))
                {
                DoDamage(i, Weapon);
                }

            }
        }

    return (0);
    }

short PrevWall(short wall_num)
    {
    short start_wall,prev_wall;

    start_wall = wall_num;

    do
        {
        prev_wall = wall_num;
        wall_num = wall[wall_num].point2;
        }
    while(wall_num != start_wall);

    return(prev_wall);
    }


short StatBreakList[] =
{
STAT_DEFAULT,
STAT_BREAKABLE,
STAT_NO_STATE,
STAT_DEAD_ACTOR,
};

VOID TraverseBreakableWalls(short start_sect, int x, int y, int z, short ang, int radius)
    {
    int WallBreakPosition(short hitwall, short *sectnum, int *x, int *y, int *z, short *ang);
    int j, k;
    short sectlist[MAXSECTORS]; // !JIM! Frank, 512 was not big enough for $dozer, was asserting out!
    short sectlistplc, sectlistend, sect, startwall, endwall, nextsector;
    int xmid,ymid;
    int dist;
    short break_count;

    short sectnum,wall_ang;
    int hitx,hity,hitz;

    sectlist[0] = start_sect;
    sectlistplc = 0; sectlistend = 1;

    // limit radius
    if (radius > 2000)
        radius = 2000;

    break_count = 0;
    while (sectlistplc < sectlistend)
        {
        sect = sectlist[sectlistplc++];

        ASSERT(sectlistplc < SIZ(sectlist));

        startwall = sector[sect].wallptr;
        endwall = startwall + sector[sect].wallnum;

        for(j = startwall; j < endwall - 1; j++)
            {
            // see if this wall should be broken
            if (wall[j].lotag == TAG_WALL_BREAK)
                {
                // find midpoint
                xmid = DIV2(wall[j].x + wall[j+1].x);
                ymid = DIV2(wall[j].y + wall[j+1].y);

                // don't need to go further if wall is too far out

                dist = Distance(xmid, ymid, x, y);
                if (dist > radius)
                    continue;

                if (WallBreakPosition(j, &sectnum, &hitx, &hity, &hitz, &wall_ang))
                    {
                    if (hitx != MAXLONG && sectnum >= 0 && FAFcansee( x, y, z, start_sect, hitx, hity, hitz, sectnum))
                        {
                        //HitBreakWall(&wall[j], x, y, z, ang, 0);
                        HitBreakWall(&wall[j], MAXLONG, MAXLONG, MAXLONG, ang, 0);

                        break_count++;
                        if (break_count > 4)
                            return;
                        }
                    }
                }

            nextsector = wall[j].nextsector;

            if (nextsector < 0)
                continue;

            // make sure its not on the list
            for(k = sectlistend - 1; k >= 0; k--)
                {
                if (sectlist[k] == nextsector)
                    break;
                }

            // if its not on the list add it to the end
            if (k < 0)
                {
                sectlist[sectlistend++] = nextsector;
                ASSERT(sectlistend < SIZ(sectlist));
                }
            }

        }
    }


int DoExpDamageTest(short Weapon)
    {
    SPRITEp wp = &sprite[Weapon];
    USERp wu = User[Weapon];

    USERp u;
    SPRITEp sp;
    short i, nexti, stat;
    int dist, tx, ty;
    int tmin;
    int max_stat;
    short break_count;

    SPRITEp found_sp = NULL;
    int found_dist = 999999;
    int DoWallMoveMatch(short match);

    // crack sprites
    if(wu->ID != MUSHROOM_CLOUD)
        WeaponExplodeSectorInRange(Weapon);

    // Just like DoDamageTest() except that it doesn't care about the owner

    max_stat = SIZ(StatDamageList);
    // don't check for mines if the weapon is a mine
    if (wp->statnum == STAT_MINE_STUCK)
        max_stat--;

    for (stat = 0; stat < max_stat; stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            sp = &sprite[i];
            u = User[i];

            DISTANCE(sp->x, sp->y, wp->x, wp->y, dist, tx, ty, tmin);

            if ((unsigned)dist > wu->Radius + u->Radius)
                continue;

            if (sp == wp)
                continue;

            if (StatDamageList[stat] == STAT_SO_SP_CHILD)
                {
                DoDamage(i, Weapon);
                }
            else
                {
                if ((unsigned)FindDistance3D(sp->x - wp->x, sp->y - wp->y, (sp->z - wp->z)>>4) > wu->Radius + u->Radius)
                    continue;

                // added hitscan block because mines no long clip against actors/players
                if (!TEST(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN))
                    continue;

                // Second parameter MUST have blocking bits set or cansee won't work
                // added second check for FAF water - hitscans were hitting ceiling
                if (!FAFcansee(wp->x, wp->y, wp->z, wp->sectnum, sp->x, sp->y, SPRITEp_UPPER(sp), sp->sectnum) &&
                    !FAFcansee(wp->x, wp->y, wp->z, wp->sectnum, sp->x, sp->y, SPRITEp_LOWER(sp), sp->sectnum))
                    continue;

                DoDamage(i, Weapon);
                }
            }
        }

    if(wu->ID == MUSHROOM_CLOUD) return(0); // Central Nuke doesn't break stuff
                                            // Only secondaries do that

    TraverseBreakableWalls(wp->sectnum, wp->x, wp->y, wp->z, wp->ang, wu->Radius);

    break_count = 0;
    max_stat = SIZ(StatBreakList);
    // Breakable stuff
    for (stat = 0; stat < max_stat; stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatBreakList[stat]], i, nexti)
            {
            sp = &sprite[i];
            u = User[i];

            DISTANCE(sp->x, sp->y, wp->x, wp->y, dist, tx, ty, tmin);
            if ((unsigned)dist > wu->Radius)
                continue;

            dist = FindDistance3D(sp->x - wp->x, sp->y - wp->y, (SPRITEp_MID(sp) - wp->z)>>4 );
            if ((unsigned)dist > wu->Radius)
                continue;

            if (!FAFcansee(sp->x, sp->y, SPRITEp_MID(sp), sp->sectnum, wp->x, wp->y, wp->z, wp->sectnum))
                continue;

            if (TEST(sp->extra, SPRX_BREAKABLE))
                {
                HitBreakSprite(i, wu->ID);
                break_count++;
                if (break_count > 6)
                    break;
                }
            }
        }

    if (wu->ID == BLOOD_WORM)
        return(0);

    // wall damaging
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_WALL_MOVE], i, nexti)
        {
        sp = &sprite[i];

        DISTANCE(sp->x, sp->y, wp->x, wp->y, dist, tx, ty, tmin);
        if ((unsigned)dist > wu->Radius/4)
            continue;

        if (TEST_BOOL1(sp))
            continue;

        if (!CanSeeWallMove(wp, SP_TAG2(sp)))
            continue;

        if (dist < found_dist)
            {
            found_dist = dist;
            found_sp = sp;
            }
        }



    if (found_sp)
        {
        if (SP_TAG2(found_sp) == 0)
            {
            // just do one
            DoWallMove(found_sp);
            }
        else
            {
            if (DoWallMoveMatch(SP_TAG2(found_sp)))
                {
                DoSpawnSpotsForDamage(SP_TAG2(found_sp));
                }
            }
        }

    return (0);
    }


int DoMineExpMine(short Weapon)
    {
    SPRITEp wp = &sprite[Weapon];
    USERp wu = User[Weapon];

    USERp u;
    SPRITEp sp;
    short i, nexti;
    int dist, tx, ty;
    int tmin;
    int zdist;

    TRAVERSE_SPRITE_STAT(headspritestat[STAT_MINE_STUCK], i, nexti)
        {
        sp = &sprite[i];
        u = User[i];

        DISTANCE(sp->x, sp->y, wp->x, wp->y, dist, tx, ty, tmin);
        if ((unsigned)dist > wu->Radius + u->Radius)
            continue;

        if (sp == wp)
            continue;

        //if (!TEST(sp->cstat, CSTAT_SPRITE_BLOCK))
        //    continue;
        if (!TEST(sp->cstat, CSTAT_SPRITE_BLOCK_HITSCAN))
            continue;

        // Explosions are spherical, not planes, so let's check that way, well cylindrical at least.
        zdist = abs(sp->z - wp->z)>>4;
        if (SpriteOverlap(Weapon, i) || (unsigned)zdist < wu->Radius + u->Radius)
            {
            DoDamage(i, Weapon);
            // only explode one mine at a time
            break;
            }
        }

    return (0);
    }

int
DoStar(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    USERp su;
    int vel;

//    if (!TEST(u->Flags, SPR_BOUNCE))
//        DoBlurExtend(Weapon, 0, 2);

    if (TEST(u->Flags, SPR_UNDERWATER))
        {
        u->motion_blur_num = 0;
        ScaleSpriteVector(Weapon, 54000);

        vel = ksqrt(SQ(u->xchange) + SQ(u->ychange));

        if (vel > 100)
            {
            if ((RANDOM_P2(1024 << 4) >> 4) < 128)
                SpawnBubble(Weapon);
            }

        sp->z += 128 * MISSILEMOVETICS;

        DoActorZrange(Weapon);
        MissileWaterAdjust(Weapon);

        if (sp->z > u->loz)
            {
            KillSprite(Weapon);
            return (TRUE);
            }
        }
    else
        {
        vel = ksqrt(SQ(u->xchange) + SQ(u->ychange));


        if (vel < 800)
            {
            u->Counter += 50;
            u->zchange += u->Counter;
            }
        }

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);
    //DoDamageTest(Weapon);

    if (u->ret && !TEST(u->Flags, SPR_UNDERWATER))
        {
        switch (TEST(u->ret, HIT_MASK))
            {
            case HIT_PLAX_WALL:
                break;

            case HIT_WALL:
                {
                short hitwall,nw,wall_ang;
                WALLp wph;

                hitwall = NORM_WALL(u->ret);
                wph = &wall[hitwall];

                #define STAR_STICK_RNUM 400
                #define STAR_BOUNCE_RNUM 600

                if (wph->lotag == TAG_WALL_BREAK)
                    {
                    HitBreakWall(&wall[hitwall], sp->x, sp->y, sp->z, sp->ang, u->ID);
                    u->ret = 0;
                    break;
                    }

                // special case with MissileSetPos - don't queue star
                // from this routine
                if (TEST(u->Flags, SPR_SET_POS_DONT_KILL))
                    break;

                // chance of sticking
                if (!TEST(u->Flags, SPR_BOUNCE) && RANDOM_P2(1024) < STAR_STICK_RNUM)
                    {
                    u->motion_blur_num = 0;
                    ChangeState(Weapon, s_StarStuck);
                    sp->xrepeat -= 16;
                    sp->yrepeat -= 16;
                    RESET(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
                    //RESET(sp->cstat, CSTAT_SPRITE_BLOCK_HITSCAN);
                    //SET(sp->cstat, CSTAT_SPRITE_BLOCK);
                    sp->clipdist = 16L >> 2;
                    u->ceiling_dist = Z(2);
                    u->floor_dist = Z(2);
                    // treat this just like a KillSprite but don't kill
                    QueueStar(Weapon);
                    return(0);
                    }

                // chance of bouncing
                if (RANDOM_P2(1024) < STAR_BOUNCE_RNUM)
                    break;

                nw = wall[hitwall].point2;
                wall_ang = NORM_ANGLE(getangle(wall[nw].x - wph->x, wall[nw].y - wph->y)+512);

                WallBounce(Weapon, wall_ang);
                ScaleSpriteVector(Weapon, 36000);
                SET(u->Flags, SPR_BOUNCE);
                u->motion_blur_num = 0;
                u->ret = 0;
                break;
                }

            case HIT_SECTOR:
                {
                BOOL hitwall;
                short hitsect = NORM_SECTOR(u->ret);

                if (sp->z > DIV2(u->hiz + u->loz))
                    {
                    if (SectUser[hitsect] && MSW(SectUser[hitsect]->depth_fixed) > 0)
                        {
                        SpawnSplash(Weapon);
                        KillSprite(Weapon);
                        return (TRUE);
                        // hit water - will be taken care of in WeaponMoveHit
                        //break;
                        }
                    }

                if (u->lo_sp)
                    if (u->lo_sp->lotag == TAG_SPRITE_HIT_MATCH)
                        break;
                if (u->hi_sp)
                    if (u->hi_sp->lotag == TAG_SPRITE_HIT_MATCH)
                        break;

                ScaleSpriteVector(Weapon, 58000);

                vel = ksqrt(SQ(u->xchange) + SQ(u->ychange));

                if (vel < 500)
                    break; // will be killed below - u->ret != 0

                // 32000 to 96000
                u->xchange = mulscale16(u->xchange, 64000 + (RANDOM_RANGE(64000) - 32000));
                u->ychange = mulscale16(u->ychange, 64000 + (RANDOM_RANGE(64000) - 32000));

                if (sp->z > DIV2(u->hiz + u->loz))
                    u->zchange = mulscale16(u->zchange, 50000); // floor
                else
                    u->zchange = mulscale16(u->zchange, 40000); // ceiling

                if (SlopeBounce(Weapon, &hitwall))
                    {
                    if (hitwall)
                        {
                        // chance of sticking
                        if (RANDOM_P2(1024) < STAR_STICK_RNUM)
                            break;

                        // chance of bouncing
                        if (RANDOM_P2(1024) < STAR_BOUNCE_RNUM)
                            break;

                        SET(u->Flags, SPR_BOUNCE);
                        u->motion_blur_num = 0;
                        u->ret = 0;

                        }
                    else
                        {
                        // hit a sloped sector < 45 degrees
                        SET(u->Flags, SPR_BOUNCE);
                        u->motion_blur_num = 0;
                        u->ret = 0;
                        }

                    // BREAK HERE - LOOOK !!!!!!!!!!!!!!!!!!!!!!!!
                    break; // hit a slope
                    }

                SET(u->Flags, SPR_BOUNCE);
                u->motion_blur_num = 0;
                u->ret = 0;
                u->zchange = -u->zchange;

                // 32000 to 96000
                u->xchange = mulscale16(u->xchange, 64000 + (RANDOM_RANGE(64000) - 32000));
                u->ychange = mulscale16(u->ychange, 64000 + (RANDOM_RANGE(64000) - 32000));
                if (sp->z > DIV2(u->hiz + u->loz))
                    u->zchange = mulscale16(u->zchange, 50000); // floor
                else
                    u->zchange = mulscale16(u->zchange, 40000); // ceiling

                break;
                }
            }
        }

    if (u->ret)
        {
        short hitsprite = NORM_SPRITE(u->ret);
        if (hitsprite != -1)
            {
            su = User[hitsprite];
            if (su && (su->ID == TRASHCAN || su->ID == ZILLA_RUN_R0))	// JBF: added null test
                PlaySound(DIGI_STARCLINK, &sp->x, &sp->y, &sp->z, v3df_none);
            }

        if (TEST(u->ret, HIT_MASK) != HIT_SPRITE) // Don't clank on sprites
            PlaySound(DIGI_STARCLINK, &sp->x, &sp->y, &sp->z, v3df_none);

        if (WeaponMoveHit(Weapon))
            {
            KillSprite(Weapon);
            return (TRUE);
            }
        }


    return (FALSE);

    }

int
DoCrossBolt(SHORT Weapon)
    {
    USERp u = User[Weapon];

    u = User[Weapon];

    ASSERT(Weapon >= 0);

    DoBlurExtend(Weapon, 0, 2);

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, Z(16), Z(16), CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            switch (TEST(u->ret, HIT_MASK))
                {
                case HIT_SPRITE:
                    {
                    break;
                    }
                }

            KillSprite(Weapon);

            return (TRUE);
            }
        }

    return (FALSE);

    }


int
DoPlasmaDone(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    sp->xrepeat += u->Counter;
    sp->yrepeat -= 4;
    u->Counter += 2;

    if (sp->yrepeat < 6)
        {
        KillSprite(Weapon);
        return(0);
        }

    return(0);
    }

int PickEnemyTarget(SPRITEp sp, short aware_range)
    {
    TARGET_SORTp ts;

    DoPickTarget(sp, aware_range, FALSE);

    for (ts = TargetSort; ts < &TargetSort[TargetSortCount]; ts++)
        {
        if (ts->sprite_num >= 0)
            {
            if (ts->sprite_num == sp->owner || sprite[ts->sprite_num].owner == sp->owner)
                continue;

            return(ts->sprite_num);
            }
        }

    return(-1);
    }

UNIT_CODE(ai_skel) int
MissileSeek(SHORT Weapon, SHORT delay_tics, SHORT aware_range, SHORT dang_shift, SHORT turn_limit, SHORT z_limit)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    int zh;
    short ang2tgt, delta_ang;

    SPRITEp hp;

    (void)dang_shift; (void)turn_limit; (void)z_limit;

    if (u->WaitTics <= delay_tics)
        u->WaitTics += MISSILEMOVETICS;

    if (u->WpnGoal == -1)
        {
        if (u->WaitTics > delay_tics)
            {
            short hitsprite;

            if (TEST(u->Flags2, SPR2_DONT_TARGET_OWNER))
                {
                if ((hitsprite = PickEnemyTarget(sp, aware_range)) != -1)
                    {
                    USERp hu = User[hitsprite];

                    u->WpnGoal = hitsprite;
                    SET(hu->Flags, SPR_TARGETED);
                    SET(hu->Flags, SPR_ATTACKED);
                    }
                }
            else
            if ((hitsprite = DoPickTarget(sp, aware_range, FALSE)) != -1)
                {
                USERp hu = User[hitsprite];

                u->WpnGoal = hitsprite;
                SET(hu->Flags, SPR_TARGETED);
                SET(hu->Flags, SPR_ATTACKED);
                }
            }
        }

    if (u->WpnGoal >= 0)
        {
        hp = &sprite[User[Weapon]->WpnGoal];

        // move to correct angle
        ang2tgt = getangle(hp->x - sp->x, hp->y - sp->y);

        delta_ang = GetDeltaAngle(sp->ang, ang2tgt);

        if (labs(delta_ang) > 32)
            {
            if (delta_ang > 0)
                delta_ang = 32;
            else
                delta_ang = -32;
            }

        sp->ang -= delta_ang;

        zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));

        delta_ang = (zh - sp->z)>>1;

        if (labs(delta_ang) > Z(16))
            {
            if (delta_ang > 0)
                delta_ang = Z(16);
            else
                delta_ang = -Z(16);
            }

        sp->zvel = delta_ang;

        u->xchange = MOVEx(sp->xvel, sp->ang);
        u->ychange = MOVEy(sp->xvel, sp->ang);
        u->zchange = sp->zvel;
        }
    return(0);
    }

// combination of vector manipulation
int
ComboMissileSeek(SHORT Weapon, SHORT delay_tics, SHORT aware_range, SHORT dang_shift, SHORT turn_limit, SHORT z_limit)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    int dist;
    int zh;
    short ang2tgt, delta_ang;

    SPRITEp hp;

    (void)dang_shift; (void)turn_limit; (void)z_limit;

    if (u->WaitTics <= delay_tics)
        u->WaitTics += MISSILEMOVETICS;

    if (u->WpnGoal == -1)
        {
        if (u->WaitTics > delay_tics)
            {
            short hitsprite;

            if ((hitsprite = DoPickTarget(sp, aware_range, FALSE)) != -1)
                {
                USERp hu = User[hitsprite];

                u->WpnGoal = hitsprite;
                SET(hu->Flags, SPR_TARGETED);
                SET(hu->Flags, SPR_ATTACKED);
                }
            }
        }

    if (u->WpnGoal >= 0)
        {
        int oz;
        hp = &sprite[User[Weapon]->WpnGoal];

        // move to correct angle
        ang2tgt = getangle(hp->x - sp->x, hp->y - sp->y);

        delta_ang = GetDeltaAngle(sp->ang, ang2tgt);

        if (labs(delta_ang) > 32)
            {
            if (delta_ang > 0)
                delta_ang = 32;
            else
                delta_ang = -32;
            }

        sp->ang -= delta_ang;

        u->xchange = MOVEx(sp->xvel, sp->ang);
        u->ychange = MOVEy(sp->xvel, sp->ang);

        zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));

        dist = ksqrt(SQ(sp->x - hp->x) + SQ(sp->y - hp->y) + (SQ(sp->z - zh)>>8));

        oz = u->zchange;

        u->zchange = scale(sp->xvel, zh - sp->z, dist);
        u->zchange = (u->zchange + oz*15)/16;
        }
    return(0);
    }

// completely vector manipulation
int
VectorMissileSeek(SHORT Weapon, SHORT delay_tics, SHORT turn_speed, SHORT aware_range1, SHORT aware_range2)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    int dist;
    int zh;

    SPRITEp hp;

    if (u->WaitTics <= delay_tics)
        u->WaitTics += MISSILEMOVETICS;

    if (u->WpnGoal == -1)
        {
        if (u->WaitTics > delay_tics)
            {
            short hitsprite;

            if (TEST(u->Flags2, SPR2_DONT_TARGET_OWNER))
                {
                if ((hitsprite = PickEnemyTarget(sp, aware_range1)) != -1)
                    {
                    USERp hu = User[hitsprite];

                    u->WpnGoal = hitsprite;
                    SET(hu->Flags, SPR_TARGETED);
                    SET(hu->Flags, SPR_ATTACKED);
                    }
                else
                if ((hitsprite = PickEnemyTarget(sp, aware_range2)) != -1)
                    {
                    USERp hu = User[hitsprite];

                    u->WpnGoal = hitsprite;
                    SET(hu->Flags, SPR_TARGETED);
                    SET(hu->Flags, SPR_ATTACKED);
                    }
                }
            else
                {
                if ((hitsprite = DoPickTarget(sp, aware_range1, FALSE)) != -1)
                    {
                    USERp hu = User[hitsprite];

                    u->WpnGoal = hitsprite;
                    SET(hu->Flags, SPR_TARGETED);
                    SET(hu->Flags, SPR_ATTACKED);
                    }
                else
                if ((hitsprite = DoPickTarget(sp, aware_range2, FALSE)) != -1)
                    {
                    USERp hu = User[hitsprite];

                    u->WpnGoal = hitsprite;
                    SET(hu->Flags, SPR_TARGETED);
                    SET(hu->Flags, SPR_ATTACKED);
                    }
                }
            }
        }

    if (u->WpnGoal >= 0)
        {
        int ox,oy,oz;
        hp = &sprite[User[Weapon]->WpnGoal];

        if (!hp) return(0);

        zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));

        dist = ksqrt(SQ(sp->x - hp->x) + SQ(sp->y - hp->y) + (SQ(sp->z - zh)>>8));

        ox = u->xchange;
        oy = u->ychange;
        oz = u->zchange;

        u->xchange = scale(sp->xvel, hp->x - sp->x, dist);
        u->ychange = scale(sp->xvel, hp->y - sp->y, dist);
        u->zchange = scale(sp->xvel, zh - sp->z, dist);

        // the large turn_speed is the slower the turn

        u->xchange = (u->xchange + ox*(turn_speed-1))/turn_speed;
        u->ychange = (u->ychange + oy*(turn_speed-1))/turn_speed;
        u->zchange = (u->zchange + oz*(turn_speed-1))/turn_speed;

        sp->ang = getangle(u->xchange, u->ychange);
        }

    return(0);
    }

// completely vector manipulation
int
VectorWormSeek(SHORT Weapon, SHORT delay_tics, SHORT aware_range1, SHORT aware_range2)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    int dist;
    int zh;

    SPRITEp hp;

    if (u->WaitTics <= delay_tics)
        u->WaitTics += MISSILEMOVETICS;

    if (u->WpnGoal == -1)
        {
        if (u->WaitTics > delay_tics)
            {
            short hitsprite;

            if ((hitsprite = DoPickTarget(sp, aware_range1, FALSE)) != -1)
                {
                USERp hu = User[hitsprite];

                u->WpnGoal = hitsprite;
                SET(hu->Flags, SPR_TARGETED);
                SET(hu->Flags, SPR_ATTACKED);
                }
            else
            if ((hitsprite = DoPickTarget(sp, aware_range2, FALSE)) != -1)
                {
                USERp hu = User[hitsprite];

                u->WpnGoal = hitsprite;
                SET(hu->Flags, SPR_TARGETED);
                SET(hu->Flags, SPR_ATTACKED);
                }
            }
        }

    if (u->WpnGoal >= 0)
        {
        int ox,oy,oz;
        hp = &sprite[User[Weapon]->WpnGoal];

        zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));

        dist = ksqrt(SQ(sp->x - hp->x) + SQ(sp->y - hp->y) + (SQ(sp->z - zh)>>8));

        ox = u->xchange;
        oy = u->ychange;
        oz = u->zchange;

        u->xchange = scale(sp->xvel, hp->x - sp->x, dist);
        u->ychange = scale(sp->xvel, hp->y - sp->y, dist);
        u->zchange = scale(sp->xvel, zh - sp->z, dist);

        u->xchange = (u->xchange + ox*7)/8;
        u->ychange = (u->ychange + oy*7)/8;
        u->zchange = (u->zchange + oz*7)/8;

        sp->ang = getangle(u->xchange, u->ychange);
        }

    return(0);
    }

int
DoBlurExtend(SHORT Weapon, SHORT interval, SHORT blur_num)
    {
    USERp u = User[Weapon];

    if (u->motion_blur_num >= blur_num)
        return(0);

    u->Counter2++;
    if (u->Counter2 > interval)
        u->Counter2 = 0;

    if (!u->Counter2)
        {
        u->motion_blur_num++;
        if (u->motion_blur_num > blur_num)
            u->motion_blur_num = blur_num;
        }

    return(0);
    }

int
InitPlasmaFountain(SPRITEp wp, SPRITEp sp)
    {
    SPRITEp np;
    USERp nu;
    short SpriteNum;

    SpriteNum = SpawnSprite(STAT_MISSILE, PLASMA_FOUNTAIN, s_PlasmaFountain, sp->sectnum,
        sp->x, sp->y, SPRITEp_BOS(sp), sp->ang, 0);

    np = &sprite[SpriteNum];
    nu = User[SpriteNum];

    np->shade = -40;
    if(wp)
        SetOwner(wp->owner, SpriteNum);
    SetAttach(sp - sprite, SpriteNum);
    np->yrepeat = 0;
    np->clipdist = 8>>2;

    // start off on a random frame
    //nu->WaitTics = PLASMA_FOUNTAIN_TIME;
    nu->WaitTics = 120+60;
    nu->Radius = 50;
    return(0);
    }

int
DoPlasmaFountain(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    SPRITEp ap;
    USERp u = User[Weapon];
    short bak_cstat;

    // if no owner then die
    if (u->Attach < 0)
        {
        KillSprite(Weapon);
        return(0);
        }
    else
        {
        ap = &sprite[u->Attach];

        // move with sprite
        setspritez(Weapon, ap->x, ap->y, ap->z);
        sp->ang = ap->ang;

        u->Counter++;
        if (u->Counter > 3)
            u->Counter = 0;

        if (!u->Counter)
            {
            SpawnBlood(ap-sprite, Weapon, 0, 0, 0, 0);
            if(RANDOM_RANGE(1000) > 600)
                InitBloodSpray(ap-sprite, FALSE, 105);
            }
        }

    // kill the fountain
    if ((u->WaitTics-=MISSILEMOVETICS) <= 0)
        {
        u->WaitTics = 0;

        bak_cstat = sp->cstat;
        RESET(sp->cstat, CSTAT_SPRITE_BLOCK);
        //DoDamageTest(Weapon); // fountain not doing the damage an more
        sp->cstat = bak_cstat;

        KillSprite(Weapon);
        }
    return(0);
    }

int
DoPlasma(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    LONG dax, day, daz;
    int ox,oy,oz;

    ox = sp->x;
    oy = sp->y;
    oz = sp->z;

//MissileSeek(SHORT Weapon, SHORT delay_tics, SHORT aware_range, SHORT dang_shift, SHORT turn_limit, SHORT z_limit)
    //MissileSeek(Weapon, 20, 1024, 6, 80, 6);
    DoBlurExtend(Weapon, 0, 4);

    dax = MOVEx(sp->xvel, sp->ang);
    day = MOVEy(sp->xvel, sp->ang);
    daz = sp->zvel;

    u->ret = move_missile(Weapon, dax, day, daz, Z(16), Z(16), CLIPMASK_MISSILE, MISSILEMOVETICS);

    if (u->ret)
        {
        // this sprite is supposed to go through players/enemys
        // if hit a player/enemy back up and do it again with blocking reset
        if (TEST(u->ret, HIT_MASK) == HIT_SPRITE)
            {
            short hitsprite = NORM_SPRITE(u->ret);
            SPRITEp hsp = &sprite[hitsprite];
            USERp hu = User[hitsprite];

            if (TEST(hsp->cstat, CSTAT_SPRITE_BLOCK) && !TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                {
                short hcstat = hsp->cstat;

                if (hu &&  hitsprite != u->WpnGoal)
                    {
                    sp->x = ox;
                    sp->y = oy;
                    sp->z = oz;

                    RESET(hsp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
                    u->ret = move_missile(Weapon, dax, day, daz, Z(16), Z(16), CLIPMASK_MISSILE, MISSILEMOVETICS);
                    hsp->cstat = hcstat;
                    }
                }
            }
        }


    MissileHitDiveArea(Weapon);
    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);
    //DoDamageTest(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            if (TEST(u->Flags, SPR_SUICIDE))
                {
                KillSprite(Weapon);
                return(TRUE);
                }
            else
                {
                u->Counter = 4;
                ChangeState(Weapon, s_PlasmaDone);
                }

            return (TRUE);
            }
        }

    return (FALSE);
    }


int
DoCoolgFire(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);
    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    // !JIM! //!FRANK WHY???
    //DoDamageTest(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            PlaySound(DIGI_CGMAGICHIT,&sp->x,&sp->y,&sp->z,v3df_follow);
            ChangeState(Weapon, s_CoolgFireDone);
            if (sp->owner >= 0 && User[sp->owner] && User[sp->owner]->ID != RIPPER_RUN_R0)	// JBF: added range check
                SpawnDemonFist(Weapon); // Just a red magic circle flash
            return (TRUE);
            }
        }

    return (FALSE);
    }

int
DoEelFire(short Weapon)
    {
    USERp u = User[Weapon];

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    //DoDamageTest(Weapon);

    return (FALSE);
    }


VOID ScaleSpriteVector(short SpriteNum, int scale)
    {
    USERp u = User[SpriteNum];

    u->xchange = mulscale16(u->xchange, scale);
    u->ychange = mulscale16(u->ychange, scale);
    u->zchange = mulscale16(u->zchange, scale);
    }

VOID WallBounce(short SpriteNum, short ang)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    int old_ang;
    //short hitwall;
    //short nextwall;
    int k,l;
    //short ang;
    int dax, day;

    //hitwall = NORM_WALL(u->ret);

    //nextwall = wall[hitwall].point2;
    //ang = getangle(wall[nextwall].x - wall[hitwall].x, wall[nextwall].y - wall[hitwall].y)+512;

    u->bounce++;

    //k = cos(ang) * sin(ang) * 2
    k = mulscale13(sintable[NORM_ANGLE(ang+512)], sintable[ang]);
    //l = cos(ang * 2)
    l = sintable[NORM_ANGLE((ang*2)+512)];

    dax = -u->xchange;
    day = -u->ychange;

    u->xchange = dmulscale14(day, k, dax, l);
    u->ychange = dmulscale14(dax, k, -day, l);

    old_ang = sp->ang;
    sp->ang = getangle(u->xchange, u->ychange);

    // hack to prevent missile from sticking to a wall
    //
    if (old_ang == sp->ang)
        {
        u->xchange = -u->xchange;
        u->ychange = -u->ychange;
        sp->ang = getangle(u->xchange, u->ychange);
        }
    }


BOOL SlopeBounce(short SpriteNum, BOOL *hitwall)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    int k,l;
    int hiz,loz;
    int slope;
    int dax,day,daz;
    short hitsector;
    short daang;

    hitsector = NORM_SECTOR(u->ret);

    getzsofslope(hitsector, sp->x, sp->y, &hiz, &loz);

    // detect the ceiling and the hitwall
    if (sp->z < DIV2(hiz+loz))
        {
        if (!TEST(sector[hitsector].ceilingstat, CEILING_STAT_SLOPE))
            slope = 0;
        else
            slope = sector[hitsector].ceilingheinum;
        }
    else
        {
        if (!TEST(sector[hitsector].floorstat, FLOOR_STAT_SLOPE))
            slope = 0;
        else
            slope = sector[hitsector].floorheinum;
        }

    if (!slope)
        return(FALSE);

    // if greater than a 45 degree angle
    if (labs(slope) > 4096)
        *hitwall = TRUE;
    else
        *hitwall = FALSE;

    // get angle of the first wall of the sector
    k = sector[hitsector].wallptr;
    l = wall[k].point2;
    daang = getangle(wall[l].x - wall[k].x, wall[l].y - wall[k].y);

    // k is now the slope of the ceiling or floor

    // normal vector of the slope
    dax = mulscale14(slope, sintable[(daang)&2047]);
    day = mulscale14(slope, sintable[(daang+1536)&2047]);
    daz = 4096; // 4096 = 45 degrees

    // reflection code
    k = ((u->xchange*dax) + (u->ychange*day)) + mulscale4(u->zchange, daz);
    l = (dax*dax) + (day*day) + (daz*daz);

    // make sure divscale doesn't overflow
    if ((klabs(k)>>14) < l)
        {
        k = divscale17(k, l);
        u->xchange -= mulscale16(dax, k);
        u->ychange -= mulscale16(day, k);
        u->zchange -= mulscale12(daz, k);

        sp->ang = getangle(u->xchange, u->ychange);
        }

    return(TRUE);
    }

extern STATE s_Phosphorus[];

int
DoGrenade(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    short i;

    if (TEST(u->Flags, SPR_UNDERWATER))
        {
        ScaleSpriteVector(Weapon, 50000);

        u->Counter += 20;
        u->zchange += u->Counter;
        }
    else
        {
        u->Counter += 20;
        u->zchange += u->Counter;
        }

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    ////DSPRINTF(ds, "dist %d, u->ret %d", FindDistance3D(u->xchange, u->ychange, u->zchange>>4), u->ret);
    //MONO_PRINT(ds);

    if (u->ret)
        {
        switch (TEST(u->ret, HIT_MASK))
            {
        case HIT_PLAX_WALL:
            KillSprite(Weapon);
            return(TRUE);
        case HIT_SPRITE:
                {
                short wall_ang;
                short hitsprite = -2;
                SPRITEp hsp;

                PlaySound(DIGI_40MMBNCE, &sp->x, &sp->y, &sp->z, v3df_dontpan);

                hitsprite = NORM_SPRITE(u->ret);
                hsp = &sprite[hitsprite];

                // special case so grenade can ring gong
                if (hsp->lotag == TAG_SPRITE_HIT_MATCH)
                    {
                    if (TEST(SP_TAG8(hsp), BIT(3)))
                        DoMatchEverything(NULL, hsp->hitag, -1);
                    }

                if (TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                    {
                    wall_ang = NORM_ANGLE(hsp->ang);
                    WallBounce(Weapon, wall_ang);
                    ScaleSpriteVector(Weapon, 32000);
                    }
                else
                    {
                    if(u->Counter2 == TRUE)  // It's a phosphorus grenade!
                    {
                        for(i=0; i<5; i++)
                        {
                            sp->ang = NORM_ANGLE(RANDOM_RANGE(2048));
                            InitPhosphorus(Weapon);
                        }
                    }
                    SpawnGrenadeExp(Weapon);
                    KillSprite((short) Weapon);
                    return (TRUE);
                    }


                break;
                }

        case HIT_WALL:
                {
                short hitwall,nw,wall_ang;
                WALLp wph;

                hitwall = NORM_WALL(u->ret);
                wph = &wall[hitwall];

                if (wph->lotag == TAG_WALL_BREAK)
                    {
                    HitBreakWall(wph, sp->x, sp->y, sp->z, sp->ang, u->ID);
                    u->ret = 0;
                    break;
                    }

                PlaySound(DIGI_40MMBNCE, &sp->x, &sp->y, &sp->z, v3df_dontpan);

                nw = wall[hitwall].point2;
                wall_ang = NORM_ANGLE(getangle(wall[nw].x - wph->x, wall[nw].y - wph->y)+512);

                //sp->ang = NORM_ANGLE(sp->ang + 1);
                WallBounce(Weapon, wall_ang);
                ScaleSpriteVector(Weapon, 22000);

                break;
                }

            case HIT_SECTOR:
                {
                BOOL hitwall;
                if (SlopeBounce(Weapon, &hitwall))
                    {
                    if (hitwall)
                        {
                        // hit a wall
                        ScaleSpriteVector(Weapon, 22000); // 28000
                        u->ret = 0;
                        u->Counter = 0;
                        }
                    else
                        {
                        // hit a sector
                        if (sp->z > DIV2(u->hiz + u->loz))
                            {
                            // hit a floor
                            if (!TEST(u->Flags, SPR_BOUNCE))
                                {
                                SET(u->Flags, SPR_BOUNCE);
                                ScaleSpriteVector(Weapon, 40000); // 18000
                                u->ret = 0;
                                u->zchange /= 4;
                                u->Counter = 0;
                                }
                            else
                                {
                                if(u->Counter2 == TRUE)  // It's a phosphorus grenade!
                                {
                                    for(i=0; i<5; i++)
                                    {
                                        sp->ang = NORM_ANGLE(RANDOM_RANGE(2048));
                                        InitPhosphorus(Weapon);
                                    }
                                }
                                SpawnGrenadeExp(Weapon);
                                KillSprite((short) Weapon);
                                return (TRUE);
                                }
                            }
                        else
                            {
                            // hit a ceiling
                            ScaleSpriteVector(Weapon, 22000);
                            }
                        }
                    }
                else
                    {
                    // hit floor
                    if (sp->z > DIV2(u->hiz + u->loz))
                        {
                        if (TEST(u->Flags, SPR_UNDERWATER))
                            SET(u->Flags, SPR_BOUNCE); // no bouncing underwater

                        if (u->lo_sectp && SectUser[sp->sectnum] && MSW(SectUser[sp->sectnum]->depth_fixed))
                            SET(u->Flags, SPR_BOUNCE); // no bouncing on shallow water

                        if (!TEST(u->Flags, SPR_BOUNCE))
                            {
                            SET(u->Flags, SPR_BOUNCE);
                            u->ret = 0;
                            u->Counter = 0;
                            u->zchange = -u->zchange;
                            ScaleSpriteVector(Weapon, 40000); // 18000
                            u->zchange /= 4;
                            PlaySound(DIGI_40MMBNCE, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                            }
                        else
                            {
                            if(u->Counter2 == TRUE)  // It's a phosphorus grenade!
                            {
                                for(i=0; i<5; i++)
                                {
                                    sp->ang = NORM_ANGLE(RANDOM_RANGE(2048));
                                    InitPhosphorus(Weapon);
                                }
                            }
                            //WeaponMoveHit(Weapon);
                            SpawnGrenadeExp(Weapon);
                            KillSprite((short) Weapon);
                            return (TRUE);
                            }
                        }
                    else
                    // hit something above
                        {
                        u->zchange = -u->zchange;
                        ScaleSpriteVector(Weapon, 22000);
                        PlaySound(DIGI_40MMBNCE, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                        }
                    }
                break;
                }
            }
        }

    if (u->bounce > 10)
        {
        SpawnGrenadeExp(Weapon);
        KillSprite(Weapon);
        return (TRUE);
        }

    // if you haven't bounced or your going slow do some puffs
    if (!TEST(u->Flags, SPR_BOUNCE|SPR_UNDERWATER))
        {
        SPRITEp np;
        USERp nu;
        short new;

        new = SpawnSprite(STAT_MISSILE, PUFF, s_Puff, sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 100);

        np = &sprite[new];
        nu = User[new];

        SetOwner(Weapon, new);
        np->shade = -40;
        np->xrepeat = 40;
        np->yrepeat = 40;
        nu->ox = u->ox;
        nu->oy = u->oy;
        nu->oz = u->oz;
        SET(np->cstat, CSTAT_SPRITE_YCENTER);
        RESET(np->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

        nu->xchange = u->xchange;
        nu->ychange = u->ychange;
        nu->zchange = u->zchange;

        ScaleSpriteVector(new, 22000);

        if (TEST(u->Flags, SPR_UNDERWATER))
            SET(nu->Flags, SPR_UNDERWATER);
        }

    return (FALSE);
    }

int
DoVulcanBoulder(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    u->Counter += 40;
    u->zchange += u->Counter;

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    vel = ksqrt(SQ(u->xchange) + SQ(u->ychange));

    if (vel < 30)
        {
        SpawnLittleExp(Weapon);
        KillSprite(Weapon);
        return(TRUE);
        }

    if (u->ret)
        {
        switch (TEST(u->ret, HIT_MASK))
            {
        case HIT_PLAX_WALL:
                KillSprite(Weapon);
                return(TRUE);
        case HIT_SPRITE:
                {
                short wall_ang;
                short hitsprite = -2;
                SPRITEp hsp;

//                PlaySound(DIGI_DHCLUNK, &sp->x, &sp->y, &sp->z, v3df_dontpan);

                hitsprite = NORM_SPRITE(u->ret);
                hsp = &sprite[hitsprite];

                if (TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                    {
                    wall_ang = NORM_ANGLE(hsp->ang);
                    WallBounce(Weapon, wall_ang);
                    ScaleSpriteVector(Weapon, 40000);
                    }
                else
                    {
                    // hit an actor
                    SpawnLittleExp(Weapon);
                    KillSprite((short) Weapon);
                    return (TRUE);
                    }


                break;
                }

        case HIT_WALL:
                {
                short hitwall,nw,wall_ang;
                WALLp wph;

                hitwall = NORM_WALL(u->ret);
                wph = &wall[hitwall];

                if (wph->lotag == TAG_WALL_BREAK)
                    {
                    HitBreakWall(wph, sp->x, sp->y, sp->z, sp->ang, u->ID);
                    u->ret = 0;
                    break;
                    }

//                PlaySound(DIGI_DHCLUNK, &sp->x, &sp->y, &sp->z, v3df_dontpan);

                nw = wall[hitwall].point2;
                wall_ang = NORM_ANGLE(getangle(wall[nw].x - wph->x, wall[nw].y - wph->y)+512);

                WallBounce(Weapon, wall_ang);
                ScaleSpriteVector(Weapon, 40000);
                break;
                }

            case HIT_SECTOR:
                {
                BOOL hitwall;

                if (SlopeBounce(Weapon, &hitwall))
                    {
                    if (hitwall)
                        {
                        // hit a sloped sector - treated as a wall because of large slope
                        ScaleSpriteVector(Weapon, 30000);
                        u->ret = 0;
                        u->Counter = 0;
                        }
                    else
                        {
                        // hit a sloped sector
                        if (sp->z > DIV2(u->hiz + u->loz))
                            {
                            // hit a floor
                            u->xchange = mulscale16(u->xchange, 30000);
                            u->ychange = mulscale16(u->ychange, 30000);
                            u->zchange = mulscale16(u->zchange, 12000);
                            u->ret = 0;
                            u->Counter = 0;

                            // limit to a reasonable bounce value
                            if (u->zchange > Z(32))
                                u->zchange = Z(32);
                            }
                        else
                            {
                            // hit a sloped ceiling
                            u->ret = 0;
                            u->Counter = 0;
                            ScaleSpriteVector(Weapon, 30000);
                            }
                        }
                    }
                else
                    {
                    // hit unsloped floor
                    if (sp->z > DIV2(u->hiz + u->loz))
                        {
                        u->ret = 0;
                        u->Counter = 0;

                        u->xchange = mulscale16(u->xchange, 20000);
                        u->ychange = mulscale16(u->ychange, 20000);
                        u->zchange = mulscale16(u->zchange, 32000);

                        // limit to a reasonable bounce value
                        if (u->zchange > Z(24))
                            u->zchange = Z(24);

                        u->zchange = -u->zchange;

                        }
                    else
                    // hit unsloped ceiling
                        {
                        u->zchange = -u->zchange;
                        ScaleSpriteVector(Weapon, 30000);
                        }
                    }

                break;
                }
            }
        }

    return (FALSE);
    }

BOOL
OwnerIsPlayer(short Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon],uo;

    if (!u || !sp || (unsigned)sp->owner >= (unsigned)MAXSPRITES) return(FALSE);
    uo = User[sp->owner];
    if (uo && uo->PlayerP) return(TRUE);

    return(FALSE);
    }

int
DoMineRangeTest(short Weapon, short range)
    {
    SPRITEp wp = &sprite[Weapon];

    USERp u;
    SPRITEp sp;
    short i, nexti;
    unsigned stat;
    int dist, tx, ty;
    int tmin;
    BOOL ownerisplayer = FALSE;

    ownerisplayer = OwnerIsPlayer(Weapon);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            sp = &sprite[i];
            u = User[i];

            // don't detect the owner or the owners bottom half
            //if (wp->owner == i || (u->PlayerP && (wp->owner == u->PlayerP->PlayerSprite)))
            //    continue;

            DISTANCE(sp->x, sp->y, wp->x, wp->y, dist, tx, ty, tmin);
            if (dist > range)
                continue;

            if (sp == wp)
                continue;

            if (!TEST(sp->cstat, CSTAT_SPRITE_BLOCK))
                continue;

            if (!TEST(sp->extra, SPRX_PLAYER_OR_ENEMY))
                continue;

            if (u->ID == GIRLNINJA_RUN_R0 && !ownerisplayer)
                continue;

            dist = FindDistance3D(wp->x - sp->x, wp->y - sp->y, (wp->z - sp->z)>>4);
            if (dist > range)
                continue;

            if (!FAFcansee(sp->x,sp->y,SPRITEp_UPPER(sp),sp->sectnum,wp->x,wp->y,wp->z,wp->sectnum))
                continue;

            return(TRUE);
            }
        }

    return (FALSE);
    }


int
DoMineStuck(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    #define MINE_DETONATE_STATE 99

    // if no owner then die
    if (u->Attach >= 0)
        {
        SPRITEp ap = &sprite[u->Attach];
        USERp au = User[u->Attach];

        ASSERT(au);

        // Is it attached to a dead actor? Blow it up if so.
        if(TEST(au->Flags, SPR_DEAD) && u->Counter2 < MINE_DETONATE_STATE)
        {
            u->Counter2 = MINE_DETONATE_STATE;
            u->WaitTics = SEC(1)/2;
        }

        setspritez(Weapon, ap->x, ap->y, ap->z - u->sz);
        sp->z = ap->z - DIV2(SPRITEp_SIZE_Z(ap));
        }

    // not activated yet
    if (!TEST(u->Flags, SPR_ACTIVE))
        {
        if ((u->WaitTics -= (MISSILEMOVETICS*2)) > 0)
            return(FALSE);

        // activate it
        //u->WaitTics = 65536;
        u->WaitTics = 32767;
        u->Counter2 = 0;
        SET(u->Flags, SPR_ACTIVE);
        }

    // limit the number of times DoMineRangeTest is called
    u->Counter++;
    if (u->Counter > 1)
        u->Counter = 0;

    if(u->Counter2 != MINE_DETONATE_STATE)
        {
        if((u->Counter2++) > 30)
            {
            PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
            u->WaitTics = 32767;  // Keep reseting tics to make it stay forever
            u->Counter2 = 0;
            }
        }

    if (!u->Counter)
        {
        // not already in detonate state
        if (u->Counter2 < MINE_DETONATE_STATE)
            {
            // if something came into range - detonate
            if (DoMineRangeTest(Weapon, 3000))
                {
                // move directly to detonate state
                u->Counter2 = MINE_DETONATE_STATE;
                u->WaitTics = SEC(1)/2;
                }
            }
        }

    u->WaitTics -= (MISSILEMOVETICS * 2);


    // start beeping with pauses
    // quick and dirty beep countdown code
    switch (u->Counter2)
        {
        #if 0
        case 0:
            if (u->WaitTics < SEC(45))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        case 1:
            if (u->WaitTics < SEC(38))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        case 2:
            if (u->WaitTics < SEC(30))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        case 3:
            if (u->WaitTics < SEC(20))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        case 4:
            if (u->WaitTics < SEC(15))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        case 5:
            if (u->WaitTics < SEC(12))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        case 6:
            if (u->WaitTics < SEC(10))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        case 7:
            if (u->WaitTics < SEC(8))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2++;
                }
            break;
        #endif
        case 30:
            if (u->WaitTics < SEC(6))
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                u->Counter2 = MINE_DETONATE_STATE;
                }
            break;
//        case MINE_DETONATE_STATE:
//            if (u->WaitTics < SEC(5))
//                {
                // start frantic beeping
//                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
//                u->Counter2++;
//                }
//            break;
        case MINE_DETONATE_STATE:
            if (u->WaitTics < 0)
                {
                PlaySound(DIGI_MINEBEEP, &sp->x, &sp->y, &sp->z, v3df_dontpan);
                SpawnMineExp(Weapon);
                KillSprite(Weapon);
                return(FALSE);
                }
            break;
        }

    return(FALSE);
    }

int
SetMineStuck(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    // stuck
    SET(u->Flags, SPR_BOUNCE);
    // not yet active for 1 sec
    RESET(u->Flags, SPR_ACTIVE);
    u->WaitTics = SEC(3);
    //SET(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
    SET(sp->cstat, CSTAT_SPRITE_BLOCK_HITSCAN);
    u->Counter = 0;
    change_sprite_stat(Weapon, STAT_MINE_STUCK);
    ChangeState(Weapon, s_MineStuck);
    return(0);
    }

int
DoMine(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    if (TEST(u->Flags, SPR_UNDERWATER))
        {
        // decrease velocity
        ScaleSpriteVector(Weapon, 50000);

        u->Counter += 20;
        u->zchange += u->Counter;
        }
    else
        {
        //u->Counter += 75;
        u->Counter += 40;
        u->zchange += u->Counter;
        }

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    if (u->ret)
        {
        // check to see if you hit a sprite
        switch (TEST(u->ret, HIT_MASK))
            {
            case HIT_PLAX_WALL:
                KillSprite(Weapon);
                return(0);
            case HIT_SPRITE:
                {
                short hitsprite = NORM_SPRITE(u->ret);
                SPRITEp hsp = &sprite[hitsprite];
                USERp hu = User[hitsprite];

                SetMineStuck(Weapon);
                // Set the Z position
                sp->z = hsp->z - DIV2(SPRITEp_SIZE_Z(hsp));

                // If it's not alive, don't stick it
                if(hu && hu->Health <= 0) return(FALSE);	// JBF: added null check

                // check to see if sprite is player or enemy
                if (TEST(hsp->extra, SPRX_PLAYER_OR_ENEMY))
                    {
                    USERp uo;
                    PLAYERp pp;

                    // attach weapon to sprite
                    SetAttach(hitsprite, Weapon);
                    u->sz = sprite[hitsprite].z - sp->z;

                    if (sp->owner >= 0)
                        {
                        uo = User[sp->owner];

                        if (uo && uo->PlayerP)
                            {
                            pp = uo->PlayerP;

                            if(RANDOM_RANGE(1000) > 800)
                                PlayerSound(DIGI_STICKYGOTU1,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
                            else
                            if(RANDOM_RANGE(1000) > 800)
                                PlayerSound(DIGI_STICKYGOTU2,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
                            else
                            if(RANDOM_RANGE(1000) > 800)
                                PlayerSound(DIGI_STICKYGOTU3,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
                            else
                            if(RANDOM_RANGE(1000) > 800)
                                PlayerSound(DIGI_STICKYGOTU4,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
                            }
                        }
                    }
                else
                    {
                    if (TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                        {
                        SET(u->Flags2, SPR2_ATTACH_WALL);
                        }
                    else
                    if (TEST(hsp->cstat, CSTAT_SPRITE_FLOOR))
                        {
                        // hit floor
                        if (sp->z > DIV2(u->hiz + u->loz))
                            SET(u->Flags2, SPR2_ATTACH_FLOOR);
                        else
                            SET(u->Flags2, SPR2_ATTACH_CEILING);
                        }
                    else
                        {
                        SpawnMineExp(Weapon);
                        KillSprite(Weapon);
                        return(FALSE);
                        }
                    }

                break;
                }

            case HIT_WALL:
                {
                short hitwall = NORM_WALL(u->ret);

                if (wall[hitwall].lotag == TAG_WALL_BREAK)
                    {
                    HitBreakWall(&wall[hitwall], sp->x, sp->y, sp->z, sp->ang, u->ID);
                    u->ret = 0;
                    break;
                    }

                SetMineStuck(Weapon);

                SET(u->Flags2, SPR2_ATTACH_WALL);

                if (TEST(wall[hitwall].extra, WALLFX_SECTOR_OBJECT))
                    {
                    }

                if (TEST(wall[hitwall].extra, WALLFX_DONT_STICK))
                    {
                    SpawnMineExp(Weapon);
                    KillSprite(Weapon);
                    return(FALSE);
                    }

                break;
                }

            case HIT_SECTOR:
                {
                short hitsect = NORM_SECTOR(u->ret);

                SetMineStuck(Weapon);

                // hit floor
                if (sp->z > DIV2(u->hiz + u->loz))
                    SET(u->Flags2, SPR2_ATTACH_FLOOR);
                else
                    SET(u->Flags2, SPR2_ATTACH_CEILING);


                if (TEST(sector[hitsect].extra, SECTFX_SECTOR_OBJECT))
                    {
                    SpawnMineExp(Weapon);
                    KillSprite(Weapon);
                    return(FALSE);
                    }

                break;
                }
            }

        u->ret = 0;
        }

    return (FALSE);
    }

int
DoPuff(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    sp->x += u->xchange;
    sp->y += u->ychange;
    sp->z += u->zchange;

    return (0);
    }

int
DoRailPuff(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];

    sp->xrepeat += 4;
    sp->yrepeat += 4;

    return (0);
    }

int
DoBoltThinMan(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    LONG dax, day, daz;

    DoBlurExtend(Weapon, 0, 4);

    dax = MOVEx(sp->xvel, sp->ang);
    day = MOVEy(sp->xvel, sp->ang);
    daz = sp->zvel;

    u->ret = move_missile(Weapon, dax, day, daz, CEILING_DIST, FLOOR_DIST, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    //DoDamageTest(Weapon);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (TRUE);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnBoltExp(Weapon);
            KillSprite(Weapon);
            return (TRUE);
            }
        }


    return (FALSE);
    }

int
DoTracer(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    short i;

    for (i = 0; i < 4; i++)
        {
        u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

        MissileHitDiveArea(Weapon);

        if (u->ret)
            {
            if (WeaponMoveHit(Weapon))
                {
                KillSprite(Weapon);
                return (TRUE);
                }
            }
        }

    RESET(sp->cstat, CSTAT_SPRITE_INVISIBLE);

    return(FALSE);
    }

int
DoEMP(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    short i;

    for (i = 0; i < 4; i++)
        {
        u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

        MissileHitDiveArea(Weapon);

        if(RANDOM_RANGE(1000) > 500)
            {
            sp->xrepeat = 52;
            sp->yrepeat = 10;
            } else
            {
            sp->xrepeat = 8;
            sp->yrepeat = 38;
            }

        if (u->ret)
            {
            if (WeaponMoveHit(Weapon))
                {
                KillSprite(Weapon);
                return (TRUE);
                }
            }
        }

    RESET(sp->cstat, CSTAT_SPRITE_INVISIBLE);

    return(FALSE);
    }

int
DoEMPBurst(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    if (u->Attach >= 0)
        {
        SPRITEp ap = &sprite[u->Attach];

        setspritez(Weapon, ap->x, ap->y, ap->z - u->sz);
        sp->ang = NORM_ANGLE(ap->ang+1024);
        }

    // not activated yet
    if (!TEST(u->Flags, SPR_ACTIVE))
        {
        // activate it
        u->WaitTics = SEC(7);
        SET(u->Flags, SPR_ACTIVE);
        }

    if(RANDOM_RANGE(1000) > 500)
        {
        sp->xrepeat = 52;
        sp->yrepeat = 10;
        } else
        {
        sp->xrepeat = 8;
        sp->yrepeat = 38;
        }

    if ((RANDOM_P2(1024<<6)>>6) < 700)
        {
            SpawnShrapX(Weapon);
        }

    u->WaitTics -= (MISSILEMOVETICS * 2);

    if(u->WaitTics < 0)
        {
        //SpawnMineExp(Weapon);
        // Spawn a big radius burst of sparks here and check for final damage amount
        KillSprite(Weapon);
        return(FALSE);
        }

    return(FALSE);
    }

UNIT_CODE(sobj) int
DoTankShell(SHORT Weapon)
    {
    USERp u = User[Weapon];
    short i;

    for (i = 0; i < 4; i++)
        {
        u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

        MissileHitDiveArea(Weapon);

        if (u->ret)
            {
            if (WeaponMoveHit(Weapon))
                {
                SpawnTankShellExp(Weapon);
                //SetExpQuake(exp);
                KillSprite(Weapon);
                return (TRUE);
                }
            }
        }

    return(FALSE);
    }

int
DoTracerStart(SHORT Weapon)
    {
    USERp u = User[Weapon];

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            KillSprite(Weapon);
            return (TRUE);
            }
        }

    return(FALSE);
    }

UNIT_CODE(sobj) int
DoLaser(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp np;
    USERp nu;
    short new;
    short spawn_count = 0;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    while (TRUE)
        {
        u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

        MissileHitDiveArea(Weapon);

        if (u->ret)
            {
            if (WeaponMoveHit(Weapon))
                {
                SpawnBoltExp(Weapon);
                KillSprite((short) Weapon);
                return (TRUE);
                }
            }

        spawn_count++;
        if (spawn_count < 256)
            {
            new = SpawnSprite(STAT_MISSILE, PUFF, s_LaserPuff, sp->sectnum,
                sp->x, sp->y, sp->z, sp->ang, 0);
            np = &sprite[new];
            nu = User[new];

            np->shade = -40;
            np->xrepeat = 16;
            np->yrepeat = 16;
            np->pal = nu->spal = PALETTE_RED_LIGHTING;

            SET(np->cstat, CSTAT_SPRITE_YCENTER);
            RESET(np->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

            nu->xchange = nu->ychange = nu->zchange = 0;
            }
        }
    }

int
DoLaserStart(SHORT Weapon)
    {
    USERp u = User[Weapon];

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnBoltExp(Weapon);
            KillSprite((short) Weapon);
            return (TRUE);
            }
        }

    return(0);
    }

int
DoRail(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp np;
    USERp nu;
    short new;
    short spawn_count = 0;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    while (TRUE)
        {
        u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

        MissileHitDiveArea(Weapon);

        if (u->ret)
            {
            if (WeaponMoveHit(Weapon) && u->ret)
                {
                if (TEST(u->ret, HIT_MASK) == HIT_SPRITE)
                    {
                    short hitsprite;
                    hitsprite = NORM_SPRITE(u->ret);

                    if (TEST(sprite[hitsprite].extra, SPRX_PLAYER_OR_ENEMY))
                        {
                        short cstat_save = sprite[hitsprite].cstat;

                        RESET(sprite[hitsprite].cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN|CSTAT_SPRITE_BLOCK_MISSILE);
                        DoRail(Weapon);
                        sprite[hitsprite].cstat = cstat_save;
                        return (TRUE);
                        }
                    else
                        {
                        SpawnTracerExp(Weapon);
                        SpawnShrapX(Weapon);
                        KillSprite((short) Weapon);
                        return (TRUE);
                        }
                    }
                else
                    {
                    SpawnTracerExp(Weapon);
                    SpawnShrapX(Weapon);
                    KillSprite((short) Weapon);
                    return (TRUE);
                    }
                }
            }

        spawn_count++;
        if (spawn_count < 128)
            {
            new = SpawnSprite(STAT_MISSILE, PUFF, &s_RailPuff[0][0], sp->sectnum,
                sp->x, sp->y, sp->z, sp->ang, 20);

            np = &sprite[new];
            nu = User[new];

            np->xvel += (RANDOM_RANGE(140)-RANDOM_RANGE(140));
            np->yvel += (RANDOM_RANGE(140)-RANDOM_RANGE(140));
            np->zvel += (RANDOM_RANGE(140)-RANDOM_RANGE(140));

            nu->RotNum = 5;
            NewStateGroup(new, sg_RailPuff);

            np->shade = -40;
            np->xrepeat = 10;
            np->yrepeat = 10;
            nu->ox = u->ox;
            nu->oy = u->oy;
            nu->oz = u->oz;
            SET(np->cstat, CSTAT_SPRITE_YCENTER);
            RESET(np->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

            nu->xchange = u->xchange;
            nu->ychange = u->ychange;
            nu->zchange = u->zchange;

            ScaleSpriteVector(new, 1500);

            if (TEST(u->Flags, SPR_UNDERWATER))
                SET(nu->Flags, SPR_UNDERWATER);
            }
        }
    }

int
DoRailStart(SHORT Weapon)
    {
    USERp u = User[Weapon];

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnTracerExp(Weapon);
            SpawnShrapX(Weapon);
            KillSprite((short) Weapon);
            return (TRUE);
            }
        }

    return(0);
    }

int
DoRocket(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    int dist,a,b,c;


    if ((u->FlagOwner -= ACTORMOVETICS)<=0 && u->spal == 20)
        {
        DISTANCE(sp->x, sp->y, u->tgt_sp->x, u->tgt_sp->y, dist, a, b, c);
        u->FlagOwner = dist>>6;
        // Special warn sound attached to each seeker spawned
        PlaySound(DIGI_MINEBEEP,&sp->x,&sp->y,&sp->z,v3df_follow);
        }

    if (TEST(u->Flags, SPR_FIND_PLAYER))
        {
        //MissileSeek(Weapon, 10, 768, 3, 48, 6);
        VectorMissileSeek(Weapon, 30, 16, 128, 768);
        }

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    //DoDamageTest(Weapon);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (TRUE);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon) && u->ret)
            {
            if(u->ID == BOLT_THINMAN_R4)
                {
                SpawnBunnyExp(Weapon);
                } else
            if(u->Radius == NUKE_RADIUS)
                SpawnNuclearExp(Weapon);
            else
                SpawnBoltExp(Weapon);

            KillSprite((short) Weapon);
            return (TRUE);
            }
        }

    if (!u->Counter)
        {
        SPRITEp np;
        USERp nu;
        short new;

        new = SpawnSprite(STAT_MISSILE, PUFF, s_Puff, sp->sectnum,
            u->ox, u->oy, u->oz, sp->ang, 100);

        np = &sprite[new];
        nu = User[new];

        SetOwner(Weapon, new);
        np->shade = -40;
        np->xrepeat = 40;
        np->yrepeat = 40;
        nu->ox = u->ox;
        nu->oy = u->oy;
        nu->oz = u->oz;
        SET(np->cstat, CSTAT_SPRITE_YCENTER);
        RESET(np->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

        nu->xchange = u->xchange;
        nu->ychange = u->ychange;
        nu->zchange = u->zchange;

        ScaleSpriteVector(new, 20000);

        //nu->zchange -= Z(8);

        if (TEST(u->Flags, SPR_UNDERWATER))
            SET(nu->Flags, SPR_UNDERWATER);
        }

    return (FALSE);
    }

UNIT_CODE(sobj) int
DoMicroMini(SHORT Weapon)
    {
    USERp u = User[Weapon];
    short i;

    for (i = 0; i < 3; i++)
        {
        u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

        MissileHitDiveArea(Weapon);

        if (u->ret)
            {
            if (WeaponMoveHit(Weapon))
                {
                SpawnMicroExp(Weapon);
                KillSprite((short) Weapon);
                return (TRUE);
                }
            }
        }

    return(FALSE);
    }

UNIT_CODE(sobj) int
SpawnExtraMicroMini(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp wp;
    USERp wu;
    short w;

    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Micro[0][0], sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, sp->xvel);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(sp->owner, w);
    wp->yrepeat = wp->xrepeat = sp->xrepeat;
    //wp->xrepeat = 64;
    wp->shade = sp->shade;
    wp->clipdist = sp->clipdist;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_MicroMini[0]);
    wu->WeaponNum = u->WeaponNum;
    wu->Radius = u->Radius;
    wu->ceiling_dist = u->ceiling_dist;
    wu->floor_dist = u->floor_dist;
    wp->cstat = sp->cstat;

    wp->ang = NORM_ANGLE(wp->ang + RANDOM_RANGE(64) - 32);
    wp->zvel = sp->zvel;
    wp->zvel += RANDOM_RANGE(Z(16)) - Z(8);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;
    return(0);
    }

UNIT_CODE(sobj) int
DoMicro(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    short new;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    //DoDamageTest(Weapon);

    if (!u->Counter)
        {
        SPRITEp np;
        USERp nu;

        new = SpawnSprite(STAT_MISSILE, PUFF, s_Puff, sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 100);

        np = &sprite[new];
        nu = User[new];

        SetOwner(sp->owner, new);
        np->shade = -40;
        np->xrepeat = 20;
        np->yrepeat = 20;
        nu->ox = u->ox;
        nu->oy = u->oy;
        nu->oz = u->oz;
        np->zvel = sp->zvel;
        SET(np->cstat, CSTAT_SPRITE_YCENTER);
        RESET(np->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

        nu->xchange = u->xchange;
        nu->ychange = u->ychange;
        nu->zchange = u->zchange;

        ScaleSpriteVector(new, 20000);

        if (TEST(u->Flags, SPR_UNDERWATER))
            SET(nu->Flags, SPR_UNDERWATER);

        // last smoke
        if ((u->WaitTics -= MISSILEMOVETICS) <= 0)
            {
            setspritez(new,np->x,np->y,np->z);
            NewStateGroup(Weapon, &sg_MicroMini[0]);
            sp->xrepeat = sp->yrepeat = 10;
            RESET(sp->cstat, CSTAT_SPRITE_INVISIBLE);
            SpawnExtraMicroMini(Weapon);
            return(TRUE);
            }
        }


    // hit something
    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnMicroExp(Weapon);
            KillSprite(Weapon);
            return (TRUE);
            }
        }

    return (FALSE);
    }

int
DoUziBullet(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    LONG dax, day, daz;
    int sx,sy;
    short i;

    // call move_sprite twice for each movement
    // otherwize the moves are in too big an increment
    for (i = 0; i < 2; i++)
        {
        dax = MOVEx((sp->xvel >> 1), sp->ang);
        day = MOVEy((sp->xvel >> 1), sp->ang);
        daz = sp->zvel >> 1;

        sx = sp->x;
        sy = sp->y;
        u->ret = move_missile(Weapon, dax, day, daz, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);
        u->Dist += Distance(sx, sy, sp->x, sp->y);

        MissileHitDiveArea(Weapon);

        if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 128)
            SpawnBubble(Weapon);

        if (u->ret)
            {
            SPRITEp wp;
            short j;

            WeaponMoveHit(Weapon);

            j = SpawnSprite(STAT_MISSILE, UZI_SMOKE, s_UziSmoke, sp->sectnum, sp->x, sp->y, sp->z, sp->ang, 0);
            wp = &sprite[j];
            wp->shade = -40;
            wp->xrepeat = UZI_SMOKE_REPEAT;
            wp->yrepeat = UZI_SMOKE_REPEAT;
            SetOwner(sp->owner, j);
            wp->ang = sp->ang;
            wp->clipdist = 128 >> 2;
            SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);

            if (!TEST(u->Flags, SPR_UNDERWATER))
                {
                j = SpawnSprite(STAT_MISSILE, UZI_SPARK, s_UziSpark, wp->sectnum, wp->x, wp->y, wp->z, 0, 0);
                wp = &sprite[j];
                wp->shade = -40;
                wp->xrepeat = UZI_SPARK_REPEAT;
                wp->yrepeat = UZI_SPARK_REPEAT;
                //wp->owner = sp->owner;
                SetOwner(sp->owner, j);
                wp->ang = sp->ang;
                SET(wp->cstat, CSTAT_SPRITE_YCENTER);
                }

            KillSprite(Weapon);

            return (TRUE);
            }
        else
        if (u->Dist > 8000)
            {
            KillSprite((short) Weapon);
            return(0);
            }
        }

    return (FALSE);
    }


int
DoBoltSeeker(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    LONG dax, day, daz;

    MissileSeek(Weapon, 30, 768, 4, 48, 6);
    DoBlurExtend(Weapon, 0, 4);

    dax = MOVEx(sp->xvel, sp->ang);
    day = MOVEy(sp->xvel, sp->ang);
    daz = sp->zvel;

    u->ret = move_missile(Weapon, dax, day, daz, CEILING_DIST, FLOOR_DIST, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);
    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);
    //DoDamageTest(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnBoltExp(Weapon);
            KillSprite((short) Weapon);
            return (TRUE);
            }
        }


    return (FALSE);
    }

int
DoBoltShrapnel(SHORT Weapon)
    {
    (void)Weapon;
    return(0);
    }

int
DoBoltFatMan(SHORT Weapon)
    {
    (void)Weapon;
    return(0);
    }

UNIT_CODE(ai_skel) int
DoElectro(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    LONG dax, day, daz;

    DoBlurExtend(Weapon, 0, 4);

    // only seek on Electro's after a hit on an actor
    if (u->Counter > 0)
        MissileSeek(Weapon, 30, 512, 3, 52, 2);

    dax = MOVEx(sp->xvel, sp->ang);
    day = MOVEy(sp->xvel, sp->ang);
    daz = sp->zvel;

    u->ret = move_missile(Weapon, dax, day, daz, CEILING_DIST, FLOOR_DIST, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);
    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);
    //DoDamageTest(Weapon);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (TRUE);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            switch (TEST(u->ret, HIT_MASK))
                {
                case HIT_SPRITE:
                    {
                    SPRITEp hsp = &sprite[NORM_SPRITE(u->ret)];
                    USERp hu = User[NORM_SPRITE(u->ret)];

                    if (!TEST(hsp->extra, SPRX_PLAYER_OR_ENEMY) || hu->ID == SKULL_R0 || hu->ID == BETTY_R0)
                        SpawnShrap(Weapon, -1);
                    break;
                    }

                default:
                    SpawnShrap(Weapon, -1);
                    break;
                }

            //SpawnShrap(Weapon, -1);
            KillSprite(Weapon);
            return (TRUE);
            }
        }

    return (FALSE);
    }

UNIT_CODE(ai_lava) int
DoLavaBoulder(SHORT Weapon)
    {
    USERp u = User[Weapon];

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);
    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);
    //DoDamageTest(Weapon);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (TRUE);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnShrap(Weapon, -1);
            KillSprite(Weapon);
            return (TRUE);
            }
        }

    return (FALSE);
    }

int
DoSpear(SHORT Weapon)
    {
    USERp u = User[Weapon];

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    //DoDamageTest(Weapon);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (TRUE);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            //SpawnShrap(Weapon, -1);
            KillSprite(Weapon);
            return (TRUE);
            }
        }

    return (FALSE);
    }

UNIT_CODE(ai_coolie) int SpawnCoolieExp(short SpriteNum)
    {
    USERp u = User[SpriteNum], eu;
    SPRITEp sp = &sprite[SpriteNum];
    extern STATE s_BasicExp[];

    short explosion;
    SPRITEp exp;
    int zh,nx,ny;

    ASSERT(u);

    u->Counter = RANDOM_RANGE(120);  // This is the wait til birth time!

    zh = sp->z - SPRITEp_SIZE_Z(sp) + DIV4(SPRITEp_SIZE_Z(sp));
    nx = sp->x + MOVEx(64, sp->ang+1024);
    ny = sp->y + MOVEy(64, sp->ang+1024);

    PlaySound(DIGI_COOLIEEXPLODE, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, BOLT_EXP, s_BoltExp, sp->sectnum,
        nx, ny, zh, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(SpriteNum, explosion);
    exp->shade = -40;
    exp->pal = eu->spal = u->spal;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    eu->Radius = DamageData[DMG_BOLT_EXP].radius;

    DoExpDamageTest(explosion);

    return(explosion);
    }


int
SpawnBasicExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_MEDIUMEXP, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, BASIC_EXP, s_BasicExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->xrepeat = 24;
    exp->yrepeat = 24;
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->pal = eu->spal = u->spal;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_BASIC_EXP].radius;

    //
    // All this stuff assures that explosions do not go into floors &
    // ceilings
    //

    SpawnExpZadjust(Weapon, exp, Z(15), Z(15));
    DoExpDamageTest(explosion);
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    return(explosion);
    }

int
SpawnFireballFlames(SHORT SpriteNum, SHORT enemy)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    SPRITEp ep = &sprite[enemy];
    USERp eu = NULL;
    SPRITEp np;
    USERp nu;
    short new;

    if (TEST(u->Flags, SPR_UNDERWATER))
        return(-1);

    if (enemy >= 0)
        {
        eu = User[enemy];

        // test for already burned
        if (TEST(ep->extra, SPRX_BURNABLE) && ep->shade > 40)
            return(-1);

        if (!eu)
            {
            ASSERT(TRUE == FALSE);
            }

        if (eu->flame >= 0)
            {
            int sizez = SPRITEp_SIZE_Z(ep) + DIV4(SPRITEp_SIZE_Z(ep));
            np = &sprite[eu->flame];
            nu = User[eu->flame];

            if (TEST(ep->extra, SPRX_BURNABLE))
                return(eu->flame);

            if (nu->Counter >= SPRITEp_SIZE_Z_2_YREPEAT(np, sizez))
                {
                // keep flame only slightly bigger than the enemy itself
                nu->Counter = SPRITEp_SIZE_Z_2_YREPEAT(np, sizez);
                }
            else
                {
                //increase max size
                nu->Counter += SPRITEp_SIZE_Z_2_YREPEAT(np, 8<<8);
                }

            // Counter is max size
            if (nu->Counter >= 230)
                {
                // this is far too big
                nu->Counter = 230;
                }

            if (nu->WaitTics < 2*120)
                nu->WaitTics = 2*120;  // allow it to grow again

            return(eu->flame);
            }
        else
            {
            if (eu->PlayerP)
                {
                void SpawnOnFire(PLAYERp pp);
                //SpawnOnFire(eu->PlayerP);  //Nobody likes the panel fire
                }
            }
        }

    new = SpawnSprite(STAT_MISSILE, FIREBALL_FLAMES, s_FireballFlames, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    np = &sprite[new];
    nu = User[new];

    np->hitag = LUMINOUS; //Always full brightness

    if (enemy >= 0)
        eu->flame = new;

    np->xrepeat = 16;
    np->yrepeat = 16;
    if (enemy >= 0)
        {
        // large flame for trees and such
        if (TEST(ep->extra, SPRX_BURNABLE))
            {
            int sizez = SPRITEp_SIZE_Z(ep) + DIV4(SPRITEp_SIZE_Z(ep));
            nu->Counter = SPRITEp_SIZE_Z_2_YREPEAT(np, sizez);
            }
        else
            {
            nu->Counter = SPRITEp_SIZE_Z_2_YREPEAT(np, SPRITEp_SIZE_Z(ep)>>1);
            }
        }
    else
        {
        nu->Counter = 48; // max flame size
        }

    SetOwner(sp->owner, new);
    np->shade = -40;
    np->pal = nu->spal = u->spal;
    SET(np->cstat, CSTAT_SPRITE_YCENTER);
    RESET(np->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    //nu->Radius = DamageData[DMG_FIREBALL_FLAMES].radius;
    nu->Radius = 200;

    if (enemy >= 0)
        {
        SetAttach(enemy, new);
        }
    else
        {
        if (TestDontStickSector(np->sectnum))
            {
            KillSprite(new);
            return(-1);
            }

        nu->floor_dist = nu->ceiling_dist = 0;

        DoFindGround(new);
        nu->jump_speed = 0;
        DoBeginJump(new);
        }

    PlaySound(DIGI_FIRE1,&np->x,&np->y,&np->z,v3df_dontpan|v3df_doppler);
    Set3DSoundOwner(new);

    return(new);
    }


int
SpawnBreakFlames(SHORT SpriteNum, SHORT enemy)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    SPRITEp np;
    USERp nu;
    short new;

    (void)enemy;

    new = SpawnSprite(STAT_MISSILE, FIREBALL_FLAMES+1, s_BreakFlames, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    np = &sprite[new];
    nu = User[new];

    np->hitag = LUMINOUS; //Always full brightness

    np->xrepeat = 16;
    np->yrepeat = 16;
    nu->Counter = 48; // max flame size

    //SetOwner(sp->owner, new);
    np->shade = -40;
    if (u)
        np->pal = nu->spal = u->spal;
    SET(np->cstat, CSTAT_SPRITE_YCENTER);
    RESET(np->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    nu->Radius = 200;

    nu->floor_dist = nu->ceiling_dist = 0;

    DoFindGround(new);
    nu->jump_speed = 0;
    DoBeginJump(new);

    PlaySound(DIGI_FIRE1,&np->x,&np->y,&np->z,v3df_dontpan|v3df_doppler);
    Set3DSoundOwner(new);

    return(new);
    }


int
SpawnBreakStaticFlames(SHORT SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    SPRITEp np;
    USERp nu;
    short new;

    new = SpawnSprite(STAT_STATIC_FIRE, FIREBALL_FLAMES, NULL, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    np = &sprite[new];
    nu = User[new];

    if (RANDOM_RANGE(1000) > 500)
        np->picnum = 3143;
    else
        np->picnum = 3157;

    np->hitag = LUMINOUS; //Always full brightness

    //np->xrepeat = 64;
    //np->yrepeat = 64;
    np->xrepeat = 32;
    np->yrepeat = 32;
    //nu->Counter = 48; // max flame size

    //SetOwner(sp->owner, new);
    np->shade = -40;
    np->pal = nu->spal = u->spal;
    //SET(np->cstat, CSTAT_SPRITE_YCENTER);
    RESET(np->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    nu->Radius = 200;

    nu->floor_dist = nu->ceiling_dist = 0;

    np->z = getflorzofslope(np->sectnum,np->x,np->y);

    //DoFindGround(new);
    //nu->jump_speed = 0;
    //DoBeginJump(new);

    PlaySound(DIGI_FIRE1,&np->x,&np->y,&np->z,v3df_dontpan|v3df_doppler);
    Set3DSoundOwner(new);

    return(new);
    }


int
SpawnFireballExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_SMALLEXP, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, FIREBALL_EXP, s_FireballExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->xrepeat = 52;
    exp->yrepeat = 52;
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->pal = eu->spal = u->spal;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    SET(eu->Flags, TEST(u->Flags,SPR_UNDERWATER));
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    //
    // All this stuff assures that explosions do not go into floors &
    // ceilings
    //

    SpawnExpZadjust(Weapon, exp, Z(15), Z(15));

    if (RANDOM_P2(1024) < 150)
        SpawnFireballFlames(explosion,-1);
    return(explosion);
    }

int
SpawnGoroFireballExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);

    if (TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_MEDIUMEXP, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, 0, s_FireballExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->xrepeat = 16;
    exp->yrepeat = 16;
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->pal = eu->spal = u->spal;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    //
    // All this stuff assures that explosions do not go into floors &
    // ceilings
    //

    SpawnExpZadjust(Weapon, exp, Z(15), Z(15));
    return(explosion);
    }

int
SpawnBoltExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);

    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_BOLTEXPLODE, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, BOLT_EXP, s_BoltExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->xrepeat = 76;
    exp->yrepeat = 76;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_XFLIP);
    eu->Radius = DamageData[DMG_BOLT_EXP].radius;

    SpawnExpZadjust(Weapon, exp, Z(40), Z(40));

    DoExpDamageTest(explosion);

    SetExpQuake(explosion); // !JIM! made rocket launcher shake things
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    return(explosion);
    }

int
SpawnBunnyExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    ASSERT(u);

    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_BUNNYDIE3, &sp->x, &sp->y, &sp->z, v3df_none);

    u->ID = BOLT_EXP; // Change id
    InitBloodSpray(Weapon,TRUE,-1);
    InitBloodSpray(Weapon,TRUE,-1);
    InitBloodSpray(Weapon,TRUE,-1);
    DoExpDamageTest(Weapon);

    return(0);
    }

UNIT_CODE(sobj) int
SpawnTankShellExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);

    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_BOLTEXPLODE, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, TANK_SHELL_EXP, s_TankShellExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->xrepeat = 64+32;
    exp->yrepeat = 64+32;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_XFLIP);
    eu->Radius = DamageData[DMG_TANK_SHELL_EXP].radius;

    SpawnExpZadjust(Weapon, exp, Z(40), Z(40));
    DoExpDamageTest(explosion);
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    return(explosion);
    }


int
SpawnNuclearSecondaryExp(SHORT Weapon, short ang)
    {
    SPRITEp sp = &sprite[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    explosion = SpawnSprite(STAT_MISSILE, GRENADE_EXP, s_GrenadeExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 512);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -128;
    exp->xrepeat = 218;
    exp->yrepeat = 152;
    exp->clipdist = sp->clipdist;
    eu->ceiling_dist = Z(16);
    eu->floor_dist = Z(16);
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    //ang = RANDOM_P2(2048);
    vel = (2048+128) + RANDOM_RANGE(2048);
    eu->xchange = MOVEx(vel, ang);
    eu->ychange = MOVEy(vel, ang);
    eu->Radius = 200; // was NUKE_RADIUS
    eu->ret = move_missile(explosion, eu->xchange, eu->ychange, 0,
        eu->ceiling_dist, eu->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    if (FindDistance3D(exp->x - sp->x, exp->y - sp->y, (exp->z - sp->z)>>4) < 1024)
        {
        KillSprite(explosion);
        return(-1);
        }

    SpawnExpZadjust(Weapon, exp, Z(50), Z(10));

    InitChemBomb(explosion);

    return(explosion);
    }

int
SpawnNuclearExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion,ang=0;
    PLAYERp pp = NULL;
    short rnd_rng;

    ASSERT(u);
    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_NUCLEAREXP, &sp->x, &sp->y, &sp->z, v3df_dontpan | v3df_doppler);

    if(sp->owner)
        {
        pp = User[sp->owner]->PlayerP;
        rnd_rng = RANDOM_RANGE(1000);

        if(rnd_rng > 990)
            PlayerSound(DIGI_LIKEHIROSHIMA,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
        else
        if(rnd_rng > 980)
            PlayerSound(DIGI_LIKENAGASAKI,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
        else
        if(rnd_rng > 970)
            PlayerSound(DIGI_LIKEPEARL,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
        }

    // Spawn big mushroom cloud
    explosion = SpawnSprite(STAT_MISSILE, MUSHROOM_CLOUD, s_NukeMushroom, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -128;
    exp->xrepeat = 255;
    exp->yrepeat = 255;
    exp->clipdist = sp->clipdist;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->spal = exp->pal = PALETTE_PLAYER1;  // Set nuke puff to gray

    InitChemBomb(explosion);


    // Do central explosion
    explosion = SpawnSprite(STAT_MISSILE, MUSHROOM_CLOUD, s_GrenadeExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    SetOwner(sp->owner, explosion);
    exp->shade = -128;
    exp->xrepeat = 218;
    exp->yrepeat = 152;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_XFLIP);

    eu->Radius = NUKE_RADIUS;

    SpawnExpZadjust(Weapon, exp, Z(30), Z(30));

    DoExpDamageTest(explosion);

    // Nuclear effects
    SetNuclearQuake(explosion);

//  if (pp->NightVision)
//      {
//      SetFadeAmt(pp, -300, 1); // Idiot had night vision on in nuke flash
//      PlayerUpdateHealth(pp,-25);  // Just burned your eyes out of their sockets!
//      }
//    else
        SetFadeAmt(pp, -80, 1); // Nuclear flash

    // Secondary blasts
    ang = RANDOM_P2(2048);
    SpawnNuclearSecondaryExp(explosion, ang);
    ang = ang + 512 + RANDOM_P2(256);
    SpawnNuclearSecondaryExp(explosion, ang);
    ang = ang + 512 + RANDOM_P2(256);
    SpawnNuclearSecondaryExp(explosion, ang);
    ang = ang + 512 + RANDOM_P2(256);
    SpawnNuclearSecondaryExp(explosion, ang);

    return(explosion);
    }

int
SpawnTracerExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);
    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    if(u->ID == BOLT_THINMAN_R1)
        explosion = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R1, s_TracerExp, sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 0);
    else
        explosion = SpawnSprite(STAT_MISSILE, TRACER_EXP, s_TracerExp, sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 0);

    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->xrepeat = 4;
    exp->yrepeat = 4;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_XFLIP);

    if(u->ID == BOLT_THINMAN_R1)
    {
        eu->Radius = DamageData[DMG_BASIC_EXP].radius;
        DoExpDamageTest(explosion);
    }else
        eu->Radius = DamageData[DMG_BOLT_EXP].radius;


    return(explosion);
    }

UNIT_CODE(sobj) int
SpawnMicroExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);
    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

//    PlaySound(DIGI_MISSLEXP, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, MICRO_EXP, s_MicroExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->xrepeat = 32;
    exp->yrepeat = 32;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_XFLIP);
    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_YFLIP);
    eu->Radius = DamageData[DMG_BOLT_EXP].radius;

    //
    // All this stuff assures that explosions do not go into floors &
    // ceilings
    //

    SpawnExpZadjust(Weapon, exp, Z(20), Z(20));
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    return(explosion);
    }

UNIT_CODE(sobj) int
AddSpriteToSectorObject(short SpriteNum, SECTOR_OBJECTp sop)
    {
    SPRITEp sp = &sprite[SpriteNum];
    // b64: a light gets the USER it had (light.h)
    USERp u = LightRec(SpriteNum) ? LightUser(SpriteNum) : User[SpriteNum];
    unsigned sn;

    // make sure it has a user
    if (!u)
        {
        u = SpawnUser(SpriteNum, 0, NULL);
        }

    // find a free place on this list
    for (sn = 0; sn < SIZ(sop->sp_num); sn++)
        {
        if (sop->sp_num[sn] == -1)
            break;
        }

    ASSERT(sn < SIZ(sop->sp_num) - 1);
    sop->sp_num[sn] = SpriteNum;

    SET(u->Flags, SPR_ON_SO_SECTOR|SPR_SO_ATTACHED);

    u->sx = sop->xmid - sp->x;
    u->sy = sop->ymid - sp->y;
    u->sz = sector[sop->mid_sector].floorz - sp->z;

    u->sang = sp->ang;
    return(0);
    }

UNIT_CODE(sobj) int
SpawnBigGunFlames(SHORT Weapon, SHORT Operator, SECTOR_OBJECTp sop)
    {
    SPRITEp sp;
    USERp u;
    SPRITEp exp;
    USERp eu;
    short explosion;
    unsigned sn;
    BOOL smallflames = FALSE;

    if (Weapon < 0)
        {
        Weapon  = abs(Weapon);
        smallflames = TRUE;
        }

    sp = &sprite[Weapon];
    u = User[Weapon];

    explosion = SpawnSprite(STAT_MISSILE, MICRO_EXP, s_BigGunFlame, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(Operator, explosion);
    exp->shade = -40;
    if (smallflames)
        {
        exp->xrepeat = 12;
        exp->yrepeat = 12;
        } else
        {
        exp->xrepeat = 34;
        exp->yrepeat = 34;
        }
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_XFLIP);
    if (RANDOM_P2(1024) > 512)
        SET(exp->cstat, CSTAT_SPRITE_YFLIP);

    // place all sprites on list
    for (sn = 0; sn < SIZ(sop->sp_num); sn++)
        {
        if (sop->sp_num[sn] == -1)
            break;
        }

    ASSERT(sn < SIZ(sop->sp_num) - 1);
    sop->sp_num[sn] = explosion;

    // Place sprite exactly where shoot point is
    //exp->x = eu->ox = sop->xmid - u->sx;
    //exp->y = eu->oy = sop->ymid - u->sy;

    SET(eu->Flags, TEST(u->Flags, SPR_ON_SO_SECTOR|SPR_SO_ATTACHED));

    if (TEST(u->Flags, SPR_ON_SO_SECTOR))
        {
        // move with sector its on
        exp->z = eu->oz = sector[sp->sectnum].floorz - u->sz;
        }
    else
        {
        // move with the mid sector
        exp->z = eu->oz = sector[sop->mid_sector].floorz - u->sz;
        }

    eu->sx = u->sx;
    eu->sy = u->sy;
    eu->sz = u->sz;

    return(explosion);
    }

int
SpawnGrenadeSecondaryExp(SHORT Weapon, short ang)
    {
    SPRITEp sp = &sprite[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;
    int vel;


    explosion = SpawnSprite(STAT_MISSILE, GRENADE_EXP, s_GrenadeSmallExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 1024);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->xrepeat = 32;
    exp->yrepeat = 32;
    exp->clipdist = sp->clipdist;
    eu->ceiling_dist = Z(16);
    eu->floor_dist = Z(16);
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    //ang = RANDOM_P2(2048);
    vel = (1024+512) + RANDOM_RANGE(1024);
    eu->xchange = MOVEx(vel, ang);
    eu->ychange = MOVEy(vel, ang);

    eu->ret = move_missile(explosion, eu->xchange, eu->ychange, 0,
        eu->ceiling_dist, eu->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    if (FindDistance3D(exp->x - sp->x, exp->y - sp->y, (exp->z - sp->z)>>4) < 1024)
        {
        KillSprite(explosion);
        return(-1);
        }

    SpawnExpZadjust(Weapon, exp, Z(50), Z(10));

    eu->ox = exp->x;
    eu->oy = exp->y;
    eu->oz = exp->z;

    return(explosion);
    }

int
SpawnGrenadeSmallExp(SHORT Weapon)
    {
    short ang;

    ang = RANDOM_P2(2048);
    SpawnGrenadeSecondaryExp(Weapon, ang);
    return(0);
    }

int
SpawnGrenadeExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;
    ANIMATOR InitMineShrap;
    int dx,dy,dz;

    ASSERT(u);
    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_30MMEXPLODE, &sp->x, &sp->y, &sp->z, v3df_none);

    if(RANDOM_RANGE(1000) > 990)
        {
        if (sp->owner >= 0 && User[sp->owner] && User[sp->owner]->PlayerP)
            {
            PLAYERp pp = User[sp->owner]->PlayerP;
            PlayerSound(DIGI_LIKEFIREWORKS,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
            }
        }

    dx = sp->x;
    dy = sp->y;
    dz = sp->z;

    if (u->ID == ZILLA_RUN_R0)
        {
        dx += RANDOM_RANGE(1000)-RANDOM_RANGE(1000);
        dy += RANDOM_RANGE(1000)-RANDOM_RANGE(1000);
        dz = SPRITEp_MID(sp) + RANDOM_RANGE(1000)-RANDOM_RANGE(1000);
        }

    explosion = SpawnSprite(STAT_MISSILE, GRENADE_EXP, s_GrenadeExp, sp->sectnum,
        dx, dy, dz, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->xrepeat = 64 + 32;
    exp->yrepeat = 64 + 32;
    exp->clipdist = sp->clipdist;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_GRENADE_EXP].radius;

    //
    // All this stuff assures that explosions do not go into floors &
    // ceilings
    //

    SpawnExpZadjust(Weapon, exp, Z(100), Z(30));

    DoExpDamageTest(explosion);
    //InitMineShrap(explosion);

    SetExpQuake(explosion);
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 0);

    #if 0
    short ang = RANDOM_P2(2048);
    SpawnGrenadeSecondaryExp(explosion, ang);
    ang = ang + 512 + RANDOM_P2(256);
    SpawnGrenadeSecondaryExp(explosion, ang);
    ang = ang + 512 + RANDOM_P2(256);
    SpawnGrenadeSecondaryExp(explosion, ang);
    ang = ang + 512 + RANDOM_P2(256);
    SpawnGrenadeSecondaryExp(explosion, ang);
    #endif

    return(explosion);
    }

void SpawnExpZadjust(short Weapon, SPRITEp exp, int upper_zsize, int lower_zsize)
    {
    USERp u = User[Weapon];
    USERp eu = User[exp - sprite];
    int tos_z, bos_z;

    ASSERT(eu);

    if (u)
        {
        tos_z = exp->z - upper_zsize;
        bos_z = exp->z + lower_zsize;

        if (tos_z <= u->hiz + Z(4))
            {
            exp->z = u->hiz + upper_zsize;
            SET(exp->cstat, CSTAT_SPRITE_YFLIP);
            }
        else
        if (bos_z > u->loz)
            {
            exp->z = u->loz - lower_zsize;
            }
        }
    else
        {
        int cz,fz;

        getzsofslope(exp->sectnum, exp->x, exp->y, &cz, &fz);

        tos_z = exp->z - upper_zsize;
        bos_z = exp->z + lower_zsize;

        if (tos_z <= cz + Z(4))
            {
            exp->z = cz + upper_zsize;
            SET(exp->cstat, CSTAT_SPRITE_YFLIP);
            }
        else
        if (bos_z > fz)
            {
            exp->z = fz - lower_zsize;
            }
        }

    eu->oz = exp->z;
    }
int
SpawnMineExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);
    if (u && TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    change_sprite_stat(Weapon, STAT_MISSILE);

    PlaySound(DIGI_MINEBLOW, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, MINE_EXP, s_MineExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    SetOwner(sp->owner, explosion);
    exp->shade = -40;
    exp->xrepeat = 64 + 44;
    exp->yrepeat = 64 + 44;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_MINE_EXP].radius;

    //
    // All this stuff assures that explosions do not go into floors &
    // ceilings
    //

    SpawnExpZadjust(Weapon, exp, Z(100), Z(20));
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    SetExpQuake(explosion);

    //DoExpDamageTest(explosion);

    return(explosion);
    }


int
InitMineShrap(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    SPRITEp wp;
    short ang, w, i;
    short hitsect, hitwall, hitsprite;
    int hitx, hity, hitz, daz;

    for (i = 0; i < 18; i++)
        {
        ang = RANDOM_P2(2048);
        daz = Z(RANDOM_P2(48))<<3;
        daz -= DIV2(Z(48)<<3);

        FAFhitscan(sp->x, sp->y, sp->z - Z(30), sp->sectnum,   // Start position
            sintable[NORM_ANGLE(ang + 512)],        // X vector of 3D ang
            sintable[NORM_ANGLE(ang)],              // Y vector of 3D ang
            daz,                                    // Z vector of 3D ang
            &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

        if (hitsect < 0)
            continue;


        // check to see what you hit
        if (hitsprite < 0 && hitwall < 0)
            {
            }

        #define MINE_SHRAP_DIST_MAX 20000
        if (Distance(hitx, hity, sp->x, sp->y) > MINE_SHRAP_DIST_MAX)
            continue;

        w = SpawnSprite(STAT_MISSILE, MINE_SHRAP, s_MineSpark, hitsect, hitx, hity, hitz, ang, 0);
        wp = &sprite[w];
        wp->shade = -40;
        wp->hitag = LUMINOUS; //Always full brightness
        SetOwner(sp->owner, w);
        SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);

        wp->clipdist = 32 >> 2;

        HitscanSpriteAdjust(w, hitwall);
        }

    return (0);
    }

int DoMineExp(short SpriteNum)
    {
    DoExpDamageTest(SpriteNum);
    //InitMineShrap(SpriteNum);

    return(0);
    }

int
DoSectorExp(SHORT SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    sp->x += u->xchange;
    sp->y += u->ychange;

    return(0);
    }

int
SpawnSectorExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);
    if (TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    PlaySound(DIGI_30MMEXPLODE, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, GRENADE_EXP, s_SectorExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->owner = -1;
    exp->shade = -40;
    exp->xrepeat = 90; // was 40,40
    exp->yrepeat = 90;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_SECTOR_EXP].radius;

    DoExpDamageTest(explosion);
    SetExpQuake(explosion);
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    return(explosion);
    }

// called from SpawnShrap
int
SpawnLargeExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    PlaySound(DIGI_30MMEXPLODE, &sp->x, &sp->y, &sp->z, v3df_none);

    explosion = SpawnSprite(STAT_MISSILE, GRENADE_EXP, s_SectorExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->owner = -1;
    exp->shade = -40;
    exp->xrepeat = 90; // was 40,40
    exp->yrepeat = 90;
    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_SECTOR_EXP].radius;

    SpawnExpZadjust(Weapon, exp, Z(50), Z(50));

    // Should not cause other sectors to explode
    DoExpDamageTest(explosion);
    SetExpQuake(explosion);
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    return(explosion);
    }

int
SpawnMeteorExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);
    if (TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    if (u->spal == 25)    // Serp ball
        {
        explosion = SpawnSprite(STAT_MISSILE, METEOR_EXP, s_TeleportEffect2, sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 0);
        } else
        {
        PlaySound(DIGI_MEDIUMEXP, &sp->x, &sp->y, &sp->z, v3df_none);
        explosion = SpawnSprite(STAT_MISSILE, METEOR_EXP, s_MeteorExp, sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 0);
        }

    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->owner = -1;
    exp->shade = -40;
    if (sp->yrepeat < 64)
        {
        // small
        exp->xrepeat = 64;
        exp->yrepeat = 64;
        }
    else
        {
        // large - boss
        exp->xrepeat = 80;
        exp->yrepeat = 80;
        }

    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_BASIC_EXP].radius;

    return(explosion);
    }

int
SpawnLittleExp(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    PlaySound(DIGI_HEADSHOTHIT, &sp->x, &sp->y, &sp->z, v3df_none);
    explosion = SpawnSprite(STAT_MISSILE, BOLT_EXP, s_SectorExp, sp->sectnum,
        sp->x, sp->y, sp->z, sp->ang, 0);
    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->owner = -1;
    exp->shade = -127;

    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_BASIC_EXP].radius;
    DoExpDamageTest(explosion);
    SpawnVis(-1, exp->sectnum, exp->x, exp->y, exp->z, 16);

    return(explosion);
    }

int
DoFireball(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    u = User[Weapon];

    ASSERT(Weapon >= 0);

    if (TEST(u->Flags, SPR_UNDERWATER))
        {
        sp->xrepeat = sp->yrepeat -= 1;
        if (sp->xrepeat <= 37)
            {
            SpawnSmokePuff(Weapon);
            KillSprite(Weapon);
            return(TRUE);
            }
        }

    #if 0
    ox = sp->x;
    oy = sp->y;
    oz = sp->z;
    os = sp->sectnum
    #endif

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    #if 0
    if (u->ret)
        {
        u->ret = 0;
        xv = u->xchange/2;
        yv = u->ychange/2;
        zv = u->zchange/2;

        u->ret = move_missile(Weapon, xv, yv, zv, Z(16), Z(16), CLIPMASK_MISSILE, MISSILEMOVETICS);
        }
    #endif

    MissileHitDiveArea(Weapon);

    if (u->ret)
        {
        char hit_burn = 0;

        if (WeaponMoveHit(Weapon))
            {
            switch (TEST(u->ret, HIT_MASK))
                {
                case HIT_SPRITE:
                    {
                    SPRITEp hsp;
                    USERp hu;

                    hsp = &sprite[NORM_SPRITE(u->ret)];
                    hu = User[NORM_SPRITE(u->ret)];

                    if (TEST(hsp->extra, SPRX_BURNABLE))
                        {
                        if (!hu)
                            hu = SpawnUser(hsp - sprite, hsp->picnum, NULL);
                        SpawnFireballFlames(Weapon, hsp - sprite);
                        hit_burn = TRUE;
                        }

                    break;
                    }
                }

            if (!hit_burn)
                {
                if (u->ID == GORO_FIREBALL)
                    SpawnGoroFireballExp(Weapon);
                else
                    SpawnFireballExp(Weapon);
                }

            KillSprite(Weapon);

            return (TRUE);
            }
        }

    return (FALSE);

    }

int
DoFindGround(SHORT SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], hsp;
    USERp u = User[SpriteNum];
    int ceilhit, florhit;
    short save_cstat;
    short bak_cstat;

    // recursive routine to find the ground - either sector or floor sprite
    // skips over enemy and other types of sprites

    save_cstat = sp->cstat;
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    FAFgetzrange(sp->x, sp->y, sp->z, sp->sectnum, &u->hiz, &ceilhit, &u->loz, &florhit, (((int) sp->clipdist) << 2) - GETZRANGE_CLIP_ADJ, CLIPMASK_PLAYER);
    sp->cstat = save_cstat;

    ASSERT(TEST(florhit, HIT_SPRITE | HIT_SECTOR));

    switch (TEST(florhit, HIT_MASK))
        {
    case HIT_SPRITE:
            {
            hsp = &sprite[NORM_SPRITE(florhit)];

            if (TEST(hsp->cstat, CSTAT_SPRITE_FLOOR))
                {
                // found a sprite floor
                u->lo_sp = hsp;
                u->lo_sectp = NULL;
                return (TRUE);
                }
            else
                {
                // reset the blocking bit of what you hit and try again -
                // recursive
                bak_cstat = hsp->cstat;
                RESET(hsp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
                DoFindGround(SpriteNum);
                hsp->cstat = bak_cstat;
                }

            return (FALSE);
            }
    case HIT_SECTOR:
            {
            u->lo_sectp = &sector[NORM_SECTOR(florhit)];
            u->lo_sp = NULL;
            return (TRUE);
            }

    default:
        ASSERT(TRUE == FALSE);
        break;
        }

    return (FALSE);
    }

int
DoFindGroundPoint(SHORT SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], hsp;
    USERp u = User[SpriteNum];
    int ceilhit, florhit;
    short save_cstat;
    short bak_cstat;

    // recursive routine to find the ground - either sector or floor sprite
    // skips over enemy and other types of sprites

    save_cstat = sp->cstat;
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    FAFgetzrangepoint(sp->x, sp->y, sp->z, sp->sectnum, &u->hiz, &ceilhit, &u->loz, &florhit);
    sp->cstat = save_cstat;

    ASSERT(TEST(florhit, HIT_SPRITE | HIT_SECTOR));

    switch (TEST(florhit, HIT_MASK))
        {
    case HIT_SPRITE:
            {
            hsp = &sprite[NORM_SPRITE(florhit)];

            if (TEST(hsp->cstat, CSTAT_SPRITE_FLOOR))
                {
                // found a sprite floor
                u->lo_sp = hsp;
                u->lo_sectp = NULL;
                return (TRUE);
                }
            else
                {
                // reset the blocking bit of what you hit and try again -
                // recursive
                bak_cstat = hsp->cstat;
                RESET(hsp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
                DoFindGroundPoint(SpriteNum);
                hsp->cstat = bak_cstat;
                }

            return (FALSE);
            }
    case HIT_SECTOR:
            {
            u->lo_sectp = &sector[NORM_SECTOR(florhit)];
            u->lo_sp = NULL;
            return (TRUE);
            }

    default:
        ASSERT(TRUE == FALSE);
        break;
        }

    return (FALSE);
    }

int
DoNapalm(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon], exp;
    USERp u = User[Weapon];
    short explosion;
    int ox, oy, oz;

    DoBlurExtend(Weapon, 1, 7);

    u = User[Weapon];

    if (TEST(u->Flags, SPR_UNDERWATER))
        {
        sp->xrepeat = sp->yrepeat -= 1;
        if (sp->xrepeat <= 30)
            {
            SpawnSmokePuff(Weapon);
            KillSprite(Weapon);
            return(TRUE);
            }
        }

    ox = sp->x;
    oy = sp->y;
    oz = sp->z;

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    if (u->ret)
        {
        // this sprite is suPlayerosed to go through players/enemys
        // if hit a player/enemy back up and do it again with blocking reset
        if (TEST(u->ret, HIT_MASK) == HIT_SPRITE)
            {
            SPRITEp hsp = &sprite[NORM_SPRITE(u->ret)];

            if (TEST(hsp->cstat, CSTAT_SPRITE_BLOCK) && !TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                {
                short hcstat = hsp->cstat;

                sp->x = ox;
                sp->y = oy;
                sp->z = oz;

                RESET(hsp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
                u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);
                hsp->cstat = hcstat;
                }
            }
        }

    u->Counter++;
    if (u->Counter > 2)
        u->Counter = 0;

    if (!u->Counter)
        {
        USERp eu;

        PlaySound(DIGI_NAPPUFF, &sp->x, &sp->y, &sp->z, v3df_none);

        explosion = SpawnSprite(STAT_MISSILE, NAP_EXP, s_NapExp, sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 0);

        exp = &sprite[explosion];
        eu = User[explosion];

        exp->hitag = LUMINOUS; //Always full brightness
        //exp->owner = sp->owner;
        SetOwner(sp->owner, explosion);
        exp->shade = -40;
        exp->cstat = sp->cstat;
        exp->xrepeat = 48;
        exp->yrepeat = 64;
        SET(exp->cstat, CSTAT_SPRITE_YCENTER);
        if (RANDOM_P2(1024) < 512)
            SET(exp->cstat, CSTAT_SPRITE_XFLIP);
        RESET(exp->cstat, CSTAT_SPRITE_TRANSLUCENT);
        eu->Radius = 1500;

        DoFindGroundPoint(explosion);
        MissileWaterAdjust(explosion);
        exp->z = eu->loz;
        eu->oz = exp->z;

        if (TEST(u->Flags, SPR_UNDERWATER))
            SET(eu->Flags, SPR_UNDERWATER);

        ASSERT(exp->picnum == 3072);
        ASSERT(eu->Tics == 0);
        }

    // DoDamageTest(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            KillSprite((short) Weapon);

            return (TRUE);
            }
        }

    return (FALSE);
    }

#define WORM 1

#if WORM == 1
int
DoBloodWorm(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    extern int move_ground_missile(short spritenum, int xchange, int ychange, int zchange, int ceildist, int flordist, ULONG cliptype, int numtics);
    short ang;
    int xvect,yvect;
    int bx,by;
    int amt;
    extern int SpawnZombie2(short);
    short sectnum;

    u = User[Weapon];

    u->ret = move_ground_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    if (u->ret)
        {
        u->xchange = -u->xchange;
        u->ychange = -u->ychange;
        u->ret = 0;
        sp->ang = NORM_ANGLE(sp->ang + 1024);
        return(TRUE);
        }

    MissileHitDiveArea(Weapon);

    if (!u->z_tgt)
        {
        // stay alive for 10 seconds
        if (++u->Counter3 > 3)
            {
            SPRITEp tsp;
            USERp tu;
            int i,nexti;

            InitBloodSpray(Weapon, FALSE, 1);
            InitBloodSpray(Weapon, FALSE, 1);
            InitBloodSpray(Weapon, FALSE, 1);

            // Kill any old zombies you own
            TRAVERSE_SPRITE_STAT(headspritestat[STAT_ENEMY], i, nexti)
                {
                tsp = &sprite[i];
                tu = User[i];

                ASSERT(tu);

                if (tu->ID == ZOMBIE_RUN_R0 && tsp->owner == sp->owner)
                    {
                    InitBloodSpray(i,TRUE,105);
                    InitBloodSpray(i,TRUE,105);
                    SetSuicide(i);
                    break;
                    }
                }

            SpawnZombie2(Weapon);
            KillSprite(Weapon);
            return(TRUE);
            }
        }

    ang = NORM_ANGLE(sp->ang + 512);

    xvect = sintable[NORM_ANGLE(ang+512)];
    yvect = sintable[ang];

    bx = sp->x;
    by = sp->y;

    amt = RANDOM_P2(2048) - 1024;
    sp->x += mulscale15(amt,xvect);
    sp->y += mulscale15(amt,yvect);

    sectnum = sp->sectnum;
    updatesectorz(sp->x, sp->y, sp->z, &sectnum);
    if (sectnum >= 0)
        {
        GlobalSkipZrange = TRUE;
        InitBloodSpray(Weapon, FALSE, 1);
        GlobalSkipZrange = FALSE;
        }

    sp->x = bx;
    sp->y = by;

    return (FALSE);
    }
#endif

#if WORM == 2
int
DoBloodWorm(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    extern int move_ground_missile(short spritenum, int xchange, int ychange, int zchange, int ceildist, int flordist, ULONG cliptype, int numtics);
    short ang;
    int xvect,yvect;
    int bx,by;
    int amt;
    extern int SpawnZombie2(short);
    short sectnum;

    u = User[Weapon];

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    // stay on ground
    sp->z = u->loz - Z(32);

    if (u->ret)
        {
        switch (TEST(u->ret, HIT_MASK))
            {

        case HIT_PLAX_WALL:
            KillSprite(Weapon);
            return(TRUE);

        case HIT_SPRITE:
        case HIT_WALL:
            {
            u->xchange = -u->xchange;
            u->ychange = -u->ychange;
            u->ret = 0;
            sp->ang = NORM_ANGLE(sp->ang + 1024);
            break;
            }

        case HIT_SECTOR:
            {
            sp->z -= Z(32);

            u->xchange = -u->xchange;
            u->ychange = -u->ychange;
            u->ret = 0;
            sp->ang = NORM_ANGLE(sp->ang + 1024);
            break;
            }

            }
        }

    if (++u->Counter3 > 3)
        {
        SPRITEp tsp;
        USERp tu;
        int i,nexti;

        InitBloodSpray(Weapon, FALSE, 1);
        InitBloodSpray(Weapon, FALSE, 1);

        // Kill any old zombies you own
        TRAVERSE_SPRITE_STAT(headspritestat[STAT_ENEMY], i, nexti)
            {
            tsp = &sprite[i];
            tu = User[i];

            ASSERT(tu);

            if (tu->ID == ZOMBIE_RUN_R0 && tsp->owner == sp->owner)
                {
                InitBloodSpray(i,TRUE,105);
                InitBloodSpray(i,TRUE,105);
                SetSuicide(i);
                break;
                }
            }

        SpawnZombie2(Weapon);
        KillSprite(Weapon);
        return(TRUE);
        }

    ang = NORM_ANGLE(sp->ang + 512);

    xvect = sintable[NORM_ANGLE(ang+512)];
    yvect = sintable[ang];

    bx = sp->x;
    by = sp->y;

    amt = RANDOM_P2(2048) - 1024;
    sp->x += mulscale15(amt,xvect);
    sp->y += mulscale15(amt,yvect);

    sectnum = sp->sectnum;
    updatesectorz(sp->x, sp->y, sp->z, &sectnum);
    if (sectnum >= 0)
        {
        //GlobalSkipZrange = TRUE;
        InitBloodSpray(Weapon, FALSE, 1);
        //GlobalSkipZrange = FALSE;
        }

    if (RANDOM_P2(2048) < 512)
        {
        sp->x = bx;
        sp->y = by;

        amt = RANDOM_P2(2048) - 1024;
        sp->x += mulscale15(amt,xvect);
        sp->y += mulscale15(amt,yvect);

        sectnum = sp->sectnum;
        updatesectorz(sp->x, sp->y, sp->z, &sectnum);
        if (sectnum >= 0)
            {
            //GlobalSkipZrange = TRUE;
            InitBloodSpray(Weapon, FALSE, 1);
            //GlobalSkipZrange = FALSE;
            }
        }

    sp->x = bx;
    sp->y = by;

    return (FALSE);
    }
#endif

int
DoMeteor(SHORT Weapon)
    {
    (void)Weapon;
    return (FALSE);
    }

UNIT_CODE(ai_serp) int
DoSerpMeteor(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    int ox, oy, oz;

    ox = sp->x;
    oy = sp->y;
    oz = sp->z;

    sp->xrepeat += MISSILEMOVETICS * 2;
    if (sp->xrepeat > 80)
        sp->xrepeat = 80;

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    if (u->ret)
        {
        // this sprite is supposed to go through players/enemys
        // if hit a player/enemy back up and do it again with blocking reset
        if (TEST(u->ret, HIT_MASK) == HIT_SPRITE)
            {
            SPRITEp hsp = &sprite[NORM_SPRITE(u->ret)];
            USERp hu = User[NORM_SPRITE(u->ret)];

            if (hu && hu->ID >= SKULL_R0 && hu->ID <= SKULL_SERP)
                {
                short hcstat = hsp->cstat;

                sp->x = ox;
                sp->y = oy;
                sp->z = oz;

                RESET(hsp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
                u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);
                hsp->cstat = hcstat;
                }
            }
        }

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnMeteorExp(Weapon);

            KillSprite((short) Weapon);

            return (TRUE);
            }
        }

    return (FALSE);

    }


int
DoMirvMissile(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];

    u = User[Weapon];

    sp->xrepeat += MISSILEMOVETICS * 2;
    if (sp->xrepeat > 80)
        sp->xrepeat = 80;

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    if (u->ret)
        {
        if (WeaponMoveHit(Weapon))
            {
            SpawnMeteorExp(Weapon);

            KillSprite((short) Weapon);

            return (TRUE);
            }
        }

    return (FALSE);

    }

UNIT_CODE(ai_ninja) int
DoMirv(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon], np;
    USERp u = User[Weapon], nu;
    short new;
    //int ox, oy, oz;

    u = User[Weapon];

    //ox = sp->x;
    //oy = sp->y;
    //oz = sp->z;

    u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);

    MissileHitDiveArea(Weapon);

    if (TEST(u->Flags, SPR_UNDERWATER) && (RANDOM_P2(1024 << 4) >> 4) < 256)
        SpawnBubble(Weapon);

    #if 0
    if (u->ret)
        {
        // this sprite is supposed to go through players/enemys
        // if hit a player/enemy back up and do it again with blocking reset
        if (TEST(u->ret, HIT_MASK) == HIT_SPRITE)
            {
            SPRITEp hsp = &sprite[NORM_SPRITE(u->ret)];

            if (TEST(hsp->cstat, CSTAT_SPRITE_BLOCK) && !TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                {
                short hcstat = hsp->cstat;

                sp->x = ox;
                sp->y = oy;
                sp->z = oz;

                RESET(hsp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
                u->ret = move_missile(Weapon, u->xchange, u->ychange, u->zchange, u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS);
                hsp->cstat = hcstat;
                }
            }
        }
    #endif

    u->Counter++;
    u->Counter &= 1;

    if (!u->Counter)
        {
        int i;
        static short angs[] =
            {
            512,
            -512
            };

        for (i = 0; i < 2; i++)
            {
            new = SpawnSprite(STAT_MISSILE, MIRV_METEOR, &sg_MirvMeteor[0][0], sp->sectnum,
                sp->x, sp->y, sp->z, NORM_ANGLE(sp->ang + angs[i]), 800);

            np = &sprite[new];
            nu = User[new];

            nu->RotNum = 5;
            NewStateGroup(new, &sg_MirvMeteor[0]);
            nu->StateEnd = s_MirvMeteorExp;

            //np->owner = Weapon;
            SetOwner(Weapon, new);
            np->shade = -40;
            np->xrepeat = 40;
            np->yrepeat = 40;
            np->clipdist = 32L >> 2;
            np->zvel = 0;
            SET(np->cstat, CSTAT_SPRITE_YCENTER);

            nu->ceiling_dist = Z(16);
            nu->floor_dist = Z(16);
            nu->Dist = 200;
            //nu->Dist = 0;

            nu->xchange = MOVEx(np->xvel, np->ang);
            nu->ychange = MOVEy(np->xvel, np->ang);
            nu->zchange = np->zvel;

            if (TEST(u->Flags, SPR_UNDERWATER))
                SET(nu->Flags, SPR_UNDERWATER);
            }

        }

    if (u->ret)
        {
        SpawnMeteorExp(Weapon);
        //SpawnBasicExp(Weapon);
        KillSprite((short) Weapon);
        return (TRUE);
        }

    return (FALSE);
    }

BOOL
MissileSetPos(short Weapon, ANIMATORp DoWeapon, int dist)
    {
    SPRITEp wp = &sprite[Weapon];
    USERp wu = User[Weapon];
    int oldvel, oldzvel;
    int oldxc, oldyc, oldzc;
    char retval = FALSE;

    // backup values
    oldxc = wu->xchange;
    oldyc = wu->ychange;
    oldzc = wu->zchange;
    oldvel = wp->xvel;
    oldzvel = wp->zvel;

    // make missile move in smaller increments
    wp->xvel = (dist * 6L) / MISSILEMOVETICS;
    //wp->zvel = (wp->zvel*4) / MISSILEMOVETICS;
    wp->zvel = (wp->zvel*6L) / MISSILEMOVETICS;

    // some Weapon Animators use this
    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    SET(wu->Flags, SPR_SET_POS_DONT_KILL);
    if ((*DoWeapon) (Weapon))
        retval = TRUE;
    RESET(wu->Flags, SPR_SET_POS_DONT_KILL);

    // reset values
    wu->xchange = oldxc;
    wu->ychange = oldyc;
    wu->zchange = oldzc;
    wp->xvel = oldvel;
    wp->zvel = oldzvel;

    // update for interpolation
    wu->ox = wp->x;
    wu->oy = wp->y;
    wu->oz = wp->z;

    return (retval);
    }

BOOL
TestMissileSetPos(short Weapon, ANIMATORp DoWeapon, int dist, int zvel)
    {
    SPRITEp wp = &sprite[Weapon];
    USERp wu = User[Weapon];
    int oldvel, oldzvel;
    int oldxc, oldyc, oldzc;
    char retval = FALSE;

    // backup values
    oldxc = wu->xchange;
    oldyc = wu->ychange;
    oldzc = wu->zchange;
    oldvel = wp->xvel;
    oldzvel = wp->zvel;

    // make missile move in smaller increments
    wp->xvel = (dist * 6L) / MISSILEMOVETICS;
    //wp->zvel = (wp->zvel*4) / MISSILEMOVETICS;
    zvel = (zvel*6L) / MISSILEMOVETICS;

    // some Weapon Animators use this
    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    SET(wu->Flags, SPR_SET_POS_DONT_KILL);
    if ((*DoWeapon) (Weapon))
        retval = TRUE;
    RESET(wu->Flags, SPR_SET_POS_DONT_KILL);

    // reset values
    wu->xchange = oldxc;
    wu->ychange = oldyc;
    wu->zchange = oldzc;
    wp->xvel = oldvel;
    wp->zvel = oldzvel;

    // update for interpolation
    wu->ox = wp->x;
    wu->oy = wp->y;
    wu->oz = wp->z;

    return (retval);
    }

int
DoRing(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    PLAYERp pp = User[sp->owner]->PlayerP;
    SPRITEp so = &sprite[sp->owner];
    int cz,fz;

    #define RINGMOVETICS (MISSILEMOVETICS * 2)
    #define RING_OUTER_DIST 3200
    #define RING_INNER_DIST 800

    ASSERT(sp->owner != -1);

    if (TEST(u->Flags, SPR_UNDERWATER))
        {
        sp->xrepeat = sp->yrepeat -= 1;
        if (sp->xrepeat <= 30)
            {
            SpawnSmokePuff(Weapon);
            KillSprite(Weapon);
            return(TRUE);
            }
        }

    // move the center with the player
    sp->x = sprite[sp->owner].x;
    sp->y = sprite[sp->owner].y;
    if(User[sp->owner]->PlayerP)
        sp->z = pp->posz + Z(20);
    else
        sp->z = SPRITEp_MID(so) + Z(30);

    // go out until its time to come back in
    if (u->Counter2 == FALSE)
        {
        u->Dist += 8 * RINGMOVETICS;

        if (u->Dist > RING_OUTER_DIST)
            {
            u->Counter2 = TRUE;
            }
        }
    else
        {
        u->Dist -= 8 * RINGMOVETICS;

        if (u->Dist <= RING_INNER_DIST)
            {
            if(!User[sp->owner]->PlayerP)
                User[sp->owner]->Counter--;
            KillSprite(Weapon);
            return(0);
            }
        }

    //sp->ang = NORM_ANGLE(sp->ang - 512);

    // rotate the ring
    sp->ang = NORM_ANGLE(sp->ang + (4 * RINGMOVETICS) + RINGMOVETICS);

    // put it out there
    sp->x += ((int) u->Dist * (int) sintable[NORM_ANGLE(sp->ang + 512)]) >> 14;
    sp->y += ((int) u->Dist * (int) sintable[sp->ang]) >> 14;
    if(User[sp->owner]->PlayerP)
        sp->z += (u->Dist * ((100 - pp->horiz) * HORIZ_MULT)) >> 9;

    //sp->ang = NORM_ANGLE(sp->ang + 512);
    //updatesector(sp->x, sp->y);

    setsprite(Weapon, sp->x, sp->y, sp->z);

    ASSERT(sp->sectnum >= 0);

    getzsofslope(sp->sectnum, sp->x, sp->y, &cz, &fz);

    // bound the sprite by the sectors ceiling and floor
    if (sp->z > fz)
        {
        sp->z = fz;
        }

    if (sp->z < cz + SPRITEp_SIZE_Z(sp))
        {
        sp->z = cz + SPRITEp_SIZE_Z(sp);
        }

    // Done last - check for damage
    DoDamageTest(Weapon);

    return (0);
    }



VOID
InitSpellRing(PLAYERp pp)
    {
    short ang, ang_diff, ang_start, SpriteNum, missiles;
    SPRITEp sp;
    USERp u;
    short max_missiles = 16;
    short ammo;

    ammo = NAPALM_MIN_AMMO;

    if (pp->WpnAmmo[WPN_HOTHEAD] < ammo)
        return;
    else
        PlayerUpdateAmmo(pp, WPN_HOTHEAD, -ammo);

    ang_diff = 2048 / max_missiles;

    ang_start = NORM_ANGLE(pp->pang - DIV2(2048));

    if (!SW_SHAREWARE)
        PlaySound(DIGI_RFWIZ, &pp->posx, &pp->posy, &pp->posz, v3df_none);

    for (missiles = 0, ang = ang_start; missiles < max_missiles; ang += ang_diff, missiles++)
        {
        SpriteNum = SpawnSprite(STAT_MISSILE_SKIP4, FIREBALL1, s_Ring, pp->cursectnum, pp->posx, pp->posy, pp->posz, ang, 0);

        sp = &sprite[SpriteNum];

        sp->hitag = LUMINOUS; //Always full brightness
        sp->xvel = 500;
        //sp->owner = pp->SpriteP - sprite;
        SetOwner(pp->SpriteP - sprite, SpriteNum);
        sp->shade = -40;
        sp->xrepeat = 32;
        sp->yrepeat = 32;
        sp->zvel = 0;

        u = User[SpriteNum];

        u->sz = Z(20);
        u->Dist = RING_INNER_DIST;
        u->Counter = max_missiles;
        u->Counter2 = 0;
        u->ceiling_dist = Z(10);
        u->floor_dist = Z(10);

        //u->RotNum = 5;
        //NewStateGroup(SpriteNum, &sg_Ring);
        //SET(u->Flags, SPR_XFLIP_TOGGLE);

        // put it out there
        sp->x += ((int) u->Dist * (int) sintable[NORM_ANGLE(sp->ang + 512)]) >> 14;
        sp->y += ((int) u->Dist * (int) sintable[sp->ang]) >> 14;
        sp->z = pp->posz + Z(20) + ((u->Dist * ((100 - pp->horiz) * HORIZ_MULT)) >> 9);

        sp->ang = NORM_ANGLE(sp->ang + 512);

        u->ox = sp->x;
        u->oy = sp->y;
        u->oz = sp->z;

        if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(sp))
            SET(u->Flags, SPR_UNDERWATER);
        }
    }

UNIT_CODE(ai_serp) int
DoSerpRing(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    USERp ou = User[sp->owner];
    int dist,a,b,c;
    int cz,fz;

    // if owner does not exist or he's dead on the floor
    // kill off all of his skull children
    if (sp->owner == -1 || ou->RotNum < 5)
        {
        UpdateSinglePlayKills(Weapon);
        SW_ENTRY(DoSkullBeginDeath)(Weapon);
        // +2 does not spawn shrapnel
        u->ID = SKULL_SERP;
        return(0);
        }

    // move the center with the player
    sp->x = sprite[sp->owner].x;
    sp->y = sprite[sp->owner].y;

    sp->z += sp->zvel;
    if (sp->z > sprite[sp->owner].z - u->sz)
        sp->z = sprite[sp->owner].z - u->sz;

    // go out until its time to come back in
    if (u->Counter2 == FALSE)
        {
        u->Dist += 8 * RINGMOVETICS;

        if (u->Dist > u->TargetDist)
            u->Counter2 = TRUE;
        }

    // rotate the ring
    u->slide_ang = NORM_ANGLE(u->slide_ang + sp->yvel);

    // rotate the heads
    if (TEST(u->Flags, SPR_BOUNCE))
        sp->ang = NORM_ANGLE(sp->ang + (28 * RINGMOVETICS));
    else
        sp->ang = NORM_ANGLE(sp->ang - (28 * RINGMOVETICS));

    // put it out there
    sp->x += ((int) u->Dist * (int) sintable[NORM_ANGLE(u->slide_ang + 512)]) >> 14;
    sp->y += ((int) u->Dist * (int) sintable[u->slide_ang]) >> 14;

    setsprite(Weapon, sp->x, sp->y, sp->z);

    ASSERT(sp->sectnum >= 0);

    getzsofslope(sp->sectnum, sp->x, sp->y, &cz, &fz);

    // bound the sprite by the sectors ceiling and floor
    if (sp->z > fz)
        {
        sp->z = fz;
        }

    if (sp->z < cz + SPRITEp_SIZE_Z(sp))
        {
        sp->z = cz + SPRITEp_SIZE_Z(sp);
        }

    if (u->Counter2 > 0)
        {
        if (!User[ou->tgt_sp-sprite] ||
            !User[ou->tgt_sp-sprite]->PlayerP ||
            !TEST(User[ou->tgt_sp-sprite]->PlayerP->Flags, PF_DEAD))
            {
            u->tgt_sp = ou->tgt_sp;
            DISTANCE(sp->x, sp->y, u->tgt_sp->x, u->tgt_sp->y, dist, a,b,c);

            // if ((dist ok and random ok) OR very few skulls left)
            if ((dist < 18000 && (RANDOM_P2(2048<<5)>>5) < 16) || User[sp->owner]->Counter < 4)
                {
                short sectnum = sp->sectnum;
                COVERupdatesector(sp->x,sp->y,&sectnum);

                // if (valid sector and can see target)
                if (sectnum != -1 && CanSeePlayer(Weapon))
                    {
                    extern STATEp sg_SkullJump[];
                    u->ID = SKULL_R0;
                    sp->ang = getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y);
                    sp->xvel = dist>>5;
                    sp->xvel += DIV2(sp->xvel);
                    sp->xvel += (RANDOM_P2(128<<8)>>8);
                    u->jump_speed = -800;
                    change_sprite_stat(Weapon, STAT_ENEMY);
                    NewStateGroup(Weapon, sg_SkullJump);
                    DoBeginJump(Weapon);
                    // tell owner that one is gone
                    // User[sp->owner]->Counter--;
                    return(0);
                    }
                }
            }
        }

    // Done last - check for damage
    //DoDamageTest(Weapon);

    // if its exploded
    #if 0
    if (u->RotNum == 0)
        {
        // tell owner that one is gone
        User[sp->owner]->Counter--;
        }
    #endif

    return (0);
    }

UNIT_CODE(ai_lava) int
InitLavaFlame(short SpriteNum)
    {
    (void)SpriteNum;
    return (0);
    }

UNIT_CODE(ai_lava) int
InitLavaThrow(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w;

    //PlaySound(DIGI_NINJAROCKETATTACK, &sp->x, &sp->y, &sp->z, v3df_none);

    // get angle to player and also face player when attacking
    sp->ang = nang = getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y);

    nx = sp->x;
    ny = sp->y;
    nz = SPRITEp_TOS(sp) + DIV4(SPRITEp_SIZE_Z(sp));

    // Spawn a shot
    w = SpawnSprite(STAT_MISSILE, LAVA_BOULDER, s_LavaBoulder, sp->sectnum,
        nx, ny, nz, nang, NINJA_BOLT_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(SpriteNum, w);
    wp->hitag = LUMINOUS; //Always full brightness
    wp->yrepeat = 72;
    wp->xrepeat = 72;
    wp->shade = -15;
    wp->zvel = 0;
    wp->ang = nang;

    if (RANDOM_P2(1024) > 512)
        SET(wp->cstat, CSTAT_SPRITE_XFLIP);
    if (RANDOM_P2(1024) > 512)
        SET(wp->cstat, CSTAT_SPRITE_YFLIP);

    wu->Radius = 200;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    wp->clipdist = 256>>2;
    wu->ceiling_dist = Z(14);
    wu->floor_dist = Z(14);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    MissileSetPos(w, DoLavaBoulder, 1200);

    // find the distance to the target (player)
    dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

    return (w);
    }

int
InitVulcanBoulder(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp wu;
    int nx, ny, nz, nang;
    short w;
    int zsize;
    int zvel, zvel_rand;
    short delta;
    short vel;

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - Z(40);

    if (SP_TAG7(sp))
        {
        delta = SP_TAG5(sp);
        nang = sp->ang + (RANDOM_RANGE(delta) - DIV2(delta));
        nang = NORM_ANGLE(nang);
        }
    else
        {
        nang = RANDOM_P2(2048);
        }

    if (SP_TAG6(sp))
        vel = SP_TAG6(sp);
    else
        vel = 800;

    // Spawn a shot
    w = SpawnSprite(STAT_MISSILE, LAVA_BOULDER, s_VulcanBoulder, sp->sectnum,
        nx, ny, nz, nang, (vel/2 + vel/4) + RANDOM_RANGE(vel/4));

    wp = &sprite[w];
    wu = User[w];

    SetOwner(SpriteNum, w);
    wp->xrepeat = wp->yrepeat = 8 + RANDOM_RANGE(72);
    wp->shade = -40;
    wp->ang = nang;
    wu->Counter = 0;

    zsize = SPRITEp_SIZE_Z(wp);

    wu->Radius = 200;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    wp->clipdist = 256>>2;
    wu->ceiling_dist = zsize/2;
    wu->floor_dist = zsize/2;
    if (RANDOM_P2(1024) > 512)
        SET(wp->cstat, CSTAT_SPRITE_XFLIP);
    if (RANDOM_P2(1024) > 512)
        SET(wp->cstat, CSTAT_SPRITE_YFLIP);

    if (SP_TAG7(sp))
        {
        zvel = SP_TAG7(sp);
        zvel_rand = SP_TAG8(sp);
        }
    else
        {
        zvel = 50;
        zvel_rand = 40;
        }

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = -Z(zvel) + -Z(RANDOM_RANGE(zvel_rand));

    return (w);
    }

#if 0
UNIT_CODE(ai_serp) int
InitSerpRing(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP, np;
    USERp u = User[SpriteNum], nu;
    short ang, ang_diff, ang_start, missiles, NewSprite;
    short max_missiles = 16;

    u->Counter = max_missiles;

    ang_diff = 2048 / max_missiles;

    ang_start = NORM_ANGLE(sp->ang - DIV2(2048));

    if (!SW_SHAREWARE)
    PlaySound(DIGI_RFWIZ, &sp->x, &sp->y, &sp->z, v3df_none);

    for (missiles = 0, ang = ang_start; missiles < max_missiles; ang += ang_diff, missiles++)
        {
        NewSprite = SpawnSprite(STAT_MISSILE_SKIP4, FIREBALL1, s_Ring2, sp->sectnum, sp->x, sp->y, SPRITEp_TOS(sp)+Z(20), ang, 0);

        np = &sprite[NewSprite];

        np->hitag = LUMINOUS; //Always full brightness
        np->xvel = 500;
        SetOwner(SpriteNum, NewSprite);
        np->shade = -40;
        np->xrepeat = 32;
        np->yrepeat = 32;
        np->zvel = 0;

        nu = User[NewSprite];

        nu->sz = Z(20);
        nu->Dist = 800;
        nu->Counter = max_missiles;
        nu->Counter2 = 0;
        nu->ceiling_dist = Z(10);
        nu->floor_dist = Z(10);
        nu->spal = np->pal = 27; // Bright Green

        // put it out there
        np->x += ((int) nu->Dist * (int) sintable[NORM_ANGLE(np->ang + 512)]) >> 14;
        np->y += ((int) nu->Dist * (int) sintable[np->ang]) >> 14;
        np->z = SPRITEp_TOS(sp) + Z(20);

        np->ang = NORM_ANGLE(np->ang + 512);

        nu->ox = np->x;
        nu->oy = np->y;
        nu->oz = np->z;

        if (SpriteInUnderwaterArea(sp))
            SET(nu->Flags, SPR_UNDERWATER);
        }
    return (0);
    }
#else
int
InitSerpRing(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP, np;
    USERp u = User[SpriteNum], nu;
    short ang, ang_diff, ang_start, missiles, new;
    short max_missiles;

    #define SERP_RING_DIST 2800 // Was 3500

    extern STATE s_SkullExplode[];
    extern STATE s_SkullRing[5][1];
    extern STATEp sg_SkullRing[];

    max_missiles = 12;

    u->Counter = max_missiles;

    ang_diff = 2048 / max_missiles;

    ang_start = NORM_ANGLE(sp->ang - DIV2(2048));

    PlaySound(DIGI_SERPSUMMONHEADS, &sp->x, &sp->y, &sp->z, v3df_none);

    for (missiles = 0, ang = ang_start; missiles < max_missiles; ang += ang_diff, missiles++)
        {
        new = SpawnSprite(STAT_SKIP4, SKULL_SERP, &s_SkullRing[0][0], sp->sectnum, sp->x, sp->y, sp->z, ang, 0);

        np = &sprite[new];
        nu = User[new];

        np->xvel = 500;
        //np->owner = SpriteNum;
        SetOwner(SpriteNum, new);
        np->shade = -20;
        np->xrepeat = 64;
        np->yrepeat = 64;
        np->yvel = 2*RINGMOVETICS;
        np->zvel = Z(3);
        np->pal = 0;

        np->z = SPRITEp_TOS(sp) - Z(20);
        nu->sz = Z(50);

        // ang around the serp is now slide_ang
        nu->slide_ang = np->ang;
        // randomize the head turning angle
        np->ang = RANDOM_P2(2048<<5)>>5;

        // control direction of spinning
        FLIP(u->Flags, SPR_BOUNCE);
        SET(nu->Flags, TEST(u->Flags, SPR_BOUNCE));

        nu->Dist = 600;
        nu->TargetDist = SERP_RING_DIST;
        nu->Counter2 = 0;

        nu->StateEnd = s_SkullExplode;
        nu->Rot = sg_SkullRing;

        // defaults do change the statnum
        EnemyDefaults(new, NULL, NULL);
        change_sprite_stat(new, STAT_SKIP4);
        RESET(np->extra, SPRX_PLAYER_OR_ENEMY);

        np->clipdist = (128+64) >> 2;
        SET(nu->Flags, SPR_XFLIP_TOGGLE);
        SET(np->cstat, CSTAT_SPRITE_YCENTER);

        nu->Radius = 400;
        }
    return (0);
    }
#endif

#if 0
int
InitSerpRing2(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP, np;
    USERp u = User[SpriteNum], nu;
    short ang, ang_diff, ang_start, missiles, new;
    short max_missiles;
    short i;

    extern STATE s_SkullExplode[];
    extern STATE s_SkullRing[5][1];
    extern STATEp sg_SkullRing[];

    #define NUM_SERP_RING 2

    static int zpos[NUM_SERP_RING] = {Z(25), Z(130)};

    PlaySound(DIGI_SERPSUMMONHEADS, &sp->x, &sp->y, &sp->z, v3df_none);

    for (i = 0; i < NUM_SERP_RING; i++)
    {
    max_missiles = 12;

    ang_diff = 2048 / max_missiles;

    ang_start = i * (2048/NUM_SERP_RING); //NORM_ANGLE(sp->ang - DIV2(2048));

    for (missiles = 0, ang = ang_start; missiles < max_missiles; ang += ang_diff, missiles++)
        {
        new = SpawnSprite(STAT_MISSILE_SKIP4, SKULL_SERP, &s_SkullRing[0][0], sp->sectnum, sp->x, sp->y, sp->z, ang, 0);

        np = &sprite[new];
        nu = User[new];

        //np->owner = SpriteNum;
        SetOwner(SpriteNum, new);
        np->shade = -20;
        np->xrepeat = 64;
        np->yrepeat = 64;
        np->zvel = Z(10);
        np->yvel = 4*RINGMOVETICS;
        np->pal = 0;

        np->z = SPRITEp_TOS(sp) - Z(20);
        nu->sz = zpos[i]; //Z(20) + (i * (SPRITEp_SIZE_Z(sp)/NUM_SERP_RING));

        // ang around the serp is now slide_ang
        nu->slide_ang = np->ang;
        // randomize the head turning angle
        np->ang = RANDOM_P2(2048<<5)>>5;

        // control direction of spinning
        FLIP(u->Flags, SPR_BOUNCE);
        SET(nu->Flags, TEST(u->Flags, SPR_BOUNCE));

        nu->Dist = 400;
        nu->TargetDist = 2500;
        nu->Counter2 = 0;

        nu->StateEnd = s_SkullExplode;
        nu->Rot = sg_SkullRing;

        // defaults do change the statnum
        EnemyDefaults(new, NULL, NULL);
        RESET(np->extra, SPRX_PLAYER_OR_ENEMY);
        change_sprite_stat(new, STAT_MISSILE_SKIP4);

        np->clipdist = (128+64) >> 2;
        SET(nu->Flags, SPR_XFLIP_TOGGLE);
        SET(np->cstat, CSTAT_SPRITE_YCENTER);

        nu->Radius = 400;
        }
    }
    return (0);
    }
#endif

VOID
InitSpellNapalm(PLAYERp pp)
    {
    short SpriteNum;
    SPRITEp sp;
    USERp u;
    unsigned i;
    short oclipdist;
    short ammo;

    typedef struct
        {
        int dist_over, dist_out;
        short ang;
        } MISSILE_PLACEMENT;

    static MISSILE_PLACEMENT mp[] =
        {
        {600 * 6, 400, 512},
        {0, 1100, 0},
        {600 * 6, 400, -512},
        };

    ammo = NAPALM_MIN_AMMO;

    if (pp->WpnAmmo[WPN_HOTHEAD] < ammo)
        return;
    else
        PlayerUpdateAmmo(pp, WPN_HOTHEAD, -ammo);

    PlaySound(DIGI_NAPFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_none);

    for (i = 0; i < SIZ(mp); i++)
        {
        SpriteNum = SpawnSprite(STAT_MISSILE, FIREBALL1, s_Napalm, pp->cursectnum,
            pp->posx, pp->posy, pp->posz + Z(12), pp->pang, NAPALM_VELOCITY*2);

        sp = &sprite[SpriteNum];
        u = User[SpriteNum];

        sp->hitag = LUMINOUS; //Always full brightness

        if(i==0) // Only attach sound to first projectile
          {
          PlaySound(DIGI_NAPWIZ, &sp->x, &sp->y, &sp->z, v3df_follow);
          Set3DSoundOwner(SpriteNum);
          }

        //sp->owner = pp->SpriteP - sprite;
        SetOwner(pp->SpriteP - sprite, SpriteNum);
        sp->shade = -40;
        sp->xrepeat = 32;
        sp->yrepeat = 32;
        sp->clipdist = 0;
        sp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
        SET(sp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
        RESET(sp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
        SET(u->Flags2, SPR2_BLUR_TAPER_FAST);

        u->floor_dist = Z(1);
        u->ceiling_dist = Z(1);
        u->Dist = 200;

        oclipdist = pp->SpriteP->clipdist;
        pp->SpriteP->clipdist = 1;

        if (mp[i].dist_over != 0)
            {
            sp->ang = NORM_ANGLE(sp->ang + mp[i].ang);
            HelpMissileLateral(SpriteNum, mp[i].dist_over);
            sp->ang = NORM_ANGLE(sp->ang - mp[i].ang);
            }

        u->xchange = MOVEx(sp->xvel, sp->ang);
        u->ychange = MOVEy(sp->xvel, sp->ang);
        u->zchange = sp->zvel;

        if (MissileSetPos(SpriteNum, DoNapalm, mp[i].dist_out))
            {
            pp->SpriteP->clipdist = oclipdist;
            KillSprite(SpriteNum);
            continue;
            }

        if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(sp))
            SET(u->Flags, SPR_UNDERWATER);

        pp->SpriteP->clipdist = oclipdist;

        u->Counter = 0;

        }
    }

UNIT_CODE(ai_ninja) int
InitEnemyNapalm(short SpriteNum)
    {
    short w;
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    short dist;
    unsigned i;
    short oclipdist;

    typedef struct
        {
        int dist_over, dist_out;
        short ang;
        } MISSILE_PLACEMENT;

    static MISSILE_PLACEMENT mp[] =
        {
        {600 * 6, 400, 512},
        {0, 1100, 0},
        {600 * 6, 400, -512},
        };

    PlaySound(DIGI_NAPFIRE, &sp->x, &sp->y, &sp->z, v3df_none);

    for (i = 0; i < SIZ(mp); i++)
        {
        w = SpawnSprite(STAT_MISSILE, FIREBALL1, s_Napalm, sp->sectnum,
            sp->x, sp->y, SPRITEp_TOS(sp) + DIV4(SPRITEp_SIZE_Z(sp)), sp->ang, NAPALM_VELOCITY);

        wp = &sprite[w];
        wu = User[w];

        wp->hitag = LUMINOUS; //Always full brightness
        if(i==0) // Only attach sound to first projectile
          {
          PlaySound(DIGI_NAPWIZ, &wp->x, &wp->y, &wp->z, v3df_follow);
          Set3DSoundOwner(w);
          }

        if (u->ID == ZOMBIE_RUN_R0)
            SetOwner(sp->owner, w);
        else
            SetOwner(SpriteNum, w);

        wp->shade = -40;
        wp->xrepeat = 32;
        wp->yrepeat = 32;
        wp->clipdist = 0;
        SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
        RESET(wp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
        SET(wu->Flags2, SPR2_BLUR_TAPER_FAST);

        wu->floor_dist = Z(1);
        wu->ceiling_dist = Z(1);
        wu->Dist = 200;

        oclipdist = sp->clipdist;
        sp->clipdist = 1;

        if (mp[i].dist_over != 0)
            {
            wp->ang = NORM_ANGLE(wp->ang + mp[i].ang);
            HelpMissileLateral(w, mp[i].dist_over);
            wp->ang = NORM_ANGLE(wp->ang - mp[i].ang);
            }

        // find the distance to the target (player)
        dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

        if (dist != 0)
            wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

        wu->xchange = MOVEx(wp->xvel, wp->ang);
        wu->ychange = MOVEy(wp->xvel, wp->ang);
        wu->zchange = wp->zvel;

        MissileSetPos(w, DoNapalm, mp[i].dist_out);

        sp->clipdist = oclipdist;

        u->Counter = 0;

        }
    return(0);
    }

int
InitSpellMirv(PLAYERp pp)
    {
    short SpriteNum;
    SPRITEp sp;
    USERp u;
    short oclipdist;

    PlaySound(DIGI_MIRVFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_none);

    SpriteNum = SpawnSprite(STAT_MISSILE, FIREBALL1, s_Mirv, pp->cursectnum,
        pp->posx, pp->posy, pp->posz + Z(12), pp->pang, MIRV_VELOCITY);

    sp = &sprite[SpriteNum];
    u = User[SpriteNum];

    PlaySound(DIGI_MIRVWIZ, &sp->x, &sp->y, &sp->z, v3df_follow);
    Set3DSoundOwner(SpriteNum);

    //sp->owner = pp->SpriteP - sprite;
    SetOwner(pp->SpriteP - sprite, SpriteNum);
    sp->shade = -40;
    sp->xrepeat = 72;
    sp->yrepeat = 72;
    sp->clipdist = 32L >> 2;
    sp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
    SET(sp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    u->floor_dist = Z(16);
    u->ceiling_dist = Z(16);
    u->Dist = 200;

    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    u->xchange = MOVEx(sp->xvel, sp->ang);
    u->ychange = MOVEy(sp->xvel, sp->ang);
    u->zchange = sp->zvel;

    MissileSetPos(SpriteNum, DoMirv, 600);
    pp->SpriteP->clipdist = oclipdist;

    u->Counter = 0;
    return(0);
    }

UNIT_CODE(ai_ninja) int
InitEnemyMirv(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    short w;
    int dist;

    PlaySound(DIGI_MIRVFIRE, &sp->x, &sp->y, &sp->z, v3df_none);

    w = SpawnSprite(STAT_MISSILE, MIRV_METEOR, s_Mirv, sp->sectnum,
        sp->x, sp->y, SPRITEp_TOS(sp) + DIV4(SPRITEp_SIZE_Z(sp)), sp->ang, MIRV_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    PlaySound(DIGI_MIRVWIZ, &wp->x, &wp->y, &wp->z, v3df_follow);
    Set3DSoundOwner(w);

    SetOwner(SpriteNum, w);
    wp->shade = -40;
    wp->xrepeat = 72;
    wp->yrepeat = 72;
    wp->clipdist = 32L >> 2;

    SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
    RESET(wp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

    wu->floor_dist = Z(16);
    wu->ceiling_dist = Z(16);
    wu->Dist = 200;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    MissileSetPos(w, DoMirv, 600);

    // find the distance to the target (player)
    dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;
    return(0);
    }


int
InitSwordAttack(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite],tu;
    SPRITEp sp = NULL;
    short i, nexti;
    unsigned stat;
    int dist;
    short reach,face;

    PlaySound(DIGI_SWORDSWOOSH, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    if (TEST(pp->Flags, PF_DIVING))
        {
        short bubble;
        SPRITEp bp;
        int nx,ny;
        short random_amt;

        static SHORT dangs[] =
            {
            -256, -128, 0, 128, 256
            };

        for (i = 0; i < (int)SIZ(dangs); i++)
            {
            if (RANDOM_RANGE(1000) < 500) continue; // Don't spawn bubbles every time
            bubble = SpawnBubble(pp->SpriteP - sprite);
            if (bubble >= 0)
                {
                bp = &sprite[bubble];

                bp->ang = pp->pang;

                random_amt = (RANDOM_P2(32<<8)>>8) - 16;

                // back it up a bit to get it out of your face
                nx = MOVEx((1024+256)*3, NORM_ANGLE(bp->ang + dangs[i] + random_amt));
                ny = MOVEy((1024+256)*3, NORM_ANGLE(bp->ang + dangs[i] + random_amt));

                move_missile(bubble, nx, ny, 0L, u->ceiling_dist, u->floor_dist, CLIPMASK_PLAYER, 1);
                }
            }
        }

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            sp = &sprite[i];

            //if (pp->SpriteP == sp) // UnderSprite was getting hit
            //    break;
            if (User[i]->PlayerP == pp)
                break;

            if (!TEST(sp->extra, SPRX_PLAYER_OR_ENEMY))
                continue;

            dist = Distance(pp->posx, pp->posy, sp->x, sp->y);

            reach = 1000; // !JIM! was 800
            face = 200;

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, pp->SpriteP, reach) && PLAYER_FACING_RANGE(pp, sp, face))
                {
                if (SpriteOverlapZ(pp->PlayerSprite, i, Z(20)))
                    {
                    if (FAFcansee(sp->x,sp->y,SPRITEp_MID(sp),sp->sectnum,pp->SpriteP->x,pp->SpriteP->y,SPRITEp_MID(pp->SpriteP),pp->SpriteP->sectnum))
                       DoDamage(i, pp->PlayerSprite);
                    }
                }
            }
        }

    // all this is to break glass
        {
        short hitsect, hitwall, hitsprite, daang;
        int hitx, hity, hitz, daz;

        daang = pp->pang;
        daz = ((100 - pp->horiz) * 2000) + (RANDOM_RANGE(24000) - 12000);

        FAFhitscan(pp->posx, pp->posy, pp->posz, pp->cursectnum,       // Start position
            sintable[NORM_ANGLE(daang + 512)],      // X vector of 3D ang
            sintable[NORM_ANGLE(daang)],    // Y vector of 3D ang
            daz,                            // Z vector of 3D ang
            &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

        if (hitsect < 0)
            return(0);

        if (FindDistance3D(pp->posx - hitx, pp->posy - hity, (pp->posz - hitz)>>4) < 700)
            {

            if (hitsprite >= 0)
                {
                extern STATE s_TrashCanPain[];
                SPRITEp hsp = &sprite[hitsprite];
                tu = User[hitsprite];

		if (tu)	// JBF: added null check
                switch(tu->ID)
                    {
                    case ZILLA_RUN_R0:
                        SpawnSwordSparks(pp, hitsect, -1, hitx, hity, hitz, daang);
                        PlaySound(DIGI_SWORDCLANK, &hitx, &hity, &hitz, v3df_none);
                    break;
                    case TRASHCAN:
                        if(tu->WaitTics <= 0)
                            {
                            tu->WaitTics = SEC(2);
                            ChangeState(hitsprite,s_TrashCanPain);
                            }
                        SpawnSwordSparks(pp, hitsect, -1, hitx, hity, hitz, daang);
                        PlaySound(DIGI_SWORDCLANK, &hitx, &hity, &hitz, v3df_none);
                        PlaySound(DIGI_TRASHLID, &sp->x, &sp->y, &sp->z, v3df_none);
                    break;
                    case PACHINKO1:
                    case PACHINKO2:
                    case PACHINKO3:
                    case PACHINKO4:
                    case 623:
                        SpawnSwordSparks(pp, hitsect, -1, hitx, hity, hitz, daang);
                        PlaySound(DIGI_SWORDCLANK, &hitx, &hity, &hitz, v3df_none);
                    break;
                    }

                if (sprite[hitsprite].lotag == TAG_SPRITE_HIT_MATCH)
                    {
                    if (MissileHitMatch(-1, WPN_STAR, hitsprite))
                        return(0);
                    }

                if (TEST(hsp->extra, SPRX_BREAKABLE))
                    {
                    HitBreakSprite(hitsprite,0);
                    }

                // hit a switch?
                if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
                    {
                    ShootableSwitch(hitsprite,-1);
                    }

                }

            if (hitwall >= 0)
                {
                if (wall[hitwall].nextsector >= 0)
                    {
                    if (TEST(sector[wall[hitwall].nextsector].ceilingstat, CEILING_STAT_PLAX))
                        {
                        if (hitz < sector[wall[hitwall].nextsector].ceilingz)
                            {
                            return(0);
                            }
                        }
                    }

                if (wall[hitwall].lotag == TAG_WALL_BREAK)
                    {
                    HitBreakWall(&wall[hitwall], hitx, hity, hitz, daang, u->ID);
                    }
                // hit non breakable wall - do sound and puff
                else
                    {
                    SpawnSwordSparks(pp, hitsect, hitwall, hitx, hity, hitz, daang);
                    PlaySound(DIGI_SWORDCLANK, &hitx, &hity, &hitz, v3df_none);
                    }
                }
            }
        }

    return (0);
    }

int
InitFistAttack(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite],tu;
    SPRITEp sp = NULL;
    short i, nexti;
    unsigned stat;
    int dist;
    short reach,face;

    PlaySound(DIGI_STAR, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    if (TEST(pp->Flags, PF_DIVING))
        {
        short bubble;
        SPRITEp bp;
        int nx,ny;
        short random_amt;

        static SHORT dangs[] =
            {
            -128,128
            };

        for (i = 0; i < (int)SIZ(dangs); i++)
            {
            bubble = SpawnBubble(pp->SpriteP - sprite);
            if (bubble >= 0)
                {
                bp = &sprite[bubble];

                bp->ang = pp->pang;

                random_amt = (RANDOM_P2(32<<8)>>8) - 16;

                // back it up a bit to get it out of your face
                nx = MOVEx((1024+256)*3, NORM_ANGLE(bp->ang + dangs[i] + random_amt));
                ny = MOVEy((1024+256)*3, NORM_ANGLE(bp->ang + dangs[i] + random_amt));

                move_missile(bubble, nx, ny, 0L, u->ceiling_dist, u->floor_dist, CLIPMASK_PLAYER, 1);
                }
            }
        }

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            sp = &sprite[i];

            //if (pp->SpriteP == sp) // UnderSprite was getting hit
            //    break;
            if (User[i]->PlayerP == pp)
                break;

            if (!TEST(sp->extra, SPRX_PLAYER_OR_ENEMY))
                continue;

            dist = Distance(pp->posx, pp->posy, sp->x, sp->y);

            if (pp->InventoryActive[2]) // Shadow Bombs give you demon fist
                {
                face = 190;
                reach = 2300;
                }
            else
                {
                reach = 1000;
                face = 200;
                }

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, pp->SpriteP, reach) && PLAYER_FACING_RANGE(pp, sp, face))
                {
                if (SpriteOverlapZ(pp->PlayerSprite, i, Z(20)) || face == 190)
                    {
                    if (FAFcansee(sp->x,sp->y,SPRITEp_MID(sp),sp->sectnum,pp->SpriteP->x,pp->SpriteP->y,SPRITEp_MID(pp->SpriteP),pp->SpriteP->sectnum))
                        DoDamage(i, pp->PlayerSprite);
                    if (face == 190)
                        {
                        SpawnDemonFist(i);
                        }
                    }
                }
            }
        }


    // all this is to break glass
        {
        short hitsect, hitwall, hitsprite, daang;
        int hitx, hity, hitz, daz;

        daang = pp->pang;
        daz = ((100 - pp->horiz) * 2000) + (RANDOM_RANGE(24000) - 12000);

        FAFhitscan(pp->posx, pp->posy, pp->posz, pp->cursectnum,       // Start position
            sintable[NORM_ANGLE(daang + 512)],      // X vector of 3D ang
            sintable[NORM_ANGLE(daang)],    // Y vector of 3D ang
            daz,                            // Z vector of 3D ang
            &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

        if (hitsect < 0)
            return(0);

        if (FindDistance3D(pp->posx - hitx, pp->posy - hity, (pp->posz - hitz)>>4) < 700)
            {

            if (hitsprite >= 0)
                {
                extern STATE s_TrashCanPain[];
                SPRITEp hsp = &sprite[hitsprite];
                tu = User[hitsprite];

		if (tu)		// JBF: added null check
                switch(tu->ID)
                    {
                    case ZILLA_RUN_R0:
                        SpawnSwordSparks(pp, hitsect, -1, hitx, hity, hitz, daang);
                        PlaySound(DIGI_ARMORHIT, &hitx, &hity, &hitz, v3df_none);
                    break;
                    case TRASHCAN:
                        if(tu->WaitTics <= 0)
                            {
                            tu->WaitTics = SEC(2);
                            ChangeState(hitsprite,s_TrashCanPain);
                            }
                        SpawnSwordSparks(pp, hitsect, -1, hitx, hity, hitz, daang);
                        PlaySound(DIGI_ARMORHIT, &hitx, &hity, &hitz, v3df_none);
                        PlaySound(DIGI_TRASHLID, &sp->x, &sp->y, &sp->z, v3df_none);
                    break;
                    case PACHINKO1:
                    case PACHINKO2:
                    case PACHINKO3:
                    case PACHINKO4:
                    case 623:
                        SpawnSwordSparks(pp, hitsect, -1, hitx, hity, hitz, daang);
                        PlaySound(DIGI_ARMORHIT, &hitx, &hity, &hitz, v3df_none);
                    break;
                    }

                if (sprite[hitsprite].lotag == TAG_SPRITE_HIT_MATCH)
                    {
                    if (MissileHitMatch(-1, WPN_STAR, hitsprite))
                        return(0);
                    }

                if (TEST(hsp->extra, SPRX_BREAKABLE))
                    {
                    HitBreakSprite(hitsprite,0);
                    }

                // hit a switch?
                if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
                    {
                    ShootableSwitch(hitsprite,-1);
                    }

                switch (hsp->picnum)
                    {
                    case 5062:
                    case 5063:
                    case 4947:
                        SpawnSwordSparks(pp, hitsect, -1, hitx, hity, hitz, daang);
                        PlaySound(DIGI_ARMORHIT, &hitx, &hity, &hitz, v3df_none);
                        if(RANDOM_RANGE(1000) > 700)
                            PlayerUpdateHealth(pp,1); // Give some health
                        SET(hsp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
                        break;
                    }
                }


            if (hitwall >= 0)
                {
                if (wall[hitwall].nextsector >= 0)
                    {
                    if (TEST(sector[wall[hitwall].nextsector].ceilingstat, CEILING_STAT_PLAX))
                        {
                        if (hitz < sector[wall[hitwall].nextsector].ceilingz)
                            {
                            return(0);
                            }
                        }
                    }

                if (wall[hitwall].lotag == TAG_WALL_BREAK)
                    {
                    HitBreakWall(&wall[hitwall], hitx, hity, hitz, daang, u->ID);
                    }
                // hit non breakable wall - do sound and puff
                else
                    {
                    SpawnSwordSparks(pp, hitsect, hitwall, hitx, hity, hitz, daang);
                    PlaySound(DIGI_ARMORHIT, &hitx, &hity, &hitz, v3df_none);
                    if (PlayerTakeDamage(pp, -1))
                        {
                        PlayerUpdateHealth(pp, -(RANDOM_RANGE(2<<8)>>8));
                        PlayerCheckDeath(pp, -1);
                        }
                    }
                }
            }

        return (0);
        }
    }

