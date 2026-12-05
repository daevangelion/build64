/* SPDX-License-Identifier: MIT */
#ifndef B64_TEST_ROUTEINT_H
#define B64_TEST_ROUTEINT_H
#include <stdint.h>
#include "b64/route.h"
#include "b64/io.h"
/* engine/test/route.c's reader of a route longer than its image's head
 * (b64/route.h B64_ROUTE_EMBED), resident: read from the ROM in pieces.
 * Stream 0 the events (at open first the CRC's bytes, then every run),
 * 1 + k player k's runs; per stream two halves of a window in the I/O
 * staging pool. `blk`: the piece each half holds (-1 none). `counting`:
 * the open's own reads are not ticks that waited. */
typedef struct { uint32_t base, end; int32_t blk[2]; b64_io_req_t req[2]; uint8_t *buf; } route_stream_t;
typedef struct {
 route_stream_t s[1+B64_ROUTE_PORTS];
 uint32_t on, reads, waits, counting;
} route_rom_t;
extern route_rom_t route_rom;
/* The bytes at route offset `at` of stream s, landed; the next piece asked
 * for ahead. */
const uint8_t *route_piece(route_stream_t *s, uint32_t at);
#endif
