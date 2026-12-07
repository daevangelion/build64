/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's code units); see game/duke/LICENSE. */
/* The game's code units (docs/architecture.md section 6, D18; units.def).
 * A function is put in a unit's section with UNIT_CODE(section). Text only:
 * every variable stays resident.
 *   gstart, transient (one eng_code_run each): game_init's one-time part
 *   (DUKE_GSTART_BOOT: the rows, the CON image) and a map start
 *   (DUKE_GSTART_LEVEL: newgame for a new game, then enterlevel with
 *   everything only it reaches: prelevel, the player and weapon resets,
 *   the precache, the warp-elevator alignment).
 *   gsave, transient: a save's stream written (DUKE_GSAVE_SINK) or read
 *   (DUKE_GSAVE_LOAD) (dukesave.c).
 *   view, the closure of every map start (eng_code_units, game_map_start):
 *   the drawn frame's code that only the view's resident entries (game_view,
 *   game_view_sprites, game_draw_2d, which engine units name) reach:
 *   animatesprites, displayweapon, the status bar and the mini HUD, the
 *   view's own helpers; loaded while a map is.
 * Resident code calls into a unit only into the closure's, while a map is
 * loaded (D18); a unit calls resident code directly.
 * In the host harness each unit is its own section and the guard
 * (test/guard.c) stops an entry into a transient unit eng_code_run is not
 * running, or into a closure unit the last eng_code_units did not name. */
#ifndef DUKE_DUKEUNIT_H
#define DUKE_DUKEUNIT_H
#include <stdint.h>
#ifdef B64_HOST
#define UNIT_CODE(name) __attribute__((section("unit_" #name)))
#else
#define UNIT_CODE(name) __attribute__((section(".text.unit_" #name)))
#endif
#define DUKE_TRANSIENT_UNITS(X) X(gstart) X(gsave)
#define DUKE_CLOSURE_UNITS(X) X(view)
/* The transient units' operations (eng_code_run's argument). */
enum { DUKE_GSTART_BOOT = 1, DUKE_GSTART_LEVEL = 2 };
enum { DUKE_GSAVE_SINK = 1, DUKE_GSAVE_LOAD = 2 };
#define X(u) uint32_t b64_unit_##u(uint32_t op);
DUKE_TRANSIENT_UNITS(X)
DUKE_CLOSURE_UNITS(X)
#undef X
#endif
