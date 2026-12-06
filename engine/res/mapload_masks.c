/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): the texel masks' bind
 * (docs/formats/n64-masks.md, include/b64/masks.h): the tile set's
 * directory read into the map pool and checked, the block cache carved,
 * the query (engine/res/masks.c) installed. */
#include <string.h>
#include "b64/masks.h"
#include "b64/pack.h"
#include "b64/mem.h"
#include "b64/build.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/res/maskbits.h"
#include "engine/res/masksint.h"
#include "engine/res/tileint.h"
#define ID_DIR 20u   /* + 2 * tile set */
#define ID_BITS 21u  /* both tile sets' bitmaps */
#define EXT_ALIGN 64u /* B64_MASK_BLOCK: no block spans the cart's bitmaps and a custom map's */
#define VERSION 2u
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
void b64_masks_bind(uint32_t tileset)
{
 masks_t *const mk=&masks_state;
 b64_file_t file; uint8_t *head; uint32_t bad,end,tiles=tiles_state()->count;
 build_bind_texel(NULL);
 if(!b64_pack_has(ID_DIR+2u*tileset) || !b64_pack_has(ID_BITS))
  sys_error("masks: the pack has no texel masks for tile set %lu",(unsigned long)tileset);
 b64_pack_find(ID_DIR+2u*tileset,&file);
 head=b64_mem_alloc(B64_MEM_map,file.room);
 b64_pack_load(ID_DIR+2u*tileset,head,file.room);
 b64_pack_find(ID_BITS,&mk->bits);
 mk->ext_base=(pad16(mk->bits.size)+EXT_ALIGN-1u)&~(EXT_ALIGN-1u); mk->ext.size=0;
 if(b64_pack_has(B64_ID_MASKS_EXT))b64_pack_find(B64_ID_MASKS_EXT,&mk->ext);
 end=mk->ext.size ? mk->ext_base+mk->ext.size : mk->bits.size;
 mk->count=b64_be32(head+8);
 if(memcmp(head,"B64K",4) || b64_be32(head+4)!=VERSION || file.size!=pad16(B64_MASK_HEADER+4u*mk->count) ||
    b64_be32(head+12)>end || mk->count!=tiles)
  sys_error("masks: tile set %lu directory (%lu tiles, the set has %lu)",(unsigned long)tileset,(unsigned long)mk->count,(unsigned long)tiles);
 b64_swap32(head+B64_MASK_HEADER,mk->count);
 mk->dir=(const uint32_t *)(const void *)(head+B64_MASK_HEADER);
 bad=(uint32_t)b64_mask_check(mk->dir,mk->count,tilesiz,b64_be32(head+12));
 if(bad!=UINT32_MAX)sys_error("masks: tile set %lu entry of tile %lu",(unsigned long)tileset,(unsigned long)bad);
 mk->cache=b64_mem_alloc(B64_MEM_map,MASKS_SLOTS*B64_MASK_BLOCK);
 mk->tag=b64_mem_alloc(B64_MEM_map,MASKS_SLOTS*4u);
 memset(mk->tag,0,MASKS_SLOTS*4u);
 build_bind_texel(masks_query);
 log_printf("masks: set=%lu tiles=%lu bits=%lu directory=%lu cache=%lu\n",(unsigned long)tileset,(unsigned long)mk->count,
            (unsigned long)mk->bits.size,(unsigned long)file.size,(unsigned long)(MASKS_SLOTS*(B64_MASK_BLOCK+4u)));
}
