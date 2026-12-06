/* SPDX-License-Identifier: MIT */
/* The frame loop's interface (plat/n64/main.c, plat/host/main.c). The
 * pacer replaces tr64 fee7054's one-tick-per-frame b64_frame_due. */
#ifndef B64_FRAME_H
#define B64_FRAME_H
#include <stdint.h>
#include "b64/limits.h"
#define B64_FRAME_US (1000000u/B64_TICK_HZ)
/* The most game ticks one loop runs before its render. */
#define B64_PACE_BATCH 4u
/* The ticks of one loop end within this much time: another tick starts
 * only if it would end by then, judged by the last tick's length (the
 * first always runs). It is the cart's audio output queue, 2 premix and 2
 * AI buffers of 224 frames at 11,025 Hz (plat/n64/snd.c): the render pumps
 * it hundreds of times, and between ticks b64_pace_serve does. */
#define B64_PACE_BUSY_US 81000u
/* b64_pace_serve's bound: about four 4 KiB cart reads. */
#define B64_PACE_SERVE_US 4000u
/* Game time is real time: a tick is due every B64_FRAME_US from the
 * scene's start, and each loop runs the ticks due (at most the scene's
 * batch, oldest first), then renders once. Ticks owed beyond a batch are
 * dropped and counted, so a stall never spirals: a loop slower than the
 * batch slows the game instead. The record (ticks, frames, dropped, the
 * loops cut short by B64_PACE_BUSY_US, the mean tick and frame cost,
 * latency) is logged as `pace:` lines every second of game time and at
 * the scene's end. Times are sys_time_us values: only unsigned
 * differences. */
typedef struct {
 uint32_t next;       /* when the next tick is due */
 uint32_t last_due;   /* the due time of the last tick run */
 uint32_t batch_due;  /* last_due when the loop's batch began */
 uint32_t batch_start; /* when the loop's first tick began */
 uint32_t tick_start; /* when the last tick began */
 uint32_t run;        /* ticks run in the loop's batch so far */
 uint32_t ticks, frames, dropped, capped, restarts, batches[B64_PACE_BATCH+1u];
 uint32_t latency_worst, latency_tick, start;
 uint32_t win_start, win_ticks, win_frames, win_dropped, win_capped, win_latency, win_sim, win_draw;
} b64_pace_t;
/* The first tick is due at now. */
void b64_pace_begin(b64_pace_t *pace, uint32_t now);
/* Ticks due at now, at most `most` (the rest dropped and counted). */
uint32_t b64_pace_due(b64_pace_t *pace, uint32_t now, uint32_t most);
/* Run the next due tick, starting now: returns its due time (also
 * b64_tick_due_us). */
uint32_t b64_pace_take(b64_pace_t *pace, uint32_t now);
/* After a tick of the batch, at now: whether another may start within
 * B64_PACE_BUSY_US (a refusal is counted; the ticks still due stay due). */
int b64_pace_more(b64_pace_t *pace, uint32_t now);
/* Between back-to-back ticks: engine/io and the sound pumped, as a
 * render's loops would, until engine/io has nothing it may start or
 * B64_PACE_SERVE_US passed. */
void b64_pace_serve(void);
/* The loop rendered the batch's ticks, the last being `tick`: the render
 * began at drawn and ended at done. Worst latency: a pad sample just after
 * the due time of the tick before the batch is first seen by the batch's
 * first tick, and first shown when this frame is done. */
void b64_pace_frame(b64_pace_t *pace, uint32_t tick, uint32_t drawn, uint32_t done);
/* A load or a picture series ran inside a tick: the clock starts again
 * (the next tick due at now), nothing dropped. */
void b64_pace_restart(b64_pace_t *pace, uint32_t now);
void b64_pace_report(const b64_pace_t *pace, uint32_t now);
/* The due time of the tick being run: the pad read (b64_input_read) is
 * the pad sampled up to then (sys_pad_read). */
extern uint32_t b64_tick_due_us;
/* The scene's part of the loop (engine/test/route.c). Batch: the most
 * ticks a loop may run (a play scene B64_PACE_BATCH; a play scene with
 * `render every-tick`, a frame-time measurement, and every other scene 1).
 * After each tick, flags: DRAW, render before the next tick (a picture,
 * the scene's last tick, a menu); RESTART, a load ran in the tick (the
 * clock starts again after the render). Draw: the loop's one render of
 * the latest state (play scenes; it never changes the game's state). */
enum { B64_SCENE_DRAW = 1, B64_SCENE_RESTART = 2 };
uint32_t b64_scene_batch(void);
uint32_t b64_scene_after(void);
void b64_scene_mark(uint32_t flags);
void b64_scene_draw(void);
/* The game's rate (docs/specs/sw-sim.md 1.2, b64/game.h game_decl_t).
 * b64_rate_boot, once before game_init: the game's declaration (Blood's
 * when the game defines no game_declare; a rate other than 30 or 40, a
 * pad layout or packet size out of range is fatal). b64_rate_step, once
 * per engine tick of a play loop: engine tick n of the clock (from 1)
 * runs floor(n R / 30) - floor((n - 1) R / 30) game ticks, returned.
 * b64_rate_restart: the frame loop's clock starts again (a map load, a
 * B64_SCENE_RESTART); the next engine tick is n = 1. b64_rate_single: the
 * scene draws after every game tick (eng_view_frac 0). A build without
 * Shadow Warrior (B64_SW 0) runs 30 Hz games only (any other declaration
 * is fatal at boot): one game tick per engine tick, no schedule kept. */
#include "b64/game.h"
void b64_rate_boot(void);
/* The declaration itself (b64_rate_boot's; tests), checked as there. */
void b64_rate_set(const game_decl_t *decl);
const game_decl_t *b64_game_decl(void);
#if B64_SW
uint32_t b64_rate_step(void);
void b64_rate_restart(void);
void b64_rate_single(int on);
#else
static inline uint32_t b64_rate_step(void) { return 1u; }
static inline void b64_rate_restart(void) {}
static inline void b64_rate_single(int on) { (void)on; }
#endif
#endif
