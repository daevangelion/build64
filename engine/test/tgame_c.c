/* SPDX-License-Identifier: MIT */
/* Test game code unit (engine/test/units.def): three pages of read-only data. */
#include <stdint.h>
static const uint8_t table_c[10000] = {[0]=17,[4999]=19,[9999]=23};
uint32_t b64_unit_tgame_c(uint32_t value)
{ return value*7u+table_c[value%sizeof(table_c)]+table_c[9999]; }
