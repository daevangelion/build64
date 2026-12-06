/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's code units); see game/sw/LICENSE. */
/* The game's code units (docs/architecture.md section 6, D18; units.def).
 * A function is put in a unit's section with UNIT_CODE(section); a unit
 * (units.def) takes one or more sections. Text and read-only data only:
 * every variable stays resident, the state tables too but for goro, eel,
 * hornet, lava and skel, whose tables (const, UNIT_RODATA) are their
 * family unit's (only their own actors point at them; PORT.md 5.1).
 *   closure units, loaded for a whole map (SwUnitsMapStart, the map start's
 *   eng_code_units): the enemy families the map can need (their AI and
 *   their attacks from weapon*.c, jweapon.c, quake.c), grouped as
 *   SW_FAMILIES says; sobj, the sector objects (track.c, morph.c, the
 *   boat, tank and turret driving, their weapons) when the map has one; mp,
 *   a match's own code, in any match
 *   transient units, loaded for one eng_code_run each: gstart, game_init's
 *   one-time part (SW_GSTART_BOOT) and InitLevel to the players' sprites
 *   and the closure (SwMapClosure); gspawn, InitLevel
 *   from SpriteSetup on, with the closure loaded; gsave, a save's stream
 *   written or read (swsave.c)
 * Resident code reaches a closure unit only through the entry table
 * swEntry (swentry.h) or the state tables of the unit's own actors; a unit
 * calls resident code directly and no unit refers to another. On the cart
 * UNIT_CODE names the section units.def selects; in the host harness each
 * section is its own, so the guard (test/guard.c) stops an entry into a
 * unit that is not loaded. */
#ifndef SW_SWUNIT_H
#define SW_SWUNIT_H
#include <stdint.h>

#ifdef B64_HOST
#define UNIT_CODE(name) __attribute__((section("unit_" #name)))
#define UNIT_RODATA(name)
#else
#define UNIT_CODE(name) __attribute__((section(".text.unit_" #name)))
/* Read-only data only that unit's code reads (an array initialised in
 * place: a string literal stays in the shared resident strings). */
#define UNIT_RODATA(name) __attribute__((section(".rodata.unit_" #name)))
#endif

/* The enemy families: X(family, unit). The section of a family's code is
 * ai_<family>; units.def gives each unit the sections of its families.
 * The groups keep the worst single-player map at 21 frames (make
 * sw-units, section 5.3 of PORT.md): families that the same maps need
 * share pages (ninja with ripper2; coolg, coolie and skull; sumo with
 * zilla), and skel and lava, which no retail map has, share one unit. */
#define SW_FAMILIES(X) \
    X(bunny, ai_bunny) X(coolg, ai_coolg) X(coolie, ai_coolg) X(eel, ai_eel) X(girlninj, ai_girlninj) \
    X(goro, ai_goro) X(hornet, ai_hornet) X(lava, ai_skel) X(misc, ai_misc) X(ninja, ai_ninja) \
    X(ripper, ai_ripper) X(ripper2, ai_ninja) X(serp, ai_serp) X(skel, ai_skel) X(skull, ai_coolg) \
    X(sumo, ai_sumo) X(zilla, ai_sumo)
/* The family units, in units.def order. */
#define SW_FAMILY_UNITS(X) \
    X(ai_bunny) X(ai_coolg) X(ai_eel) X(ai_girlninj) X(ai_goro) X(ai_hornet) X(ai_misc) X(ai_ninja) \
    X(ai_ripper) X(ai_serp) X(ai_skel) X(ai_sumo)
#define SW_TRANSIENT_UNITS(X) X(gstart) X(gspawn) X(gsave)

enum {
#define X(f, u) SW_FAM_##f,
    SW_FAMILIES(X)
#undef X
    SW_FAM_COUNT
};

/* The map's closure (SwMapClosure, in gstart): the families it can need
 * (bit SW_FAM_*), whether it needs sobj and mp. */
extern uint32_t swUnitFamilies;
extern int swUnitSobj, swUnitMp;
/* The families a family's sprites can spawn or turn into. */
uint32_t SwFamilySpawns(int family);
const char *SwFamilyName(int family);
const char *SwFamilyUnit(int family);
/* The unit names of the closure, at most SW_UNITS_MAX; returns the count. */
enum { SW_UNITS_MAX = 24 };
int SwClosureUnits(const char **names);
/* Resident: the closure's units (eng_code_units), in game_map_start
 * between gstart and gspawn. */
void SwUnitsMapStart(void);

/* The transient units' operations (eng_code_run's argument). */
enum { SW_GSTART_LEVEL = 1, SW_GSTART_BOOT = 2 };
enum { SW_GSPAWN_LEVEL = 1 };
enum { SW_GSAVE_SINK = 1, SW_GSAVE_LOAD = 2 };
#define X(u) uint32_t b64_unit_##u(uint32_t op);
SW_TRANSIENT_UNITS(X)
#undef X
#endif
