/* SPDX-License-Identifier: MIT */
/* Test support shared by the stand-alone host programs and the in-engine
 * self-test: the math tables by integer arithmetic and world storage. No
 * file access here; with TW_ARENA_BYTES defined, no heap either. */
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"
#include "engine/world/test/support.h"

/* ---- math tables by integer arithmetic ---- */
static int16_t sines[2048], arctans[640];
static uint16_t roots[4096];
#define PI_Q56 226375608064910088ull /* floor(pi * 2^56) */

/* (a * b) >> shift, 0 < shift < 64, for a result that fits 64 bits. */
static uint64_t mulshift(uint64_t a, uint64_t b, int shift)
{
 uint64_t al = a & 0xffffffffu, ah = a >> 32, bl = b & 0xffffffffu, bh = b >> 32;
 uint64_t ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
 uint64_t middle = (ll >> 32) + (lh & 0xffffffffu) + (hl & 0xffffffffu);
 uint64_t low = (ll & 0xffffffffu) | (middle << 32);
 uint64_t high = hh + (lh >> 32) + (hl >> 32) + (middle >> 32);
 return (low >> shift) | (high << (64 - shift));
}

/* Sine and cosine of x (Q56, 0 <= x <= pi/2) by their power series, Q56. */
static void sincos_q56(uint64_t x, uint64_t *sine, uint64_t *cosine)
{
 uint64_t x2 = mulshift(x, x, 56), term, plus, minus;
 unsigned k;
 for (term = x, plus = x, minus = 0, k = 1; term; ++k) {
  term = mulshift(term, x2, 56) / ((2u * k) * (2u * k + 1u));
  if (k & 1u) minus += term; else plus += term;
 }
 *sine = plus - minus;
 for (term = 1ull << 56, plus = term, minus = 0, k = 1; term; ++k) {
  term = mulshift(term, x2, 56) / ((2u * k - 1u) * (2u * k));
  if (k & 1u) minus += term; else plus += term;
 }
 *cosine = plus - minus;
}

/* CRC-32 of a table stored as little-endian 16-bit values. */
static uint32_t crc_le16(const void *table, unsigned count)
{
 const uint16_t *value = table;
 uint32_t crc = 0;
 unsigned i;
 for (i = 0; i < count; ++i) {
  uint8_t pair[2];
  pair[0] = (uint8_t)value[i]; pair[1] = (uint8_t)(value[i] >> 8);
  crc = Bcrc32(pair, 2, crc);
 }
 return crc;
}

int tw_tables_generate(void)
{
 int i;
 for (i = 0; i <= 512; ++i) {
  uint64_t x = (PI_Q56 >> 10) * (unsigned)i + (((PI_Q56 & 1023u) * (unsigned)i) >> 10), sine, cosine;
  sincos_q56(x, &sine, &cosine);
  /* trunc(16384 * sin + 0.0001), in Q48. */
  sines[i] = (int16_t)((16384u * (sine >> 8) + 28147497671ull) >> 48);
 }
 for (i = 513; i <= 1023; ++i) sines[i] = sines[1024 - i];
 for (i = 1024; i <= 2047; ++i) sines[i] = (int16_t)-sines[i - 1024];
 for (i = 0; i < 640; ++i) {
  /* -floor(atan(r) * 65536 / pi) with r = (1279 - 2i) / 320: the largest n
   * whose angle n * pi / 65536 has a tangent not above r. */
  uint32_t low = 0, high = 32767;
  while (low < high) {
   uint32_t n = (low + high + 1) >> 1;
   uint64_t x = (PI_Q56 >> 16) * n + (((PI_Q56 & 65535u) * n) >> 16), sine, cosine;
   sincos_q56(x, &sine, &cosine);
   if (320u * (sine >> 8) <= (uint64_t)(1279 - 2 * i) * (cosine >> 8)) low = n; else high = n - 1;
  }
  arctans[i] = (int16_t)-(int32_t)low;
 }
 build_sqrt_table(roots);
 /* The check values of docs/specs/build-math.md. */
 if (crc_le16(sines, 2048) != 0xEE1E7ABAu || crc_le16(arctans, 640) != 0xEE893D92u || crc_le16(roots, 4096) != 0x165E575Eu)
  return 1;
 build_bind_tables(sines, arctans, roots);
 return 0;
}

int tw_tables_equal(const int16_t *file_sines, const int16_t *file_arctans)
{ return !memcmp(file_sines, sines, sizeof sines) && !memcmp(file_arctans, arctans, sizeof arctans); }

void tw_tables_bind(const int16_t *file_sines, const int16_t *file_arctans)
{ build_bind_tables(file_sines, file_arctans, roots); }

/* ---- world storage ---- */
static sectortype *w_sectors;
static walltype *w_walls;
static spritetype *w_sprites;
static void *w_side, *w_clip;
static vec2_16_t *w_tilesiz;
static picanm_t *w_picanm;
static uint8_t *w_picsiz, *w_gotpic;
static build_counts_t w_counts;
int tw_discipline = BUILD_LISTS_TAIL;
int tw_variant = BUILD_VARIANT_BLOOD;
uint32_t tw_3dr_off;

#ifdef TW_ARENA_BYTES
static uint32_t arena[TW_ARENA_BYTES / 4];
static uint32_t arena_used;
static void release(void) { arena_used = 0; }
static void *zalloc(size_t bytes)
{
 void *p = (uint8_t *)arena + arena_used;
 bytes = (bytes + 15u) & ~(size_t)15u;
 if (bytes > sizeof arena - arena_used) sys_error("test: arena of %lu bytes exceeded", (unsigned long)sizeof arena);
 arena_used += (uint32_t)bytes;
 return memset(p, 0, bytes);
}
#else
#include <stdlib.h>
static void release(void)
{
 free(w_sectors); free(w_walls); free(w_sprites); free(w_side); free(w_clip);
 free(w_tilesiz); free(w_picanm); free(w_picsiz); free(w_gotpic);
}
static void *zalloc(size_t bytes)
{
 void *p = calloc(1, bytes ? bytes : 1);
 if (!p) sys_error("test: out of memory");
 return p;
}
#endif

void tw_world_new(int32_t sectors, int32_t walls, int32_t sprites, int32_t pool, int32_t tiles, int32_t cliplines)
{
 build_unbind_world();
 release();
 w_counts.numsectors = sectors; w_counts.numwalls = walls; w_counts.numsprites = sprites; w_counts.spritepool = pool;
 w_sectors = zalloc(sizeof(sectortype) * (size_t)sectors);
 w_walls = zalloc(sizeof(walltype) * (size_t)(walls + 1));
 w_sprites = zalloc(sizeof(spritetype) * (size_t)pool);
 w_side = zalloc(build_world_side_bytes(&w_counts));
 w_clip = zalloc(18u * (size_t)cliplines);
 w_tilesiz = zalloc(sizeof(vec2_16_t) * (size_t)tiles);
 w_picanm = zalloc(sizeof(picanm_t) * (size_t)tiles);
 w_picsiz = zalloc((size_t)tiles);
 w_gotpic = zalloc((size_t)bitmap_size(tiles));
 build_set_spritelists(tw_discipline);
 build_set_variant(tw_variant);
 world_3dr &= ~tw_3dr_off;
 build_bind_tiles(tiles, w_tilesiz, w_picanm, w_picsiz, w_gotpic);
 build_bind_clipscratch(w_clip, 18u * (uint32_t)cliplines);
 build_bind_world(&w_counts, w_sectors, w_walls, w_sprites, w_side);
}

void tw_world_rebind(int32_t sprites)
{
 w_counts.numsprites = sprites;
 build_bind_world(&w_counts, w_sectors, w_walls, w_sprites, w_side);
}
