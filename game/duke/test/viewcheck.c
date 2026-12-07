/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* The view's host checks (make duke-view, docs/specs/duke-view.md), run
 * inside an oracle replay (test/replay.c calls duke_view_frame after every
 * tick, before the tick's hashes are compared with the oracle's):
 *
 * --view: each player's view drawn as the engine would: every view's
 * camera (game_view), then per view the mirror pass and the frame's own
 * sprite pass (every live sprite listed) and the 2D layer (game_draw_2d).
 * The world tables, the tile tables, the game state and map rows, the
 * settings record and game_state_hash must be unchanged by it (and the
 * replay must still equal the oracle at every tick); eng_rotatesprite is
 * reached only from game_draw_2d, player 0's 2D layer draws the status bar
 * on the HUD bottom layer, the player's own sprite is hidden in the
 * frame's own view and shown in the mirror's. --view-poison N writes state
 * from inside the drawn view as the original does while drawing (1: the
 * player's visibility, 5.2; 2: the actor record's displayed picture, 8;
 * 3: a cloud sector's ceiling panning, 6.3): must be caught.
 *
 * --pic DIR: the camera records of a picture fixture set
 * (duke-oracle-fixtures.md 8, DIR/<name>.pose) at their ticks: `player`
 * poses (player 0's view of the play run): the replayed player's fields
 * equal the record and game_view's camera follows from them (duke-view.md
 * 5.1: x, y, angle + look_ang, horiz + horizoff, sector, the eye at z +
 * the view height within the 4-step margins), with the record's
 * visibility, field of view and sky; `pose` poses (a camera given to the
 * player at tick 0): the player put there, game_view's camera equals the
 * record exactly. --pic-shift N moves the expected x (negative control).
 *
 * --view-record FILE: a view-state record (duke-view.md 14, `.view`) at its
 * tick: the mirror list and the mirror chosen (3.2), the sky (6.1), the
 * frame's visibility, the cloud sectors (6.3), the base palette. */
#include <dirent.h>
#include "duke3d.h"

int duke_view_each_tick, duke_view_poison, duke_pic_shift;
const char *duke_pic_dir, *duke_view_record;
uint64_t duke_host_state_bytes(void);

/* eng_rotatesprite: the calls of the 2D layer, which may come only from
 * game_draw_2d. */
typedef struct { int32_t layer, picnum; } call2d_t;
static call2d_t calls[2048];
static int ncalls, in2d, outside2d, crosshairOn;

void eng_rotatesprite(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle,
                      int32_t picnum, int32_t shade, int32_t pal, int32_t stat,
                      int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2)
{
    (void)sx; (void)sy; (void)zoom; (void)angle; (void)shade; (void)pal; (void)stat;
    (void)cx1; (void)cy1; (void)cx2; (void)cy2;
    if (!in2d)
    {
        outside2d++;
        return;
    }
    if (ncalls < (int)(sizeof(calls) / sizeof(calls[0])))
    {
        calls[ncalls].layer = layer;
        calls[ncalls].picnum = picnum;
    }
    ncalls++;
}

/* The front end's CROSSHAIR row: on in odd ticks, so both paths run. */
int32_t eng_crosshair(void)
{
    return crosshairOn;
}

/* The settled state a drawn view must leave as it found it. */
static uint64_t state_bytes(void)
{
    uint64_t h = duke_host_state_bytes();
    const uint8_t *p = (const uint8_t *)&ud;
    size_t i;

    for (i = 0; i < sizeof(ud); i++)
    {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* The engine's collection: copies, owner = index; the players' sprites
 * first, then the live sprites in index order up to LIST_LIVE, leaving the
 * rest of the list (the engine's capacity, MAXSPRITESONSCREEN) to the
 * pass's additions (shadows, weapon icons). */
#define LIST_MAX 1024
#define LIST_LIVE 640
static spritetype list[LIST_MAX];

static int listable(int32_t i)
{
    return sprite[i].statnum < MAXSTATUS && !(sprite[i].cstat & 32768) && sprite[i].xrepeat && sprite[i].yrepeat;
}

static int32_t collect(void)
{
    int32_t i, k, n = 0;

    for (k = 0; k < ud.multimode && k < MAXPLAYERS; k++)
        if (ps[k].i >= 0 && listable(ps[k].i))
        {
            list[n] = sprite[ps[k].i];
            list[n].owner = ps[k].i;
            n++;
        }
    for (i = 0; i < build_spritepool && n < LIST_LIVE; i++)
    {
        if (!listable(i) || sprite[i].picnum == APLAYER)
            continue;
        list[n] = sprite[i];
        list[n].owner = (int16_t)i;
        n++;
    }
    return n;
}

static int32_t pass(const game_view_t *v, int32_t which)
{
    game_view_t w = *v;

    w.pass = which;
    return game_view_sprites(list, collect(), LIST_MAX, &w);
}

/* The entry of sprite `owner` that the pass draws (cstat bit 15 clear,
 * not a statnum-99 addition): 1 found, 0 none. */
static int drawn(int32_t n, int16_t owner)
{
    int32_t i;

    for (i = 0; i < n; i++)
        if (list[i].owner == owner && list[i].statnum != 99 && !(list[i].cstat & 32768) && list[i].xrepeat)
            return 1;
    return 0;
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
        if (calls[i].picnum == BOTTOMSTATUSBAR && calls[i].layer == ENG_2D_HUD_BOTTOM)
            return 1;
    return 0;
}

/* A view that writes state as the original does while drawing. */
static void poison(int kind, int player, const game_view_t *v)
{
    if (kind == 1)
        ps[player].visibility = v->visibility + 1;
    else if (kind == 2)
        hittype[ps[player].i].dispicnum++;
    else if (kind == 3)
        sector[numclouds ? clouds[0] : v->sect].ceilingxpanning++;
}

static long viewFrames;
static int pic_tick(long tick);
static int record_tick(long tick);

int duke_view_frame(int players, long tick)
{
    int p, layout = players == 1 ? GAME_LAYOUT_FULL : players == 2 ? GAME_LAYOUT_HALF : GAME_LAYOUT_QUARTER;
    uint64_t before, hash;
    game_view_t v[GAME_PLAYERS_MAX];

    if ((duke_pic_dir && pic_tick(tick)) || (duke_view_record && record_tick(tick)))
        return 1;
    if (!duke_view_each_tick)
        return 0;
    before = state_bytes();
    hash = game_state_hash();
    crosshairOn = (int)(tick & 1);
    // as engine/test/trace.c: every view's camera first, then each view drawn
    for (p = 0; p < players; p++)
    {
        memset(&v[p], 0, sizeof(v[p]));
        game_view(p, layout, &v[p]);
        if (v[p].sect < 0 || v[p].sect >= numsectors)
        {
            printf("duke-view: tick %ld player %d: camera sector %ld\n", tick, p, (long)v[p].sect);
            return 1;
        }
    }
    for (p = 0; p < players; p++)
    {
        struct player_struct *pp = &ps[p];
        int own = pp->newowner == -1 && pp->over_shoulder_on == 0 && sprite[pp->i].owner >= 0 && ud.camerasprite == -1 &&
            sprite[pp->i].statnum < MAXSTATUS && sprite[pp->i].xrepeat && !(sprite[pp->i].cstat & 32768) &&
            sector[sprite[pp->i].sectnum].floorpicnum != MIRROR;
        duke_view_extra_t x;
        int32_t n;

        duke_view_extra(p, &x);
        if (x.mirror >= 0)
        {
            n = pass(&v[p], GAME_VIEW_MIRROR);
            if (own && !drawn(n, pp->i))
            {
                printf("duke-view: tick %ld player %d: the player's sprite is not drawn in the mirror\n", tick, p);
                return 1;
            }
        }
        n = pass(&v[p], GAME_VIEW_MAIN);
        if (own && drawn(n, pp->i))
        {
            printf("duke-view: tick %ld player %d: the player's sprite is drawn in the frame's own view\n", tick, p);
            return 1;
        }
        if (duke_view_poison && tick == 1)
            poison(duke_view_poison, p, &v[p]);
        draw_2d(&v[p]);
        viewFrames++;
        if (outside2d)
        {
            printf("duke-view: tick %ld: eng_rotatesprite called outside game_draw_2d\n", tick);
            return 1;
        }
        if (p == 0 && !drew_status_bar())
        {
            printf("duke-view: tick %ld player %d: game_draw_2d drew no status bar (%d calls)\n", tick, p, ncalls);
            return 1;
        }
    }
    if (state_bytes() != before || game_state_hash() != hash)
    {
        printf("duke-view: tick %ld: the drawn views changed the state\n", tick);
        return 1;
    }
    if (tick > 0 && tick % 600 == 0)
        printf("duke-view: %ld views drawn with their 2D layer, the state unchanged by each frame\n", viewFrames);
    return 0;
}

/* ---- --pic ---- */

typedef struct {
    char name[96];
    int tick, player, x, y, z, ang, horiz, horizoff, look_ang, sect, viewingrange, visibility, parallaxyscale, pskybits;
    int checked;
} pose_t;

#define POSES_MAX 64
static pose_t poses[POSES_MAX];
static int nposes = -1, posesChecked, posesAgree, posesMaxTick;

static int pose_cmp(const void *a, const void *b)
{
    return strcmp(((const pose_t *)a)->name, ((const pose_t *)b)->name);
}

static int read_pose(const char *path, pose_t *r)
{
    FILE *f = fopen(path, "r");
    char line[256], key[64], kind[32] = "";
    int val;

    if (!f)
        return 0;
    while (fgets(line, sizeof(line), f))
    {
        if (sscanf(line, "kind %31s", kind) == 1)
            continue;
        if (sscanf(line, "%63s %d", key, &val) != 2)
            continue;
        if (!strcmp(key, "tick")) r->tick = val;
        else if (!strcmp(key, "x")) r->x = val;
        else if (!strcmp(key, "y")) r->y = val;
        else if (!strcmp(key, "z")) r->z = val;
        else if (!strcmp(key, "ang")) r->ang = val;
        else if (!strcmp(key, "horiz")) r->horiz = val;
        else if (!strcmp(key, "horizoff")) r->horizoff = val;
        else if (!strcmp(key, "look_ang")) r->look_ang = val;
        else if (!strcmp(key, "sect")) r->sect = val;
        else if (!strcmp(key, "viewingrange")) r->viewingrange = val;
        else if (!strcmp(key, "visibility")) r->visibility = val;
        else if (!strcmp(key, "parallaxyscale")) r->parallaxyscale = val;
        else if (!strcmp(key, "pskybits")) r->pskybits = val;
    }
    fclose(f);
    r->player = !strcmp(kind, "player");
    return r->player || !strcmp(kind, "pose");
}

static void read_poses(void)
{
    DIR *d = opendir(duke_pic_dir);
    struct dirent *e;
    char path[1024];

    nposes = 0;
    if (!d)
        return;
    while ((e = readdir(d)) && nposes < POSES_MAX)
    {
        size_t len = strlen(e->d_name);

        if (len < 6 || strcmp(e->d_name + len - 5, ".pose") || len - 5 >= sizeof(poses[0].name))
            continue;
        memset(&poses[nposes], 0, sizeof(poses[0]));
        snprintf(poses[nposes].name, sizeof(poses[0].name), "%.*s", (int)(len - 5), e->d_name);
        snprintf(path, sizeof(path), "%s/%s", duke_pic_dir, e->d_name);
        if (read_pose(path, &poses[nposes]))
        {
            if (poses[nposes].tick > posesMaxTick)
                posesMaxTick = poses[nposes].tick;
            nposes++;
        }
    }
    closedir(d);
    qsort(poses, (size_t)nposes, sizeof(poses[0]), pose_cmp);
}

#define CHECK(cond, ...) do { if (!(cond)) { printf("  FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); bad++; } } while (0)

/* The fixture's frame (duke-oracle-fixtures.md 8): drawn 16 times at the
 * tick, the last kept; the frames' visibility relaxes as in play (5.2). */
static void pose_frames(game_view_t *v)
{
    int k;

    for (k = 0; k < 16; k++)
    {
        memset(v, 0, sizeof(*v));
        game_view(0, GAME_LAYOUT_FULL, v);
    }
}

static int check_pose(pose_t *r)
{
    struct player_struct *p = &ps[0], saved = *p;
    uint64_t before = state_bytes();
    duke_view_extra_t x;
    game_view_t v;
    const char *name = r->name;
    int bad = 0, ex = r->x + duke_pic_shift, eang, ehoriz;

    if (r->player)
    {
        int32_t cz, fz, ez;

        // the replayed player is the oracle's at this tick
        CHECK(p->posx == r->x && p->posy == r->y && p->posz == r->z && p->ang == r->ang && p->horiz == r->horiz &&
                p->horizoff == r->horizoff && p->look_ang == r->look_ang && p->cursectnum == r->sect,
            "player %d %d %d ang %d horiz %d+%d look %d sect %d, record %d %d %d %d %d+%d %d %d", p->posx, p->posy,
            p->posz, p->ang, p->horiz, p->horizoff, p->look_ang, p->cursectnum, r->x, r->y, r->z, r->ang, r->horiz,
            r->horizoff, r->look_ang, r->sect);
        eang = (r->ang + r->look_ang) & 2047;
        ehoriz = r->horiz + r->horizoff;
        ehoriz = ehoriz > 299 ? 299 : ehoriz < -99 ? -99 : ehoriz;
        pose_frames(&v);
        // the eye: z + the view height, within 4 steps of the sector's
        // ceiling and floor at the camera (5.1 steps 3 and 6)
        getzsofslope((int16_t)r->sect, r->x, r->y, &cz, &fz);
        ez = r->z + p->pyoff;
        if (p->spritebridge == 0)
        {
            if (ez < p->truecz + (4 << 8))
                ez = hittype[p->i].ceilingz + (4 << 8);
            else if (ez > p->truefz - (4 << 8))
                ez = hittype[p->i].floorz - (4 << 8);
        }
        ez = ez < cz + (4 << 8) ? cz + (4 << 8) : ez > fz - (4 << 8) ? fz - (4 << 8) : ez;
        CHECK(v.z == ez, "eye z %ld, rule %ld", (long)v.z, (long)ez);
    }
    else
    {
        int32_t cz, fz;

        // the pose given to the player, standing in the pose's sector (its
        // ceiling and floor there, not the start's sprite bridge): no bob,
        // look, tilt or shake
        getzsofslope((int16_t)r->sect, r->x, r->y, &cz, &fz);
        p->posx = p->oposx = r->x;
        p->posy = p->oposy = r->y;
        p->posz = p->oposz = r->z - p->pyoff;
        p->opyoff = p->pyoff;
        p->truecz = cz;
        p->truefz = fz;
        p->ang = p->oang = (short)r->ang;
        p->look_ang = 0;
        p->horiz = p->ohoriz = (short)r->horiz;
        p->horizoff = p->ohorizoff = 0;
        p->cursectnum = (short)r->sect;
        p->rotscrnang = 0;
        eang = r->ang & 2047;
        ehoriz = r->horiz;
        pose_frames(&v);
        CHECK(v.z == r->z, "z %ld, record %d", (long)v.z, r->z);
    }
    duke_view_extra(0, &x);
    CHECK(v.x == ex && v.y == r->y && (v.ang_q16 >> 16) == eang && (v.horiz_q16 >> 16) == ehoriz && v.sect == r->sect,
        "camera %ld %ld ang %ld horiz %ld sect %ld, record %d %d ang %d horiz %d sect %d", (long)v.x, (long)v.y,
        (long)(v.ang_q16 >> 16), (long)(v.horiz_q16 >> 16), (long)v.sect, ex, r->y, eang, ehoriz, r->sect);
    CHECK(v.visibility == r->visibility, "visibility %ld, record %d", (long)v.visibility, r->visibility);
    CHECK(x.fov_q16 == r->viewingrange, "field of view %ld, record viewingrange %d", (long)x.fov_q16, r->viewingrange);
    CHECK(x.sky_scale == r->parallaxyscale && x.sky_bits == r->pskybits, "sky scale %ld bits %ld, record %d %d",
        (long)x.sky_scale, (long)x.sky_bits, r->parallaxyscale, r->pskybits);
    *p = saved;
    CHECK(state_bytes() == before, "game_view changed the state");
    printf("duke-pic: %s (tick %d, %s): %s\n", r->name, r->tick, r->player ? "player" : "pose", bad ? "MISMATCH" : "camera equal");
    return bad;
}

static int pic_tick(long tick)
{
    int k, bad = 0;

    if (nposes < 0)
    {
        read_poses();
        if (!nposes)
        {
            printf("duke-pic: no .pose records in %s\n", duke_pic_dir);
            return 1;
        }
    }
    for (k = 0; k < nposes; k++)
        if (poses[k].tick == tick && !poses[k].checked)
        {
            poses[k].checked = 1;
            posesChecked++;
            if (check_pose(&poses[k]))
                bad++;
            else
                posesAgree++;
        }
    if (tick == posesMaxTick || bad)
    {
        printf("duke-pic: %s: %d of %d poses checked, %d agree%s\n", duke_pic_dir, posesChecked, nposes, posesAgree,
            posesAgree == nposes ? "" : " (MISMATCH)");
        if (posesAgree != nposes)
            return 1;
    }
    return 0;
}

/* ---- --view-record ---- */

static int record_tick(long tick)
{
    FILE *f;
    char line[4096], *s;
    int rtick = -1, n, k, a, b, c, bad = 0, mirrors = -1, nearest = -1, clouds = -1;
    int skybits = -1, skyscale = -1, vis = -1, off[8], noff = -1, over[64];
    const char *name = duke_view_record;
    duke_view_extra_t x;
    game_view_t v;
    char pal[32] = "";
    uint64_t before;

    memset(over, 0xff, sizeof(over));
    f = fopen(duke_view_record, "r");
    if (!f)
    {
        printf("duke-view: cannot open %s\n", duke_view_record);
        return 1;
    }
    while (fgets(line, sizeof(line), f) && sscanf(line, "tick %d", &rtick) != 1)
        ;
    if (rtick != tick)
    {
        fclose(f);
        return 0;
    }
    before = state_bytes();
    memset(&v, 0, sizeof(v));
    game_view(0, GAME_LAYOUT_FULL, &v);
    duke_view_extra(0, &x);
    while (fgets(line, sizeof(line), f))
    {
        if (sscanf(line, "mirrors %d", &mirrors) == 1 || sscanf(line, "mirror_nearest %d", &nearest) == 1 ||
            sscanf(line, "pskybits %d", &skybits) == 1 || sscanf(line, "parallaxyscale %d", &skyscale) == 1 ||
            sscanf(line, "visibility %d", &vis) == 1 || sscanf(line, "palette %31s", pal) == 1)
            continue;
        if (sscanf(line, "mirror %d wall %d behind %d overpicnum %d", &k, &a, &b, &c) == 4)
        {
            CHECK(k < mirrorcnt && mirrorwall[k] == a && mirrorsector[k] == b && wall[a].overpicnum == c,
                "mirror %d: wall %d behind %d over-picture %d, record %d %d %d", k, k < mirrorcnt ? mirrorwall[k] : -1,
                k < mirrorcnt ? mirrorsector[k] : -1, wall[a].overpicnum, a, b, c);
            if (k >= 0 && k < 64)
                over[k] = c;
            continue;
        }
        if (sscanf(line, "clouds %d", &clouds) == 1)
            continue;
        if (!strncmp(line, "pskyoff", 7))
        {
            for (s = line + 7, noff = 0; noff < 8 && sscanf(s, "%d%n", &off[noff], &n) == 1; noff++)
                s += n;
            continue;
        }
    }
    fclose(f);
    CHECK(mirrors == mirrorcnt, "%d mirrors, record %d", mirrorcnt, mirrors);
    if (mirrors > 0 && nearest >= 0 && nearest < 64)
        CHECK(x.mirror == (over[nearest] == MIRROR ? nearest : -1), "mirror chosen %ld, record nearest %d (over-picture %d)",
            (long)x.mirror, nearest, over[nearest]);
    CHECK(x.sky_bits == skybits && x.sky_scale == skyscale, "sky bits %ld scale %ld, record %d %d", (long)x.sky_bits,
        (long)x.sky_scale, skybits, skyscale);
    for (k = 0; k < noff; k++)
        CHECK(x.sky_off[k] == off[k], "sky offset %d: %d, record %d", k, x.sky_off[k], off[k]);
    CHECK(v.visibility == vis, "visibility %ld, record %d", (long)v.visibility, vis);
    CHECK(clouds < 0 || clouds == numclouds, "%d cloud sectors, record %d", numclouds, clouds);
    CHECK(strcmp(pal, "base") || v.palette == 0, "palette %ld, record base", (long)v.palette);
    CHECK(state_bytes() == before, "game_view changed the state");
    printf("duke-view: %s (tick %d): %d mirrors, chosen %ld, sky %ld/%ld, visibility %ld: %s\n", duke_view_record, rtick,
        mirrorcnt, (long)x.mirror, (long)x.sky_bits, (long)x.sky_scale, (long)v.visibility, bad ? "MISMATCH" : "equal");
    return bad;
}
