/* SPDX-License-Identifier: MIT */
/* Architecture D27: the Expansion Pak's display modes, changed by the
 * front end's RESOLUTION option (engine/core/sys.h sys_display_set). Code
 * unit `front` (engine/code/units.def): its only callers are the front
 * end's own code. The buffers are plat/n64/surfaces.c's. */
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
/* Between frames: the frame in flight finished, then the SDK shows the
 * frames queued before the change in the old mode and the next in the new
 * (display_change). The GPU's scale follows the next frame's surface
 * (plat/n64/gpu.c). */
void sys_display_set(unsigned mode)
{
 if(mode>=sys_display_modes())mode=0;
 if((uint32_t)modes[mode].width==display_get_width() && (uint32_t)modes[mode].height==display_get_height())return;
 if(b64_gpu_in_frame())sys_error("display: mode change inside a frame");
 b64_gpu_finish();
 display_change(modes[mode],DEPTH_16_BPP,3,GAMMA_NONE,FILTERS_DISABLED);
 log_printf("display: mode=%u %ldx%ld%s\n",mode,(long)modes[mode].width,(long)modes[mode].height,mode==2u ? " interlaced" : "");
}
