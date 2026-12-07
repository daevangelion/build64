/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/game.c at 55c5f95 (displayrooms, displayrest, moveclouds); see game/duke/LICENSE. */
/* The view of b64/game.h for Duke Nukem 3D (docs/specs/duke-view.md):
 * game_view is displayrooms' camera and the choices the original makes
 * while drawing (the mirror, the field of view, the sky, the clouds, the
 * base palette and the tint), handed to the engine as game_view_t fields;
 * game_view_sprites is the game's sprite pass (game2.c animatesprites) on
 * the engine's list; game_draw_2d is displayrest's 2D part (the weapon, the
 * camera overlay, the scuba mask, the status bar or mini HUD, the inventory
 * bar, the frag bars, the crosshair) through eng_rotatesprite.
 *
 * Nothing here writes the simulation's state (duke-view.md 12; the oracle
 * never draws): the frame is the latest state (duke-sim.md 1.4: fraction
 * 65,536, so the original's interpolation of moving sectors leaves every
 * value as it is and is not run); what the original writes while drawing
 * is view state kept here per player: the frame's visibility and flash
 * end, the third-person pull-back, the actors' displayed pictures, the
 * cloud offsets. View screens show their ART still and the camera's tile
 * is never drawn (Main 2026-12-06, duke-view.md 4.2); looking through a
 * camera is the frame's own camera with its overlay (4.3). The game's
 * quotes are the engine's message lines (game.c FTA, eng_msg_to). */
#include "duke3d.h"

extern int lastvisinc;

/* duke-sim.md 1.4 (Main 2026-12-06): Duke draws the latest state. */
#define VIEW_FRAC 65536

int32_t duke_tsprite_capacity;
int16_t duke_view_dispicnum[MAXSPRITES];
int duke_view_camdist[MAXPLAYERS], duke_view_camclock[MAXPLAYERS];
int32_t duke_2d_layer;
static int active2d;

/* Per player: the frame's visibility and flash end (5.2) with the
 * simulation's values last taken over, the relaxation the last drawn frame
 * owes and that frame's clock, the simulation's third-person values last
 * taken over (5.3), the last camera in a valid sector, the extra values. */
typedef struct {
    int32_t vis, flashEnd, seenVis, seenFlash, relax, relaxClock, lastClock;
    int32_t seenDist, seenCamClock;
    int32_t valid, x, y, z, sect;
    duke_view_extra_t extra;
} viewplayer_t;
static viewplayer_t vp[MAXPLAYERS];
/* The view the current sprite pass serves. */
static int16_t passPlayer;

/* The moving clouds (6.3): running offsets and the step clock, the frame
 * clock of the last step (a clock going back is a new map); the offsets
 * are the original's shorts. */
static int16_t cloudX[128], cloudY[128];
static int32_t cloudClock, cloudLast;
#if B64_SW
static game_surface_t cloudSurfs[128];
#endif

static uint32_t viewSeed = 1;

/* The closure unit's entry (dukeunit.h): nothing calls it. */
UNIT_CODE(view) uint32_t b64_unit_view(uint32_t op)
{
    return op;
}

UNIT_CODE(view) int32_t duke_view_rand(void)
{
    viewSeed = viewSeed * 1103515245u + 12345u;
    return (int32_t)((viewSeed >> 16) & 0x7fff);
}

void duke_view_dispic(int32_t sprite, int32_t value)
{
    duke_view_dispicnum[sprite] = (int16_t)value;
}

void duke_view_loaded(void)
{
    int p;

    for (p = 0; p < MAXPLAYERS; p++)
    {
        vp[p].lastClock = 0x7FFFFFFF; // ViewVisibility's new-map path
        vp[p].seenDist = cameradist;
        vp[p].seenCamClock = cameraclock;
        duke_view_camdist[p] = cameradist;
        duke_view_camclock[p] = cameraclock;
    }
}

UNIT_CODE(view) void duke_view_flash(void)
{
    vp[passPlayer].vis = -127;
    vp[passPlayer].flashEnd = totalclock + 32;
}

void duke_view_extra(int32_t player, duke_view_extra_t *out)
{
    *out = vp[player >= 0 && player < MAXPLAYERS ? player : 0].extra;
}

void duke_view_clouds(int32_t *x, int32_t *y)
{
    *x = numclouds ? cloudX[0] : 0;
    *y = numclouds ? cloudY[0] : 0;
}

static UNIT_CODE(view) int ViewPlayer(int32_t player)
{
    return player >= 0 && player < ud.multimode && player < MAXPLAYERS ? player : 0;
}

/* The frame's visibility (5.2). After a drawn frame the original moves the
 * player's value back towards the level's constant; the simulation sets
 * it (a shot: 0 and the flash end; lightning) between frames. Here: the
 * last frame's relaxation at its clock, then what the simulation wrote
 * since (a changed value or flash end). */
static UNIT_CODE(view) void ViewVisibility(int player)
{
    struct player_struct *p = &ps[player];
    viewplayer_t *v = &vp[player];

    if (totalclock < v->lastClock)
    {
        // a new map, a restart or a load: the simulation's values
        v->relax = 0;
        v->vis = p->visibility;
        v->flashEnd = lastvisinc;
        v->seenVis = p->visibility;
        v->seenFlash = lastvisinc;
    }
    v->lastClock = totalclock;
    if (v->relax)
    {
        v->relax = 0;
        if (v->relaxClock < v->flashEnd)
        {
            if (klabs(v->vis - ud.const_visibility) > 8)
                v->vis += (ud.const_visibility - v->vis) >> 2;
        }
        else
            v->vis = ud.const_visibility;
    }
    if (p->visibility != v->seenVis || lastvisinc != v->seenFlash)
    {
        v->vis = p->visibility;
        v->flashEnd = lastvisinc;
        v->seenVis = p->visibility;
        v->seenFlash = lastvisinc;
    }
    v->relax = 1;
    v->relaxClock = totalclock;
}

/* moveclouds (6.3) on the view's offsets: at most once per 7 clock units,
 * by the viewer's angle. */
static UNIT_CODE(view) void ViewClouds(int player)
{
    short i;

    if (totalclock < cloudLast)
    {
        cloudClock = 0;
        for (i = 0; i < 128; i++)
            cloudX[i] = cloudY[i] = 0;
    }
    cloudLast = totalclock;
    if (totalclock > cloudClock || totalclock < (cloudClock - 7))
    {
        cloudClock = totalclock + 6;
        for (i = 0; i < numclouds; i++)
        {
            cloudX[i] += (sintable[(ps[player].ang + 512) & 2047] >> 9);
            cloudY[i] += (sintable[ps[player].ang & 2047] >> 9);
        }
    }
}

/* The screen tint (9.3): the simulation's fade, else the spit. */
static UNIT_CODE(view) void ViewTint(struct player_struct *p, game_view_t *out)
{
    int r, g, b, f;

    if (p->pals_time >= 0 && p->loogcnt == 0)
        r = p->pals[0], g = p->pals[1], b = p->pals[2], f = p->pals_time;
    else if (p->loogcnt > 0)
        r = 0, g = 64, b = 0, f = p->loogcnt >> 1;
    else
        return;
    if (f <= 0)
        return;
    if (f > 63)
        f = 63;
    out->tint_r = (uint8_t)(4 * min(63, r));
    out->tint_g = (uint8_t)(4 * min(63, g));
    out->tint_b = (uint8_t)(4 * min(63, b));
    out->tint_a = (uint8_t)(4 * f);
}

/* The mirror the frame draws (3.2): the nearest by its wall's first point,
 * the first on a tie; none when that one is broken. */
static UNIT_CODE(view) int32_t ViewMirror(int32_t x, int32_t y)
{
    int32_t k, d, dst = 0x7fffffff, best = 0;

    if (mirrorcnt <= 0)
        return -1;
    for (k = 0; k < mirrorcnt; k++)
    {
        d = klabs(wall[mirrorwall[k]].x - x) + klabs(wall[mirrorwall[k]].y - y);
        if (d < dst)
            dst = d, best = k;
    }
    return wall[mirrorwall[best]].overpicnum == MIRROR ? best : -1;
}

/* displayrooms' camera (5.1), for the frame's player. */
void game_view(int32_t player, int32_t layout, game_view_t *out)
{
    struct player_struct *p;
    viewplayer_t *v;
    int cposx, cposy, cposz, smoothratio = VIEW_FRAC, k;
    int32_t cz, fz;
    short sect, cang, choriz;

    player = ViewPlayer(player);
    p = &ps[player];
    v = &vp[player];
    ViewVisibility(player);
    ViewClouds(player);

    if (ud.pause_on || p->on_crane > -1)
        smoothratio = 65536;
    sect = p->cursectnum;
    cposx = p->oposx + mulscale16((int)(p->posx - p->oposx), smoothratio);
    cposy = p->oposy + mulscale16((int)(p->posy - p->oposy), smoothratio);
    cposz = p->oposz + mulscale16((int)(p->posz - p->oposz), smoothratio);
    cang = p->oang + mulscale16((int)(((p->ang + 1024 - p->oang) & 2047) - 1024), smoothratio);
    choriz = p->ohoriz + p->ohorizoff +
        mulscale16((int)(p->horiz + p->horizoff - p->ohoriz - p->ohorizoff), smoothratio);
    cang += p->look_ang;

    if (p->newowner >= 0)
    {
        cang = p->ang + p->look_ang;
        choriz = p->horiz + p->horizoff;
        cposx = p->posx;
        cposy = p->posy;
        cposz = p->posz;
        sect = sprite[p->newowner].sectnum;
        smoothratio = 65536L;
    }
    else if (p->over_shoulder_on == 0)
        cposz += p->opyoff + mulscale16((int)(p->pyoff - p->opyoff), smoothratio);
    else
    {
        // the simulation's resets of the pull-back (5.3) are taken over
        if (cameradist != v->seenDist || cameraclock != v->seenCamClock)
        {
            duke_view_camdist[player] = cameradist;
            duke_view_camclock[player] = cameraclock;
            v->seenDist = cameradist;
            v->seenCamClock = cameraclock;
        }
        view(p, &cposx, &cposy, &cposz, &sect, cang, choriz);
    }

    cz = hittype[p->i].ceilingz;
    fz = hittype[p->i].floorz;

    if (earthquaketime > 0 && p->on_ground == 1)
    {
        cposz += 256 - (((earthquaketime) & 1) << 9);
        cang += (2 - ((earthquaketime) & 2)) << 2;
    }

    if (sprite[p->i].pal == 1)
        cposz -= (18 << 8);

    if (p->newowner >= 0)
        choriz = 100 + sprite[p->newowner].shade;
    else if (p->spritebridge == 0)
    {
        if (cposz < (p->truecz + (4 << 8)))
            cposz = cz + (4 << 8);
        else if (cposz > (p->truefz - (4 << 8)))
            cposz = fz - (4 << 8);
    }

    if (sect >= 0 && sect < numsectors)
    {
        getzsofslope(sect, cposx, cposy, &cz, &fz);
        if (cposz < cz + (4 << 8))
            cposz = cz + (4 << 8);
        if (cposz > fz - (4 << 8))
            cposz = fz - (4 << 8);
        v->valid = 1;
        v->x = cposx, v->y = cposy, v->z = cposz, v->sect = sect;
    }
    else if (v->valid)
    {
        // the original draws nothing outside a sector: the last camera
        cposx = v->x, cposy = v->y, cposz = v->z, sect = (short)v->sect;
    }
    else
        sect = sprite[p->i].sectnum;

    if (choriz > 299)
        choriz = 299;
    else if (choriz < -99)
        choriz = -99;

    out->x = cposx;
    out->y = cposy;
    out->z = cposz;
    out->ang_q16 = (int32_t)(cang & 2047) << 16;
    out->horiz_q16 = (int32_t)choriz << 16;
    out->sect = sect;
    out->visibility = v->vis;
    out->clock = totalclock;
    out->tilt = ud.screen_tilting ? p->rotscrnang : 0;
    out->palette = p->palette;
    out->tint_r = out->tint_g = out->tint_b = out->tint_a = 0;
    ViewTint(p, out);
    out->player = player;
    out->layout = layout;

    // the extra values (3.2, 5.4, 6.1)
    v->extra.mirror = ViewMirror(cposx, cposy);
    v->extra.fov_q16 = divscale22(1, sprite[p->i].yrepeat + 28);
    v->extra.sky_bits = pskybits;
    v->extra.sky_scale = parallaxyscale;
    for (k = 0; k < 8; k++)
        v->extra.sky_off[k] = pskyoff[k];

#if B64_SW
    // no floor-over-floor view (2.3); view screens show their ART still
    // (4.2): no tile views
    out->over_side = GAME_OVER_NONE;
    out->over_sect = -1;
    out->over_count = 0;
    out->over_sects = NULL;
    out->surf_count = 0;
    out->surfs = NULL;
    out->tile_count = 0;
    // the engine's fields of duke-view.md 13: mirror k + 1 or -1 none, the
    // field of view, the live sky, the cloud sectors' ceiling panning
    out->mirror = v->extra.mirror >= 0 ? v->extra.mirror + 1 : -1;
    out->fov_q16 = v->extra.fov_q16;
    out->sky_bits = v->extra.sky_bits;
    out->sky_scale = v->extra.sky_scale;
    for (k = 0; k < 8; k++)
        out->sky_off[k] = v->extra.sky_off[k];
    for (k = 0; k < numclouds; k++)
    {
        game_surface_t *s = &cloudSurfs[k];

        s->sector = clouds[k];
        s->ceiling = 1;
        s->views = GAME_SURFACE_ALL | GAME_SURFACE_PAN;
        s->picnum = -1;
        s->stat_set = s->stat_clear = 0;
        s->xpan = (int16_t)(uint8_t)(cloudX[k] >> 6);
        s->ypan = (int16_t)(uint8_t)(cloudY[k] >> 6);
    }
    out->surf_count = numclouds;
    out->surfs = numclouds ? cloudSurfs : NULL;
#endif
}

/* The game's sprite pass on the engine's list: the reflected view and a
 * tile view as the original's mirror flag (3.3), every other view as the
 * frame's own. The original's "not drawn" is cstat bit 15 here
 * (game2.c). */
int32_t game_view_sprites(spritetype *list, int32_t count, int32_t capacity, const game_view_t *view)
{
    short peek = screenpeek;
    int32_t n;

    if (capacity > MAXSPRITESONSCREEN)
        capacity = MAXSPRITESONSCREEN;
    if (count > capacity)
        count = capacity;
    tsprite = list;
    spritesortcnt = count;
    duke_tsprite_capacity = capacity;
    passPlayer = (int16_t)ViewPlayer(view->player);
    screenpeek = passPlayer;
    display_mirror = view->pass == GAME_VIEW_MIRROR || view->pass == GAME_VIEW_TILE;
    animatesprites(view->x, view->y, (short)((view->ang_q16 >> 16) & 2047), VIEW_FRAC);
    display_mirror = 0;
    n = spritesortcnt;
    screenpeek = peek;
    tsprite = NULL;
    spritesortcnt = 0;
    duke_tsprite_capacity = 0;
    return n;
}

/* The PC's 2D path for the drawn view only: everything reaches
 * eng_rotatesprite on the layer the caller set. */
UNIT_CODE(view) void rotatesprite(int32_t sx, int32_t sy, int32_t z, int16_t a, int16_t picnum, int8_t dashade,
    uint8_t dapalnum, uint8_t dastat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2)
{
    if (!active2d)
        return;
    eng_rotatesprite(duke_2d_layer, sx, sy, z, a, picnum, dashade, dapalnum, dastat, cx1, cy1, cx2, cy2);
}

/* displayrest's 2D part for the view's player (11): the camera overlay or
 * the weapon and the scuba mask (the view layer, 11.7), the status bar or
 * mini HUD with the inventory and frag bars (the HUD layers), the
 * crosshair while the front end's CROSSHAIR row is on (blended 50%, 11.5).
 * Not drawn: the 2D map, the help screens, the menus and "GAME PAUSED"
 * (the engine's front end), the level statistics (no option), the quotes
 * (the engine's message lines). The screen tint is game_view's. */
void game_draw_2d(const game_view_t *v)
{
    int32_t wx1 = windowx1, wy1 = windowy1, wx2 = windowx2, wy2 = windowy2;
    short peek = screenpeek, player = (short)ViewPlayer(v->player);
    struct player_struct *p = &ps[player];

    // the 3D view is the whole screen under the bar (11.7)
    windowx1 = 0;
    windowy1 = 0;
    windowx2 = xdim - 1;
    windowy2 = ydim - 1;
    screenpeek = player;
    active2d = 1;

    duke_2d_layer = ENG_2D_VIEW;
    if (ud.camerasprite == -1)
    {
        if (p->newowner >= 0)
            cameratext(p->newowner);
        else
        {
            displayweapon(player);
            if (p->over_shoulder_on == 0)
                displaymasks(player);
        }
    }

    duke_2d_layer = ENG_2D_HUD_BOTTOM;
    coolgaugetext(player);

    if (eng_crosshair() && p->newowner == -1 && ud.camerasprite == -1)
    {
        duke_2d_layer = ENG_2D_VIEW | ENG_2D_BLEND50;
        rotatesprite((160 - (p->look_ang >> 1)) << 16, 100L << 16, 65536L, 0, CROSSHAIR, 0, 0, 2 + 1, windowx1,
            windowy1, windowx2, windowy2);
    }

    active2d = 0;
    screenpeek = peek;
    windowx1 = wx1;
    windowy1 = wy1;
    windowx2 = wx2;
    windowy2 = wy2;
}
