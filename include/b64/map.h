/* SPDX-License-Identifier: MIT */
#ifndef B64_MAP_H
#define B64_MAP_H
#include <stdint.h>
/* A linked surface (room over room, build-render.md section 10): the floor
 * (`ceiling` 0) or ceiling (1) of `sector` is an opening into `target`,
 * seen by a camera displaced by (dx, dy, dz); or (`ceiling` B64_LINK_MIRROR)
 * wall `target` of `sector` is a mirror, displacement 0; or (`ceiling`
 * B64_LINK_WINDOW, Shadow Warrior) wall `target` of `sector` shows the view
 * from the camera displaced by (dx, dy, dz), not flipped, flooded from
 * sector `pad`. The cook finds them; the game will supply them when it
 * moves the links. */
#define B64_LINK_MIRROR 2u
#define B64_LINK_WINDOW 3u
typedef struct { int16_t sector, target; uint16_t ceiling, pad; int32_t dx, dy, dz; } b64_link_t;
/* Most corners of a floor polygon (n64-map.md section 1). */
#define B64_MAP_POLY_MAX 10u
/* A loaded map pack (docs/formats/n64-map.md). The world tables themselves
 * are the Build API's (include/b64/build.h), bound by the loader; this is
 * what the pack carries besides them. */
typedef struct {
 uint32_t flags, tileset;
 int32_t visibility, parallaxtype, pskybits;
 int32_t horizon_scale;     /* the sky's horizon scale, 16.16 (65536 = 1; build-render.md 4.2) */
 /* 1 (format version 5, Shadow Warrior): floor and ceiling stat bits 7
  * and 8 draw masked or translucent (build-render.md 3.2, sw-view.md 4.2);
  * 0 (version 4, Blood): those floors draw opaque, as the M1 pictures. */
 int32_t flatstat;
 int16_t pskyoff[16];
 int32_t startx, starty, startz, startang, startsect;
 /* Floors and ceilings: each sector's convex polygons, entries
  * polyfirst[sect] to polyfirst[sect + 1] of `polys`; a polygon is its
  * corner count n (3..B64_MAP_POLY_MAX), then n wall numbers relative to
  * the sector's first wall. polyfirst[numsectors] = polyentries. */
 const uint16_t *polyfirst;
 const uint8_t *polys;     /* the entries: u16 when polywide, else u8 */
 uint32_t polycount, polyentries, polywide;
 const uint16_t *tiles;    /* the map's static tile set, ascending */
 uint32_t tilecount;
 const b64_link_t *links;
 uint32_t linkcount;
 uint32_t core_bytes, pool_bytes; /* section bytes; map pool bytes in use after the load */
 uint32_t section;          /* pack id of the core section; the game records are section + 1 */
} b64_map_t;
/* Loading state only. Resets the map pool, reads the named map's core
 * section by DMA to its final address, binds the world tables and the
 * map's tile set. Fatal, naming the reason, when the pack has no such map
 * or the section is not a map of this format version. */
const b64_map_t *b64_map_load(const char *name);
/* NULL before the first load. */
const b64_map_t *b64_map_current(void);
/* Map-pool storage for the loaded map's lifetime (released by the next load). */
void *b64_map_alloc(uint32_t bytes);
#endif
