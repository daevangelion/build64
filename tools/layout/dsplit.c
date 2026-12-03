/* SPDX-License-Identifier: MIT */
/* hot.ld's .sdata pad and hot .bss block, placed for the game build's layout
 * against a model of the VR4300's 8 KiB direct-mapped D-cache (512 lines of
 * 16 bytes, write-back), over data-access traces (tools/layout/README.md).
 *
 * Object 0 of OBJECTS is the traced build's .sdata+.sbss region; the others
 * are the hot .bss objects, laid out in an annealed order. In the game build
 * .data ends at GDATA, then pad p1 (the .sdata block's set), GSIZE bytes of
 * .sdata+.sbss, pad p2 (the .bss block's set), the objects, each on 16
 * bytes. MINPAD <= p1 <= MAXPAD (MINPAD keeps slack in the .sdata pad for
 * code growth; 0 for a merge set's final anneal, Main 2026-11-20), p2 <=
 * MAXPAD; MAXPAD:SUM also keeps p1 + p2 <= SUM (the image's room). Cost:
 * line fills plus write-backs; a frame starts cold.
 *
 *   dsplit OBJECTS GDATA GSIZE MINPAD MAXPAD ITERS SEED TRACE...
 *
 * OBJECTS: "name address size" lines (hex, physical); GDATA, GSIZE hex.
 * Lines "rest address size align" (hex, then decimal) list the traced
 * build's other .bss input sections in link order: they follow the hot
 * block, packed at their alignments, so they move with its end (without
 * them the rest of .bss is modelled where it was traced).
 * TRACE: u32 records, physical 16-byte line | 1 for a write, 0xffffffff
 * starts a frame (the cache-trace ares's B64_ATRACE); OBJECTS2:TRACE is a
 * trace of another build whose objects (same names, same order) are at the
 * addresses OBJECTS2 gives. Prints transfers per frame, the two pads, the
 * two sets and the order. Deterministic for a given SEED (rand()).
 * ITERS 0 evaluates one placement: p1 MINPAD, p2 MAXPAD, OBJECTS' order. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#define MAXO 64
#define MAXR 8192
static char name[MAXO][64]; static uint32_t os_[MAXO],oz[MAXO],at[MAXO]; static int no,ord[MAXO],best[MAXO];
static uint32_t rs[MAXR],rz[MAXR],ral[MAXR],rat[MAXR]; static int nr;
static uint32_t *rec,*objof,*rel; static long nrec,frames; static uint32_t gdata,gsize,maxpad,maxsum,minp1,p1,p2,b1,b2;
static void place(void)
{
 uint32_t a=gdata+p1+gsize+p2; int i;
 at[0]=gdata+p1;
 for(i=0;i<no-1;++i) { int o=ord[i]; at[o]=a; a+=(oz[o]+15u)&~15u; }
 if(no>1)a=at[ord[no-2]]+oz[ord[no-2]];   /* the rest follows the last object's end */
 for(i=0;i<nr;++i) { a=(a+ral[i]-1u)&~(ral[i]-1u); rat[i]=a; a+=rz[i]; }
}
static long cost(void)
{
 static uint32_t tag[512]; static uint8_t dirty[512]; long t=0,k;
 place();
 for(k=0;k<nrec;++k) {
  uint32_t r=rec[k],a,l,s,o;
  if(r==0xffffffffu) { memset(tag,0xff,sizeof tag); memset(dirty,0,sizeof dirty); continue; }
  a=r&~15u; o=objof[k];
  if(o>=MAXO) { a=0x10000000u+rel[k]+(rat[o-MAXO]&0x0fffffffu); }
  else if(o) { o--; a=0x10000000u+rel[k]+(at[o]&0x0fffffffu); }
  l=a>>4; s=l&511;
  if(tag[s]!=l) { if(dirty[s] && tag[s]!=0xffffffffu)++t; ++t; tag[s]=l; dirty[s]=0; }
  if(r&1u)dirty[s]=1;
 }
 return t;
}
int main(int argc,char **argv)
{
 FILE *f; long iters,it,cur,bestc,startc; int i,a; char *colon;
 if(argc<9) { fprintf(stderr,"usage: dsplit OBJECTS GDATA GSIZE MINPAD MAXPAD ITERS SEED TRACE...\n"); return 2; }
 f=fopen(argv[1],"r"); if(!f)return 1;
 gdata=(uint32_t)strtoul(argv[2],0,16); gsize=(uint32_t)strtoul(argv[3],0,16);
 minp1=(uint32_t)atoi(argv[4]); maxpad=(uint32_t)strtoul(argv[5],&colon,10);
 maxsum=*colon==':' ? (uint32_t)strtoul(colon+1,0,10) : 2u*maxpad;
 iters=atol(argv[6]); srand((unsigned)atoi(argv[7]));
 if((iters && minp1>maxpad) || minp1%16u || maxpad%16u) { fprintf(stderr,"dsplit: MINPAD %u and MAXPAD %u: multiples of 16, MINPAD <= MAXPAD\n",minp1,maxpad); return 2; }
 for(;;) {
  char nm[64]; uint32_t s,z; unsigned al;
  if(fscanf(f,"%63s %x %x",nm,&s,&z)!=3)break;
  if(!strcmp(nm,"rest")) {
   if(fscanf(f,"%u",&al)!=1 || nr>=MAXR || !al || (al&(al-1u)))return 1;
   rs[nr]=s; rz[nr]=z; ral[nr]=al; ++nr;
  } else if(no<MAXO) { strcpy(name[no],nm); os_[no]=s; oz[no]=z; ++no; }
 }
 fclose(f);
 if(no<2) { fprintf(stderr,"dsplit: %s: fewer than two objects\n",argv[1]); return 1; }
 for(a=8;a<argc;++a) {
  char path[512],*colon; uint32_t tos[MAXO]; FILE *t; long n,k; int m=0;
  snprintf(path,sizeof path,"%s",argv[a]); colon=strchr(path,':');
  memcpy(tos,os_,sizeof tos);
  if(colon) {
   FILE *g; char nm[64]; uint32_t s,z;
   *colon=0; g=fopen(path,"r"); if(!g)return 1;
   while(m<no && fscanf(g,"%63s %x %x",nm,&s,&z)==3) { if(strcmp(nm,name[m])) { fprintf(stderr,"dsplit: %s: %s != %s\n",path,nm,name[m]); return 1; } tos[m++]=s; }
   fclose(g);
  }
  t=fopen(colon ? colon+1 : path,"rb"); if(!t)return 1;
  fseek(t,0,SEEK_END); n=ftell(t)/4; fseek(t,0,SEEK_SET);
  rec=realloc(rec,(size_t)(nrec+n)*4); if(!rec || fread(rec+nrec,4,(size_t)n,t)!=(size_t)n)return 1; nrec+=n; fclose(t);
  objof=realloc(objof,(size_t)nrec*4); rel=realloc(rel,(size_t)nrec*4); if(!objof || !rel)return 1;
  for(k=nrec-n;k<nrec;++k) {
   uint32_t ad=rec[k]&~15u;
   objof[k]=0; rel[k]=0;
   if(rec[k]==0xffffffffu) { ++frames; continue; }
   for(i=0;i<no;++i)if(ad-tos[i]<oz[i]) { objof[k]=(uint32_t)i+1u; rel[k]=ad-tos[i]; break; }
   if(!objof[k] && nr && !colon) {
    /* rest sections are in address order: the last starting at or below */
    int lo=0,hi=nr-1,j=-1;
    while(lo<=hi) { int mid=(lo+hi)/2; if(rs[mid]<=ad) { j=mid; lo=mid+1; } else hi=mid-1; }
    if(j>=0 && ad-rs[j]<((rz[j]+15u)&~15u)) { objof[k]=(uint32_t)(MAXO+j); rel[k]=ad-rs[j]; }
   }
  }
 }
 if(!frames) { fprintf(stderr,"dsplit: no frames in the traces\n"); return 1; }
 for(i=0;i<no-1;++i)ord[i]=i+1;
 p1=minp1; p2=iters ? 0 : maxpad; startc=cur=bestc=cost(); memcpy(best,ord,sizeof ord); b1=p1; b2=p2;
 for(it=0;it<iters;++it) {
  double T=200.0*pow(0.5/200.0,(double)it/iters); int x=rand()%(no-1),y=rand()%(no-1),t,sv[MAXO]; uint32_t s1=p1,s2=p2; long c; int m=rand()%6;
  memcpy(sv,ord,sizeof ord);
  if(m==0)p1=minp1+(uint32_t)(rand()%((maxpad-minp1)/16+1))*16u;
  else if(m==1)p2=(uint32_t)(rand()%(maxpad/16+1))*16u;
  else if(m<4) { t=ord[x]; ord[x]=ord[y]; ord[y]=t; }
  else { t=ord[x]; if(x<y)memmove(&ord[x],&ord[x+1],sizeof(int)*(y-x)); else memmove(&ord[y+1],&ord[y],sizeof(int)*(x-y)); ord[y]=t; }
  c=p1+p2>maxsum ? cur+1000000000L : cost();
  if(c<=cur || exp((double)(cur-c)/T)>(double)rand()/RAND_MAX) { cur=c; if(c<bestc) { bestc=c; memcpy(best,ord,sizeof ord); b1=p1; b2=p2; } }
  else { memcpy(ord,sv,sizeof ord); p1=s1; p2=s2; }
 }
 printf("transfers/frame first %ld best %ld (frames %ld) p1 %u p2 %u sdata_set %#x bss_set %#x\n",startc/frames,bestc/frames,frames,b1,b2,
        (gdata+b1)&0x1fffu,(gdata+b1+gsize+b2)&0x1fffu);
 for(i=0;i<no-1;++i)printf("%s\n",name[best[i]]);
 return 0;
}
