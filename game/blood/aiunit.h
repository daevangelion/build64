/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/ai.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The enemy families' AI code (the ai<family>.c files) lives in code units
 * (docs/architecture.md section 6, D18): resident code reaches it only
 * through the AI states' and sequence clients' function pointers, so a
 * family's unit must be loaded whenever a sprite of that family can run.
 * At map start the game computes the families the map can need (its dude
 * sprites, the dude types its spawn markers name, and every type those can
 * turn into or spawn) and loads their units. */
#ifndef BLOOD_AIUNIT_H
#define BLOOD_AIUNIT_H
#include "common_game.h"

#define AI_FAMILIES(X) \
 X(bat) X(beast) X(boneel) X(burn) X(caleb) X(cerber) X(cult) X(garg) X(ghost) X(gilbst) \
 X(hand) X(hound) X(innoc) X(pod) X(rat) X(spid) X(tchern) X(zomba) X(zombf)

enum {
#define X(f) kAiFamily_##f,
 AI_FAMILIES(X)
#undef X
 kAiFamilyCount
};

/* Families the loaded map can need (bit kAiFamily_*), set by aiUnitsMapStart. */
extern uint32_t gAiFamilies;
const char *aiFamilyName(int nFamily);
/* The code unit holding a family's code. */
const char *aiFamilyUnit(int nFamily);
/* The families a map with the current sprite and extension tables can
 * need, before the skill filter of StartLevel (a superset). */
uint32_t aiMapFamilies(void);
/* Computes gAiFamilies and asks the engine for their units. In StartLevel,
 * after dbLoadMap, before anything can run AI code. */
void aiUnitsMapStart(void);
/* Every code unit exports b64_unit_<name> (include/b64/code.h); the game
 * never calls it. One per unit, in the unit's first file (units.def). */
#define AI_UNIT_ENTRY(name) \
 uint32_t b64_unit_##name(uint32_t nArgument); \
 uint32_t b64_unit_##name(uint32_t nArgument) { return nArgument; }
#endif
