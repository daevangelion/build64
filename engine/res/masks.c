/* SPDX-License-Identifier: MIT */
/* The texel query from the cooked masks (docs/formats/n64-masks.md,
 * include/b64/masks.h). The cache is direct mapped: block b of the bits
 * section lives in slot b mod MASKS_SLOTS. A miss reads the block by one cart
 * read ahead of the queued reads (b64_io_submit_first) and waits for it,
 * so the simulation's answer is the same whatever the cache holds, and
 * tile and sound reads in flight are only delayed by one 64-byte read.
 * The bind is in code unit `mapload` (engine/res/mapload_masks.c). */
#include <string.h>
#include "b64/masks.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/build.h"
#include "engine/core/sys.h"
#include "engine/res/maskbits.h"
#include "engine/res/masksint.h"
masks_t masks_state;
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
static const uint8_t *fetch(uint32_t block,void *context)
{
 masks_t *const mk=&masks_state;
 uint32_t slot=block%MASKS_SLOTS,at=block*B64_MASK_BLOCK,bytes=B64_MASK_BLOCK; b64_io_req_t r;
 const b64_file_t *f=&mk->bits; uint32_t in=at;
 (void)context;
 if(mk->tag[slot]==block+1u)return mk->cache+slot*B64_MASK_BLOCK;
 if(mk->ext.size && at>=mk->ext_base) { f=&mk->ext; in=at-mk->ext_base; }
 /* The section is padded to 16 bytes on the cart: the last block may be short. */
 if(in>=pad16(f->size))sys_error("masks: block %lu past the bitmaps",(unsigned long)block);
 if(bytes>pad16(f->size)-in)bytes=pad16(f->size)-in;
 memset(&r,0,sizeof(r)); r.dst=mk->cache+slot*B64_MASK_BLOCK; r.offset=b64_pack_rom(f,in); r.size=bytes;
 mk->tag[slot]=0;
 while(b64_io_submit_first(&r)==B64_IO_SUBMIT_BUSY)b64_io_pump();
 if(r.state!=B64_IO_QUEUED)sys_error("masks: read rejected at %lu",(unsigned long)at);
 while(r.state==B64_IO_QUEUED || r.state==B64_IO_ACTIVE) {
  /* Not part of the frame's read budget: the simulation cannot wait for a frame. */
  if(b64_io_frame_bytes()>=B64_IO_FRAME)b64_io_frame();
  b64_io_pump();
 }
 if(r.state!=B64_IO_DONE)sys_error("masks: read failed at %lu",(unsigned long)at);
 mk->tag[slot]=block+1u; ++mk->stats.misses; mk->stats.bytes+=bytes;
 return mk->cache+slot*B64_MASK_BLOCK;
}
int32_t masks_query(int32_t tilenum,int32_t x,int32_t y)
{
 ++masks_state.stats.queries;
 /* a game's tile number past the set's (sw-sim.md 5.2): no texels, opaque as a texel outside */
 if((uint32_t)tilenum>=masks_state.count)return 0;
 return b64_mask_texel(masks_state.dir[tilenum],tilesiz[tilenum].y,x,y,fetch,NULL);
}
void b64_masks_stats(b64_masks_stats_t *out) { *out=masks_state.stats; }
