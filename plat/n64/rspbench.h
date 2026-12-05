/* SPDX-License-Identifier: MIT */
/* Test builds only (architecture D25, gate 1): what the resident hook of
 * plat/n64/rspbench-hook.c shares with the bench, code unit `rspbench`
 * (plat/n64/rspbench.c). */
#ifndef B64_PLAT_N64_RSPBENCH_H
#define B64_PLAT_N64_RSPBENCH_H
#include <stdint.h>
#include "b64/gpu.h"
/* The measured frame's horizon (quarter pixels), its number, whether the
 * bench runs (the hook then ignores the batches), and the pixels,
 * polygons and vertices of the frame's own batches. */
extern int32_t rspbench_horizon_q2;
extern uint32_t rspbench_frame, rspbench_running, rspbench_today_polys, rspbench_today_verts;
extern float rspbench_today_px;
/* Screen pixels of a polygon (x, y in pixels) clipped to the screen, and of
 * a view-space polygon in front of the near plane. */
float rspbench_area(const float *x, const float *y, int n);
float rspbench_view_area(const b64_gpu_vertex_t *v, int n);
#endif
