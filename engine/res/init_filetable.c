/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc); the check word
 * also covers the header here. Layout: include/b64/res.h. The file table's
 * reader: on the cart code unit `init` (the pack's mount,
 * engine/res/init_pack.c). */
#include <string.h>
#include "b64/res.h"
#include "b64/limits.h"
int b64_filetable_open(b64_filetable_t *t, const uint8_t *p, uint32_t n)
{
 uint32_t count, i, last = 0, end;
 memset(t, 0, sizeof(*t));
 if (!p || n < B64_FILE_HEADER || memcmp(p, "B64F", 4) || b64_be32(p+4) != 2 ||
     b64_be32(p+12) != n || b64_be32(p+24) || b64_be32(p+28)) return -1;
 count = b64_be32(p+8); end = b64_be32(p+16);
 if (count > B64_FILE_MAX || n != B64_FILE_HEADER + B64_FILE_ENTRY*count ||
     end > B64_CART_BYTES || end < n || (end & 15u) ||
     b64_crc32(b64_crc32(0,p,20),p+B64_FILE_HEADER,n-B64_FILE_HEADER) != b64_be32(p+20)) return -1;
 for (i = 0; i < count; ++i) {
  const uint8_t *e = p + B64_FILE_HEADER + B64_FILE_ENTRY*i;
  uint32_t id = b64_be32(e), off = b64_be32(e+4), size = b64_be32(e+8), len = b64_be32(e+16), room = b64_be32(e+20);
  if (!id || (i && id <= last) || (off & 15u) || !len || len > end || off > end-len || off < n) return -1;
  /* As used: room is the padded size. Compressed: a stream header and
   * more, fewer bytes than the size, room for the padded stream. */
  if (!size || size > 0xfffffff0u || (room & 15u) || room < ((size+15u)&~15u) ||
      (len == size ? room != ((size+15u)&~15u) : len > size || len <= 16u || room < ((len+15u)&~15u))) return -1;
  if (i) {
   const uint8_t *prev = e-B64_FILE_ENTRY;
   if (off < b64_be32(prev+4)+b64_be32(prev+16)) return -1;
  }
  last = id;
 }
 t->bytes = p; t->count = count; t->pack_size = end;
 return 0;
}
