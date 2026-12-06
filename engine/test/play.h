/* SPDX-License-Identifier: MIT */
#ifndef B64_TEST_PLAY_H
#define B64_TEST_PLAY_H
#include <stdint.h>
#include "b64/route.h"
#include "b64/game.h"
#include "b64/net.h"
/* The play loop's parts (engine/test/trace.c), for a front-end scene
 * (engine/ui/ui.c) that runs them itself. A trace or play scene uses them
 * through b64_trace_begin / b64_trace_tick / b64_trace_draw. */
/* Loading state: check the build links the route's game, boot the game
 * resources and the game (game_init); a play scene also installs the
 * render hooks. No map is loaded. */
void b64_play_boot(const b64_route_t *route);
/* Loading state: load map `name` (the pack's name), bind it for drawing,
 * start it in the game (game_map_start). The frame loop's clock starts
 * again after it (B64_SCENE_RESTART). */
void b64_play_load(const char *name);
/* Loading state, play scenes: read the tiles the game's current view draws
 * into the tile cache now (b64_render_warm), as b64_play_load does for the
 * start view; for the view a loaded save or a save's restore gives, once
 * the tile cache is back from the save code. Engine I/O idle. */
void b64_play_warm(void);
/* The map last loaded by b64_play_load. */
const char *b64_play_map(void);
/* One game tick: input[i] is player i's, `count` the game's players. */
void b64_play_tick(const game_input_t *input, int32_t count);
/* Loading state: start a local match (game_new_match): from now on the
 * game has match->players players and each drawn frame shows that many
 * views (b64_render_views). A scene's route match does this at boot; a
 * GAME_STOP_MATCH_END in a scene starts the same match again on the map
 * the game names. */
void b64_play_match(const game_match_t *match);
/* Back to a single player's game and frame (after a match). */
void b64_play_single(void);
/* The match b64_play_match last started, NULL in single player. */
const game_match_t *b64_play_current_match(void);
/* The game's players (1 in single player). */
int32_t b64_play_player_count(void);
/* The game's stop after its tick (game_stop_info); returns its reason. */
int32_t b64_play_stop(game_stop_t *stop);
/* Carry a stop out: load the map it names (RESTART: the current one,
 * EPISODE_END: `first`) and start it. Logs the trace's lines. */
void b64_play_carry(const game_stop_t *stop, const char *first, uint32_t tick);
/* Log `tick N HASH` of the game's state hash. */
void b64_play_hash(uint32_t tick);
/* Draw the frame of the game's camera, the game's 2D layer (HUD, weapon,
 * overlays) and the message lines when `game_2d`, then `ui` (NULL for
 * none) inside the same 2D layer. Reads the game's state, never changes
 * it. */
void b64_play_draw(uint32_t tick, void (*ui)(void), int game_2d);
#if B64_SW
/* The frames b64_play_draw draws from now on go towards black: black at
 * `alpha` (0 none .. 255 black) over the whole view, over the game's own
 * tint (a level end's fade before a cutscene, engine/ui/ui.c). */
void b64_play_fade(uint32_t alpha);
#endif
/* The play loops so far (docs/architecture.md 4.2, D22) as one log line,
 * flushed: `play-loops: loops= over_target= over_limit= mean_us= worst_us=
 * worst_at= worst_ticks= worst_tick_us= worst_draw_us= tick_worst_us=
 * tick_worst_at= draw_worst_us= draw_worst_at= loads= dropped=
 * batches=1,2,3,4`. A loop is the game ticks run since the last frame and
 * that frame (b64_play_draw); its tick time runs from the entry of its
 * first game_tick to the start of the frame, less state hashing; over_* count
 * loops over 33,333 and 50,000 us; loads, loops with a map load (not
 * timed); dropped, the ticks the real-time loop dropped between game ticks
 * (D22); batches, the loops that ran 1..4 game ticks. */
void b64_play_loops(void);
/* The frame loop's render of a play scene (engine/core/frame.h
 * b64_scene_draw) after the ticks it ran, the last being `tick`: its
 * picture when the tick asked for one, the scene's summary on its last. */
void b64_trace_draw(const b64_route_t *route, uint32_t tick);
void b64_front_draw(const b64_route_t *route, uint32_t tick);
/* Online play as a QW client (docs/design/net-qw.md 9.2), for the PC and
 * N64 loops and the host test client. begin: boot the game resources and
 * game_init if no scene did, then b64_qw_client_start (0 started, -1 no
 * link); the join advances in receive. tick: one client tick
 * (b64_qw_client_cmd). receive: b64_net_pump, b64_qw_client_receive, and
 * the map load the server names (bound for drawing, the thin map start);
 * every loop pass, never inside a draw. draw: the local player's view at
 * the render time (frac_q16: the PC's fraction of a tick, 0 on the N64)
 * with the game's 2D layer, the messages (the "CONNECTION PROBLEM" line
 * while interrupted) and `ui`; until the join is installed a frame of `ui`
 * alone. end: b64_qw_client_stop (BYE), then the game back in local mode
 * (b64_qw_local: the link closed, the row reset, the game's local state,
 * unit net unloaded); call it with the menu units off, after every
 * online session, also one whose begin failed. */
int b64_play_online_begin(const b64_qw_join_t *join);
void b64_play_online_tick(const game_input_t *in);
/* before_load (or NULL): called before the server's map loads, so that
 * the caller's own units (the front end's menus) leave their frames to the
 * map's closure (the net unit stays). */
void b64_play_online_receive(void (*before_load)(void));
void b64_play_online_draw(uint32_t tick, int32_t frac_q16, void (*ui)(void));
void b64_play_online_end(void);
#endif
