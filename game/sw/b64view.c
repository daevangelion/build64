/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/draw.c at befcdd0 (drawscreen, PreDraw, PreDrawStackedWater, ConnectCopySprite, FAF_DrawRooms); see game/sw/LICENSE. */
/* The view of b64/game.h for Shadow Warrior (docs/specs/sw-view.md):
 * game_view is drawscreen's camera and the choices the original makes
 * while drawing (the overlap view, surface overrides), handed
 * to the engine as game_view_t fields; game_view_sprites is the sprite
 * pass (analyzesprites) on the engine's list; game_draw_2d the panel
 * sprites and the status bar through eng_rotatesprite.
 *
 * Nothing here writes the simulation's state (sw-view.md 8): the world
 * tables are interpolated for the drawn frame (dointerpolations, as the
 * original) and restored after the last view's 2D layer, or else by the
 * next game_view or game_tick (sw_view_end); anything else that reads the
 * tables between frames (a save) calls sw_view_end first. The original's
 * draw-time writes (surface overrides, far
 * surfaces, sprite copies, the third-person distance,
 * the player's interpolated eye) are view state. */
/* The engine asks every view's camera of a frame (game_view, player by
 * player) before it draws any of them, so what a view hands over or keeps
 * for its sprite passes is kept per player. */
#define QUIET
#include "build.h"
#include "pragmas.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "quake.h"
#include "vis.h"
#include "jsector.h"
#include "player.h"
#include "interp.h"
#include "sector.h"
#include "net.h"

VOID BackView(int *nx, int *ny, int *nz, short *vsect, short *nang, short horiz);
VOID analyzesprites(int viewx, int viewy, int viewz, BOOL mirror);
VOID post_analyzesprites(void);
VOID pDisplaySprites(PLAYERp pp);
VOID DrawCompass(PLAYERp pp);
VOID DrawCrosshair(PLAYERp pp);
VOID DoPlayerDiveMeter(PLAYERp pp);
VOID PlayerDrawPanelInfo(PLAYERp pp);
void FAF_OverlapView(int tx, int ty, int tz, short tsectnum, game_view_t *out, short *sects, int max);
extern int CrosshairX, CrosshairY;

/* The sprite pass's list (b64sw.h). */
spritetype *tsprite;
int32_t spritesortcnt, tsprite_capacity;

int16_t sw_view_player;
int32_t sw_view_six, sw_view_siy, sw_view_siz;
int16_t sw_view_siang;
int sw_view_overlap_pass;
int32_t sw_view_camera_dist[SW_PLAYER_SLOTS];
int sw_2d_active;
int32_t sw_2d_layer;

/* Per player: the last valid camera (drawscreen's lv_*) and whether the
 * third-person view was on in the last frame; the eye before the
 * third-person move (for the player's sprite in a mirror). */
static int32_t lvX[SW_PLAYER_SLOTS], lvY[SW_PLAYER_SLOTS], lvZ[SW_PLAYER_SLOTS];
static int16_t lvSect[SW_PLAYER_SLOTS] = { -1, -1, -1, -1 };
static uint8_t wasOutside[SW_PLAYER_SLOTS];
static int32_t eyeX[SW_PLAYER_SLOTS], eyeY[SW_PLAYER_SLOTS], eyeZ[SW_PLAYER_SLOTS];
static int16_t eyeAng[SW_PLAYER_SLOTS];

/* The far sectors of each view's overlap view (sw-view.md 3.6), at most
 * the original's 399 (rooms.c ZMAX). */
#define VIEW_FAR 399
static short overSects[SW_PLAYER_SLOTS][VIEW_FAR];

/* The world tables hold the interpolated frame (dointerpolations). */
static int viewInterp;

/* Surface overrides of the frame (sw-view.md 4.4): the same for every view. */
#define VIEW_SURFS 128
static game_surface_t viewSurfs[VIEW_SURFS];

/* Sprite copies into the sector across an opening (3.5): the actors near
 * an overridden surface, copied before the frame (PreDrawStackedWater, the
 * same for every view), and per view the sprites its overlap view drew
 * near its openings; both are list entries of the frame's own view. */
#define VIEW_COPIES 64
static spritetype stackCopies[VIEW_COPIES], overCopies[SW_PLAYER_SLOTS][VIEW_COPIES];
static int stackCount, overCount[SW_PLAYER_SLOTS];

/* The owners of the engine's entries (a hidden entry gets its owner back). */
static int16_t viewOwner[MAXSPRITESONSCREEN];

static void
ViewRestore(void)
    {
    if (!viewInterp)
        return;
    viewInterp = 0;
    restoreinterpolations();
    short_restoreinterpolations();
    }

/* ConnectCopySprite and CopySprite without inserting a sprite. */
static void
CopyAcross(const spritetype *tsp, int16_t owner, spritetype *buf, int *count)
    {
    short newsector = -1;
    int testz;
    spritetype *c;
    SPRITEp sp = (SPRITEp)tsp;

    if (FAF_ConnectCeiling(tsp->sectnum))
        {
        newsector = tsp->sectnum;
        testz = SPRITEp_TOS(sp) - Z(10);

        if (testz < sector[tsp->sectnum].ceilingz)
            updatesectorz(tsp->x, tsp->y, testz, &newsector);

        if (newsector < 0 || newsector == tsp->sectnum)
            newsector = -1;
        }

    if (newsector < 0 && FAF_ConnectFloor(tsp->sectnum))
        {
        newsector = tsp->sectnum;
        testz = SPRITEp_BOS(sp) + Z(10);

        if (testz > sector[tsp->sectnum].floorz)
            updatesectorz(tsp->x, tsp->y, testz, &newsector);

        if (newsector == tsp->sectnum)
            newsector = -1;
        }

    if (newsector < 0 || *count >= VIEW_COPIES)
        return;

    c = &buf[(*count)++];
    *c = *tsp;
    RESET(c->cstat, CSTAT_SPRITE_BLOCK|CSTAT_SPRITE_BLOCK_HITSCAN);
    c->sectnum = newsector;
    c->statnum = STAT_FAF_COPY;
    c->owner = owner;
    }

void
sw_view_copy_across(const spritetype *tsp)
    {
    CopyAcross(tsp, tsp->owner, overCopies[sw_view_player], &overCount[sw_view_player]);
    }

/* PreDrawStackedWater: the actors in sectors with a surface override. */
static void
ViewStackCopies(void)
    {
    short si, snexti, i, nexti;

    stackCount = 0;
    TRAVERSE_SPRITE_STAT(headspritestat[STAT_CEILING_FLOOR_PIC_OVERRIDE], si, snexti)
        {
        TRAVERSE_SPRITE_SECT(headspritesect[sprite[si].sectnum], i, nexti)
            {
            if (!User[i])
                continue;

            if (sprite[i].statnum == STAT_ITEM)
                continue;

            if (sprite[i].statnum <= STAT_DEFAULT || sprite[i].statnum > STAT_PLAYER0 + MAX_SW_PLAYERS)
                continue;

            CopyAcross(&sprite[i], i, stackCopies, &stackCount);
            }
        }
    }

/* FAF_DrawRooms' overrides of the frame's own view (4.2) and PreDraw's
 * flat floors of every view (4.3). */
static int32_t
ViewSurfaces(void)
    {
    short i, nexti;
    int32_t n = 0;
    game_surface_t *s;

    TRAVERSE_SPRITE_STAT(headspritestat[STAT_CEILING_FLOOR_PIC_OVERRIDE], i, nexti)
        {
        if (SPRITE_TAG3(i) != 0 && SPRITE_TAG3(i) != 1)
            continue;
        if (n == VIEW_SURFS)
            sys_error("sw view: more than %d surface overrides", VIEW_SURFS);
        s = &viewSurfs[n++];
        s->sector = sprite[i].sectnum;
        s->ceiling = SPRITE_TAG3(i) == 0;
        s->views = GAME_SURFACE_MAIN;
        s->picnum = SPRITE_TAG2(i);
        s->stat_set = (uint16_t)SPRITE_TAG6(i);
        s->stat_clear = CEILING_STAT_PLAX;
        }

    TRAVERSE_SPRITE_STAT(headspritestat[STAT_FLOOR_SLOPE_DONT_DRAW], i, nexti)
        {
        if (n == VIEW_SURFS)
            sys_error("sw view: more than %d surface overrides", VIEW_SURFS);
        s = &viewSurfs[n++];
        s->sector = sprite[i].sectnum;
        s->ceiling = 0;
        s->views = GAME_SURFACE_ALL;
        s->picnum = -1;
        s->stat_set = 0;
        s->stat_clear = FLOOR_STAT_SLOPE;
        }

    return n;
    }

/* The player's flash as the frame's tint (sw-sim.md 4.3): the base
 * palette's colour of StartColor, alpha from the original's fade ramp;
 * the long tints (amount 1000) keep the tint of their start. */
static const uint8_t faderamp[32] =
    {
    64,60,56,52,48,44,
    40,39,38,38,37,
    36,35,34,34,33,
    32,31,30,30,29,
    28,27,26,26,25,
    24,20,16,12,8, 4
    };

static void
ViewTint(PLAYERp pp, game_view_t *out)
    {
    const uint8_t *pal;
    uint32_t bytes = 0;
    int a = pp->FadeAmt, k, alpha;

    if (a <= 0)
        return;
    pal = eng_res(ENG_RES_PALETTE, 0, &bytes);
    if (!pal || bytes < 768)
        return;
    k = a >= 1000 ? 31 : 32 - a;
    if (k < 0)
        k = 0;
    if (k > 31)
        k = 31;
    alpha = 4 * faderamp[k];
    out->tint_r = (uint8_t)(4 * (pal[3 * pp->StartColor] & 63));
    out->tint_g = (uint8_t)(4 * (pal[3 * pp->StartColor + 1] & 63));
    out->tint_b = (uint8_t)(4 * (pal[3 * pp->StartColor + 2] & 63));
    out->tint_a = (uint8_t)(alpha > 255 ? 255 : alpha);
    }

void
game_view(int32_t player, int32_t layout, game_view_t *out)
    {
    PLAYERp pp, camerapp;
    int tx, ty, tz, thoriz, vis;
    short tang, tsectnum;
    int bob_amt = 0;
    int quake_z, quake_x, quake_y;
    short quake_ang;

    ViewRestore();
    if (player < 0 || player >= numplayers)
        player = 0;
    pp = Player + player;
    sw_view_player = (int16_t)player;
    overCount[player] = 0;

    // the frame between the last two game ticks (sw-sim.md 1.4)
    smoothratio = eng_view_frac();
    dointerpolations(smoothratio);
    short_dointerpolations(smoothratio);
    viewInterp = 1;

    // TENSW: when rendering with prediction, the only thing that counts should
    // be the predicted player. b64: no network prediction in the game
    // (CommEnabled is off, PORT.md 3.14), so the camera is the player's.
    camerapp = pp;

    tx = camerapp->oposx + mulscale(camerapp->posx - camerapp->oposx, smoothratio, 16);
    ty = camerapp->oposy + mulscale(camerapp->posy - camerapp->oposy, smoothratio, 16);
    tz = camerapp->oposz + mulscale(camerapp->posz - camerapp->oposz, smoothratio, 16);
    tang = camerapp->oang + mulscale(((camerapp->pang + 1024 - camerapp->oang) & 2047) - 1024, smoothratio, 16);
    thoriz = camerapp->ohoriz + mulscale(camerapp->horiz - camerapp->ohoriz, smoothratio, 16);
    tsectnum = camerapp->cursectnum;

    COVERupdatesector(tx, ty, &tsectnum);

    if (tsectnum < 0 && lvSect[player] >= 0 && lvSect[player] < numsectors)
        {
        // if we hit an invalid sector move to the last valid position for drawing
        tsectnum = lvSect[player];
        tx = lvX[player];
        ty = lvY[player];
        tz = lvZ[player];
        }
    else if (tsectnum < 0)
        {
        // b64: no valid position drawn yet: the player's own
        tsectnum = camerapp->cursectnum;
        tx = camerapp->posx;
        ty = camerapp->posy;
        tz = camerapp->posz;
        }
    else
        {
        lvSect[player] = tsectnum;
        lvX[player] = tx;
        lvY[player] = ty;
        lvZ[player] = tz;
        }

    eyeX[player] = tx;
    eyeY[player] = ty;
    eyeZ[player] = tz - pp->posz;
    eyeAng[player] = tang;

    if (pp->sop_riding || pp->sop_control)
        {
        tx = pp->posx;
        ty = pp->posy;
        tz = pp->posz;
        tang = pp->pang;
        tsectnum = pp->cursectnum;
        updatesectorz(tx, ty, tz, &tsectnum);

        eyeX[player] = tx;
        eyeY[player] = ty;
        eyeZ[player] = tz - pp->posz;
        eyeAng[player] = tang;
        }

    QuakeViewChange(camerapp, &quake_z, &quake_x, &quake_y, &quake_ang);
    vis = visibility;
    VisViewChange(camerapp, &vis);
    tz = tz + quake_z;
    tx = tx + quake_x;
    ty = ty + quake_y;
    tang = NORM_ANGLE(tang + quake_ang);

    if (pp->sop_remote)
        {
        if (TEST_BOOL1(pp->remote_sprite))
            tang = pp->remote_sprite->ang;
        else
            tang = getangle(pp->sop_remote->xmid - tx, pp->sop_remote->ymid - ty);
        }

    if (TEST(pp->Flags, PF_VIEW_FROM_OUTSIDE))
        {
        // the distance starts where the player's toggle put it
        if (!wasOutside[player])
            sw_view_camera_dist[player] = pp->camera_dist;
        wasOutside[player] = 1;
        BackView(&tx, &ty, &tz, &tsectnum, &tang, thoriz);
        }
    else
        {
        wasOutside[player] = 0;
        bob_amt = camerapp->bob_amt;
        }

    if (!TEST(pp->Flags, PF_VIEW_FROM_CAMERA|PF_VIEW_FROM_OUTSIDE))
        {
        tz += bob_amt;
        tz += camerapp->bob_z;

        // recoil only when not in camera
        thoriz = thoriz + pp->recoil_horizoff;
        thoriz = max(thoriz, PLAYER_HORIZ_MIN);
        thoriz = min(thoriz, PLAYER_HORIZ_MAX);
        }

    out->x = tx;
    out->y = ty;
    out->z = tz;
    out->ang_q16 = (int32_t)(tang & 2047) << 16;
    out->horiz_q16 = (int32_t)thoriz << 16;
    out->sect = tsectnum;
    out->visibility = vis;
    out->clock = (int32_t)totalclock;
    out->tilt = 0;
    out->palette = 0;
    out->tint_r = out->tint_g = out->tint_b = out->tint_a = 0;
    ViewTint(pp, out);
    out->player = player;
    out->layout = layout;

    out->over_side = GAME_OVER_NONE;
    out->over_sect = -1;
    out->over_count = 0;
    out->over_sects = NULL;
    FAF_OverlapView(tx, ty, tz, tsectnum, out, overSects[player], VIEW_FAR);

    out->surf_count = ViewSurfaces();
    out->surfs = out->surf_count ? viewSurfs : NULL;
    ViewStackCopies();

    // TV cameras: no tile views; their screens show the ART still (Main
    // 2026-12-06, sw-view.md 5.4: the render to a tile costs too much)
    out->tile_count = 0;
    }

static int32_t
AppendCopies(const spritetype *buf, int count)
    {
    int i;

    for (i = 0; i < count && spritesortcnt < tsprite_capacity; i++)
        tsprite[spritesortcnt++] = buf[i];
    return spritesortcnt;
    }

int32_t
game_view_sprites(spritetype *list, int32_t count, int32_t capacity, const game_view_t *view)
    {
    int32_t i, listed;

    if (capacity > MAXSPRITESONSCREEN)
        capacity = MAXSPRITESONSCREEN;
    if (count > capacity)
        count = capacity;
    tsprite = list;
    spritesortcnt = count;
    tsprite_capacity = capacity;
    if (view->player >= 0 && view->player < numplayers)
        sw_view_player = (int16_t)view->player;
    sw_view_six = eyeX[sw_view_player];
    sw_view_siy = eyeY[sw_view_player];
    sw_view_siz = eyeZ[sw_view_player];
    sw_view_siang = eyeAng[sw_view_player];

    if (view->pass == GAME_VIEW_MAIN)
        AppendCopies(stackCopies, stackCount);

    listed = spritesortcnt;
    for (i = 0; i < listed; i++)
        viewOwner[i] = tsprite[i].owner;

    sw_view_overlap_pass = view->pass == GAME_VIEW_OVERLAP;
    analyzesprites(view->x, view->y, view->z, view->pass == GAME_VIEW_MIRROR);
    post_analyzesprites();
    sw_view_overlap_pass = 0;

    // the original's "not drawn" is an owner of -1; the engine's is cstat bit 15
    for (i = 0; i < spritesortcnt; i++)
        if (tsprite[i].owner < 0)
            {
            tsprite[i].owner = i < listed ? viewOwner[i] : 0;
            SET(tsprite[i].cstat, CSTAT_SPRITE_INVISIBLE);
            }

    if (view->pass == GAME_VIEW_MAIN)
        AppendCopies(overCopies[sw_view_player], overCount[sw_view_player]);

    tsprite = NULL;
    return spritesortcnt;
    }

/* The tables back to the simulation's state: before every game tick
 * (b64game.c game_tick) and after a view's 2D layer. */
void
sw_view_end(void)
    {
    ViewRestore();
    }

/* The PC's 2D path for the drawn view only: everything reaches
 * eng_rotatesprite on the layer the caller set. */
void
rotatesprite(int32_t sx, int32_t sy, int32_t z, int16_t a, int16_t picnum, int8_t dashade,
    uint8_t dapalnum, uint8_t dastat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2)
    {
    if (!sw_2d_active)
        return;
    eng_rotatesprite(sw_2d_layer, sx, sy, z, a, picnum, dashade, dapalnum, dastat, cx1, cy1, cx2, cy2);
    }

/* drawscreen's 2D part for the view's player: the panel's sprites (the
 * weapon, messages), the status bar from the player's state, the compass,
 * the crosshair, the dive meter and, in the local player's view, the boss
 * meter (sumo.c BossHealthMeter: it also records that a boss was seen and
 * starts its music, sound state the simulation never reads, sw-audio.md
 * 6). Not drawn: the console, the 2D map. */
void
game_draw_2d(const game_view_t *view)
    {
    int32_t wx1 = windowx1, wy1 = windowy1, wx2 = windowx2, wy2 = windowy2;
    short peek = screenpeek;
    int player = view->player >= 0 && view->player < numplayers ? view->player : 0;
    PLAYERp pp = Player + player;

    sw_2d_active = 1;
    // the full view: the N64's 3D view is the whole screen under the bar
    windowx1 = 0;
    windowy1 = 0;
    windowx2 = xdim - 1;
    windowy2 = ydim - 1;
    CrosshairX = (((windowx2 - windowx1) / 2) * 320 / xdim) << 16;
    CrosshairY = (((windowy2 - windowy1) / 2) * 200 / ydim) << 16;
    screenpeek = (short)player;

    if (User[pp->PlayerSprite])
        pDisplaySprites(pp);

    sw_panel_direct = 1;
    PlayerDrawPanelInfo(pp);
    DrawCompass(pp);
    sw_panel_flush();
    sw_panel_direct = 0;

    // the crosshair at the view window's centre, blended 50% over the view
    // (sw-view.md 11); in a split view each view's own
    sw_2d_layer = ENG_2D_VIEW | ENG_2D_BLEND50;
    DrawCrosshair(pp);
    sw_2d_layer = ENG_2D_HUD_TOP;
    DoPlayerDiveMeter(pp);
    if (player == myconnectindex)
        BossHealthMeter();

    screenpeek = peek;
    windowx1 = wx1;
    windowy1 = wy1;
    windowx2 = wx2;
    windowy2 = wy2;
    sw_2d_active = 0;
    // the frame's last view (the engine draws them in player order): the
    // tables back to the simulation's; else game_tick does it
    if (player == numplayers - 1)
        ViewRestore();
    }

/* The cook's parental lock (ENG_RES_PLOCK: u16 pairs tile, replacement,
 * big endian, ascending tile; sw-cook.md 8). */
int32_t
sw_plock(int32_t tile)
    {
    uint32_t bytes = 0;
    const uint8_t *p = eng_res(ENG_RES_PLOCK, 0, &bytes);
    int32_t lo = 0, hi = (int32_t)(bytes / 4) - 1;

    if (!p)
        return -1;
    while (lo <= hi)
        {
        int32_t mid = (lo + hi) / 2;
        int32_t t = (p[4 * mid] << 8) | p[4 * mid + 1];

        if (t == tile)
            return (p[4 * mid + 2] << 8) | p[4 * mid + 3];
        if (t < tile)
            lo = mid + 1;
        else
            hi = mid - 1;
        }
    return -1;
    }
