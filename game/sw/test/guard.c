/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's code units); see game/sw/LICENSE. */
/* The host's stand-in for the engine's code units (swunit.h, D18). The
 * harness build compiles every game file with -finstrument-functions, and
 * UNIT_CODE puts a unit's functions in section unit_<section> of their
 * own, so every entry into unit code comes through here with the
 * function's address. An entry into a closure unit the last
 * eng_code_units did not name, or into a transient unit eng_code_run is
 * not running, stops the run naming the unit (exit 4), as an unloaded
 * unit stops the cart.
 * eng_code_units prints the closure: `sw-units: closure UNIT...`.
 * --drop UNIT (host_drop_unit): the unit is left out of every closure and
 * never run, for the negative controls. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/eng.h"
#include "../swunit.h"

#define NOI __attribute__((no_instrument_function))

#define X(f, u) extern const char __start_unit_ai_##f[], __stop_unit_ai_##f[];
SW_FAMILIES(X)
#undef X
#define X(u) extern const char __start_unit_##u[], __stop_unit_##u[];
SW_TRANSIENT_UNITS(X)
X(sobj) X(mp)
#undef X

typedef struct { const char *start, *stop, *unit; int transient; } section_t;
static const section_t sections[] = {
#define X(f, u) { __start_unit_ai_##f, __stop_unit_ai_##f, #u, 0 },
    SW_FAMILIES(X)
#undef X
    { __start_unit_sobj, __stop_unit_sobj, "sobj", 0 },
    { __start_unit_mp, __stop_unit_mp, "mp", 0 },
#define X(u) { __start_unit_##u, __stop_unit_##u, #u, 1 },
    SW_TRANSIENT_UNITS(X)
#undef X
};
enum { SECTIONS = sizeof(sections) / sizeof(sections[0]) };
static const char *lo, *hi;

const char *host_drop_unit;
static const char *loaded[SW_UNITS_MAX];
static int loadedCount;
static const char *running;

static void Extent(void) NOI;
static void Extent(void)
{
    int i;

    lo = sections[0].start;
    hi = sections[0].stop;
    for (i = 1; i < SECTIONS; i++)
    {
        if (sections[i].start < lo) lo = sections[i].start;
        if (sections[i].stop > hi) hi = sections[i].stop;
    }
}

static void Stop(const char *unit, void *function) NOI;
static void Stop(const char *unit, void *function)
{
    fflush(stdout);
    fprintf(stderr, "guard: code unit %s not loaded (function %p)\n", unit, function);
    exit(4);
}

void __cyg_profile_func_enter(void *function, void *caller) NOI;
void __cyg_profile_func_exit(void *function, void *caller) NOI;

void __cyg_profile_func_enter(void *function, void *caller)
{
    const char *p = function;
    int i, k;

    (void)caller;
    if (!hi)
        Extent();
    if (p < lo || p >= hi)
        return;
    for (i = 0; i < SECTIONS; i++)
    {
        if (p < sections[i].start || p >= sections[i].stop)
            continue;
        if (sections[i].transient)
        {
            if (!running || strcmp(running, sections[i].unit))
                Stop(sections[i].unit, function);
            return;
        }
        for (k = 0; k < loadedCount; k++)
            if (!strcmp(loaded[k], sections[i].unit))
                return;
        Stop(sections[i].unit, function);
    }
}

void __cyg_profile_func_exit(void *function, void *caller)
{
    (void)function;
    (void)caller;
}

void eng_code_units(const char *const *names, uint32_t count)
{
    uint32_t i;

    if (running)
    {
        fprintf(stderr, "eng_code_units: during code unit %s\n", running);
        exit(4);
    }
    loadedCount = 0;
    printf("sw-units: closure");
    for (i = 0; i < count && loadedCount < SW_UNITS_MAX; i++)
    {
        if (host_drop_unit && !strcmp(host_drop_unit, names[i]))
            continue;
        loaded[loadedCount++] = names[i];
        printf(" %s", names[i]);
    }
    printf("\n");
}

uint32_t eng_code_run(const char *unit, uint32_t arg)
{
    static const struct { const char *name; uint32_t (*entry)(uint32_t); } units[] = {
#define X(u) { #u, b64_unit_##u },
        SW_TRANSIENT_UNITS(X)
#undef X
    };
    uint32_t i, result;

    for (i = 0; i < sizeof(units) / sizeof(units[0]) && strcmp(units[i].name, unit); i++)
        ;
    if (i == sizeof(units) / sizeof(units[0]))
    {
        fprintf(stderr, "eng_code_run: unknown code unit %s\n", unit);
        exit(4);
    }
    if (running)
    {
        fprintf(stderr, "eng_code_run: code unit %s run while a unit executes\n", unit);
        exit(4);
    }
    running = host_drop_unit && !strcmp(host_drop_unit, unit) ? "" : units[i].name;
    result = units[i].entry(arg);
    running = NULL;
    return result;
}
