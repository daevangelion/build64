/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
/* Originally MIT ac3n64 04134cc; stock-memory and bus limits. */
#ifndef B64_LIMITS_H
#define B64_LIMITS_H
#define B64_RDRAM_BYTES (4u * 1024u * 1024u)
#define B64_CART_BYTES (64u * 1024u * 1024u)
#define B64_LOG_RING_BYTES 4096u
#define B64_LOG_LINE_MAX 512
#define B64_WIDTH 320
#define B64_HEIGHT 240
#define B64_TICK_HZ 30u
#define B64_IO_PIECE 4096u
#define B64_IO_FRAME 32768u
#define B64_ROUTE_MAX 65536u
#define B64_SCENE_TICKS_MAX 600u
#endif
