/* SPDX-License-Identifier: MIT */
/* The pack's section decoder (engine/res/lz.c) on streams written by the
 * cook's encoder (tools/restab/lz_tests.py drives it):
 *   lz-test STREAM ROOM RAW   decode STREAM in place in a ROOM-byte buffer
 *                             as the loader does (engine/res/pack.c); the
 *                             result must equal the file RAW; then every
 *                             byte of the stream flipped three ways: each
 *                             decode is refused or yields RAW, and none
 *                             writes outside the buffer
 *   lz-test STREAM ROOM -     decode once; exit 0 when accepted, 3 when
 *                             refused (the decoder's code or the raw check
 *                             word), 4 when a write left the buffer
 * Guard bytes before and after the buffer catch writes outside it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/res.h"
#include "engine/res/lz.h"
#define GUARD 256u
static uint8_t *slurp(const char *path,uint32_t *size)
{
 FILE *f=fopen(path,"rb"); long n; uint8_t *p;
 if(!f || fseek(f,0,SEEK_END) || (n=ftell(f))<0 || fseek(f,0,SEEK_SET)) { fprintf(stderr,"lz-test: cannot read %s\n",path); exit(2); }
 p=malloc((size_t)n+1u);
 if(!p || fread(p,1,(size_t)n,f)!=(size_t)n) { fprintf(stderr,"lz-test: cannot read %s\n",path); exit(2); }
 fclose(f); *size=(uint32_t)n;
 return p;
}
/* 0 accepted, 3 refused, 4 a write outside the buffer. */
static int run(const uint8_t *stream,uint32_t stored,uint32_t room,uint8_t *area,uint32_t *raw_out,int *code)
{
 uint8_t *buf=area+GUARD; uint32_t i,want,raw=stored>=8 ? (uint32_t)stream[4]<<24|(uint32_t)stream[5]<<16|(uint32_t)stream[6]<<8|stream[7] : 0;
 uint32_t padded=(stored+15u)&~15u;
 memset(area,0xa5,room+2u*GUARD);
 if(padded>room) { *code=B64_LZ_LAYOUT; return 3; }
 memcpy(buf+room-padded,stream,stored);
 *code=b64_lz_decode(buf,room,stored,raw,&want);
 for(i=0;i<GUARD;++i)if(area[i]!=0xa5 || buf[room+i]!=0xa5)return 4;
 if(*code)return 3;
 if(b64_crc32(0,buf,raw)!=want) { *code=1; return 3; }
 *raw_out=raw;
 return 0;
}
int main(int argc,char **argv)
{
 uint32_t stored,room,raw_size=0,raw,at,k,refused=0,same=0; uint8_t *stream,*expect=NULL,*area,*copy; int code,result;
 static const uint8_t flips[3]={0x01,0x80,0xff};
 if(argc!=4) { fprintf(stderr,"usage: lz-test STREAM ROOM RAW|-\n"); return 2; }
 stream=slurp(argv[1],&stored); room=(uint32_t)strtoul(argv[2],NULL,10);
 area=malloc(room+2u*GUARD); copy=malloc(stored+1u);
 if(!area || !copy)return 2;
 result=run(stream,stored,room,area,&raw,&code);
 if(strcmp(argv[3],"-")) {
  expect=slurp(argv[3],&raw_size);
  if(result || raw!=raw_size || memcmp(area+GUARD,expect,raw)) {
   fprintf(stderr,"lz-test FAIL %s: result=%d code=%d raw=%lu of %lu\n",argv[1],result,code,(unsigned long)raw,(unsigned long)raw_size);
   return 1;
  }
 } else {
  printf("lz-test: result=%d code=%d\n",result,code);
  return result;
 }
 for(at=0;at<stored;++at)for(k=0;k<3;++k) {
  memcpy(copy,stream,stored); copy[at]^=flips[k];
  result=run(copy,stored,room,area,&raw,&code);
  if(result==4) { fprintf(stderr,"lz-test FAIL %s: flip %lu/%02x wrote outside the buffer\n",argv[1],(unsigned long)at,flips[k]); return 1; }
  if(result==3) { ++refused; continue; }
  if(raw!=raw_size || memcmp(area+GUARD,expect,raw)) {
   fprintf(stderr,"lz-test FAIL %s: flip %lu/%02x accepted with other bytes\n",argv[1],(unsigned long)at,flips[k]); return 1;
  }
  ++same;
 }
 printf("lz-test %s: raw=%lu stored=%lu room=%lu flips=%lu refused=%lu same=%lu\n",argv[1],(unsigned long)raw_size,
        (unsigned long)stored,(unsigned long)room,(unsigned long)(3u*stored),(unsigned long)refused,(unsigned long)same);
 return 0;
}
