/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): the map records handed to
 * game_map_start (docs/formats/n64-map.md section 5), and the unit's entry. */
#include <string.h>
#include "b64/game.h"
#include "b64/map.h"
#include "b64/pack.h"
#include "b64/build.h"
#include "b64/mem.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/res/mapload.h"
#include "engine/res/tileint.h"
#define RECORDS_VERSION 4u
#define RECORDS_HEADER 48u
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
void mapload_game_map(const char *name,game_map_t *out)
{
 static const uint32_t record[3]={60u,24u,56u};
 const b64_map_t *m; b64_file_t file; b64_mem_stats_t pool; const uint8_t *table[3];
 uint8_t *r; uint32_t id,count[3],limit[3],at=RECORDS_HEADER,version,growth,i;
 m=mapload_map(name);
 id=m->section+1u;
 if(!b64_pack_has(id))sys_error("game: map %s has no game records section %lu",name,(unsigned long)id);
 b64_pack_find(id,&file);
 r=b64_map_alloc(file.room);
 b64_pack_load(id,r,file.room);
 if(file.size<RECORDS_HEADER || memcmp(r,"B64X",4))sys_error("game: map %s records section is not B64X",name);
 if(b64_be32(r+4)!=RECORDS_VERSION)
  sys_error("game: map %s records have version %lu, this engine reads %lu",name,(unsigned long)b64_be32(r+4),
            (unsigned long)RECORDS_VERSION);
 limit[0]=(uint32_t)numsectors; limit[1]=(uint32_t)numwalls; limit[2]=(uint32_t)Numsprites;
 for(i=0;i<3;++i) {
  count[i]=b64_be32(r+12u+4u*i);
  if(count[i]>limit[i])sys_error("game: map %s has %lu records of table %lu for %lu owners",name,
                                 (unsigned long)count[i],(unsigned long)i,(unsigned long)limit[i]);
  table[i]=r+at; at+=pad16(record[i]*count[i]);
 }
 growth=b64_be32(r+24); version=b64_be32(r+28);
 if(b64_be32(r+8)!=file.size || at!=file.size || b64_be32(r+44) || growth>65535u || (version!=0x0603u && version!=0x0700u))
  sys_error("game: map %s records layout",name);
 memset(out,0,sizeof(*out));
 strncpy(out->name,name,sizeof(out->name)-1u);
 out->version=version; out->mark=b64_be32(r+32); out->revision=(int32_t)b64_be32(r+36); out->crc=b64_be32(r+40);
 out->startx=m->startx; out->starty=m->starty; out->startz=m->startz;
 out->startang=(int16_t)m->startang; out->startsect=(int16_t)m->startsect;
 out->visibility=m->visibility; out->pskybits=(int16_t)m->pskybits; out->parallaxtype=(uint8_t)m->parallaxtype;
 out->xsector=table[0]; out->xwall=table[1]; out->xsprite=table[2];
 out->xsector_count=count[0]; out->xwall_count=count[1]; out->xsprite_count=count[2];
 out->xsprite_growth=growth;
 b64_mem_stats(B64_MEM_map,&pool);
 log_printf("game: map %s records xsector=%lu xwall=%lu xsprite=%lu growth=%lu source=%04lx bytes=%lu map-pool=%lu\n",
  name,(unsigned long)count[0],(unsigned long)count[1],(unsigned long)count[2],(unsigned long)growth,
  (unsigned long)version,(unsigned long)file.size,(unsigned long)pool.used);
}
uint32_t b64_unit_mapload(uint32_t op);
uint32_t b64_unit_mapload(uint32_t op)
{
 mapload_call_t *c=&mapload_call;
 switch(op) {
 case MAPLOAD_OP_MAP: c->map=mapload_map(c->name); return 0;
 case MAPLOAD_OP_GAME_MAP: mapload_game_map(c->name,c->out); return 0;
 case MAPLOAD_OP_TILES_BIND: mapload_tiles_bind(c->tileset); return 0;
 case MAPLOAD_OP_OVERLAY: mapload_overlay(c->overlay); return 0;
 default: sys_error("mapload: operation %lu",(unsigned long)op);
 }
}
