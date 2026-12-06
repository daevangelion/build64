/* SPDX-License-Identifier: MIT */
/* Game resources (docs/formats/n64-game.md): one section per type, checked
 * at boot. Resident types are read once by one DMA chain each into the
 * `gameres` row and looked up in place by a binary search over the entries;
 * ENG_RES_QAV keeps only its directory there and its bodies on the cart,
 * read by eng_res_read through a bounce buffer of the same row. */
#include <string.h>
#include "b64/eng.h"
#include "b64/pack.h"
#include "b64/mem.h"
#include "b64/res.h"
#include "b64/io.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/code/boot.h"
#include "engine/res/glue.h"
#include "engine/res/resint.h"
#define BOUNCE RES_BOUNCE
static const uint8_t *sections[ENG_RES_COUNT];
static uint32_t counts[ENG_RES_COUNT];
static b64_file_t files[ENG_RES_COUNT];
static uint8_t *bounce;
static int booted;
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
static int resident(uint32_t type) { return type!=ENG_RES_QAV; }
int res_booted(void) { return booted; }
void res_set_booted(void) { booted=1; }
void res_bind(uint32_t type,const uint8_t *section,uint32_t count,const b64_file_t *file)
{ sections[type]=section; counts[type]=count; files[type]=*file; }
void res_set_bounce(uint8_t *buffer) { bounce=buffer; }
/* The boot: code unit `init` (engine/res/init_res.c). */
void b64_res_boot(void)
{
 if(booted)return;
 (void)code_run("init",INIT_OP_RES_BOOT);
}
/* The directory entry of a resource, NULL when absent. */
static const uint8_t *entry(uint32_t type,int32_t id)
{
 uint32_t lo=0,hi,mid; const uint8_t *e; int32_t key;
 if(type>=ENG_RES_COUNT || !sections[type])return NULL;
 hi=counts[type];
 while(lo<hi) {
  mid=lo+(hi-lo)/2u;
  e=sections[type]+RES_HEADER+RES_ENTRY*mid; key=(int32_t)b64_be32(e);
  if(key==id)return e;
  if(key<id)lo=mid+1u; else hi=mid;
 }
 return NULL;
}
const void *eng_res(uint32_t type,int32_t id,uint32_t *bytes)
{
 const uint8_t *e=resident(type) ? entry(type,id) : NULL;
 if(bytes)*bytes=e ? b64_be32(e+8) : 0;
 return e ? sections[type]+b64_be32(e+4) : NULL;
}
int32_t eng_edition(void)
{
 uint32_t n; const uint8_t *p=eng_res(ENG_RES_EDITION,0,&n);
 return p && n>=4u ? (int32_t)b64_be32(p) : 0;
}
/* One cart read of `bytes` (a multiple of 16, at most BOUNCE) at a section
 * offset (a multiple of 16) into the bounce buffer, ahead of queued reads.
 * Like a loading-state read it may run past the frame's read budget. */
static void read_cart(const b64_file_t *file,uint32_t offset,uint32_t bytes)
{
 b64_io_req_t r;
 memset(&r,0,sizeof(r)); r.dst=bounce; r.offset=b64_pack_rom(file,offset); r.size=bytes;
 while(b64_io_submit_first(&r)==B64_IO_SUBMIT_BUSY)b64_io_pump();
 if(r.state!=B64_IO_QUEUED && r.state!=B64_IO_ACTIVE && r.state!=B64_IO_DONE)
  sys_error("res: read rejected section %lu offset=%lu",(unsigned long)file->id,(unsigned long)offset);
 while(r.state==B64_IO_QUEUED || r.state==B64_IO_ACTIVE) {
  if(b64_io_frame_bytes()>=B64_IO_FRAME)b64_io_frame();
  b64_io_pump();
 }
 if(r.state!=B64_IO_DONE)sys_error("res: read failed section %lu offset=%lu",(unsigned long)file->id,(unsigned long)offset);
}
uint32_t eng_res_read(uint32_t type,int32_t id,uint32_t offset,void *dst,uint32_t bytes)
{
 const uint8_t *e=entry(type,id); uint32_t size,body,done=0;
 if(!e)return 0;
 size=b64_be32(e+8); body=b64_be32(e+4);
 if(offset>=size)return 0;
 if(bytes>size-offset)bytes=size-offset;
 if(resident(type)) { memcpy(dst,sections[type]+body+offset,bytes); return bytes; }
 while(done<bytes) {
  uint32_t at=body+offset+done,start=at&~15u,length=pad16(at+(bytes-done))-start,take;
  if(length>BOUNCE)length=BOUNCE;
  read_cart(&files[type],start,length);
  take=length-(at-start);
  if(take>bytes-done)take=bytes-done;
  memcpy((uint8_t *)dst+done,bounce+(at-start),take);
  done+=take;
 }
 return bytes;
}
