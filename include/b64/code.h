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
void code_log(void);
#endif
