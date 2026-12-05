/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): the tile set's bind (its
 * directory and metadata into the rooms the boot carved, the Build API's
 * tile tables bound to them, the cache emptied), the cache's drop before a
 * map loads and the check that a map's tiles are in the store. */
#include <string.h>
#include "b64/tiles.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/build.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/res/tileint.h"
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
void mapload_tiles_bind(uint32_t tileset)
{
 tile_cache_t *const tc=tiles_state();
 b64_file_t dir; uint32_t count,i,bytes,store; uint8_t *anims;
 if(!tc->booted)sys_error("tiles: bind before boot");
 if(tc->bound && tc->tileset==tileset && tc->gen==b64_pack_overlay_gen())return;
 if(b64_io_pending())sys_error("tiles: bind while reads are pending");
 tc->bound=0;
 /* A custom map's own tiles: texels in the overlay, past the cart's store. */
 tc->ext_base=pad16(tc->texels.size); tc->ext.size=0;
 if(b64_pack_has(B64_ID_TEXELS_EXT))b64_pack_find(B64_ID_TEXELS_EXT,&tc->ext);
 store=tc->ext.size ? tc->ext_base+tc->ext.size : tc->texels.size;
 b64_pack_find(B64_ID_TILEDIR+2u*tileset,&dir); bytes=pad16(dir.size);
 b64_pack_load(B64_ID_TILEDIR+2u*tileset,tc->dir,tc->dir_room);
 b64_pack_load(B64_ID_TILEMETA+2u*tileset,tc->meta,tc->meta_room);
 count=b64_be32(tc->dir+8);
 if(memcmp(tc->dir,"B64T",4) || memcmp(tc->meta,"B64I",4) || b64_be32(tc->dir+4)!=TILE_VERSION || count>B64_TILE_MODEL_BASE ||
    b64_be32(tc->meta+4)!=TILE_VERSION || b64_be32(tc->meta+8)!=count || count>bytes/8u || 16u+8u*count+8u>bytes ||
    b64_be32(tc->dir+16u+8u*count)>(bytes-16u-8u*count-8u)/12u || b64_be32(tc->dir+12)!=store)
  sys_error("tiles: tile set %lu directory",(unsigned long)tileset);
 anims=tc->meta+16u+pad16(4u*count);
 b64_swap16(tc->meta+16,2u*count);
 memset(tc->gotbits,0,bitmap_size(count));
 build_bind_tiles((int32_t)count,(vec2_16_t *)(void *)(tc->meta+16),(picanm_t *)(void *)anims,tc->sizes,tc->gotbits);
 for(i=0;i<count;++i)tileUpdatePicSiz((int32_t)i);
 tiles_reset_arena();
 tc->count=count; tc->tileset=tileset; tc->gen=b64_pack_overlay_gen(); tc->bound=1;
 tiles_keep_clear();
 log_printf("tiles: bound set=%lu tiles=%lu overlay_texels=%lu\n",(unsigned long)tileset,(unsigned long)count,(unsigned long)tc->ext.size);
}
void b64_tiles_drop(void)
{
 if(!tiles_state()->booted)return;
 tiles_reset_arena();
 tiles_keep_clear();
 log_printf("tiles: dropped\n");
}
int b64_tile_stored(int32_t tile)
{
 const tile_cache_t *const tc=tiles_state();
 if(!tc->bound || tile<0 || (uint32_t)tile>=tc->count)return 0;
 return (tc->dir[16u+8u*(uint32_t)tile]>>4)!=B64_TILE_NONE;
}
