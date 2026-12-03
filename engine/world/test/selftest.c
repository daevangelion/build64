/* SPDX-License-Identifier: MIT */
/* Scene-test source: the unit checks of engine/world inside the engine
 * build, so that the same collision and math code is exercised on the cart
 * (big endian, the cart compiler) as on the host. Not part of any normal
 * build; name it on the make command line or in the environment:
 *
 *   B64_SCENE_TEST_SOURCES=engine/world/test/selftest.c \
 *     test/run/scene.sh --ares engine/world/test/world-selftest.route
 *
 * The checks run once before main (they need nothing from the platform:
 * integer code, a static arena, the engine's log ring) and leave one line
 * in the engine log, which the scene observes. Without this source the
 * scene fails: that is its negative control. */
#include "engine/core/log.h"
#define TW_ENGINE_LINKED 1
#define TW_ARENA_BYTES (48u * 1024u)
#define TW_LOG(...) log_printf(__VA_ARGS__)
#include "engine/world/test/support.c"
#include "engine/world/test/unit.c"

/* The engine starts with no map bound, as without this source. */
static void __attribute__((constructor)) world_selftest(void) { (void)tw_unit_run(256); build_unbind_world(); }
