/* SPDX-License-Identifier: MIT */
/* The settings record (include/b64/save.h, docs/formats/n64-save.md 4),
 * code unit `save`: B64_SAVE_SETTINGS_BYTES bytes of the front end's
 * options in the info block of the store's settings copy, with a magic, a
 * version, the writing cart's id and a CRC-32 of its own. */
#include <string.h>
#include "engine/save/store.h"
#include "b64/res.h"
#define VERSION 1u
/* Record offsets in the 80-byte info block. */
enum { R_MAGIC = 0, R_VERSION = 4, R_BYTES = 5, R_DATA = 8, R_CART = 68, R_CRC = 76 };
typedef char settings_fit[R_DATA + B64_SAVE_SETTINGS_BYTES <= R_CART && R_CRC + 4 == B64_SAVE_INFO_BYTES ? 1 : -1];
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
int settings_read(uint32_t cart, uint8_t out[B64_SAVE_SETTINGS_BYTES])
{
 uint8_t r[B64_SAVE_INFO_BYTES];
 if (store_settings_info(r) || memcmp(r + R_MAGIC, "B64O", 4) || r[R_VERSION] != VERSION ||
     r[R_BYTES] != B64_SAVE_SETTINGS_BYTES || b64_crc32(0, r, R_CRC) != b64_be32(r + R_CRC) || b64_be32(r + R_CART) != cart)
  return -1;
 memcpy(out, r + R_DATA, B64_SAVE_SETTINGS_BYTES);
 return 0;
}
int settings_write(uint32_t cart, const uint8_t data[B64_SAVE_SETTINGS_BYTES])
{
 uint8_t r[B64_SAVE_INFO_BYTES];
 memset(r, 0, sizeof(r));
 memcpy(r + R_MAGIC, "B64O", 4); r[R_VERSION] = VERSION; r[R_BYTES] = B64_SAVE_SETTINGS_BYTES;
 memcpy(r + R_DATA, data, B64_SAVE_SETTINGS_BYTES);
 put32(r + R_CART, cart); put32(r + R_CRC, b64_crc32(0, r, R_CRC));
 return store_settings_begin(r);
}
