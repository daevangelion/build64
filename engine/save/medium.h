/* SPDX-License-Identifier: MIT */
#ifndef B64_SAVE_MEDIUM_H
#define B64_SAVE_MEDIUM_H
#include <stdint.h>
/* The save medium (docs/formats/n64-save.md section 1): an array of
 * `sectors` erase sectors of `sector_bytes`, programmed in pages of
 * `page_bytes`, with flash semantics: erase sets a sector to 0xFF, a page
 * program can only clear bits (new = old AND data). Cart: the FlashRAM
 * (plat/n64/save.c); host: a file with the same geometry and semantics
 * (plat/host/save.c), written through on every operation so a killed
 * process leaves what a power cut would. Part of code unit `save`. */
typedef struct { uint32_t sectors, sector_bytes, page_bytes; } b64_medium_t;
/* Probe; 0 and *out filled when a medium is present, -1 otherwise. */
int sys_save_init(b64_medium_t *out);
/* Synchronous read: dst 16-byte aligned, offset and bytes even, within the
 * medium, no operation in flight. 0 ok, -1 refused. */
int sys_save_read(uint32_t offset, void *dst, uint32_t bytes);
/* Start erasing one sector, or programming one page from src (16-byte
 * aligned, page_bytes long); only when sys_save_poll() is 0. 0 started,
 * -1 refused. */
int sys_save_erase(uint32_t sector);
int sys_save_program(uint32_t page, const void *src);
/* The operation in flight: 1 busy, 0 finished and succeeded (or none),
 * -1 finished and failed. */
int sys_save_poll(void);
/* Test scenes only (a scene-test source, B64_SCENE_TEST_SOURCES=
 * engine/test/save-slow.c): when linked, every erase (erase 1) or page
 * program (erase 0) the medium starts reports busy for at least this many
 * microseconds, a real chip's timing on media that finish at once (ares,
 * the host file), and the medium refuses a new operation while one is
 * busy. Never linked in a normal build. */
uint32_t sys_save_test_busy_us(int erase) __attribute__((weak));
#endif
