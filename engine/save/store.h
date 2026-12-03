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
#endif
