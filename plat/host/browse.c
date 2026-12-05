/* SPDX-License-Identifier: MIT */
/* The server browser's search for the PC's in-process bridge (plat/host/
 * net.c; docs/specs/net-master.md 3; tools/net/bridge.py Browse is the
 * cart's): the master's list merged with the LAN's STATUS replies, one
 * entry per address; every entry asked its status (STATUS, up to three
 * times 500 ms apart), and one that has not answered 2 s after its first
 * query is unreachable. The result: `first` (the address the link was
 * given) at the top, then the answering servers of this protocol by ping,
 * those of another protocol, the unreachable. Entries with one server id
 * (include/b64/net.h: one server at two addresses) are one row: the one
 * with the lowest ping, an answering one before one that is not. */
#define _DEFAULT_SOURCE 1   /* getifaddrs */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "engine/core/log.h"
#include "plat/host/host.h"
#define CAND_MAX 64u
#define TRIES 3u
#define TRY_US 500000u
#define ANSWER_US 2000000u
#define MASTER_S 3u
#define LAN_MAX 8u
typedef struct {
 uint32_t ip; uint16_t port;
 uint8_t first, master, answered, tries, merged;
 uint64_t sent[TRIES], first_us;
 uint32_t ping_ms;
 host_status_t st;   /* the answer's; before it, the master's fields */
} cand_t;
static struct {
 int fd, master_on;
 uint32_t nonce, lan_count, ncand, nres;
 uint16_t lan_port;
 uint32_t lan[LAN_MAX];
 uint64_t t0, lan_sent[TRIES], master_done;
 uint8_t lan_tries;
 host_fetch_t f;
 cand_t c[CAND_MAX];
 b64_net_server_t res[B64_NET_LIST_MAX];
 char body[65536];
} b = { .fd = -1 };
static uint64_t now_us(void)
{ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u; }
/* The candidate at ip:port; a new one when `add` (NULL when full). */
static cand_t *cand_at(uint32_t ip, uint16_t port, int add)
{
 uint32_t i;
 for(i=0;i<b.ncand;++i)if(b.c[i].ip==ip && b.c[i].port==port)return &b.c[i];
 if(!add || b.ncand>=CAND_MAX)return NULL;
 memset(&b.c[b.ncand],0,sizeof(cand_t));
 b.c[b.ncand].ip=ip; b.c[b.ncand].port=port;
 return &b.c[b.ncand++];
}
static cand_t *cand(uint32_t ip, uint16_t port) { return cand_at(ip,port,1); }
/* Nonce bits: the search's, then 0 unicast / 1 LAN broadcast, then the try. */
static void query(uint32_t ip, uint16_t port, uint32_t kind, uint32_t try)
{
 uint8_t d[B64_NET_STATUS_QUERY_BYTES]; struct sockaddr_in a;
 memset(&a,0,sizeof(a)); a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(ip); a.sin_port=htons(port);
 (void)sendto(b.fd,d,host_status_query(d,b.nonce<<4 | kind<<2 | try),0,(const struct sockaddr *)&a,sizeof(a));
}
static void lan_targets(void)
{
 const char *e=getenv("B64_NET_LAN"); struct ifaddrs *ifs=NULL,*i;
 b.lan_count=0;
 if(e) {
  /* a comma-separated list of addresses (tests: 127.255.255.255) */
  char list[256],*t,*save=NULL;
  strncpy(list,e,sizeof(list)-1u); list[sizeof(list)-1u]=0;
  for(t=strtok_r(list,",",&save);t && b.lan_count<LAN_MAX;t=strtok_r(NULL,",",&save)) {
   struct in_addr a;
   if(inet_aton(t,&a))b.lan[b.lan_count++]=ntohl(a.s_addr);
  }
  return;
 }
 b.lan[b.lan_count++]=0xffffffffu;
 if(getifaddrs(&ifs))return;
 for(i=ifs;i && b.lan_count<LAN_MAX;i=i->ifa_next) {
  uint32_t a;
  if(!i->ifa_addr || i->ifa_addr->sa_family!=AF_INET || !(i->ifa_flags&IFF_BROADCAST) || !i->ifa_broadaddr)continue;
  a=ntohl(((const struct sockaddr_in *)i->ifa_broadaddr)->sin_addr.s_addr);
  if(a && a!=0xffffffffu)b.lan[b.lan_count++]=a;
 }
 freeifaddrs(ifs);
}
static void lan_query(uint32_t try)
{
 uint32_t i,p;
 for(i=0;i<b.lan_count;++i)for(p=0;p<B64_NET_LAN_PORTS;++p)query(b.lan[i],(uint16_t)(b.lan_port+p),1u,try);
 b.lan_sent[try]=now_us(); b.lan_tries=(uint8_t)(try+1u);
}
int host_browse_start(const char *first)
{
 const char *m=host_master_url(),*lp=getenv("B64_NET_LAN_PORT"); int one=1;
 if(b.fd>=0)close(b.fd);
 if(b.master_on)host_fetch_stop(&b.f);
 b.ncand=b.nres=0; b.master_on=0; b.master_done=0;
 b.fd=socket(AF_INET,SOCK_DGRAM,0);
 if(b.fd<0) { log_printf("browse: socket: %s\n",strerror(errno)); return -1; }
 fcntl(b.fd,F_SETFL,O_NONBLOCK);
 (void)setsockopt(b.fd,SOL_SOCKET,SO_BROADCAST,&one,sizeof(one));
 b.t0=now_us();
 b.nonce=(uint32_t)(b.t0^(uint64_t)getpid()*2654435761u)&0x0fffffffu;
 if(first && *first) {
  char host[256]; const char *colon=strrchr(first,':'); struct addrinfo hint,*res=NULL;
  if(colon && (size_t)(colon-first)<sizeof(host)) {
   memcpy(host,first,(size_t)(colon-first)); host[colon-first]=0;
   memset(&hint,0,sizeof(hint)); hint.ai_family=AF_INET; hint.ai_socktype=SOCK_DGRAM;
   if(!getaddrinfo(*host ? host : "127.0.0.1",NULL,&hint,&res) && res) {
    cand_t *c=cand(ntohl(((const struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr),(uint16_t)atoi(colon+1));
    if(c)c->first=1;
    freeaddrinfo(res);
   }
  }
 }
 b.lan_port=(uint16_t)(lp && *lp ? atoi(lp) : (int)B64_NET_PORT);
 lan_targets();
 lan_query(0);
 if(*m) {
  char url[512];
  size_t n=strlen(m);
  snprintf(url,sizeof(url),"%.*s/list",(int)(n && m[n-1u]=='/' ? n-1u : n),m);
  if(!host_fetch_start(&b.f,url,NULL,MASTER_S,b.body,sizeof(b.body)))b.master_on=1;
  else log_printf("browse: no curl: the master is not asked\n");
 }
 if(!b.master_on)b.master_done=b.t0;
 log_printf("browse: start master=%s lan=%lu first=%s\n",*m ? m : "-",(unsigned long)b.lan_count,first && *first ? first : "-");
 return 0;
}
/* The value after "key": in one flat JSON object [o, end): a key is a
 * string followed by a colon (a string value is followed by , or }). */
static const char *json_value(const char *o, const char *end, const char *key)
{
 size_t k=strlen(key); const char *p;
 for(p=o;p+k+2<end;++p)
  if(p[0]=='"' && !strncmp(p+1,key,k) && p[k+1]=='"') {
   const char *v=p+k+2;
   while(v<end && *v==' ')++v;
   if(v>=end || *v!=':')continue;
   for(++v;v<end && *v==' ';++v) { }
   return v<end ? v : NULL;
  }
 return NULL;
}
static long json_num(const char *o, const char *end, const char *key, long fallback)
{ const char *v=json_value(o,end,key); return v && (*v=='-' || (*v>='0' && *v<='9')) ? strtol(v,NULL,10) : fallback; }
static int json_bool(const char *o, const char *end, const char *key)
{ const char *v=json_value(o,end,key); return v && !strncmp(v,"true",4); }
static void json_str(const char *o, const char *end, const char *key, char *out, uint32_t cap)
{
 const char *v=json_value(o,end,key); uint32_t n=0;
 out[0]=0;
 if(!v || *v!='"')return;
 for(++v;v<end && *v!='"' && n+1u<cap;++v) {
  if(*v=='\\' && v+1<end)++v;
  out[n++]=*v;
 }
 out[n]=0;
}
/* The end of the object at p ('{'): its '}', strings skipped. */
static const char *obj_end(const char *p)
{
 for(++p;*p && *p!='}';++p) {
  if(*p!='"')continue;
  for(++p;*p && *p!='"';++p)if(*p=='\\' && p[1])++p;
  if(!*p)break;
 }
 return *p ? p : NULL;
}
/* The master's {"servers":[{...},...]} (tools/master/worker.js). */
static void master_list(void)
{
 const char *p=strstr(b.body,"\"servers\""); uint32_t n=0;
 if(!p)return;
 while((p=strchr(p,'{'))!=NULL) {
  const char *q=obj_end(p); char ip[32]; struct in_addr a; long port; cand_t *c;
  if(!q)break;
  json_str(p,q,"ip",ip,sizeof(ip)); port=json_num(p,q,"port",0);
  if(inet_aton(ip,&a) && port>0 && port<65536 && (c=cand(ntohl(a.s_addr),(uint16_t)port))!=NULL) {
   c->master=1;
   if(!c->answered) {
    char id[24];
    json_str(p,q,"name",c->st.name,sizeof(c->st.name));
    json_str(p,q,"map",c->st.map,sizeof(c->st.map));
    json_str(p,q,"id",id,sizeof(id));
    c->st.id=strtoull(id,NULL,16);
    c->st.players=(uint8_t)json_num(p,q,"players",0); c->st.bots=(uint8_t)json_num(p,q,"bots",0);
    c->st.slots=(uint8_t)json_num(p,q,"slots",0); c->st.mode=(uint8_t)json_num(p,q,"mode",0);
    c->st.protocol=(uint16_t)json_num(p,q,"protocol",0);
    c->st.flags=(uint8_t)((json_bool(p,q,"custom_map") ? B64_NET_STATUS_CUSTOM : 0u) |
                          (json_bool(p,q,"pc_only") ? B64_NET_STATUS_PC_ONLY : 0u));
   }
   ++n;
  }
  p=q+1;
 }
 log_printf("browse: master listed %lu\n",(unsigned long)n);
}
static void receive(uint64_t now)
{
 uint8_t d[512]; struct sockaddr_in from; socklen_t fl=sizeof(from); ssize_t got;
 while((got=recvfrom(b.fd,d,sizeof(d),0,(struct sockaddr *)&from,&fl))>=0) {
  uint32_t nonce,kind,try; host_status_t st; cand_t *c; uint64_t sent;
  fl=sizeof(from);
  if((uint32_t)got<12u || d[0]!=B64_NET_VERSION || d[1]!=B64_NET_UDP_STATUS_REPLY)continue;
  nonce=(uint32_t)d[4]<<24 | (uint32_t)d[5]<<16 | (uint32_t)d[6]<<8 | d[7];
  if(nonce>>4!=b.nonce || host_status_read(d+12,(uint32_t)got-12u,&st))continue;
  kind=nonce>>2&3u; try=nonce&3u;
  if(try>=TRIES)continue;
  /* The address that answered, not the game port the reply names: they
   * differ behind a relay or a port mapping, and a reply keyed by the
   * named port made a candidate never queried, which kept the search open
   * (tools/net/bridge.py Browse.receive). A direct query's reply from an
   * address not queried is dropped for the same reason. */
  c=cand_at(ntohl(from.sin_addr.s_addr),ntohs(from.sin_port),kind!=0u);
  if(!c || c->answered)continue;
  sent=kind ? b.lan_sent[try] : c->sent[try];
  if(!sent)continue;
  c->answered=1; c->st=st; c->ping_ms=(uint32_t)((now-sent+500u)/1000u);
  if(!c->first_us)c->first_us=sent;
 }
}
int host_browse_step(void)
{
 uint64_t now=now_us(),until; uint32_t i,k;
 if(b.fd<0)return 0;
 receive(now);
 if(b.master_on) {
  int http, r=host_fetch_step(&b.f,&http);
  if(!r) {
   b.master_on=0; b.master_done=now;
   if(http==200)master_list();
   else log_printf("browse: master answered %d (curl exit %d)\n",http,b.f.status);
  }
 }
 if(b.lan_tries<TRIES && now-b.lan_sent[b.lan_tries-1u]>=TRY_US)lan_query(b.lan_tries);
 for(i=0;i<b.ncand;++i) {
  cand_t *c=&b.c[i];
  if(c->answered || c->tries>=TRIES || (c->tries && now-c->sent[c->tries-1u]<TRY_US))continue;
  if(!c->first && !c->master)continue;   /* LAN-heard: it answered already */
  c->sent[c->tries]=now; if(!c->tries)c->first_us=now;
  query(c->ip,c->port,0u,c->tries++);
 }
 /* done: the master answered (or failed), every entry answered or had
  * its 2 s, the LAN its 2 s */
 if(b.master_on || now-b.t0<ANSWER_US)return 1;
 for(i=0;i<b.ncand;++i)if(!b.c[i].answered && (!b.c[i].first_us || now-b.c[i].first_us<ANSWER_US))return 1;
 /* one row per server id: the lowest ping, answering first; it takes `first` */
 for(i=0;i<b.ncand;++i)for(k=i+1u;k<b.ncand;++k) {
  cand_t *x=&b.c[i],*y=&b.c[k],*keep,*drop;
  if(x->merged || y->merged || !x->st.id || x->st.id!=y->st.id)continue;
  keep=x->answered!=y->answered ? (x->answered ? x : y) : y->ping_ms<x->ping_ms ? y : x;
  drop=keep==x ? y : x;
  drop->merged=1; keep->first|=drop->first;
  log_printf("browse: id %016llx at %lu.%lu.%lu.%lu:%u merged into %lu.%lu.%lu.%lu:%u\n",(unsigned long long)keep->st.id,
             (unsigned long)(drop->ip>>24),(unsigned long)(drop->ip>>16&255u),(unsigned long)(drop->ip>>8&255u),
             (unsigned long)(drop->ip&255u),(unsigned)drop->port,(unsigned long)(keep->ip>>24),(unsigned long)(keep->ip>>16&255u),
             (unsigned long)(keep->ip>>8&255u),(unsigned long)(keep->ip&255u),(unsigned)keep->port);
 }
 /* the list: first, then this protocol's by ping, another protocol's, the unreachable */
 b.nres=0;
 for(k=0;k<4u;++k)for(;;) {
  cand_t *best=NULL;
  for(i=0;i<b.ncand;++i) {
   cand_t *c=&b.c[i]; uint32_t cls=c->first ? 0u : !c->answered ? 3u : c->st.protocol==B64_QW_PROTOCOL ? 1u : 2u;
   if(c->merged || c->tries==0xffu || cls!=k)continue;
   if(!best || c->ping_ms<best->ping_ms)best=c;
  }
  if(!best)break;
  best->tries=0xffu;   /* taken */
  if(b.nres<B64_NET_LIST_MAX) {
   b64_net_server_t *e=&b.res[b.nres++];
   memset(e,0,sizeof(*e));
   e->ip=best->ip; e->port=best->port; e->ping_ms=(uint16_t)(best->ping_ms>65535u ? 65535u : best->ping_ms);
   e->state=!best->answered ? B64_NET_LIST_UNREACHABLE : best->st.protocol==B64_QW_PROTOCOL ? B64_NET_LIST_OK : B64_NET_LIST_PROTOCOL;
   e->players=best->st.players; e->bots=best->st.bots; e->slots=best->st.slots; e->flags=best->st.flags;
   memcpy(e->name,best->st.name,sizeof(e->name)); memcpy(e->map,best->st.map,sizeof(e->map));
  }
 }
 until=now-b.t0;
 log_printf("browse: done entries=%lu candidates=%lu us=%lu\n",(unsigned long)b.nres,(unsigned long)b.ncand,(unsigned long)until);
 close(b.fd); b.fd=-1;
 return 0;
}
const b64_net_server_t *host_browse_result(uint32_t *count) { *count=b.nres; return b.res; }
