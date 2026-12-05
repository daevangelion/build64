/* SPDX-License-Identifier: MIT */
/* Custom maps on the host (plat/host/custom.h, docs/specs/net-custommaps.md):
 * the cache, the cook as a child process, the slot image's mount, and the
 * download the host transport (plat/host/net.c, B64_NET_UDP) does in place
 * of the bridge: MAPINFO seen in the server's messages, the files fetched
 * in numbered chunks (MAPREQ, MAPCHUNK, MAPACK), checked by SHA-256, kept
 * in the cache by hash, cooked for the PC (the full map), written to the
 * host's slot, and MAPREADY to the client (progress, then the slot). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "b64/pack.h"
#include "b64/res.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/net/custom.h"
#include "engine/res/overlay.h"
#include "engine/res/packint.h"
#include "engine/res/sha256.h"
#include "plat/host/host.h"
#include "plat/host/custom.h"
#include "plat/host/net.h"

static char cache[1024];
const char *host_map_cache(void)
{
 const char *e=getenv("B64_MAP_CACHE"),*x=getenv("XDG_CACHE_HOME"),*h=getenv("HOME");
 char tmp[1024]; size_t k;
 if(cache[0])return cache;
 if(e && *e)snprintf(cache,sizeof(cache),"%s",e);
 else if(x && *x)snprintf(cache,sizeof(cache),"%s/build64/maps",x);
 else if(h && *h)snprintf(cache,sizeof(cache),"%s/.cache/build64/maps",h);
 else return NULL;
 /* mkdir -p */
 snprintf(tmp,sizeof(tmp),"%s",cache);
 for(k=1;tmp[k];++k)if(tmp[k]=='/') { tmp[k]=0; (void)mkdir(tmp,0755); tmp[k]='/'; }
 if(mkdir(tmp,0755) && errno!=EEXIST) { cache[0]=0; return NULL; }
 return cache;
}
void host_hex(const uint8_t *b,uint32_t n,char *out)
{
 static const char d[]="0123456789abcdef"; uint32_t i;
 for(i=0;i<n;++i) { out[2*i]=d[b[i]>>4]; out[2*i+1]=d[b[i]&15]; }
 out[2*n]=0;
}
/* sh -c "cd ROOT && COOK -m tools.cook.n64_custom 'arg'... >> log 2>&1" */
pid_t host_cook_start(const char *const *args,const char *log)
{
 static char cmd[8192]; const char *root=getenv("B64_ROOT"),*py=getenv("B64_COOK"); size_t at; unsigned k; pid_t pid;
 at=(size_t)snprintf(cmd,sizeof(cmd),"cd '%s' && exec %s -m tools.cook.n64_custom",root && *root ? root : ".",py && *py ? py : "python3");
 for(k=0;args[k];++k) {
  const char *a=args[k];
  if(strchr(a,'\'') || at+strlen(a)+4u>=sizeof(cmd))return -1;
  at+=(size_t)snprintf(cmd+at,sizeof(cmd)-at," '%s'",a);
 }
 if(log && at+strlen(log)+16u<sizeof(cmd))at+=(size_t)snprintf(cmd+at,sizeof(cmd)-at," >> '%s' 2>&1",log);
 log_printf("custom: cook %s\n",cmd); log_flush();
 pid=fork();
 if(pid==0) { execl("/bin/sh","sh","-c",cmd,(char *)NULL); _exit(127); }
 return pid;
}
int host_cook_poll(pid_t pid,int *status)
{
 int st; pid_t r=waitpid(pid,&st,WNOHANG);
 if(r==0)return 0;
 if(r<0)return -1;
 *status=WIFEXITED(st) ? WEXITSTATUS(st) : -1;
 return 1;
}
int host_cook_run(const char *const *args,const char *log)
{
 int status; pid_t pid=host_cook_start(args,log);
 if(pid<0)return -1;
 for(;;) {
  int r=host_cook_poll(pid,&status);
  if(r)return r<0 ? -1 : status;
  host_nap();
 }
}
long host_read_file(const char *path,uint8_t **out,uint32_t max)
{
 FILE *f=fopen(path,"rb"); long n; uint8_t *p;
 *out=NULL;
 if(!f)return -1;
 if(fseek(f,0,SEEK_END) || (n=ftell(f))<0 || (unsigned long)n>max || fseek(f,0,SEEK_SET)) { fclose(f); return -1; }
 p=malloc((size_t)n+1u);
 if(!p || fread(p,1,(size_t)n,f)!=(size_t)n) { free(p); fclose(f); return -1; }
 fclose(f); *out=p;
 return n;
}
int host_write_file(const char *path,const uint8_t *b,uint32_t n)
{
 char tmp[1100]; FILE *f;
 /* per process: clients sharing a cache write the same file at once (the bots of tools/net/hw-run.sh) */
 snprintf(tmp,sizeof(tmp),"%s.%ld.part",path,(long)getpid());
 if(!(f=fopen(tmp,"wb")))return -1;
 if(fwrite(b,1,n,f)!=n) { fclose(f); return -1; }
 if(fclose(f) || rename(tmp,path))return -1;
 return 0;
}
uint32_t host_content_id(void)
{
 const b64_filetable_t *t=pack_table();
 return t && t->bytes ? b64_crc32(0,t->bytes,B64_FILE_HEADER+t->count*B64_FILE_ENTRY) : 0u;
}
int host_overlay_mount_file(const char *path,const uint8_t *map_sha,const uint8_t *art_sha,char why[48])
{
 b64_overlay_call_t c; uint32_t rom,bytes; FILE *f; uint8_t head[B64_SLOT_HEADER];
 memset(&c,0,sizeof(c));
 if(host_slot_load(path,&rom,&bytes)) { snprintf(why,48,"custom map: cannot load %s",path); return -1; }
 if(!map_sha) {
  if(!(f=fopen(path,"rb")) || fread(head,1,sizeof(head),f)!=sizeof(head)) { if(f)fclose(f); snprintf(why,48,"custom map: short slot"); return -1; }
  fclose(f);
  memcpy(c.map_sha,head+48,32); memcpy(c.art_sha,head+80,32);
 } else { memcpy(c.map_sha,map_sha,32); memcpy(c.art_sha,art_sha,32); }
 c.rom=rom; c.bytes=bytes; c.content=host_content_id();
 if(b64_overlay_mount(&c)) { snprintf(why,48,"%s",c.why); return -1; }
 return 0;
}

/* ---- the download in place of the bridge (B64_NET_UDP) ---- */
#define WINDOW_ACK_US 50000u
#define REQ_AGAIN_US 1000000u
#define PROGRESS_US 250000u
enum { F_IDLE, F_DOWNLOAD, F_COOK, F_DONE, F_FAILED };
static struct {
 int state, file, tries;
 b64_mapinfo_t mi;
 uint8_t *data[2]; uint8_t *got[2]; uint32_t chunks[2], have[2], next[2];
 uint64_t t_req, t_ack, t_progress;
 pid_t cook;
 char path[2][1100], out[1100], log[1100];
} f;
static uint64_t now_us(void)
{ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u; }
static void put32(uint8_t *p,uint32_t v) { p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }
static void ready_msg(unsigned phase,uint32_t done,uint32_t total,uint32_t rom,uint32_t bytes)
{
 uint8_t m[B64_MAPREADY_BYTES];
 m[0]=B64_NET_MSG_MAPREADY; m[1]=(uint8_t)phase; put32(m+2,done); put32(m+6,total); put32(m+10,rom); put32(m+14,bytes);
 host_net_to_client(m,sizeof(m));
}
static void refuse(const char *why)
{
 uint8_t m[48]; size_t n=strlen(why);
 if(n>46)n=46;
 m[0]=B64_NET_MSG_MAPREFUSE; memcpy(m+1,why,n); m[1+n]=0;
 host_net_to_client(m,(uint32_t)n+2u);
 log_printf("custom: refused: %s\n",why);
 f.state=F_FAILED;
}
static void file_size(int k,uint32_t *bytes) { *bytes=k ? f.mi.art_bytes : f.mi.map_bytes; }
static void drop_buffers(void)
{ int k; for(k=0;k<2;++k) { free(f.data[k]); free(f.got[k]); f.data[k]=f.got[k]=NULL; } }
void host_dl_reset(void)
{
 if(f.state==F_COOK && f.cook>0) { kill(f.cook,SIGTERM); (void)waitpid(f.cook,NULL,0); }
 drop_buffers();
 memset(&f,0,sizeof(f));
}
static int cached(int k)
{
 uint8_t *p; long n; uint32_t want; uint8_t d[32]; b64_sha256_t s;
 file_size(k,&want);
 n=host_read_file(f.path[k],&p,want);
 if(n!=(long)want) { free(p); return 0; }
 b64_sha256_init(&s); b64_sha256_update(&s,p,want); b64_sha256_final(&s,d);
 free(p);
 return !memcmp(d,k ? f.mi.art_sha : f.mi.map_sha,32);
}
static void send_req(void)
{
 uint8_t m[6]; m[0]=B64_QW_MAPREQ; m[1]=(uint8_t)f.file; b64_put_le32(m+2,f.next[f.file]);
 host_net_to_server(m,sizeof(m)); f.t_req=now_us();
}
static void send_ack(void)
{
 uint8_t m[10]; uint32_t bits=0,k,i=f.file;
 for(k=0;k<32u;++k) { uint32_t c=f.next[i]+1u+k; if(c<f.chunks[i] && f.got[i][c])bits|=1u<<k; }
 m[0]=B64_QW_MAPACK; m[1]=(uint8_t)i; b64_put_le32(m+2,f.next[i]); b64_put_le32(m+6,bits);
 host_net_to_server(m,sizeof(m)); f.t_ack=now_us();
}
static void start_cook(void)
{
 const char *cart=host_cart_path(); const char *args[16]; unsigned k=0;
 args[k++]="cook"; args[k++]="--rom"; args[k++]=cart; args[k++]="--map"; args[k++]=f.path[0];
 if(f.mi.art_bytes) { args[k++]="--art-blob"; args[k++]=f.path[1]; }
 args[k++]="--target"; args[k++]="pc"; args[k++]="--name"; args[k++]=f.mi.name; args[k++]="-o"; args[k++]=f.out; args[k]=NULL;
 f.cook=host_cook_start(args,f.log);
 if(f.cook<0) { refuse("custom map: cannot start the cook"); return; }
 f.state=F_COOK; f.t_progress=0;
}
static void write_slot(void)
{
 uint32_t rom,bytes;
 ready_msg(B64_MAP_PHASE_WRITE,0,0,0,0);
 if(host_slot_load(f.out,&rom,&bytes)) { refuse("custom map: cannot write the slot"); return; }
 log_printf("custom: slot rom=%lu bytes=%lu\n",(unsigned long)rom,(unsigned long)bytes);
 ready_msg(B64_MAP_PHASE_READY,bytes,bytes,rom,bytes);
 f.state=F_DONE;
}
/* The next file to fetch, or the cook (or the cached cook) when both are here. */
static void advance(void)
{
 while(f.file<2) {
  uint32_t size; file_size(f.file,&size);
  if(!size || cached(f.file)) { log_printf("custom: %s %s\n",f.file ? "art" : "map",size ? "from the cache" : "none"); ++f.file; continue; }
  /* the sizes were bounded by b64_mapinfo_read before this allocation */
  f.chunks[f.file]=(size+B64_MAP_CHUNK-1u)/B64_MAP_CHUNK;
  f.data[f.file]=malloc(size); f.got[f.file]=calloc(f.chunks[f.file],1);
  if(!f.data[f.file] || !f.got[f.file]) { refuse("custom map: out of memory"); return; }
  f.have[f.file]=0; f.next[f.file]=0;
  f.state=F_DOWNLOAD; send_req();
  log_printf("custom: downloading %s %lu bytes\n",f.file ? "art" : "map",(unsigned long)size);
  return;
 }
 if(access(f.out,R_OK)==0) { log_printf("custom: cooked map from the cache\n"); write_slot(); return; }
 start_cook();
}
void host_dl_mapinfo(const uint8_t *msg,uint32_t n)
{
 b64_mapinfo_t mi; const char *dir; char hm[65],ha[65];
 if(b64_mapinfo_read(msg,n,&mi))return;
 if(f.state!=F_IDLE && !memcmp(mi.map_sha,f.mi.map_sha,32) && !memcmp(mi.art_sha,f.mi.art_sha,32))return;
 host_dl_reset();
 f.mi=mi;
 if(!(dir=host_map_cache())) { refuse("custom map: no cache directory"); return; }
 host_hex(mi.map_sha,32,hm); host_hex(mi.art_sha,32,ha);
 snprintf(f.path[0],sizeof(f.path[0]),"%s/%s.map",dir,hm);
 snprintf(f.path[1],sizeof(f.path[1]),"%s/%s.art",dir,ha);
 snprintf(f.out,sizeof(f.out),"%s/%08lx-%.16s-%.16s-pc.b64c",dir,(unsigned long)host_content_id(),hm,ha);
 snprintf(f.log,sizeof(f.log),"%s/cook.log",dir);
 log_printf("custom: map %s map_sha=%s art_sha=%s\n",mi.name,hm,ha);
 f.state=F_DOWNLOAD; f.file=0;
 advance();
}
int host_dl_chunk(const uint8_t *m,uint32_t n)
{
 uint32_t k,chunk,len,size,want; b64_sha256_t s; uint8_t d[32];
 if(n<8u || m[0]!=B64_QW_MAPCHUNK)return 0;
 if(f.state!=F_DOWNLOAD || m[1]!=(uint8_t)f.file)return 1;
 k=(uint32_t)f.file; chunk=b64_le32(m+2); len=(uint32_t)m[6] | (uint32_t)m[7]<<8;
 file_size((int)k,&size);
 if(chunk>=f.chunks[k] || n!=8u+len)return 1;
 want=chunk+1u==f.chunks[k] ? size-chunk*B64_MAP_CHUNK : B64_MAP_CHUNK;
 if(len!=want || f.got[k][chunk])return 1;
 memcpy(f.data[k]+chunk*B64_MAP_CHUNK,m+8,len); f.got[k][chunk]=1; f.have[k]+=len;
 while(f.next[k]<f.chunks[k] && f.got[k][f.next[k]])++f.next[k];
 if(f.next[k]<f.chunks[k])return 1;
 send_ack();
 b64_sha256_init(&s); b64_sha256_update(&s,f.data[k],size); b64_sha256_final(&s,d);
 if(memcmp(d,k ? f.mi.art_sha : f.mi.map_sha,32)) {
  log_printf("custom: %s hash mismatch\n",k ? "art" : "map");
  if(++f.tries>=3) { refuse("custom map: download hash mismatch"); return 1; }
  memset(f.got[k],0,f.chunks[k]); f.have[k]=0; f.next[k]=0; send_req();
  return 1;
 }
 if(host_write_file(f.path[k],f.data[k],size)) { refuse("custom map: cannot write the cache"); return 1; }
 log_printf("custom: %s downloaded %lu bytes, hash checked\n",k ? "art" : "map",(unsigned long)size);
 free(f.data[k]); free(f.got[k]); f.data[k]=f.got[k]=NULL;
 ++f.file;
 advance();
 return 1;
}
void host_dl_step(void)
{
 uint64_t now=now_us(); int status,r;
 if(f.state==F_DOWNLOAD) {
  uint32_t done=f.file ? f.mi.map_bytes+f.have[1] : f.have[0];
  if(now-f.t_req>=REQ_AGAIN_US && !f.have[f.file])send_req();
  else if(now-f.t_ack>=WINDOW_ACK_US)send_ack();
  if(now-f.t_progress>=PROGRESS_US) { ready_msg(B64_MAP_PHASE_DOWNLOAD,done,f.mi.map_bytes+f.mi.art_bytes,0,0); f.t_progress=now; }
 } else if(f.state==F_COOK) {
  if(now-f.t_progress>=REQ_AGAIN_US) { ready_msg(B64_MAP_PHASE_COOK,0,0,0,0); f.t_progress=now; }
  r=host_cook_poll(f.cook,&status);
  if(r<0) refuse("custom map: the cook failed");
  else if(r) {
   f.cook=0;
   log_printf("custom: cook exit %d\n",status);
   if(status==0)write_slot();
   else refuse(status==2 ? "custom map: invalid map or art" : "custom map: the cook failed");
  }
 }
}
