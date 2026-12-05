/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_LZ_H
#define B64_RES_LZ_H
#include <stdint.h>
/* The pack's section compression (docs/formats/n64-pack.md section 4):
 * a byte-oriented LZ decoded forward in place. The stored stream (16-byte
 * header "B64Z", raw bytes, margin, CRC-32 of the raw bytes; then the
 * sequences) sits at the end of a `room`-byte buffer, at room minus its
 * size rounded up to 16; the raw bytes are written from the buffer's start.
 * room is the raw size rounded up to 16 plus the header's margin, which the
 * cook computes so that no write reaches a byte not yet read; the decoder
 * checks that rule for every sequence, so no stream can make it write past
 * unread input, outside the buffer or beyond the raw size. Integer only. */
#define B64_LZ_HEADER 16u
enum {
 B64_LZ_OK = 0,
 B64_LZ_LAYOUT = -1,   /* room, stored and raw sizes do not fit together */
 B64_LZ_HEAD = -2,     /* header: magic, raw size or margin */
 B64_LZ_SHORT = -3,    /* a sequence runs past the stored bytes */
 B64_LZ_END = -4,      /* the last sequence names a match */
 B64_LZ_OFFSET = -5,   /* a match before the first raw byte */
 B64_LZ_LONG = -6,     /* more raw bytes than the header names */
 B64_LZ_OVERRUN = -7,  /* a write would reach stored bytes not yet read */
 B64_LZ_SIZE = -8      /* fewer raw bytes than the header names */
};
/* Decode the `stored` bytes at buf + room - pad16(stored) into buf[0..raw).
 * *crc receives the header's CRC-32 of the raw bytes (read before the
 * output overwrites it; the caller checks the raw bytes against it). The
 * bytes from raw to room are left as the stream left them. */
int b64_lz_decode(uint8_t *buf, uint32_t room, uint32_t stored, uint32_t raw, uint32_t *crc);
/* The same decode in parts (the renderer's cooked lists, a part per frame
 * within its time budget): begin checks the layout and the header as
 * b64_lz_decode does (0 or its code); each run decodes whole sequences
 * until at least `until` raw bytes are out: 1 more to come, 0 all `raw`
 * bytes decoded, or the code that b64_lz_decode would return. Between
 * runs the buffer is the caller's to keep untouched. */
typedef struct { uint8_t *buf; uint32_t at, end, out, raw; } b64_lz_t;
int b64_lz_begin(b64_lz_t *z, uint8_t *buf, uint32_t room, uint32_t stored, uint32_t raw, uint32_t *crc);
int b64_lz_run(b64_lz_t *z, uint32_t until);
#endif
