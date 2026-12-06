/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* The view's host checks (make sw-view, docs/specs/sw-view.md):
 *
 * --view (with a replay): after every tick each player's view is drawn as
 * the engine would: game_view, game_view_sprites for the frame's own view,
 * the overlap view and a mirror (every live sprite listed),
 * game_draw_2d. The world tables, the tile tables, the game state row and
 * game_state_hash must be unchanged by it, the replay must still match the
 * oracle at every tick, the 2D layer must reach eng_rotatesprite only from
 * game_draw_2d and draw the status bar. --view-poison N writes state from
 * inside the drawn view, as the original does while drawing (1: a surface
 * override's parallax bit, sw-view.md 4.2; 2: a TV camera's turn in its
 * sprite, 5.4; 3: the player's interpolated eye in the player record):
 * must be caught.
 *
 * --pic DIR: the picture fixtures of one set (sw-view.md 9) at tick 0: per
 * pose the camera (the player's own at `start`, else the pose given to the
 * player), the overlap view (side, start sector, camera, far height, the
 * far sectors in order) and the surface overrides equal the .view records;
 * the mirror table equals the records; no tile views and every TV screen
 * at its ART size (a deliberate difference from the oracle, which draws
 * the TV camera into its screen in the tvcam pose: Main 2026-12-06, the
 * screens show the ART still); voxel tiles in the list are marked (7.1);
 * the player's sprite is hidden in the frame's own view and shown in a
 * mirror (5.2); the state is unchanged.
 * Negative controls: --pic-shift N (the camera moved N units),
 * --pic-voxels-off. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "jsector.h"
#include "player.h"

int sw_view_each_tick, sw_view_poison, sw_pic_shift, sw_pic_voxels_off;
uint64_t sw_host_state_bytes(void);
extern int32_t sw_host_view_frac;

/* eng_rotatesprite: the calls of the 2D layer, which may come only from
 * game_draw_2d. */
typedef struct { int32_t layer, sx, sy, picnum, stat; } call2d_t;
static call2d_t calls[1024];
static int ncalls, in2d, outside2d;

void eng_rotatesprite(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle,
                      int32_t picnum, int32_t shade, int32_t pal, int32_t stat,
                      int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2)
{
    (void)zoom; (void)angle; (void)shade; (void)pal; (void)cx1; (void)cy1; (void)cx2; (void)cy2;
    if (!in2d)
    {
        outside2d++;
        return;
    }
    if (ncalls < (int)(sizeof(calls) / sizeof(calls[0])))
    {
        calls[ncalls].layer = layer;
        calls[ncalls].sx = sx;
        calls[ncalls].sy = sy;
        calls[ncalls].picnum = picnum;
        calls[ncalls].stat = stat;
    }
    ncalls++;
}

/* The engine's collection, every live sprite: copies, owner = index. */
#define LIST_MAX 1024
static spritetype list[LIST_MAX];

static int32_t collect(void)
{
    int32_t i, n = 0;

    for (i = 0; i < build_spritepool && n < LIST_MAX / 2; i++)
    {
        if (sprite[i].statnum >= MAXSTATUS || (sprite[i].cstat & CSTAT_SPRITE_INVISIBLE) ||
            !sprite[i].xrepeat || !sprite[i].yrepeat)
            continue;
        list[n] = sprite[i];
        list[n].owner = (int16_t)i;
        n++;
    }
    return n;
}

static int find_entry(int32_t n, int16_t owner)
{
    int32_t i;

    for (i = 0; i < n; i++)
        if (list[i].owner == owner)
            return i;
    return -1;
}

/* One pass of the sprite hook; returns the count. */
static int32_t pass(const game_view_t *v, int32_t which)
{
    game_view_t w = *v;

    w.pass = which;
    return game_view_sprites(list, collect(), LIST_MAX, &w);
}

static void draw_passes(const game_view_t *v)
{
    pass(v, GAME_VIEW_MAIN);
    if (v->over_side != GAME_OVER_NONE)
        pass(v, GAME_VIEW_OVERLAP);
    pass(v, GAME_VIEW_MIRROR);
}

static void draw_2d(const game_view_t *v)
{
    in2d = 1;
    ncalls = 0;
    game_draw_2d(v);
    in2d = 0;
}

static int drew_status_bar(void)
{
    int i;

    for (i = 0; i < ncalls && i < (int)(sizeof(calls) / sizeof(calls[0])); i++)
        if (calls[i].picnum == STATUS_BAR && calls[i].layer == ENG_2D_HUD_BOTTOM)
            return 1;
    return 0;
}

/* A view that writes state (the negative controls of --view). */
static void poison(int kind, int player, const game_view_t *v)
{
    PLAYERp pp = Player + player;

    if (kind == 1)
    {
        if (v->surf_count)
        {
            if (v->surfs[0].ceiling)
                sector[v->surfs[0].sector].ceilingstat &= ~CEILING_STAT_PLAX;
            else
                sector[v->surfs[0].sector].floorstat &= ~FLOOR_STAT_PLAX;
        }
        else
            sector[v->sect].ceilingstat ^= CEILING_STAT_PLAX;
    }
    else if (kind == 2)
    {
        int k, cam = pp->PlayerSprite;

        for (k = 0; k < mirrorcnt; k++)
            if (mirror[k].ismagic && mirror[k].camera >= 0)
                cam = mirror[k].camera;
        sprite[cam].xvel = (int16_t)NORM_ANGLE(sprite[cam].xvel + 4);
    }
    else if (kind == 3)
        pp->six = v->x + 1;
}

static long viewFrames;

int sw_view_frame(int players, long tick)
{
    int p, layout = players == 1 ? GAME_LAYOUT_FULL : players == 2 ? GAME_LAYOUT_HALF : GAME_LAYOUT_QUARTER;
    uint64_t before = sw_host_state_bytes(), hash = game_state_hash();
    game_view_t v[GAME_PLAYERS_MAX];
    // the engine without a 2D layer (a scene's play.game_2d off): the next
    // game_tick must put the interpolated tables back itself
    int no2d = tick % 3 == 2;

    // the fractions a 40 Hz game shows at 30 frames a second (sw-sim.md 1.4)
    sw_host_view_frac = (int32_t)(tick % 3) * 21845;
    // as engine/test/trace.c: every view's camera first, then each view drawn
    for (p = 0; p < players; p++)
    {
        memset(&v[p], 0, sizeof(v[p]));
        game_view(p, layout, &v[p]);
    }
    for (p = 0; p < players; p++)
    {
        draw_passes(&v[p]);
        if (sw_view_poison && tick == 1)
            poison(sw_view_poison, p, &v[p]);
        if (no2d)
            continue;
        draw_2d(&v[p]);
        viewFrames++;
        if (outside2d)
        {
            printf("sw-view: tick %ld: eng_rotatesprite called outside game_draw_2d\n", tick);
            return 1;
        }
        if (p == 0 && !drew_status_bar())
        {
            printf("sw-view: tick %ld player %d: game_draw_2d drew no status bar (%d calls)\n", tick, p, ncalls);
            return 1;
        }
    }
    if (!no2d && (sw_host_state_bytes() != before || game_state_hash() != hash))
    {
        printf("sw-view: tick %ld: the drawn views changed the state\n", tick);
        return 1;
    }
    if (tick > 0 && tick % 600 == 0)
        printf("sw-view: %ld views drawn with their 2D layer, the state unchanged by each frame\n", viewFrames);
    return 0;
}

/* ---- --pic ---- */

typedef struct {
    int wall, behind, magic, camera, camsprite, campic, seen, camseen;
    int cx, cy, cz, csect, ctag5, tv;
} pic_mirror_t;

typedef struct {
    int sector, ceiling, pic, orbits;
} pic_override_t;

typedef struct {
    int skip16, moveskip4, moveskip2;
    int over, side, match, ox, oy, oz, osect, moved, newz;
    int movedSect[64];
    int mirrors;
    pic_mirror_t mirror[8];
    int overrides;
    pic_override_t override[64];
} pic_view_t;

static int read_view(const char *path, pic_view_t *r)
{
    FILE *f = fopen(path, "r");
    char line[512], side[16];
    int n;

    if (!f)
        return 0;
    memset(r, 0, sizeof(*r));
    while (fgets(line, sizeof(line), f))
    {
        pic_mirror_t m;
        int k, a, b, c, d;

        if (sscanf(line, "mirrormoveskip16_before %d", &r->skip16) == 1 || sscanf(line, "moveskip4 %d", &r->moveskip4) == 1 ||
            sscanf(line, "moveskip2 %d", &r->moveskip2) == 1 || sscanf(line, "mirrors %d", &r->mirrors) == 1)
            continue;
        if (sscanf(line, "overlap side %15s match %d found %d camera %d %d %d sect %d moved %d", side, &r->match, &a,
                &r->ox, &r->oy, &r->oz, &r->osect, &r->moved) == 8)
        {
            r->over = 1;
            r->side = !strcmp(side, "ceiling") ? GAME_OVER_CEILING : GAME_OVER_FLOOR;
            n = 0;
            continue;
        }
        if (sscanf(line, "moved %d %15s %d -> %d", &a, side, &b, &c) == 4)
        {
            if (n < 64)
                r->movedSect[n++] = a;
            r->newz = c;
            continue;
        }
        memset(&m, 0, sizeof(m));
        m.campic = -1;
        if (sscanf(line, "mirror %d wall %d sector_behind %d magic %d camera %d camsprite %d campic %d seen %d camseen %d",
                &k, &m.wall, &m.behind, &m.magic, &m.camera, &m.camsprite, &m.campic, &m.seen, &m.camseen) == 9)
        {
            const char *t = strstr(line, "cam_xyz");

            if (t)
                sscanf(t, "cam_xyz %d %d %d cam_sect %d cam_ang %d cam_tag5 %d tv %d", &m.cx, &m.cy, &m.cz, &m.csect, &d,
                    &m.ctag5, &m.tv);
            if (k >= 0 && k < 8)
                r->mirror[k] = m;
            continue;
        }
        if (sscanf(line, "override sprite %d sector %d %15s pic %d orbits %d", &a, &b, side, &c, &d) == 5 && r->overrides < 64)
        {
            r->override[r->overrides].sector = b;
            r->override[r->overrides].ceiling = !strcmp(side, "ceiling");
            r->override[r->overrides].pic = c;
            r->override[r->overrides].orbits = d;
            r->overrides++;
        }
    }
    fclose(f);
    return 1;
}

#define CHECK(cond, ...) do { if (!(cond)) { printf("  FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); bad++; } } while (0)

/* The voxel tiles of the frame's own list are marked (7.1); returns the
 * count of marked entries whose source tile is `tile` (-1: any). */
static int voxel_entries(int32_t n, const char *name, int *badp, int tile)
{
    int32_t i;
    int marked = 0, bad = 0;

    for (i = 0; i < n; i++)
    {
        int16_t o = list[i].owner;
        int32_t model;

        if (o < 0 || o >= build_spritepool || (list[i].cstat & CSTAT_SPRITE_INVISIBLE) || list[i].statnum == STAT_FAF_COPY)
            continue;
        if (User[o] && User[o]->RotNum > 0)
            continue;
        model = eng_tile_model(sprite[o].picnum);
        if (model < 0)
            continue;
        CHECK(list[i].picnum == model && (list[i].cstat & 48) == 48 && !(list[i].cstat & 12) && list[i].xoffset == 0,
            "sprite %d tile %d: entry picnum %d cstat %d xoffset %d, model %d", o, sprite[o].picnum, list[i].picnum,
            list[i].cstat, list[i].xoffset, model);
        if (tile < 0 || sprite[o].picnum == tile)
            marked += list[i].picnum == model;
    }
    *badp += bad;
    return marked;
}

static int pic_pose(const char *dir, const char *file, int x, int y, int z, int ang, int horiz, int sect)
{
    char path[1024], name[96];
    pic_view_t r;
    PLAYERp pp = Player;
    PLAYER saved = *pp;
    int bad = 0, k, start, tiles = 0;
    uint64_t before;
    game_view_t v;
    int32_t n;
    int e;

    snprintf(name, sizeof(name), "%.*s", (int)(strlen(file) - 4), file);
    snprintf(path, sizeof(path), "%s/%s.view", dir, name);
    if (!read_view(path, &r))
    {
        printf("sw-pic: cannot read %s\n", path);
        return 1;
    }
    start = !strncmp(name, "start-", 6);
    x += sw_pic_shift;

    // the simulation's state at tick 0 that the view reads
    CHECK(MoveSkip4 == r.moveskip4 && MoveSkip2 == r.moveskip2, "MoveSkip4 %d MoveSkip2 %d, oracle %d %d", MoveSkip4,
        MoveSkip2, r.moveskip4, r.moveskip2);
    CHECK(mirrorcnt == r.mirrors, "%d mirrors, oracle %d", mirrorcnt, r.mirrors);
    for (k = 0; k < r.mirrors && k < 8; k++)
        CHECK(mirror[k].mirrorwall == r.mirror[k].wall && mirror[k].mirrorsector == r.mirror[k].behind &&
            !!mirror[k].ismagic == r.mirror[k].magic && mirror[k].camera == r.mirror[k].camera &&
            mirror[k].camsprite == r.mirror[k].camsprite && mirror[k].campic == r.mirror[k].campic,
            "mirror %d: wall %d behind %d magic %d camera %d camsprite %d campic %d", k, mirror[k].mirrorwall,
            mirror[k].mirrorsector, mirror[k].ismagic, mirror[k].camera, mirror[k].camsprite, mirror[k].campic);

    // the pose: the player's eye there (the start pose is the player's own)
    if (!start)
    {
        pp->posx = pp->oposx = x;
        pp->posy = pp->oposy = y;
        pp->posz = pp->oposz = z - pp->bob_amt - pp->bob_z;
        pp->pang = pp->oang = (short)ang;
        pp->horiz = pp->ohoriz = (short)horiz;
        pp->recoil_horizoff = 0;
        pp->cursectnum = (short)sect;
    }
    // the previous frame's drawn tiles, as the oracle's 15th pass left them
    memset(gotpic, 0, bitmap_size(numtiles));
    for (k = 0; k < r.mirrors && k < 8; k++)
    {
        if (r.mirror[k].seen)
            SET_GOTPIC(MIRRORLABEL + k);
        if (r.mirror[k].camseen && r.mirror[k].campic >= 0)
            SET_GOTPIC(r.mirror[k].campic);
    }
    if (sw_pic_voxels_off)
        gs.Voxels = FALSE;

    before = sw_host_state_bytes();
    memset(&v, 0, sizeof(v));
    game_view(0, GAME_LAYOUT_FULL, &v);

    CHECK(v.x == x && v.y == y && v.z == z && (v.ang_q16 >> 16) == ang && (v.horiz_q16 >> 16) == horiz && v.sect == sect,
        "camera %d %d %d ang %d horiz %d sect %d, oracle %d %d %d %d %d %d", v.x, v.y, v.z, v.ang_q16 >> 16,
        v.horiz_q16 >> 16, v.sect, x, y, z, ang, horiz, sect);

    if (r.over)
    {
        CHECK(v.over_side == r.side && v.over_sect == r.osect && v.over_x == r.ox && v.over_y == r.oy &&
            v.over_count == r.moved && v.over_z == r.newz,
            "overlap side %d sect %d camera %d %d far z %d count %d, oracle %d %d %d %d %d %d", v.over_side, v.over_sect,
            v.over_x, v.over_y, v.over_z, v.over_count, r.side, r.osect, r.ox, r.oy, r.newz, r.moved);
        for (k = 0; k < r.moved && k < v.over_count && k < 64; k++)
            CHECK(v.over_sects[k] == r.movedSect[k], "far sector %d: %d, oracle %d", k, v.over_sects[k], r.movedSect[k]);
    }
    else
        CHECK(v.over_side == GAME_OVER_NONE, "overlap side %d sect %d, oracle none", v.over_side, v.over_sect);

    n = 0;
    for (k = 0; k < v.surf_count; k++)
        n += v.surfs[k].views == GAME_SURFACE_MAIN;
    CHECK(n == r.overrides, "%d overrides, oracle %d", (int)n, r.overrides);
    for (k = 0; k < r.overrides; k++)
    {
        int j, found = 0;

        for (j = 0; j < v.surf_count; j++)
            if (v.surfs[j].views == GAME_SURFACE_MAIN && v.surfs[j].sector == r.override[k].sector &&
                v.surfs[j].ceiling == r.override[k].ceiling && v.surfs[j].picnum == r.override[k].pic &&
                v.surfs[j].stat_set == r.override[k].orbits && v.surfs[j].stat_clear == CEILING_STAT_PLAX)
                found = 1;
        CHECK(found, "override sector %d %s pic %d bits %d not given", r.override[k].sector,
            r.override[k].ceiling ? "ceiling" : "floor", r.override[k].pic, r.override[k].orbits);
    }

    // a TV camera seen in the previous frame draws into its screen in the
    // oracle when the viewer is within 8000 (Manhattan) of the mirror wall's
    // first point, or of the screen sprite when only that was seen
    // (sw-view.md 5.4); the port draws none and keeps the ART still
    for (k = 0; k < r.mirrors && k < 8; k++)
    {
        if (r.mirror[k].magic && r.mirror[k].tv && r.mirror[k].campic >= 0)
            CHECK(tilesiz[r.mirror[k].campic].x > 0 && tilesiz[r.mirror[k].campic].y > 0,
                "TV screen tile %d of mirror %d is %d x %d, not its ART picture", r.mirror[k].campic, k,
                tilesiz[r.mirror[k].campic].x, tilesiz[r.mirror[k].campic].y);
        if (r.mirror[k].magic && r.mirror[k].tv && (r.mirror[k].seen || r.mirror[k].camseen) &&
            (r.mirror[k].seen ? abs(wall[r.mirror[k].wall].x - x) + abs(wall[r.mirror[k].wall].y - y)
                              : abs(sprite[r.mirror[k].camsprite].x - x) + abs(sprite[r.mirror[k].camsprite].y - y)) < 8000)
            tiles++;
    }
    CHECK(v.tile_count == 0, "%d tile views, none by rule", (int)v.tile_count);

    // the frame's own list: voxels marked, the player's sprite hidden
    n = pass(&v, GAME_VIEW_MAIN);
    k = voxel_entries(n, name, &bad,
        !strncmp(name, "voxel-key", 9) ? 1769 : !strncmp(name, "voxel-shotgun", 13) ? 1794 : -1);
    if (!strncmp(name, "voxel-", 6))
        CHECK(k > 0, "no entry of the pose's voxel tile marked");
    e = find_entry(n, pp->PlayerSprite);
    CHECK(e < 0 || (list[e].cstat & CSTAT_SPRITE_INVISIBLE), "the player's sprite is drawn in the frame's own view");
    if (v.over_side != GAME_OVER_NONE)
        pass(&v, GAME_VIEW_OVERLAP);
    n = pass(&v, GAME_VIEW_MIRROR);
    e = find_entry(n, pp->PlayerSprite);
    CHECK(e >= 0 && !(list[e].cstat & CSTAT_SPRITE_INVISIBLE), "the player's sprite is not drawn in a mirror");
    draw_2d(&v);
    CHECK(sw_host_state_bytes() == before, "the drawn view changed the state");

    if (!bad)
        printf("sw-pic: %s: camera, overlap %s, %d overrides, 0 tile views (oracle: %d TV draws), %d voxel entries: equal\n", name,
            r.over ? (r.side == GAME_OVER_CEILING ? "ceiling" : "floor") : "none", r.overrides, tiles, k);
    *pp = saved;
    return bad;
}

int sw_pic_check(const char *dir)
{
    char path[1024], line[512];
    FILE *f;
    int bad = 0, poses = 0;
    uint32_t bytes = 0;
    const uint8_t *lock = eng_res(ENG_RES_PLOCK, 0, &bytes);
    uint32_t i;

    if (sw_pic_voxels_off)
        printf("sw-pic: voxels off\n");
    // the parental lock reads the cook's pairs (sw-cook.md 8)
    for (i = 0; lock && i < bytes / 4; i++)
    {
        int32_t t = (lock[4 * i] << 8) | lock[4 * i + 1], rep = (lock[4 * i + 2] << 8) | lock[4 * i + 3];

        if (sw_plock(t) != rep)
        {
            printf("sw-pic: parental lock of tile %d: %d, the cook's %d\n", (int)t, (int)sw_plock(t), (int)rep);
            bad++;
        }
    }
    if (!lock || !bytes || sw_plock(0) != -1)
    {
        printf("sw-pic: parental lock table missing or tile 0 locked\n");
        bad++;
    }

    snprintf(path, sizeof(path), "%s/poses.txt", dir);
    f = fopen(path, "r");
    if (!f)
    {
        printf("sw-pic: cannot open %s\n", path);
        return 1;
    }
    while (fgets(line, sizeof(line), f))
    {
        char file[96];
        int tick, w, h, x, y, z, ang, horiz, sect;

        if (sscanf(line, "%95s %d %d %d %d %d %d %d %d %d", file, &tick, &w, &h, &x, &y, &z, &ang, &horiz, &sect) != 10)
            continue;
        if (strlen(file) < 5 || strcmp(file + strlen(file) - 4, ".png"))
            continue;
        poses++;
        bad += pic_pose(dir, file, x, y, z, ang, horiz, sect);
    }
    fclose(f);
    printf("sw-pic: %s: %d poses, %s\n", dir, poses, bad ? "MISMATCH" : "all equal");
    return bad || !poses;
}
