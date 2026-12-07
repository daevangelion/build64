/* SPDX-License-Identifier: MIT */
/* Scene test, linked only via B64_SCENE_TEST_SOURCES. Draws the real marked
 * sprite over known white and black patches in each viewport. */
#include "b64/eng.h"
#include "b64/game.h"
#include "b64/gpu.h"
#include "b64/render.h"
#include "b64/ui.h"

void b64_test_crosshair(const game_view_t *v,uint32_t tick);
void b64_test_crosshair(const game_view_t *v,uint32_t tick)
{
 static const uint8_t white[4]={255,255,255,255},black[4]={0,0,0,255};
 unsigned style=tick<40 ? tick/10 : 3, size=tick<40 ? 0 : tick<50 ? 1 : 2;
 int split=v->layout!=GAME_LAYOUT_FULL,quarter=v->layout==GAME_LAYOUT_QUARTER;
 int32_t vx=quarter ? 160*(v->player&1) : 0;
 int32_t vy=split ? 120*(quarter ? v->player/2 : v->player) : 0;
 int32_t zoom=split ? 32768 : 65536, xmax=quarter ? 159 : 319;
 int32_t y=split ? 45 : 95, py=vy+y*6/5;
 b64_ui.options.crosshair=(uint8_t)style;
 b64_ui.options.crosshair_size=(uint8_t)size;
 b64_draw2d_flush();
 b64_gpu_tint(white,vx+16,py-16,vx+48,py+16);
 b64_gpu_tint(black,vx+56,py-16,vx+88,py+16);
 if(style>=2)b64_gpu_tint(black,vx+96,py-16,vx+128,py+16);
 if(!style)return;
 eng_rotatesprite(ENG_2D_VIEW|ENG_2D_BLEND50,32<<16,y<<16,zoom,0,2319,0,0,2,0,0,xmax,split ? 99 : 199);
 eng_rotatesprite(ENG_2D_VIEW|ENG_2D_BLEND50,72<<16,y<<16,zoom,0,2319,0,0,2,0,0,xmax,split ? 99 : 199);
 /* A separate corner-placed mark deliberately crosses the viewport's
  * right clip (black patch), even with a wide display or nonzero inset. */
 b64_draw2d_flush();
 b64_gpu_tint(black,vx+xmax-12,py-16,vx+xmax+1,py+16);
 eng_rotatesprite(ENG_2D_HUD_CENTRE|ENG_2D_BLEND50,(xmax-2)<<16,(py-vy-(split ? 10 : 20))<<16,
                  zoom,0,2319,0,0,16,0,0,xmax,split ? 99 : 199);
 /* This untagged rectangle is still red and does not grow. */
 if(style>=2)eng_rotatesprite(ENG_2D_VIEW,112<<16,y<<16,zoom,0,2319,0,0,2,0,0,xmax,split ? 99 : 199);
}
