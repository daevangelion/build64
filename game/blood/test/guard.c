/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/ai.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The host's stand-in for an unloaded code unit (D18). The harness build
 * compiles each enemy family's file with -finstrument-functions and moves
 * its code into its own section aifam_<family> (module.mk), so every entry
 * into a family's code comes through here with the function's address.
 * An entry into a family outside the map's closure (gAiFamilies) stops the
 * run, naming the unit, as an unloaded unit stops the cart.
 * The game's transient units (gameunit.h): every game file is instrumented
 * and UNIT_CODE puts a unit's functions in section unit_<unit>; an entry
 * into one while eng_code_run is not running that unit (test/host.c) stops
 * the run the same way. */
#include <stdio.h>
#include <stdlib.h>
#include "host.h"
#include "aiunit.h"
#include "gameunit.h"

#define X(f) extern const char __start_aifam_##f[], __stop_aifam_##f[];
AI_FAMILIES(X)
#undef X
extern const char __start_unit_mp[], __stop_unit_mp[];
#define X(u) extern const char __start_unit_##u[], __stop_unit_##u[];
GAME_UNITS(X)
#undef X

static const char *const familyStart[kAiFamilyCount] = {
#define X(f) __start_aifam_##f,
    AI_FAMILIES(X)
#undef X
};
static const char *const familyStop[kAiFamilyCount] = {
#define X(f) __stop_aifam_##f,
    AI_FAMILIES(X)
#undef X
};
static const char *const unitStart[] = {
#define X(u) __start_unit_##u,
    GAME_UNITS(X)
#undef X
};
static const char *const unitStop[] = {
#define X(u) __stop_unit_##u,
    GAME_UNITS(X)
#undef X
};
static const char *const unitName[] = {
#define X(u) #u,
    GAME_UNITS(X)
#undef X
};
enum { kUnits = sizeof(unitName)/sizeof(unitName[0]) };
/* The extent of every guarded section: resident code (most entries) leaves
 * at the first test. */
static const char *pGuardLo, *pGuardHi;

static void GuardExtent(void) __attribute__((no_instrument_function));
static void GuardExtent(void)
{
    pGuardLo = __start_unit_mp;
    pGuardHi = __stop_unit_mp;
    for (int i = 0; i < kAiFamilyCount; i++)
    {
        if (familyStart[i] < pGuardLo) pGuardLo = familyStart[i];
        if (familyStop[i] > pGuardHi) pGuardHi = familyStop[i];
    }
    for (int i = 0; i < kUnits; i++)
    {
        if (unitStart[i] < pGuardLo) pGuardLo = unitStart[i];
        if (unitStop[i] > pGuardHi) pGuardHi = unitStop[i];
    }
}

int host_guard_active;
uint32_t host_guard_entered; /* families whose code ran since the last reset */
void (*host_probe_enter)(void *pFunction);
void (*host_probe_exit)(void *pFunction);

void __cyg_profile_func_enter(void *pFunction, void *pCaller) __attribute__((no_instrument_function));
void __cyg_profile_func_exit(void *pFunction, void *pCaller) __attribute__((no_instrument_function));

void __cyg_profile_func_enter(void *pFunction, void *pCaller)
{
    (void)pCaller;
    const char *p = (const char *)pFunction;
    if (host_probe_enter)
        host_probe_enter(pFunction);
    if (!pGuardHi)
        GuardExtent();
    if (p < pGuardLo || p >= pGuardHi)
        return;
    for (int i = 0; i < kUnits; i++)
    {
        if (p < unitStart[i] || p >= unitStop[i])
            continue;
        if (host_unit_running != i)
        {
            fprintf(stderr, "guard: code unit %s not loaded (function %p)\n", unitName[i], pFunction);
            fflush(stdout);
            exit(4);
        }
        return;
    }
    if (p >= __start_unit_mp && p < __stop_unit_mp)
    {
        if (!host_unit_mp)
        {
            fprintf(stderr, "guard: code unit mp not loaded (function %p)\n", pFunction);
            fflush(stdout);
            exit(4);
        }
        return;
    }
    for (int i = 0; i < kAiFamilyCount; i++)
    {
        if (p < familyStart[i] || p >= familyStop[i])
            continue;
        host_guard_entered |= 1u << i;
        if (host_guard_active && !(gAiFamilies & (1u << i)))
        {
            fprintf(stderr, "guard: code unit %s not loaded (family %s, function %p)\n",
                aiFamilyUnit(i), aiFamilyName(i), pFunction);
            fflush(stdout);
            exit(4);
        }
        return;
    }
}

void __cyg_profile_func_exit(void *pFunction, void *pCaller)
{
    (void)pCaller;
    if (host_probe_exit)
        host_probe_exit(pFunction);
}
