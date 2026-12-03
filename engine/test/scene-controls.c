/* SPDX-License-Identifier: MIT */
/* Scene-test source of test/scenes/controls-e1m1.route: what the pad did to
 * the player's eye and to E1M1's cemetery gate, as log lines. Not part of
 * any normal build:
 *
 *   B64_GAME=blood B64_PACK=<pack with E1M1 and sound>
 *   B64_SCENE_TEST_SOURCES=engine/test/scene-controls.c test/run/scene.sh
 *     --checks test/run/controls-checks.py test/scenes/controls-e1m1.route
 *
 * Called at every audio tick (engine/snd/snd_sys.h b64_snd_scene), after
 * the game's tick; it only reads. The gate is the first door on E1M1's way
 * from the grave: sector 26 (Blood sector type 617, triggered by a push on
 * its wall; docs/formats/src-map.md section 11), whose walls the game turns
 * when it opens, so its first wall's first point (wall 196, at -520,29433
 * in the map file) moves. Lines, T the game tick just run:
 *   controls: tick=T eye=X,Y,Z ang=A horiz=H sect=S   the game's camera
 *                       (game_view), every 10 ticks and when Z changes
 *   controls: tick=T gate=X,Y                         first, then when the
 *                                                     point moves */
#include "b64/build.h"
#include "b64/game.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
extern void game_view(int32_t player,int32_t layout,game_view_t *out) __attribute__((weak));
#define GATE_WALL 196
static int32_t eye_z,gate_x,gate_y;
static int started;
void b64_snd_scene(uint32_t tick)
{
 game_view_t v; int32_t x,y;
 if(!game_view || numwalls<=GATE_WALL)return;
 game_view(0,GAME_LAYOUT_FULL,&v);
 x=wall[GATE_WALL].x; y=wall[GATE_WALL].y;
 if(!started || v.z!=eye_z || tick%10u==0)
  log_printf("controls: tick=%lu eye=%ld,%ld,%ld ang=%ld horiz=%ld sect=%ld\n",(unsigned long)tick,(long)v.x,(long)v.y,(long)v.z,
             (long)(v.ang_q16>>16),(long)(v.horiz_q16>>16),(long)v.sect);
 if(!started || x!=gate_x || y!=gate_y)log_printf("controls: tick=%lu gate=%ld,%ld\n",(unsigned long)tick,(long)x,(long)y);
 started=1; eye_z=v.z; gate_x=x; gate_y=y;
}
void b64_snd_scene_report(void) { }
