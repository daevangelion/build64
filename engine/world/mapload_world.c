/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): the binding of the world
 * tables and of the tile metadata (include/b64/build.h), which run only
 * while a map loads. Written from docs/specs/build-world.md,
 * build-sprites.md and build-tiles.md. */
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

static uint32_t side_layout(const build_counts_t *c, uint32_t offset[12])
{
 uint32_t at = 0, sectors = (uint32_t)c->numsectors, pool = (uint32_t)c->spritepool;
 offset[0] = at; at += 2u * (sectors + 1u);           /* headspritesect */
 offset[1] = at; at += 2u * (MAXSTATUS + 1u);         /* headspritestat */
 offset[2] = at; at += 2u * pool;                     /* prevspritesect */
 offset[3] = at; at += 2u * pool;                     /* nextspritesect */
 offset[4] = at; at += 2u * pool;                     /* prevspritestat */
 offset[5] = at; at += 2u * pool;                     /* nextspritestat */
 offset[6] = at; at += bitmap_size(sectors);          /* show2dsector */
 offset[7] = at; at += bitmap_size((uint32_t)c->numwalls); /* show2dwall */
 offset[8] = at; at += bitmap_size(pool);             /* show2dsprite */
 offset[9] = at; at += bitmap_size(sectors);          /* gotsector */
 at = (at + 15u) & ~15u;
 offset[10] = at; at += world_cache_bytes(c->numsectors); /* geometry caches (cache.c) */
 at = (at + 15u) & ~15u;
 offset[11] = at; at += world_side_bytes(c->numsectors, c->spritepool); /* non-passive sprite lists (sprites.c) */
 return (at + 15u) & ~15u;
}

static void check_counts(const build_counts_t *c)
{
 if (c->numsectors < 1 || c->numsectors > BUILD_MAXINDEX || c->numwalls < 1 || c->numwalls > BUILD_MAXINDEX ||
     c->spritepool < 1 || c->spritepool > BUILD_MAXINDEX || c->numsprites < 0 || c->numsprites > c->spritepool)
  sys_error("world: counts out of range sectors=%ld walls=%ld sprites=%ld pool=%ld",
   (long)c->numsectors, (long)c->numwalls, (long)c->numsprites, (long)c->spritepool);
}

uint32_t build_world_side_bytes(const build_counts_t *counts)
{
 uint32_t offset[12];
 check_counts(counts);
 return side_layout(counts, offset);
}

void build_bind_world(const build_counts_t *counts, sectortype *sectors, walltype *walls, spritetype *sprites, void *side)
{
 uint32_t offset[12], bytes;
 uint8_t *base = side;
 check_counts(counts);
 if (!sectors || !walls || !sprites || !side)
  sys_error("world: bind without storage");
 /* The cart's processor faults on a misaligned record where a host does not. */
 if ((((uintptr_t)sectors | (uintptr_t)walls | (uintptr_t)sprites | (uintptr_t)side) & 3u))
  sys_error("world: bound tables must be 4-byte aligned");
 world_lists_require_discipline();
 bytes = side_layout(counts, offset);
 /* Everything the map did not supply starts from zero, so that state hashes
  * and saves do not depend on what the pool held before. */
 memset(base, 0, bytes);
 memset(&sprites[counts->numsprites], 0, sizeof(spritetype) * (size_t)(counts->spritepool - counts->numsprites));
 sector = sectors; wall = walls; sprite = sprites;
 numsectors = (int16_t)counts->numsectors;
 numwalls = (int16_t)counts->numwalls;
 build_spritepool = counts->spritepool;
 headspritesect = (int16_t *)(void *)(base + offset[0]);
 headspritestat = (int16_t *)(void *)(base + offset[1]);
 prevspritesect = (int16_t *)(void *)(base + offset[2]);
 nextspritesect = (int16_t *)(void *)(base + offset[3]);
 prevspritestat = (int16_t *)(void *)(base + offset[4]);
 nextspritestat = (int16_t *)(void *)(base + offset[5]);
 show2dsector = base + offset[6];
 show2dwall = base + offset[7];
 show2dsprite = base + offset[8];
 gotsector = base + offset[9];
 /* build-collision.md section 12 item 4: the entry after the last wall. */
 memset(&wall[counts->numwalls], 0, sizeof(walltype));
 world_cache_bind(base + offset[10]);
 world_side_bind(base + offset[11]);
 world_lists_load(counts->numsprites);
}

void build_unbind_world(void)
{
 sector = NULL; wall = NULL; sprite = NULL;
 numsectors = numwalls = 0; Numsprites = 0; build_spritepool = 0;
 headspritesect = headspritestat = prevspritesect = nextspritesect = prevspritestat = nextspritestat = NULL;
 show2dsector = show2dwall = show2dsprite = gotsector = NULL;
 world_side_head = world_side_next = NULL;
}

void build_bind_tiles(int32_t count, vec2_16_t *sizes, picanm_t *anims, uint8_t *picsizes, uint8_t *gotbits)
{
 if (count < 1 || count > 32767 || !sizes || !anims || !picsizes || !gotbits || ((uintptr_t)sizes & 1u))
  sys_error("world: tile tables count=%ld", (long)count);
 numtiles = count; tilesiz = sizes; picanm = anims; picsiz = picsizes; gotpic = gotbits;
}

/* e(n): the largest j in 1..15 with 2^j <= n, and 1 when n < 2. */
static uint8_t size_exponent(int32_t n)
{
 uint8_t j = 1;
 while (j < 15 && (1 << (j + 1)) <= n) ++j;
 return j;
}

void tileUpdatePicSiz(int32_t picnum)
{
 if (picnum < 0 || picnum >= numtiles) { build_domain_fault("tileUpdatePicSiz"); return; }
 picsiz[picnum] = (uint8_t)(size_exponent(tilesiz[picnum].x) | (size_exponent(tilesiz[picnum].y) << 4));
}
