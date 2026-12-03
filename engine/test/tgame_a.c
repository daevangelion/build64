/* SPDX-License-Identifier: MIT */
/* Test game code unit (engine/test/units.def): two pages of read-only data. */
#include <stdint.h>
static const uint8_t table_a[6000] = {[0]=3,[2999]=5,[5999]=7};
uint32_t b64_unit_tgame_a(uint32_t value)
{ return value*3u+table_a[value%sizeof(table_a)]+table_a[5999]; }
