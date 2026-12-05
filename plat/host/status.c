/* SPDX-License-Identifier: MIT */
/* A server's status (docs/specs/net-master.md 2, include/b64/net.h
 * B64_NET_STATUS_*): the STATUS query and reply on the game port, and the
 * master heartbeat's JSON body; the parts other features own (bots, the
 * custom-map flags) and the master's URL. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>
#include "plat/host/host.h"
/* The build's master (make B64_MASTER_URL=https://HOST): empty until the
 * Worker (tools/master) has the user's hostname. */
#ifndef B64_MASTER_URL
#define B64_MASTER_URL ""
#endif
int32_t host_status_bots;
uint8_t host_status_custom;
void server_status_set_bots(int32_t bots) { host_status_bots=bots<0 ? 0 : bots>255 ? 255 : bots; }
void server_status_set_custom(uint8_t flags) { host_status_custom=(uint8_t)(flags&(B64_NET_STATUS_CUSTOM|B64_NET_STATUS_PC_ONLY)); }
const char *host_master_url(void)
{
 const char *e=getenv("B64_NET_MASTER");
 return e ? e : B64_MASTER_URL;
}
uint32_t host_status_write(const host_status_t *s, uint8_t *out, int with_id)
{
 uint32_t nl=(uint32_t)strlen(s->name),ml=(uint32_t)strlen(s->map),k,at;
 if(nl>B64_NET_STATUS_NAME_MAX)nl=B64_NET_STATUS_NAME_MAX;
 if(ml>B64_NET_STATUS_MAP_MAX)ml=B64_NET_STATUS_MAP_MAX;
 out[0]=(uint8_t)(s->protocol>>8); out[1]=(uint8_t)s->protocol; out[2]=(uint8_t)(s->port>>8); out[3]=(uint8_t)s->port;
 out[4]=s->players; out[5]=s->bots; out[6]=s->slots; out[7]=s->flags; out[8]=s->mode; out[9]=(uint8_t)nl; out[10]=(uint8_t)ml;
 memcpy(out+B64_NET_STATUS_FIXED,s->name,nl); memcpy(out+B64_NET_STATUS_FIXED+nl,s->map,ml);
 at=B64_NET_STATUS_FIXED+nl+ml;
 if(!with_id)return at;
 for(k=0;k<B64_NET_STATUS_ID_BYTES;++k)out[at+k]=(uint8_t)(s->id>>(56u-8u*k));
 return at+B64_NET_STATUS_ID_BYTES;
}
int host_status_read(const uint8_t *p, uint32_t bytes, host_status_t *s)
{
 uint32_t nl,ml,k,at;
 if(bytes<B64_NET_STATUS_FIXED)return -1;
 nl=p[9]; ml=p[10];
 if(nl>B64_NET_STATUS_NAME_MAX || ml>B64_NET_STATUS_MAP_MAX || B64_NET_STATUS_FIXED+nl+ml>bytes)return -1;
 memset(s,0,sizeof(*s));
 s->protocol=(uint16_t)(p[0]<<8 | p[1]); s->port=(uint16_t)(p[2]<<8 | p[3]);
 s->players=p[4]; s->bots=p[5]; s->slots=p[6]; s->flags=p[7]; s->mode=p[8];
 memcpy(s->name,p+B64_NET_STATUS_FIXED,nl); memcpy(s->map,p+B64_NET_STATUS_FIXED+nl,ml);
 at=B64_NET_STATUS_FIXED+nl+ml;
 if(bytes>=at+B64_NET_STATUS_ID_BYTES)for(k=0;k<B64_NET_STATUS_ID_BYTES;++k)s->id=s->id<<8 | p[at+k];
 return 0;
}
uint64_t host_status_new_id(void)
{
 uint64_t id=0;
 if(getrandom(&id,sizeof(id),0)!=(ssize_t)sizeof(id)) {
  struct timespec t; clock_gettime(CLOCK_REALTIME,&t);
  id=((uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec)^((uint64_t)getpid()<<40)^0x9e3779b97f4a7c15u;
 }
 return id ? id : 1u;
}
uint32_t host_status_query(uint8_t *out, uint32_t nonce)
{
 memset(out,0,B64_NET_STATUS_QUERY_BYTES);
 out[0]=B64_NET_VERSION; out[1]=B64_NET_UDP_STATUS; out[2]=0xff; out[3]=0xff;
 out[4]=(uint8_t)(nonce>>24); out[5]=(uint8_t)(nonce>>16); out[6]=(uint8_t)(nonce>>8); out[7]=(uint8_t)nonce;
 return B64_NET_STATUS_QUERY_BYTES;
}
/* A JSON string of printable ASCII (the Worker refuses anything else). */
static char *json_text(char *p, char *end, const char *s)
{
 if(p<end)*p++='"';
 for(;*s && p+2<end;++s) {
  if(*s<0x20 || *s>0x7e)continue;
  if(*s=='"' || *s=='\\')*p++='\\';
  *p++=*s;
 }
 if(p<end)*p++='"';
 return p;
}
/* p advanced past snprintf's n characters, at most to end. */
static char *past(char *p, char *end, int n) { return n<0 ? p : n<end-p ? p+n : end; }
uint32_t host_status_json(const host_status_t *s, char *out, uint32_t capacity)
{
 char *p=out,*end=out+capacity-1u;
 p=past(p,end,snprintf(p,(size_t)(end-p)+1u,"{\"port\":%u,\"name\":",(unsigned)s->port));
 p=json_text(p,end,s->name);
 p=past(p,end,snprintf(p,(size_t)(end-p)+1u,",\"map\":"));
 p=json_text(p,end,s->map);
 p=past(p,end,snprintf(p,(size_t)(end-p)+1u,
                       ",\"mode\":%u,\"players\":%u,\"bots\":%u,\"slots\":%u,\"custom_map\":%s,\"pc_only\":%s,\"protocol\":%u,"
                       "\"id\":\"%016llx\"}",
                       (unsigned)s->mode,(unsigned)s->players,(unsigned)s->bots,(unsigned)s->slots,
                       s->flags&B64_NET_STATUS_CUSTOM ? "true" : "false",s->flags&B64_NET_STATUS_PC_ONLY ? "true" : "false",
                       (unsigned)s->protocol,(unsigned long long)s->id));
 *p=0;
 return (uint32_t)(p-out);
}
