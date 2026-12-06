/* SPDX-License-Identifier: MIT */
/* Scene-test source of test/scenes/sw-tvcam-bullet.route: the cost of a TV
 * camera's tile view (docs/specs/sw-view.md 5.4) on a frame. Not part of
 * any normal build:
 *
 *   B64_PACK=<Shadow Warrior pack holding $bullet> B64_TILE_VIEWS=1
 *   B64_SCENE_TEST_SOURCES=engine/test/scene-tvcam.c test/run/scene.sh
 *     --ares test/scenes/sw-tvcam-bullet.route
 *
 * Both poses are the same camera; pose 0 draws the frame alone, pose 1
 * also draws `$BULLET`'s TV camera 122 into tile 3831 at 64 x 64 in every
 * frame (the game's own rule draws it at most every 16th frame). The
 * camera is the picture fixture's (pic/bullet/tvcam: its position, sector
 * and angle; horiz from its `zvel`). Compare the poses' frame_us. */
/* The tile views are compiled only with B64_TILE_VIEWS=1 (make variable;
 * off in every build since no game uses them). */
#include <string.h>
#include "b64/game.h"
#if !B64_TILE_VIEWS
#error "scene-tvcam.c: build with B64_TILE_VIEWS=1"
#endif
const game_view_t *b64_scene_test_view(uint32_t pose);
const game_view_t *b64_scene_test_view(uint32_t pose)
{
 static game_view_t v;
 memset(&v,0,sizeof(v));
 if(pose==1) {
  v.tile_count=1;
  v.tiles[0].tile=3831; v.tiles[0].x=-57792; v.tiles[0].y=40000; v.tiles[0].z=9216;
  v.tiles[0].ang_q16=696<<16; v.tiles[0].horiz_q16=150<<16; v.tiles[0].sect=400;
 }
 return &v;
}
