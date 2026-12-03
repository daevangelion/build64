/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): the pack's mount (the file table
 * read and checked by engine/res/init_filetable.c, docs/formats/n64-pack.md). */
#include <string.h>
#include "b64/pack.h"
#include "b64/res.h"
#include "b64/mem.h"
#include "b64/limits.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/code/boot.h"
#include "engine/res/packint.h"
#include "pack_bind.h"
void init_pack_mount(void)
{
 static uint8_t head[B64_FILE_HEADER] __attribute__((aligned(16)));
 uint32_t bytes; uint8_t *data; b64_filetable_t *table=pack_table();
 if(b64_pack_present() || !B64_PACK_BYTES)return;
 if(sys_cart_size()<B64_PACK_OFFSET+B64_PACK_BYTES)
  sys_error("pack: cart of %lu bytes ends before the pack",(unsigned long)sys_cart_size());
 pack_read_sync(head,B64_PACK_OFFSET,B64_FILE_HEADER);
 bytes=b64_be32(head+12);
 if(memcmp(head,"B64F",4) || bytes<B64_FILE_HEADER || bytes>B64_FILE_HEADER+B64_FILE_ENTRY*B64_FILE_MAX)
  sys_error("pack: no file table at ROM offset %lu",(unsigned long)B64_PACK_OFFSET);
 data=b64_mem_alloc(B64_MEM_io,(bytes+15u)&~15u);
 pack_read_sync(data,B64_PACK_OFFSET,(bytes+15u)&~15u);
 if(b64_filetable_open(table,data,bytes) || table->pack_size!=B64_PACK_BYTES)
  sys_error("pack: invalid file table");
 pack_set_mounted();
 log_printf("pack: offset=%lu bytes=%lu sections=%lu\n",(unsigned long)B64_PACK_OFFSET,
  (unsigned long)table->pack_size,(unsigned long)table->count);
}
