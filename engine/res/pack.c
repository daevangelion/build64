/* SPDX-License-Identifier: MIT */
/* The cart pack: mount the file table, find sections, load them behind a
 * loading screen (docs/formats/n64-pack.md, architecture 4.4). */
#include <string.h>
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/mem.h"
#include "b64/limits.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/race.h"
#include "engine/core/log.h"
#include "engine/code/boot.h"
#include "engine/res/lz.h"
#include "engine/res/packint.h"
#include "pack_bind.h"
#include "build_id.h" /* B64_TEST */
static b64_filetable_t table;
static int mounted;
static b64_pack_stats_t stats;
/* The custom map's overlay (docs/formats/n64-custom.md): its file table and ROM offset. */
static uint8_t ov_bytes[B64_PACK_OVERLAY_TABLE] __attribute__((aligned(16)));
static b64_filetable_t ov;
/* In .bss, not .sbss (engine/io/io.c slot_at). */
static uint32_t ov_rom __attribute__((section(".bss.ov_rom")));
static uint32_t ov_gen __attribute__((section(".bss.ov_gen")));
static void read_sync(void *dst,uint32_t offset,uint32_t bytes)
{
 b64_io_req_t r;
 memset(&r,0,sizeof(r)); r.dst=dst; r.offset=offset; r.size=bytes;
 if(b64_io_pending())sys_error("pack: load while reads are pending");
 if(b64_io_submit(&r))sys_error("pack: read rejected offset=%lu bytes=%lu",(unsigned long)offset,(unsigned long)bytes);
 while(r.state==B64_IO_QUEUED || r.state==B64_IO_ACTIVE) {
  /* Not a frame: the per-frame read budget is for play. */
  if(b64_io_frame_bytes()>=B64_IO_FRAME)b64_io_frame();
  b64_io_pump();
 }
 if(r.state!=B64_IO_DONE)sys_error("pack: read failed offset=%lu bytes=%lu",(unsigned long)offset,(unsigned long)bytes);
}
b64_filetable_t *pack_table(void) { return &table; }
void pack_set_mounted(void) { mounted=1; }
void pack_read_sync(void *dst,uint32_t offset,uint32_t bytes) { read_sync(dst,offset,bytes); }
/* The mount: code unit `init` (engine/res/init_pack.c). */
void b64_pack_mount(void)
{
 if(mounted || !B64_PACK_BYTES)return;
 (void)code_run("init",INIT_OP_PACK_MOUNT);
}
int b64_pack_present(void) { return mounted; }
void b64_pack_overlay_on(uint32_t rom,const uint8_t *bytes,uint32_t n)
{
 if(n<B64_FILE_HEADER || n>sizeof(ov_bytes) || rom<B64_PACK_OFFSET)sys_error("pack: overlay table of %lu bytes",(unsigned long)n);
 memcpy(ov_bytes,bytes,n);
 ov.bytes=ov_bytes; ov.count=(n-B64_FILE_HEADER)/B64_FILE_ENTRY; ov.pack_size=b64_be32(ov_bytes+16);
 ov_rom=rom; ++ov_gen;
}
void b64_pack_overlay_off(void) { if(ov.count) { ov.count=0; ++ov_gen; } }
uint32_t b64_pack_overlay_gen(void) { return ov_gen; }
/* The overlay's section of the id, else the pack's; an overlay section's
 * offset is made relative to the pack, so b64_pack_rom serves both. */
static int find(uint32_t id,b64_file_t *out)
{
 if(ov.count && !b64_file_find(&ov,id,out)) { out->offset+=ov_rom-B64_PACK_OFFSET; return 0; }
 return b64_file_find(&table,id,out);
}
int b64_pack_has(uint32_t id)
{
 b64_file_t file;
 return mounted && !find(id,&file);
}
void b64_pack_find(uint32_t id,b64_file_t *out)
{
 if(!mounted)sys_error("pack: not mounted (section %lu)",(unsigned long)id);
 if(find(id,out))sys_error("pack: section %lu missing",(unsigned long)id);
}
uint32_t b64_pack_rom(const b64_file_t *file,uint32_t offset)
{
 /* Byte addresses exist only in a section stored as it is used. */
 if(file->stored!=file->size)sys_error("pack: section %lu is compressed: no byte range reads",(unsigned long)file->id);
 return B64_PACK_OFFSET+file->offset+offset;
}
void b64_pack_load_part(const b64_file_t *file,uint32_t offset,void *dst,uint32_t bytes)
{
 if((offset&15u) || (bytes&15u) || !bytes || offset>((file->size+15u)&~15u)-bytes || ((uintptr_t)dst&15u))
  sys_error("pack: section %lu part offset=%lu bytes=%lu",(unsigned long)file->id,(unsigned long)offset,(unsigned long)bytes);
 B64_RACE_WRITE(dst,bytes,"pack part read");
 read_sync(dst,b64_pack_rom(file,offset),bytes);
}
/* A compressed section (engine/res/lz.h): the stored bytes go by one DMA
 * chain to the end of the room at dst, their check word is tested, then
 * they are decoded forward to dst and written back from the data cache
 * (the RDP reads some sections, the palettes, from RDRAM). The host and
 * test builds also test the decoded bytes against the stream's own check
 * word; a shipping cart does not: on ares that check costs more than the
 * read the compression saves (docs/formats/n64-pack.md 4). */
void b64_pack_load(uint32_t id,void *dst,uint32_t capacity)
{
 b64_file_t file; uint32_t padded,stored,t0,t1,t2,want; uint8_t *at; int error;
 b64_pack_find(id,&file); padded=(file.size+15u)&~15u; stored=(file.stored+15u)&~15u;
 if(file.room>capacity || ((uintptr_t)dst&15u))
  sys_error("pack: section %lu needs %lu bytes at a 16-byte boundary, room %lu",(unsigned long)id,(unsigned long)file.room,(unsigned long)capacity);
 at=(uint8_t *)dst+file.room-stored;
 B64_RACE_WRITE(dst,file.room,"pack section read");
 t0=sys_time_us();
 read_sync(at,B64_PACK_OFFSET+file.offset,stored);
 t1=sys_time_us();
 if(b64_crc32(0,at,file.stored)!=file.crc)sys_error("pack: section %lu check word",(unsigned long)id);
 t2=sys_time_us();
 ++stats.sections; stats.read_bytes+=stored; stats.read_us+=t1-t0; stats.check_us+=t2-t1;
 stats.raw_crc=file.crc;
 if(file.stored==file.size)return;
 error=b64_lz_decode(dst,file.room,file.stored,file.size,&want);
 if(error)sys_error("pack: section %lu compressed stream refused (%d)",(unsigned long)id,error);
 memset((uint8_t *)dst+file.size,0,padded-file.size);
 sys_cache_writeback(dst,padded);
 t1=sys_time_us(); stats.decode_us+=t1-t2;
 stats.raw_bytes+=file.size; stats.raw_crc=want;
#if B64_HOST || B64_TEST
 if(b64_crc32(0,dst,file.size)!=want)sys_error("pack: section %lu decoded check word",(unsigned long)id);
 stats.check_us+=sys_time_us()-t1;
#endif
}
void b64_pack_stats(b64_pack_stats_t *out,int reset)
{
 *out=stats;
 if(reset)memset(&stats,0,sizeof(stats));
}
#if B64_HOST
void b64_swap16(void *words,uint32_t count)
{
 uint8_t *p=words,t;
 for(;count;--count,p+=2) { t=p[0]; p[0]=p[1]; p[1]=t; }
}
void b64_swap32(void *words,uint32_t count)
{
 uint8_t *p=words,t;
 for(;count;--count,p+=4) { t=p[0]; p[0]=p[3]; p[3]=t; t=p[1]; p[1]=p[2]; p[2]=t; }
}
#endif
