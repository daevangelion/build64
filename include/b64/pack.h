/* SPDX-License-Identifier: MIT */
#ifndef B64_PACK_H
#define B64_PACK_H
#include <stdint.h>
#include "b64/res.h"
/* The cart pack (docs/formats/n64-pack.md): one file table followed by
 * every native section, bound into the ROM at B64_PACK_OFFSET. Section ids: */
enum {
 B64_ID_PALETTES = 1,  /* TPAL: lookup palettes */
 B64_ID_TABLES = 2,    /* TABL: math tables */
 B64_ID_TEXELS = 3,    /* TEXL: tile texel store (read by piece, never whole) */
 B64_ID_MAPS = 4,      /* MAPS: map directory */
 B64_ID_TEXELS_EXT = 9,  /* a custom map's overlay: its own tiles' texels, after TEXL (docs/formats/n64-custom.md) */
 B64_ID_MASKS_EXT = 10,  /* a custom map's overlay: its own tiles' mask bitmaps, after MBIT */
 B64_ID_TILEDIR = 16,  /* + 2 * tile set: TDIR */
 B64_ID_TILEMETA = 17, /* + 2 * tile set: TMET */
 B64_ID_MAP = 256      /* + 2 * map: core; + 1: the game's records */
};
/* Boot, once: read and validate the file table into the I/O staging pool.
 * A build without a pack mounts nothing; b64_pack_present() is then 0. */
void b64_pack_mount(void);
int b64_pack_present(void);
/* A custom map's overlay (docs/formats/n64-custom.md): a second file table
 * of `bytes` (at most B64_PACK_OVERLAY_TABLE) at ROM offset `rom`, already
 * checked (code unit `init`, engine/res/init_overlay.c). Until
 * b64_pack_overlay_off its sections take the place of the pack's of the
 * same id; b64_pack_overlay_gen changes at every on and off. */
#define B64_PACK_OVERLAY_TABLE (32u + 24u * 12u)
void b64_pack_overlay_on(uint32_t rom, const uint8_t *table, uint32_t bytes);
void b64_pack_overlay_off(void);
uint32_t b64_pack_overlay_gen(void);
/* Fatal, naming the id, when the section is absent. out->size is the
 * section's bytes as used; out->room the bytes b64_pack_load needs. */
void b64_pack_find(uint32_t id, b64_file_t *out);
int b64_pack_has(uint32_t id);
/* ROM offset of a byte of a section stored as it is used (fatal for a
 * compressed one). */
uint32_t b64_pack_rom(const b64_file_t *file, uint32_t offset);
/* Loading state only (no frame is being drawn): read a whole section to a
 * 16-byte aligned address by a chain of DMA pieces and check its CRC; a
 * compressed section is decoded in place (docs/formats/n64-pack.md 4).
 * `capacity` is the room at dst, at least the file's `room`: the size
 * rounded up to 16, plus the stream's margin when compressed. The bytes
 * from size to the next multiple of 16 are zero; those beyond, up to room,
 * are left undefined. */
void b64_pack_load(uint32_t id, void *dst, uint32_t capacity);
/* The same for part of a section (no CRC): offset and bytes multiples of
 * 16; sections stored as they are used only. */
void b64_pack_load_part(const b64_file_t *file, uint32_t offset, void *dst, uint32_t bytes);
/* Time spent by whole-section loads since the last reset (emulated
 * microseconds on the cart): cart reads, check words (stored and
 * decoded), decoding; raw_bytes counts the decoded bytes; raw_crc is the
 * checked CRC-32 of the last section's bytes as used. */
typedef struct { uint32_t sections, read_bytes, raw_bytes, read_us, check_us, decode_us, raw_crc; } b64_pack_stats_t;
void b64_pack_stats(b64_pack_stats_t *out, int reset);
/* Words of a section used in place: big endian on the cart, native after
 * the host's load-time swap. */
#if B64_HOST
void b64_swap16(void *words, uint32_t count);
void b64_swap32(void *words, uint32_t count);
#else
#define b64_swap16(words, count) ((void)0)
#define b64_swap32(words, count) ((void)0)
#endif
#endif
