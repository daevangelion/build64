/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/weapon.c (part 3) at befcdd0; see game/sw/LICENSE. */
// b64: part of weapon.c (weapon_p.h); the include lines and the
// preprocessor directives of the parts before it, replayed
#include "build.h"
#include "keys.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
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
                #define STAR_STICK_RNUM 400
                #define STAR_BOUNCE_RNUM 600
    #define MINE_DETONATE_STATE 99
        #if 0
        #endif
    #if 0
    #endif
        #define MINE_SHRAP_DIST_MAX 20000
    #if 0
    #endif
    #if 0
    #endif
#define WORM 1
#if WORM == 1
#endif
#if WORM == 2
#endif
    #if 0
    #endif
    #define RINGMOVETICS (MISSILEMOVETICS * 2)
    #define RING_OUTER_DIST 3200
    #define RING_INNER_DIST 800
    #if 0
    #endif
#if 0
#else
    #define SERP_RING_DIST 2800 // Was 3500
#endif
#if 0
    #define NUM_SERP_RING 2
#endif
// b64: end of the replay

int
InitSumoNapalm(short SpriteNum)
    {
    short w;
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    short dist;
    short i,j,ang;
    short oclipdist;

    typedef struct
        {
        int dist_over, dist_out;
        short ang;
        } MISSILE_PLACEMENT;

    static MISSILE_PLACEMENT mp[] =
        {
        {0, 1100, 0},
        };

    PlaySound(DIGI_NAPFIRE, &sp->x, &sp->y, &sp->z, v3df_none);

    ang = sp->ang;
    for (j=0;j<4;j++ )
        {
        for (i = 0; i < (int)SIZ(mp); i++)
            {
            w = SpawnSprite(STAT_MISSILE, FIREBALL1, s_Napalm, sp->sectnum,
                sp->x, sp->y, SPRITEp_TOS(sp), ang, NAPALM_VELOCITY);

            wp = &sprite[w];
            wu = User[w];

            wp->hitag = LUMINOUS; //Always full brightness
            if(i==0) // Only attach sound to first projectile
              {
              PlaySound(DIGI_NAPWIZ, &wp->x, &wp->y, &wp->z, v3df_follow);
              Set3DSoundOwner(w);
              }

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
        ang += 512;
        }
    return(0);
    }

int
InitSumoSkull(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP, np;
    USERp u = User[SpriteNum], nu;
    short new;

    extern STATE s_SkullExplode[];
    extern STATE s_SkullWait[];
    extern STATEp sg_SkullWait[];
    extern ATTRIBUTE SkullAttrib;


    PlaySound(DIGI_SERPSUMMONHEADS, &sp->x, &sp->y, &sp->z, v3df_none);

    new = SpawnSprite(STAT_ENEMY, SKULL_R0, &s_SkullWait[0], sp->sectnum, sp->x, sp->y, SPRITEp_MID(sp), sp->ang, 0);

    np = &sprite[new];
    nu = User[new];

    np->xvel = 500;
    SetOwner(SpriteNum, new);
    np->shade = -20;
    np->xrepeat = 64;
    np->yrepeat = 64;
    np->pal = 0;

    // randomize the head turning angle
    np->ang = RANDOM_P2(2048<<5)>>5;

    // control direction of spinning
    FLIP(u->Flags, SPR_BOUNCE);
    SET(nu->Flags, TEST(u->Flags, SPR_BOUNCE));

    nu->StateEnd = s_SkullExplode;
    nu->Rot = sg_SkullWait;

    nu->Attrib = &SkullAttrib;
    DoActorSetSpeed(SpriteNum, NORM_SPEED);
    nu->Counter = RANDOM_P2(2048);
    nu->sz = np->z;
    nu->Health = 100;

    // defaults do change the statnum
    EnemyDefaults(new, NULL, NULL);
    //change_sprite_stat(new, STAT_SKIP4);
    SET(np->extra, SPRX_PLAYER_OR_ENEMY);

    np->clipdist = (128+64) >> 2;
    SET(nu->Flags, SPR_XFLIP_TOGGLE);
    SET(np->cstat, CSTAT_SPRITE_YCENTER);

    nu->Radius = 400;
    return (0);
    }

int
InitSumoStompAttack(short SpriteNum)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = &sprite[SpriteNum],tsp;
    short i, nexti;
    unsigned stat;
    int dist;
    short reach;


    PlaySound(DIGI_30MMEXPLODE, &sp->x, &sp->y, &sp->z, v3df_dontpan|v3df_doppler);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            tsp = &sprite[i];

            if (tsp != u->tgt_sp)
                break;

            if (!TEST(tsp->extra, SPRX_PLAYER_OR_ENEMY))
                continue;

            dist = Distance(sp->x, sp->y, tsp->x, tsp->y);

            reach = 16384;

            if (dist < CLOSE_RANGE_DIST_FUDGE(tsp, sp, reach))
                {
                if (FAFcansee(tsp->x,tsp->y,SPRITEp_MID(tsp),tsp->sectnum,sp->x,sp->y,SPRITEp_MID(sp),sp->sectnum))
                    DoDamage(i, SpriteNum);
                }
            }
        }


    return (0);
    }

int
InitMiniSumoClap(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    int dist;
    short reach;


    if (!u->tgt_sp) return(0);

    dist = Distance(sp->x, sp->y, u->tgt_sp->x, u->tgt_sp->y);

    reach = 10000;

    if (dist < CLOSE_RANGE_DIST_FUDGE(u->tgt_sp, sp, 1000))
        {
        if (SpriteOverlapZ(SpriteNum, u->tgt_sp - sprite, Z(20)))
            {
            if (FAFcansee(u->tgt_sp->x,u->tgt_sp->y,SPRITEp_MID(u->tgt_sp),u->tgt_sp->sectnum,sp->x,sp->y,SPRITEp_MID(sp),sp->sectnum))
                {
                PlaySound(DIGI_CGTHIGHBONE,&sp->x,&sp->y,&sp->z,v3df_follow|v3df_dontpan);
                DoDamage(u->tgt_sp - sprite, SpriteNum);
                }
            }
        } else
    if (dist < CLOSE_RANGE_DIST_FUDGE(u->tgt_sp, sp, reach))
        {
        if (FAFcansee(u->tgt_sp->x,u->tgt_sp->y,SPRITEp_MID(u->tgt_sp),u->tgt_sp->sectnum,sp->x,sp->y,SPRITEp_MID(sp),sp->sectnum))
            {
            PlaySound(DIGI_30MMEXPLODE, &sp->x, &sp->y, &sp->z, v3df_none);
            SpawnFireballFlames(SpriteNum, u->tgt_sp - sprite);
            }
        }

    return(0);
    }

int
WeaponAutoAim(SPRITEp sp, short Missile, short ang, BOOL test)
    {
    USERp wu = User[Missile];
    USERp u = User[sp - sprite];
    SPRITEp wp = &sprite[Missile];
    short hitsprite = -1;
    int dist;
    int zh;

    //return(-1);

    #if 0
    //formula for leading a player
    dist = Distance(sp->x, sp->y, hp->x, hp->y);
    time_to_target = dist/wp->xvel;
    lead_dist = time_to_target*hp->vel;
    #endif

    if (u && u->PlayerP)
        {
        if (!TEST(u->PlayerP->Flags, PF_AUTO_AIM))
            {
            return(-1);
            }
        }

    if ((hitsprite = DoPickTarget(sp, ang, test)) != -1)
        {
        SPRITEp hp = &sprite[hitsprite];
        USERp hu = User[hitsprite];

        wu->WpnGoal = hitsprite;
        SET(hu->Flags, SPR_TARGETED);
        SET(hu->Flags, SPR_ATTACKED);

        wp->ang = NORM_ANGLE(getangle(hp->x - wp->x, hp->y - wp->y));
        dist = FindDistance2D(wp->x - hp->x, wp->y - hp->y);

        if (dist != 0)
            {
            #if 1
            int tos, diff, siz;

            tos = SPRITEp_TOS(hp);
            diff = wp->z - tos;
            siz = SPRITEp_SIZE_Z(hp);

            // hitsprite is below
            if (diff < -Z(50))
                zh = tos + DIV2(siz);
            else
            // hitsprite is above
            if (diff > Z(50))
                zh = tos + DIV8(siz);
            else
                zh = tos + DIV4(siz);

            wp->zvel = (wp->xvel * (zh - wp->z)) / dist;
            #else
            zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));
            wp->zvel = (wp->xvel * (zh - wp->z)) / dist;
            #endif
            }
        }

    return (hitsprite);
    }

int
WeaponAutoAimZvel(SPRITEp sp, short Missile, int *zvel, short ang, BOOL test)
    {
    USERp wu = User[Missile];
    USERp u = User[sp - sprite];
    SPRITEp wp = &sprite[Missile];
    short hitsprite = -1;
    int dist;
    int zh;

    //return(-1);

    #if 0
    //formula for leading a player
    dist = Distance(sp->x, sp->y, hp->x, hp->y);
    time_to_target = dist/wp->xvel;
    lead_dist = time_to_target*hp->vel;
    #endif

    if (u && u->PlayerP)
        {
        if (!TEST(u->PlayerP->Flags, PF_AUTO_AIM))
            {
            return(-1);
            }
        }

    if ((hitsprite = DoPickTarget(sp, ang, test)) != -1)
        {
        SPRITEp hp = &sprite[hitsprite];
        USERp hu = User[hitsprite];

        wu->WpnGoal = hitsprite;
        SET(hu->Flags, SPR_TARGETED);
        SET(hu->Flags, SPR_ATTACKED);

        wp->ang = NORM_ANGLE(getangle(hp->x - wp->x, hp->y - wp->y));
        //dist = FindDistance2D(wp->x, wp->y, hp->x, hp->y);
        dist = FindDistance2D(wp->x - hp->x, wp->y - hp->y);

        if (dist != 0)
            {
            #if 1
            int tos, diff, siz;

            tos = SPRITEp_TOS(hp);
            diff = wp->z - tos;
            siz = SPRITEp_SIZE_Z(hp);

            // hitsprite is below
            if (diff < -Z(50))
                zh = tos + DIV2(siz);
            else
            // hitsprite is above
            if (diff > Z(50))
                zh = tos + DIV8(siz);
            else
                zh = tos + DIV4(siz);

            *zvel = (wp->xvel * (zh - wp->z)) / dist;
            #else
            zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));
            wp->zvel = (wp->xvel * (zh - wp->z)) / dist;
            #endif
            }
        }

    return (hitsprite);
    }


int
AimHitscanToTarget(SPRITEp sp, int *z, short *ang, int z_ratio)
    {
    USERp u = User[sp - sprite];
    short hitsprite = -1;
    int dist;
    int zh;
    int xvect;
    int yvect;
    SPRITEp hp;
    USERp hu;

    if (!u->tgt_sp)
        return(-1);

    hitsprite = u->tgt_sp - sprite;
    hp = &sprite[hitsprite];
    hu = User[hitsprite];

    SET(hu->Flags, SPR_TARGETED);
    SET(hu->Flags, SPR_ATTACKED);

    // Global set by DoPickTarget
    *ang = getangle(hp->x - sp->x, hp->y - sp->y);

    // find the distance to the target
    dist = ksqrt(SQ(sp->x - hp->x) + SQ(sp->y - hp->y));

    if (dist != 0)
        {
        zh = SPRITEp_UPPER(hp);

        xvect = sintable[NORM_ANGLE(*ang + 512)];
        yvect = sintable[NORM_ANGLE(*ang)];

        if (hp->x - sp->x != 0)
            //*z = xvect * ((zh - *z)/(hp->x - sp->x));
            *z = scale(xvect,zh - *z,hp->x - sp->x);
        else
        if (hp->y - sp->y != 0)
            //*z = yvect * ((zh - *z)/(hp->y - sp->y));
            *z = scale(yvect,zh - *z,hp->y - sp->y);
        else
            *z = 0;

        // so actors won't shoot straight up at you
        // need to be a bit of a distance away
        // before they have a valid shot
        if (labs(*z / dist) > z_ratio)
            {
            return(-1);
            }
        }


    return (hitsprite);
    }

int
WeaponAutoAimHitscan(SPRITEp sp, int *z, short *ang, BOOL test)
    {
    USERp u = User[sp - sprite];
    short hitsprite = -1;
    int dist;
    int zh;
    int xvect;
    int yvect;

    if (u && u->PlayerP)
        {
        if (!TEST(u->PlayerP->Flags, PF_AUTO_AIM))
            {
            return(-1);
            }
        }

    if ((hitsprite = DoPickTarget(sp, *ang, test)) != -1)
        {
        SPRITEp hp = &sprite[hitsprite];
        USERp hu = User[hitsprite];

        SET(hu->Flags, SPR_TARGETED);
        SET(hu->Flags, SPR_ATTACKED);

        // Global set by DoPickTarget
        //*ang = target_ang;
        *ang = NORM_ANGLE(getangle(hp->x - sp->x, hp->y - sp->y));

        // find the distance to the target
        dist = ksqrt(SQ(sp->x - hp->x) + SQ(sp->y - hp->y));

        if (dist != 0)
            {
            zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));

            xvect = sintable[NORM_ANGLE(*ang + 512)];
            yvect = sintable[NORM_ANGLE(*ang)];

            if (hp->x - sp->x != 0)
                //*z = xvect * ((zh - *z)/(hp->x - sp->x));
                *z = scale(xvect,zh - *z,hp->x - sp->x);
            else
            if (hp->y - sp->y != 0)
                //*z = yvect * ((zh - *z)/(hp->y - sp->y));
                *z = scale(yvect,zh - *z,hp->y - sp->y);
            else
                *z = 0;
            }
        }

    return (hitsprite);
    }

VOID
WeaponHitscanShootFeet(SPRITEp sp, SPRITEp hp, int *zvect)
    {
    int dist;
    int zh;
    int xvect;
    int yvect;
    int z;
    short ang;

    // Global set by DoPickTarget
    //*ang = target_ang;
    ang = NORM_ANGLE(getangle(hp->x - sp->x, hp->y - sp->y));

    // find the distance to the target
    dist = ksqrt(SQ(sp->x - hp->x) + SQ(sp->y - hp->y));

    if (dist != 0)
        {
        zh = SPRITEp_BOS(hp) + Z(20);
        z = sp->z;

        xvect = sintable[NORM_ANGLE(ang + 512)];
        yvect = sintable[NORM_ANGLE(ang)];

        if (hp->x - sp->x != 0)
            //*z = xvect * ((zh - *z)/(hp->x - sp->x));
            *zvect = scale(xvect,zh - z, hp->x - sp->x);
        else
        if (hp->y - sp->y != 0)
            //*z = yvect * ((zh - *z)/(hp->y - sp->y));
            *zvect = scale(yvect,zh - z, hp->y - sp->y);
        else
            *zvect = 0;
        }
    }

int
InitStar(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    int zvel;

    static short dang[] = {-12, 12};
//    static short dang[] = {-0, 0};
    unsigned char i;
    SPRITEp np;
    USERp nu;
    short nw;
    #define STAR_REPEAT  26
    #define STAR_HORIZ_ADJ 100L
    //#define STAR_HORIZ_ADJ 0

    PlayerUpdateAmmo(pp, u->WeaponNum, -3);

    nx = pp->posx;
    ny = pp->posy;

    nz = pp->posz + pp->bob_z + Z(8);

    PlaySound(DIGI_STAR, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, STAR1, s_Star, pp->cursectnum, nx, ny, nz, pp->pang, STAR_VELOCITY);
    wp = &sprite[w];
    wu = User[w];

    // Attach sound to moving shuriken  (* Screw off, yucky sound! *)
//    PlaySound(DIGI_STARWIZ, &wp->x, &wp->y, &wp->z, v3df_follow);
//    Set3DSoundOwner(w);

    //SET(wp->cstat, CSTAT_SPRITE_WALL);
    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = wp->xrepeat = STAR_REPEAT;
    wp->shade = -25;
    wp->clipdist = 32L >> 2;
    // wp->zvel was overflowing with this calculation - had to move to a local
    // long var
    zvel = ((100 - pp->horiz) * (HORIZ_MULT+STAR_HORIZ_ADJ));

    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 100;
    wu->Counter = 0;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    //SET(wu->Flags2, SPR2_BLUR_TAPER_SLOW);

    // zvel had to be tweaked alot for this weapon
    // MissileSetPos seemed to be pushing the sprite too far up or down when
    // the horizon was tilted.  Never figured out why.
    wp->zvel = zvel >> 1;
    if (MissileSetPos(w, DoStar, 1000))
        {
        KillSprite(w);
        return(0);
        }

    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) != -1)
        {
        zvel = wp->zvel;
        }

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    wu->ox = wp->x;
    wu->oy = wp->y;
    wu->oz = wp->z;

    for (i = 0; i < (int)SIZ(dang); i++)
        {
        nw = SpawnSprite(STAT_MISSILE, STAR1, s_Star, pp->cursectnum, nx, ny, nz, NORM_ANGLE(wp->ang + dang[i]), wp->xvel);
        np = &sprite[nw];
        nu = User[nw];

        SetOwner(wp->owner, nw);
        np->yrepeat = np->xrepeat = STAR_REPEAT;
        np->shade = wp->shade;

        np->extra = wp->extra;
        np->clipdist = wp->clipdist;
        nu->WeaponNum = wu->WeaponNum;
        nu->Radius = wu->Radius;
        nu->ceiling_dist = wu->ceiling_dist;
        nu->floor_dist = wu->floor_dist;
        nu->Flags2 = wu->Flags2;

        if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(np))
            SET(nu->Flags, SPR_UNDERWATER);

        zvel = ((100 - pp->horiz) * (HORIZ_MULT+STAR_HORIZ_ADJ));
        np->zvel = zvel >> 1;

        if (MissileSetPos(nw, DoStar, 1000))
            {
            KillSprite(nw);
            return(0);
            }

        // move the same as middle star
        zvel = wu->zchange;

        nu->xchange = MOVEx(np->xvel, np->ang);
        nu->ychange = MOVEy(np->xvel, np->ang);
        nu->zchange = zvel;

        nu->ox = np->x;
        nu->oy = np->y;
        nu->oz = np->z;
        }

    return (0);
    }

#if WORM == 1
VOID
InitHeartAttack(PLAYERp pp)
    {
    short SpriteNum;
    SPRITEp sp;
    USERp u;
    short i = 0;
    short oclipdist;

    typedef struct
        {
        int dist_over, dist_out;
        short ang;
        } MISSILE_PLACEMENT;

    static MISSILE_PLACEMENT mp[] =
        {
        {0, 1100, 0},
        };

    PlayerUpdateAmmo(pp, WPN_HEART, -1);

    SpriteNum = SpawnSprite(STAT_MISSILE_SKIP4, BLOOD_WORM, s_BloodWorm, pp->cursectnum,
        pp->posx, pp->posy, pp->posz + Z(12), pp->pang, BLOOD_WORM_VELOCITY*2);

    sp = &sprite[SpriteNum];
    u = User[SpriteNum];

    sp->hitag = LUMINOUS; //Always full brightness

    //sp->owner = pp->SpriteP - sprite;
    SetOwner(pp->SpriteP - sprite, SpriteNum);
    sp->shade = -10;
    sp->xrepeat = 52;
    sp->yrepeat = 52;
    sp->clipdist = 0;
    sp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    SET(u->Flags2, SPR2_DONT_TARGET_OWNER);
    SET(sp->cstat, CSTAT_SPRITE_INVISIBLE);

    u->floor_dist = Z(1);
    u->ceiling_dist = Z(1);
    u->Dist = 200;

    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 1;

    u->xchange = MOVEx(sp->xvel, sp->ang);
    u->ychange = MOVEy(sp->xvel, sp->ang);
    u->zchange = sp->zvel;

    #if 0
    if (MissileSetPos(SpriteNum, DoBloodWorm, mp[i].dist_out))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(SpriteNum);
        continue;
        }
    #endif

    MissileSetPos(SpriteNum, DoBloodWorm, mp[i].dist_out);

    pp->SpriteP->clipdist = oclipdist;
    u->Counter = 0;
    u->Counter2 = 0;
    u->Counter3 = 0;
    u->WaitTics = 0;
    }
#endif

#if WORM == 2
VOID
InitHeartAttack(PLAYERp pp)
    {
    short SpriteNum;
    SPRITEp sp;
    USERp u;
    short i = 0;
    short oclipdist;

    typedef struct
        {
        int dist_over, dist_out;
        short ang;
        } MISSILE_PLACEMENT;

    static MISSILE_PLACEMENT mp[] =
        {
        {0, 1100, 0},
        };

    PlayerUpdateAmmo(pp, WPN_HEART, -1);

    SpriteNum = SpawnSprite(STAT_MISSILE_SKIP4, BLOOD_WORM, s_BloodWorm, pp->cursectnum,
        pp->posx, pp->posy, pp->posz + Z(12), pp->pang, BLOOD_WORM_VELOCITY*2);

    sp = &sprite[SpriteNum];
    u = User[SpriteNum];

    sp->hitag = LUMINOUS; //Always full brightness

    //sp->owner = pp->SpriteP - sprite;
    SetOwner(pp->SpriteP - sprite, SpriteNum);
    sp->shade = -10;
    sp->xrepeat = 52;
    sp->yrepeat = 52;
    sp->clipdist = (256) >> 2; // same size a zombie
    sp->zvel = 0;
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    SET(u->Flags2, SPR2_DONT_TARGET_OWNER);
    SET(sp->cstat, CSTAT_SPRITE_INVISIBLE);

    u->floor_dist = Z(1);
    u->ceiling_dist = Z(1);
    u->Dist = 200;

    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 1;

    u->xchange = MOVEx(sp->xvel, sp->ang);
    u->ychange = MOVEy(sp->xvel, sp->ang);
    u->zchange = sp->zvel;

    MissileSetPos(SpriteNum, DoBloodWorm, 1100);

    pp->SpriteP->clipdist = oclipdist;
    u->Counter = 0;
    u->Counter2 = 0;
    u->Counter3 = 0;
    u->WaitTics = 0;
    }
#endif

int ContinueHitscan(PLAYERp pp, short sectnum, int x, int y, int z, short ang, int xvect, int yvect, int zvect)
    {
    short j;
    short hitsect, hitwall, hitsprite;
    int hitx, hity, hitz;
    USERp u = User[pp->PlayerSprite];

    FAFhitscan(x, y, z, sectnum,
        xvect, yvect, zvect,
        &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

    if (hitsect < 0)
        return(0);

    if (hitsprite < 0 && hitwall < 0)
        {
        if (labs(hitz - sector[hitsect].ceilingz) <= Z(1))
            {
            hitz += Z(16);
            if (TEST(sector[hitsect].ceilingstat, CEILING_STAT_PLAX))
                return(0);
            }
        else
        if (labs(hitz - sector[hitsect].floorz) <= Z(1))
            {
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
            HitBreakWall(&wall[hitwall], hitx, hity, hitz, ang, u->ID);
            return(0);
            }

        QueueHole(ang,hitsect,hitwall,hitx,hity,hitz);
        }

    // hit a sprite?
    if (hitsprite >= 0)
        {
        SPRITEp hsp = &sprite[hitsprite];

        if (hsp->lotag == TAG_SPRITE_HIT_MATCH)
            {
            if (MissileHitMatch(-1, WPN_SHOTGUN, hitsprite))
                return(0);
            }

        if (TEST(hsp->extra, SPRX_BREAKABLE))
            {
            HitBreakSprite(hitsprite,0);
            return(0);
            }

        if (BulletHitSprite(pp->SpriteP, hitsprite, hitsect, hitwall, hitx, hity, hitz, 0))
            return(0);

        // hit a switch?
        if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
            {
            ShootableSwitch(hitsprite,-1);
            }
        }

    j = SpawnShotgunSparks(pp, hitsect, hitwall, hitx, hity, hitz, ang);
    DoHitscanDamage(j, hitsprite);

    return(0);
    }

int
InitShotgun(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    short daang,ndaang, i, j;
    short hitsect, hitwall, hitsprite, nsect;
    int hitx, hity, hitz, daz, ndaz;
    int nx,ny,nz;
    int xvect,yvect,zvect;
    short cstat = 0;
    SPRITEp sp;

    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_RIOTFIRE2, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    if (pp->WpnShotgunAuto)
        {
        switch (pp->WpnShotgunType)
            {
            case 1:
                pp->WpnShotgunAuto--;
            }
        }

    nx = pp->posx;
    ny = pp->posy;
    daz = nz = pp->posz + pp->bob_z;
    nsect = pp->cursectnum;
    sp = pp->SpriteP;

    daang = 64;
    if (WeaponAutoAimHitscan(sp, &daz, &daang, FALSE) != -1)
        {
        }
    else
        {
        daz = (100 - pp->horiz) * 2000;
        daang = pp->pang;
        }

    for (i = 0; i < 12; i++)
        {
        if(pp->WpnShotgunType == 0)
            {
            ndaz = daz + (RANDOM_RANGE(Z(120)) - Z(45));
            ndaang = NORM_ANGLE(daang + (RANDOM_RANGE(30) - 15));
            } else
            {
            ndaz = daz + (RANDOM_RANGE(Z(200)) - Z(65));
            ndaang = NORM_ANGLE(daang + (RANDOM_RANGE(70) - 30));
            }

        xvect = sintable[NORM_ANGLE(ndaang + 512)];
        yvect = sintable[NORM_ANGLE(ndaang)];
        zvect = ndaz;
        FAFhitscan(nx, ny, nz, nsect,               // Start position
            xvect, yvect, zvect,
            &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

        if (hitsect < 0)
            {
            ////DSPRINTF(ds,"PROBLEM! - FAFhitscan returned a bad hitsect");
            //MONO_PRINT(ds);
            continue;
            }

        if (hitsprite < 0 && hitwall < 0)
            {
            if (labs(hitz - sector[hitsect].ceilingz) <= Z(1))
                {
                hitz += Z(16);
                SET(cstat, CSTAT_SPRITE_YFLIP);

                if (TEST(sector[hitsect].ceilingstat, CEILING_STAT_PLAX))
                    continue;

                if (SectorIsUnderwaterArea(hitsect))
                    {
                    WarpToSurface(&hitsect, &hitx, &hity, &hitz);
                    ContinueHitscan(pp, hitsect, hitx, hity, hitz, ndaang, xvect, yvect, zvect);
                    continue;
                    }
                }
            else
            if (labs(hitz - sector[hitsect].floorz) <= Z(1))
                {
                if (TEST(sector[hitsect].extra, SECTFX_LIQUID_MASK) != SECTFX_LIQUID_NONE)
                    {
                    SpawnSplashXY(hitx,hity,hitz,hitsect);

                    if (SectorIsDiveArea(hitsect))
                        {
                        WarpToUnderwater(&hitsect, &hitx, &hity, &hitz);
                        ContinueHitscan(pp, hitsect, hitx, hity, hitz, ndaang, xvect, yvect, zvect);
                        }

                    continue;
                    }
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
                        continue;
                        }
                    }
                }

            if (wall[hitwall].lotag == TAG_WALL_BREAK)
                {
                HitBreakWall(&wall[hitwall], hitx, hity, hitz, ndaang, u->ID);
                continue;
                }

            QueueHole(ndaang,hitsect,hitwall,hitx,hity,hitz);
            }

        // hit a sprite?
        if (hitsprite >= 0)
            {
            SPRITEp hsp = &sprite[hitsprite];
            USERp hu = User[hitsprite];

            if (hu && hu->ID == TRASHCAN)	// JBF: added null check
                {
                extern STATE s_TrashCanPain[];

                PlaySound(DIGI_TRASHLID, &sp->x, &sp->y, &sp->z, v3df_none);
                if(hu->WaitTics <= 0)
                    {
                    hu->WaitTics = SEC(2);
                    ChangeState(hitsprite,s_TrashCanPain);
                    }
                }

            if (hsp->lotag == TAG_SPRITE_HIT_MATCH)
                {
                if (MissileHitMatch(-1, WPN_SHOTGUN, hitsprite))
                    continue;
                }

            if (TEST(hsp->extra, SPRX_BREAKABLE))
                {
                HitBreakSprite(hitsprite,0);
                continue;
                }

            if (BulletHitSprite(pp->SpriteP, hitsprite, hitsect, hitwall, hitx, hity, hitz, SHOTGUN_SMOKE))
                continue;

            // hit a switch?
            if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
                {
                ShootableSwitch(hitsprite,-1);
                }
            }

        j = SpawnShotgunSparks(pp, hitsect, hitwall, hitx, hity, hitz, ndaang);
        DoHitscanDamage(j, hitsprite);
        }

    DoPlayerBeginRecoil(pp, SHOTGUN_RECOIL_AMT);
    return (0);
    }

int
InitLaser(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    short oclipdist;

    DoPlayerBeginRecoil(pp, RAIL_RECOIL_AMT);

    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_RIOTFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    nx = pp->posx;
    ny = pp->posy;

    nz = pp->posz + pp->bob_z + Z(8);

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, s_Laser, pp->cursectnum,
        nx, ny, nz, pp->pang, 300);

    wp = &sprite[w];
    wu = User[w];

    wp->hitag = LUMINOUS; //Always full brightness
    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 52;
    wp->xrepeat = 52;
    wp->shade = -15;
    wp->clipdist = 64L>>2;

    // the slower the missile travels the less of a zvel it needs
    wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
    wp->zvel /= 4;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 200;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    // at certain angles the clipping box was big enough to block the
    // initial positioning of the fireball.
    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 900);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    // the slower the missile travels the less of a zvel it needs
    // move it 1200 dist in increments - works better
    if (MissileSetPos(w, DoLaserStart, 300))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }
    if (MissileSetPos(w, DoLaserStart, 300))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }
    if (MissileSetPos(w, DoLaserStart, 300))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }
    if (MissileSetPos(w, DoLaserStart, 300))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }

    pp->SpriteP->clipdist = oclipdist;

    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 5);
        }

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    return (0);
    }



int
InitRail(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    short oclipdist;
    int zvel;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    DoPlayerBeginRecoil(pp, RAIL_RECOIL_AMT);

    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_RAILFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    nx = pp->posx;
    ny = pp->posy;

    nz = pp->posz + pp->bob_z + Z(11);

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R1, &s_Rail[0][0], pp->cursectnum,
        nx, ny, nz, pp->pang, 1200);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 52;
    wp->xrepeat = 52;
    wp->shade = -15;
    zvel = ((100 - pp->horiz) * (HORIZ_MULT+17));

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rail[0]);

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = RAIL_RADIUS;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER|CSTAT_SPRITE_INVISIBLE);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    // at certain angles the clipping box was big enough to block the
    // initial positioning
    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;
    wp->clipdist = 32L>>2;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 700);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    if (TestMissileSetPos(w, DoRailStart, 1200, zvel))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }

    pp->SpriteP->clipdist = oclipdist;

    wp->zvel = zvel >> 1;
    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 4);
        }else
        zvel = wp->zvel;  // Let autoaiming set zvel now

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    return (0);
    }

int
InitZillaRail(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    short oclipdist;
    int zvel;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    PlaySound(DIGI_RAILFIRE, &sp->x, &sp->y, &sp->z, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    nx = sp->x;
    ny = sp->y;

    nz = SPRITEp_TOS(sp);

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R1, &s_Rail[0][0], sp->sectnum,
        nx, ny, nz, sp->ang, 1200);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(SpriteNum, w);
    wp->yrepeat = 52;
    wp->xrepeat = 52;
    wp->shade = -15;
    zvel = (100 * (HORIZ_MULT+17));

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rail[0]);

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = RAIL_RADIUS;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER|CSTAT_SPRITE_INVISIBLE);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    // at certain angles the clipping box was big enough to block the
    // initial positioning
    oclipdist = sp->clipdist;
    sp->clipdist = 0;
    wp->clipdist = 32L>>2;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 700);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    if (TestMissileSetPos(w, DoRailStart, 1200, zvel))
        {
        sp->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }

    sp->clipdist = oclipdist;

    wp->zvel = zvel >> 1;
    if (WeaponAutoAim(sp, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 4);
        }else
        zvel = wp->zvel;  // Let autoaiming set zvel now

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    return (0);
    }

int
InitRocket(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    short oclipdist;
    int zvel;

    #if 0
    static short lat_dist[3] =
      {
      //800,1000,600
      600,900,300
      };

    static short z_off[3] =
      {
      //Z(8), Z(14), Z(14)
      Z(6), Z(12), Z(12)
      };
    #endif

    DoPlayerBeginRecoil(pp, ROCKET_RECOIL_AMT);

    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_RIOTFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    nx = pp->posx;
    ny = pp->posy;

    // Spawn a shot
    // Inserting and setting up variables
    //nz = pp->posz + pp->bob_z + Z(12);
    nz = pp->posz + pp->bob_z + Z(8);
    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Rocket[0][0], pp->cursectnum,
        nx, ny, nz, pp->pang, ROCKET_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    //wp->owner = pp->PlayerSprite;
    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 90;
    wp->xrepeat = 90;
    wp->shade = -15;
    zvel = ((100 - pp->horiz) * (HORIZ_MULT+35));

    wp->clipdist = 64L>>2;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rocket[0]);

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 2000;
    wu->ceiling_dist = Z(3);
    wu->floor_dist = Z(3);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    // Set default palette
    wp->pal = wu->spal = 17; // White

    if (pp->WpnRocketHeat)
        {
        switch (pp->WpnRocketType)
            {
            case 1:
                pp->WpnRocketHeat--;
                SET(wu->Flags, SPR_FIND_PLAYER);
                wp->pal = wu->spal = 20; // Yellow
            break;
            }
        }

    // at certain angles the clipping box was big enough to block the
    // initial positioning of the fireball.
    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 900);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    // cancel smoke trail
    wu->Counter = 1;
    if (TestMissileSetPos(w, DoRocket, 1200, zvel))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }
    // inable smoke trail
    wu->Counter = 0;

    pp->SpriteP->clipdist = oclipdist;

    wp->zvel = zvel >> 1;
    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 5);
        } else
        zvel = wp->zvel;  // Let autoaiming set zvel now

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    return (0);
    }

int
InitBunnyRocket(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    short oclipdist;
    int zvel;

    #if 0
    static short lat_dist[3] =
      {
      //800,1000,600
      600,900,300
      };

    static short z_off[3] =
      {
      //Z(8), Z(14), Z(14)
      Z(6), Z(12), Z(12)
      };
    #endif

    DoPlayerBeginRecoil(pp, ROCKET_RECOIL_AMT);

    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_BUNNYATTACK, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    nx = pp->posx;
    ny = pp->posy;

    // Spawn a shot
    // Inserting and setting up variables
    //nz = pp->posz + pp->bob_z + Z(12);
    nz = pp->posz + pp->bob_z + Z(8);
    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R4, &s_BunnyRocket[0][0], pp->cursectnum,
        nx, ny, nz, pp->pang, ROCKET_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    //wp->owner = pp->PlayerSprite;
    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 64;
    wp->xrepeat = 64;
    wp->shade = -15;
    zvel = ((100 - pp->horiz) * (HORIZ_MULT+35));

    wp->clipdist = 64L>>2;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_BunnyRocket[0]);

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 2000;
    wu->ceiling_dist = Z(3);
    wu->floor_dist = Z(3);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
    SET(wu->Flags, SPR_XFLIP_TOGGLE);

    if (pp->WpnRocketHeat)
        {
        switch (pp->WpnRocketType)
            {
            case 1:
                pp->WpnRocketHeat--;
                SET(wu->Flags, SPR_FIND_PLAYER);
            }
        }

    // at certain angles the clipping box was big enough to block the
    // initial positioning of the fireball.
    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 900);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    // cancel smoke trail
    wu->Counter = 1;
    if (TestMissileSetPos(w, DoRocket, 1200, zvel))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }
    // inable smoke trail
    wu->Counter = 0;

    pp->SpriteP->clipdist = oclipdist;

    wp->zvel = zvel >> 1;
    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 5);
        } else
        zvel = wp->zvel;  // Let autoaiming set zvel now

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;
    wu->spal = wp->pal = PALETTE_PLAYER1;

    return (0);
    }

int
InitNuke(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    short oclipdist;
    int zvel;


//    PlayerUpdateAmmo(pp, u->WeaponNum, -1);
    if(pp->WpnRocketNuke > 0)
        pp->WpnRocketNuke = 0;  // Bye Bye little nukie.
    else
        return(0);

    DoPlayerBeginRecoil(pp, ROCKET_RECOIL_AMT*12);


    PlaySound(DIGI_RIOTFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    nx = pp->posx;
    ny = pp->posy;

    // Spawn a shot
    // Inserting and setting up variables
    //nz = pp->posz + pp->bob_z + Z(12);
    nz = pp->posz + pp->bob_z + Z(8);
    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Rocket[0][0], pp->cursectnum,
        nx, ny, nz, pp->pang, 700);

    wp = &sprite[w];
    wu = User[w];

    //wp->owner = pp->PlayerSprite;
    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 128;
    wp->xrepeat = 128;
    wp->shade = -15;
    zvel = ((100 - pp->horiz) * (HORIZ_MULT-36));
    wp->clipdist = 64L>>2;

    // Set to red palette
    wp->pal = wu->spal = 19;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rocket[0]);

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = NUKE_RADIUS;
    wu->ceiling_dist = Z(3);
    wu->floor_dist = Z(3);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    // at certain angles the clipping box was big enough to block the
    // initial positioning of the fireball.
    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 900);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    // cancel smoke trail
    wu->Counter = 1;
    if (TestMissileSetPos(w, DoRocket, 1200, zvel))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }
    // inable smoke trail
    wu->Counter = 0;

    pp->SpriteP->clipdist = oclipdist;

    wp->zvel = zvel >> 1;
    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 5);
        } else
        zvel = wp->zvel;  // Let autoaiming set zvel now

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    PlayerDamageSlide(pp, -40, NORM_ANGLE(pp->pang+1024)); // Recoil slide

    return (0);
    }

int
InitEnemyNuke(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    int zvel;


    PlaySound(DIGI_RIOTFIRE, &sp->x, &sp->y, &sp->z, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    nx = sp->x;
    ny = sp->y;

    // Spawn a shot
    // Inserting and setting up variables
    //nz = pp->posz + pp->bob_z + Z(12);
    nz = sp->z + Z(40);
    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Rocket[0][0], sp->sectnum,
        nx, ny, nz, sp->ang, 700);

    wp = &sprite[w];
    wu = User[w];

    if (u->ID == ZOMBIE_RUN_R0)
        SetOwner(sp->owner, w);
    else
        SetOwner(SpriteNum, w);

    wp->yrepeat = 128;
    wp->xrepeat = 128;
    wp->shade = -15;
    zvel = (100 * (HORIZ_MULT-36));
    wp->clipdist = 64L>>2;

    // Set to red palette
    wp->pal = wu->spal = 19;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rocket[0]);

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = NUKE_RADIUS;
    wu->ceiling_dist = Z(3);
    wu->floor_dist = Z(3);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 500);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    // cancel smoke trail
    wu->Counter = 1;
    if (TestMissileSetPos(w, DoRocket, 1200, zvel))
        {
        KillSprite(w);
        return(0);
        }

    // enable smoke trail
    wu->Counter = 0;

    wp->zvel = zvel >> 1;
    if (WeaponAutoAim(sp, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 5);
        } else
        zvel = wp->zvel;  // Let autoaiming set zvel now

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    return (0);
    }

int
InitMicro(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu,hu;
    SPRITEp wp,hp;
    int nx, ny, nz, dist;
    short w;
    short oclipdist;
    short i,ang;
    TARGET_SORTp ts = TargetSort;

    //DoPlayerBeginRecoil(pp, MICRO_RECOIL_AMT);
    //PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    nx = pp->posx;
    ny = pp->posy;

    #define MAX_MICRO 1

    DoPickTarget(pp->SpriteP, 256, FALSE);

    if (TargetSortCount > MAX_MICRO)
        TargetSortCount = MAX_MICRO;

    for (i = 0; i < MAX_MICRO; i++)
        {
        if (ts < &TargetSort[TargetSortCount] && ts->sprite_num >= 0)
            {
            hp = &sprite[ts->sprite_num];
            hu = User[ts->sprite_num];

            ang = getangle(hp->x - nx, hp->y - ny);

            ts++;
            }
        else
            {
            hp = NULL;
            hu = NULL;
            ang = pp->pang;
            }

        nz = pp->posz + pp->bob_z + Z(14);
        nz += Z(RANDOM_RANGE(20)) - Z(10);

        // Spawn a shot
        // Inserting and setting up variables

        w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Micro[0][0], pp->cursectnum,
            nx, ny, nz, ang, 1200);

        wp = &sprite[w];
        wu = User[w];

        SetOwner(pp->PlayerSprite, w);
        wp->yrepeat = 24;
        wp->xrepeat = 24;
        wp->shade = -15;
        wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
        wp->clipdist = 64L>>2;

        // randomize zvelocity
        wp->zvel += RANDOM_RANGE(Z(8)) - Z(5);

        wu->RotNum = 5;
        NewStateGroup(w, &sg_Micro[0]);

        wu->WeaponNum = u->WeaponNum;
        wu->Radius = 200;
        wu->ceiling_dist = Z(2);
        wu->floor_dist = Z(2);
        RESET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
        SET(wp->cstat, CSTAT_SPRITE_YCENTER);
        SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

        wu->WaitTics = 10 + RANDOM_RANGE(40);

        // at certain angles the clipping box was big enough to block the
        // initial positioning of the fireball.
        oclipdist = pp->SpriteP->clipdist;
        pp->SpriteP->clipdist = 0;

        wp->ang = NORM_ANGLE(wp->ang + 512);
        #define MICRO_LATERAL 5000
        HelpMissileLateral(w, 1000 + (RANDOM_RANGE(MICRO_LATERAL) - DIV2(MICRO_LATERAL)));
        wp->ang = NORM_ANGLE(wp->ang - 512);

        if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
            SET(wu->Flags, SPR_UNDERWATER);

        // cancel smoke trail
        wu->Counter = 1;
        if (MissileSetPos(w, DoMicro, 700))
            {
            pp->SpriteP->clipdist = oclipdist;
            KillSprite(w);
            continue;
            }
        // inable smoke trail
        wu->Counter = 0;

        pp->SpriteP->clipdist = oclipdist;

        #define MICRO_ANG 400

        if (hp)
            {
            dist = Distance(wp->x, wp->y, hp->x, hp->y);
            if (dist != 0)
                {
                int zh;
                zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));
                wp->zvel = (wp->xvel * (zh - wp->z)) / dist;
                }

            wu->WpnGoal = ts->sprite_num;
            SET(hu->Flags, SPR_TARGETED);
            SET(hu->Flags, SPR_ATTACKED);
            }
        else
            {
            wp->ang = NORM_ANGLE(wp->ang + (RANDOM_RANGE(MICRO_ANG) - DIV2(MICRO_ANG)) - 16);
            }

        wu->xchange = MOVEx(wp->xvel, wp->ang);
        wu->ychange = MOVEy(wp->xvel, wp->ang);
        wu->zchange = wp->zvel;
        }

    return (0);
    }

int
InitRipperSlash(short SpriteNum)
    {
    USERp u = User[SpriteNum], hu;
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    PlaySound(DIGI_RIPPER2ATTACK, &sp->x, &sp->y, &sp->z, v3df_none);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];
            hu = User[i];

            if (i == SpriteNum)
                break;

            if ((unsigned)FindDistance3D(sp->x - hp->x, sp->y - hp->y, (sp->z - hp->z)>>4) > hu->Radius + u->Radius)
                continue;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, hp, 600) && FACING_RANGE(hp, sp, 150))
              {
//                  PlaySound(PlayerPainVocs[RANDOM_RANGE(MAX_PAIN)], &sp->x, &sp->y, &sp->z, v3df_none);
                  DoDamage(i, SpriteNum);
              }
            }
        }

    return (0);
    }

int
InitBunnySlash(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    PlaySound(DIGI_BUNNYATTACK, &sp->x, &sp->y, &sp->z, v3df_none);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];

            if (i == SpriteNum)
                break;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, hp, 600) && FACING_RANGE(hp, sp, 150))
              {
                  DoDamage(i, SpriteNum);
              }
            }
        }

    return (0);
    }


int
InitSerpSlash(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    PlaySound(DIGI_SERPSWORDATTACK, &sp->x, &sp->y, &sp->z, v3df_none);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];

            if (i == SpriteNum)
                break;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, hp, 800) && FACING_RANGE(hp, sp, 150))
                {
//                PlaySound(PlayerPainVocs[RANDOM_RANGE(MAX_PAIN)], &sp->x, &sp->y, &sp->z, v3df_none);
                DoDamage(i, SpriteNum);
                }
            }
        }

    return (0);
    }

BOOL
WallSpriteInsideSprite(SPRITEp wsp, SPRITEp sp)
    {
    int x1, y1, x2, y2;
    int xoff;
    int dax, day;
    int xsiz, mid_dist;

    x1 = wsp->x;
    y1 = wsp->y;

    xoff = (int) TILE_XOFF(wsp->picnum) + (int) wsp->xoffset;

    if (TEST(wsp->cstat, CSTAT_SPRITE_XFLIP))
        xoff = -xoff;

    // x delta
    dax = sintable[wsp->ang] * wsp->xrepeat;
    // y delta
    day = sintable[NORM_ANGLE(wsp->ang + 1024 + 512)] * wsp->xrepeat;

    xsiz = tilesizx[wsp->picnum];
    mid_dist = DIV2(xsiz) + xoff;

    // starting from the center find the first point
    x1 -= mulscale(dax, mid_dist, 16);
    // starting from the first point find the end point
    x2 = x1 + mulscale(dax, xsiz, 16);

    y1 -= mulscale(day, mid_dist, 16);
    y2 = y1 + mulscale(day, xsiz, 16);

    return (clipinsideboxline(sp->x, sp->y, x1, y1, x2, y2, ((int) sp->clipdist) << 2));
    }


int
DoBladeDamage(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];

            if (i == SpriteNum)
                break;

            if (!TEST(hp->extra, SPRX_PLAYER_OR_ENEMY))
                continue;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist > 2000)
                continue;

            dist = FindDistance3D(sp->x - hp->x, sp->y - hp->y, (sp->z - hp->z)>>4);

            if (dist > 2000)
                continue;

            if (WallSpriteInsideSprite(sp, hp))
                {
                DoDamage(i, SpriteNum);
//                    PlaySound(PlayerPainVocs[RANDOM_RANGE(MAX_PAIN)], &sp->x, &sp->y, &sp->z, v3df_none);
                }
            }
        }

    return (0);
    }

int
DoStaticFlamesDamage(short SpriteNum)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
        {
        hp = &sprite[i];

        if (i == SpriteNum)
            break;

        if (!TEST(hp->extra, SPRX_PLAYER_OR_ENEMY))
            continue;

        DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

        if (dist > 2000)
            continue;

        dist = FindDistance3D(sp->x - hp->x, sp->y - hp->y, (sp->z - hp->z)>>4);

        if (dist > 2000)
            continue;

        if (SpriteOverlap(SpriteNum, i))  // If sprites are overlapping, cansee will fail!
            DoDamage(i, SpriteNum);
        else
        if(u->Radius > 200)
            {
            if(FAFcansee(sp->x,sp->y,SPRITEp_MID(sp),sp->sectnum,hp->x,hp->y,SPRITEp_MID(hp),hp->sectnum))
                DoDamage(i, SpriteNum);
            }
        }
        }

    return (0);
    }

int
InitCoolgBash(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    PlaySound(DIGI_CGTHIGHBONE, &sp->x, &sp->y, &sp->z, v3df_none);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];

            if (i == SpriteNum)
                break;

            // don't set off mine
            if (!TEST(hp->extra, SPRX_PLAYER_OR_ENEMY))
                continue;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, hp, 600) && FACING_RANGE(hp, sp, 150))
                {
//                PlaySound(PlayerPainVocs[RANDOM_RANGE(MAX_PAIN)], &sp->x, &sp->y, &sp->z, v3df_none);
                DoDamage(i, SpriteNum);
                }
            }
        }

    return (0);
    }

int
InitSkelSlash(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    PlaySound(DIGI_SPBLADE, &sp->x, &sp->y, &sp->z, v3df_none);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];

            if (i == SpriteNum)
                break;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, hp, 600) && FACING_RANGE(hp, sp, 150))
                {
//                PlaySound(PlayerPainVocs[RANDOM_RANGE(MAX_PAIN)], &sp->x, &sp->y, &sp->z, v3df_none);
                DoDamage(i, SpriteNum);
                }
            }
        }

    return (0);
    }

int
InitGoroChop(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    PlaySound(DIGI_GRDSWINGAXE, &sp->x, &sp->y, &sp->z, v3df_none);

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];

            if (i == SpriteNum)
                break;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, hp, 700) && FACING_RANGE(hp, sp, 150))
                {
                PlaySound(DIGI_GRDAXEHIT, &sp->x, &sp->y, &sp->z, v3df_none);
                DoDamage(i, SpriteNum);
                }
            }
        }

    return (0);
    }

int
InitHornetSting(short SpriteNum)
    {
    USERp u = User[SpriteNum];
    short HitSprite = NORM_SPRITE(u->ret);

    DoDamage(HitSprite, SpriteNum);
    InitActorReposition(SpriteNum);

    return (0);
    }

int
InitSerpSpell(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], np;
    USERp u = User[SpriteNum], nu;
    int dist;
    short new, i;
    short oclipdist;

    static short lat_ang[] =
      {
      512, -512
      };

    static short delta_ang[] =
      {
      -10, 10
      };

    for (i = 0; i < 2; i++)
        {
        sp->ang = getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y);

        new = SpawnSprite(STAT_MISSILE, SERP_METEOR, &sg_SerpMeteor[0][0], sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 1500);

        np = &sprite[new];
        nu = User[new];

        np->z = SPRITEp_TOS(sp);

        nu->RotNum = 5;
        NewStateGroup(new, &sg_SerpMeteor[0]);
        nu->StateEnd = s_MirvMeteorExp;

        //np->owner = SpriteNum;
        SetOwner(SpriteNum, new);
        np->shade = -40;
        PlaySound(DIGI_SERPMAGICLAUNCH, &sp->x, &sp->y, &sp->z, v3df_none);
        nu->spal = np->pal = 27; // Bright Green
        np->xrepeat = 64;
        np->yrepeat = 64;
        np->clipdist = 32L >> 2;
        np->zvel = 0;
        SET(np->cstat, CSTAT_SPRITE_YCENTER);

        nu->ceiling_dist = Z(16);
        nu->floor_dist = Z(16);
        nu->Dist = 200;

        oclipdist = sp->clipdist;
        sp->clipdist = 1;

        np->ang = NORM_ANGLE(np->ang + lat_ang[i]);
        HelpMissileLateral(new, 4200L);
        np->ang = NORM_ANGLE(np->ang - lat_ang[i]);

        // find the distance to the target (player)
        dist = Distance(np->x, np->y, u->tgt_sp->x, u->tgt_sp->y);
        if (dist != 0)
            np->zvel = (np->xvel * (SPRITEp_UPPER(u->tgt_sp) - np->z)) / dist;

        np->ang = NORM_ANGLE(np->ang + delta_ang[i]);

        nu->xchange = MOVEx(np->xvel, np->ang);
        nu->ychange = MOVEy(np->xvel, np->ang);
        nu->zchange = np->zvel;

        MissileSetPos(new, DoMirvMissile, 400);
        sp->clipdist = oclipdist;

        if (TEST(u->Flags, SPR_UNDERWATER))
            SET(nu->Flags, SPR_UNDERWATER);
        }

    return(0);
    }

int
SpawnDemonFist(SHORT Weapon)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    SPRITEp exp;
    USERp eu;
    short explosion;

    ASSERT(u);
    if (TEST(u->Flags, SPR_SUICIDE))
        return (-1);

    //PlaySound(DIGI_ITEM_SPAWN, &sp->x, &sp->y, &sp->z, v3df_none);
    explosion = SpawnSprite(STAT_MISSILE, 0, s_TeleportEffect, sp->sectnum,
        sp->x, sp->y, SPRITEp_MID(sp), sp->ang, 0);

    exp = &sprite[explosion];
    eu = User[explosion];

    exp->hitag = LUMINOUS; //Always full brightness
    exp->owner = -1;
    exp->shade = -40;
    exp->xrepeat = 32;
    exp->yrepeat = 32;
    eu->spal = exp->pal = 25;

    SET(exp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(exp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);
    eu->Radius = DamageData[DMG_BASIC_EXP].radius;

    if (RANDOM_P2(1024<<8)>>8 > 600)
        SET(exp->cstat, CSTAT_SPRITE_XFLIP);
    if (RANDOM_P2(1024<<8)>>8 > 600)
        SET(exp->cstat, CSTAT_SPRITE_YFLIP);

    return(explosion);
    }

int
InitSerpMonstSpell(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], np;
    USERp u = User[SpriteNum], nu;
    int dist;
    short new, i;
    short oclipdist;

    static short lat_ang[] =
      {
      512, -512
      };

    static short delta_ang[] =
      {
      -10, 10
      };

    PlaySound(DIGI_MISSLFIRE, &sp->x, &sp->y, &sp->z, v3df_none);

    for (i = 0; i < 1; i++)
        {
        sp->ang = getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y);

        new = SpawnSprite(STAT_MISSILE, SERP_METEOR, &sg_SerpMeteor[0][0], sp->sectnum,
            sp->x, sp->y, sp->z, sp->ang, 500);

        np = &sprite[new];
        nu = User[new];

        nu->spal = np->pal = 25; // Bright Red
        np->z = SPRITEp_TOS(sp);

        nu->RotNum = 5;
        NewStateGroup(new, &sg_SerpMeteor[0]);
        //nu->StateEnd = s_MirvMeteorExp;
        nu->StateEnd = s_TeleportEffect2;

        SetOwner(SpriteNum, new);
        np->shade = -40;
        np->xrepeat = 122;
        np->yrepeat = 116;
        np->clipdist = 32L >> 2;
        np->zvel = 0;
        SET(np->cstat, CSTAT_SPRITE_YCENTER);

        nu->ceiling_dist = Z(16);
        nu->floor_dist = Z(16);

        nu->Dist = 200;

        oclipdist = sp->clipdist;
        sp->clipdist = 1;

        np->ang = NORM_ANGLE(np->ang + lat_ang[i]);
        HelpMissileLateral(new, 4200L);
        np->ang = NORM_ANGLE(np->ang - lat_ang[i]);

        // find the distance to the target (player)
        dist = Distance(np->x, np->y, u->tgt_sp->x, u->tgt_sp->y);
        if (dist != 0)
            np->zvel = (np->xvel * (SPRITEp_UPPER(u->tgt_sp) - np->z)) / dist;

        np->ang = NORM_ANGLE(np->ang + delta_ang[i]);

        nu->xchange = MOVEx(np->xvel, np->ang);
        nu->ychange = MOVEy(np->xvel, np->ang);
        nu->zchange = np->zvel;

        MissileSetPos(new, DoMirvMissile, 400);
        sp->clipdist = oclipdist;

        if (TEST(u->Flags, SPR_UNDERWATER))
            SET(nu->Flags, SPR_UNDERWATER);
        }

    return(0);
    }

int
DoTeleRipper(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    extern void Ripper2Hatch(short Weapon);

    PlaySound(DIGI_ITEM_SPAWN,&sp->x,&sp->y,&sp->z,v3df_none);
    Ripper2Hatch(SpriteNum);

    return 0;
    }


int
InitEnemyRocket(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w;


    PlaySound(DIGI_NINJARIOTATTACK, &sp->x, &sp->y, &sp->z, v3df_none);

    // get angle to player and also face player when attacking
    sp->ang = nang = getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y);

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - DIV2(SPRITEp_SIZE_Z(sp))-Z(8);

    // Spawn a shot
    // wp = &sprite[w = SpawnSprite(STAT_MISSILE, STAR1, s_Star, sp->sectnum,
    // nx, ny, nz, u->tgt_sp->ang, 250)];
    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R2, &s_Rocket[0][0], sp->sectnum,
        nx, ny, nz-Z(8), u->tgt_sp->ang, NINJA_BOLT_VELOCITY);
    wp = &sprite[w];
    wu = User[w];

    // Set default palette
    wp->pal = wu->spal = 17; // White

    if (u->ID == ZOMBIE_RUN_R0)
        SetOwner(sp->owner, w);
    else
        SetOwner(SpriteNum, w);
    wp->yrepeat = 28;
    wp->xrepeat = 28;
    wp->shade = -15;
    wp->zvel = 0;
    wp->ang = nang;
    wp->clipdist = 64L>>2;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rocket[0]);
    wu->Radius = 200;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (u->spal == PAL_XLAT_LT_TAN)
        {
        SET(wu->Flags, SPR_FIND_PLAYER);
        wp->pal = wu->spal = 20; // Yellow
        }

    MissileSetPos(w, DoBoltThinMan, 400);

    // find the distance to the target (player)
    dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

    return (w);
    }

int
InitEnemyRail(short SpriteNum)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz, dist, nang;
    short w;
    short pnum=0;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    // if co-op don't hurt teammate
    if (gNet.MultiGameType == MULTI_GAME_COOPERATIVE && u->ID == ZOMBIE_RUN_R0)
        {
        PLAYERp pp;
        SPRITEp psp;

        // Check all players
        TRAVERSE_CONNECT(pnum)
            {
            pp = &Player[pnum];
            psp = &sprite[pp->PlayerSprite];

            if (u->tgt_sp == psp)
                return(0);
            }
        }

    PlaySound(DIGI_RAILFIRE, &sp->x, &sp->y, &sp->z, v3df_dontpan|v3df_doppler);

    // get angle to player and also face player when attacking
    sp->ang = nang = getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y);

    // add a bit of randomness
    if (RANDOM_P2(1024) < 512)
        sp->ang = NORM_ANGLE(sp->ang + RANDOM_P2(128) - 64);

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - DIV2(SPRITEp_SIZE_Z(sp))-Z(8);

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R1, &s_Rail[0][0], sp->sectnum,
        nx, ny, nz, sp->ang, 1200);

    wp = &sprite[w];
    wu = User[w];

    if (u->ID == ZOMBIE_RUN_R0)
        SetOwner(sp->owner, w);
    else
        SetOwner(SpriteNum, w);

    wp->yrepeat = 52;
    wp->xrepeat = 52;
    wp->shade = -15;
    wp->zvel = 0;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rail[0]);

    wu->Radius = 200;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wu->Flags2, SPR2_SO_MISSILE);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER|CSTAT_SPRITE_INVISIBLE);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    wp->clipdist = 64L>>2;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (TestMissileSetPos(w, DoRailStart, 600, wp->zvel))
        {
        //sprite->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }

    // find the distance to the target (player)
    dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

    return (w);
    }


int
InitZillaRocket(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w, i;

    typedef struct
        {
        int dist_over, dist_out;
        short ang;
        } MISSILE_PLACEMENT;

    static MISSILE_PLACEMENT mp[] =
        {
        {600 * 6, 400, 512},
        {900 * 6, 400, 512},
        {1100 * 6, 400, 512},
        {600 * 6, 400, -512},
        {900 * 6, 400, -512},
        {1100 * 6, 400, -512},
        };

    PlaySound(DIGI_NINJARIOTATTACK, &sp->x, &sp->y, &sp->z, v3df_none);

    // get angle to player and also face player when attacking
    sp->ang = nang = getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y);

    for (i = 0; i < (int)SIZ(mp); i++)
        {
        nx = sp->x;
        ny = sp->y;
        nz = sp->z - DIV2(SPRITEp_SIZE_Z(sp))-Z(8);

        // Spawn a shot
        // wp = &sprite[w = SpawnSprite(STAT_MISSILE, STAR1, s_Star, sp->sectnum,
        // nx, ny, nz, u->tgt_sp->ang, 250)];
        w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R2, &s_Rocket[0][0], sp->sectnum,
            nx, ny, nz-Z(8), u->tgt_sp->ang, NINJA_BOLT_VELOCITY);
        wp = &sprite[w];
        wu = User[w];

        SetOwner(SpriteNum, w);
        wp->yrepeat = 28;
        wp->xrepeat = 28;
        wp->shade = -15;
        wp->zvel = 0;
        wp->ang = nang;
        wp->clipdist = 64L>>2;

        wu->RotNum = 5;
        NewStateGroup(w, &sg_Rocket[0]);
        wu->Radius = 200;
        SET(wp->cstat, CSTAT_SPRITE_YCENTER);

        wu->xchange = MOVEx(wp->xvel, wp->ang);
        wu->ychange = MOVEy(wp->xvel, wp->ang);
        wu->zchange = wp->zvel;

        // Zilla has seekers!
        if (i != 1 && i != 4)
            wp->pal = wu->spal = 17; // White
        else
            {
            SET(wu->Flags, SPR_FIND_PLAYER);
            wp->pal = wu->spal = 20; // Yellow
            }

        if (mp[i].dist_over != 0)
            {
            wp->ang = NORM_ANGLE(wp->ang + mp[i].ang);
            HelpMissileLateral(w, mp[i].dist_over);
            wp->ang = NORM_ANGLE(wp->ang - mp[i].ang);
            }

        MissileSetPos(w, DoBoltThinMan, mp[i].dist_out);

        // find the distance to the target (player)
        dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

        if (dist != 0)
            wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;
        }

    return (w);
    }

int
InitEnemyStar(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w;

    // get angle to player and also face player when attacking
    sp->ang = nang = NORM_ANGLE(getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y));

    nx = sp->x;
    ny = sp->y;
    nz = SPRITEp_MID(sp);

    // Spawn a shot
    wp = &sprite[w = SpawnSprite(STAT_MISSILE, STAR1, s_Star, sp->sectnum,
        nx, ny, nz, u->tgt_sp->ang, NINJA_STAR_VELOCITY)];

    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->yrepeat = 16;
    wp->xrepeat = 16;
    wp->shade = -25;
    wp->zvel = 0;
    wp->ang = nang;
    wp->clipdist = 64L>>2;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    MissileSetPos(w, DoStar, 400);

    // find the distance to the target (player)
    dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

    //
    // Star Power Up Code
    //

    #if 0
    if (sp->pal == PALETTE_PLAYER0)
        {
        static short dang[] = {-28, 28};
        char i;
        SPRITEp np;
        USERp nu;
        short sn;

        PlaySound(DIGI_STAR, &sp->x, &sp->y, &sp->z, v3df_none);
        for (i = 0; i < SIZ(dang); i++)
            {
            sn = SpawnSprite(STAT_MISSILE, STAR1, s_Star, sp->sectnum, wp->x, wp->y, wp->z, NORM_ANGLE(wp->ang + dang[i]), wp->xvel);
            np = &sprite[sn];
            nu = User[sn];

            SetOwner(wp->owner, sn);
            np->yrepeat = wp->yrepeat;
            np->xrepeat = wp->xrepeat;
            np->shade = wp->shade;
            nu->WeaponNum = wu->WeaponNum;
            nu->Radius = wu->Radius;
            nu->xchange = wu->xchange;
            nu->ychange = wu->ychange;
            nu->zchange = 0;
            np->zvel = 0;

            MissileSetPos(sn, DoStar, 400);

            nu->zchange = wu->zchange;
            np->zvel = wp->zvel;
            }
        } else
        #endif

        PlaySound(DIGI_STAR, &sp->x, &sp->y, &sp->z, v3df_none);



    return (w);
    }

int
InitEnemyCrossbow(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w;

    // get angle to player and also face player when attacking
    sp->ang = nang = NORM_ANGLE(getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y));

    nx = sp->x;
    ny = sp->y;
    nz = SPRITEp_MID(sp)-Z(14);

    // Spawn a shot
    wp = &sprite[w = SpawnSprite(STAT_MISSILE, CROSSBOLT, &s_CrossBolt[0][0], sp->sectnum,
        nx, ny, nz, u->tgt_sp->ang, 800)];

    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->xrepeat = 16;
    wp->yrepeat = 26;
    wp->shade = -25;
    wp->zvel = 0;
    wp->ang = nang;
    wp->clipdist = 64L>>2;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_CrossBolt[0]);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    SET(wu->Flags, SPR_XFLIP_TOGGLE);

    MissileSetPos(w, DoStar, 400);

    // find the distance to the target (player)
    dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

    //
    // Star Power Up Code
    //

    #if 0
    if (sp->pal == PALETTE_PLAYER0)
        {
        static short dang[] = {-28, 28};
        char i;
        SPRITEp np;
        USERp nu;
        short sn;

        PlaySound(DIGI_STAR, &sp->x, &sp->y, &sp->z, v3df_none);
        for (i = 0; i < SIZ(dang); i++)
            {
            sn = SpawnSprite(STAT_MISSILE, CROSSBOLT, s_CrossBolt, sp->sectnum, wp->x, wp->y, wp->z, NORM_ANGLE(wp->ang + dang[i]), wp->xvel);
            np = &sprite[sn];
            nu = User[sn];

            SetOwner(wp->owner, sn);
            np->yrepeat = wp->yrepeat;
            np->xrepeat = wp->xrepeat;
            np->shade = wp->shade;
            nu->WeaponNum = wu->WeaponNum;
            nu->Radius = wu->Radius;
            nu->xchange = wu->xchange;
            nu->ychange = wu->ychange;
            nu->zchange = 0;
            np->zvel = 0;

            MissileSetPos(sn, DoStar, 400);

            nu->zchange = wu->zchange;
            np->zvel = wp->zvel;
            }
        } else
        #endif

        PlaySound(DIGI_STAR, &sp->x, &sp->y, &sp->z, v3df_none);



    return (w);
    }


int
InitSkelSpell(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w;

    PlaySound(DIGI_SPELEC, &sp->x, &sp->y, &sp->z, v3df_none);

    // get angle to player and also face player when attacking
    sp->ang = nang = NORM_ANGLE(getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y));

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - DIV2(SPRITEp_SIZE_Z(sp));

    // Spawn a shot
    w = SpawnSprite(STAT_MISSILE, ELECTRO_ENEMY, s_Electro, sp->sectnum,
        nx, ny, nz, u->tgt_sp->ang, SKEL_ELECTRO_VELOCITY);
    wp = &sprite[w];
    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->xrepeat -= 20;
    wp->yrepeat -= 20;
    wp->shade = -40;
    wp->zvel = 0;
    wp->ang = nang;
    wp->clipdist = 64L>>2;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    // find the distance to the target (player)
    dist = Distance(nx, ny, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - nz)) / dist;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    MissileSetPos(w, DoElectro, 400);

    return (w);
    }


int
InitCoolgFire(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w;

    // get angle to player and also face player when attacking
    sp->ang = nang = NORM_ANGLE(getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y));

    nx = sp->x;
    ny = sp->y;

    nz = sp->z - Z(16);

    // Spawn a shot
    // Inserting and setting up variables

    PlaySound(DIGI_CGMAGIC, &sp->x, &sp->y, &sp->z, v3df_follow);

    w = SpawnSprite(STAT_MISSILE, COOLG_FIRE, s_CoolgFire, sp->sectnum,
        nx, ny, nz, u->tgt_sp->ang, COOLG_FIRE_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->hitag = LUMINOUS;
    wp->yrepeat = 18;
    wp->xrepeat = 18;
    wp->shade = -40;
    wp->zvel = 0;
    wp->ang = nang;
    wp->clipdist = 32L>>2;
    wu->ceiling_dist = Z(4);
    wu->floor_dist = Z(4);
    if (u->ID == RIPPER_RUN_R0)
        wu->spal = wp->pal = 27; // Bright Green
    else
        wu->spal = wp->pal = 25; // Bright Red

    PlaySound(DIGI_MAGIC1, &wp->x, &wp->y, &wp->z, v3df_follow|v3df_doppler);

    // find the distance to the target (player)
    dist = Distance(nx, ny, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        // (velocity * difference between the target and the throwing star) /
        // distance
        wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - nz)) / dist;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    nx = ((int) 728 * (int) sintable[NORM_ANGLE(nang + 512)]) >> 14;
    ny = ((int) 728 * (int) sintable[nang]) >> 14;

    move_missile(w, nx, ny, 0L, wu->ceiling_dist, wu->floor_dist, 0, 3L);

    return (w);
    }

int DoCoolgDrip(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    u->Counter += 220;
    sp->z += u->Counter;

    if (sp->z > u->loz - u->floor_dist)
        {
        sp->z = u->loz - u->floor_dist;
        sp->yrepeat = sp->xrepeat = 32;
        ChangeState(SpriteNum, s_GoreFloorSplash);
        if (u->spal == PALETTE_BLUE_LIGHTING)
            PlaySound(DIGI_DRIP, &sp->x, &sp->y, &sp->z, v3df_none);
        }
    return(0);
    }

int
InitCoolgDrip(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp wu;
    int nx, ny, nz;
    short w;

    nx = sp->x;
    ny = sp->y;
    nz = sp->z;

    w = SpawnSprite(STAT_MISSILE, COOLG_DRIP, s_CoolgDrip, sp->sectnum,
        nx, ny, nz, sp->ang, 0);

    wp = &sprite[w];
    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->yrepeat = wp->xrepeat = 20;
    wp->shade = -5;
    wp->zvel = 0;
    wp->clipdist = 16L>>2;
    wu->ceiling_dist = Z(4);
    wu->floor_dist = Z(4);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    DoFindGroundPoint(SpriteNum);

    return (w);
    }

int
GenerateDrips(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz;
    short w = 0;

    if ((u->WaitTics-=ACTORMOVETICS) <= 0)
        {
        if (sp->lotag == 0)
            u->WaitTics = RANDOM_P2(256<<8)>>8;
        else
            u->WaitTics = (sp->lotag * 120) + SEC(RANDOM_RANGE(3<<8)>>8);

        if (TEST_BOOL2(sp))
            {
            w = SpawnBubble(SpriteNum);
            return(w);
            }

        nx = sp->x;
        ny = sp->y;
        nz = sp->z;

        w = SpawnSprite(STAT_SHRAP, COOLG_DRIP, s_CoolgDrip, sp->sectnum,
            nx, ny, nz, sp->ang, 0);

        wp = &sprite[w];
        wu = User[w];

        //wp->owner = SpriteNum;
        SetOwner(SpriteNum, w);
        wp->yrepeat = wp->xrepeat = 20;
        wp->shade = -10;
        wp->zvel = 0;
        wp->clipdist = 16L>>2;
        wu->ceiling_dist = Z(4);
        wu->floor_dist = Z(4);
        SET(wp->cstat, CSTAT_SPRITE_YCENTER);
        if (TEST_BOOL1(sp))
            wu->spal = wp->pal = PALETTE_BLUE_LIGHTING;

        DoFindGroundPoint(SpriteNum);
        }
    return (w);
    }

int
InitEelFire(short SpriteNum)
    {
    USERp u = User[SpriteNum], hu;
    SPRITEp sp = User[SpriteNum]->SpriteP;
    SPRITEp hp;
    short i, nexti;
    unsigned stat;
    int dist, a, b, c;

    for (stat = 0; stat < SIZ(StatDamageList); stat++)
        {
        TRAVERSE_SPRITE_STAT(headspritestat[StatDamageList[stat]], i, nexti)
            {
            hp = &sprite[i];
            hu = User[i];

            if (i == SpriteNum)
                continue;

            if (hp != u->tgt_sp)
                continue;

            if ((unsigned)FindDistance3D(sp->x - hp->x, sp->y - hp->y, (sp->z - hp->z)>>4) > hu->Radius + u->Radius)
                continue;

            DISTANCE(hp->x, hp->y, sp->x, sp->y, dist, a, b, c);

            if (dist < CLOSE_RANGE_DIST_FUDGE(sp, hp, 600) && FACING_RANGE(hp, sp, 150))
              {
                  PlaySound(DIGI_GIBS1, &sp->x, &sp->y, &sp->z, v3df_none);
                  DoDamage(i, SpriteNum);
              } else
                InitActorReposition(SpriteNum);
            }
        }

    return (0);
    }

int
InitFireballTrap(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp wu;
    int nx, ny, nz;
    short w;

    PlaySound(DIGI_FIREBALL1, &sp->x, &sp->y, &sp->z, v3df_none);

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - SPRITEp_SIZE_Z(sp);

    // Spawn a shot
    w = SpawnSprite(STAT_MISSILE, FIREBALL, s_Fireball, sp->sectnum, nx, ny, nz,
        sp->ang, FIREBALL_TRAP_VELOCITY);
    wp = &sprite[w];
    wu = User[w];

    //wp->owner = SpriteNum;
    wp->hitag = LUMINOUS; //Always full brightness
    SetOwner(SpriteNum, w);
    wp->xrepeat -= 20;
    wp->yrepeat -= 20;
    wp->shade = -40;
    wp->clipdist = 32>>2;
    wp->zvel = 0;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    wu->WeaponNum = WPN_HOTHEAD;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    return (w);
    }

int
InitBoltTrap(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp wu;
    int nx, ny, nz;
    short w;

    PlaySound(DIGI_RIOTFIRE, &sp->x, &sp->y, &sp->z, v3df_none);

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - SPRITEp_SIZE_Z(sp);

    // Spawn a shot
    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Rocket[0][0], sp->sectnum, nx, ny, nz,
        sp->ang, BOLT_TRAP_VELOCITY);
    wp = &sprite[w];
    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->yrepeat = 32;
    wp->xrepeat = 32;
    wp->shade = -15;
    wp->zvel = 0;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rocket[0]);
    wu->Radius = 200;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    return (w);
    }

#if 0
int
InitEnemyCrossbow(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp u = User[SpriteNum], wu;
    int nx, ny, nz, dist, nang;
    short w;

    // get angle to player and also face player when attacking
    sp->ang = nang = NORM_ANGLE(getangle(u->tgt_sp->x - sp->x, u->tgt_sp->y - sp->y));

    nx = sp->x;
    ny = sp->y;
    nz = SPRITEp_MID(sp);

    // Spawn a shot
    wp = &sprite[w = SpawnSprite(STAT_MISSILE, CROSSBOLT, s_CrossBolt, sp->sectnum,
        nx, ny, nz, u->tgt_sp->ang, 800)];

    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->xrepeat = 16;
    wp->yrepeat = 26;
    wp->shade = -25;
    wp->zvel = 0;
    wp->ang = nang;
    wp->clipdist = 64L>>2;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_CrossBolt);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    SET(wu->Flags, SPR_XFLIP_TOGGLE);

    MissileSetPos(w, DoStar, 400);

    // find the distance to the target (player)
    dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    if (dist != 0)
        wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

    PlaySound(DIGI_STAR, &sp->x, &sp->y, &sp->z, v3df_none);

    return (w);
    }
#endif

int
InitSpearTrap(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], wp;
    USERp wu;
    int nx, ny, nz;
    short w;
    //short nang;

    nx = sp->x;
    ny = sp->y;
    nz = SPRITEp_MID(sp);

    // Spawn a shot
    w = SpawnSprite(STAT_MISSILE, CROSSBOLT, &s_CrossBolt[0][0], sp->sectnum, nx, ny, nz, sp->ang, 750);

    wp = &sprite[w];
    wu = User[w];

    //wp->owner = SpriteNum;
    SetOwner(SpriteNum, w);
    wp->xrepeat = 16;
    wp->yrepeat = 26;
    wp->shade = -25;
    //wp->zvel = 0;
    //wp->ang = nang;
    wp->clipdist = 64L>>2;

    wu->RotNum = 5;
    NewStateGroup(w, &sg_CrossBolt[0]);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    SET(wu->Flags, SPR_XFLIP_TOGGLE);

    //MissileSetPos(w, DoStar, 400);

    // find the distance to the target (player)
    //USERp u = User[SpriteNum];
    //int dist = Distance(wp->x, wp->y, u->tgt_sp->x, u->tgt_sp->y);

    //if (dist != 0)
        //wu->zchange = wp->zvel = (wp->xvel * (SPRITEp_UPPER(u->tgt_sp) - wp->z)) / dist;

    PlaySound(DIGI_STAR, &sp->x, &sp->y, &sp->z, v3df_none);
    return (w);
    }

int
DoSuicide(short SpriteNum)
    {
    KillSprite(SpriteNum);
    return (0);
    }

int
DoDefaultStat(short SpriteNum)
    {
    change_sprite_stat(SpriteNum, STAT_DEFAULT);
    return (0);
    }


int
InitTracerUzi(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    SPRITEp wp;
    USERp wu;

    int nx, ny, nz;
    short w;
    int oclipdist;

    short lat_dist[] = {800,-800};

    nx = pp->posx;
    ny = pp->posy;
    //nz = pp->posz + pp->bob_z + Z(8);
    //nz = pp->posz + pp->bob_z + Z(8) + ((100 - pp->horiz) * 72);
    nz = pp->posz + Z(8) + ((100 - pp->horiz) * 72);

    // Spawn a shot
    // Inserting and setting up variables
    w = SpawnSprite(STAT_MISSILE, 0, s_Tracer, pp->cursectnum,
        nx, ny, nz, pp->pang, TRACER_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    wp->hitag = LUMINOUS; //Always full brightness
    //wp->owner = pp->PlayerSprite;
    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 10;
    wp->xrepeat = 10;
    wp->shade = -40;
    wp->zvel = 0;
    //wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
    wp->clipdist = 32 >> 2;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 50;
    wu->ceiling_dist = Z(3);
    wu->floor_dist = Z(3);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    if (TEST(pp->Flags, PF_TWO_UZI) && pp->WpnUziType == 0)
        HelpMissileLateral(w, lat_dist[RANDOM_P2(2<<8)>>8]);
    else
        HelpMissileLateral(w, lat_dist[0]);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (MissileSetPos(w, DoTracerStart, 800))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }

    wp->zvel = ((100 - pp->horiz) * (wp->xvel/8));

    pp->SpriteP->clipdist = oclipdist;

    WeaponAutoAim(pp->SpriteP, w, 32, FALSE);

    // a bit of randomness
    wp->ang = NORM_ANGLE(wp->ang + RANDOM_RANGE(30) - 15);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    return (0);
    }

int
InitTracerTurret(short SpriteNum, short Operator, int horiz)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    SPRITEp wp;
    USERp wu;

    int nx, ny, nz;
    short w;

    nx = sp->x;
    ny = sp->y;
    nz = sp->z + ((100 - horiz) * 72);

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, 0, s_Tracer, sp->sectnum,
    nx, ny, nz, sp->ang, TRACER_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    wp->hitag = LUMINOUS; //Always full brightness
    if (Operator >= 0)
        SetOwner(Operator, w);
    wp->yrepeat = 10;
    wp->xrepeat = 10;
    wp->shade = -40;
    wp->zvel = 0;
    wp->clipdist = 8 >> 2;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 50;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

    wp->zvel = ((100 - horiz) * (wp->xvel/8));

    WeaponAutoAim(sp, w, 32, FALSE);

    // a bit of randomness
    wp->ang = NORM_ANGLE(wp->ang + RANDOM_RANGE(30) - 15);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    return (0);
    }

#if 1
int
InitTracerAutoTurret(short SpriteNum, short Operator, int xchange, int ychange, int zchange)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    SPRITEp wp;
    USERp wu;

    int nx, ny, nz;
    short w;

    nx = sp->x;
    ny = sp->y;
    nz = sp->z;

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, 0, s_Tracer, sp->sectnum,
    nx, ny, nz, sp->ang, TRACER_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    wp->hitag = LUMINOUS; //Always full brightness
    if (Operator >= 0)
        SetOwner(Operator, w);
    wp->yrepeat = 10;
    wp->xrepeat = 10;
    wp->shade = -40;
    wp->zvel = 0;
    wp->clipdist = 8 >> 2;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 50;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

    wu->xchange = xchange;
    wu->ychange = ychange;
    wu->zchange = zchange;

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    return (0);
    }
#endif

int
BulletHitSprite(SPRITEp sp, short hitsprite, short hitsect, short hitwall, int hitx, int hity, int hitz, short ID)
    {
    SPRITEp hsp = &sprite[hitsprite];
    USERp hu = User[hitsprite];
    SPRITEp wp;
    //USERp wu;
    short new;
    short id;

    (void)hitsect; (void)hitwall;

    // hit a NPC or PC?
    if (TEST(hsp->extra, SPRX_PLAYER_OR_ENEMY))
        {
        // spawn a red splotch
        // !FRANK! this if was incorrect - its not who is HIT, its who is SHOOTING
        //if(!hu->PlayerP)
        if(User[sp - sprite]->PlayerP)
            id = UZI_SMOKE;
        else
        if (TEST(User[sp - sprite]->Flags, SPR_SO_ATTACHED))
            id = UZI_SMOKE;
        else // Spawn NPC uzi with less damage
            id = UZI_SMOKE+2;

        if (ID>0) id = ID;

        new = SpawnSprite(STAT_MISSILE, id, s_UziSmoke, 0, hitx, hity, hitz, sp->ang, 0);
        wp = &sprite[new];
        //wu = User[new];
        wp->shade = -40;

        if(hu->PlayerP)
            SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

        switch(hu->ID)
            {
            case TRASHCAN:
            case PACHINKO1:
            case PACHINKO2:
            case PACHINKO3:
            case PACHINKO4:
            case 623:
            case ZILLA_RUN_R0:
                wp->xrepeat = UZI_SMOKE_REPEAT;
                wp->yrepeat = UZI_SMOKE_REPEAT;
                if(RANDOM_P2(1024) > 800)
                    SpawnShrapX(hitsprite);
            break;
            default:
                wp->xrepeat = UZI_SMOKE_REPEAT/3;
                wp->yrepeat = UZI_SMOKE_REPEAT/3;
                SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);
                //wu->spal = wp->pal = PALETTE_RED_LIGHTING;
            break;
            }

        SetOwner(sp - sprite, new);
        wp->ang = sp->ang;

        setspritez(new, hitx, hity, hitz);
        SET(wp->cstat, CSTAT_SPRITE_YCENTER);
        RESET(wp->cstat, CSTAT_SPRITE_BLOCK | CSTAT_SPRITE_BLOCK_HITSCAN);

        if ((RANDOM_P2(1024<<5)>>5) < 512+128)
            {
            if(!hu->PlayerP)
                SpawnBlood(hitsprite, -1, sp->ang, hitx, hity, hitz);
            else
                SpawnBlood(hitsprite, -1, sp->ang, hitx, hity, hitz+Z(20));

            // blood comes out the other side?
            if ((RANDOM_P2(1024<<5)>>5) < 256)
                {
                if(!hu->PlayerP)
                    SpawnBlood(hitsprite, -1, NORM_ANGLE(sp->ang+1024),hitx, hity, hitz);
                if(hu->ID != TRASHCAN && hu->ID != ZILLA_RUN_R0)
                    QueueWallBlood(hitsprite, sp->ang);  //QueueWallBlood needs bullet angle.
                }
            }

        DoHitscanDamage(new, hitsprite);

        return(TRUE);
        }

    return(FALSE);
    }

int SpawnWallHole(short hitsect, short hitwall, int hitx, int hity, int hitz)
    {
    short w,nw,wall_ang;
    short SpriteNum;
    //int nx,ny;
    SPRITEp sp;

    SpriteNum = COVERinsertsprite(hitsect, STAT_DEFAULT);
    sp = &sprite[SpriteNum];
    sp->owner = -1;
    sp->xrepeat = sp->yrepeat = 16;
    sp->cstat = sp->pal = sp->shade = sp->extra = sp->clipdist = sp->xoffset = sp->yoffset = 0;
    sp->x = hitx;
    sp->y = hity;
    sp->z = hitz;
    sp->picnum = 2151;

    //SET(sp->cstat, CSTAT_SPRITE_TRANSLUCENT|CSTAT_SPRITE_WALL);
    SET(sp->cstat, CSTAT_SPRITE_WALL);
    SET(sp->cstat, CSTAT_SPRITE_ONE_SIDE);

    w = hitwall;
    nw = wall[w].point2;
    wall_ang = NORM_ANGLE(getangle(wall[nw].x - wall[w].x, wall[nw].y - wall[w].y)-512);

    sp->ang = NORM_ANGLE(wall_ang + 1024);

    //nx = (sintable[(512 + Player[0].pang) & 2047] >> 7);
    //ny = (sintable[Player[0].pang] >> 7);
    //sp->x -= nx;
    //sp->y -= ny;

    return(SpriteNum);
    }

BOOL
HitscanSpriteAdjust(short SpriteNum, short hitwall)
    {
    SPRITEp sp = &sprite[SpriteNum];
    short w, nw, ang = sp->ang, wall_ang;
    int xvect,yvect;
    short sectnum;

    #if 1
    w = hitwall;
    nw = wall[w].point2;
    wall_ang = NORM_ANGLE(getangle(wall[nw].x - wall[w].x, wall[nw].y - wall[w].y));

    if (hitwall >= 0)
        ang = sp->ang = NORM_ANGLE(wall_ang + 512);
    else
        ang = sp->ang;
    #endif

    #if 0
    xvect = (sintable[(512 + ang) & 2047] >> 7);
    yvect = (sintable[ang] >> 7);
    move_missile(SpriteNum, xvect, yvect, 0L, CEILING_DIST, FLOOR_DIST, CLIPMASK_MISSILE, 4L);
    #else
    xvect = sintable[(512 + ang) & 2047] << 4;
    yvect = sintable[ang] << 4;

    clipmoveboxtracenum = 1;

    // must have this
    sectnum = sp->sectnum;
    clipmove(&sp->x, &sp->y, &sp->z, &sectnum, xvect, yvect,
        4L, 4L<<8, 4L<<8, CLIPMASK_MISSILE);
    clipmoveboxtracenum = 3;

    if (sp->sectnum != sectnum)
        changespritesect(SpriteNum, sectnum);
    #endif

    return(TRUE);
    }

int
InitUzi(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    SPRITEp wp, hsp;
    USERp wu;
    short daang, j;
    short hitsect, hitwall, hitsprite;
    int hitx, hity, hitz, daz, nz;
    int xvect,yvect,zvect;
    short cstat = 0;
    BYTE pal = 0;
    //static char alternate=0;
    static int uziclock=0;
    int clockdiff=0;
    BOOL FireSnd = FALSE;
    #define UZIFIRE_WAIT 20

    VOID InitUziShell(PLAYERp);


    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    if (uziclock > totalclock)
        {
        uziclock = totalclock;
        FireSnd = TRUE;
        }

    clockdiff = totalclock - uziclock;
    if (clockdiff > UZIFIRE_WAIT)
        {
        uziclock = totalclock;
        FireSnd = TRUE;
        }

    if (FireSnd)
        PlaySound(DIGI_UZIFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    if (RANDOM_P2(1024) < 400)
        InitTracerUzi(pp);

    nz = pp->posz + pp->bob_z;
    daz = pp->posz + pp->bob_z;
    daang = 32;
    if (WeaponAutoAimHitscan(pp->SpriteP, &daz, &daang, FALSE) != -1)
        {
        daang += RANDOM_RANGE(24) - 12;
        daang = NORM_ANGLE(daang);
        daz += RANDOM_RANGE(10000) - 5000;
        }
    else
        {
        //daang = NORM_ANGLE(pp->pang + (RANDOM_RANGE(50) - 25));
        daang = NORM_ANGLE(pp->pang + (RANDOM_RANGE(24) - 12));
        daz = ((100 - pp->horiz) * 2000) + (RANDOM_RANGE(24000) - 12000);
        }


    xvect = sintable[NORM_ANGLE(daang + 512)];
    yvect = sintable[NORM_ANGLE(daang)];
    zvect = daz;
    FAFhitscan(pp->posx, pp->posy, nz, pp->cursectnum,       // Start position
        xvect,yvect,zvect,
        &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

    if (hitsect < 0)
        {
        return(0);
        }

    SetVisHigh();

    // check to see what you hit
    if (hitsprite < 0 && hitwall < 0)
        {
        if (labs(hitz - sector[hitsect].ceilingz) <= Z(1))
            {
            hitz += Z(16);
            SET(cstat, CSTAT_SPRITE_YFLIP);

            if (TEST(sector[hitsect].ceilingstat, CEILING_STAT_PLAX))
                return (0);

            if (SectorIsUnderwaterArea(hitsect))
                {
                WarpToSurface(&hitsect, &hitx, &hity, &hitz);
                ContinueHitscan(pp, hitsect, hitx, hity, hitz, daang, xvect, yvect, zvect);
                return (0);
                }
            }
        else
        if (labs(hitz - sector[hitsect].floorz) <= Z(1))
            {
            if (TEST(sector[hitsect].extra, SECTFX_LIQUID_MASK) != SECTFX_LIQUID_NONE)
                {
                SpawnSplashXY(hitx,hity,hitz,hitsect);

                if (SectorIsDiveArea(hitsect))
                    {
                    WarpToUnderwater(&hitsect, &hitx, &hity, &hitz);
                    ContinueHitscan(pp, hitsect, hitx, hity, hitz, daang, xvect, yvect, zvect);
                    return (0);
                    }

                return(0);
                }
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
            return(0);
            }

        QueueHole(daang,hitsect,hitwall,hitx,hity,hitz);
        }

    // hit a sprite?
    if (hitsprite >= 0)
        {
        USERp hu = User[hitsprite];
        hsp = &sprite[hitsprite];

	if (hu)	// JBF: added null check
        if (hu->ID == TRASHCAN)
            {
            extern STATE s_TrashCanPain[];

            PlaySound(DIGI_TRASHLID, &hsp->x, &hsp->y, &hsp->z, v3df_none);
            if(hu->WaitTics <= 0)
                {
                hu->WaitTics = SEC(2);
                ChangeState(hitsprite,s_TrashCanPain);
                }
            }

        if (hsp->lotag == TAG_SPRITE_HIT_MATCH)
            {
            if (MissileHitMatch(-1, WPN_UZI, hitsprite))
                return(0);
            }

        if (TEST(hsp->extra, SPRX_BREAKABLE) && HitBreakSprite(hitsprite,0))
            {
            return(0);
            }

        if (BulletHitSprite(pp->SpriteP, hitsprite, hitsect, hitwall, hitx, hity, hitz, 0))
            return(0);

        // hit a switch?
        if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
            {
            ShootableSwitch(hitsprite,-1);
            }
        }


    j = SpawnSprite(STAT_MISSILE, UZI_SMOKE, s_UziSmoke, hitsect, hitx, hity, hitz, daang, 0);
    wp = &sprite[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SMOKE_REPEAT;
    wp->yrepeat = UZI_SMOKE_REPEAT;
    SetOwner(pp->PlayerSprite, j);
    //SET(wp->cstat, cstat | CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, cstat | CSTAT_SPRITE_YCENTER);
    wp->clipdist = 8 >> 2;

    HitscanSpriteAdjust(j, hitwall);
    DoHitscanDamage(j, hitsprite);

    j = SpawnSprite(STAT_MISSILE, UZI_SPARK, s_UziSpark, hitsect, hitx, hity, hitz, daang, 0);
    wp = &sprite[j];
    wu = User[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SPARK_REPEAT;
    wp->yrepeat = UZI_SPARK_REPEAT;
    SetOwner(pp->PlayerSprite, j);
    wu->spal = wp->pal = pal;
    SET(wp->cstat, cstat | CSTAT_SPRITE_YCENTER);
    wp->clipdist = 8 >> 2;

    HitscanSpriteAdjust(j, hitwall);

    if (RANDOM_P2(1024) < 100)
    {
        PlaySound(DIGI_RICHOCHET1,&wp->x, &wp->y, &wp->z, v3df_none);
    }
    else
    if (RANDOM_P2(1024) < 100)
        PlaySound(DIGI_RICHOCHET2,&wp->x, &wp->y, &wp->z, v3df_none);

    return (0);
    }

// Electro Magnetic Pulse gun
int
InitEMP(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    SPRITEp wp, hsp=NULL;
    USERp wu;
    short daang, j;
    short hitsect, hitwall, hitsprite;
    int hitx, hity, hitz, daz, nz;
    short cstat = 0;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify


    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_RAILFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    InitTracerUzi(pp);

    //daz = nz = pp->posz + Z(8) + ((100 - pp->horiz) * 72);
    //daang = NORM_ANGLE(pp->pang + (RANDOM_RANGE(50) - 25));

    daz = nz = pp->posz + pp->bob_z;
    daang = 64;
    if (WeaponAutoAimHitscan(pp->SpriteP, &daz, &daang, FALSE) != -1)
        {
        }
    else
        {
        daz = (100 - pp->horiz) * 2000;
        daang = pp->pang;
        }

    FAFhitscan(pp->posx, pp->posy, nz, pp->cursectnum,       // Start position
        sintable[NORM_ANGLE(daang + 512)],      // X vector of 3D ang
        sintable[NORM_ANGLE(daang)],    // Y vector of 3D ang
        daz,                            // Z vector of 3D ang
        &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

    j = SpawnSprite(STAT_MISSILE, EMP, s_EMPBurst, hitsect, hitx, hity, hitz, daang, 0);

    wp = &sprite[j];
    wu = User[j];

    wu->WaitTics = SEC(7);
    wp->shade = -127;
    SetOwner(pp->PlayerSprite, j);
    SET(wp->cstat, cstat | CSTAT_SPRITE_YCENTER);
    wp->clipdist = 8 >> 2;

    if (hitsect < 0)
        {
        ////DSPRINTF(ds,"PROBLEM! - FAFhitscan returned a bad hitsect");
        //MONO_PRINT(ds);
        return(0);
        }

    #if 0
    if (TEST(pp->Flags, PF_DIVING) ||
        (hitwall < 0 && hitsprite < 0 && SectorIsDiveArea(hitsect))
        )
        {
        InitUziBullet(pp);
        return (0);
        }
    #endif

    SetVisHigh();

    // check to see what you hit
    if (hitsprite < 0 && hitwall < 0)
        {
        if (labs(hitz - sector[hitsect].ceilingz) <= Z(1))
            {
            hitz += Z(16);
            SET(cstat, CSTAT_SPRITE_YFLIP);

            if (TEST(sector[hitsect].ceilingstat, CEILING_STAT_PLAX))
                return (0);
            }
        else
        if (labs(hitz - sector[hitsect].floorz) <= Z(1))
            {
            if (TEST(sector[hitsect].extra, SECTFX_LIQUID_MASK) != SECTFX_LIQUID_NONE)
                {
                SpawnSplashXY(hitx,hity,hitz,hitsect);
                return(0);
                }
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

        HitscanSpriteAdjust(j, hitwall);
        if (wall[hitwall].lotag == TAG_WALL_BREAK)
            {
            HitBreakWall(&wall[hitwall], hitx, hity, hitz, daang, u->ID);
            return(0);
            }
        }

    // hit a sprite?
    if (hitsprite >= 0)
        {
        hsp = &sprite[hitsprite];

        if (hsp->lotag == TAG_SPRITE_HIT_MATCH)
            {
            if (MissileHitMatch(-1, WPN_UZI, hitsprite))
                return(0);
            }

        if (TEST(hsp->extra, SPRX_BREAKABLE))
            {
            HitBreakSprite(hitsprite,0);
            //return(0);
            }

        if (BulletHitSprite(pp->SpriteP, hitsprite, hitsect, hitwall, hitx, hity, hitz,0))
            //return(0);

        // hit a switch?
        if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
            {
            ShootableSwitch(hitsprite,-1);
            }

        if (TEST(hsp->extra, SPRX_PLAYER_OR_ENEMY))
            {
            // attach weapon to sprite
            SetAttach(hitsprite, j);
            wu->sz = sprite[hitsprite].z - wp->z;
            if(RANDOM_RANGE(1000) > 500)
                PlayerSound(DIGI_YOULOOKSTUPID,&pp->posx,&pp->posy,&pp->posz,v3df_follow|v3df_dontpan,pp);
            }
        else
            {
            if (TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                {
                SET(wu->Flags2, SPR2_ATTACH_WALL);
                }
            else
            if (TEST(hsp->cstat, CSTAT_SPRITE_FLOOR))
                {
                // hit floor
                if (wp->z > DIV2(wu->hiz + wu->loz))
                    SET(wu->Flags2, SPR2_ATTACH_FLOOR);
                else
                    SET(wu->Flags2, SPR2_ATTACH_CEILING);
                }
            else
                {
                KillSprite(j);
                return(FALSE);
                }
            }

        }
    return (0);
    }

int
InitTankShell(short SpriteNum, PLAYERp pp)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    SPRITEp wp;
    USERp wu;
    short w;

    if (!SW_SHAREWARE)
    PlaySound(DIGI_CANNON, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    w = SpawnSprite(STAT_MISSILE, 0, s_TankShell, sp->sectnum,
    sp->x, sp->y, sp->z, sp->ang, TANK_SHELL_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 8;
    wp->xrepeat = 8;
    wp->shade = -40;
    wp->zvel = 0;
    wp->clipdist = 32 >> 2;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 50;
    wu->ceiling_dist = Z(4);
    wu->floor_dist = Z(4);
    SET(wu->Flags2, SPR2_SO_MISSILE);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

    wp->zvel = ((100 - pp->horiz) * (wp->xvel/8));

    WeaponAutoAim(sp, w, 64, FALSE);
    // a bit of randomness
    wp->ang += RANDOM_RANGE(30) - 15;
    wp->ang = NORM_ANGLE(wp->ang);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);


    return (0);
    }

int
InitTurretMicro(short SpriteNum, PLAYERp pp)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;

    USERp pu = User[pp->PlayerSprite];
    USERp wu,hu;
    SPRITEp wp,hp;
    int nx, ny, nz, dist;
    short w;
    short i,ang;
    TARGET_SORTp ts = TargetSort;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify


    nx = sp->x;
    ny = sp->y;

    #define MAX_TURRET_MICRO 10

    DoPickTarget(pp->SpriteP, 256, FALSE);

    if (TargetSortCount > MAX_TURRET_MICRO)
        TargetSortCount = MAX_TURRET_MICRO;

    for (i = 0; i < MAX_TURRET_MICRO; i++)
        {
        if (ts < &TargetSort[TargetSortCount] && ts->sprite_num >= 0)
            {
            hp = &sprite[ts->sprite_num];
            hu = User[ts->sprite_num];

            ang = getangle(hp->x - nx, hp->y - ny);

            ts++;
            }
        else
            {
            hp = NULL;
            hu = NULL;
            ang = sp->ang;
            }

        nz = sp->z;
        nz += Z(RANDOM_RANGE(20)) - Z(10);

        // Spawn a shot
        // Inserting and setting up variables

        w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Micro[0][0], sp->sectnum,
            nx, ny, nz, ang, 1200);

        wp = &sprite[w];
        wu = User[w];

        SetOwner(pp->PlayerSprite, w);
        wp->yrepeat = 24;
        wp->xrepeat = 24;
        wp->shade = -15;
        wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
        wp->clipdist = 64L>>2;

        // randomize zvelocity
        wp->zvel += RANDOM_RANGE(Z(8)) - Z(5);

        wu->RotNum = 5;
        NewStateGroup(w, &sg_Micro[0]);

        wu->WeaponNum = pu->WeaponNum;
        wu->Radius = 200;
        wu->ceiling_dist = Z(2);
        wu->floor_dist = Z(2);
        RESET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
        SET(wp->cstat, CSTAT_SPRITE_YCENTER);
        SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

        wu->WaitTics = 10 + RANDOM_RANGE(40);

        #define MICRO_ANG 400

        if (hp)
            {
            dist = Distance(wp->x, wp->y, hp->x, hp->y);
            if (dist != 0)
                {
                int zh;
                zh = SPRITEp_TOS(hp) + DIV4(SPRITEp_SIZE_Z(hp));
                wp->zvel = (wp->xvel * (zh - wp->z)) / dist;
                }

            wu->WpnGoal = ts->sprite_num;
            SET(hu->Flags, SPR_TARGETED);
            SET(hu->Flags, SPR_ATTACKED);
            }
        else
            {
            wp->ang = NORM_ANGLE(wp->ang + (RANDOM_RANGE(MICRO_ANG) - DIV2(MICRO_ANG)) - 16);
            }

        wu->xchange = MOVEx(wp->xvel, wp->ang);
        wu->ychange = MOVEy(wp->xvel, wp->ang);
        wu->zchange = wp->zvel;
        }

    return (0);
    }


int
InitTurretRocket(short SpriteNum, PLAYERp pp)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    SPRITEp wp;
    USERp wu;
    short w;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify


    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, &s_Rocket[0][0], sp->sectnum,
    sp->x, sp->y, sp->z, sp->ang, ROCKET_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 40;
    wp->xrepeat = 40;
    wp->shade = -40;
    wp->zvel = 0;
    wp->clipdist = 32 >> 2;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 50;
    wu->ceiling_dist = Z(4);
    wu->floor_dist = Z(4);
    SET(wu->Flags2, SPR2_SO_MISSILE);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wp->zvel = ((100 - pp->horiz) * (wp->xvel/8));

    WeaponAutoAim(sp, w, 64, FALSE);
    // a bit of randomness
    //wp->ang += RANDOM_RANGE(30) - 15;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    return (0);
    }

int
InitTurretFireball(short SpriteNum, PLAYERp pp)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    SPRITEp wp;
    USERp wu;
    short w;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    w = SpawnSprite(STAT_MISSILE, FIREBALL, s_Fireball, sp->sectnum,
    sp->x, sp->y, sp->z, sp->ang, FIREBALL_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 40;
    wp->xrepeat = 40;
    wp->shade = -40;
    wp->zvel = 0;
    wp->clipdist = 32 >> 2;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 50;
    wu->ceiling_dist = Z(4);
    wu->floor_dist = Z(4);
    SET(wu->Flags2, SPR2_SO_MISSILE);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wp->zvel = ((100 - pp->horiz) * (wp->xvel/8));

    WeaponAutoAim(sp, w, 64, FALSE);
    // a bit of randomness
    wp->ang += RANDOM_RANGE(30) - 15;
    wp->ang = NORM_ANGLE(wp->ang);

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    return (0);
    }

int
InitTurretRail(short SpriteNum, PLAYERp pp)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify

    nx = sp->x;
    ny = sp->y;
    nz = sp->z;

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R1, &s_Rail[0][0], pp->cursectnum,
        nx, ny, nz, sp->ang, 1200);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 52;
    wp->xrepeat = 52;
    wp->shade = -15;
    wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Rail[0]);

    wu->Radius = 200;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wu->Flags2, SPR2_SO_MISSILE);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER|CSTAT_SPRITE_INVISIBLE);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    wp->clipdist = 64L>>2;

    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang);
        }

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    return (0);
    }

int
InitTurretLaser(short SpriteNum, PLAYERp pp)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;

    if (SW_SHAREWARE) return FALSE;	// JBF: verify


    nx = sp->x;
    ny = sp->y;
    nz = sp->z;

    // Spawn a shot
    // Inserting and setting up variables

    w = SpawnSprite(STAT_MISSILE, BOLT_THINMAN_R0, s_Laser, pp->cursectnum,
        nx, ny, nz, sp->ang, 300);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 52;
    wp->xrepeat = 52;
    wp->shade = -15;

    // the slower the missile travels the less of a zvel it needs
    wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
    wp->zvel /= 4;

    wu->Radius = 200;
    wu->ceiling_dist = Z(1);
    wu->floor_dist = Z(1);
    SET(wu->Flags2, SPR2_SO_MISSILE);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
    wp->clipdist = 64L>>2;

    if (WeaponAutoAim(sp, w, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang);
        }

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    return (0);
    }

int
InitSobjMachineGun(short SpriteNum, PLAYERp pp)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = u->SpriteP;
    short daang;
    short hitsect, hitwall, hitsprite, nsect;
    int hitx, hity, hitz, daz;
    int nx,ny,nz;
    short cstat = 0;
    short spark;
    //static sound = 0;

    //sound = (++sound)&1;
    //if (sound == 0)
        PlaySound(DIGI_BOATFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    nx = sp->x;
    ny = sp->y;
    daz = nz = sp->z;
    nsect = sp->sectnum;

    if (RANDOM_P2(1024) < 200)
        InitTracerTurret(sp - sprite, pp->PlayerSprite, pp->horiz);

    daang = 64;
    if (WeaponAutoAimHitscan(sp, &daz, &daang, FALSE) != -1)
        {
        daz += RANDOM_RANGE(Z(30)) - Z(15);
        //daz += 0;
        }
    else
        {
        int horiz;
        horiz = pp->horiz;
        if (horiz < 75)
            horiz = 75;

        daz = ((100 - horiz) * 2000) + (RANDOM_RANGE(Z(80)) - Z(40));
        daang = sp->ang;
        }

    FAFhitscan(nx, ny, nz, nsect,       // Start position
        sintable[NORM_ANGLE(daang + 512)],      // X vector of 3D ang
        sintable[NORM_ANGLE(daang)],    // Y vector of 3D ang
        daz,                            // Z vector of 3D ang
        &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

    if (hitsect < 0)
        {
        //DSPRINTF(ds,"PROBLEM! - FAFhitscan returned a bad hitsect");
        //MONO_PRINT(ds);
        return(0);
        }

    if (hitsprite < 0 && hitwall < 0)
        {
        if (labs(hitz - sector[hitsect].ceilingz) <= Z(1))
            {
            hitz += Z(16);
            SET(cstat, CSTAT_SPRITE_YFLIP);

            if (TEST(sector[hitsect].ceilingstat, CEILING_STAT_PLAX))
                return(0);
            }
        else
        if (labs(hitz - sector[hitsect].floorz) <= Z(1))
            {
            if (TEST(sector[hitsect].extra, SECTFX_LIQUID_MASK) != SECTFX_LIQUID_NONE)
                {
                SpawnSplashXY(hitx,hity,hitz,hitsect);
                return(0);
                }
            }

        }

    // hit a sprite?
    if (hitsprite >= 0)
        {
        SPRITEp hsp = &sprite[hitsprite];

        if (sprite[hitsprite].lotag == TAG_SPRITE_HIT_MATCH)
            {
            // spawn sparks here and pass the sprite as SO_MISSILE
            spark = SpawnBoatSparks(pp, hitsect, hitwall, hitx, hity, hitz, daang);
            SET(User[spark]->Flags2, SPR2_SO_MISSILE);
            if (MissileHitMatch(spark, -1, hitsprite))
                return(0);
            return(0);
            }

        if (TEST(hsp->extra, SPRX_BREAKABLE))
            {
            HitBreakSprite(hitsprite,0);
            return(0);
            }

        if (BulletHitSprite(pp->SpriteP, hitsprite, hitsect, hitwall, hitx, hity, hitz, 0))
            return(0);

        // hit a switch?
        if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
            {
            ShootableSwitch(hitsprite,-1);
            }
        }

    spark = SpawnBoatSparks(pp, hitsect, hitwall, hitx, hity, hitz, daang);
    DoHitscanDamage(spark, hitsprite);

    return (0);
    }

int
InitSobjGun(PLAYERp pp)
    {
    short i;
    SPRITEp sp;
    BOOL first = FALSE;

    for (i = 0; pp->sop->sp_num[i] != -1; i++)
        {
        if (sprite[pp->sop->sp_num[i]].statnum == STAT_SO_SHOOT_POINT)
            {
            sp = &sprite[pp->sop->sp_num[i]];

            // match when firing
            if (SP_TAG2(sp))
                {
                DoMatchEverything(pp, SP_TAG2(sp), -1);
                if (TEST_BOOL1(sp))
                    {
                    SP_TAG2(sp) = 0;
                    }
                }

            // inert shoot point
            if ((BYTE)SP_TAG3(sp) == 255)
                return(0);

            if (!first)
                {
                first = TRUE;
                if (SP_TAG6(sp))
                    DoSoundSpotMatch(SP_TAG6(sp), 1, SOUND_OBJECT_TYPE);
                }

            switch (SP_TAG3(sp))
                {
                case 32:
                case 0:
                    SpawnVis(sp - sprite, -1, -1, -1, -1, 8);
                    SpawnBigGunFlames(sp - sprite, pp->PlayerSprite, pp->sop);
                    SetGunQuake(sp - sprite);
                    InitTankShell(sp - sprite, pp);
                    if (!SP_TAG5(sp))
                        pp->FirePause = 80;
                    else
                        pp->FirePause = SP_TAG5(sp);
                    break;
                case 1:
                    SpawnVis(sp - sprite, -1, -1, -1, -1, 32);
                    SpawnBigGunFlames(-(sp - sprite), pp->PlayerSprite, pp->sop);
                    InitSobjMachineGun(sp - sprite, pp);
                    if (!SP_TAG5(sp))
                        pp->FirePause = 10;
                    else
                        pp->FirePause = SP_TAG5(sp);
                    break;
                case 2:
                    if (SW_SHAREWARE) break;
                    SpawnVis(sp - sprite, -1, -1, -1, -1, 32);
                    InitTurretLaser(sp - sprite, pp);
                    if (!SP_TAG5(sp))
                        pp->FirePause = 120;
                    else
                        pp->FirePause = SP_TAG5(sp);
                    break;
                case 3:
                    if (SW_SHAREWARE) break;
                    SpawnVis(sp - sprite, -1, -1, -1, -1, 32);
                    InitTurretRail(sp - sprite, pp);
                    if (!SP_TAG5(sp))
                        pp->FirePause = 120;
                    else
                        pp->FirePause = SP_TAG5(sp);
                    break;
                case 4:
                    if (SW_SHAREWARE) break;
                    SpawnVis(sp - sprite, -1, -1, -1, -1, 32);
                    InitTurretFireball(sp - sprite, pp);
                    if (!SP_TAG5(sp))
                        pp->FirePause = 20;
                    else
                        pp->FirePause = SP_TAG5(sp);
                    break;
                case 5:
                    if (SW_SHAREWARE) break;
                    SpawnVis(sp - sprite, -1, -1, -1, -1, 32);
                    InitTurretRocket(sp - sprite, pp);
                    if (!SP_TAG5(sp))
                        pp->FirePause = 100;
                    else
                        pp->FirePause = SP_TAG5(sp);
                    break;
                case 6:
                    if (SW_SHAREWARE) break;
                    SpawnVis(sp - sprite, -1, -1, -1, -1, 32);
                    InitTurretMicro(sp - sprite, pp);
                    if (!SP_TAG5(sp))
                        pp->FirePause = 100;
                    else
                        pp->FirePause = SP_TAG5(sp);
                    break;
                }
            }
        }

    return (0);
    }

int
SpawnBoatSparks(PLAYERp pp, short hitsect, short hitwall, int hitx, int hity, int hitz, short hitang)
    {
    short j;
    SPRITEp wp;
    USERp wu;

    j = SpawnSprite(STAT_MISSILE, UZI_SMOKE, s_UziSmoke, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SMOKE_REPEAT + 12;
    wp->yrepeat = UZI_SMOKE_REPEAT + 12;
    SetOwner(pp->PlayerSprite, j);
    SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);

    wp->hitag = LUMINOUS; //Always full brightness
    // Sprite starts out with center exactly on wall.
    // This moves it back enough to see it at all angles.

    wp->clipdist = 32 >> 2;

    HitscanSpriteAdjust(j, hitwall);

    j = SpawnSprite(STAT_MISSILE, UZI_SPARK, s_UziSpark, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wu = User[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SPARK_REPEAT + 10;
    wp->yrepeat = UZI_SPARK_REPEAT + 10;
    SetOwner(pp->PlayerSprite, j);
    wu->spal = wp->pal = PALETTE_DEFAULT;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wp->clipdist = 32 >> 2;

    HitscanSpriteAdjust(j, hitwall);

    if (RANDOM_P2(1024) < 100)
        PlaySound(DIGI_RICHOCHET1,&wp->x, &wp->y, &wp->z, v3df_none);

    return(j);
}

int
SpawnSwordSparks(PLAYERp pp, short hitsect, short hitwall, int hitx, int hity, int hitz, short hitang)
    {
    USERp u = User[pp->PlayerSprite];
    short j;
    SPRITEp wp;
    USERp wu;

    j = SpawnSprite(STAT_MISSILE, UZI_SMOKE, s_UziSmoke, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wp->shade = -40;
    wp->xrepeat = wp->yrepeat = 20;
    SetOwner(pp->PlayerSprite, j);
    SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
    wp->hitag = LUMINOUS; //Always full brightness

    // Sprite starts out with center exactly on wall.
    // This moves it back enough to see it at all angles.

    wp->clipdist = 32 >> 2;

    if(hitwall != -1)
        HitscanSpriteAdjust(j, hitwall);

    j = SpawnSprite(STAT_MISSILE, UZI_SPARK, s_UziSpark, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wu = User[j];
    wp->shade = -40;
    wp->xrepeat = wp->yrepeat = 20;
    SetOwner(pp->PlayerSprite, j);
    wu->spal = wp->pal = PALETTE_DEFAULT;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    if(u->WeaponNum == WPN_FIST)
        SET(wp->cstat, CSTAT_SPRITE_INVISIBLE);

    wp->clipdist = 32 >> 2;

    if(hitwall != -1)
        HitscanSpriteAdjust(j, hitwall);

    return(0);
}

int
SpawnTurretSparks(SPRITEp sp, short hitsect, short hitwall, int hitx, int hity, int hitz, short hitang)
    {
    short j;
    SPRITEp wp;
    USERp wu;

    (void)sp;

    j = SpawnSprite(STAT_MISSILE, UZI_SMOKE, s_UziSmoke, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SMOKE_REPEAT + 12;
    wp->yrepeat = UZI_SMOKE_REPEAT + 12;
    SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
    wp->hitag = LUMINOUS; //Always full brightness

    // Sprite starts out with center exactly on wall.
    // This moves it back enough to see it at all angles.

    wp->clipdist = 32 >> 2;
    HitscanSpriteAdjust(j, hitwall);

    j = SpawnSprite(STAT_MISSILE, UZI_SPARK, s_UziSpark, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wu = User[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SPARK_REPEAT + 10;
    wp->yrepeat = UZI_SPARK_REPEAT + 10;
    wu->spal = wp->pal = PALETTE_DEFAULT;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wp->clipdist = 32 >> 2;
    HitscanSpriteAdjust(j, hitwall);

    if (RANDOM_P2(1024) < 100)
        PlaySound(DIGI_RICHOCHET1, &wp->x, &wp->y, &wp->z, v3df_none);

    return(j);
}

int
SpawnShotgunSparks(PLAYERp pp, short hitsect, short hitwall, int hitx, int hity, int hitz, short hitang)
    {
    short j;
    SPRITEp wp;
    USERp wu;

    j = SpawnSprite(STAT_MISSILE, UZI_SPARK, s_UziSpark, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wu = User[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SPARK_REPEAT;
    wp->yrepeat = UZI_SPARK_REPEAT;
    SetOwner(pp->PlayerSprite, j);
    wu->spal = wp->pal = PALETTE_DEFAULT;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wp->clipdist = 32 >> 2;

    HitscanSpriteAdjust(j, hitwall);

    j = SpawnSprite(STAT_MISSILE, SHOTGUN_SMOKE, s_ShotgunSmoke, hitsect, hitx, hity, hitz, hitang, 0);
    wp = &sprite[j];
    wp->shade = -40;
    wp->xrepeat = SHOTGUN_SMOKE_REPEAT;
    wp->yrepeat = SHOTGUN_SMOKE_REPEAT;
    SetOwner(pp->PlayerSprite, j);
    SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);

    wp->hitag = LUMINOUS; //Always full brightness
    // Sprite starts out with center exactly on wall.
    // This moves it back enough to see it at all angles.

    wp->clipdist = 32 >> 2;

    HitscanSpriteAdjust(j, hitwall);

    return(j);
}

int
InitTurretMgun(SECTOR_OBJECTp sop)
    {
    SPRITEp hsp;
    short daang, i, j;
    short hitsect, hitwall, hitsprite, nsect;
    int hitx, hity, hitz, daz;
    int nx,ny,nz;
    short cstat = 0;
    short delta;
    SPRITEp sp;
    int xvect,yvect,zvect;

    PlaySound(DIGI_BOATFIRE, &sop->xmid, &sop->ymid, &sop->zmid, v3df_dontpan|v3df_doppler);

    for (i = 0; sop->sp_num[i] != -1; i++)
        {
        if (sprite[sop->sp_num[i]].statnum == STAT_SO_SHOOT_POINT)
            {
            sp = &sprite[sop->sp_num[i]];

            nx = sp->x;
            ny = sp->y;
            daz = nz = sp->z;
            nsect = sp->sectnum;

            // if its not operated by a player
            if (sop->Animator)
                {
                // only auto aim for Z
                daang = 512;
                if ((hitsprite = WeaponAutoAimHitscan(sp, &daz, &daang, FALSE)) != -1)
                    {
                    delta = labs(GetDeltaAngle(daang, sp->ang));
                    if (delta > 128)
                        {
                        // don't shoot if greater than 128
                        return(0);
                        }
                    else
                    if (delta > 24)
                        {
                        // always shoot the ground when tracking
                        // and not close
                        WeaponHitscanShootFeet(sp, &sprite[hitsprite], &daz);

                        daang = sp->ang;
                        daang = NORM_ANGLE(daang + RANDOM_P2(32) - 16);
                        }
                    else
                        {
                        // randomize the z for shots
                        daz += RANDOM_RANGE(Z(120)) - Z(60);
                        // never auto aim the angle
                        daang = sp->ang;
                        daang = NORM_ANGLE(daang + RANDOM_P2(64) - 32);
                        }
                    }
                }
            else
                {
                daang = 64;
                if (WeaponAutoAimHitscan(sp, &daz, &daang, FALSE) != -1)
                    {
                    daz += RANDOM_RANGE(Z(30)) - Z(15);
                    }
                }

            xvect = sintable[NORM_ANGLE(daang + 512)];
            yvect = sintable[NORM_ANGLE(daang)];
            zvect = daz;

            FAFhitscan(nx, ny, nz, nsect,       // Start position
                xvect, yvect, zvect,
                &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

            if (RANDOM_P2(1024) < 400)
                {
                InitTracerAutoTurret(sop->sp_num[i], -1,
                    xvect>>4, yvect>>4, zvect>>4);
                }

            if (hitsect < 0)
                continue;

            if (hitsprite < 0 && hitwall < 0)
                {
                if (labs(hitz - sector[hitsect].ceilingz) <= Z(1))
                    {
                    hitz += Z(16);
                    SET(cstat, CSTAT_SPRITE_YFLIP);

                    if (TEST(sector[hitsect].ceilingstat, CEILING_STAT_PLAX))
                        continue;
                    }
                else
                if (labs(hitz - sector[hitsect].floorz) <= Z(1))
                    {
                    if (TEST(sector[hitsect].extra, SECTFX_LIQUID_MASK) != SECTFX_LIQUID_NONE)
                        {
                        SpawnSplashXY(hitx,hity,hitz,hitsect);
                        continue;
                        }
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
                    HitBreakWall(&wall[hitwall], hitx, hity, hitz, daang, 0);
                    continue;
                    }

                QueueHole(daang,hitsect,hitwall,hitx,hity,hitz);
                }

            // hit a sprite?
            if (hitsprite >= 0)
                {
                hsp = &sprite[hitsprite];

                if (hsp->lotag == TAG_SPRITE_HIT_MATCH)
                    {
                    if (MissileHitMatch(-1, WPN_UZI, hitsprite))
                        continue;
                    }

                if (TEST(hsp->extra, SPRX_BREAKABLE))
                    {
                    HitBreakSprite(hitsprite,0);
                    continue;
                    }

                if (BulletHitSprite(sp, hitsprite, hitsect, hitwall, hitx, hity, hitz, 0))
                    continue;

                // hit a switch?
                if (TEST(hsp->cstat, CSTAT_SPRITE_WALL) && (hsp->lotag || hsp->hitag))
                    {
                    ShootableSwitch(hitsprite,-1);
                    }
                }


            j = SpawnTurretSparks(sp, hitsect, hitwall, hitx, hity, hitz, daang);
            DoHitscanDamage(j, hitsprite);
            }
        }

    return (0);
    }


int
InitEnemyUzi(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP,wp;
    USERp u = User[SpriteNum];
    USERp wu;
    short daang, j;
    short hitsect = -2, hitwall = -2, hitsprite = -2;
    int hitx = -2, hity = -2, hitz = -2, daz;
    int zh;
    VOID InitUziShell(PLAYERp);
    static short alternate;


    // Make sprite shade brighter
    u->Vis = 128;

    setspritez(SpriteNum, sp->x, sp->y, sp->z);

    if (u->ID == ZILLA_RUN_R0)
        {
        zh = SPRITEp_TOS(sp);
        zh += Z(20);
        } else
        {
        zh = SPRITEp_SIZE_Z(sp);
        zh -= DIV4(zh);
        }
    daz = sp->z - zh;

    if (AimHitscanToTarget(sp, &daz, &daang, 200) != -1)
        {
        // set angle to player and also face player when attacking
        sp->ang = daang;
        daang += RANDOM_RANGE(24) - 12;
        daang = NORM_ANGLE(daang);
        daz += RANDOM_RANGE(Z(40)) - Z(20);
        }
    else
        {
        // couldn't shoot target for some reason

        // don't bother wasting processing 50% of the time
        if (RANDOM_P2(1024) < 512)
            return(0);

        daz = 0;
        daang = NORM_ANGLE(sp->ang + (RANDOM_P2(128)) - 64);
        }

    FAFhitscan(sp->x, sp->y, sp->z - zh, sp->sectnum,      // Start position
        sintable[NORM_ANGLE(daang + 512)],      // X vector of 3D ang
        sintable[NORM_ANGLE(daang)],    // Y vector of 3D ang
        daz,                            // Z vector of 3D ang
        &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

    if (hitsect < 0)
        return(0);

    if(RANDOM_P2(1024<<4)>>4 > 700)
        {
        if(u->ID == TOILETGIRL_R0 || u->ID == WASHGIRL_R0 || u->ID == CARGIRL_R0)
            SpawnShell(SpriteNum,-3);
        else
            SpawnShell(SpriteNum,-2); // Enemy Uzi shell
        }

    if ((alternate++)>2) alternate = 0;
    if(!alternate)
        {
        if(sp->pal == PALETTE_PLAYER3 || sp->pal == PALETTE_PLAYER5 ||
            sp->pal == PAL_XLAT_LT_GREY || sp->pal == PAL_XLAT_LT_TAN)
            PlaySound(DIGI_M60, &sp->x, &sp->y, &sp->z, v3df_none);
        else
            PlaySound(DIGI_NINJAUZIATTACK, &sp->x, &sp->y, &sp->z, v3df_none);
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
            return(0);
            }

        QueueHole(daang,hitsect,hitwall,hitx,hity,hitz);
        }

    if (hitsprite >= 0)
        {
        if (BulletHitSprite(sp, hitsprite, hitsect, hitwall, hitx, hity, hitz, 0))
            return(0);
        }

    j = SpawnSprite(STAT_MISSILE, UZI_SMOKE+2, s_UziSmoke, hitsect, hitx, hity, hitz, daang, 0);
    wp = &sprite[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SMOKE_REPEAT;
    wp->yrepeat = UZI_SMOKE_REPEAT;

    if (u->ID == ZOMBIE_RUN_R0)
        SetOwner(sp->owner, j);
    else
        SetOwner(SpriteNum, j);

    User[j]->WaitTics = 63;
    //SET(wp->cstat, CSTAT_SPRITE_TRANSLUCENT | CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);

    wp->clipdist = 32L >> 2;
    //HitscanSpriteAdjust(j, hitwall);

    j = SpawnSprite(STAT_MISSILE, UZI_SMOKE, s_UziSmoke, hitsect, hitx, hity, hitz, daang, 0);
    wp = &sprite[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SMOKE_REPEAT;
    wp->yrepeat = UZI_SMOKE_REPEAT;
    SetOwner(SpriteNum, j);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    wp->clipdist = 8 >> 2;

    HitscanSpriteAdjust(j, hitwall);
    DoHitscanDamage(j, hitsprite);

    j = SpawnSprite(STAT_MISSILE, UZI_SPARK, s_UziSpark, hitsect, hitx, hity, hitz, daang, 0);
    wp = &sprite[j];
    wu = User[j];
    wp->shade = -40;
    wp->xrepeat = UZI_SPARK_REPEAT;
    wp->yrepeat = UZI_SPARK_REPEAT;
    SetOwner(SpriteNum, j);
    wu->spal = wp->pal;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    wp->clipdist = 8 >> 2;

    HitscanSpriteAdjust(j, hitwall);

    if (RANDOM_P2(1024) < 100)
    {
        PlaySound(DIGI_RICHOCHET1,&wp->x, &wp->y, &wp->z, v3df_none);
    }
    else
    if (RANDOM_P2(1024) < 100)
        PlaySound(DIGI_RICHOCHET2,&wp->x, &wp->y, &wp->z, v3df_none);

    return (0);
    }


int
InitGrenade(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    short oclipdist;
    int zvel;
    BOOL auto_aim = FALSE;

    DoPlayerBeginRecoil(pp, GRENADE_RECOIL_AMT);

    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_30MMFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    // Make sprite shade brighter
    u->Vis = 128;

    nx = pp->posx;
    ny = pp->posy;
    nz = pp->posz + pp->bob_z + Z(8);

    // Spawn a shot
    // Inserting and setting up variables
    w = SpawnSprite(STAT_MISSILE, GRENADE, &s_Grenade[0][0], pp->cursectnum,
        nx, ny, nz, pp->pang, GRENADE_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    // don't throw it as far if crawling
    if (TEST(pp->Flags, PF_CRAWLING))
        {
        wp->xvel -= DIV4(wp->xvel);
        }

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Grenade[0]);
    SET(wu->Flags, SPR_XFLIP_TOGGLE);

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 32;
    wp->xrepeat = 32;
    wp->shade = -15;
    //wp->clipdist = 80L>>2;
    wp->clipdist = 32L>>2;
    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 200;
    wu->ceiling_dist = Z(3);
    wu->floor_dist = Z(3);
    wu->Counter = 0;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK);

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);

    ////DSPRINTF(ds,"horiz %d, ho %d, ho+ho %d",pp->horiz, pp->horizoff, pp->horizoff + pp->horiz);
    //MONO_PRINT(ds);

    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 800);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    // don't do smoke for this movement
    SET(wu->Flags, SPR_BOUNCE);
    MissileSetPos(w, DoGrenade, 1000);
    RESET(wu->Flags, SPR_BOUNCE);

    pp->SpriteP->clipdist = oclipdist;

    zvel = wp->zvel;
    if (WeaponAutoAim(pp->SpriteP, w, 32, FALSE) >= 0)
        {
        auto_aim = TRUE;
        }
    wp->zvel = zvel;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    if (!auto_aim)
        {
        // adjust xvel according to player velocity
        wu->xchange += pp->xvect>>14;
        wu->ychange += pp->yvect>>14;
        }

    wu->Counter2 = TRUE;  // Phosphorus Grenade

    return (0);
    }

int
InitSpriteGrenade(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;


    PlaySound(DIGI_30MMFIRE, &sp->x, &sp->y, &sp->z, v3df_dontpan|v3df_doppler);

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - Z(40);

    // Spawn a shot
    // Inserting and setting up variables
    w = SpawnSprite(STAT_MISSILE, GRENADE, &s_Grenade[0][0], sp->sectnum,
        nx, ny, nz, sp->ang, GRENADE_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    wu->RotNum = 5;
    NewStateGroup(w, &sg_Grenade[0]);
    SET(wu->Flags, SPR_XFLIP_TOGGLE);

    if (u->ID == ZOMBIE_RUN_R0)
        SetOwner(sp->owner, w);
    else
        SetOwner(SpriteNum, w);
    wp->yrepeat = 32;
    wp->xrepeat = 32;
    wp->shade = -15;
    //wp->clipdist = 80L>>2;
    wp->clipdist = 32L>>2;
    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 200;
    wu->ceiling_dist = Z(3);
    wu->floor_dist = Z(3);
    wu->Counter = 0;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    SET(wp->cstat, CSTAT_SPRITE_BLOCK);


    //wp->zvel = (-RANDOM_RANGE(100) * HORIZ_MULT);
    wp->zvel = -2000;

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = wp->zvel;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 800);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    // don't do smoke for this movement
    SET(wu->Flags, SPR_BOUNCE);
    MissileSetPos(w, DoGrenade, 400);
    RESET(wu->Flags, SPR_BOUNCE);

    return (0);
    }

int
InitMine(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;
    int dot;

    PlayerUpdateAmmo(pp, u->WeaponNum, -1);

    PlaySound(DIGI_MINETHROW, &pp->posx, &pp->posy, &pp->posz, v3df_dontpan|v3df_doppler);

    nx = pp->posx;
    ny = pp->posy;
    nz = pp->posz + pp->bob_z + Z(8);

    // Spawn a shot
    // Inserting and setting up variables
    w = SpawnSprite(STAT_MISSILE, MINE, s_Mine, pp->cursectnum,
        nx, ny, nz, pp->pang, MINE_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(pp->PlayerSprite, w);
    wp->yrepeat = 32;
    wp->xrepeat = 32;
    wp->shade = -15;
    wp->clipdist = 128L>>2;
    wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);
    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 200;
    wu->ceiling_dist = Z(5);
    wu->floor_dist = Z(5);
    wu->Counter = 0;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
    wu->spal = wp->pal = User[pp->PlayerSprite]->spal; // Set sticky color

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    //wp->zvel = ((100 - pp->horiz) * HORIZ_MULT);

    MissileSetPos(w, DoMine, 800);

    wu->zchange = wp->zvel>>1;
    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);

    dot = DOT_PRODUCT_2D(pp->xvect, pp->yvect, sintable[NORM_ANGLE(pp->pang+512)], sintable[pp->pang]);

    // don't adjust for strafing
    if (labs(dot) > 10000)
        {
        // adjust xvel according to player velocity
        wu->xchange += pp->xvect>>13;
        wu->ychange += pp->yvect>>13;
        }

    return (0);
    }

int
InitEnemyMine(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    USERp wu;
    SPRITEp wp;
    int nx, ny, nz;
    short w;


    PlaySound(DIGI_MINETHROW, &sp->x, &sp->y, &sp->z, v3df_dontpan|v3df_doppler);

    nx = sp->x;
    ny = sp->y;
    nz = sp->z - Z(40);

    // Spawn a shot
    // Inserting and setting up variables
    w = SpawnSprite(STAT_MISSILE, MINE, s_Mine, sp->sectnum,
        nx, ny, nz, sp->ang, MINE_VELOCITY);

    wp = &sprite[w];
    wu = User[w];

    SetOwner(SpriteNum, w);
    wp->yrepeat = 32;
    wp->xrepeat = 32;
    wp->shade = -15;
    wp->clipdist = 128L>>2;

    wu->WeaponNum = u->WeaponNum;
    wu->Radius = 200;
    wu->ceiling_dist = Z(5);
    wu->floor_dist = Z(5);
    wu->Counter = 0;
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(wp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
    wu->spal = wp->pal = User[SpriteNum]->spal; // Set sticky color

    if (SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    MissileSetPos(w, DoMine, 300);
    wp->ang = NORM_ANGLE(wp->ang-512);
    MissileSetPos(w, DoMine, 300);
    wp->ang = NORM_ANGLE(wp->ang+512);

    wu->zchange = -5000;
    //CON_Message("change = %ld",wu->zchange);
    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);

    return (0);
    }

int
HelpMissileLateral(SHORT Weapon, int dist)
    {
    SPRITEp sp = &sprite[Weapon];
    USERp u = User[Weapon];
    int xchange, ychange;
    short old_xvel;
    short old_clipdist;

    old_xvel = sp->xvel;
    old_clipdist = sp->clipdist;

    sp->xvel = dist;
    xchange = MOVEx(sp->xvel, sp->ang);
    ychange = MOVEy(sp->xvel, sp->ang);

    sp->clipdist = 32L >> 2;

    //u->ret = move_missile(Weapon, xchange, ychange, 0, Z(16), Z(16), CLIPMASK_MISSILE, 1);
    u->ret = move_missile(Weapon, xchange, ychange, 0, Z(16), Z(16), 0, 1);

// !JIM! Should this be fatal, it seems to fail check alot, but doesn't crash game or anything
// when I commented it out.
//    ASSERT(!u->ret);

    sp->xvel = old_xvel;
    sp->clipdist = old_clipdist;

    u->ox = sp->x;
    u->oy = sp->y;
    u->oz = sp->z;
    return (0);
    }


int
InitFireball(PLAYERp pp)
    {
    USERp u = User[pp->PlayerSprite];
    SPRITEp wp;
    int nx = 0, ny = 0, nz;
    short w;
    USERp wu;
    short oclipdist;
    int zvel;

    PlayerUpdateAmmo(pp, WPN_HOTHEAD, -1);

    PlaySound(DIGI_HEADFIRE, &pp->posx, &pp->posy, &pp->posz, v3df_none);

    // Make sprite shade brighter
    u->Vis = 128;

    nx += pp->posx;
    ny += pp->posy;

    nz = pp->posz + pp->bob_z + Z(15);

    w = SpawnSprite(STAT_MISSILE, FIREBALL1, s_Fireball, pp->cursectnum, nx, ny, nz, pp->pang, FIREBALL_VELOCITY);
    wp = &sprite[w];
    wu = User[w];

    wp->hitag = LUMINOUS; //Always full brightness
    wp->xrepeat = 40;
    wp->yrepeat = 40;
    wp->shade = -40;
    wp->clipdist = 32>>2;
    SetOwner(pp->PlayerSprite, w);
    SET(wp->cstat, CSTAT_SPRITE_YCENTER);
    wu->Radius = 100;

    wu->ceiling_dist = Z(6);
    wu->floor_dist = Z(6);
    //zvel = ((100 - pp->horiz) * (100+ADJUST));
    zvel = ((100 - pp->horiz) * (240L));

    //wu->RotNum = 5;
    //NewStateGroup(w, &sg_Fireball);
    //SET(wu->Flags, SPR_XFLIP_TOGGLE);

    // at certain angles the clipping box was big enough to block the
    // initial positioning of the fireball.
    oclipdist = pp->SpriteP->clipdist;
    pp->SpriteP->clipdist = 0;

    wp->ang = NORM_ANGLE(wp->ang + 512);
    HelpMissileLateral(w, 2100);
    wp->ang = NORM_ANGLE(wp->ang - 512);

    if (TEST(pp->Flags, PF_DIVING) || SpriteInUnderwaterArea(wp))
        SET(wu->Flags, SPR_UNDERWATER);

    if (TestMissileSetPos(w, DoFireball, 1200, mulscale16(zvel,44000)))
        {
        pp->SpriteP->clipdist = oclipdist;
        KillSprite(w);
        return(0);
        }

    pp->SpriteP->clipdist = oclipdist;

    wp->zvel = zvel >> 1;
    if (WeaponAutoAimZvel(pp->SpriteP, w, &zvel, 32, FALSE) == -1)
        {
        wp->ang = NORM_ANGLE(wp->ang - 9);
        }

    wu->xchange = MOVEx(wp->xvel, wp->ang);
    wu->ychange = MOVEy(wp->xvel, wp->ang);
    wu->zchange = zvel;

    return (0);
    }

int
InitEnemyFireball(short SpriteNum)
    {
    SPRITEp sp = User[SpriteNum]->SpriteP, fp = NULL;
    USERp u = User[SpriteNum];
    SPRITEp wp;
    int nz, dist;
    int size_z;
    short w;
    USERp wu;
    SPRITEp tsp;
    int i, targ_z, xchange, ychange;

    static short lat_ang[] =
      {
      512, -512
      };

    ASSERT(SpriteNum >= 0);

    tsp = u->tgt_sp;

    PlaySound(DIGI_FIREBALL1, &sp->x, &sp->y, &sp->z, v3df_none);

    // get angle to player and also face player when attacking
    sp->ang = NORM_ANGLE(getangle(tsp->x - sp->x, tsp->y - sp->y));

    size_z = Z(SPRITEp_SIZE_Y(sp));
    //nz = sp->z - size_z + DIV4(size_z) + DIV8(size_z);
    nz = sp->z - size_z + DIV4(size_z) + DIV8(size_z) + Z(4);

    xchange = MOVEx(GORO_FIREBALL_VELOCITY, sp->ang);
    ychange = MOVEy(GORO_FIREBALL_VELOCITY, sp->ang);

    for (i = 0; i < 2; i++)
        {
        w = SpawnSprite(STAT_MISSILE, GORO_FIREBALL, s_Fireball, sp->sectnum,
                sp->x, sp->y, nz, sp->ang, GORO_FIREBALL_VELOCITY);

        wp = &sprite[w];
        wu = User[w];

        wp->hitag = LUMINOUS; //Always full brightness
        wp->xrepeat = 20;
        wp->yrepeat = 20;
        wp->shade = -40;
        //wp->owner = SpriteNum;
        SetOwner(SpriteNum, w);
        wp->zvel = 0;
        wp->clipdist = 16>>2;

        wp->ang = NORM_ANGLE(wp->ang + lat_ang[i]);
        HelpMissileLateral(w, 500L);
        wp->ang = NORM_ANGLE(wp->ang - lat_ang[i]);

        wu->xchange = xchange;
        wu->ychange = ychange;

        //MissileSetPos(w, DoFireball, 700);
        MissileSetPos(w, DoFireball, 700);

        if (i == 0)
            {
            // back up first one
            fp = wp;

            // find the distance to the target (player)
            dist = ksqrt(SQ(wp->x - tsp->x) + SQ(wp->y - tsp->y));
            //dist = Distance(wp->x, wp->y, tsp->x, tsp->y);

            // Determine target Z value
            //targ_z = tsp->z - Z(SPRITEp_SIZE_Y(sp)) + Z(DIV2(SPRITEp_SIZE_Y(sp)));
            //targ_z = tsp->z;
            targ_z = tsp->z - DIV2(Z(SPRITEp_SIZE_Y(sp)));

            // (velocity * difference between the target and the throwing star) /
            // distance
            if (dist != 0)
                wu->zchange = wp->zvel = (GORO_FIREBALL_VELOCITY * (targ_z - wp->z)) / dist;
            }
        else
            {
            // use the first calculations so the balls stay together
            wu->zchange = wp->zvel = fp->zvel;
            }
        }

    return(0);

    }

///////////////////////////////////////////////////////////////////////////////
// for hitscans or other uses
///////////////////////////////////////////////////////////////////////////////

BOOL
WarpToUnderwater(short *sectnum, int *x, int *y, int *z)
    {
    short i, nexti;
    SECT_USERp sectu = SectUser[*sectnum];
    SPRITEp under_sp = NULL, over_sp = NULL;
    short over, under;
    int sx, sy;

    // 0 not valid for water match tags
    if (sectu->number == 0)
        return(FALSE);

    // search for DIVE_AREA "over" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_DIVE_AREA], i, nexti)
        {
        over_sp = &sprite[i];

        if (TEST(sector[over_sp->sectnum].extra, SECTFX_DIVE_AREA) &&
            SectUser[over_sp->sectnum] &&
            SectUser[over_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    // search for UNDERWATER "under" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_UNDERWATER], i, nexti)
        {
        under_sp = &sprite[i];

        if (TEST(sector[under_sp->sectnum].extra, SECTFX_UNDERWATER) &&
            SectUser[under_sp->sectnum] &&
            SectUser[under_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    // get the offset from the sprite
    sx = over_sp->x - *x;
    sy = over_sp->y - *y;

    // update to the new x y position
    *x = under_sp->x - sx;
    *y = under_sp->y - sy;

    over = over_sp->sectnum;
    under = under_sp->sectnum;

    if (GetOverlapSector(*x, *y, &over, &under) == 2)
        {
        *sectnum = under;
        }
    else
        {
        *sectnum = under;
        }

    *z = sector[under_sp->sectnum].ceilingz + Z(1);

    return(TRUE);
    }

BOOL
WarpToSurface(short *sectnum, int *x, int *y, int *z)
    {
    short i, nexti;
    SECT_USERp sectu = SectUser[*sectnum];
    short over, under;
    int sx, sy;

    SPRITEp under_sp = NULL, over_sp = NULL;

    // 0 not valid for water match tags
    if (sectu->number == 0)
        return(FALSE);

    // search for UNDERWATER "under" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_UNDERWATER], i, nexti)
        {
        under_sp = &sprite[i];

        if (TEST(sector[under_sp->sectnum].extra, SECTFX_UNDERWATER) &&
            SectUser[under_sp->sectnum] &&
            SectUser[under_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    // search for DIVE_AREA "over" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_DIVE_AREA], i, nexti)
        {
        over_sp = &sprite[i];

        if (TEST(sector[over_sp->sectnum].extra, SECTFX_DIVE_AREA) &&
            SectUser[over_sp->sectnum] &&
            SectUser[over_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    // get the offset from the under sprite
    sx = under_sp->x - *x;
    sy = under_sp->y - *y;

    // update to the new x y position
    *x = over_sp->x - sx;
    *y = over_sp->y - sy;

    over = over_sp->sectnum;
    under = under_sp->sectnum;

    if (GetOverlapSector(*x, *y, &over, &under))
        {
        *sectnum = over;
        }

    *z = sector[over_sp->sectnum].floorz - Z(2);

    //MissileWaterAdjust(sp - sprite);

    return(TRUE);
    }


BOOL
SpriteWarpToUnderwater(SPRITEp sp)
    {
    USERp u = User[sp - sprite];
    short i, nexti;
    SECT_USERp sectu = SectUser[sp->sectnum];
    SPRITEp under_sp = NULL, over_sp = NULL;
    short over, under;
    int sx, sy;

    // 0 not valid for water match tags
    if (sectu->number == 0)
        return(FALSE);

    // search for DIVE_AREA "over" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_DIVE_AREA], i, nexti)
        {
        over_sp = &sprite[i];

        if (TEST(sector[over_sp->sectnum].extra, SECTFX_DIVE_AREA) &&
            SectUser[over_sp->sectnum] &&
            SectUser[over_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    // search for UNDERWATER "under" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_UNDERWATER], i, nexti)
        {
        under_sp = &sprite[i];

        if (TEST(sector[under_sp->sectnum].extra, SECTFX_UNDERWATER) &&
            SectUser[under_sp->sectnum] &&
            SectUser[under_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    // get the offset from the sprite
    sx = over_sp->x - sp->x;
    sy = over_sp->y - sp->y;

    // update to the new x y position
    sp->x = under_sp->x - sx;
    sp->y = under_sp->y - sy;

    over = over_sp->sectnum;
    under = under_sp->sectnum;

    if (GetOverlapSector(sp->x, sp->y, &over, &under) == 2)
        {
        changespritesect(sp - sprite, under);
        }
    else
        {
        changespritesect(sp - sprite, over);
        }

    //sp->z = sector[under_sp->sectnum].ceilingz + Z(6);
    sp->z = sector[under_sp->sectnum].ceilingz + u->ceiling_dist+Z(1);

    u->ox = sp->x;
    u->oy = sp->y;
    u->oz = sp->z;

    return(TRUE);
    }

BOOL
SpriteWarpToSurface(SPRITEp sp)
    {
    USERp u = User[sp - sprite];
    short i, nexti;
    SECT_USERp sectu = SectUser[sp->sectnum];
    short over, under;
    int sx, sy;

    SPRITEp under_sp = NULL, over_sp = NULL;

    // 0 not valid for water match tags
    if (sectu->number == 0)
        return(FALSE);

    // search for UNDERWATER "under" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_UNDERWATER], i, nexti)
        {
        under_sp = &sprite[i];

        if (TEST(sector[under_sp->sectnum].extra, SECTFX_UNDERWATER) &&
            SectUser[under_sp->sectnum] &&
            SectUser[under_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    if (under_sp->lotag == 0)
        return(FALSE);

    // search for DIVE_AREA "over" sprite for reference point
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_DIVE_AREA], i, nexti)
        {
        over_sp = &sprite[i];

        if (TEST(sector[over_sp->sectnum].extra, SECTFX_DIVE_AREA) &&
            SectUser[over_sp->sectnum] &&
            SectUser[over_sp->sectnum]->number == sectu->number)
            {
            break;
            }
        }

    // get the offset from the under sprite
    sx = under_sp->x - sp->x;
    sy = under_sp->y - sp->y;

    // update to the new x y position
    sp->x = over_sp->x - sx;
    sp->y = over_sp->y - sy;

    over = over_sp->sectnum;
    under = under_sp->sectnum;

    if (GetOverlapSector(sp->x, sp->y, &over, &under))
        {
        changespritesect(sp - sprite, over);
        }

    sp->z = sector[over_sp->sectnum].floorz - Z(2);

    // set z range and wade depth so we know how high to set view
    DoActorZrange(sp - sprite);
    MissileWaterAdjust(sp - sprite);


    u->ox = sp->x;
    u->oy = sp->y;
    u->oz = sp->z;

    return(TRUE);
    }


int
SpawnSplash(short SpriteNum)
    {
    USERp u = User[SpriteNum], wu;
    SPRITEp sp = User[SpriteNum]->SpriteP, wp;
    short w;

    SECT_USERp sectu = SectUser[sp->sectnum];
    SECTORp sectp = &sector[sp->sectnum];

    if (Prediction)
        return(0);

    if (sectu && (TEST(sectp->extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_NONE))
        return(0);

    if (sectu && TEST(sectp->floorstat, FLOOR_STAT_PLAX))
        return(0);

    PlaySound(DIGI_SPLASH1, &sp->x, &sp->y, &sp->z, v3df_none);

    DoActorZrange(SpriteNum);
    MissileWaterAdjust(SpriteNum);

    w = SpawnSprite(STAT_MISSILE, SPLASH, s_Splash, sp->sectnum, sp->x, sp->y, u->loz, sp->ang, 0);
    wp = &sprite[w];
    wu = User[w];

    if (sectu && TEST(sectp->extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        wu->spal = wp->pal = PALETTE_RED_LIGHTING;

    wp->xrepeat = 45;
    wp->yrepeat = 42;
    wp->shade = sector[sp->sectnum].floorshade - 10;

    return (0);
    }

int
SpawnSplashXY(int hitx, int hity, int hitz, short sectnum)
    {
    USERp wu;
    SPRITEp wp;
    short w;
    //short sectnum=0;

    SECT_USERp sectu;
    SECTORp sectp;

    if (Prediction)
        return(0);

    sectu = SectUser[sectnum];
    sectp = &sector[sectnum];

    if (sectu && (TEST(sectp->extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_NONE))
        return(0);

    if (sectu && TEST(sectp->floorstat, FLOOR_STAT_PLAX))
        return(0);

    w = SpawnSprite(STAT_MISSILE, SPLASH, s_Splash, sectnum, hitx, hity, hitz, 0, 0);
    wp = &sprite[w];
    wu = User[w];

    if (sectu && TEST(sectp->extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        wu->spal = wp->pal = PALETTE_RED_LIGHTING;

    wp->xrepeat = 45;
    wp->yrepeat = 42;
    wp->shade = sector[wp->sectnum].floorshade - 10;

    return (0);
    }

int
SpawnUnderSplash(short SpriteNum)
    {
    USERp u = User[SpriteNum], wu;
    SPRITEp sp = User[SpriteNum]->SpriteP, wp;
    short w;

    SECT_USERp sectu = SectUser[sp->sectnum];
    SECTORp sectp = &sector[sp->sectnum];

    return(0);

    if (Prediction)
        return(0);

    if (sectu && (TEST(sectp->extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_NONE))
        return(0);

    DoActorZrange(SpriteNum);
    MissileWaterAdjust(SpriteNum);

    w = SpawnSprite(STAT_MISSILE, SPLASH, s_Splash, sp->sectnum, sp->x, sp->y, u->hiz, sp->ang, 0);
    wp = &sprite[w];
    wu = User[w];

    if (sectu && TEST(sectp->extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        wu->spal = wp->pal = PALETTE_RED_LIGHTING;

    wp->xrepeat = 72;
    wp->yrepeat = 90;
    wp->shade = sector[sp->sectnum].floorshade - 10;
    SET(wp->cstat, CSTAT_SPRITE_YFLIP);

    return (0);
    }

BOOL
MissileHitDiveArea(short SpriteNum)
    {
    USERp u = User[SpriteNum];
    SPRITEp sp = User[SpriteNum]->SpriteP;

    // correctly set underwater bit for missiles
    // in Stacked water areas.
    if (FAF_ConnectArea(sp->sectnum))
        {
        if (SectorIsUnderwaterArea(sp->sectnum))
            SET(u->Flags, SPR_UNDERWATER);
        else
            RESET(u->Flags, SPR_UNDERWATER);
        }

    if (!u->ret)
        return (FALSE);

    switch (TEST(u->ret, HIT_MASK))
        {
    case HIT_SECTOR:
            {
            short hitsect;

            hitsect = NORM_SECTOR(u->ret);

            if (SpriteInDiveArea(sp))
                {
                // make sure you are close to the floor
                if (sp->z < DIV2(u->hiz + u->loz))
                    return(FALSE);

                // Check added by Jim because of sprite bridge over water
                if (sp->z < (sector[hitsect].floorz-Z(20)))
                    return(FALSE);

                SET(u->Flags, SPR_UNDERWATER);
                SpawnSplash(sp - sprite);
                SpriteWarpToUnderwater(sp);
                //SpawnUnderSplash(sp - sprite);
                u->ret = 0;
                PlaySound(DIGI_PROJECTILEWATERHIT, &sp->x, &sp->y, &sp->z, v3df_none);
                return (TRUE);
                }
            else
            if (SpriteInUnderwaterArea(sp))
                {
                // make sure you are close to the ceiling
                if (sp->z > DIV2(u->hiz + u->loz))
                    return(FALSE);

                RESET(u->Flags, SPR_UNDERWATER);
                if (!SpriteWarpToSurface(sp))
                    {
                    return (FALSE);
                    }
                SpawnSplash(sp - sprite);
                u->ret = 0;
                return (TRUE);
                }

            break;
            }
        }

    return (FALSE);
    }

int
SpawnBubble(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum], bp;
    USERp bu;
    short b;

    if (Prediction)
        return(-1);

    b = SpawnSprite(STAT_MISSILE, BUBBLE, s_Bubble, sp->sectnum, sp->x, sp->y, sp->z, sp->ang, 0);
    bp = &sprite[b];
    bu = User[b];

    //PlaySound(DIGI_BUBBLES, &sp->x, &sp->y, &sp->z, v3df_none);

    bp->xrepeat = 8 + (RANDOM_P2(8 << 8) >> 8);
    bp->yrepeat = bp->xrepeat;
    bu->sx = bp->xrepeat;
    bu->sy = bp->yrepeat;
    bu->ceiling_dist = Z(1);
    bu->floor_dist = Z(1);
    bp->shade = sector[sp->sectnum].floorshade - 10;
    bu->WaitTics = 120 * 120;
    bp->zvel = 512;
    bp->clipdist = 12 >> 2;
    SET(bp->cstat, CSTAT_SPRITE_YCENTER);
    SET(bu->Flags, SPR_UNDERWATER);
    bp->shade = -60; // Make em brighter

    return (b);
    }

int
DoVehicleSmoke(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    sp->z -= sp->zvel;

    sp->x += u->xchange;
    sp->y += u->ychange;


    return (FALSE);
    }

int
DoWaterSmoke(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];

    sp->z -= sp->zvel;

    return (FALSE);
    }

int
SpawnVehicleSmoke(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum],np;
    USERp nu;
    short new;

    if (MoveSkip2 != 0)
        return(FALSE);

    new = SpawnSprite(STAT_MISSILE, PUFF, s_VehicleSmoke, sp->sectnum,
        sp->x, sp->y, sp->z - RANDOM_P2(Z(8)), sp->ang, 0);

    np = &sprite[new];
    nu = User[new];

    nu->WaitTics = 1*120;
    np->shade = -40;
    np->xrepeat = 64;
    np->yrepeat = 64;
    SET(np->cstat, CSTAT_SPRITE_YCENTER);
    RESET(np->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    if (RANDOM_P2(1024) < 512)
        SET(np->cstat, CSTAT_SPRITE_XFLIP);
    if (RANDOM_P2(1024) < 512)
        SET(np->cstat, CSTAT_SPRITE_YFLIP);

    np->ang = RANDOM_P2(2048);
    np->xvel = RANDOM_P2(32);
    nu->xchange = MOVEx(np->xvel, np->ang);
    nu->ychange = MOVEy(np->xvel, np->ang);
    np->zvel = Z(4) + RANDOM_P2(Z(4));

    return (FALSE);
    }

int
SpawnSmokePuff(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum],np;
    USERp nu;
    short new;

    new = SpawnSprite(STAT_MISSILE, PUFF, s_WaterSmoke, sp->sectnum,
        sp->x, sp->y, sp->z - RANDOM_P2(Z(8)), sp->ang, 0);

    np = &sprite[new];
    nu = User[new];

    nu->WaitTics = 1*120;
    np->shade = -40;
    np->xrepeat = 64;
    np->yrepeat = 64;
    SET(np->cstat, CSTAT_SPRITE_YCENTER);
    RESET(np->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    if (RANDOM_P2(1024) < 512)
        SET(np->cstat, CSTAT_SPRITE_XFLIP);
    if (RANDOM_P2(1024) < 512)
        SET(np->cstat, CSTAT_SPRITE_YFLIP);

    np->ang = RANDOM_P2(2048);
    np->xvel = RANDOM_P2(32);
    nu->xchange = MOVEx(np->xvel, np->ang);
    nu->ychange = MOVEy(np->xvel, np->ang);
    //np->zvel = Z(4) + RANDOM_P2(Z(4));
    np->zvel = Z(1) + RANDOM_P2(Z(2));

    return (FALSE);
    }


int
DoBubble(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    sp->z -= sp->zvel;
    sp->zvel += 32;

    if (sp->zvel > 768)
        sp->zvel = 768;

    u->sx += 1;
    u->sy += 1;

    if (u->sx > 32)
        {
        u->sx = 32;
        u->sy = 32;
        }

    sp->xrepeat = u->sx + (RANDOM_P2(8 << 8) >> 8) - 4;
    sp->yrepeat = u->sy + (RANDOM_P2(8 << 8) >> 8) - 4;

    if (sp->z < sector[sp->sectnum].ceilingz)
        {
        if (SectorIsUnderwaterArea(u->hi_sectp - sector))
            {
            if (!SpriteWarpToSurface(sp))
                {
                KillSprite(SpriteNum);
                return (TRUE);
                }

            RESET(u->Flags, SPR_UNDERWATER);
            // stick around above water for this long
            u->WaitTics = (RANDOM_P2(64 << 8) >> 8);
            }
        else
            {
            KillSprite(SpriteNum);
            return (TRUE);
            }
        }

    if (!TEST(u->Flags, SPR_UNDERWATER))
        {
        if ((u->WaitTics -= MISSILEMOVETICS) <= 0)
            {
            KillSprite(SpriteNum);
            return (TRUE);
            }
        }
    else
        // just in case its stuck somewhere kill it after a while
        {
        if ((u->WaitTics -= MISSILEMOVETICS) <= 0)
            {
            KillSprite(SpriteNum);
            return (TRUE);
            }
        }

    return (FALSE);
    }

// this needs to be called before killsprite
// whenever killing a sprite that you aren't completely sure what it is, like
// with the drivables, copy sectors, break sprites, etc
VOID
SpriteQueueDelete(short SpriteNum)
    {
    int i;

    for (i = 0; i < MAX_STAR_QUEUE; i++)
        if (StarQueue[i] == SpriteNum)
            StarQueue[i] = -1;

    for (i = 0; i < MAX_HOLE_QUEUE; i++)
        if (HoleQueue[i] == SpriteNum)
            HoleQueue[i] = -1;

    for (i = 0; i < MAX_WALLBLOOD_QUEUE; i++)
        if (WallBloodQueue[i] == SpriteNum)
            WallBloodQueue[i] = -1;

    for (i = 0; i < MAX_FLOORBLOOD_QUEUE; i++)
        if (FloorBloodQueue[i] == SpriteNum)
            FloorBloodQueue[i] = -1;

    for (i = 0; i < MAX_GENERIC_QUEUE; i++)
        if (GenericQueue[i] == SpriteNum)
            GenericQueue[i] = -1;

    for (i = 0; i < MAX_LOWANGS_QUEUE; i++)
        if (LoWangsQueue[i] == SpriteNum)
            LoWangsQueue[i] = -1;
    }


void QueueReset(void)
    {
    short i;
    StarQueueHead=0;
    HoleQueueHead=0;
    WallBloodQueueHead=0;
    FloorBloodQueueHead=0;
    GenericQueueHead=0;
    LoWangsQueueHead=0;


    for (i = 0; i < MAX_STAR_QUEUE; i++)
        StarQueue[i] = -1;

    for (i = 0; i < MAX_HOLE_QUEUE; i++)
        HoleQueue[i] = -1;

    for (i = 0; i < MAX_WALLBLOOD_QUEUE; i++)
        WallBloodQueue[i] = -1;

    for (i = 0; i < MAX_FLOORBLOOD_QUEUE; i++)
        FloorBloodQueue[i] = -1;

    for (i = 0; i < MAX_GENERIC_QUEUE; i++)
        GenericQueue[i] = -1;

    for (i = 0; i < MAX_LOWANGS_QUEUE; i++)
        LoWangsQueue[i] = -1;
    }

BOOL TestDontStick(short SpriteNum, short hitsect, short hitwall, int hitz)
    {
    WALLp wp;

    (void)hitsect; (void)hitz;

    if (hitwall < 0)
        {
        ASSERT(SpriteNum>=0);
        USERp u = User[SpriteNum];
        hitwall = NORM_WALL(u->ret);
        }

    wp = &wall[hitwall];

    if (TEST(wp->extra, WALLFX_DONT_STICK))
        return(TRUE);

    // if blocking red wallo
    if (TEST(wp->cstat, CSTAT_WALL_BLOCK) && wp->nextwall >= 0)
        return(TRUE);

    return(FALSE);
    }

BOOL TestDontStickSector(short hitsect)
    {
    if (TEST(sector[hitsect].extra, SECTFX_DYNAMIC_AREA|SECTFX_SECTOR_OBJECT))
        return(TRUE);

    return(FALSE);
    }

int QueueStar(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    SPRITEp osp;

    if (TestDontStick(SpriteNum, -1, -1, sp->z))
        {
        KillSprite(SpriteNum);
        return(-1);
        }

    // can and should kill the user portion of the star
    if (StarQueue[StarQueueHead] == -1)
        {
        // new star
        if (User[SpriteNum])
            {
            FreeMem(User[SpriteNum]);
            User[SpriteNum] = NULL;
            }
        change_sprite_stat(SpriteNum, STAT_STAR_QUEUE);
        StarQueue[StarQueueHead] = SpriteNum;
        }
    else
        {
        // move old star to new stars place
        osp = &sprite[StarQueue[StarQueueHead]];
        osp->x = sp->x;
        osp->y = sp->y;
        osp->z = sp->z;
        changespritesect(StarQueue[StarQueueHead], sp->sectnum);
        KillSprite(SpriteNum);
        SpriteNum = StarQueue[StarQueueHead];
        ASSERT(sprite[SpriteNum].statnum != MAXSTATUS);
        }

    StarQueueHead = (StarQueueHead+1) & (MAX_STAR_QUEUE-1);

    return(SpriteNum);
    }

int QueueHole(short ang, short hitsect, short hitwall, int hitx, int hity, int hitz)
    {
    short w,nw,wall_ang;
    short SpriteNum;
    int nx,ny;
    SPRITEp sp;
    short sectnum;

    (void)ang;

    if (TestDontStick(-1,hitsect,hitwall,hitz))
        return(-1);

    if (HoleQueue[HoleQueueHead] == -1)
        HoleQueue[HoleQueueHead] = SpriteNum = COVERinsertsprite(hitsect, STAT_HOLE_QUEUE);
    else
        SpriteNum = HoleQueue[HoleQueueHead];

    HoleQueueHead = (HoleQueueHead+1) & (MAX_HOLE_QUEUE-1);

    sp = &sprite[SpriteNum];
    sp->owner = -1;
    sp->xrepeat = sp->yrepeat = 16;
    sp->cstat = sp->pal = sp->shade = sp->extra = sp->clipdist = sp->xoffset = sp->yoffset = 0;
    sp->x = hitx;
    sp->y = hity;
    sp->z = hitz;
    sp->picnum = 2151;
    changespritesect(SpriteNum, hitsect);

    ASSERT(sp->statnum != MAXSTATUS);

    SET(sp->cstat, CSTAT_SPRITE_WALL);
    SET(sp->cstat, CSTAT_SPRITE_ONE_SIDE);
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    w = hitwall;
    nw = wall[w].point2;
    wall_ang = NORM_ANGLE(getangle(wall[nw].x - wall[w].x, wall[nw].y - wall[w].y)+512);
    sp->ang = wall_ang;

    // move it back some
    nx = sintable[(512 + sp->ang) & 2047]<<4;
    ny = sintable[sp->ang]<<4;

    sectnum = sp->sectnum;

    clipmoveboxtracenum = 1;
    clipmove(&sp->x, &sp->y, &sp->z, &sectnum, nx, ny,
    0L, 0L, 0L, CLIPMASK_MISSILE);
    clipmoveboxtracenum = 3;

    if (sp->sectnum != sectnum)
        changespritesect(SpriteNum, sectnum);

    return(SpriteNum);
    }

#define FLOORBLOOD1 389
#define FLOORBLOOD_RATE 30
ANIMATOR DoFloorBlood;
STATE s_FloorBlood1[] =
    {
    {FLOORBLOOD1, SF_QUICK_CALL,   DoFloorBlood, &s_FloorBlood1[1]},
    {FLOORBLOOD1, FLOORBLOOD_RATE, NullAnimator, &s_FloorBlood1[0]},
    };

int QueueFloorBlood(short hitsprite)
    {
    SPRITEp hsp = &sprite[hitsprite];
    short SpriteNum;
    SPRITEp sp;
    USERp u = User[hitsprite];
    SECTORp sectp = &sector[hsp->sectnum];


    if (TEST(sectp->extra, SECTFX_SINK)||TEST(sectp->extra, SECTFX_CURRENT))
        return(-1); // No blood in water or current areas

    if (TEST(u->Flags, SPR_UNDERWATER) || SpriteInUnderwaterArea(hsp) || SpriteInDiveArea(hsp))
        return(-1); // No blood underwater!

    if (TEST(sector[hsp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_WATER)
        return(-1); // No prints liquid areas!

    if (TEST(sector[hsp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        return(-1); // Not in lave either

    if (TestDontStickSector(hsp->sectnum))
        return(-1); // Not on special sectors you don't

    if (FloorBloodQueue[FloorBloodQueueHead] != -1)
            KillSprite(FloorBloodQueue[FloorBloodQueueHead]);

    FloorBloodQueue[FloorBloodQueueHead] = SpriteNum =
    SpawnSprite(STAT_SKIP4, FLOORBLOOD1, s_FloorBlood1, hsp->sectnum, hsp->x, hsp->y, hsp->z, hsp->ang, 0);

    FloorBloodQueueHead = (FloorBloodQueueHead+1) & (MAX_FLOORBLOOD_QUEUE-1);

    sp = &sprite[SpriteNum];
    sp->owner = -1;
    // Stupid hack to fix the blood under the skull to not show through
    // x,y repeat of floor blood MUST be smaller than the sprite above it or clipping probs.
    if(u->ID == GORE_Head)
        sp->hitag = 9995;
    else
        sp->hitag = 0;
    sp->xrepeat = sp->yrepeat = 8;
    sp->cstat = sp->pal = sp->shade = sp->extra = sp->clipdist = sp->xoffset = sp->yoffset = 0;
    sp->x = hsp->x;
    sp->y = hsp->y;
    sp->z = hsp->z + Z(1);
    sp->ang = RANDOM_P2(2048); // Just make it any old angle
    sp->shade -= 5;  // Brighten it up just a bit

    SET(sp->cstat, CSTAT_SPRITE_FLOOR);
    SET(sp->cstat, CSTAT_SPRITE_ONE_SIDE);
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
    RESET(u->Flags, SPR_SHADOW);

    return(SpriteNum);
    }

#define FOOTPRINT1 2490
#define FOOTPRINT2 2491
#define FOOTPRINT3 2492
#define FOOTPRINT_RATE 30
ANIMATOR DoFootPrint;
STATE s_FootPrint1[] =
    {
    {FOOTPRINT1, FOOTPRINT_RATE, NullAnimator, &s_FootPrint1[0]},
    };
STATE s_FootPrint2[] =
    {
    {FOOTPRINT2, FOOTPRINT_RATE, NullAnimator, &s_FootPrint2[0]},
    };
STATE s_FootPrint3[] =
    {
    {FOOTPRINT3, FOOTPRINT_RATE, NullAnimator, &s_FootPrint3[0]},
    };

int QueueFootPrint(short hitsprite)
    {
    SPRITEp hsp = &sprite[hitsprite];
    short SpriteNum;
    SPRITEp sp;
    USERp u = User[hitsprite];
    USERp nu;
    short rnd_num=0;
    BOOL Found=FALSE;
    SECTORp sectp = &sector[hsp->sectnum];


    if (TEST(sectp->extra, SECTFX_SINK)||TEST(sectp->extra, SECTFX_CURRENT))
        return(-1); // No blood in water or current areas

    if(u->PlayerP)
    {
        if(TEST(u->PlayerP->Flags, PF_DIVING))
            Found = TRUE;

        // Stupid masked floor stuff!  Damn your weirdness!
        if(TEST(sector[u->PlayerP->cursectnum].ceilingstat, CEILING_STAT_PLAX))
            Found = TRUE;
        if(TEST(sector[u->PlayerP->cursectnum].floorstat, CEILING_STAT_PLAX))
            Found = TRUE;
    }

    if (TEST(u->Flags, SPR_UNDERWATER) || SpriteInUnderwaterArea(hsp) || Found || SpriteInDiveArea(hsp))
        return(-1); // No prints underwater!

    if (TEST(sector[hsp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_WATER)
        return(-1); // No prints liquid areas!

    if (TEST(sector[hsp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        return(-1); // Not in lave either

    if (TestDontStickSector(hsp->sectnum))
        return(-1); // Not on special sectors you don't

    // So, are we like, done checking now!?
    if (FloorBloodQueue[FloorBloodQueueHead] != -1)
            KillSprite(FloorBloodQueue[FloorBloodQueueHead]);

    rnd_num = RANDOM_RANGE(1024);

    if(rnd_num > 683)
        FloorBloodQueue[FloorBloodQueueHead] = SpriteNum =
        SpawnSprite(STAT_WALLBLOOD_QUEUE, FOOTPRINT1, s_FootPrint1, hsp->sectnum, hsp->x, hsp->y, hsp->z, hsp->ang, 0);
    else
    if(rnd_num > 342)
        FloorBloodQueue[FloorBloodQueueHead] = SpriteNum =
        SpawnSprite(STAT_WALLBLOOD_QUEUE, FOOTPRINT2, s_FootPrint2, hsp->sectnum, hsp->x, hsp->y, hsp->z, hsp->ang, 0);
    else
        FloorBloodQueue[FloorBloodQueueHead] = SpriteNum =
        SpawnSprite(STAT_WALLBLOOD_QUEUE, FOOTPRINT3, s_FootPrint3, hsp->sectnum, hsp->x, hsp->y, hsp->z, hsp->ang, 0);

    FloorBloodQueueHead = (FloorBloodQueueHead+1) & (MAX_FLOORBLOOD_QUEUE-1);

    // Decrease footprint count
    if(u->PlayerP)
        u->PlayerP->NumFootPrints--;


    sp = &sprite[SpriteNum];
    nu = User[SpriteNum];
    sp->hitag = 0;
    sp->owner = -1;
    sp->xrepeat = 48;
    sp->yrepeat = 54;
    sp->cstat = sp->pal = sp->shade = sp->extra = sp->clipdist = sp->xoffset = sp->yoffset = 0;
    sp->x = hsp->x;
    sp->y = hsp->y;
    sp->z = hsp->z;
    sp->ang = hsp->ang;
    RESET(nu->Flags, SPR_SHADOW);
    switch(FootMode)
    {
        case BLOOD_FOOT:
        nu->spal = sp->pal = PALETTE_PLAYER3; // Turn blue to blood red
        break;
        default:
        nu->spal = sp->pal = PALETTE_PLAYER1; // Gray water
        break;
    }


    // Alternate the feet
    left_foot = !left_foot;
    if(left_foot)
        SET(sp->cstat, CSTAT_SPRITE_XFLIP);
    SET(sp->cstat, CSTAT_SPRITE_FLOOR);
    SET(sp->cstat, CSTAT_SPRITE_ONE_SIDE);
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    return(SpriteNum);
    }

#define WALLBLOOD1  2500
#define WALLBLOOD2  2501
#define WALLBLOOD3  2502
#define WALLBLOOD4  2503
#define WALLBLOOD_RATE 30
ANIMATOR DoWallBlood;
STATE s_WallBlood1[] =
    {
    {WALLBLOOD1, SF_QUICK_CALL, DoWallBlood, &s_WallBlood1[1]},
    {WALLBLOOD1, WALLBLOOD_RATE, NullAnimator, &s_WallBlood1[0]},
    };
STATE s_WallBlood2[] =
    {
    {WALLBLOOD2, SF_QUICK_CALL, DoWallBlood, &s_WallBlood2[1]},
    {WALLBLOOD2, WALLBLOOD_RATE, NullAnimator, &s_WallBlood2[0]},
    };
STATE s_WallBlood3[] =
    {
    {WALLBLOOD3, SF_QUICK_CALL, DoWallBlood, &s_WallBlood3[1]},
    {WALLBLOOD3, WALLBLOOD_RATE, NullAnimator, &s_WallBlood3[0]},
    };
STATE s_WallBlood4[] =
    {
    {WALLBLOOD4, SF_QUICK_CALL, DoWallBlood, &s_WallBlood4[1]},
    {WALLBLOOD4, WALLBLOOD_RATE, NullAnimator, &s_WallBlood4[0]},
    };


int QueueWallBlood(short hitsprite, short ang)
    {
    SPRITEp hsp = &sprite[hitsprite];
    short w,nw,wall_ang,dang;
    short SpriteNum;
    int nx,ny;
    SPRITEp sp;
    short sectnum;
    short rndnum;
    int daz;
    short hitsect, hitwall;
    int hitx, hity, hitz;
    USERp u = User[hitsprite];


    if (TEST(u->Flags, SPR_UNDERWATER) || SpriteInUnderwaterArea(hsp) || SpriteInDiveArea(hsp))
        return(-1); // No blood underwater!

    daz = Z(RANDOM_P2(128))<<3;
    daz -= DIV2(Z(128)<<3);
    dang = (ang+(RANDOM_P2(128<<5) >> 5)) - DIV2(128);
    hitsprite=0; // Reset hitsprite

    FAFhitscan(hsp->x, hsp->y, hsp->z - Z(30), hsp->sectnum,    // Start position
        sintable[NORM_ANGLE(dang + 512)],  // X vector of 3D ang
        sintable[NORM_ANGLE(dang)],                             // Y vector of 3D ang
        daz,                                                    // Z vector of 3D ang
        &hitsect, &hitwall, &hitsprite, &hitx, &hity, &hitz, CLIPMASK_MISSILE);

    if (hitsect < 0)
        return (-1);

    #define WALLBLOOD_DIST_MAX 2500
    if (Distance(hitx, hity, hsp->x, hsp->y) > WALLBLOOD_DIST_MAX)
        return (-1);

    // hit a sprite?
    if (hitsprite >= 0)
        return (0); // Don't try to put blood on a sprite

    if(hitwall >= 0)    // Don't check if blood didn't hit a wall, otherwise the ASSERT fails!
    {
        if (TestDontStick(-1, hitsect, hitwall, hitz))
            return(-1);
    }else
        return(-1);


    if (WallBloodQueue[WallBloodQueueHead] != -1)
        KillSprite(WallBloodQueue[WallBloodQueueHead]);

    // Randomly choose a wall blood sprite
    rndnum = RANDOM_RANGE(1024);
    if(rndnum > 768)
        {
        WallBloodQueue[WallBloodQueueHead] = SpriteNum =
        SpawnSprite(STAT_WALLBLOOD_QUEUE, WALLBLOOD1, s_WallBlood1, hitsect, hitx, hity, hitz, ang, 0);
        }
    else
    if(rndnum > 512)
        {
        WallBloodQueue[WallBloodQueueHead] = SpriteNum =
        SpawnSprite(STAT_WALLBLOOD_QUEUE, WALLBLOOD2, s_WallBlood2, hitsect, hitx, hity, hitz, ang, 0);
        }
    else
    if(rndnum > 128)
        {
        WallBloodQueue[WallBloodQueueHead] = SpriteNum =
        SpawnSprite(STAT_WALLBLOOD_QUEUE, WALLBLOOD3, s_WallBlood3, hitsect, hitx, hity, hitz, ang, 0);
        }
    else
        {
        WallBloodQueue[WallBloodQueueHead] = SpriteNum =
        SpawnSprite(STAT_WALLBLOOD_QUEUE, WALLBLOOD4, s_WallBlood4, hitsect, hitx, hity, hitz, ang, 0);
        }

    WallBloodQueueHead = (WallBloodQueueHead+1) & (MAX_WALLBLOOD_QUEUE-1);

    sp = &sprite[SpriteNum];
    sp->owner = -1;
    sp->xrepeat = 30;
    sp->yrepeat = 40;   // yrepeat will grow towards 64, it's default size
    sp->cstat = sp->pal = sp->shade = sp->extra = sp->clipdist = sp->xoffset = sp->yoffset = 0;
    sp->x = hitx;
    sp->y = hity;
    sp->z = hitz;
    sp->shade -= 5;  // Brighten it up just a bit
    sp->yvel = hitwall; // pass hitwall in yvel

    SET(sp->cstat, CSTAT_SPRITE_WALL);
    SET(sp->cstat, CSTAT_SPRITE_ONE_SIDE);
    SET(sp->cstat, CSTAT_SPRITE_YCENTER);
    RESET(sp->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);

    w = hitwall;
    nw = wall[w].point2;
    wall_ang = NORM_ANGLE(getangle(wall[nw].x - wall[w].x, wall[nw].y - wall[w].y)+512);
    sp->ang = wall_ang;

    // move it back some
    nx = sintable[(512 + sp->ang) & 2047]<<4;
    ny = sintable[sp->ang]<<4;

    sectnum = sp->sectnum;

    clipmoveboxtracenum = 1;
    clipmove(&sp->x, &sp->y, &sp->z, &sectnum, nx, ny,
    0L, 0L, 0L, CLIPMASK_MISSILE);
    clipmoveboxtracenum = 3;

    if (sp->sectnum != sectnum)
        changespritesect(SpriteNum, sectnum);

    return(SpriteNum);
    }

#define FEET_IN_BLOOD_DIST 300
int
DoFloorBlood(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];

    SPRITEp psp = User[SpriteNum]->SpriteP;
    int dist, near_dist = FEET_IN_BLOOD_DIST, a,b,c;
    short pnum;
    PLAYERp pp;
    short xsiz,ysiz;


    if(sp->hitag == 9995)
        {
        xsiz = 12;
        ysiz = 12;
        }else
        {
        xsiz = 40;
        ysiz = 40;
        }

    // Make pool of blood seem to grow
    if(sp->xrepeat < xsiz && sp->xrepeat != 4)
    {
        sp->xrepeat++;
    }

    if(sp->yrepeat < ysiz && sp->xrepeat != xsiz && sp->xrepeat != 4)
    {
        sp->yrepeat++;
    }

    // See if any players stepped in blood
    if(sp->xrepeat != 4 && sp->yrepeat > 4)
    {
        TRAVERSE_CONNECT(pnum)
        {
            pp = &Player[pnum];

            DISTANCE(psp->x, psp->y, pp->posx, pp->posy, dist, a, b, c);

//      //DSPRINTF(ds,"dist = %ld\n",dist);
//      MONO_PRINT(ds);

            if (dist < near_dist)
            {
                if(pp->NumFootPrints <= 0 || FootMode != BLOOD_FOOT)
                {
                    pp->NumFootPrints = RANDOM_RANGE(10)+3;
                    FootMode = BLOOD_FOOT;
                }

            // If blood has already grown to max size, we can shrink it
                if(sp->xrepeat == 40 && sp->yrepeat > 10)
                {
                    sp->yrepeat -= 10;
                    if(sp->yrepeat <= 10)   // Shrink it down and don't use it anymore
                        sp->xrepeat = sp->yrepeat = 4;
                }
//          //DSPRINTF(ds,"pp->NumFootPrints = %d\n",pp->NumFootPrints);
//          MONO_PRINT(ds);
            }
        }
    }

    return (0);
    }

int
DoWallBlood(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];

    // Make blood drip down the wall
    if(sp->yrepeat < 80)
    {
        sp->yrepeat++;
        sp->z += 128;
    }

    return (0);
    }

// This is the FAST queue, it doesn't call any animator functions or states
int QueueGeneric(short SpriteNum, short pic)
    {
    SPRITEp sp = &sprite[SpriteNum];
    SPRITEp osp;
    short xrepeat,yrepeat;

    if (TEST(sector[sp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_WATER)
        {
        KillSprite(SpriteNum);
        return(-1);
        }

    if (TEST(sector[sp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        {
        KillSprite(SpriteNum);
        return(-1);
        }

    if (TestDontStickSector(sp->sectnum))
        {
        KillSprite(SpriteNum);
        return(-1);
        }

    xrepeat = sp->xrepeat;
    yrepeat = sp->yrepeat;

    // can and should kill the user portion
    if (GenericQueue[GenericQueueHead] == -1)
        {
        if (User[SpriteNum])
            {
            FreeMem(User[SpriteNum]);
            User[SpriteNum] = NULL;
            }
        change_sprite_stat(SpriteNum, STAT_GENERIC_QUEUE);
        GenericQueue[GenericQueueHead] = SpriteNum;
        }
    else
        {
        // move old sprite to new sprite's place
        osp = &sprite[GenericQueue[GenericQueueHead]];
        //setspritez(GenericQueue[GenericQueueHead],sp->x,sp->y,sp->z);
        osp->x = sp->x;
        osp->y = sp->y;
        osp->z = sp->z;
        changespritesect(GenericQueue[GenericQueueHead], sp->sectnum);
        KillSprite(SpriteNum);
        SpriteNum = GenericQueue[GenericQueueHead];
        ASSERT(sprite[SpriteNum].statnum != MAXSTATUS);
        }

    sp = &sprite[SpriteNum];
    ASSERT(sp);
    sp->picnum = pic;
    sp->xrepeat = xrepeat;
    sp->yrepeat = yrepeat;
    sp->cstat = 0;
    switch(sp->picnum)
        {
            case 900:
            case 901:
            case 902:
            case 915:
            case 916:
            case 917:
            case 930:
            case 931:
            case 932:
            case GORE_Head:
                change_sprite_stat(SpriteNum,STAT_DEFAULT); // Breakable
                SET(sp->cstat, CSTAT_SPRITE_BREAKABLE);
                SET(sp->extra, SPRX_BREAKABLE);
            break;
            default:
                RESET(sp->cstat, CSTAT_SPRITE_BREAKABLE);
                RESET(sp->extra, SPRX_BREAKABLE);
            break;
        }

    GenericQueueHead = (GenericQueueHead+1) & (MAX_GENERIC_QUEUE-1);

    return(SpriteNum);
    }

#if 0
int
DoShellShrap(short SpriteNum)
{
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    // If the shell doesn't fall in the allowable range, kill it.
    if(u->ShellNum < (ShellCount-MAXSHELLS))
        {
        KillSprite(SpriteNum);
        return(0);
        }

    // Get rid of shell if they fall in non-divable liquid areas
    if (TEST(sector[sp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_WATER)
        {
        KillSprite(SpriteNum);
        return(0);
        }

    if (TEST(sector[sp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        {
        KillSprite(SpriteNum);
        return(0);
        }

    return(0);
}
#endif

int
SpawnShell(short SpriteNum, short ShellNum)
    {
    extern int InitShell(SHORT SpriteNum, SHORT ShellNum);

    //ShellCount++;
    //SpawnShrap(SpriteNum,ShellNum);         // -2 signifies right Uzi shell
                                            // -3 is left Uzi
                                            // -4 is Shotgun shell

    InitShell(SpriteNum, ShellNum);
    return (TRUE);
    }


int
DoShrapVelocity(SHORT SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    if (TEST(u->Flags, SPR_UNDERWATER) || SpriteInUnderwaterArea(sp))
        {
        ScaleSpriteVector(SpriteNum, 20000);

        u->Counter += 8*4;      // These are MoveSkip4 now
        u->zchange += u->Counter;
        }
    else
        {
        u->Counter += 60*4;
        u->zchange += u->Counter;
        }

    u->ret = move_missile(SpriteNum, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS*2);

    MissileHitDiveArea(SpriteNum);

    if (u->ret)
        {
        switch (TEST(u->ret, HIT_MASK))
            {
        case HIT_PLAX_WALL:
            KillSprite(SpriteNum);
            return(TRUE);
        case HIT_SPRITE:
                {
                short wall_ang;
                short hitsprite = -2;
                SPRITEp hsp;
//                PlaySound(DIGI_DHCLUNK, &sp->x, &sp->y, &sp->z, v3df_dontpan);

                hitsprite = NORM_SPRITE(u->ret);
                hsp = &sprite[hitsprite];

                wall_ang = NORM_ANGLE(hsp->ang);
                WallBounce(SpriteNum, wall_ang);
                ScaleSpriteVector(SpriteNum, 32000);

                break;
                }

        case HIT_WALL:
                {
                short hitwall,nw,wall_ang;
                WALLp wph;


                hitwall = NORM_WALL(u->ret);
                wph = &wall[hitwall];


//                PlaySound(DIGI_DHCLUNK, &sp->x, &sp->y, &sp->z, v3df_dontpan);

                nw = wall[hitwall].point2;
                wall_ang = NORM_ANGLE(getangle(wall[nw].x - wph->x, wall[nw].y - wph->y)+512);

                WallBounce(SpriteNum, wall_ang);
                ScaleSpriteVector(SpriteNum, 32000);
                break;
                }

            case HIT_SECTOR:
                {
                BOOL hitwall;

                if (SlopeBounce(SpriteNum, &hitwall))
                    {
                    if (hitwall)
                        {
                        // hit a wall
                        ScaleSpriteVector(SpriteNum, 28000);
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
                                ScaleSpriteVector(SpriteNum, 18000);
                                u->ret = 0;
                                u->Counter = 0;
                                }
                            else
                                {
                                if(u->ID == GORE_Drip)
                                    ChangeState(SpriteNum, s_GoreFloorSplash);
                                else
                                    ShrapKillSprite(SpriteNum);
                                return (TRUE);
                                }
                            }
                        else
                            {
                            // hit a ceiling
                            ScaleSpriteVector(SpriteNum, 22000);
                            }
                        }
                    }
                else
                    {
                    // hit floor
                    if (sp->z > DIV2(u->hiz + u->loz))
                        {
                        sp->z = u->loz;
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
                            ScaleSpriteVector(SpriteNum, 18000);
                            switch(u->ID)
                                {
                                case UZI_SHELL:
                                    PlaySound(DIGI_SHELL, &sp->x, &sp->y, &sp->z, v3df_none);
                                break;
                                case SHOT_SHELL:
                                    PlaySound(DIGI_SHOTSHELLSPENT, &sp->x, &sp->y, &sp->z, v3df_none);
                                break;
                                }
                            }
                        else
                            {
                            if(u->ID == GORE_Drip)
                                ChangeState(SpriteNum, s_GoreFloorSplash);
                            else
                                ShrapKillSprite(SpriteNum);
                            return (TRUE);
                            }
                        }
                    else
                    // hit something above
                        {
                        u->zchange = -u->zchange;
                        ScaleSpriteVector(SpriteNum, 22000);
                        }
                    }
                break;
                }
            }
        }

    // just outright kill it if its boucing around alot
    if (u->bounce > 10)
        {
        KillSprite(SpriteNum);
        return (TRUE);
        }

    return (FALSE);
    }


int
ShrapKillSprite(short SpriteNum)
{
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];
    short rnd_num;

    rnd_num = RANDOM_RANGE(1024);

    ASSERT(u);

    switch(u->ID)
      {
      case UZI_SHELL:
            if(rnd_num > 854)
                {
                QueueGeneric(SpriteNum,UZI_SHELL + 0);
                }
            else
            if(rnd_num > 684)
                {
                QueueGeneric(SpriteNum,UZI_SHELL + 1);
                }
            else
            if(rnd_num > 514)
                {
                QueueGeneric(SpriteNum,UZI_SHELL + 2);
                }
            else
            if(rnd_num > 344)
                {
                QueueGeneric(SpriteNum,UZI_SHELL + 3);
                }
            else
            if(rnd_num > 174)
                {
                QueueGeneric(SpriteNum,UZI_SHELL + 4);
                }
            else
                {
                QueueGeneric(SpriteNum,UZI_SHELL + 5);
                }

            return(0);
            break;
      case SHOT_SHELL:
            if(rnd_num > 683)
                {
                QueueGeneric(SpriteNum,SHOT_SHELL + 1);
                }
            else
            if(rnd_num > 342)
                {
                QueueGeneric(SpriteNum,SHOT_SHELL + 3);
                }
            else
                {
                QueueGeneric(SpriteNum,SHOT_SHELL + 7);
                }
            return(0);
            break;
      case GORE_Lung:
            if(RANDOM_RANGE(1000) > 500) break;
            sp->clipdist = SPRITEp_SIZE_X(sp);
            SpawnFloorSplash(SpriteNum);
            if(RANDOM_RANGE(1000) < 500)
                PlaySound(DIGI_GIBS1,&sp->x,&sp->y,&sp->z,v3df_none);
            else
                PlaySound(DIGI_GIBS2,&sp->x,&sp->y,&sp->z,v3df_none);
            if(rnd_num > 683)
                {
                QueueGeneric(SpriteNum,900);
                }
            else
            if(rnd_num > 342)
                {
                QueueGeneric(SpriteNum,901);
                }
            else
                {
                QueueGeneric(SpriteNum,902);
                }
            return(0);
            break;
      case GORE_Liver:
            if(RANDOM_RANGE(1000) > 500) break;
            sp->clipdist = SPRITEp_SIZE_X(sp);
            SpawnFloorSplash(SpriteNum);
            if(RANDOM_RANGE(1000) < 500)
                PlaySound(DIGI_GIBS1,&sp->x,&sp->y,&sp->z,v3df_none);
            else
                PlaySound(DIGI_GIBS2,&sp->x,&sp->y,&sp->z,v3df_none);
            if(rnd_num > 683)
                {
                QueueGeneric(SpriteNum,915);
                }
            else
            if(rnd_num > 342)
                {
                QueueGeneric(SpriteNum,916);
                }
            else
                {
                QueueGeneric(SpriteNum,917);
                }
            return(0);
            break;
      case GORE_SkullCap:
            if(RANDOM_RANGE(1000) > 500) break;
            sp->clipdist = SPRITEp_SIZE_X(sp);
            SpawnFloorSplash(SpriteNum);
            if(rnd_num > 683)
                {
                QueueGeneric(SpriteNum,930);
                }
            else
            if(rnd_num > 342)
                {
                QueueGeneric(SpriteNum,931);
                }
            else
                {
                QueueGeneric(SpriteNum,932);
                }
            return(0);
            break;
      case GORE_Head:
            if(RANDOM_RANGE(1000) > 500) break;
            sp->clipdist = SPRITEp_SIZE_X(sp);
            QueueFloorBlood(SpriteNum);
            QueueGeneric(SpriteNum,GORE_Head);
            return(0);
            break;
      }

    // If it wasn't in the switch statement, kill it.
    KillSprite(SpriteNum);

    return(0);
}

BOOL CheckBreakToughness(BREAK_INFOp break_info, short ID)
{
    ////DSPRINTF(ds,"CheckBreakToughness called with %d",ID);
    //CON_Message(ds);
    //MONO_PRINT(ds);

    if(TEST(break_info->flags, BF_TOUGH))
    {
        switch(ID)
        {
            case LAVA_BOULDER:
            case MIRV_METEOR:
            case SERP_METEOR:
            case BOLT_THINMAN_R0:
            case BOLT_THINMAN_R1:
            case BOLT_THINMAN_R2:
            case BOLT_EXP:
            case TANK_SHELL_EXP:
            case GRENADE_EXP:
            case MICRO_EXP:
            case MINE_EXP:
            case NAP_EXP:
            case SKULL_R0:
            case BETTY_R0:
            case SKULL_SERP:
            case FIREBALL1:
            case GORO_FIREBALL:
            return(TRUE); // All the above stuff will break tough things
        }
        return (FALSE); // False means it won't break with current weapon
    }

    return (TRUE); // It wasn't tough, go ahead and break it
}

int
DoItemFly(SHORT SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum];
    USERp u = User[SpriteNum];

    if (TEST(u->Flags, SPR_UNDERWATER))
        {
        ScaleSpriteVector(SpriteNum, 50000);

        u->Counter += 20*2;
        u->zchange += u->Counter;
        }
    else
        {
        u->Counter += 60*2;
        u->zchange += u->Counter;
        }

    u->ret = move_missile(SpriteNum, u->xchange, u->ychange, u->zchange,
        u->ceiling_dist, u->floor_dist, CLIPMASK_MISSILE, MISSILEMOVETICS*2);

    MissileHitDiveArea(SpriteNum);

    if (u->ret)
        {
        switch (TEST(u->ret, HIT_MASK))
            {
        case HIT_SPRITE:
                {
                short wall_ang;
                short hitsprite = -2;
                SPRITEp hsp;

                hitsprite = NORM_SPRITE(u->ret);
                hsp = &sprite[hitsprite];

                if (TEST(hsp->cstat, CSTAT_SPRITE_WALL))
                    {
                    wall_ang = NORM_ANGLE(hsp->ang);
                    WallBounce(SpriteNum, wall_ang);
                    ScaleSpriteVector(SpriteNum, 32000);
                    }
                else
                    {
                    u->xchange = -u->xchange;
                    u->ychange = -u->ychange;
                    }

                break;
                }

        case HIT_WALL:
                {
                short hitwall,nw,wall_ang;
                WALLp wph;

                hitwall = NORM_WALL(u->ret);
                wph = &wall[hitwall];

                nw = wall[hitwall].point2;
                wall_ang = NORM_ANGLE(getangle(wall[nw].x - wph->x, wall[nw].y - wph->y)+512);

                WallBounce(SpriteNum, wall_ang);
                ScaleSpriteVector(SpriteNum, 32000);
                break;
                }

            case HIT_SECTOR:
                {
                // hit floor
                if (sp->z > DIV2(u->hiz + u->loz))
                    {
                    sp->z = u->loz;
                    u->Counter = 0;
                    sp->xvel = 0;
                    u->zchange = u->xchange = u->ychange = 0;
                    return(FALSE);
                    }
                else
                // hit something above
                    {
                    u->zchange = -u->zchange;
                    ScaleSpriteVector(SpriteNum, 22000);
                    }
                break;
                }
            }
        }

    return (TRUE);
    }

// This is the FAST queue, it doesn't call any animator functions or states
int QueueLoWangs(short SpriteNum)
    {
    SPRITEp sp = &sprite[SpriteNum],ps;
    USERp u;
    short NewSprite;


    if (TEST(sector[sp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_WATER)
        {
        return(-1);
        }

    if (TEST(sector[sp->sectnum].extra, SECTFX_LIQUID_MASK) == SECTFX_LIQUID_LAVA)
        {
        return(-1);
        }

    if (TestDontStickSector(sp->sectnum))
        {
        return(-1);
        }

    if (LoWangsQueue[LoWangsQueueHead] == -1)
        {
        LoWangsQueue[LoWangsQueueHead] = NewSprite =
            SpawnSprite(STAT_GENERIC_QUEUE, sp->picnum, s_DeadLoWang, sp->sectnum,
                 sp->x, sp->y, sp->z, sp->ang, 0);
        }
    else
        {
        // move old sprite to new sprite's place
        setspritez(LoWangsQueue[LoWangsQueueHead],sp->x,sp->y,sp->z);
        NewSprite = LoWangsQueue[LoWangsQueueHead];
        ASSERT(sprite[NewSprite].statnum != MAXSTATUS);
        }

    // Point passed in sprite to ps
    ps = sp;
    sp = &sprite[NewSprite];
    u = User[NewSprite];
    ASSERT(sp);
    sp->owner = -1;
    sp->cstat = 0;
    sp->xrepeat = ps->xrepeat;
    sp->yrepeat = ps->yrepeat;
    sp->shade = ps->shade;
    u->spal = sp->pal = ps->pal;
    change_sprite_stat(NewSprite,STAT_DEFAULT); // Breakable
    SET(sp->cstat, CSTAT_SPRITE_BREAKABLE);
    SET(sp->extra, SPRX_BREAKABLE);
    SET(sp->cstat, CSTAT_SPRITE_BLOCK_HITSCAN);

    LoWangsQueueHead = (LoWangsQueueHead+1) & (MAX_LOWANGS_QUEUE-1);

    return(SpriteNum);
    }


#include "saveable.h"

static saveable_code saveable_weapon_code[] = {
	SAVE_CODE(MissileHitMatch),
	SAVE_CODE(SpawnShrapX),
	SAVE_CODE(DoLavaErupt),
	SAVE_CODE(UserShrapSetup),
	SAVE_CODE(SpawnShrap),
	SAVE_CODE(DoShrapMove),
	SAVE_CODE(DoVomit),
	SAVE_CODE(DoVomit),
	SAVE_CODE(DoVomitSplash),
	SAVE_CODE(DoFastShrapJumpFall),
	SAVE_CODE(DoTracerShrap),
	SAVE_CODE(DoShrapJumpFall),
	SAVE_CODE(DoShrapDamage),
	SAVE_CODE(SpawnBlood),
	SAVE_CODE(VehicleMoveHit),
	SAVE_CODE(WeaponMoveHit),
	SAVE_CODE(DoUziSmoke),
	SAVE_CODE(DoShotgunSmoke),
	SAVE_CODE(DoMineSpark),
	SAVE_CODE(DoFireballFlames),
	SAVE_CODE(DoBreakFlames),
	SAVE_CODE(SetSuicide),
	SAVE_CODE(DoActorScale),
	SAVE_CODE(DoRipperGrow),
	SAVE_CODE(ActorChooseDeath),
	SAVE_CODE(ActorHealth),
	SAVE_CODE(SopDamage),
	SAVE_CODE(SopCheckKill),
	SAVE_CODE(ActorPain),
	SAVE_CODE(ActorPainPlasma),
	SAVE_CODE(ActorStdMissile),
	SAVE_CODE(ActorDamageSlide),
	SAVE_CODE(PlayerDamageSlide),
	SAVE_CODE(GetDamage),
	SAVE_CODE(RadiusGetDamage),
	SAVE_CODE(PlayerCheckDeath),
	SAVE_CODE(PlayerTakeDamage),
	SAVE_CODE(StarBlood),
	SAVE_CODE(DoDamage),
	SAVE_CODE(DoDamageTest),
	SAVE_CODE(DoHitscanDamage),
	SAVE_CODE(DoFlamesDamageTest),
	SAVE_CODE(DoStar),
	SAVE_CODE(DoCrossBolt),
	SAVE_CODE(DoPlasmaDone),
	SAVE_CODE(MissileSeek),
	SAVE_CODE(ComboMissileSeek),
	SAVE_CODE(VectorMissileSeek),
	SAVE_CODE(VectorWormSeek),
	SAVE_CODE(DoBlurExtend),
	SAVE_CODE(InitPlasmaFountain),
	SAVE_CODE(DoPlasmaFountain),
	SAVE_CODE(DoPlasma),
	SAVE_CODE(DoCoolgFire),
	SAVE_CODE(DoEelFire),
	SAVE_CODE(DoGrenade),
	SAVE_CODE(DoVulcanBoulder),
	SAVE_CODE(OwnerIsPlayer),
	SAVE_CODE(DoMineRangeTest),
	SAVE_CODE(DoMineStuck),
	SAVE_CODE(SetMineStuck),
	SAVE_CODE(DoMine),
	SAVE_CODE(DoPuff),
	SAVE_CODE(DoRailPuff),
	SAVE_CODE(DoBoltThinMan),
	SAVE_CODE(DoTracer),
	SAVE_CODE(DoEMP),
	SAVE_CODE(DoEMPBurst),
	SAVE_CODE(DoTankShell),
	SAVE_CODE(DoTracerStart),
	SAVE_CODE(DoLaser),
	SAVE_CODE(DoLaserStart),
	SAVE_CODE(DoRail),
	SAVE_CODE(DoRailStart),
	SAVE_CODE(DoRocket),
	SAVE_CODE(DoMicroMini),
	SAVE_CODE(SpawnExtraMicroMini),
	SAVE_CODE(DoMicro),
	SAVE_CODE(DoUziBullet),
	SAVE_CODE(DoBoltSeeker),
	SAVE_CODE(DoBoltShrapnel),
	SAVE_CODE(DoBoltFatMan),
	SAVE_CODE(DoElectro),
	SAVE_CODE(DoLavaBoulder),
	SAVE_CODE(DoSpear),
	SAVE_CODE(SpawnBasicExp),
	SAVE_CODE(SpawnFireballFlames),
	SAVE_CODE(SpawnBreakFlames),
	SAVE_CODE(SpawnBreakStaticFlames),
	SAVE_CODE(SpawnFireballExp),
	SAVE_CODE(SpawnGoroFireballExp),
	SAVE_CODE(SpawnBoltExp),
	SAVE_CODE(SpawnBunnyExp),
	SAVE_CODE(SpawnTankShellExp),
	SAVE_CODE(SpawnNuclearSecondaryExp),
	SAVE_CODE(SpawnNuclearExp),
	SAVE_CODE(SpawnTracerExp),
	SAVE_CODE(SpawnMicroExp),
	SAVE_CODE(AddSpriteToSectorObject),
	SAVE_CODE(SpawnBigGunFlames),
	SAVE_CODE(SpawnGrenadeSecondaryExp),
	SAVE_CODE(SpawnGrenadeSmallExp),
	SAVE_CODE(SpawnGrenadeExp),
	SAVE_CODE(SpawnMineExp),
	SAVE_CODE(InitMineShrap),
	SAVE_CODE(DoSectorExp),
	SAVE_CODE(SpawnSectorExp),
	SAVE_CODE(SpawnLargeExp),
	SAVE_CODE(SpawnMeteorExp),
	SAVE_CODE(SpawnLittleExp),
	SAVE_CODE(DoFireball),
	SAVE_CODE(DoFindGround),
	SAVE_CODE(DoFindGroundPoint),
	SAVE_CODE(DoNapalm),
	SAVE_CODE(DoBloodWorm),
	SAVE_CODE(DoBloodWorm),
	SAVE_CODE(DoMeteor),
	SAVE_CODE(DoSerpMeteor),
	SAVE_CODE(DoMirvMissile),
	SAVE_CODE(DoMirv),
	SAVE_CODE(MissileSetPos),
	SAVE_CODE(TestMissileSetPos),
	SAVE_CODE(DoRing),
	SAVE_CODE(InitSpellRing),
	SAVE_CODE(DoSerpRing),
	SAVE_CODE(InitLavaFlame),
	SAVE_CODE(InitLavaThrow),
	SAVE_CODE(InitVulcanBoulder),
	SAVE_CODE(InitSerpRing),
	SAVE_CODE(InitSerpRing),
	//SAVE_CODE(InitSerpRing2),
	SAVE_CODE(InitSpellNapalm),
	SAVE_CODE(InitEnemyNapalm),
	SAVE_CODE(InitSpellMirv),
	SAVE_CODE(InitEnemyMirv),
	SAVE_CODE(InitSwordAttack),
	SAVE_CODE(InitFistAttack),
	SAVE_CODE(InitSumoNapalm),
	SAVE_CODE(InitSumoSkull),
	SAVE_CODE(InitSumoStompAttack),
	SAVE_CODE(InitMiniSumoClap),
	SAVE_CODE(WeaponAutoAim),
	SAVE_CODE(WeaponAutoAimZvel),
	SAVE_CODE(AimHitscanToTarget),
	SAVE_CODE(WeaponAutoAimHitscan),
	SAVE_CODE(WeaponHitscanShootFeet),
	SAVE_CODE(InitStar),
	SAVE_CODE(InitHeartAttack),
	SAVE_CODE(InitHeartAttack),
	SAVE_CODE(InitShotgun),
	SAVE_CODE(InitLaser),
	SAVE_CODE(InitRail),
	SAVE_CODE(InitZillaRail),
	SAVE_CODE(InitRocket),
	SAVE_CODE(InitBunnyRocket),
	SAVE_CODE(InitNuke),
	SAVE_CODE(InitEnemyNuke),
	SAVE_CODE(InitMicro),
	SAVE_CODE(InitRipperSlash),
	SAVE_CODE(InitBunnySlash),
	SAVE_CODE(InitSerpSlash),
	SAVE_CODE(WallSpriteInsideSprite),
	SAVE_CODE(DoBladeDamage),
	SAVE_CODE(DoStaticFlamesDamage),
	SAVE_CODE(InitCoolgBash),
	SAVE_CODE(InitSkelSlash),
	SAVE_CODE(InitGoroChop),
	SAVE_CODE(InitHornetSting),
	SAVE_CODE(InitSerpSpell),
	SAVE_CODE(SpawnDemonFist),
	SAVE_CODE(InitSerpMonstSpell),
	SAVE_CODE(DoTeleRipper),
	SAVE_CODE(InitEnemyRocket),
	SAVE_CODE(InitEnemyRail),
	SAVE_CODE(InitZillaRocket),
	SAVE_CODE(InitEnemyStar),
	SAVE_CODE(InitEnemyCrossbow),
	SAVE_CODE(InitSkelSpell),
	SAVE_CODE(InitCoolgFire),
	SAVE_CODE(InitCoolgDrip),
	SAVE_CODE(GenerateDrips),
	SAVE_CODE(InitEelFire),
	SAVE_CODE(InitFireballTrap),
	SAVE_CODE(InitBoltTrap),
	SAVE_CODE(InitEnemyCrossbow),
	SAVE_CODE(InitSpearTrap),
	SAVE_CODE(DoSuicide),
	SAVE_CODE(DoDefaultStat),
	SAVE_CODE(InitTracerUzi),
	SAVE_CODE(InitTracerTurret),
	SAVE_CODE(InitTracerAutoTurret),
	SAVE_CODE(BulletHitSprite),
	SAVE_CODE(HitscanSpriteAdjust),
	SAVE_CODE(InitUzi),
	SAVE_CODE(InitEMP),
	SAVE_CODE(InitTankShell),
	SAVE_CODE(InitTurretMicro),
	SAVE_CODE(InitTurretRocket),
	SAVE_CODE(InitTurretFireball),
	SAVE_CODE(InitTurretRail),
	SAVE_CODE(InitTurretLaser),
	SAVE_CODE(InitSobjMachineGun),
	SAVE_CODE(InitSobjGun),
	SAVE_CODE(SpawnBoatSparks),
	SAVE_CODE(SpawnSwordSparks),
	SAVE_CODE(SpawnTurretSparks),
	SAVE_CODE(SpawnShotgunSparks),
	SAVE_CODE(InitTurretMgun),
	SAVE_CODE(InitEnemyUzi),
	SAVE_CODE(InitGrenade),
	SAVE_CODE(InitSpriteGrenade),
	SAVE_CODE(InitMine),
	SAVE_CODE(InitEnemyMine),
	SAVE_CODE(HelpMissileLateral),
	SAVE_CODE(InitFireball),
	SAVE_CODE(InitEnemyFireball),
	SAVE_CODE(WarpToUnderwater),
	SAVE_CODE(WarpToSurface),
	SAVE_CODE(SpriteWarpToUnderwater),
	SAVE_CODE(SpriteWarpToSurface),
	SAVE_CODE(SpawnSplash),
	SAVE_CODE(SpawnSplashXY),
	SAVE_CODE(SpawnUnderSplash),
	SAVE_CODE(MissileHitDiveArea),
	SAVE_CODE(SpawnBubble),
	SAVE_CODE(DoVehicleSmoke),
	SAVE_CODE(DoWaterSmoke),
	SAVE_CODE(SpawnVehicleSmoke),
	SAVE_CODE(SpawnSmokePuff),
	SAVE_CODE(DoBubble),
	SAVE_CODE(SpriteQueueDelete),
	SAVE_CODE(DoFloorBlood),
	SAVE_CODE(DoWallBlood),
	//SAVE_CODE(DoShellShrap),
	SAVE_CODE(SpawnShell),
	SAVE_CODE(DoShrapVelocity),
	SAVE_CODE(ShrapKillSprite),
	SAVE_CODE(DoItemFly),
};

static saveable_data saveable_weapon_data[] = {
	SAVE_DATA(s_NotRestored),
	SAVE_DATA(s_Suicide),
	SAVE_DATA(s_DeadLoWang),
	SAVE_DATA(s_BreakLight),
	SAVE_DATA(s_BreakBarrel),
	SAVE_DATA(s_BreakPedistal),
	SAVE_DATA(s_BreakBottle1),
	SAVE_DATA(s_BreakBottle2),
	SAVE_DATA(s_Puff),
	SAVE_DATA(s_RailPuff),
	SAVE_DATA(sg_RailPuff),
	SAVE_DATA(s_LaserPuff),
	SAVE_DATA(s_Tracer),
	SAVE_DATA(s_EMP),
	SAVE_DATA(s_EMPBurst),
	SAVE_DATA(s_EMPShrap),
	SAVE_DATA(s_TankShell),
	SAVE_DATA(s_VehicleSmoke),
	SAVE_DATA(s_WaterSmoke),
	SAVE_DATA(s_UziSmoke),
	SAVE_DATA(s_ShotgunSmoke),
	SAVE_DATA(s_UziBullet),
	SAVE_DATA(s_UziSpark),
	SAVE_DATA(s_UziPowerSpark),
	SAVE_DATA(s_Bubble),
	SAVE_DATA(s_Splash),
	SAVE_DATA(s_CrossBolt),
	SAVE_DATA(sg_CrossBolt),
	SAVE_DATA(s_Star),
	SAVE_DATA(s_StarStuck),
	SAVE_DATA(s_StarDown),
	SAVE_DATA(s_StarDownStuck),
	SAVE_DATA(s_LavaBoulder),
	SAVE_DATA(s_LavaShard),
	SAVE_DATA(s_VulcanBoulder),
	SAVE_DATA(s_Grenade),
	SAVE_DATA(s_Grenade),
	SAVE_DATA(sg_Grenade),
	SAVE_DATA(s_MineStuck),
	SAVE_DATA(s_Mine),
	SAVE_DATA(s_MineSpark),
	SAVE_DATA(s_Meteor),
	SAVE_DATA(sg_Meteor),
	SAVE_DATA(s_MeteorExp),
	SAVE_DATA(s_MirvMeteor),
	SAVE_DATA(sg_MirvMeteor),
	SAVE_DATA(s_MirvMeteorExp),
	SAVE_DATA(s_SerpMeteor),
	SAVE_DATA(sg_SerpMeteor),
	SAVE_DATA(s_SerpMeteorExp),
	SAVE_DATA(s_Spear),
	SAVE_DATA(sg_Spear),
	SAVE_DATA(s_Rocket),
	SAVE_DATA(sg_Rocket),
	SAVE_DATA(s_BunnyRocket),
	SAVE_DATA(sg_BunnyRocket),
	SAVE_DATA(s_Rail),
	SAVE_DATA(sg_Rail),
	SAVE_DATA(s_Laser),
	//SAVE_DATA(s_MicroPuff),
	SAVE_DATA(s_Micro),
	SAVE_DATA(sg_Micro),
	SAVE_DATA(s_MicroMini),
	SAVE_DATA(sg_MicroMini),
	SAVE_DATA(s_BoltThinMan),
	SAVE_DATA(sg_BoltThinMan),
	SAVE_DATA(s_BoltSeeker),
	SAVE_DATA(sg_BoltSeeker),
	SAVE_DATA(s_BoltFatMan),
	SAVE_DATA(s_BoltShrapnel),
	SAVE_DATA(s_CoolgFire),
	SAVE_DATA(s_CoolgFireDone),
	SAVE_DATA(s_CoolgDrip),
	SAVE_DATA(s_GoreFloorSplash),
	SAVE_DATA(s_GoreSplash),
	SAVE_DATA(s_Plasma),
	SAVE_DATA(s_PlasmaFountain),
	SAVE_DATA(s_PlasmaDrip),
	SAVE_DATA(s_PlasmaDone),
	SAVE_DATA(s_TeleportEffect),
	SAVE_DATA(s_TeleportEffect2),
	SAVE_DATA(s_Electro),
	SAVE_DATA(s_ElectroShrap),
	SAVE_DATA(s_GrenadeExp),
	SAVE_DATA(s_GrenadeSmallExp),
	SAVE_DATA(s_GrenadeExp),
	SAVE_DATA(s_MineExp),
	SAVE_DATA(s_BasicExp),
	SAVE_DATA(s_MicroExp),
	SAVE_DATA(s_BigGunFlame),
	SAVE_DATA(s_BoltExp),
	SAVE_DATA(s_TankShellExp),
	SAVE_DATA(s_TracerExp),
	SAVE_DATA(s_SectorExp),
	SAVE_DATA(s_FireballExp),
	SAVE_DATA(s_NapExp),
	SAVE_DATA(s_FireballFlames),
	SAVE_DATA(s_BreakFlames),
	SAVE_DATA(s_Fireball),
	SAVE_DATA(s_Fireball),
	//SAVE_DATA(sg_Fireball),
	SAVE_DATA(s_Ring),
	//SAVE_DATA(sg_Ring),
	SAVE_DATA(s_Ring),
	SAVE_DATA(s_Ring2),
	SAVE_DATA(s_Napalm),
	SAVE_DATA(s_BloodWorm),
	SAVE_DATA(s_BloodWorm),
	SAVE_DATA(s_PlasmaExp),
	SAVE_DATA(s_PlasmaExp),
	SAVE_DATA(s_Mirv),
	SAVE_DATA(s_MirvMissile),
	SAVE_DATA(s_Vomit1),
	SAVE_DATA(s_Vomit2),
	SAVE_DATA(s_VomitSplash),
	SAVE_DATA(s_GoreHead),
	SAVE_DATA(s_GoreLeg),
	SAVE_DATA(s_GoreEye),
	SAVE_DATA(s_GoreTorso),
	SAVE_DATA(s_GoreArm),
	SAVE_DATA(s_GoreLung),
	SAVE_DATA(s_GoreLiver),
	SAVE_DATA(s_GoreSkullCap),
	SAVE_DATA(s_GoreChunkS),
	SAVE_DATA(s_GoreDrip),
	SAVE_DATA(s_FastGoreDrip),
	SAVE_DATA(s_GoreFlame),
	SAVE_DATA(s_TracerShrap),
	SAVE_DATA(s_UziShellShrap),
	SAVE_DATA(s_UziShellShrapStill1),
	SAVE_DATA(s_UziShellShrapStill2),
	SAVE_DATA(s_UziShellShrapStill3),
	SAVE_DATA(s_UziShellShrapStill4),
	SAVE_DATA(s_UziShellShrapStill5),
	SAVE_DATA(s_UziShellShrapStill6),
	SAVE_DATA(s_ShotgunShellShrap),
	SAVE_DATA(s_ShotgunShellShrapStill1),
	SAVE_DATA(s_ShotgunShellShrapStill2),
	SAVE_DATA(s_ShotgunShellShrapStill3),
	SAVE_DATA(s_GoreFlameChunkA),
	SAVE_DATA(s_GoreFlameChunkB),
	SAVE_DATA(s_CoinShrap),
	SAVE_DATA(s_Marbel),
	SAVE_DATA(s_GlassShrapA),
	SAVE_DATA(s_GlassShrapB),
	SAVE_DATA(s_GlassShrapC),
	SAVE_DATA(s_WoodShrapA),
	SAVE_DATA(s_WoodShrapB),
	SAVE_DATA(s_WoodShrapC),
	SAVE_DATA(s_StoneShrapA),
	SAVE_DATA(s_StoneShrapB),
	SAVE_DATA(s_StoneShrapC),
	SAVE_DATA(s_MetalShrapA),
	SAVE_DATA(s_MetalShrapB),
	SAVE_DATA(s_MetalShrapC),
	SAVE_DATA(s_PaperShrapA),
	SAVE_DATA(s_PaperShrapB),
	SAVE_DATA(s_PaperShrapC),
	SAVE_DATA(s_FloorBlood1),
	SAVE_DATA(s_FootPrint1),
	SAVE_DATA(s_FootPrint2),
	SAVE_DATA(s_FootPrint3),
	SAVE_DATA(s_WallBlood1),
	SAVE_DATA(s_WallBlood2),
	SAVE_DATA(s_WallBlood3),
	SAVE_DATA(s_WallBlood4),
};

saveable_module saveable_weapon = {
	// code
	saveable_weapon_code,
	SIZ(saveable_weapon_code),

	// data
	saveable_weapon_data,
	SIZ(saveable_weapon_data)
};
