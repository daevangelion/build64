/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src at 497385d6 (the port's code units); see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The game's transient code units (docs/architecture.md section 6): code
 * that runs only at boot, at a map start or in a save or load lives in a
 * unit the engine loads for one call (eng_code_run) and drops after it, so
 * it takes no resident image and no frame during play.
 *   ginit   game_init: the per-boot tables (gameMemBoot) and the tables
 *           game_init builds
 *   gstart  game_map_start: StartLevel's two halves around the families'
 *           closure (aiUnitsMapStart), the map's records (dbLoadMap), the
 *           per-map tables and every module's map-start set-up, the cache
 *           hints (PreloadCache)
 *   gsave   game_save, game_save_sink, game_load: the stream's coders
 * A function is put in a unit with UNIT_CODE(unit); everything it calls
 * directly is resident or in the same unit, and nothing resident calls it
 * except through the unit's entry b64_unit_<unit>(op), reached by
 * eng_code_run. On the cart the attribute names the section the unit's
 * selector takes (units.def); in the host harness each unit is a section of
 * its own, so the guard (test/guard.c) stops a call into a unit that is not
 * running. The engine's frame budgets: 8 pages for ginit and gstart, 4 for
 * gsave (eng_code_run, include/b64/eng.h); test/unitcheck.py checks them
 * and the references on the linked cart ELF. */
#ifndef BLOOD_GAMEUNIT_H
#define BLOOD_GAMEUNIT_H
#include <stdint.h>

#define GAME_UNITS(X) X(ginit) X(gstart) X(gsave)

#ifdef B64_HOST
#define UNIT_CODE(unit) __attribute__((section("unit_" #unit)))
#else
#define UNIT_CODE(unit) __attribute__((section(".text.unit_" #unit)))
#endif

#define X(unit) uint32_t b64_unit_##unit(uint32_t nOp);
GAME_UNITS(X)
#undef X

/* The units' operations (the argument of eng_code_run). */
/* kGInitThin, kGStartThin: an online client's thin mode (net.c). */
enum { kGInitBoot, kGInitThin };
enum { kGStartLoad, kGStartPlay, kGStartThin };
enum { kGSaveSink, kGSaveLoad };
#endif
