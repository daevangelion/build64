/* SPDX-License-Identifier: MIT */
/* Diagnostic host builds (make B64_RACECHECK=1): on the cart the RDP and the
 * RSP read a frame's texels, palettes and lists from RDRAM after the CPU has
 * queued the draws that name them, until b64_gpu_frame_end has waited for
 * them. A write into such memory between the frame's begin and end (a cart
 * read, a palette made, a list decoded) is a race that ares hides (its RDP
 * draws as the commands arrive). The host back end keeps the ranges the
 * frame's draws named (plat/host/gpu.c) and reports every such write. */
#ifndef B64_ENGINE_CORE_RACE_H
#define B64_ENGINE_CORE_RACE_H
#include <stdint.h>
#if defined(B64_RACECHECK) && defined(B64_HOST)
void b64_race_write(const void *p,uint32_t bytes,const char *what);
#define B64_RACE_WRITE(p,n,w) b64_race_write((p),(n),(w))
#else
#define B64_RACE_WRITE(p,n,w) ((void)0)
#endif
#endif
