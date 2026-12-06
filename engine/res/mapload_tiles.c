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
#include "b64/res.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/res/tileint.h"
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
/* The tables bound for `count` directory entries: numtiles is the larger of
 * the set's count and the game's tile_numbers (docs/specs/sw-sim.md 5.2);
 * the entries past the set's are 0 x 0 with no animation (n64-tiles.md 4).
 * The metadata as loaded holds picanm at 16 + pad16(4 count); bound for
 * `numbers` it moves up to 16 + pad16(4 numbers). Returns the anims. */
static uint8_t *tables_extend(tile_cache_t *tc,uint32_t count,uint32_t numbers)
{
 uint8_t *from=tc->meta+16u+pad16(4u*count),*to=tc->meta+16u+pad16(4u*numbers);
 if(numbers==count)return from;
 if(numbers>tc->tables || 16u+pad16(4u*numbers)+5u*numbers>tc->meta_room)
  sys_error("tiles: the game's %lu tile numbers, the boot's tables %lu",(unsigned long)numbers,(unsigned long)tc->tables);
 memmove(to,from,5u*count);
 memset(tc->meta+16u+4u*count,0,4u*(numbers-count));
 memset(to+5u*count,0,5u*(numbers-count));
 return to;
}
void mapload_tiles_bind(uint32_t tileset)
{
 tile_cache_t *const tc=tiles_state();
 b64_file_t dir; uint32_t count,numbers,i,bytes,store; uint8_t *anims;
 uint32_t dir_id=B64_ID_TILEDIR+2u*tileset;
 if(!tc->booted)sys_error("tiles: bind before boot");
 if(tc->bound && tc->tileset==tileset && tc->gen==b64_pack_overlay_gen())return;
 if(b64_io_pending())sys_error("tiles: bind while reads are pending");
 tc->bound=0;
 /* A custom map's own tiles: texels in the overlay, past the cart's store. */
 tc->ext_base=pad16(tc->texels.size); tc->ext.size=0;
 if(b64_pack_has(B64_ID_TEXELS_EXT))b64_pack_find(B64_ID_TEXELS_EXT,&tc->ext);
 store=tc->ext.size ? tc->ext_base+tc->ext.size : tc->texels.size;
#if B64_SW
 /* the half-resolution set (n64-tiles.md 6): its directory; the full
  * set's stays on the cart for the 2D layer's entries (stored as it is
  * used). Custom maps are refused without the Pak (mapload_overlay), so no
  * overlay's own tiles reach here. */
 tc->half_bits=NULL;
 if(tc->half) {
  if(tc->ext.size)sys_error("tiles: a custom map's tiles with the half-resolution set");
  b64_pack_find(dir_id,&tc->full_dir);
  if(tc->full_dir.stored!=tc->full_dir.size)sys_error("tiles: tile set %lu full directory is compressed",(unsigned long)tileset);
  dir_id=B64_ID_TILEDIR_HALF+2u*tileset;
  memset(tc->layer,0,LAYER_SLOTS*16u);
 }
#endif
 b64_pack_find(dir_id,&dir); bytes=pad16(dir.size);
 b64_pack_load(dir_id,tc->dir,tc->dir_room);
 b64_pack_load(B64_ID_TILEMETA+2u*tileset,tc->meta,tc->meta_room);
 count=b64_be32(tc->dir+8);
 if(memcmp(tc->dir,"B64T",4) || memcmp(tc->meta,"B64I",4) || b64_be32(tc->dir+4)!=TILE_VERSION || count>B64_TILE_MODEL_BASE ||
    b64_be32(tc->meta+4)!=TILE_VERSION || b64_be32(tc->meta+8)!=count || count>bytes/8u || 16u+8u*count+8u>bytes ||
    b64_be32(tc->dir+16u+8u*count)>(bytes-16u-8u*count-8u)/12u || b64_be32(tc->dir+12)!=store)
  sys_error("tiles: tile set %lu directory",(unsigned long)tileset);
#if B64_SW
 if(dir_id!=B64_ID_TILEDIR+2u*tileset) {
  /* the HALF bitmap after the second-entry table */
  uint32_t at=16u+8u*count+8u+12u*b64_be32(tc->dir+16u+8u*count);
  if(at+(count+7u)/8u>bytes)sys_error("tiles: tile set %lu half-resolution directory",(unsigned long)tileset);
  tc->half_bits=tc->dir+at;
 }
#endif
 b64_swap16(tc->meta+16,2u*count);
 numbers=b64_game_decl()->tile_numbers>count ? b64_game_decl()->tile_numbers : count;
 anims=tables_extend(tc,count,numbers);
 memset(tc->gotbits,0,bitmap_size(numbers));
 build_bind_tiles((int32_t)numbers,(vec2_16_t *)(void *)(tc->meta+16),(picanm_t *)(void *)anims,tc->sizes,tc->gotbits);
 for(i=0;i<numbers;++i)tileUpdatePicSiz((int32_t)i);
#if B64_SW
 tc->anim_crc=b64_crc32(0,anims,5u*numbers);
#endif
 tiles_reset_arena();
 tc->count=count; tc->tileset=tileset; tc->gen=b64_pack_overlay_gen(); tc->bound=1;
 tiles_keep_clear();
 if(numbers!=count)
  log_printf("tiles: bound set=%lu tiles=%lu numbers=%lu overlay_texels=%lu\n",(unsigned long)tileset,(unsigned long)count,
             (unsigned long)numbers,(unsigned long)tc->ext.size);
 else log_printf("tiles: bound set=%lu tiles=%lu overlay_texels=%lu\n",(unsigned long)tileset,(unsigned long)count,(unsigned long)tc->ext.size);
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
