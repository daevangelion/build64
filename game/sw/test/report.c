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
#include "player.h"
#include "swmem.h"
#include "light.h"

/* The game state row over a run (sw-host's summary line `sw-heap:`), in
 * the oracle's terms (docs/specs/sw-sim.md 6.1): sprite records (USER) and
 * blocks at tick 0 and their peak, payload bytes at tick 0, peak and end;
 * then the region's own: bytes in live blocks with headers (used), the
 * high water (top), both peaks over map start and play. */
static sw_mem_stats_t heapStart;
static int usersStart, usersPeak, spritesPeak;

/* The oracle's sprite records: a light's record stands for its USER
 * (light.h). */
static int HasRecord(int i)
{
    return User[i] || LightRec((short)i);
}

static int LiveUsers(void)
{
    int i, n = 0;

    for (i = 0; i < MAXSPRITES; i++)
        if (HasRecord(i))
            n++;
    return n;
}

void sw_heap_start(void)
{
    sw_mem_stats(&heapStart);
    usersStart = usersPeak = LiveUsers();
    spritesPeak = Numsprites;
    sw_mem_reset_peaks();
}

void sw_heap_tick(void)
{
    int n = LiveUsers();

    if (n > usersPeak)
        usersPeak = n;
    if (Numsprites > spritesPeak)
        spritesPeak = Numsprites;
}

/* sw-host --fight: the fight-heavy measurement (Main, after sw-save.md
 * 6.3): god mode, and every 300 ticks player 0 is put on the next live
 * enemy (index order, wrapping), as a scripted player that keeps meeting
 * enemies. Called before each tick t (1, 2, ...). */
void sw_fight_step(long t)
{
    static int cursor = -1;
    PLAYERp pp = Player;
    int k, i;

    if (t == 1)
        GodMode = 1;
    if ((t - 1) % 300 || pp->PlayerSprite < 0)
        return;
    for (k = 1; k <= MAXSPRITES; k++)
    {
        i = (cursor + k) % MAXSPRITES;
        if ((sprite[i].statnum == STAT_ENEMY || sprite[i].statnum == STAT_ENEMY_SKIP4) && User[i] &&
            !User[i]->PlayerP && User[i]->Health > 0)
        {
            int16_t sect = sprite[i].sectnum;

            // only where the player's eye is inside a sector (overlapping levels)
            updatesectorz(sprite[i].x, sprite[i].y, sprite[i].z - PLAYER_HEIGHT, &sect);
            if (sect < 0)
                continue;
            // not into an underwater area: play reaches one only by diving through
            // its surface (DoPlayerBeginDive); put there, the player runs and dives
            // without the warp, reading a floor or ceiling the dive never meets
            // (every map that stopped did so, SW $bullet $shrine $hidtemp, WT $bullet
            // $shrine $shore: DoPlayerRun -> DoPlayerBeginDiveNoWarp)
            if (SectorIsUnderwaterArea(sect))
                continue;
            cursor = i;
            pp->posx = pp->oposx = sprite[i].x;
            pp->posy = pp->oposy = sprite[i].y;
            pp->posz = pp->oposz = sprite[i].z - PLAYER_HEIGHT;
            pp->cursectnum = sect;
            setspritez(pp->PlayerSprite, pp->posx, pp->posy, pp->posz + PLAYER_HEIGHT);
            return;
        }
    }
}

/* sw-host --die-at: player 0 dies as from a crushing push (player.c
 * DoPlayerSlide: all its health taken, PlayerCheckDeath). */
void sw_kill_player(void)
{
    int PlayerCheckDeath(PLAYERp pp, short Weapon);
    PLAYERp pp = Player;

    if (pp->PlayerSprite < 0 || TEST(pp->Flags, PF_DEAD))
        return;
    GodMode = 0;
    PlayerUpdateHealth(pp, -User[pp->PlayerSprite]->Health);
    PlayerCheckDeath(pp, -1);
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
    sw_mem_stats_t m;

    printf("sw-census:");
    for (i = 0; i < MAXSPRITES; i++)
        if (sprite[i].statnum < MAXSTATUS && HasRecord(i) && (!User[i] || !User[i]->PlayerP))
        {
            short id = User[i] ? User[i]->ID : 0;

            for (k = 0; k < n && ids[k] != id; k++)
                ;
            if (k == n)
                ids[n++] = id, counts[k] = 0;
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
    sw_mem_stats(&m);
    printf(" so:%d heap:%u peak:%u\n", sobjs, (unsigned)m.live, (unsigned)m.live_peak);
}

void sw_report(void)
{
    int i, users = 0, sectusers = 0;
    unsigned user_extra = 0;
    sw_mem_stats_t m;

    for (i = 0; i < MAXSPRITES; i++)
        if (User[i])
        {
            users++;
            if (User[i]->rotator)
                user_extra += sizeof(*User[i]->rotator) + 8u * User[i]->rotator->num_walls;
            if (User[i]->WallShade)
                user_extra += (unsigned)User[i]->WallCount * sizeof(*User[i]->WallShade);
        }
        else if (LightRec((short)i))
        {
            users++;
            user_extra += (unsigned)LightRec((short)i)->WallCount;
        }
    for (i = 0; i < numsectors; i++)
        if (SectUser[i])
            sectusers++;
    printf("sw-report: sizeof USER %u SECT_USER %u PLAYER %u SECTOR_OBJECT %u PANEL_SPRITE %u TRACK_POINT %u STATE %u\n",
        (unsigned)sizeof(USER), (unsigned)sizeof(SECT_USER), (unsigned)sizeof(PLAYER), (unsigned)sizeof(SECTOR_OBJECT),
        (unsigned)sizeof(PANEL_SPRITE), (unsigned)sizeof(TRACK_POINT), (unsigned)sizeof(STATE));
    printf("sw-report: tables Player %u SectorObject %u Track %u Anim %u User %u SectUser %u\n",
        (unsigned)(SW_PLAYER_SLOTS * sizeof(PLAYER)), (unsigned)(MAX_SECTOR_OBJECTS * sizeof(SECTOR_OBJECT)),
        (unsigned)sizeof(Track), (unsigned)(MAXANIM * sizeof(ANIM)),
        (unsigned)(MAXSPRITES * sizeof(USERp)), (unsigned)(MAXSECTORS * sizeof(SECT_USERp)));
    sw_mem_stats(&m);
    printf("sw-report: live USER %d (%u B + %u B rotators/shades), SECT_USER %d (%u B); heap live %u peak %u calls %u\n",
        users, (unsigned)(users * sizeof(USER)), user_extra, sectusers, (unsigned)(sectusers * sizeof(SECT_USER)),
        (unsigned)m.live, (unsigned)m.live_peak, (unsigned)m.calls);
    printf("sw-heap: users t0 %d peak %d; sprites peak %d; blocks t0 %u peak %u; bytes t0 %u peak %u end %u;"
        " used peak %u (start %u), top peak %u (start %u) of %u; statics %u\n",
        usersStart, usersPeak, spritesPeak, (unsigned)heapStart.blocks, (unsigned)m.blocks_peak, (unsigned)heapStart.live,
        (unsigned)m.live_peak, (unsigned)m.live, (unsigned)m.used_peak, (unsigned)heapStart.used_peak,
        (unsigned)m.top_peak, (unsigned)heapStart.top_peak, SW_MEM_DYNAMIC, (unsigned)m.statics);
}
