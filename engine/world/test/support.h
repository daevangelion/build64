/* SPDX-License-Identifier: MIT */
/* Test support for engine/world: math tables without game data and world
 * storage (support.c); for the host programs, readers of the oracle
 * fixtures and the player's files, read at run time from the work tree and
 * never part of the repository (host.c, art.c). */
#ifndef B64_WORLD_TEST_SUPPORT_H
#define B64_WORLD_TEST_SUPPORT_H
#include <stdint.h>
#include "b64/build.h"

/* Generate the sine, arctangent and root tables with integer arithmetic
 * from the formulas of docs/specs/build-math.md, check them against the
 * CRC values given there and bind them. Returns 0 on success. */
int tw_tables_generate(void);
/* Compare the generated sine and arctangent tables with another copy, and
 * bind that copy with the generated roots. */
int tw_tables_equal(const int16_t *file_sines, const int16_t *file_arctans);
void tw_tables_bind(const int16_t *file_sines, const int16_t *file_arctans);
/* The same from the player's tables.dat; the generated tables must equal it. */
int tw_tables_load(const char *path);

/* The unit checks of unit.c with a sprite pool of `pool` slots for the
 * list example; one result line through TW_LOG. 0 when all pass. */
int tw_unit_run(int32_t pool);

/* Allocate and bind a world of these counts (lists in tw_discipline,
 * numsprites as given, records zeroed), with a tile table of `tiles` zeroed
 * entries and a clip scratch of `cliplines` lines (at least TW_MINLINES).
 * Unbinds and frees the previous world. */
enum { TW_MINLINES = 768 };
extern int tw_discipline; /* BUILD_LISTS_TAIL unless a test sets it */
extern int tw_variant;    /* BUILD_VARIANT_BLOOD unless a test sets it */
extern uint32_t tw_3dr_off; /* WORLD_3DR_* rules taken away after build_set_variant (negative controls) */
void tw_world_new(int32_t sectors, int32_t walls, int32_t sprites, int32_t pool, int32_t tiles, int32_t cliplines);
/* Rebuild the lists after the caller filled sprite[0..sprites-1]. */
void tw_world_rebind(int32_t sprites);

/* A world snapshot of fixtures/api-harness (build-collision.md appendix A.1). */
int tw_load_harness_world(const char *path);
/* A world snapshot of fixtures/snap (oracle-fixtures.md section 5). With
 * tw_snap_sw set, a Shadow Warrior snapshot (sw-oracle-fixtures.md 6,
 * sw-sim.md 3.1): the free sprites' sector-family chain is the snapshot's
 * headspritesect[MAXSECTORS], bound as the engine's "sector numsectors",
 * and a free sprite's sectnum MAXSECTORS becomes numsectors. */
extern int tw_snap_sw;
int tw_load_snap(const char *path);

/* The tiles of a directory of ART files (docs/formats/src-art.md), with the
 * files of `replacement` (may be null) taking the place of the files of the
 * same name. pixels[t] is column-major, null for an absent tile. */
enum { TW_ART_TILES = 200 * 256 };
typedef struct {
 int32_t count; /* one more than the last defined tile */
 vec2_16_t size[TW_ART_TILES];
 picanm_t anim[TW_ART_TILES];
 const uint8_t *pixels[TW_ART_TILES];
} tw_art_t;
int tw_art_load(const char *directory, const char *replacement, tw_art_t *art);
#endif
