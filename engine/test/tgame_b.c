/* SPDX-License-Identifier: MIT */
/* Test game code unit (engine/test/units.def): one page; the test game keeps
 * a resident pointer to it across map starts (D18). */
#include <stdint.h>
static const uint8_t table_b[256] = {[0]=11,[255]=13};
uint32_t b64_unit_tgame_b(uint32_t value)
{ return value*5u+table_b[value&255u]; }
