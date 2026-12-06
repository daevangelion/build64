/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): the game resources' boot
 * (docs/formats/n64-game.md): one section per type, checked; resident types
 * read once by one DMA chain each into the `gameres` row, ENG_RES_QAV's
 * directory only, with the bounce buffer of engine/res/resources.c. */
#include <string.h>
#include "b64/eng.h"
#include "b64/pack.h"
#include "b64/mem.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/code/boot.h"
#include "engine/res/resint.h"
static uint32_t pad4(uint32_t n) { return (n+3u)&~3u; }
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
/* The header and directory; the bodies only as offsets and sizes. Returns
 * the entry count. */
static uint32_t check(uint32_t type,const uint8_t *p,uint32_t size)
{
 uint32_t count,i,at,offset,bytes;
 if(size<RES_HEADER+RES_ENTRY || memcmp(p,"B64G",4) || b64_be32(p+4)!=RES_VERSION || b64_be32(p+8)!=type)
  sys_error("res: section %lu is not a game resource section of type %lu",(unsigned long)(RES_ID+type),(unsigned long)type);
 count=b64_be32(p+12);
 if(!count || count>(size-RES_HEADER)/RES_ENTRY)sys_error("res: section %lu entry count",(unsigned long)(RES_ID+type));
 at=pad4(RES_HEADER+RES_ENTRY*count);
 for(i=0;i<count;++i) {
  const uint8_t *e=p+RES_HEADER+RES_ENTRY*i;
  offset=b64_be32(e+4); bytes=b64_be32(e+8);
  if((i && (int32_t)b64_be32(e)<=(int32_t)b64_be32(e-RES_ENTRY)) || offset!=at || offset>=size || !bytes ||
     bytes>size-offset)
   sys_error("res: section %lu entry %lu",(unsigned long)(RES_ID+type),(unsigned long)i);
  at=offset+pad4(bytes);
 }
 if(at!=size)sys_error("res: section %lu ends at %lu of %lu",(unsigned long)(RES_ID+type),(unsigned long)at,(unsigned long)size);
 return count;
}
void init_res_boot(void)
{
 b64_mem_stats_t pool; uint8_t *p; uint32_t type,room,counts[ENG_RES_COUNT]; b64_file_t file;
 if(res_booted())return;
 memset(counts,0,sizeof(counts));
 for(type=0;type<ENG_RES_COUNT;++type) {
  /* Types 6 and 7 are none: their section ids are the UI's and the cutscenes'. */
  if((type>ENG_RES_INI && type<ENG_RES_PALETTE) || !b64_pack_has(RES_ID+type))continue;
  b64_pack_find(RES_ID+type,&file);
  if(type!=ENG_RES_QAV) {
   room=file.room;
   p=b64_mem_alloc(B64_MEM_gameres,room);
   b64_pack_load(RES_ID+type,p,room);
  } else {
   /* The directory only: its header names the entry count. */
   uint8_t head[RES_HEADER] __attribute__((aligned(16)));
   b64_pack_load_part(&file,0,head,RES_HEADER);
   if(b64_be32(head+12)>(file.size-RES_HEADER)/RES_ENTRY)sys_error("res: section %lu entry count",(unsigned long)(RES_ID+type));
   room=pad16(RES_HEADER+RES_ENTRY*b64_be32(head+12));
   p=b64_mem_alloc(B64_MEM_gameres,room);
   b64_pack_load_part(&file,0,p,room);
   res_set_bounce(b64_mem_alloc(B64_MEM_gameres,RES_BOUNCE));
  }
  counts[type]=check(type,p,file.size);
  res_bind(type,p,counts[type],&file);
 }
 res_set_booted();
 b64_mem_stats(B64_MEM_gameres,&pool);
 log_printf("res: game resources seq=%lu qavsim=%lu cosine=%lu surface=%lu qav=%lu ini=%lu gameres=%lu of %lu\n",
  (unsigned long)counts[ENG_RES_SEQ],(unsigned long)counts[ENG_RES_QAVSIM],(unsigned long)counts[ENG_RES_COSINE],
  (unsigned long)counts[ENG_RES_SURFACE],(unsigned long)counts[ENG_RES_QAV],(unsigned long)counts[ENG_RES_INI],
  (unsigned long)pool.used,(unsigned long)pool.budget);
}
