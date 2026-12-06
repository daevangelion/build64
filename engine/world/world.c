/* SPDX-License-Identifier: MIT */
/* The world tables of the Build API (include/b64/build.h); their binding is
 * in code unit `mapload` (engine/world/mapload_world.c). Written from
 * docs/specs/build-world.md and build-sprites.md. */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

sectortype *sector;
walltype *wall;
spritetype *sprite;
int16_t numsectors, numwalls;
int32_t Numsprites;
int32_t build_spritepool;
int16_t *headspritesect, *headspritestat;
int16_t *prevspritesect, *nextspritesect, *prevspritestat, *nextspritestat;
uint8_t *show2dsector, *show2dwall, *show2dsprite, *gotsector;
int automapping;
ClockTicks totalclock;
int connecthead, connectpoint2[16] = { -1 }, myconnectindex, numplayers = 1;
static uint32_t domain_faults;
uint32_t world_3dr;

void build_set_variant(int variant)
{
 uint32_t rules = variant == BUILD_VARIANT_3DR ? WORLD_3DR_ALL : 0u;
 if (variant != BUILD_VARIANT_BLOOD && variant != BUILD_VARIANT_3DR) sys_error("world: engine-call variant %d", variant);
 /* The bound map's calls are in one variant. */
 if (sector && rules != world_3dr) sys_error("world: engine-call variant changed while a map is bound");
 world_3dr = rules;
}

void build_domain_fault(const char *function)
{
 if (WORLD_STRICT) sys_error("world: %s: input outside its domain", function);
 ++domain_faults;
}

uint32_t build_domain_faults(void) { return domain_faults; }

int32_t sectorofwall(int16_t wallnum)
{
 int32_t low = 0, high = numsectors - 1;
 if (wallnum < 0 || wallnum >= numwalls) return -1;
 /* Wall ranges are contiguous and ascending (build-world.md, Wall loops). */
 while (low < high) {
  int32_t middle = (low + high + 1) >> 1;
  if (sector[middle].wallptr <= wallnum) low = middle; else high = middle - 1;
 }
 return low;
}

int32_t lastwall(int16_t point)
{
 int32_t s = sectorofwall(point), w, end;
 if (s < 0) return point;
 /* point2 never leaves the sector's range. */
 w = sector[s].wallptr; end = w + sector[s].wallnum;
 if (point > w && wall[point - 1].point2 == point) return point - 1;
 for (; w < end; ++w) if (wall[w].point2 == point) return w;
 return point;
}
