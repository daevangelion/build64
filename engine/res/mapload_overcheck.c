/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): the rules of a custom map's
 * slot image (engine/res/overlay.h, docs/formats/n64-custom.md 4), apart
 * from the mount (engine/res/mapload_overlay.c) so that the fuzz test
 * (engine/res/test/overlay-fuzz.c) runs them alone. Every byte of the slot
 * is hostile: every count, offset and size is bounded before use, the reads
 * stay within the bytes the bridge wrote, nothing is allocated, and a
 * failed rule is a refusal with a reason, never a fatal error. Every
 * section is stored as used (no compression), so that the map's rules
 * (engine/res/mapload_mapcheck.c) read its records in place. */
#include <string.h>
#include "b64/pack.h"
#include "b64/res.h"
#include "engine/res/overlay.h"
#include "engine/res/sha256.h"
#define CHUNK 2048u
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
static int refuse(b64_overlay_call_t *c, const char *why)
{
 uint32_t n=0;
 while(why[n] && n<sizeof(c->why)-1u) { c->why[n]=why[n]; ++n; }
 c->why[n]=0; c->result=-1;
 return -1;
}
/* Sections an overlay may hold, and those it must. */
static int allowed(uint32_t id)
{
 return id==B64_ID_MAPS || id==B64_ID_TEXELS_EXT || id==B64_ID_MASKS_EXT || id==B64_ID_TILEDIR || id==B64_ID_TILEMETA ||
        id==20u || id==B64_ID_MAP || id==B64_ID_MAP+1u;
}
static const uint32_t required[B64_OVERLAY_MIN]={B64_ID_MAPS,B64_ID_TILEDIR,B64_ID_TILEMETA,20u,B64_ID_MAP,B64_ID_MAP+1u};
int b64_overlay_check(b64_overlay_call_t *c, const b64_overlay_limits_t *lim, b64_overlay_read_fn read, void *context,
                      uint8_t *table, uint32_t *table_bytes)
{
 uint8_t head[B64_SLOT_HEADER] __attribute__((aligned(16))), buf[CHUNK] __attribute__((aligned(16))), digest[32];
 uint32_t overlay,count,tb,i,at,last=0,cursor,have=0,k;
 const char *why;
 b64_sha256_t sha;
 c->result=-1; c->name[0]=0; c->why[0]=0;
 if(c->bytes<B64_SLOT_HEADER+B64_FILE_HEADER+B64_FILE_ENTRY*B64_OVERLAY_MIN)return refuse(c,"custom map: slot too short");
 read(head,0,B64_SLOT_HEADER,context);
 overlay=b64_be32(head+8);
 if(b64_be32(head)!=B64_SLOT_MAGIC || b64_be32(head+4)!=B64_SLOT_VERSION)return refuse(c,"custom map: not a slot image");
 if(overlay<B64_FILE_HEADER+B64_FILE_ENTRY*B64_OVERLAY_MIN || overlay>c->bytes-B64_SLOT_HEADER || (overlay&15u))
  return refuse(c,"custom map: slot sizes");
 if(b64_be32(head+12)!=c->content)return refuse(c,"custom map: cooked for other game data");
 if(memcmp(head+48,c->map_sha,32) || memcmp(head+80,c->art_sha,32))return refuse(c,"custom map: not the server's map");
 for(i=0;i<16u && head[112u+i];++i) { }
 if(i>12u || !b64_custom_name_ok((const char *)head+112))return refuse(c,"custom map: name");
 memcpy(c->name,head+112,i); c->name[i]=0;
 /* the hash of the overlay */
 b64_sha256_init(&sha);
 for(at=0;at<overlay;at+=k) {
  k=overlay-at<CHUNK ? overlay-at : CHUNK;
  read(buf,B64_SLOT_HEADER+at,k,context);
  if(!at) { have=k<B64_PACK_OVERLAY_TABLE ? k : B64_PACK_OVERLAY_TABLE; memcpy(table,buf,have); }
  b64_sha256_update(&sha,buf,k);
 }
 b64_sha256_final(&sha,digest);
 if(memcmp(digest,head+16,32))return refuse(c,"custom map: hash mismatch");
 /* the file table (include/b64/res.h), within the overlay */
 count=b64_be32(table+8); tb=b64_be32(table+12);
 if(memcmp(table,"B64F",4) || b64_be32(table+4)!=2u || count<B64_OVERLAY_MIN || count>B64_OVERLAY_MAX ||
    tb!=B64_FILE_HEADER+B64_FILE_ENTRY*count || tb>have || b64_be32(table+16)!=overlay || b64_be32(table+24) || b64_be32(table+28) ||
    b64_crc32(b64_crc32(0,table,20),table+B64_FILE_HEADER,tb-B64_FILE_HEADER)!=b64_be32(table+20))
  return refuse(c,"custom map: overlay table");
 cursor=tb;
 for(i=0;i<count;++i) {
  const uint8_t *e=table+B64_FILE_HEADER+B64_FILE_ENTRY*i;
  uint32_t id=b64_be32(e),off=b64_be32(e+4),size=b64_be32(e+8),len=b64_be32(e+16),room=b64_be32(e+20);
  if(!allowed(id) || (i && id<=last) || (off&15u) || !len || off<cursor || len>overlay || off>overlay-len)
   return refuse(c,"custom map: overlay entry");
  if(!size || size>0xfffffff0u || len!=size || room!=pad16(size))return refuse(c,"custom map: overlay entry sizes");
  if(id==B64_ID_TILEDIR && room>lim->dir_room)return refuse(c,"custom map: tile directory too large");
  if(id==B64_ID_TILEMETA && room>lim->meta_room)return refuse(c,"custom map: tile sizes too large");
  if(id==B64_ID_MAPS && (size!=32u || room>64u))return refuse(c,"custom map: map directory");
  if((id==B64_ID_MAP || id==B64_ID_MAP+1u || id==20u) && room>lim->map_row)return refuse(c,"custom map: too large for the map memory");
  cursor=off+len; last=id;
 }
 for(k=0;k<B64_OVERLAY_MIN;++k) {
  for(i=0;i<count && b64_be32(table+B64_FILE_HEADER+B64_FILE_ENTRY*i)!=required[k];++i) { }
  if(i==count)return refuse(c,"custom map: overlay incomplete");
 }
 if((why=b64_overlay_map_check(lim,read,context,B64_SLOT_HEADER+overlay,table,tb,(uint16_t *)(void *)buf)))return refuse(c,why);
 *table_bytes=tb;
 return 0;
}
