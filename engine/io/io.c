/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
/* Ported from MIT ac3n64 04134cc: one DMA at a time, 4 KiB pieces,
 * 32 KiB per frame, completion publication only after the backend finishes. */
#include <string.h>
#include "b64/io.h"
#include "engine/core/sys.h"
static b64_io_req_t *queue[B64_IO_REQUESTS];
static unsigned head, count;
static uint32_t cart_bytes, frame_bytes, inflight;
/* The custom-map slot (sys_slot). In .bss, not .sbss: plat/n64/hot.ld
 * starts .bss on a chosen cache set after .sbss, so 16 more bytes of
 * .sbss cost the resident image a pad of up to 8 KiB. */
static uint32_t slot_at __attribute__((section(".bss.slot_at")));
static uint32_t slot_bytes __attribute__((section(".bss.slot_bytes")));
void b64_io_init(uint32_t size)
{
 if (size > B64_CART_BYTES) sys_error("io: cart exceeds 64 MiB");
 memset(queue, 0, sizeof(queue)); head = count = 0;
 cart_bytes = size; frame_bytes = inflight = 0;
 slot_at = sys_slot(&slot_bytes);
}
/* Within the ROM, or within the custom-map slot behind it. */
static int in_cart(uint32_t offset, uint32_t size)
{
 if (size <= cart_bytes && offset <= cart_bytes - size) return 1;
 return slot_bytes && offset >= slot_at && size <= slot_bytes && offset - slot_at <= slot_bytes - size;
}
static int check(b64_io_req_t *r)
{
 unsigned i;
 if (!r || !r->dst || !r->size || !in_cart(r->offset, r->size) ||
     ((uintptr_t)r->dst & 15u) || (r->offset & 1u) || (r->size & 1u)) return B64_IO_SUBMIT_INVALID;
 for (i = 0; i < count; ++i)
  if (queue[(head + i) % B64_IO_REQUESTS] == r) return B64_IO_SUBMIT_INVALID;
 if(count==B64_IO_REQUESTS)return B64_IO_SUBMIT_BUSY;
 return 0;
}
int b64_io_submit(b64_io_req_t *r)
{
 int result = check(r);
 if (result) return result;
 r->done = 0; r->state = B64_IO_QUEUED;
 queue[(head + count++) % B64_IO_REQUESTS] = r;
 return 0;
}
int b64_io_submit_first(b64_io_req_t *r)
{
 unsigned i, at;
 int result = check(r);
 if (result) return result;
 at = inflight ? 1u : 0u;
 for (i = count; i > at; --i)
  queue[(head + i) % B64_IO_REQUESTS] = queue[(head + i - 1) % B64_IO_REQUESTS];
 r->done = 0; r->state = B64_IO_QUEUED;
 queue[(head + at) % B64_IO_REQUESTS] = r; ++count;
 return 0;
}
void b64_io_frame(void) { frame_bytes = 0; sys_io_frame_begin(); }
void b64_io_pump(void)
{
 b64_io_req_t *r; uint32_t n; int result;
 if (!count) return;
 r = queue[head];
 if (inflight) {
  result = sys_read_poll();
  if (!result) return;
  if (result < 0) r->state = B64_IO_FAILED;
  else { r->done += inflight; r->state = r->done == r->size ? B64_IO_DONE : B64_IO_QUEUED; }
  inflight = 0;
  if (r->state == B64_IO_DONE || r->state == B64_IO_FAILED) {
   queue[head] = NULL; head = (head + 1) % B64_IO_REQUESTS; --count;
   return;
  }
 }
 if (frame_bytes >= B64_IO_FRAME) return;
 n = r->size - r->done;
 if (n > B64_IO_PIECE) n = B64_IO_PIECE;
 if (n > B64_IO_FRAME - frame_bytes) n = B64_IO_FRAME - frame_bytes;
 if (sys_read_start(r->dst + r->done, r->offset + r->done, n)) {
  r->state = B64_IO_FAILED; queue[head] = NULL;
  head = (head + 1) % B64_IO_REQUESTS; --count; return;
 }
 r->state = B64_IO_ACTIVE; inflight = n; frame_bytes += n;
}
uint32_t b64_io_frame_bytes(void) { return frame_bytes; }
uint32_t b64_io_pending(void) { return count; }
void b64_io_drain(void)
{
 while (count) {
  if (frame_bytes >= B64_IO_FRAME) b64_io_frame();
  b64_io_pump();
 }
}
