/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): the map pack loader
 * (docs/formats/n64-map.md): one DMA chain brings the core section to its
 * final address in the map pool; the world tables are used in place. The
 * host swaps the tables to its byte order after the read. The loaded map's
 * description stays resident (engine/res/map.c). */
#include <string.h>
#include "b64/map.h"
#include "b64/pack.h"
#include "b64/tiles.h"
#include "b64/mem.h"
#include "b64/build.h"
#include "b64/io.h"
#include "b64/masks.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/res/mapload.h"
#include "engine/res/tileint.h"
/* Version 4 (Blood): a 144-byte header, horizon scale 65536. Version 5
 * (Shadow Warrior): 160 bytes, the horizon scale at 144 (n64-map.md 1). */
#define MAP_VERSION 4u
#define MAP_VERSION_SCALE 5u
#define MAP_HEADER 144u
#define MAP_HEADER_SCALE 160u
#define MAP_WIDE 1u          /* polygon entries are 16 bits */
#define CLIP_SCRATCH 13824u  /* collision clip lines: 768 x 18 bytes (build_bind_clipscratch) */
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
#if B64_HOST
/* layout: the byte width of each field in order. */
static void swap_records(uint8_t *p,uint32_t count,const char *layout)
{
 const char *field; uint8_t t;
 for(;count;--count)for(field=layout;*field;++field) {
  if(*field=='2') { t=p[0]; p[0]=p[1]; p[1]=t; }
  else if(*field=='4') { t=p[0]; p[0]=p[3]; p[3]=t; t=p[1]; p[1]=p[2]; p[2]=t; }
  p+=*field-'0';
 }
}
#else
#define swap_records(p,count,layout) ((void)0)
#endif
static uint32_t find_map(const char *name,uint32_t *tileset)
{
 b64_file_t file; uint8_t *dir; uint32_t count,i; size_t length=strlen(name);
 b64_pack_find(B64_ID_MAPS,&file);
 dir=b64_mem_alloc(B64_MEM_map,file.room);
 b64_pack_load(B64_ID_MAPS,dir,file.room);
 count=b64_be32(dir+8);
 if(memcmp(dir,"B64D",4) || file.size!=16u+16u*count)sys_error("map: map directory");
 for(i=0;i<count;++i) {
  const uint8_t *e=dir+16u+16u*i;
  if(length<=12 && !memcmp(e,name,length) && (length==12 || !e[length])) {
   *tileset=e[14]; return (uint32_t)e[12]<<8|e[13];
  }
 }
 sys_error("map: the pack has no map %s",name);
}
/* Every sector's polygons end at the next sector's first entry, each with
 * 3..B64_MAP_POLY_MAX distinct corners naming walls of the sector (numbers
 * relative to its wallptr, below its wallnum, the sector's walls within
 * the wall table); their number is the header's. */
static void check_polygons(const b64_map_t *m,const char *name,const sectortype *sec,int32_t numsectors,int32_t numwalls)
{
 const uint8_t *p8=m->polys; const uint16_t *p16=(const uint16_t *)(const void *)m->polys;
 uint32_t s,at,end,n,k,j,walls,count=0,corner[B64_MAP_POLY_MAX];
 if(m->polyfirst[0] || m->polyfirst[numsectors]!=m->polyentries)sys_error("map: %s polygon index",name);
 for(s=0;s<(uint32_t)numsectors;++s) {
  at=m->polyfirst[s]; end=m->polyfirst[s+1u];
  walls=sec[s].wallnum>0 ? (uint32_t)sec[s].wallnum : 0u;
  if(end<at)sys_error("map: %s polygon index",name);
  if(at<end && (sec[s].wallptr<0 || (int32_t)sec[s].wallptr+(int32_t)walls>numwalls))
   sys_error("map: %s sector %lu walls outside the wall table",name,(unsigned long)s);
  while(at<end) {
   n=m->polywide ? p16[at] : p8[at];
   if(n<3u || n>B64_MAP_POLY_MAX || n>=end-at)sys_error("map: %s sector %lu polygon of %lu corners",name,(unsigned long)s,(unsigned long)n);
   for(k=0;k<n;++k) {
    corner[k]=m->polywide ? p16[at+1u+k] : p8[at+1u+k];
    if(corner[k]>=walls)
     sys_error("map: %s sector %lu polygon names wall %lu of %lu",name,(unsigned long)s,(unsigned long)corner[k],
               (unsigned long)walls);
    for(j=0;j<k;++j)if(corner[j]==corner[k])
     sys_error("map: %s sector %lu polygon names wall %lu twice",name,(unsigned long)s,(unsigned long)corner[k]);
   }
   at+=n+1u; ++count;
  }
 }
 if(count!=m->polycount)sys_error("map: %s has %lu polygons, the header %lu",name,(unsigned long)count,
                                  (unsigned long)m->polycount);
}
const b64_map_t *mapload_map(const char *name)
{
 b64_map_t *const m=map_state();
 b64_file_t file; b64_mem_stats_t pool; build_counts_t counts; uint8_t *base,*more,*side;
 b64_pack_stats_t read; uint32_t id,tileset,offset[8],i,core,sprite_bytes,link_at,links,t[7],core_crc;
 uint32_t version,header;
 if(map_is_loaded())build_unbind_world();
 /* Reads still in flight (tile pieces, sound streams, a game's) land first;
  * then the tile cache starts empty for the new map. */
 b64_io_drain(); b64_tiles_drop();
 t[0]=sys_time_us(); b64_pack_stats(&read,1);
 map_set_loaded(0); b64_mem_reset(B64_MEM_map);
 id=find_map(name,&tileset);
 b64_mem_reset(B64_MEM_map);
 b64_pack_find(id,&file); core=pad16(file.size);
 base=b64_mem_alloc(B64_MEM_map,core);
 /* The section's own bytes are allocated; a compressed core's margin
  * (room beyond them) borrows the free row after it, which the sprite
  * table, the side tables and the scratch take next. */
 b64_mem_stats(B64_MEM_map,&pool);
 b64_pack_load(id,base,core+(pool.budget-pool.used));
 t[1]=sys_time_us(); b64_pack_stats(&read,0); core_crc=read.raw_crc;
 if(memcmp(base,"B64M",4) || file.size<MAP_HEADER)sys_error("map: %s is not a map section",name);
 version=b64_be32(base+4);
 if(version!=MAP_VERSION && version!=MAP_VERSION_SCALE)
  sys_error("map: %s has format version %lu, this engine reads %lu and %lu",name,(unsigned long)version,
            (unsigned long)MAP_VERSION,(unsigned long)MAP_VERSION_SCALE);
 header=version==MAP_VERSION ? MAP_HEADER : MAP_HEADER_SCALE;
 if(file.size<header)sys_error("map: %s is not a map section",name);
 if(b64_be32(base+8)!=file.size)sys_error("map: %s section size",name);
 memset(m,0,sizeof(*m));
 m->flags=b64_be32(base+12);
 counts.numsectors=(int32_t)b64_be32(base+16); counts.numwalls=(int32_t)b64_be32(base+20);
 counts.numsprites=(int32_t)b64_be32(base+24); counts.spritepool=(int32_t)b64_be32(base+28);
 m->visibility=(int32_t)b64_be32(base+32); m->parallaxtype=(int32_t)b64_be32(base+36);
 m->pskybits=(int32_t)b64_be32(base+40); m->tileset=b64_be32(base+44);
 m->startx=(int32_t)b64_be32(base+48); m->starty=(int32_t)b64_be32(base+52);
 m->startz=(int32_t)b64_be32(base+56); m->startang=(int32_t)b64_be32(base+60);
 m->startsect=(int32_t)b64_be32(base+64);
 /* sectors, walls, sprites, first polygons, polygons, (entries), tiles, (count) */
 for(i=0;i<8;++i)offset[i]=b64_be32(base+68u+4u*i);
 for(i=0;i<16;++i)m->pskyoff[i]=(int16_t)((uint16_t)base[100u+2u*i]<<8|base[101u+2u*i]);
 link_at=b64_be32(base+132); links=b64_be32(base+136); m->polycount=b64_be32(base+140);
 m->horizon_scale=header==MAP_HEADER ? 65536 : (int32_t)b64_be32(base+144);
 m->flatstat=header==MAP_HEADER_SCALE;
 m->polyentries=offset[5]; m->tilecount=offset[7];
 m->polywide=m->flags&MAP_WIDE ? 1u : 0u;
 if(counts.numsectors<1 || counts.numwalls<1 || counts.numsprites<0 || counts.spritepool<counts.numsprites ||
    counts.numsectors>16384 || counts.numwalls>16384 || counts.spritepool>16384 || m->tileset!=tileset ||
    m->pskybits<0 || m->pskybits>4 ||
    m->horizon_scale<=0 || m->horizon_scale>65536 ||
    offset[0]!=header || offset[1]!=offset[0]+pad16(40u*(uint32_t)counts.numsectors) ||
    offset[3]!=offset[1]+pad16(32u*((uint32_t)counts.numwalls+1u)) ||
    offset[4]!=offset[3]+pad16(2u*((uint32_t)counts.numsectors+1u)) ||
    m->polyentries>65535u || offset[6]!=offset[4]+pad16((m->polywide ? 2u : 1u)*m->polyentries) ||
    link_at!=offset[6]+pad16(2u*m->tilecount) || links>2u*(uint32_t)counts.numsectors+(uint32_t)counts.numwalls ||
    offset[2]!=link_at+pad16(20u*links) ||
    file.size!=offset[2]+pad16(44u*(uint32_t)counts.numsprites))
  sys_error("map: %s table layout",name);
 /* The sprites are last: the table grows in place to the pool size. */
 sprite_bytes=pad16(44u*(uint32_t)counts.spritepool);
 if(sprite_bytes>pad16(44u*(uint32_t)counts.numsprites)) {
  more=b64_mem_alloc(B64_MEM_map,sprite_bytes-pad16(44u*(uint32_t)counts.numsprites));
  if(more!=base+core)sys_error("map: sprite table is not contiguous");
 }
 swap_records(base+offset[0],(uint32_t)counts.numsectors,"22442222111122111111222");
 swap_records(base+offset[1],(uint32_t)counts.numwalls,"44222222111111222");
 swap_records(base+offset[2],(uint32_t)counts.numsprites,"4442211111111222222222" "2");
 b64_swap16(base+offset[3],(uint32_t)counts.numsectors+1u);
 if(m->polywide)b64_swap16(base+offset[4],m->polyentries);
 b64_swap16(base+offset[6],m->tilecount);
 swap_records(base+link_at,links,"2222444");
 t[2]=sys_time_us();
 m->polyfirst=(const uint16_t *)(const void *)(base+offset[3]);
 m->polys=base+offset[4];
 m->tiles=(const uint16_t *)(const void *)(base+offset[6]);
 m->links=(const b64_link_t *)(const void *)(base+link_at); m->linkcount=links;
 /* Floors and ceilings link sector to sector; a mirror (surface 2) or a
  * window (3) names its wall, which must be one of the sector's; a
  * window's start sector (pad) must be a sector. */
 for(i=0;i<links;++i) {
  const b64_link_t *l=&m->links[i]; const sectortype *s=(const sectortype *)(const void *)(base+offset[0]);
  if(l->sector<0 || l->sector>=counts.numsectors || l->target<0 || l->ceiling>B64_LINK_WINDOW ||
     (l->ceiling>=B64_LINK_MIRROR ? l->target<s[l->sector].wallptr || l->target>=s[l->sector].wallptr+s[l->sector].wallnum :
      l->target>=counts.numsectors) ||
     (l->ceiling==B64_LINK_WINDOW && l->pad>=(uint32_t)counts.numsectors))
   sys_error("map: %s link %lu",name,(unsigned long)i);
 }
 check_polygons(m,name,(const sectortype *)(const void *)(base+offset[0]),counts.numsectors,counts.numwalls);
 side=b64_mem_alloc(B64_MEM_map,build_world_side_bytes(&counts));
 build_bind_world(&counts,(sectortype *)(void *)(base+offset[0]),(walltype *)(void *)(base+offset[1]),
                  (spritetype *)(void *)(base+offset[2]),side);
 build_bind_clipscratch(b64_mem_alloc(B64_MEM_map,CLIP_SCRATCH),CLIP_SCRATCH);
 t[3]=sys_time_us();
 mapload_tiles_bind(tileset);
 t[4]=sys_time_us();
 b64_masks_bind(tileset); /* the simulation's texel query (engine/res/masks.c) */
 t[5]=sys_time_us();
 /* Every tile the map names must be in the store, drawable or empty. */
 for(i=0;i<m->tilecount;++i)if(!b64_tile_stored(m->tiles[i]))
  sys_error("map: %s needs tile %u, which the tile store does not hold",name,m->tiles[i]);
 t[6]=sys_time_us(); b64_pack_stats(&read,1);
 map_set_loaded(1);
 b64_mem_stats(B64_MEM_map,&pool);
 m->core_bytes=file.size; m->pool_bytes=pool.used;
 m->section=id; /* the game glue reads the records section (engine/res/mapload_glue.c) */
 log_printf("map: %s sectors=%ld walls=%ld sprites=%ld pool=%ld polygons=%lu tiles=%lu core=%lu map-pool=%lu\n",
  name,(long)counts.numsectors,(long)counts.numwalls,(long)counts.numsprites,(long)counts.spritepool,
  (unsigned long)m->polycount,(unsigned long)m->tilecount,(unsigned long)file.size,(unsigned long)pool.used);
 /* Emulated time of the load by phase; read/check/decode are the
  * whole-section loads (directory, core, tile set, mask directory).
  * core_crc: the CRC-32 of the core's bytes as used, checked on the host
  * and in test builds (a shipping cart prints the stream's own). */
 log_printf("map-load: %s us=%lu core=%lu swap=%lu bind=%lu tiles=%lu masks=%lu tilecheck=%lu sections=%lu "
  "read_bytes=%lu raw_bytes=%lu read_us=%lu check_us=%lu decode_us=%lu core_crc=%08lx\n",name,(unsigned long)(t[6]-t[0]),
  (unsigned long)(t[1]-t[0]),(unsigned long)(t[2]-t[1]),(unsigned long)(t[3]-t[2]),(unsigned long)(t[4]-t[3]),
  (unsigned long)(t[5]-t[4]),(unsigned long)(t[6]-t[5]),(unsigned long)read.sections,(unsigned long)read.read_bytes,
  (unsigned long)read.raw_bytes,(unsigned long)read.read_us,(unsigned long)read.check_us,(unsigned long)read.decode_us,
  (unsigned long)core_crc);
 return m;
}
