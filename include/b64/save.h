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
/* The settings record (docs/formats/n64-save.md section 4): the front
 * end's options as B64_SAVE_SETTINGS_BYTES opaque bytes, in a copy of its
 * own beside the two slots (store slot B64_SAVE_SETTINGS: one sector, no
 * payload, the record in the header's info block), versioned, checked and
 * tagged with the cart id of the UI section that wrote it. Read (`write`
 * 0): 0 and `data` filled when the mounted medium holds an intact record
 * of this version written by cart `cart`; -1 otherwise (none, damaged,
 * another version or cart): the caller keeps its defaults. Write: starts
 * writing `data` as the record (pumped by b64_save_pump as a slot's write;
 * the previous record stands until it commits); 0 started, -1 as
 * b64_save_write_begin. */
#define B64_SAVE_SETTINGS 2u
#define B64_SAVE_SETTINGS_BYTES 16u
int b64_save_settings(uint32_t cart, uint8_t data[B64_SAVE_SETTINGS_BYTES], int write);
/* Test builds: the save controls of route probes save-cut and save-corrupt
 * (engine/ui), decided, done and logged in the unit. `event`:
 * B64_SAVE_CONTROL_ARM, a write is about to begin (save-cut, second write:
 * it stops after 3 medium operations, its erase and two payload pages, as
 * if the power were cut; b64_save_pump then returns -1);
 * B64_SAVE_CONTROL_DONE, a write of `payload` bytes to `slot` committed
 * (save-corrupt, first write: one bit of the payload's byte payload/2 on
 * the medium flips, then power-on); B64_SAVE_CONTROL_FAILED, a write
 * failed (save-cut: power-on). `writes`: the writes committed so far.
 * Returns 1 when the probe does nothing at `event`, else b64_save_mount's
 * result after the control's power-on (0 = medium present). A shipping
 * build's unit does nothing (1). */
enum { B64_SAVE_CONTROL_ARM, B64_SAVE_CONTROL_DONE, B64_SAVE_CONTROL_FAILED };
int b64_save_test_control(uint32_t probe, uint32_t event, uint32_t slot, uint32_t writes, uint32_t payload);
/* The codec (docs/formats/n64-save.md section 3): an LZ77 form of `bytes`
 * of src (the image's difference stream). Encode writes at most `capacity`
 * bytes and needs B64_SAVE_CODEC_WORK bytes of 16-byte aligned scratch;
 * returns the bytes written, -1 when they would not fit. Decode returns the
 * bytes produced, -1 for a malformed stream or more than `capacity`. */
#define B64_SAVE_CODEC_WORK 32768u
int32_t b64_save_encode(const uint8_t *src, uint32_t bytes, uint8_t *dst, uint32_t capacity, uint8_t *work);
int32_t b64_save_decode(const uint8_t *src, uint32_t bytes, uint8_t *dst, uint32_t capacity);
/* The free-record rule (docs/formats/n64-save.md section 3.1): a free
 * record of a table the game lists (game_save_tables) is saved as the
 * base's bytes but for its keep ranges. Scan, while the saved state of a
 * `bytes` stream is live: the tables and their free-record bitmaps into
 * `work` (the codec's B64_SAVE_CODEC_WORK scratch, 16-byte aligned);
 * returns the free records (0 when the game lists none). Apply, to the
 * difference (stream XOR base) before the encode, with the same work:
 * clears the free records outside their keep ranges; returns their count. */
int32_t b64_save_free_scan(uint32_t bytes, uint8_t *work);
int32_t b64_save_free_apply(uint8_t *diff, uint32_t bytes, uint8_t *work);
/* The picanm records (docs/formats/n64-save.md section 3.1; resident, no
 * unit needed,
 * docs/specs/sw-sim.md 5.1): every tile number whose live picanm record
 * differs from the bound tile set's cooked one, B64_SAVE_ANIM_RECORD bytes
 * each (tile number big endian, then the record's 5 bytes), ascending.
 * `scratch` (16-byte aligned, b64_tiles_cooked_room() bytes at least) takes
 * the cooked table read from the pack; no read may be pending. Diff:
 * returns the records written to dst, -1 when they pass `capacity` or the
 * scratch does not fit. Restore: picanm becomes the cooked table, then the
 * `count` records; -1 (picanm untouched) for a tile number out of range or
 * out of order, or a scratch that does not fit. */
#define B64_SAVE_ANIM_RECORD 7u
int32_t b64_save_anim_diff(uint8_t *dst, uint32_t capacity, uint8_t *scratch, uint32_t bytes);
int32_t b64_save_anim_restore(const uint8_t *records, uint32_t count, uint8_t *scratch, uint32_t bytes);
#endif
