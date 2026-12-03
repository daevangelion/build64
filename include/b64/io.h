/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
/* Ported from MIT ac3n64 04134cc. */
#ifndef B64_IO_H
#define B64_IO_H
#include <stdint.h>
#define B64_IO_REQUESTS 16
/* Caller retains the buffer until DONE or FAILED; no synchronous runtime API. */
typedef struct { uint8_t *dst; uint32_t offset, size, done; int state; } b64_io_req_t;
enum { B64_IO_IDLE, B64_IO_QUEUED, B64_IO_ACTIVE, B64_IO_DONE, B64_IO_FAILED };
enum { B64_IO_SUBMIT_INVALID=-1, B64_IO_SUBMIT_BUSY=-2 };
void b64_io_init(uint32_t cart_size);
/* 0 queued; INVALID rejects malformed/binding/duplicate requests. BUSY means
 * a valid request cannot enter a full queue; it remains untouched for retry. */
int b64_io_submit(b64_io_req_t *request);
/* The same, ahead of every queued request (behind the one in flight; tile
 * reads are single pieces): for reads with a deadline (audio). */
int b64_io_submit_first(b64_io_req_t *request);
void b64_io_frame(void);
void b64_io_pump(void);
uint32_t b64_io_frame_bytes(void);
/* Number of outstanding requests, queued or active; used to forbid rebinds. */
uint32_t b64_io_pending(void);
/* Loading state only: serve every queued request to DONE or FAILED, past
 * the frame's read budget (a load is not a frame). Each owner then finds
 * its request finished and its bytes in place, as after any frame. */
void b64_io_drain(void);
#endif
