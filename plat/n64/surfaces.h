/* SPDX-License-Identifier: MIT */
/* The cart's display (plat/n64/surfaces.c): the stock frame and Z buffers,
 * or with an Expansion Pak its display modes (architecture D27). */
#ifndef B64_PLAT_N64_SURFACES_H
#define B64_PLAT_N64_SURFACES_H
#include <stdint.h>
#include <libdragon.h>
#define SYS_DISPLAY_MODES 3u
/* The Pak's frame buffers (each 640x400x16 bits, the largest mode's; the
 * first here). */
#define PAK_FB_BYTES (640u*400u*2u)
#define PAK_FB0 0x80480000u
/* 1 when the display is in the Pak (three buffers, every mode). */
extern int sys_display_pak;
/* SCREEN EDGE's VI borders (plat/n64/display.c sets them; every frame's
 * presentation, plat/n64/sys.c, keeps them on the VI). */
extern vi_borders_t sys_display_borders;
void sys_display_boot(void);
/* A Pak-only pool table's PAK rows (include/b64/mem.h B64_PAK_BYTES),
 * carved in the Pak's RDRAM the display leaves; without a Pak, the stop. */
void sys_memory_boot_pak(void);
#endif
