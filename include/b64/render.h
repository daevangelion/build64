/* SPDX-License-Identifier: MIT */
#ifndef B64_RENDER_H
#define B64_RENDER_H
#include <stdint.h>
#include "b64/gpu.h"
#include "b64/tiles.h"
#include "b64/build.h"
#include "b64/game.h"
/* The world renderer (docs/design/render.md): every frame it floods from
 * the camera's sector through two-sided walls, builds the visible surfaces
 * from the live world tables and submits them to the back end. */
typedef struct {
 int32_t x, y, z;     /* camera position (z in z units) */
 int32_t ang_q16;     /* Build angle, 16.16 */
 int32_t horiz_q16;   /* horiz, 16.16 (100 puts the horizon in the middle) */
 int32_t sect;        /* sector the camera is in */
 int32_t visibility;  /* the frame's global visibility G */
 int32_t clock;       /* 1/120 s, for tile animation */
 int32_t tilt;        /* roll of the 3D view about the screen centre, angle units (2048 a turn) */
 int32_t palette;     /* base palette (blood-view.md 4.2): 0 normal, 1 water, 2 beast, 3 goo, 4 = 0 */
 uint8_t tint_r, tint_g, tint_b, tint_a; /* blended over the whole frame, 2D included; a = 0 none */
 /* The game's view of the frame: its overlap view, surface overrides and
  * tile views (b64/game.h; NULL or zero fields: none). */
 const game_view_t *game;
 /* GAME_VIEW_* of the view being drawn, set by the renderer for the
  * sprites hook (the caller's value is not read). */
 int32_t pass;
} b64_view_t;
typedef struct {
 uint32_t sectors, walls, sprites; /* visited, visible, collected */
 uint32_t sprites_culled;          /* of the visited sectors, not collected: unseen (behind, outside the spans, under a pixel) */
 uint32_t portals;                 /* views drawn through linked surfaces */
 uint32_t flood_steps;
 uint32_t items, dropped_items;    /* surfaces (per tile piece) drawn; lost to a full list */
 uint32_t standins;                /* surfaces drawn flat because their piece was not resident */
 /* Sprites drawn in the previous frame whose picture now has a piece not
  * resident: held (drawn with the last resident picture drawn for them),
  * vanished (not drawn whole: no resident picture to hold), and of those
  * the picanm-animated ones (the rest step through the game's frames). */
 uint32_t held, vanished, vanished_anim;
 /* Sprites of a passive status (build_sprite_status_passive: the game's
  * effects) the reach's detail rule left out of an over-budget view,
  * smallest on the screen first (docs/design/render.md 10). */
 uint32_t effects_dropped;
 uint32_t effects_px;              /* the largest of them on the screen, pixels (rounded up) */
 uint32_t build_us;                /* flood + geometry + submission, emulated on the cart */
 uint32_t flood_us, collect_us, sort_us, submit_us; /* its parts */
 /* submit_us split: describing surfaces, binding pieces (cache + material),
  * generating and clipping geometry including the back end's share. Since
  * one item per surface (M1) they also include the work of collecting the
  * surface's pieces. */
 uint32_t surface_us, bind_us, geometry_us;
 uint32_t overlay_us;              /* split views: the views' 2D layers */
 uint32_t short_views;             /* split views drawn under their full reach (2 views 22,000, 3-4 B64_RENDER_QUARTER_REACH) */
 b64_gpu_counts_t gpu;
 b64_tile_stats_t tiles;
} b64_render_stats_t;
/* Once at boot: per-frame scratch from the `render` pool row. */
void b64_render_boot(void);
/* After a map is loaded: per-map scratch from the map pool. */
void b64_render_map(void);
/* At the end of a game map start (engine/res/glue.c, after the step-aside):
 * the map's work of the renderer's units that stood aside (bake's map op). */
void b64_render_map_units(void);
void b64_render_frame(const b64_view_t *view, b64_render_stats_t *stats);
/* Split screen (docs/architecture.md D23): `count` views (2..B64_RENDER_VIEWS)
 * in one frame, each through the whole pipeline into its viewport with its
 * own governor state: 2 views top and bottom at 320x120 (the full view's
 * middle rows), sharing the governor's frame budget; 3 and 4 in quarters
 * at 160x120 (the full view at half scale, a 3-view frame leaves the
 * bottom right quarter black), sharing it too, the reach
 * B64_RENDER_QUARTER_REACH while the frame has time, shortened toward
 * B64_RENDER_QUARTER_MIN in frames that would run over, fogged over its
 * last quarter. Each view's own base palette and tint; the
 * overlay hook is called for each view (`view` its index) and then once
 * for the whole screen (B64_RENDER_SCREEN). */
#define B64_RENDER_VIEWS 4u
#define B64_RENDER_SCREEN 0xffu
#define B64_RENDER_QUARTER_REACH 8192
#define B64_RENDER_QUARTER_MIN 4096
void b64_render_views(const b64_view_t *views, uint32_t count, b64_render_stats_t *stats);
/* View `index`'s viewport on the 320x240 screen in a frame of `count` views. */
void b64_render_viewport(uint32_t count, uint32_t index, int32_t *x0, int32_t *y0, int32_t *w, int32_t *h);
/* At a map start, behind the loading screen: read the tiles the view's
 * frame would ask for now (whole tiles, while they fit without eviction),
 * so the first frames draw no stand-ins. Draws nothing. */
void b64_render_warm(const b64_view_t *view);
/* The tile number to draw for a picture number at a clock (build-render.md
 * 8.3, the engine's default rule). */
int32_t b64_render_animate(int32_t picnum, int32_t clock);
/* Hooks of a running game (engine/test/trace.c play scenes, and posed
 * scenes in a build that links a game, engine/test/scene3d.c), NULL for
 * none: `sprites` edits the copies of a view's collected sprites before
 * they are drawn (game_view_sprites; returns the new count, at most
 * `capacity`); `view` is the camera of that view: the frame's, or the
 * displaced or reflected one of a view through a linked surface or a
 * mirror; `index` the frame's view (0 for a single view; b64_render_views).
 * `overlay` draws over the finished 3D view before the frame is presented
 * (game_draw_2d through engine/render/draw2d.c): `view` is the view's
 * index (0 for a single view), or B64_RENDER_SCREEN for the whole screen
 * after split views. */
typedef struct {
 int32_t (*sprites)(spritetype *tsprite, int32_t count, int32_t capacity, const b64_view_t *view, uint32_t index);
 void (*overlay)(uint32_t view, int32_t horizon_q8);
} b64_render_hooks_t;
void b64_render_set_hooks(const b64_render_hooks_t *hooks);
/* Player options the renderer applies from the next frame it draws (the
 * front end's TEXTURES and SCREEN EDGE X and Y, include/b64/ui.h; 0 = the
 * defaults). b64_render_sharp 1: every world surface and sprite point
 * sampled (docs/design/render.md 5, Filtering). b64_draw2d_edge_x, _y
 * 0..6: the 2D layer's HUD and text moved inward from the screen's outer
 * edges by edge_x/60 of its width and edge_y/60 of its height, across at
 * least B64_DRAW2D_MIN_X at every setting; the 3D view and the view
 * layer do not move (render.md 6.3). */
extern uint8_t b64_render_sharp, b64_draw2d_edge_x, b64_draw2d_edge_y;
/* The columns the VI never shows at either end of a line (measured on
 * ares: its first 8 and last 7 dots, columns 0-3 of 320): HUD and text
 * keep this far in at SCREEN EDGE X 0. */
#define B64_DRAW2D_MIN_X 5
/* Or'ed into eng_rotatesprite's layer by the engine's own pictures and
 * text (the front end, the message lines): no automatic inset (the caller
 * places it with b64_draw2d_inset); its y and clip rows are in the
 * engine's 320x240 layout (not the virtual 320x200): on the Expansion
 * Pak's 640x400 screen
 * (architecture D27, the 320x200 grid at 2x) the anchor's row is scaled
 * by 5/6, down to a whole grid row, its pictures still one grid pixel a
 * texel. */
#define B64_DRAW2D_PLACED 0x100
/* Inside an open 2D layer: the current view's SCREEN EDGE inset in
 * pixels, left, top, right, bottom (0 on an edge between split views), in
 * the engine's 320x240 layout. */
void b64_draw2d_inset(int32_t out[4]);
/* Inside an open 2D layer: the current view's left column on the screen
 * (0 for the whole screen, 160 for a right-hand quarter view). */
int32_t b64_draw2d_left(void);
/* Inside an open 2D layer: the rows of that layout that keep n rows of a
 * picture (a line of text and the gap under it) apart once placed: n, or
 * on the 640x400 screen the fewest whose 5/6 is at least n. */
static inline int32_t b64_draw2d_rows(int32_t n) { int32_t r=b64_gpu_rows2d(); return (n*240+r-1)/r; }
/* Inside an open 2D layer: draws the pictures so far, so that what the
 * back end draws next (b64_gpu_tint) lies over them. */
void b64_draw2d_flush(void);
/* The 2D layer (eng_rotatesprite) is open between these two, inside the
 * overlay hook: horizon_q8 as given to it, clock for tile animation. */
void b64_draw2d_begin(int32_t horizon_q8, int32_t clock);
/* Inside an open 2D layer: what follows is drawn in view `index` of a
 * frame of `count` views (b64_render_viewport; count 1: the whole screen,
 * as after begin), in that view's 2D space (b64/eng.h eng_rotatesprite). */
void b64_draw2d_view(uint32_t count, uint32_t index);
void b64_draw2d_end(void);
/* A frame with no world (front-end screens with no map, loading screens):
 * cleared to black, then `draw` (NULL for none) inside the 2D layer with
 * the horizon at the middle row; the tile cache's frame counter advances
 * as for b64_render_frame. Needs a bound tile set. */
void b64_render_frame_2d(int32_t clock, void (*draw)(void), b64_gpu_counts_t *counts);
#endif
