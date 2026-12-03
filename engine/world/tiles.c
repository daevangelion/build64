/* SPDX-License-Identifier: MIT */
/* Tile metadata of the Build API (docs/specs/build-tiles.md): the size,
 * animation and size-exponent tables the tile module binds (their binding
 * is in code unit `mapload`, engine/world/mapload_world.c), and the texel
 * query of section 5. */
#include "b64/build.h"
#include "b64/eng.h"

int32_t numtiles;
vec2_16_t *tilesiz;
picanm_t *picanm;
uint8_t *picsiz;
uint8_t *gotpic;
static build_texel_fn texel_query;
static uint32_t texel_outside;

void build_bind_texel(build_texel_fn query) { texel_query = query; }

int32_t build_texel_transparent(int32_t tilenum, int32_t x, int32_t y)
{
 if (!texel_query || tilenum < 0 || tilenum >= numtiles) { build_domain_fault("build_texel_transparent"); return 0; }
 /* The caller picks the texel from an approximate hit point: one outside
  * the tile happens in play. It is opaque, and counted. */
 if (x < 0 || y < 0 || x >= tilesiz[tilenum].x || y >= tilesiz[tilenum].y) { ++texel_outside; return 0; }
 return texel_query(tilenum, x, y);
}

uint32_t build_texel_outside(void) { return texel_outside; }
