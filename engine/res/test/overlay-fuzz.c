/* SPDX-License-Identifier: MIT */
/* The cart loader's check of a custom map's slot (b64_overlay_check,
 * engine/res/mapload_overcheck.c and mapload_mapcheck.c) under libFuzzer
 * (docs/specs/net-custommaps.md 5, 7 item 1). The input is an overlay; the
 * harness writes the slot header around it and fixes the overlay's hash,
 * its file table's check word and pack size, so that mutations reach the
 * rules behind them. A read outside the slot, or not in 16-byte units,
 * aborts (a finding), as does any crash or hang; a refusal is the normal
 * outcome.
 *
 *   overlay-fuzz [libFuzzer options] CORPUS...        (built with -fsanitize=fuzzer)
 *   overlay-check FILE...                             (built with -DB64_OVERLAY_CHECK_MAIN: each
 *                                                      overlay, or slot image's overlay, through the harness)
 *
 * B64_FUZZ_LIMITS="dir_room meta_room map_row texels mbits": the cart's
 * (tools/cook/n64_custom.py fuzz-limits prints a ROM's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/pack.h"
#include "b64/res.h"
#include "engine/res/overlay.h"
#include "engine/res/sha256.h"
#define OVERLAY_MAX (16u * 1024u * 1024u)
#define CONTENT 0x12345678u
static b64_overlay_limits_t lim={0x40000u,0x40000u,0x100000u,0x1000000u,0x400000u};
typedef struct { const uint8_t *slot; uint32_t bytes; } mem_t;
static void put32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }
static void mem_read(void *dst, uint32_t offset, uint32_t bytes, void *context)
{
 const mem_t *m=context;
 if((offset&15u) || (bytes&15u) || offset>m->bytes || bytes>m->bytes-offset) {
  fprintf(stderr,"overlay-fuzz: read offset=%lu bytes=%lu of %lu\n",(unsigned long)offset,(unsigned long)bytes,(unsigned long)m->bytes);
  abort();
 }
 memcpy(dst,m->slot+offset,bytes);
}
int LLVMFuzzerInitialize(int *argc, char ***argv);
int LLVMFuzzerInitialize(int *argc, char ***argv)
{
 const char *s=getenv("B64_FUZZ_LIMITS");
 unsigned long v[5];
 (void)argc; (void)argv;
 if(s && sscanf(s,"%lu %lu %lu %lu %lu",&v[0],&v[1],&v[2],&v[3],&v[4])==5) {
  lim.dir_room=(uint32_t)v[0]; lim.meta_room=(uint32_t)v[1]; lim.map_row=(uint32_t)v[2]; lim.texels=(uint32_t)v[3];
  lim.mbits=(uint32_t)v[4];
 }
 return 0;
}
static int run(const uint8_t *data, size_t size, char why[48])
{
 static const uint8_t map_sha[32]={1,2,3}, art_sha[32]={4,5,6};
 b64_overlay_call_t c; b64_sha256_t sha; mem_t m; uint8_t *slot,*ov,table[B64_PACK_OVERLAY_TABLE]; uint32_t n,tb=0,t;
 int r;
 if(size<32u || size>OVERLAY_MAX)return 1;
 n=((uint32_t)size+15u)&~15u;
 if(!(slot=calloc(1,B64_SLOT_HEADER+n)))abort();
 ov=slot+B64_SLOT_HEADER;
 memcpy(ov,data,size);
 put32(ov+16,n);
 t=b64_be32(ov+12);
 if(t>=B64_FILE_HEADER && t<=n && t<=B64_PACK_OVERLAY_TABLE)put32(ov+20,b64_crc32(b64_crc32(0,ov,20),ov+B64_FILE_HEADER,t-B64_FILE_HEADER));
 memcpy(slot,"B64C",4); put32(slot+4,B64_SLOT_VERSION); put32(slot+8,n); put32(slot+12,CONTENT);
 b64_sha256_init(&sha); b64_sha256_update(&sha,ov,n); b64_sha256_final(&sha,slot+16);
 memcpy(slot+48,map_sha,32); memcpy(slot+80,art_sha,32); memcpy(slot+112,"fuzzmap",7);
 memset(&c,0,sizeof(c));
 c.rom=0x2000000u; c.bytes=B64_SLOT_HEADER+n; c.content=CONTENT;
 memcpy(c.map_sha,map_sha,32); memcpy(c.art_sha,art_sha,32);
 m.slot=slot; m.bytes=c.bytes;
 r=b64_overlay_check(&c,&lim,mem_read,&m,table,&tb);
 if((r && (c.result!=-1 || !c.why[0])) || (!r && (tb<B64_FILE_HEADER || tb>B64_PACK_OVERLAY_TABLE)))abort();
 if(why)memcpy(why,r ? c.why : "accepted",r ? sizeof(c.why) : 9);
 free(slot);
 return r;
}
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) { (void)run(data,size,NULL); return 0; }
#ifdef B64_OVERLAY_CHECK_MAIN
int main(int argc, char **argv)
{
 int i,bad=0; uint32_t k;
 LLVMFuzzerInitialize(&argc,&argv);
 for(i=1;i<argc;++i) {
  FILE *f=fopen(argv[i],"rb"); long size; uint8_t *p; char why[48]={0};
  if(!f) { perror(argv[i]); return 2; }
  fseek(f,0,SEEK_END); size=ftell(f); fseek(f,0,SEEK_SET);
  if(size<(long)B64_SLOT_HEADER || !(p=malloc((size_t)size)) || fread(p,1,(size_t)size,f)!=(size_t)size) { fclose(f); return 2; }
  fclose(f);
  k=memcmp(p,"B64C",4) ? 0u : B64_SLOT_HEADER;
  bad|=run(p+k,(size_t)size-k,why)!=0;
  printf("%s: %s\n",argv[i],why);
  free(p);
 }
 return bad;
}
#endif
