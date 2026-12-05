/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): b64_play_boot's checks
 * (engine/test/trace.c) that the build links the route's game with the
 * entry points the scene needs, run once at boot. The game's entry points
 * are weak, as in trace.c. */
#include <string.h>
#include "b64/route.h"
#include "b64/game.h"
#include "engine/core/sys.h"
#include "engine/code/boot.h"
#include "game_select.h" /* B64_GAME_NAME: the game this build links (make B64_GAME) */
extern void game_init(void) __attribute__((weak));
extern void game_session(int32_t skill,uint32_t flags) __attribute__((weak));
extern void game_map_start(const game_map_t *map) __attribute__((weak));
extern void game_tick(const game_input_t *input,int32_t count) __attribute__((weak));
extern uint64_t game_state_hash(void) __attribute__((weak));
extern void game_stop_info(game_stop_t *out) __attribute__((weak));
extern void game_view(int32_t player,int32_t layout,game_view_t *out) __attribute__((weak));
extern int32_t game_view_sprites(spritetype *tsprite,int32_t count,int32_t capacity,const game_view_t *view) __attribute__((weak));
extern void game_draw_2d(const game_view_t *view) __attribute__((weak));
void init_play_check(void)
{
 const b64_route_t *route=init_route_call.route;
 if(!B64_GAME_NAME[0] || !game_init || !game_map_start || !game_tick || !game_state_hash || !game_stop_info ||
    (route->play && (!game_view || !game_view_sprites || !game_draw_2d)))
  sys_error("trace: scene needs the game %s and this build links no game (make B64_GAME=%s)",route->game,route->game);
 if(strcmp(route->game,B64_GAME_NAME))
  sys_error("trace: scene needs the game %s and this build links the game %s",route->game,B64_GAME_NAME);
 if(route->session && !game_session)
  sys_error("trace: scene needs the game %s's session settings and this build's game has no game_session",route->game);
}
