/* SPDX-License-Identifier: MIT */
#ifndef B64_SAVE_CALL_H
#define B64_SAVE_CALL_H
#include <stdint.h>
#include "b64/save.h"
/* The resident side (engine/save/api.c) and code unit `save`
 * (engine/save/save_entry.c) pass one call block: code_call carries only
 * the operation. */
/* SAVE_OP_CONTROL (test builds): budget = probe << 16 | event, capacity =
 * the writes committed, slot, bytes = the payload's size. */
enum { SAVE_OP_MOUNT = 1, SAVE_OP_MAX, SAVE_OP_SLOTS, SAVE_OP_WRITE, SAVE_OP_PUMP, SAVE_OP_READ, SAVE_OP_CONTROL,
       SAVE_OP_ENCODE, SAVE_OP_DECODE, SAVE_OP_SETTINGS, SAVE_OP_FREE_SCAN, SAVE_OP_FREE_APPLY };
typedef struct {
 uint32_t slot, bytes, capacity, budget;
 const uint8_t *info, *src;
 uint8_t *dst, *work;
 b64_save_slot_t *slots;
 int32_t result;
} save_call_t;
extern save_call_t save_call;
/* The codec (engine/save/save_codec.c, docs/formats/n64-save.md section 3). */
int32_t codec_encode(const uint8_t *src, uint32_t bytes, uint8_t *dst, uint32_t capacity, uint8_t *work);
int32_t codec_decode(const uint8_t *src, uint32_t bytes, uint8_t *dst, uint32_t capacity);
/* The free-record rule (engine/save/save_free.c). */
int32_t free_scan(uint32_t bytes, uint8_t *scratch, uint32_t capacity);
int32_t free_apply(uint8_t *d, uint32_t bytes, uint8_t *scratch);
#endif
