/* SPDX-License-Identifier: MIT */
#ifndef B64_SAVE_STORE_H
#define B64_SAVE_STORE_H
#include <stdint.h>
#include "b64/save.h"
/* The slot store (docs/formats/n64-save.md section 2), code unit `save`:
 * the functions behind include/b64/save.h, same contracts, called by the
 * unit's entry (engine/save/save_entry.c), never by resident code. Its
 * state is resident (writable data stays out of units). */
int store_mount(void);
uint32_t store_payload_max(void);
void store_slots(b64_save_slot_t out[B64_SAVE_SLOTS]);
int store_write_begin(uint32_t slot, const uint8_t *info, const uint8_t *payload, uint32_t bytes);
int store_pump(uint32_t budget_us);
int32_t store_read(uint32_t slot, uint8_t *dst, uint32_t capacity);
void store_test_cut(uint32_t operations);
int store_test_corrupt(uint32_t slot, uint32_t offset);
/* The settings copy (store slot B64_SAVE_SETTINGS, no payload): its info
 * block when the mounted copy is intact (0), -1 none; and its write,
 * pumped by store_pump. */
int store_settings_info(uint8_t info[B64_SAVE_INFO_BYTES]);
int store_settings_begin(const uint8_t info[B64_SAVE_INFO_BYTES]);
/* The record in that info block (engine/save/save_settings.c): the
 * contract of b64_save_settings, reading and writing. */
int settings_read(uint32_t cart, uint8_t out[B64_SAVE_SETTINGS_BYTES]);
int settings_write(uint32_t cart, const uint8_t data[B64_SAVE_SETTINGS_BYTES]);
#endif
