/* SPDX-License-Identifier: MIT */
/* hot.ld's render window for several builds at once (tools/layout/README.md):
 * simulated annealing of the window's order against a model of the VR4300's
 * 16 KiB direct-mapped I-cache (512 lines of 32 bytes, cold at each traced
 * frame), over frames traced in several builds of one tree (the game build
 * first, then e.g. the posed scenes' engine-only builds). Each build places
 * the prefix, then the window, skipping entries it lacks, then the rest of
 * its .text in link order. Entries some build lacks (the game's) stay after
 * all others in the window, so that their absence moves nothing before them.
 * Moves: swap two entries, move one, move a run of up to eight, add a traced
 * section from the rest, drop one.
 *
 *   place DIR ITERATIONS SEED [T0 T1] > order.txt   (stderr: misses per frame, progress)
 *
 * DIR from `layout.py prep2`: entries.txt (index hits builds-present entry),
 * build<k>.txt (hex base, count; then index size align in link order),
 * lists.txt (prefix and window as indices), trace.bin ((index, offset) u32
 * pairs; (0xffffffff, k | weight << 8) starts a frame of build k whose
 * misses count weight times, 0 meaning 1), and optionally weights.txt
 * (index weight: a miss on that section's lines costs weight, default 1;
 * m64weights.py from the cart's PC samples). ITERATIONS 0 prints the misses
 * of the window as given (unweighted, per frame); with PLACE_SECTIONS=FILE
 * it also writes each section's misses a frame (index misses) to FILE.
 * PLACE_KEEP="TEXT ...": the entries whose hot.ld name contains one of the
 * texts are put in the window (at its end) when the given window lacks them
 * and are never dropped from it (only moved).
 * Deterministic for a given SEED (rand()). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#define MAXU 16384
#define MAXB 8
#define MAXF 256
static int nu, nb, hits[MAXU], late[MAXU], keep[MAXU];
static uint32_t base[MAXB], start[MAXB][MAXU];
static int nrow[MAXB], *row[MAXB], size[MAXB][MAXU], align_[MAXB][MAXU];
static int npre, pre[MAXU], inpre[MAXU];
static int nwin, win[MAXU], inwin[MAXU], nearly, save[MAXU], bestwin[MAXU], nbest;
static int cand[MAXU], ncand;
static uint32_t *ru, *ro;
static long nrec, fmiss[MAXF], fw[MAXU], smiss[MAXU];
static int nframes;
static uint32_t put(int b, int u, uint32_t a)
{
 uint32_t al=(uint32_t)align_[b][u];
 a=(a+al-1u)&~(al-1u); start[b][u]=a; return a+(uint32_t)size[b][u];
}
static void place(void)
{
 int b,i;
 for(b=0;b<nb;++b) {
  uint32_t a=base[b];
  for(i=0;i<npre;++i)if(size[b][pre[i]]>=0)a=put(b,pre[i],a);
  for(i=0;i<nwin;++i)if(size[b][win[i]]>=0)a=put(b,win[i],a);
  for(i=0;i<nrow[b];++i)if(!inpre[row[b][i]] && !inwin[row[b][i]])a=put(b,row[b][i],a);
 }
}
/* The weighted misses (weights.txt, counted in 256ths, times the frame's
 * weight; returned in misses, so the anneal's temperatures keep their
 * scale); perframe: the misses (unweighted) into fmiss and smiss, their
 * total returned. */
static long cost(int perframe)
{
 static uint32_t tag[512]; long miss=0,k,f0=0,w=1,wmiss=0,fsum=0; int b=0,f=-1;
 place();
 for(k=0;k<nrec;++k) {
  uint32_t l;
  if(ru[k]==0xffffffffu) {
   if(perframe && f>=0 && f<MAXF)fmiss[f]=miss-f0;
   wmiss+=w*fsum;
   ++f; f0=miss; fsum=0; b=(int)(ro[k]&255u); w=ro[k]>>8 ? (long)(ro[k]>>8) : 1; memset(tag,0xff,sizeof(tag)); continue;
  }
  l=(start[b][ru[k]]+ro[k])>>5;
  if(tag[l&511]!=l) { tag[l&511]=l; ++miss; fsum+=fw[ru[k]]; if(perframe)++smiss[ru[k]]; }
 }
 if(perframe && f>=0 && f<MAXF)fmiss[f]=miss-f0;
 nframes=f+1;
 return perframe ? miss : (wmiss+w*fsum+128)>>8;
}
/* The window's entries a build lacks follow the others: [0,nearly) are
 * entries every build has, [nearly,nwin) the rest. */
static void range_of(int u, int *lo, int *hi) { if(late[u]) { *lo=nearly; *hi=nwin; } else { *lo=0; *hi=nearly; } }
static void insert(int u, int at) { memmove(&win[at+1],&win[at],sizeof(int)*(size_t)(nwin-at)); win[at]=u; ++nwin; inwin[u]=1; if(!late[u])++nearly; }
static int take(int at) { int u=win[at]; memmove(&win[at],&win[at+1],sizeof(int)*(size_t)(nwin-at-1)); --nwin; inwin[u]=0; if(!late[u])--nearly; return u; }
static void report(const char *what, long total)
{
 int f;
 cost(1);
 fprintf(stderr,"%s misses %ld window %d:",what,total,nwin);
 for(f=0;f<nframes && f<MAXF;++f)fprintf(stderr," %ld",fmiss[f]);
 fprintf(stderr,"\n");
}
static FILE *open_in(const char *dir, const char *name, const char *mode)
{
 char path[4096]; snprintf(path,sizeof(path),"%s/%s",dir,name); return fopen(path,mode);
}
int main(int argc,char **argv)
{
 char line[4096],word[16],mask[16]; FILE *f; long it,iters,cur,best; int i,b,u,n,at;
 const char *keeps=getenv("PLACE_KEEP");
 double t0=argc>5 ? atof(argv[4]) : 300.0, t1=argc>5 ? atof(argv[5]) : 0.3;
 if(argc<4) { fprintf(stderr,"usage: place DIR ITERATIONS SEED [T0 T1]\n"); return 2; }
 iters=atol(argv[2]); srand((unsigned)atoi(argv[3]));
 f=open_in(argv[1],"entries.txt","r"); if(!f)return 1;
 while(fgets(line,sizeof(line),f)) {
  at=0;
  if(sscanf(line,"%d %d %15s %n",&u,&n,mask,&at)!=3 || u<0 || u>=MAXU)return 1;
  hits[u]=n; late[u]=strchr(mask,'0')!=NULL; if(u+1>nu)nu=u+1; nb=(int)strlen(mask);
  if(keeps) {
   char name[4096]; const char *k=keeps; size_t len;
   snprintf(name,sizeof(name),"%s",line+at); name[strcspn(name,"\n")]=0;
   while(*k) {
    char text[512];
    k+=strspn(k," "); len=strcspn(k," ");
    if(!len)break;
    if(len<sizeof(text)) { memcpy(text,k,len); text[len]=0; if(name[0] && strstr(name,text))keep[u]=1; }
    k+=len;
   }
  }
 }
 fclose(f);
 if(nb<1 || nb>MAXB)return 1;
 for(b=0;b<nb;++b) {
  char name[32]; unsigned x;
  for(u=0;u<nu;++u)size[b][u]=-1;
  snprintf(name,sizeof(name),"build%d.txt",b); f=open_in(argv[1],name,"r"); if(!f)return 1;
  if(fscanf(f,"%x %d",&x,&nrow[b])!=2)return 1;
  base[b]=x; row[b]=malloc(sizeof(int)*(size_t)nrow[b]); if(!row[b])return 1;
  for(i=0;i<nrow[b];++i) { int s,a; if(fscanf(f,"%d %d %d",&u,&s,&a)!=3 || u<0 || u>=nu)return 1; row[b][i]=u; size[b][u]=s; align_[b][u]=a; }
  fclose(f);
 }
 f=open_in(argv[1],"lists.txt","r"); if(!f)return 1;
 while(fscanf(f,"%15s %d",word,&n)==2) {
  for(i=0;i<n;++i) {
   if(fscanf(f,"%d",&u)!=1 || u<0 || u>=nu)return 1;
   if(!strcmp(word,"prefix")) { pre[npre++]=u; inpre[u]=1; }
   else if(!inwin[u]) { int lo,hi; range_of(u,&lo,&hi); insert(u,hi); }
  }
 }
 fclose(f);
 for(u=0;u<nu;++u)if(keep[u] && !inwin[u] && !inpre[u] && size[0][u]>=0) { int lo,hi; range_of(u,&lo,&hi); insert(u,hi); }
 f=open_in(argv[1],"trace.bin","rb"); if(!f)return 1;
 fseek(f,0,SEEK_END); nrec=ftell(f)/8; fseek(f,0,SEEK_SET);
 ru=malloc((size_t)nrec*4); ro=malloc((size_t)nrec*4); if(!ru || !ro)return 1;
 for(it=0;it<nrec;++it) { uint32_t r[2]; if(fread(r,4,2,f)!=2)return 1; ru[it]=r[0]; ro[it]=r[1]; }
 fclose(f);
 for(u=0;u<nu;++u)fw[u]=256;
 f=open_in(argv[1],"weights.txt","r");
 if(f) {
  double x;
  while(fscanf(f,"%d %lf",&u,&x)==2)if(u>=0 && u<nu && x>0.0)fw[u]=lround(256.0*x);
  fclose(f);
 }
 for(u=0;u<nu;++u)if(hits[u]>0 && !inpre[u] && size[0][u]>=0)cand[ncand++]=u;
 cur=best=cost(0); nbest=nwin; memcpy(bestwin,win,sizeof(int)*(size_t)nwin);
 if(!iters && getenv("PLACE_DUMP")) {
  /* ITERATIONS 0, PLACE_DUMP=k: every section's address in build k (index address), to check the model against a link */
  b=atoi(getenv("PLACE_DUMP"));
  for(i=0;i<nrow[b];++i)fprintf(stderr,"dump %d %08x\n",row[b][i],start[b][row[b][i]]);
 }
 fprintf(stderr,"builds %d records %ld candidates %d\n",nb,nrec,ncand);
 report("start",cur);
 if(!iters && getenv("PLACE_SECTIONS")) {
  FILE *o=fopen(getenv("PLACE_SECTIONS"),"w");
  if(!o)return 1;
  for(u=0;u<nu;++u)if(smiss[u])fprintf(o,"%d %.3f\n",u,(double)smiss[u]/(nframes ? nframes : 1));
  fclose(o);
 }
 for(it=0;it<iters;++it) {
  double t=t0*pow(t1/t0,(double)it/iters); int nsave=nwin,esave=nearly,move=rand()%12,a,c,lo,hi,len,k; long next;
  memcpy(save,win,sizeof(int)*(size_t)nwin);
  if(move<4 && nwin>1) { a=rand()%nwin; range_of(win[a],&lo,&hi); c=lo+rand()%(hi-lo); k=win[a]; win[a]=win[c]; win[c]=k; }
  else if(move<7 && nwin>1) { a=rand()%nwin; k=take(a); range_of(k,&lo,&hi); insert(k,lo+rand()%(hi-lo+1)); }
  else if(move<9 && nwin>2) {
   int blk[8];
   a=rand()%nwin; range_of(win[a],&lo,&hi); len=1+rand()%8; if(a+len>hi)len=hi-a;
   for(k=0;k<len;++k)blk[k]=take(a);
   range_of(blk[0],&lo,&hi); c=lo+rand()%(hi-lo+1);
   for(k=len-1;k>=0;--k)insert(blk[k],c);
  }
  else if(move<11 && ncand) { k=cand[rand()%ncand]; if(inwin[k])continue; range_of(k,&lo,&hi); insert(k,lo+rand()%(hi-lo+1)); }
  else if(move==11 && nwin>1) { a=rand()%nwin; if(keep[win[a]])continue; (void)take(a); }
  else continue;
  next=cost(0);
  if(next<=cur || exp((double)(cur-next)/t)>(double)rand()/RAND_MAX) {
   cur=next;
   if(cur<best) { best=cur; nbest=nwin; memcpy(bestwin,win,sizeof(int)*(size_t)nwin); }
  } else {
   for(i=0;i<nwin;++i)inwin[win[i]]=0;
   nwin=nsave; nearly=esave; memcpy(win,save,sizeof(int)*(size_t)nwin);
   for(i=0;i<nwin;++i)inwin[win[i]]=1;
  }
  if(!(it%5000))fprintf(stderr,"it %ld t %.2f cur %ld best %ld window %d\n",it,t,cur,best,nwin);
 }
 for(i=0;i<nwin;++i)inwin[win[i]]=0;
 nwin=nbest; memcpy(win,bestwin,sizeof(int)*(size_t)nwin);
 nearly=0; for(i=0;i<nwin;++i) { inwin[win[i]]=1; if(!late[win[i]])++nearly; }
 report("best",best);
 for(i=0;i<nwin;++i)printf("%d\n",win[i]);
 return 0;
}
