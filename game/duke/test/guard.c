/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's code units); see game/duke/LICENSE. */
/* The host harness's code units (dukeunit.h): eng_code_run calls a
 * transient unit's entry, and every game function entered (the game files
 * are built with -finstrument-functions) is checked against the units'
 * sections: an entry into a unit eng_code_run is not running stops the run
 * naming the unit (exit 4), as an unloaded unit stops the cart. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/eng.h"
#include "../dukeunit.h"

#define NOI __attribute__((no_instrument_function))

#define X(u) extern const char __start_unit_##u[], __stop_unit_##u[];
DUKE_TRANSIENT_UNITS(X)
#undef X

static const char *running;

NOI void __cyg_profile_func_enter(void *fn, void *site);
NOI void __cyg_profile_func_exit(void *fn, void *site);

NOI void __cyg_profile_func_enter(void *fn, void *site)
{
    const char *p = fn;

    (void)site;
#define X(u) \
    if (p >= __start_unit_##u && p < __stop_unit_##u && (!running || strcmp(running, #u))) \
    { \
        fprintf(stderr, "duke-host: code unit %s entered while not loaded (function %p)\n", #u, fn); \
        exit(4); \
    }
    DUKE_TRANSIENT_UNITS(X)
#undef X
}

NOI void __cyg_profile_func_exit(void *fn, void *site)
{
    (void)fn;
    (void)site;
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
