/* SPDX-License-Identifier: MIT */
/* Host test of the fatal paths of engine/world, compiled with the strict
 * policy of the test build (WORLD_STRICT=1): each operation runs in a child
 * process that must die through sys_error with the stated text. Binding
 * mistakes are fatal in every build; inputs outside a function's domain
 * are fatal here and must name the function. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "b64/build.h"
#include "engine/world/wintern.h"
#include "engine/world/test/support.h"

static uint32_t storage[4096];

/* One square sector with one sprite whose alignment bits are both set. */
static void small_world(void)
{
 static const int16_t corners[4][2] = { {0, 0}, {1024, 0}, {1024, 1024}, {0, 1024} };
 int i;
 tw_world_new(1, 4, 0, 8, 4, TW_MINLINES);
 sector[0].wallnum = 4; sector[0].ceilingz = -32768;
 for (i = 0; i < 4; ++i) {
  wall[i].x = corners[i][0]; wall[i].y = corners[i][1];
  wall[i].point2 = (int16_t)((i + 1) & 3); wall[i].nextwall = wall[i].nextsector = -1;
 }
 sprite[0].x = 512; sprite[0].y = 512; sprite[0].z = -1024; sprite[0].cstat = 1 | 256 | CSTAT_SPRITE_ALIGNMENT;
 sprite[0].sectnum = 0; sprite[0].statnum = 0;
 tw_world_rebind(1);
}

/* One sector of n walls on a circle of radius 4096, enough for a grid. */
static void ring_world(int n)
{
 int i;
 tw_world_new(1, n, 0, 8, 4, TW_MINLINES);
 sector[0].wallnum = (int16_t)n; sector[0].ceilingz = -32768;
 for (i = 0; i < n; ++i) {
  int32_t angle = i * 2048 / n;
  wall[i].x = (sintable[(angle + 512) & 2047] * 4096) >> 14; wall[i].y = (sintable[angle] * 4096) >> 14;
  wall[i].point2 = (int16_t)((i + 1) % n); wall[i].nextwall = wall[i].nextsector = -1;
 }
}

static const char *const expected[] = {
 "discipline not chosen", "changed while a map is bound", "4-byte aligned", "clip scratch needs 768 lines",
 "2-byte aligned", "counts out of range", "tile tables",
 "getflorzofslope:", "getceilzofslope:", "getzsofslope:", "getzrange:", "hitscan:", "clipmove:", "pushmove:",
 "neartag:", "cansee:", "nextsectorneighborz:", "getsectordist:", "getwalldist:", "clipinsidebox:",
 "alignceilslope:", "dragpoint:", "getangle:", "klabs:", "fix16_sdiv:", "insertsprite:", "deletesprite:",
 "changespritesect:", "changespritestat:", "setsprite:", "tileUpdatePicSiz:", "build_texel_transparent:",
 "getzrange:", "hitscan:", "clipmove:", "clipmove:",
 "sector 0 box differs from its walls", "sector 0 grid differs from its walls",
 "passive status 5 declared while a map is bound", "passive status 1024 outside",
 "getzrange skipped sprite 1 of passive status 3", "after its sprite list ends: a list or status write",
 "sprite pool full: insertsprite with all 8 slots live (8 sprites)"
};

/* An empty one-sector world of an 8-slot pool, head lists, in `variant`;
 * then inserts until one fails: the count of successful inserts. */
static int fill_pool(int variant)
{
 int n = 0;
 tw_variant = variant; tw_discipline = BUILD_LISTS_HEAD;
 tw_world_new(1, 4, 0, 8, 4, TW_MINLINES);
 tw_variant = BUILD_VARIANT_BLOOD; tw_discipline = BUILD_LISTS_TAIL;
 while (n < 100 && insertsprite(0, 0) >= 0) ++n;
 return n;
}

static void operation(int number)
{
 build_counts_t counts = { 1, 4, 0, 8 };
 int32_t x = 500, y = 500, z = -1000, o[4];
 int16_t s = 7, a, b, c;
 vec2_t point = { 5, 6 };
 vec3_t from = { 500, 500, -1000 };
 hitdata_t hit;
 if (number == 0) { build_bind_world(&counts, (sectortype *)(void *)storage, (walltype *)(void *)(storage + 64), (spritetype *)(void *)(storage + 256), storage + 1024); return; }
 if (tw_tables_generate()) _exit(97);
 /* Passive statuses are declared before a map is bound. */
 if (number == 39) build_sprite_passive_status(1024);
 if (number >= 40) build_sprite_passive_status(3);
 /* The 3D Realms variant's full sprite pool. */
 if (number == 42) { (void)fill_pool(BUILD_VARIANT_3DR); return; }
 small_world();
 switch (number) {
 case 1: build_set_spritelists(BUILD_LISTS_HEAD); break;
 case 2: build_bind_world(&counts, (sectortype *)(void *)((uint8_t *)storage + 2), wall, sprite, storage + 1024); break;
 case 3: build_bind_clipscratch(storage, (TW_MINLINES - 1) * 18u); break;
 case 4: build_bind_tables((const int16_t *)(const void *)((const uint8_t *)storage + 1), (const int16_t *)(const void *)storage, (const uint16_t *)(const void *)storage); break;
 case 5: counts.numwalls = 20000; (void)build_world_side_bytes(&counts); break;
 case 6: build_bind_tiles(4, (vec2_16_t *)(void *)((uint8_t *)storage + 1), picanm, picsiz, gotpic); break;
 case 7: (void)getflorzofslope(1, 0, 0); break;
 case 8: (void)getceilzofslope(-1, 0, 0); break;
 case 9: getzsofslope(1, 0, 0, &o[0], &o[1]); break;
 case 10: getzrange(x, y, z, 1, &o[0], &o[1], &o[2], &o[3], 64, CLIPMASK0); break;
 case 11: (void)hitscan(&from, 1, 100, 0, 0, &hit, CLIPMASK1); break;
 case 12: s = 1; (void)clipmove(&x, &y, &z, &s, 1 << 20, 0, 64, 0, 0, CLIPMASK0); break;
 case 13: s = 1; (void)pushmove(&x, &y, &z, &s, 64, 0, 0, CLIPMASK0); break;
 case 14: neartag(x, y, z, 1, 0, &a, &b, &c, &o[0], 1024, 3, NULL); break;
 case 15: (void)cansee(x, y, z, 0, 600, 600, z, 1); break;
 case 16: (void)nextsectorneighborz(1, 0, 1, 1); break;
 case 17: (void)getsectordist(point, 1, NULL); break;
 case 18: (void)getwalldist(point, 5); break;
 case 19: (void)clipinsidebox(point, 5, 64); break;
 case 20: alignceilslope(1, 1, 2, 3); break;
 case 21: dragpoint(4, 1, 1, 0); break;
 case 22: (void)getangle(INT32_MIN, 5); break;
 case 23: (void)klabs(INT32_MIN); break;
 case 24: (void)fix16_sdiv(5, 0); break;
 case 25: (void)insertsprite(1, 0); break;
 case 26: (void)deletesprite(5); break;
 case 27: (void)changespritesect(0, 1); break;
 case 28: (void)changespritestat(8, 0); break;
 case 29: (void)setsprite(-1, &from); break;
 case 30: tileUpdatePicSiz(4); break;
 case 31: (void)build_texel_transparent(4, 0, 0); break;
 /* The sprite with both alignment bits, met by each collision function. */
 case 32: getzrange(512, 512, -20000, 0, &o[0], &o[1], &o[2], &o[3], 64, CLIPMASK0); break;
 case 33: from.x = 100; from.y = 512; from.z = -1024; (void)hitscan(&from, 0, 16384, 0, 0, &hit, CLIPMASK1); break;
 case 34: x = 100; y = 512; z = -1024; s = 0; (void)clipmove(&x, &y, &z, &s, 300 << 14, 0, 64, 0, 0, CLIPMASK0); break;
 case 35: clipmoveboxtracenum = 4; s = 0; (void)clipmove(&x, &y, &z, &s, 1 << 20, 0, 64, 0, 0, 0); break;
 /* Walls moved without build_walls_moved: the host build's check of the
  * geometry caches stops (the box, then a grid; a moved wall that
  * changes neither is harmless and not reported). */
 case 36: (void)inside(512, 512, 0); wall[1].x = 2048; (void)inside(512, 512, 0); break;
 case 37: ring_world(32); (void)inside(0, 0, 0); wall[3].y -= 1000; (void)inside(0, 0, 0); break;
 case 38: build_sprite_passive_status(5); break;
 /* A sprite of a passive status that blocks; a status written without
  * changespritestat or build_sprites_restored: the host build's walk check. */
 case 40: a = (int16_t)insertsprite(0, 3); sprite[a].cstat = 1; sprite[a].x = 512; sprite[a].y = 512;
  getzrange(512, 512, -20000, 0, &o[0], &o[1], &o[2], &o[3], 64, CLIPMASK0); break;
 case 41: a = (int16_t)insertsprite(0, 0); sprite[a].statnum = 3;
  x = 100; y = 512; z = -1024; s = 0; (void)clipmove(&x, &y, &z, &s, 300 << 14, 0, 64, 0, 0, CLIPMASK0); break;
 }
}

/* 1 when the operation died through sys_error (exit status 1) with the text. */
static int rejected(int number, const char *text)
{
 int fd[2], status;
 pid_t child;
 char message[512];
 size_t used = 0;
 if (pipe(fd)) return 0;
 child = fork();
 if (child < 0) { close(fd[0]); close(fd[1]); return 0; }
 if (!child) {
  close(fd[0]); if (dup2(fd[1], 2) < 0) _exit(99); close(fd[1]);
  operation(number);
  _exit(0);
 }
 close(fd[1]);
 while (used < sizeof message - 1) {
  ssize_t n = read(fd[0], message + used, sizeof message - 1 - used);
  if (n < 0 && errno == EINTR) continue;
  if (n <= 0) break;
  used += (size_t)n;
 }
 message[used] = 0; close(fd[0]);
 while (waitpid(child, &status, 0) < 0) if (errno != EINTR) return 0;
 if (WIFEXITED(status) && WEXITSTATUS(status) == 1 && strstr(message, text)) return 1;
 fprintf(stderr, "world-strict FAIL operation %d: wanted \"%s\", exit %d, got \"%s\"\n", number, text,
  WIFEXITED(status) ? WEXITSTATUS(status) : -1, message);
 return 0;
}

static int32_t opaque_texel(int32_t tilenum, int32_t x, int32_t y) { (void)tilenum; (void)x; (void)y; return 0; }

int main(void)
{
 int count = (int)(sizeof expected / sizeof expected[0]), i, ok = 0;
 uint32_t outside;
 for (i = 0; i < count; ++i) ok += rejected(i, expected[i]);
 /* Not fatal in any build: a texel outside its tile, and a full clip scratch. */
 if (tw_tables_generate()) return 1;
 small_world();
 build_bind_texel(opaque_texel);
 outside = build_texel_outside();
 if (build_texel_transparent(0, 5, 5) != 0 || build_texel_outside() != outside + 1) { fprintf(stderr, "world-strict FAIL: texel outside\n"); return 1; }
 /* The control of the 3D Realms variant's full pool: Blood's variant returns -1. */
 if (fill_pool(BUILD_VARIANT_BLOOD) != 8 || Numsprites != 8) { fprintf(stderr, "world-strict FAIL: Blood's full pool\n"); return 1; }
 printf("world-strict: %d of %d fatal paths stop with their message; texel outside a tile is not fatal; "
        "a full sprite pool returns -1 in Blood's variant\n", ok, count);
 return ok != count;
}
