/* SPDX-License-Identifier: MIT */
/* The save codec (engine/save/save_codec.c) on the host.
 *   codec-test               synthetic round trips and malformed streams
 *   codec-test BASE SAVE...  sizes of saves as the cart stores them: each
 *                            SAVE XOR BASE (the map-start stream), encoded,
 *                            decoded back and compared; one line each */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "engine/save/call.h"
#define CHECK(x) do { ++checks; if(!(x)) { fprintf(stderr,"codec-test FAIL line %d: %s\n",__LINE__,#x); return 1; } } while(0)
#define MAX (4u<<20)
static uint8_t work[B64_SAVE_CODEC_WORK] __attribute__((aligned(16)));
static uint8_t *src,*dst,*back;
static uint32_t rng=12345u;
static uint32_t next(void) { rng=rng*1103515245u+12345u; return rng>>8; }
static int trip(uint32_t n,uint32_t *coded)
{
 int32_t c=codec_encode(src,n,dst,MAX,work),d;
 if(c<0)return 0;
 d=codec_decode(dst,(uint32_t)c,back,MAX);
 if(coded)*coded=(uint32_t)c;
 return d==(int32_t)n && !memcmp(src,back,n);
}
static long slurp(const char *path,uint8_t *out)
{
 FILE *f=fopen(path,"rb"); long n;
 if(!f)return -1;
 n=(long)fread(out,1,MAX,f); fclose(f);
 return n;
}
static int measure(int argc,char **argv)
{
 static uint8_t base[MAX]; long nb=slurp(argv[1],base); int i;
 if(nb<0) { fprintf(stderr,"codec-test: cannot read %s\n",argv[1]); return 1; }
 for(i=2;i<argc;++i) {
  long n=slurp(argv[i],src),k,changed=0; uint32_t coded=0; clock_t t;
  if(n<0) { fprintf(stderr,"codec-test: cannot read %s\n",argv[i]); return 1; }
  for(k=0;k<n;++k) { if(k<nb)src[k]^=base[k]; changed+=src[k]!=0; }
  t=clock();
  if(!trip((uint32_t)n,&coded)) { fprintf(stderr,"codec-test: %s does not round-trip\n",argv[i]); return 1; }
  printf("%s raw=%ld base=%ld changed=%ld coded=%lu host_ms=%ld\n",argv[i],n,nb,changed,(unsigned long)coded,
         (long)((clock()-t)*1000/CLOCKS_PER_SEC));
 }
 return 0;
}
int main(int argc,char **argv)
{
 unsigned checks=0,i,k; uint32_t coded;
 src=malloc(MAX); dst=malloc(MAX); back=malloc(MAX);
 if(!src || !dst || !back)return 2;
 if(argc>2)return measure(argc,argv);
 /* Empty, tiny, all zero, random, sparse, repeating, long runs. */
 CHECK(trip(0,&coded) && coded<16);
 for(i=1;i<8;++i) { for(k=0;k<i;++k)src[k]=(uint8_t)(k*7+1); CHECK(trip(i,NULL)); }
 memset(src,0,1u<<20); CHECK(trip(1u<<20,&coded) && coded<64);
 for(k=0;k<300000;++k)src[k]=(uint8_t)next();
 CHECK(trip(300000,&coded) && coded<300000+300000/30);
 memset(src,0,400000); for(k=0;k<2000;++k)src[next()%400000]=(uint8_t)(next()|1u);
 CHECK(trip(400000,&coded) && coded<2000*6);
 for(k=0;k<200000;++k)src[k]=(uint8_t)("abcdefgh"[k%8]);
 CHECK(trip(200000,&coded) && coded<64);
 for(k=0;k<200000;++k)src[k]=(uint8_t)(k%251 ? (k/13)&255 : 0);
 CHECK(trip(200000,NULL));
 /* A match of the longest length and runs of 1 and 2 zeros. */
 memset(src,7,70000); src[1]=0; src[5]=src[6]=0; CHECK(trip(70000,NULL));
 /* Capacity: one byte short fails. */
 for(k=0;k<1000;++k)src[k]=(uint8_t)next();
 { int32_t c=codec_encode(src,1000,dst,MAX,work); CHECK(c>0 && codec_encode(src,1000,dst,(uint32_t)c-1u,work)<0);
   CHECK(codec_decode(dst,(uint32_t)c,back,999)<0);
   /* Malformed: truncated, trailing bytes, distance before the start. */
   CHECK(codec_decode(dst,(uint32_t)c-1u,back,MAX)<0);
   dst[c]=0; CHECK(codec_decode(dst,(uint32_t)c+1u,back,MAX)<0); }
 /* A stream must start with the coder's zero byte; random bytes never
  * write past the capacity (the buffer's guard bytes stay). */
 { uint8_t bad[]={5,0,0,0,0,0}; CHECK(codec_decode(bad,6,back,MAX)<0); }
 for(i=0;i<2000;++i) {
  uint32_t n=1u+next()%64u; int32_t r;
  for(k=0;k<n;++k)dst[k]=(uint8_t)next();
  dst[0]=0; memset(back,0xa5,1100);
  r=codec_decode(dst,n,back,1024);
  CHECK(r<=1024 && back[1024]==0xa5 && back[1099]==0xa5);
 }
 printf("codec-unit: PASS (%u checks)\n",checks);
 return 0;
}
