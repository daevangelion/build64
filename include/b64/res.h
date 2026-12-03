/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc). */
#ifndef B64_RES_H
#define B64_RES_H
#include <stdint.h>
/* The resident file table (docs/architecture.md section 4.4), written by
 * tools/restab. All words big endian; read in place, no parse pass.
 *   header, 32 bytes
 *      0  "B64F"      4  version (2)      8  entry count (at most 1024)
 *     12  table bytes (32 + 24 * count)
 *     16  pack bytes (multiple of 16, at most 64 MiB)
 *     20  CRC-32 of bytes 0..19 followed by the entries
 *     24  0           28  0
 *   entry, 24 bytes, ids strictly increasing
 *      0  id (not 0)  4  offset           8  size (not 0)
 *     12  CRC-32 of the stored bytes
 *     16  stored bytes: the size when the section is stored as it is used;
 *         fewer when it is compressed (engine/res/lz.h)
 *     20  room: bytes a whole-section load needs at its destination, the
 *         size rounded up to 16, plus the stream's margin when compressed
 * Offsets count from the first byte of the table, are multiples of 16 and
 * increase with the id; stored sections do not overlap and end within the
 * pack. A lookup is one binary search; the read is one DMA of the stored
 * bytes rounded up to 16 (the builder pads every section with zeros). A
 * compressed section is read whole or not at all (b64_pack_load); `size`
 * is always the bytes the caller receives. */
#define B64_FILE_MAX 1024u
#define B64_FILE_HEADER 32u
#define B64_FILE_ENTRY 24u
typedef struct { const uint8_t *bytes; uint32_t count, pack_size; } b64_filetable_t;
typedef struct { uint32_t id, offset, size, crc, stored, room; } b64_file_t;
uint32_t b64_crc32(uint32_t crc, const uint8_t *bytes, uint32_t size);
uint32_t b64_be32(const uint8_t *bytes);
/* 0 when every rule above holds; -1 otherwise, with nothing published. */
int b64_filetable_open(b64_filetable_t *table, const uint8_t *bytes, uint32_t size);
int b64_file_find(const b64_filetable_t *table, uint32_t id, b64_file_t *out);
#endif
