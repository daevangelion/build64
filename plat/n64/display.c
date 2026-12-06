/* SPDX-License-Identifier: MIT */
/* Architecture D27: the Expansion Pak's display modes, changed by the
 * front end's RESOLUTION option, and on every cart the picture's size on
 * the television, the SCREEN EDGE option (engine/core/sys.h
 * sys_display_set). Code unit `front` (engine/code/units.def): its only
 * callers are the front end's own code. The buffers are
 * plat/n64/surfaces.c's. */
#include <libdragon.h>
#include "b64/gpu.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "plat/n64/surfaces.h"
/* 640x400: Blood's 320x200 doubled, interlaced, and stretched by the VI
 * to the whole 4:3 picture (no aspect ratio given: the SDK's 4:3; each
 * field 240 lines at a Y scale of 400/240, the second field's lines 5/6
 * of a row below the first's, so 480 lines show the 400 rows and a pixel
 * is 1.2 lines high).
 * Both fields of a picture shown before the next (INTERLACE_FULL; the
 * SDK's VI code moves the odd field's origin, vi.c). */
static const resolution_t modes[SYS_DISPLAY_MODES]={
 {.width=320,.height=240,.interlaced=INTERLACE_OFF},
 {.width=640,.height=240,.interlaced=INTERLACE_OFF},
 {.width=640,.height=400,.interlaced=INTERLACE_FULL}
};
static unsigned shown_x,shown_y;
/* SCREEN EDGE X and Y: the VI's output area shrinks inside its 640x480
 * virtual display (640x576 on PAL) by edge_x/60 of its width on the left
 * and the right and edge_y/60 of its height at the top and the bottom,
 * whole dots (vi_set_borders); at equal steps 4:3 to within 0.25%, step
 * 6 leaving 10% each side, the picture 512x384 of 640x480 dots on NTSC.
 * The whole frame buffer (3D view, 2D layer, menus) lands inside, the
 * rest of the screen black, which a CRT's overscan hides. With borders
 * the VI resamples bilinearly (FILTERS_RESAMPLE: point sampling at those
 * fractional scales repeats every few rows and columns, uneven lines;
 * unfiltered, the SDK's 320-wide workaround forces X scale 0x201, which
 * would not shrink at all); the VI's own work, the frame buffer and the
 * RDP and CPU untouched. 0, 0 is the full area, unfiltered as before.
 * A mode or filter change goes through display_change (between frames:
 * the frame in flight finished, then the SDK shows the frames queued
 * before the change as they were and the next with the new settings; its
 * own borders none); the borders are sys_display_borders, which the
 * frame's presentation keeps on the VI (plat/n64/sys.c sys_gpu_present),
 * so they hold whenever the change applies. The GPU's scale follows the
 * next frame's surface (plat/n64/gpu.c). */
void sys_display_set(unsigned mode,unsigned edge_x,unsigned edge_y)
{
 const vi_timing_preset_t *p=get_tv_type()==TV_PAL ? &VI_TIMING_PAL : get_tv_type()==TV_MPAL ? &VI_TIMING_MPAL : &VI_TIMING_NTSC;
 int same;
 if(mode>=sys_display_modes())mode=0;
 same=(uint32_t)modes[mode].width==display_get_width() && (uint32_t)modes[mode].height==display_get_height();
 if(same && edge_x==shown_x && edge_y==shown_y)return;
 if(b64_gpu_in_frame())sys_error("display: mode change inside a frame");
 b64_gpu_finish();
 sys_display_borders.left=sys_display_borders.right=(int16_t)((uint32_t)p->display.width*edge_x/60u);
 sys_display_borders.up=sys_display_borders.down=(int16_t)((uint32_t)p->display.height*edge_y/60u);
 if(!same || !(edge_x|edge_y)!=!(shown_x|shown_y))
  display_change(modes[mode],DEPTH_16_BPP,2u+(unsigned)sys_display_pak,GAMMA_NONE,
                 edge_x|edge_y ? FILTERS_RESAMPLE : FILTERS_DISABLED);
 vi_set_borders(sys_display_borders);
 shown_x=edge_x; shown_y=edge_y;
 log_printf("display: mode=%u %ldx%ld%s edge=%u,%u borders=%d,%d\n",mode,(long)modes[mode].width,
            (long)modes[mode].height,mode==2u ? " interlaced" : "",edge_x,edge_y,sys_display_borders.left,
            sys_display_borders.up);
}
