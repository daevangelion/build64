/* SPDX-License-Identifier: MIT */
/* Scene-test source: the save medium at a FlashRAM's speed
 * (engine/save/medium.h sys_save_test_busy_us). ares finishes an erase or
 * a page program at the next status read and the host file at once; a
 * cartridge does not. The times are the SummerCart64's FlashRAM emulation
 * (firmware sw/controller/src/flashram.c: FLASHRAM_ERASE_TIMING_MS 200,
 * FLASHRAM_WRITE_TIMING_MS 3), the flashcart of the M64 runs. Not part of
 * any normal build:
 *
 *   B64_SCENE_TEST_SOURCES=engine/test/save-slow.c test/run/scene.sh ... */
#include "engine/save/medium.h"
uint32_t sys_save_test_busy_us(int erase) { return erase ? 200000u : 3000u; }
