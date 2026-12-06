/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): a custom map's slot image
 * checked (engine/res/mapload_overcheck.c) and its overlay mounted over
 * the pack (docs/formats/n64-custom.md 4, docs/specs/net-custommaps.md 4).
 * A failed rule refuses the join with its reason, never a fatal error. */
#include <string.h>
#include "b64/pack.h"
#include "b64/res.h"
#include "b64/mem.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/res/mapload.h"
#include "engine/res/overlay.h"
#include "engine/res/packint.h"
#include "engine/res/tileint.h"
#include "pack_bind.h"
static void refused(b64_overlay_call_t *c,const char *why)
{
 uint32_t n=0;
 while(why[n] && n<sizeof(c->why)-1u) { c->why[n]=why[n]; ++n; }
 c->why[n]=0; c->result=-1;
}
static void rom_read(void *dst,uint32_t offset,uint32_t bytes,void *context)
{
 const b64_overlay_call_t *c=context;
 pack_read_sync(dst,c->rom+offset,bytes);
}
/* The unit's part: the check, the mount, the overlay's map directory read
 * back through the pack (its check word) and matched to the header. */
void mapload_overlay(b64_overlay_call_t *c)
{
 uint8_t table[B64_PACK_OVERLAY_TABLE] __attribute__((aligned(16))), dir[64] __attribute__((aligned(16)));
 b64_overlay_limits_t lim; b64_mem_stats_t ms; b64_file_t f; uint32_t tb=0; size_t n;
 const tile_cache_t *tc=tiles_state();
 b64_pack_overlay_off();
#if B64_SW
 /* the half-resolution set (n64-tiles.md 6): a custom map's tile set is
  * full resolution only */
 if(tc->half) { refused(c,"custom maps need the Expansion Pak"); return; }
#endif
 b64_mem_stats(B64_MEM_map,&ms);
 lim.dir_room=tc->dir_room; lim.meta_room=tc->meta_room; lim.map_row=ms.budget;
 /* the cart's texel store and mask bitmaps, which a custom map's own follow */
 if(!b64_pack_has(B64_ID_TEXELS) || !b64_pack_has(21u)) { refused(c,"custom map: the cart has no tile store"); return; }
 b64_pack_find(B64_ID_TEXELS,&f); lim.texels=f.size;
 b64_pack_find(21u,&f); lim.mbits=f.size;
 if((c->rom&15u) || c->rom<B64_PACK_OFFSET) { refused(c,"custom map: slot address"); return; }
 if(b64_overlay_check(c,&lim,rom_read,c,table,&tb))return;
 b64_pack_overlay_on(c->rom+B64_SLOT_HEADER,table,tb);
 b64_pack_load(B64_ID_MAPS,dir,sizeof(dir));
 n=strlen(c->name);
 if(memcmp(dir,"B64D",4) || b64_be32(dir+8)!=1u || memcmp(dir+16,c->name,n) || (n<12u && dir[16u+n]) ||
    ((uint32_t)dir[28]<<8|dir[29])!=B64_ID_MAP || dir[30]) {
  b64_pack_overlay_off();
  refused(c,"custom map: overlay directory");
  return;
 }
 c->result=0;
 log_printf("overlay: mounted %s rom=%lu bytes=%lu sections=%lu\n",c->name,(unsigned long)c->rom,(unsigned long)c->bytes,
            (unsigned long)((tb-B64_FILE_HEADER)/B64_FILE_ENTRY));
}
