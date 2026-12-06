/* SPDX-License-Identifier: MIT */
#ifndef B64_CUT_CUT_H
#define B64_CUT_CUT_H
#include <stdint.h>
/* Scene drivers only (engine/cut/scene-*.c): the CRC-32 of the picture
 * decoded last and its palette (big-endian words: the same on host and
 * cart; 0 when none plays), and the clock (1/120 s units since the
 * start). */
uint32_t b64_cut_test_crc(void);
uint32_t b64_cut_test_clock(void);
#endif
