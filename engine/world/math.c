/* SPDX-License-Identifier: MIT */
/* Integer math of the Build API (docs/specs/build-math.md): table angle and
 * square root, the engine and game random generators, rotation, CRC-32. */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

const int16_t *sintable;
static const int16_t *arctan_table;  /* 640 entries; the upper half is the mirror, negated */
static const uint16_t *root_table;   /* T(i), 4096 entries */
int32_t randomseed;
uint32_t build_wrandstate = 1;

void build_bind_tables(const int16_t *sines, const int16_t *arctans, const uint16_t *roots)
{
 if (!sines || !arctans || !roots) sys_error("world: math tables missing");
 if ((((uintptr_t)sines | (uintptr_t)arctans | (uintptr_t)roots) & 1u)) sys_error("world: math tables must be 2-byte aligned");
 sintable = sines; arctan_table = arctans; root_table = roots;
}

static inline int32_t arctan_entry(int32_t index)
{ return index < 640 ? arctan_table[index] : -arctan_table[1279 - index]; }

int32_t getangle(int32_t xvect, int32_t yvect)
{
 /* The absolute value of -2147483648 does not exist: outside the domain.
  * Without the strict stop the nearest vector inside it is used. */
 if (xvect == INT32_MIN || yvect == INT32_MIN) {
  build_domain_fault("getangle");
  if (xvect == INT32_MIN) xvect = -INT32_MAX;
  if (yvect == INT32_MIN) yvect = -INT32_MAX;
 }
 if (xvect == 0) return yvect == 0 ? 0 : yvect > 0 ? 512 : 1536;
 if (yvect == 0) return xvect > 0 ? 0 : 1024;
 if (xvect == yvect) return xvect > 0 ? 256 : 1280;
 if (xvect == w_neg(yvect)) return xvect > 0 ? 1792 : 768;
 if (klabs(xvect) > klabs(yvect))
  return ((arctan_entry(640 + scale(160, yvect, xvect)) >> 6) + (xvect < 0 ? 1024 : 0)) & 2047;
 return ((arctan_entry(640 - scale(160, xvect, yvect)) >> 6) + 512 + (yvect < 0 ? 1024 : 0)) & 2047;
}

int32_t ksqrt(uint32_t num)
{
 /* k = ceil(bits(num >> 12) / 2), the pairs of bits to drop: found by
  * halving, since the VR4300 has no count-leading-zeros instruction
  * (__builtin_clz was a libgcc call: e4m5 4-player co-op, 340 calls a
  * tick from the game's ambient sound, 4.3% of the tick with ksqrt). */
 uint32_t high = num >> 12;
 int k = 0;
 if (high >= 1u << 16) { k = 8; high >>= 16; }
 if (high >= 1u << 8) { k += 4; high >>= 8; }
 if (high >= 1u << 4) { k += 2; high >>= 4; }
 if (high >= 1u << 2) { k += 1; high >>= 2; }
 k += high != 0;
 return root_table[num >> (2 * k)] >> (10 - k);
}

int32_t krand(void)
{
 /* The 3D Realms engine's generator (duke-sim.md 3.1); build-math.md's
  * otherwise. */
 if (world_3dr & WORLD_3DR_KRAND) randomseed = (int32_t)((uint32_t)randomseed * 27584621u + 1u);
 else randomseed = (int32_t)((uint32_t)randomseed * 1664525u + 221297u);
 return (int32_t)((uint32_t)randomseed >> 16);
}

int32_t wrand(void)
{
 build_wrandstate = build_wrandstate * 1103515245u + 12345u;
 return (int32_t)((build_wrandstate >> 16) & 0x7FFFu);
}

void wsrand(int seed) { build_wrandstate = (uint32_t)seed; }

void rotatepoint(vec2_t pivot, vec2_t p, int16_t daang, vec2_t *p2)
{
 int32_t c = sintable[(daang + 512) & 2047], s = sintable[daang & 2047];
 int32_t dx = w_sub(p.x, pivot.x), dy = w_sub(p.y, pivot.y);
 p2->x = w_add(dmulscale14(dx, c, w_neg(dy), s), pivot.x);
 p2->y = w_add(dmulscale14(dy, c, dx, s), pivot.y);
}

uint32_t Bcrc32(const void *data, int length, uint32_t crc)
{
 /* The reflected polynomial 0xEDB88320, four bits at a time. */
 static const uint32_t nibble[16] = {
  0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
  0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
 };
 const uint8_t *byte = data;
 crc = ~crc;
 while (length-- > 0) {
  crc ^= *byte++;
  crc = (crc >> 4) ^ nibble[crc & 15u];
  crc = (crc >> 4) ^ nibble[crc & 15u];
 }
 return ~crc;
}

fix16_t fix16_sdiv(fix16_t a, fix16_t b)
{
 uint64_t n = a < 0 ? (uint64_t)(-(int64_t)a) : (uint64_t)a;
 uint64_t d = b < 0 ? (uint64_t)(-(int64_t)b) : (uint64_t)b;
 uint64_t q;
 int negative = (a < 0) != (b < 0);
 if (!d) {
  if (!n) return 0;
  build_domain_fault("fix16_sdiv");
  return negative ? INT32_MIN : INT32_MAX;
 }
 q = ((n << 17) / d + 1u) >> 1;
 if (q > (uint64_t)INT32_MAX) return negative ? INT32_MIN : INT32_MAX;
 return negative ? -(fix16_t)q : (fix16_t)q;
}
