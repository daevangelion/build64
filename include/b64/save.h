/* SPDX-License-Identifier: MIT */
#ifndef B64_SAVE_H
#define B64_SAVE_H
#include <stdint.h>
/* Saved games (docs/formats/n64-save.md). Three layers:
 *   medium    plat/n64/save.c (the cart's FlashRAM), plat/host/save.c (a
 *             file with the same geometry and flash semantics), behind
 *             engine/save/medium.h
 *   store     slots on the medium: copies written to free sectors, each
 *             valid only once its checked header is written (power-cut
 *             safe: the slot's previous copy survives until then)
 *   image     the game's save stream as its difference from the map-start
 *             stream, compressed (engine/save/save_codec.c)
 * The store and the codec are code unit `save`; the resident calls below
 * reach it through code_call and need the unit loaded (engine/ui loads
 * it). Integer only; no allocation (callers pass the memory). */
#define B64_SAVE_SLOTS 2u
#define B64_SAVE_INFO_BYTES 80u   /* per copy, opaque to the store (engine/ui's slot description) */
enum { B64_SAVE_EMPTY, B64_SAVE_OK, B64_SAVE_CORRUPT };
typedef struct {
 uint8_t state;      /* B64_SAVE_* */
 uint32_t seq;       /* larger = newer, over all slots */
 uint32_t bytes;     /* payload bytes on the medium */
 uint8_t info[B64_SAVE_INFO_BYTES];
} b64_save_slot_t;
/* Unit `save` entry ops (b64_unit_save): engine/save/save_api.c is the
 * resident side. */
/* Probe the medium and scan its copies (boot, and the test controls'
 * simulated power-on). 0 = a medium is present. */
int b64_save_mount(void);
/* The largest payload a copy holds on the mounted medium: a copy takes
 * 1..3 sectors by its size, less its header page (49,024 B on the
 * FlashRAM). A write goes to sectors no slot's current copy holds (power-cut
 * safe) when there are enough; else it reclaims its own slot's copy first
 * (docs/formats/n64-save.md section 2). 0 without a medium. */
uint32_t b64_save_payload_max(void);
/* The slot table as of the last mount or finished write. */
void b64_save_slots(b64_save_slot_t out[B64_SAVE_SLOTS]);
/* Start writing `bytes` of payload (and its info) to `slot`; the payload
 * stays the caller's until the write ends. 0 started; -1 no medium, busy,
 * bad slot, or larger than b64_save_payload_max(). */
int b64_save_write_begin(uint32_t slot, const uint8_t info[B64_SAVE_INFO_BYTES], const uint8_t *payload,
                         uint32_t bytes);
/* Advance the write by medium operations for at most `budget_us` of this
 * frame. 1 = still writing, 0 = committed (slot table updated), -1 =
 * failed (the slot's previous copy stands). */
int b64_save_pump(uint32_t budget_us);
/* Read and verify a slot's payload into dst (16-byte aligned). Returns the
 * payload bytes, or -1 when the slot is not B64_SAVE_OK, its payload does
 * not fit `capacity`, or its check fails on this read. */
int32_t b64_save_read(uint32_t slot, uint8_t *dst, uint32_t capacity);
/* Test builds: the next write stops after `operations` medium operations
 * (erase or page program), as if the power were cut; b64_save_pump then
 * returns -1. 0 = no cut. */
void b64_save_test_cut(uint32_t operations);
/* Test builds: flip one bit of the payload of slot's current copy on the
 * medium (byte `offset` of the payload). 0 done. */
int b64_save_test_corrupt(uint32_t slot, uint32_t offset);
/* The codec (docs/formats/n64-save.md section 3): an LZ77 form of `bytes`
 * of src (the image's difference stream). Encode writes at most `capacity`
 * bytes and needs B64_SAVE_CODEC_WORK bytes of 16-byte aligned scratch;
 * returns the bytes written, -1 when they would not fit. Decode returns the
 * bytes produced, -1 for a malformed stream or more than `capacity`. */
#define B64_SAVE_CODEC_WORK 32768u
int32_t b64_save_encode(const uint8_t *src, uint32_t bytes, uint8_t *dst, uint32_t capacity, uint8_t *work);
int32_t b64_save_decode(const uint8_t *src, uint32_t bytes, uint8_t *dst, uint32_t capacity);
#endif
