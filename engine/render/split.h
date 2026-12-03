/* SPDX-License-Identifier: MIT */
/* Code unit `split` (docs/architecture.md D23, engine/code/units.def): the
 * code only a local match runs. Loaded by b64_play_match (engine/test/
 * trace.c) before the match's map starts, so every map start's closure
 * counts its frames, and unloaded by b64_play_single. Its entry
 * b64_unit_split takes a pointer to one of these, `op` first. */
#ifndef B64_RENDER_SPLIT_H
#define B64_RENDER_SPLIT_H
#include <stdint.h>
#include "b64/render.h"
#include "b64/route.h"
#include "b64/game.h"
#include "b64/in.h"
enum {
 SPLIT_FRAME,   /* b64_render_views: a frame of `count` views (engine/render/views.c) */
 SPLIT_SINGLE,  /* single-view frames follow: the governor of one view */
 SPLIT_MATCH,   /* b64_play_match: the match checked, logged and given to the game (engine/test/split.c) */
 SPLIT_PADS,    /* the front end's match tick: every player's pad (engine/ui/split.c) */
 SPLIT_ROUTE    /* a scene's match block checked, its match out (engine/test/split.c) */
};
typedef struct { uint32_t op; const b64_view_t *views; uint32_t count; b64_render_stats_t *stats; } split_frame_t;
typedef struct { uint32_t op; const game_match_t *match; } split_match_t;
/* SPLIT_ROUTE: 0 and *match filled (players 0 in a front-end scene), -1
 * when the route's match block's values are refused (include/b64/route.h). */
typedef struct { uint32_t op; const b64_route_t *route; game_match_t *match; } split_route_t;
/* The front end's per-player pad state in a match (resident, engine/ui/ui.c):
 * the buttons of the last tick, the buttons held since play started (they
 * reach the game once let go), the game's held buttons; `fresh`: play has
 * just started, every button then held is latched. */
typedef struct {
 uint16_t held[GAME_PLAYERS_MAX], latched[GAME_PLAYERS_MAX], game[GAME_PLAYERS_MAX];
 uint8_t fresh;
} split_pad_state_t;
/* SPLIT_PADS, one game tick of a match in play: pad 0 as the front end read
 * it (`pad0`), the others read here (the route's events in a scripted
 * scene, else the controllers). Out: `paused` the player whose START went
 * down (lowest first; -1 none) with `pad` that player's pad, else `in`
 * every player's game input (the front end's options applied). */
typedef struct {
 uint32_t op;
 const b64_route_t *route;
 split_pad_state_t *state;
 int32_t players;
 uint32_t game_tick;
 b64_input_t pad0, pad;
 int32_t paused;
 game_input_t in[GAME_PLAYERS_MAX];
} split_pads_t;
uint32_t split_frame(const split_frame_t *a);
void split_single(void);
void split_match(const split_match_t *a);
void split_pads(split_pads_t *a);
int split_route(const b64_route_t *route, game_match_t *out);
#endif
