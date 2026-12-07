/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's code units); see game/duke/LICENSE. */
/* The host harness's code units (dukeunit.h): eng_code_run calls a
 * transient unit's entry, eng_code_units names the closure, and every game
 * function entered (the game files are built with -finstrument-functions)
 * is checked against the units' sections: an entry into a transient unit
 * eng_code_run is not running, or into a closure unit the last
 * eng_code_units did not name, stops the run naming the unit (exit 4), as
 * an unloaded unit stops the cart. duke_host_drop_closure (--drop-closure):
 * every closure is empty, for the negative control. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/eng.h"
#include "../dukeunit.h"

#define NOI __attribute__((no_instrument_function))

#define X(u) extern const char __start_unit_##u[], __stop_unit_##u[];
DUKE_TRANSIENT_UNITS(X)
DUKE_CLOSURE_UNITS(X)
#undef X

enum {
#define X(u) kClosure_##u,
    DUKE_CLOSURE_UNITS(X)
#undef X
    kClosureUnits
};

int duke_host_drop_closure;
static const char *running;
static unsigned char loaded[kClosureUnits];

NOI static void Stop(const char *unit, void *fn)
{
    fflush(stdout);
    fprintf(stderr, "duke-host: code unit %s entered while not loaded (function %p)\n", unit, fn);
    exit(4);
}

NOI void __cyg_profile_func_enter(void *fn, void *site);
NOI void __cyg_profile_func_exit(void *fn, void *site);

NOI void __cyg_profile_func_enter(void *fn, void *site)
{
    const char *p = fn;

    (void)site;
#define X(u) \
    if (p >= __start_unit_##u && p < __stop_unit_##u && (!running || strcmp(running, #u))) \
        Stop(#u, fn);
    DUKE_TRANSIENT_UNITS(X)
#undef X
#define X(u) \
    if (p >= __start_unit_##u && p < __stop_unit_##u && !loaded[kClosure_##u]) \
        Stop(#u, fn);
    DUKE_CLOSURE_UNITS(X)
#undef X
}

NOI void __cyg_profile_func_exit(void *fn, void *site)
{
    (void)fn;
    (void)site;
}

NOI void eng_code_units(const char *const *names, uint32_t count)
{
    static const char *const units[] = {
#define X(u) #u,
        DUKE_CLOSURE_UNITS(X)
#undef X
    };
    uint32_t i, k;

    if (running)
    {
        fprintf(stderr, "eng_code_units: during code unit %s\n", running);
        exit(4);
    }
    memset(loaded, 0, sizeof(loaded));
    for (i = 0; i < count && !duke_host_drop_closure; i++)
    {
        for (k = 0; k < kClosureUnits && strcmp(units[k], names[i]); k++)
            ;
        if (k == kClosureUnits)
        {
            fprintf(stderr, "eng_code_units: unknown closure unit %s\n", names[i]);
            exit(4);
        }
        loaded[k] = 1;
    }
}

NOI uint32_t eng_code_run(const char *unit, uint32_t arg)
{
    static const struct { const char *name; uint32_t (*entry)(uint32_t); } units[] = {
#define X(u) { #u, b64_unit_##u },
        DUKE_TRANSIENT_UNITS(X)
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
        fprintf(stderr, "eng_code_run: code unit %s run while %s executes\n", unit, running);
        exit(4);
    }
    running = units[i].name;
    result = units[i].entry(arg);
    running = NULL;
    return result;
}
