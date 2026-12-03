/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): the square root table of
 * docs/specs/build-math.md#ksqrt, built once at boot (engine/world/math.c
 * binds it). */
#include "b64/build.h"

void build_sqrt_table(uint16_t roots[4096])
{
 uint32_t i;
 for (i = 0; i < 4096u; ++i) {
  uint32_t v = (i << 18) + (1u << 17), root = 0, bit = 1u << 28;
  /* Exact integer square root of a value below 2^30. */
  while (bit) {
   if (v >= root + bit) { v -= root + bit; root = (root >> 1) + bit; }
   else root >>= 1;
   bit >>= 2;
  }
  roots[i] = (uint16_t)(2u * root);
 }
}
