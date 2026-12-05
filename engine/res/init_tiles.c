/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): the tile cache's boot. Carves the
 * `tiles` pool (docs/formats/n64-tiles.md, docs/design/tile-cache.md): the
 * lookup palettes, room for the larger tile set's directory and metadata,
 * the Build API's picsiz and gotpic arrays, the cache's own tables, the
 * voxel model section when the pack has one, then the arena. */
#include <string.h>
#include "b64/tiles.h"
#include "b64/pack.h"
#include "b64/mem.h"
#include "b64/build.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/res/tileint.h"
#ifdef B64_BAKE
#include "engine/render/bake.h"
#endif
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
/* The larger tile set's load room for section `base`; *bytes (if not
 * NULL) its larger size as used, rounded up to 16. */
static uint32_t section_room(uint32_t base,uint32_t *bytes)
{
 b64_file_t file; uint32_t room=0,size=0,set;
 for(set=0;set<2;++set)if(b64_pack_has(base+2u*set)) {
  b64_pack_find(base+2u*set,&file);
  if(file.room>room)room=file.room;
  if(pad16(file.size)>size)size=pad16(file.size);
 }
 if(!room)sys_error("tiles: the pack has no tile set (section %lu)",(unsigned long)base);
 if(bytes)*bytes=size;
 return room;
}
/* The model section as loaded, every field in range (fatal otherwise). */
static void models_bind(const tile_cache_t *tc,const uint8_t *p,uint32_t size)
{
 tile_models_t *md=tiles_models(); uint32_t count,tiles,at,i,k;
 if(size<16u || memcmp(p,"B64M",4) || be32(p+4)!=MODEL_VERSION)sys_error("tiles: model section header");
 count=be32(p+8); tiles=be32(p+12);
 if(count>B64_TILE_MODELS || tiles>65536u)sys_error("tiles: model section counts");
 at=pad16(16u+4u*tiles);
 if(size!=at+MODEL_RECORD*count)sys_error("tiles: model section size");
 for(i=0;i<tiles;++i) {
  uint32_t tile=be16(p+16u+4u*i),model=be16(p+18u+4u*i);
  if((i && tile<=be16(p+12u+4u*i)) || model>=count || !be16(p+at+MODEL_RECORD*model))
   sys_error("tiles: model section tile row %lu",(unsigned long)i);
 }
 for(i=0;i<count;++i) {
  const uint8_t *r=p+at+MODEL_RECORD*i;
  if(!be16(r))continue;
  for(k=0;k<MODEL_VIEWS;++k) {
   const uint8_t *v=r+16u+MODEL_VIEW*k; uint32_t word=be32(v),format=word>>28;
   if((format!=B64_TILE_CI8 && format!=B64_TILE_CI4 && format!=B64_TILE_EMPTY) ||
      ((word>>24)&15u&~(uint32_t)(B64_TILE_MASKED|B64_TILE_POINT)) || v[6] || v[7] || !be16(v+8) ||
      ((word&0xffffffu)<<4)>=pad16(tc->texels.size))
    sys_error("tiles: model %lu view %lu",(unsigned long)i,(unsigned long)k);
  }
 }
 md->rows=p+16; md->records=p+at; md->count=count; md->tiles=tiles;
 log_printf("tiles: models=%lu model-tiles=%lu model-bytes=%lu\n",(unsigned long)count,(unsigned long)tiles,
  (unsigned long)size);
}
void init_tiles_boot(void)
{
 tile_cache_t *const tc=tiles_state();
 b64_file_t file,models; b64_mem_stats_t pool; uint8_t *p,*model_bytes=NULL; uint32_t max_tiles,dir_bytes,i;
 if(tc->booted || !b64_pack_present())return;
 b64_pack_find(B64_ID_PALETTES,&file);
 p=b64_mem_alloc(B64_MEM_tiles,file.room);
 b64_pack_load(B64_ID_PALETTES,p,file.room);
 tc->variants=b64_be32(p+12);
 if(memcmp(p,"B64P",4) || b64_be32(p+4)!=TILE_VERSION || b64_be32(p+8)!=LOOKUPS || !tc->variants ||
    tc->variants>BASE_IDS || file.size!=TLUT_AT+512u*LOOKUPS*tc->variants)
  sys_error("tiles: lookup palette section");
 for(i=0;i<BASE_IDS;++i)if(p[VARIANT_AT+i]>=tc->variants)sys_error("tiles: lookup palette section");
 tc->palettes=p; tc->tlut_base=p+TLUT_AT; tc->variant=0;
 tc->dir_room=section_room(B64_ID_TILEDIR,&dir_bytes); tc->meta_room=section_room(B64_ID_TILEMETA,NULL);
 tc->dir=b64_mem_alloc(B64_MEM_tiles,tc->dir_room);
 tc->meta=b64_mem_alloc(B64_MEM_tiles,tc->meta_room);
 max_tiles=(dir_bytes-16u)/8u;
 tc->sizes=b64_mem_alloc(B64_MEM_tiles,max_tiles);
 tc->gotbits=b64_mem_alloc(B64_MEM_tiles,bitmap_size(max_tiles));
 tc->blocks=b64_mem_alloc(B64_MEM_tiles,BLOCKS*sizeof(block_t));
 tc->buckets=b64_mem_alloc(B64_MEM_tiles,BUCKETS*sizeof(uint16_t));
 tc->tluts=b64_mem_alloc(B64_MEM_tiles,TLUTS*32u);
 tc->tlut_key=b64_mem_alloc(B64_MEM_tiles,TLUTS*sizeof(uint32_t));
 tc->tlut_frame=b64_mem_alloc(B64_MEM_tiles,TLUTS*sizeof(uint32_t));
 if(b64_pack_has(MODEL_SECTION)) {
  b64_pack_find(MODEL_SECTION,&models);
  model_bytes=b64_mem_alloc(B64_MEM_tiles,models.room);
  b64_pack_load(MODEL_SECTION,model_bytes,models.room);
 }
#ifdef B64_BAKE
 /* the static lists' cache and its tables (engine/render/bake.c): the `lists` row */
 r_bake_region=b64_mem_alloc(B64_MEM_lists,BAKE_REGION_BYTES);
#endif
 b64_mem_stats(B64_MEM_tiles,&pool);
 tc->arena_bytes=(pool.budget-pad16(pool.used))&~15u;
 if(tc->arena_bytes>(0xffffu<<4))tc->arena_bytes=0xffffu<<4;
 tc->arena=b64_mem_alloc(B64_MEM_tiles,tc->arena_bytes);
 tc->stats.arena_bytes=tc->arena_bytes;
 b64_pack_find(B64_ID_TEXELS,&tc->texels);
 if(model_bytes)models_bind(tc,model_bytes,models.size);
 tiles_reset_arena(); tc->booted=1; tc->tileset=UINT32_MAX;
 log_printf("tiles: tables=%lu arena=%lu texel-store=%lu\n",(unsigned long)(pool.budget-tc->arena_bytes),
  (unsigned long)tc->arena_bytes,(unsigned long)tc->texels.size);
}
