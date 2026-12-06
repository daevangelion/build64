/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc). The platform
 * interface: plat/n64 and plat/host each implement all of it. */
#ifndef B64_SYS_H
#define B64_SYS_H
#include <stdint.h>
#include <stddef.h>
#include "b64/limits.h"
#include "b64/eng.h"
typedef struct { uint16_t buttons; int8_t x, y; } b64_pad_t;
void sys_log_write(const char *s, uint32_t n);
void sys_cache_writeback(void *p, uint32_t n);
void sys_memory_boot(void);
void sys_memory_report(void);
void sys_heap_freeze(void);
void sys_heap_check(void);
void sys_heap_report(void);
void sys_test_probe(unsigned probe);
uint32_t sys_io_frame_us(void);
void sys_io_frame_begin(void);
/* Host: cumulative model cost. Cart: completed engine/io enqueue-to-observed-
 * completion emulated microseconds, including queue/poll delay. Never resets. */
uint64_t sys_io_total_us(void);
void sys_code_init(void);
const void *sys_code_find(const char *name,uint32_t *pages);
void sys_code_load(const void *unit,void *const *frames,uint32_t count);
void sys_code_unload(const void *unit);
unsigned sys_code_wired(void);
unsigned sys_code_entries(void);
void sys_code_probe(const void *unit,int loaded);
void sys_code_before_call(const void *unit);
int sys_code_context_ok(void);
#ifdef B64_HOST
/* code_aside's check (host only, plat/host/sys.c): fatal when a word of
 * resident data (the image's data and bss, the carved pools) points into
 * the unit's code or read-only data, which the step-aside unloads; the
 * skip_bytes at `skip` (engine/code's dispatch table) are left out. The
 * cart has no such check: it runs what the host proved. */
void sys_code_aside_check(const void *unit,const void *skip,uint32_t skip_bytes);
#endif
/* Pad `port` (0..3) for the tick being run, due at b64_tick_due_us
 * (engine/core/frame.h; reads in tick order): the latest sample taken by
 * then, with the buttons held in any sample since the previous read (a tap
 * shorter than a frame still reaches a tick). Cart: sys_pad_boot samples
 * all four ports at every vertical blank into a ring of about 260 ms, each
 * port read with its own cursor; host: no pad. */
void sys_pad_boot(void);
void sys_pad_read(unsigned port, b64_pad_t *pad);
/* Bit k: a controller in port k at the last vertical blank. Host: 0. */
uint32_t sys_pad_connected(void);
#if B64_PC
#include "b64/game.h"
/* PC only (plat/sdl/input.c): what a pad cannot carry, added to port
 * `port`'s game input of the tick after the pad's mapping (b64_input_game)
 * and the turn and look options: the mouse's turn and look, a game
 * controller's strafe stick, the number keys' weapons. Called only where
 * the pad came from sys_pad_read (never for scripted pads). */
void sys_pad_game(unsigned port, game_input_t *in);
#endif
/* The cart as one byte range addressed by ROM offset. Cart: the ROM's own
 * content extent, bound once at boot with no file system or heap work.
 * Host: the ROM file named on the command line. 0 when there is none. */
uint32_t sys_cart_size(void);
/* The custom-map slot (docs/specs/net-custommaps.md 4): ROM offset of the
 * cart memory from the end of the ROM image (64 KiB aligned) to the SC64's
 * save area at 0x03FE0000 (the IS-Viewer follows at 0x03FF0000); *bytes its
 * size. Reads there are allowed (sys_read_start); the bridge writes it.
 * Host: memory behind the ROM file (plat/host/sys.c host_slot_write). */
#define B64_SLOT_END 0x03FE0000u
uint32_t sys_slot(uint32_t *bytes);
/* A read launches a single piece of at most B64_IO_PIECE bytes by one PI DMA
 * (host: a modelled read charged at 195 microseconds per KiB). Poll publishes
 * its completion: 0 pending, 1 done, -1 failed. */
int sys_read_start(void *dst, uint32_t offset, uint32_t bytes);
int sys_read_poll(void);
void sys_present(const uint16_t *pixels);
/* Architecture D27: the screen's modes, 0 320x240, 1 640x240, 2 640x400
 * interlaced (stretched to the 4:3 picture: Blood's 320x200 at 2x); the
 * engine draws in 320x240 pixels in each (the back end scales; the 2D
 * layer's grid, b64_gpu_rows2d). The cart with an Expansion Pak offers 3;
 * a platform without these functions, or the cart without the Pak, only
 * mode 0. set: between frames; a mode not offered is mode 0. edge_x and
 * edge_y 0..6 are SCREEN EDGE X and Y (include/b64/ui.h): the whole
 * picture shown smaller inside the screen, edge_x/60 of its width off the
 * left and the right, edge_y/60 of its height off the top and the bottom
 * (docs/design/render.md 6.3); the pictures drawn do not change. */
unsigned sys_display_modes(void) __attribute__((weak));
void sys_display_set(unsigned mode, unsigned edge_x, unsigned edge_y) __attribute__((weak));
/* 0 captured, 1 no presented/capturable frame, -1 capture failure. */
int sys_shot(const char *path);
/* One picture of a series (the poses of a map scene), same results. Host:
 * PATH-NN.ppm beside the --shot path; cart: the harness's next screenshot. */
int sys_shot_index(unsigned index);
void sys_quit(int status) __attribute__((noreturn));
/* Microseconds modulo 2^32. Compare ONLY unsigned elapsed differences, with
 * intervals shorter than 2^32 us; never order absolute timestamps. This
 * contract applies equally to frame, I/O, render and audio timing. */
uint32_t sys_time_us(void);
/* Short, single-frame profiling only: subtract uint32 raw ticks, aggregate in
 * raw units, then convert once. Native CP0 Count wraps in about 91 s and
 * ignores the test clock rebase; host raw units are modelled microseconds.
 * These are not absolute timestamps or gameplay/deadline clocks. */
uint32_t sys_profile_ticks(void);
uint32_t sys_profile_us(uint32_t elapsed);
/* Test-build-only rebase: leave raw/model time and 64-bit I/O totals alone. */
void sys_test_clock_rebase(uint32_t target);
#endif
