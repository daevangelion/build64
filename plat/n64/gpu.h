/* SPDX-License-Identifier: MIT */
/* Cart back end internals shared with plat/n64/rsp_gpu.S's commands and
 * with the scene-test checks (plat/n64/gpu-check.c, plat/n64/rsp-race.c). */
#ifndef B64_PLAT_N64_GPU_H
#define B64_PLAT_N64_GPU_H
#include <stdint.h>
/* rsp_gpu.S's commands (CLOCK: B64_RSP_CLOCK builds only) and its batch
 * buffer (IN_BYTES). POLYS and CHECK take the horizon in the low 16 bits
 * of their last word, the screen scale at bits 16 (640 wide) and 17 (400
 * rows). */
enum { B64_RSP_GPU_INIT, B64_RSP_GPU_POLYS, B64_RSP_GPU_CHECK, B64_RSP_GPU_CLOCK, B64_RSP_GPU_BATCH = 1024 };
/* The overlay's id (rspq_overlay_register). */
extern uint32_t b64_gpu_overlay;
/* Architecture D27, the Expansion Pak's display modes, the frame's screen
 * against the engine's 320x240 as b64_gpu_frame_begin found it: 1 on a
 * 640-wide screen (x doubled); v engine rows (a position or a length, any
 * fixed point) in its rows: v, or on the 400-row screen 5v/3 to the
 * nearest. b64_gpu_async: 1 when frames end without waiting for the RDP
 * (the Pak's three buffers, b64_gpu_finish). */
int b64_gpu_wide(void);
int32_t b64_gpu_rows(int32_t v);
extern int b64_gpu_async;
/* Test builds' probe: called with every batch just before it is queued
 * (written back to RDRAM), and with bytes 0 at the end of a frame. NULL in
 * every build without the check source. */
extern void (*b64_gpu_batch_hook)(const void *batch, uint32_t bytes, int32_t horizon_q2);
/* rspq_wait that re-flushes an RSP stranded halted with SIG_MORE set
 * (gpu.c); its wait for one flushed syncpoint and a halted RSP; how many
 * times they (or the batch ring's wait) flushed again. */
void b64_gpu_rsp_wait(void);
void b64_gpu_rsp_sync(int sync);   /* sync: an rspq_syncpoint_t (int) */
extern uint32_t b64_gpu_rsp_kicks;
#endif
