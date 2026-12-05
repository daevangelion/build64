/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 without its level release transaction. */
#ifndef B64_CODE_H
#define B64_CODE_H
#include <stdint.h>
void code_boot(void);
/* Resident, IRQ-enabled thread only. Balanced scopes may nest; only the
 * outermost end leaves loading state. No implicit unload occurs on end. */
void code_loading_begin(void);
void code_loading_end(void);
/* Loading state or code_frame's transition callback only. Frames always come
 * from the budgeted code pool; there is no implicit lending/growth. The init
 * unit holds the boot code: it loads only during boot, which ends at the
 * first code_frame or code_closure. Unknown names, capacity/lifetime errors
 * and a second load per frame are fatal. */
void code_load(const char *name);
void code_unload(const char *name);
int code_is_loaded(const char *name);
/* Nonzero for the engine's base units (engine/code/units.def). */
int code_is_engine(const char *name);
/* A unit's pages (the frames it takes when loaded). */
uint32_t code_pages(const char *name);
/* A map load's step-aside (docs/design/codefit.md): engine units that
 * nothing calls while a map loads and the game starts it (split, bake)
 * leave their frames to the load's transient units and the game's closure.
 * Loading state only. code_aside unloads each named unit that is loaded
 * (never a closure unit; the host first checks that no resident data
 * points into it: sys_code_aside_check) and code_aside_end loads them
 * again, fatal when one no longer fits. Nested step-asides are fatal. */
void code_aside(const char *const *names, uint32_t count);
void code_aside_end(void);
int code_aside_active(void);
#ifdef B64_HOST
/* Before code_boot, b64-server only (a PC program, never a cart): units
 * take no frames, no closure or transient unit meets a frame limit; the
 * TLB model stays. */
void code_unbounded(void);
/* b64-host --units: `code: unit NAME pages=N` per unit, `code: pool
 * frames=N` (tools/cook/codefit.py). */
void code_units_log(void);
/* b64-host --plant-frames N, after code_boot: N frames of the pool taken
 * for good, the fit proof's negative control (tools/cook/codefit.py). */
void code_plant(uint32_t count);
#endif
/* Loading state only. The game's closure (eng_code_units): make the set of
 * units loaded through closures exactly `names` (game units, never the
 * engine's base units): unload every unit a previous closure loaded that is
 * not named, then load every named unit that is not loaded, keeping
 * `keep_free` frames of the code pool free. The whole transition is checked
 * first; fatal, naming the unit, when frames or TLB entries run out. Only a
 * closure unloads a closure unit. Fatal during code_call; a call made
 * through a resident pointer into a unit is not visible here, so callers
 * must be resident code. */
void code_closure(const char *const *names, uint32_t count, uint32_t keep_free);
/* Unit NAME exports uint32_t b64_unit_NAME(uint32_t); code_call resolves
 * the dispatch table on every call. A unit's code sits at fixed virtual
 * addresses (libdragon tlbcode), so a function pointer into it stays valid
 * while the unit stays loaded (D18): resident code may keep one across
 * frames and between game map starts, and must drop it before the closure
 * or unload that releases the unit. An unloaded native call faults through
 * the SDK's unit diagnostic. */
uint32_t code_call(const char *name,uint32_t argument);
/* A transient unit: when NAME is loaded, code_call; otherwise drain engine
 * I/O, load it into free frames (in a loading scope of its own, so outside
 * code_call and from idle or loading state only), call it, unload it. Fatal,
 * naming the unit, while a unit executes or when its pages exceed the free
 * frames or the TLB. */
uint32_t code_run(const char *name,uint32_t argument);
/* One resident planner owns the single transition point for all subsystems.
 * Set/replace/clear it in loading state. Function and context remain resident
 * and valid until replaced; a unit cannot register a callback or transition. */
typedef void (*code_frame_handler_t)(uint32_t frame,void *context);
void code_set_frame_handler(code_frame_handler_t handler,void *context);
/* Invoke once per production frame, before simulation/render work. Only the
 * planner may synchronously load/unload here; at most one load is permitted. */
void code_frame(uint32_t frame);
/* `code: frames` (in use, free, TLB entries, peak since boot, map_peak:
 * since the last code_map_begin). */
void code_log(void);
/* A map's load and start: code_map_begin (b64_game_map) starts the per-map
 * peak at the frames in use; code_map_log (end of b64_game_map_start), once
 * the game's closure and its transient units have loaded and the units
 * that stepped aside are back, logs `code: map NAME start used=U peak=P of
 * N pause=K` (peak: the most frames in use during the load and start; K:
 * the frames the front end loads on top while the map is loaded) and is
 * fatal when U + K exceeds N: the map start proves its pause. The play
 * after it keeps raising map_peak (code_log). */
void code_map_begin(void);
void code_map_log(const char *map, uint32_t need);
#endif
