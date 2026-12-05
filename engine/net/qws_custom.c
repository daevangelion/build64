/* SPDX-License-Identifier: MIT */
/* The server's custom map (docs/specs/net-custommaps.md 1, 2; host only):
 * MAPINFO beside every SERVERINFO, and the map and art served in numbered
 * chunks of B64_MAP_CHUNK to a client that asks (MAPREQ) while it joins,
 * never in play: a window of WINDOW chunks, each resent when no MAPACK has
 * covered it RESEND_STEPS after it went, at most PER_STEP a service step. */
#include <stdlib.h>
#include <string.h>
#include "b64/net.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/net/custom.h"
#include "engine/net/qws.h"
#define WINDOW 64u
#define PER_STEP 32u
#define RESEND_STEPS 9u    /* 300 ms at 30 steps a second */
typedef struct {
 int on, file;
 uint32_t chunks, base, sent_hi;          /* every chunk below base acknowledged; sent_hi: one past the highest sent */
 uint32_t sent[WINDOW]; uint8_t acked[WINDOW];   /* by chunk % WINDOW */
 uint32_t chunks_sent, resent;
} dl_t;
static struct {
 int on;
 b64_mapinfo_t mi;
 const uint8_t *file[2]; uint32_t bytes[2];
 dl_t dl[GAME_NET_PLAYERS_MAX];
} cm;
void qws_custom_set(const b64_mapinfo_t *mi, const uint8_t *map, const uint8_t *art)
{
 memset(&cm,0,sizeof(cm));
 cm.on=1; cm.mi=*mi;
 cm.file[0]=map; cm.bytes[0]=mi->map_bytes;
 cm.file[1]=art; cm.bytes[1]=mi->art_bytes;
}
void qws_custom_info(qws_client_t *c)
{
 uint8_t m[B64_MAPINFO_BYTES];
 if(cm.on)qws_send(c,m,b64_mapinfo_write(m,&cm.mi));
}
void qws_custom_reset(int32_t k)
{ if(k>=0 && k<GAME_NET_PLAYERS_MAX)memset(&cm.dl[k],0,sizeof(cm.dl[k])); }
void qws_custom_message(qws_client_t *c, int32_t k, const uint8_t *msg, uint32_t bytes)
{
 dl_t *d=&cm.dl[k]; uint32_t i;
 (void)c;
 if(!cm.on || k<0 || k>=GAME_NET_PLAYERS_MAX || bytes<6u || msg[1]>1u || !cm.bytes[msg[1]])return;
 if(msg[0]==B64_QW_MAPREQ && bytes==6u) {
  uint32_t from=b64_le32(msg+2),chunks=(cm.bytes[msg[1]]+B64_MAP_CHUNK-1u)/B64_MAP_CHUNK;
  if(from>chunks)return;
  if(!d->on || d->file!=msg[1] || from!=d->base)
   log_printf("qw-server: custom client=%ld file=%u from=%lu chunks=%lu\n",(long)k,(unsigned)msg[1],(unsigned long)from,(unsigned long)chunks);
  memset(d,0,sizeof(*d));
  d->on=1; d->file=msg[1]; d->chunks=chunks; d->base=d->sent_hi=from;
  return;
 }
 if(msg[0]==B64_QW_MAPACK && bytes==10u && d->on && d->file==msg[1]) {
  uint32_t next=b64_le32(msg+2),bits=b64_le32(msg+6);
  if(next>d->chunks || next>d->sent_hi)return;
  while(d->base<next) { d->acked[d->base%WINDOW]=0; d->sent[d->base%WINDOW]=0; ++d->base; }
  for(i=0;i<32u;++i) {
   uint32_t ch=next+1u+i;
   if(bits>>i&1u && ch<d->sent_hi && ch<d->base+WINDOW)d->acked[ch%WINDOW]=1;
  }
  if(d->base==d->chunks) {
   log_printf("qw-server: custom client=%ld file=%d sent chunks=%lu resent=%lu\n",(long)k,d->file,(unsigned long)d->chunks_sent,
              (unsigned long)d->resent);
   d->on=0;
  }
 }
}
static void chunk(qws_client_t *c, dl_t *d, uint32_t ch)
{
 uint8_t m[8u+B64_MAP_CHUNK]; uint32_t at=ch*B64_MAP_CHUNK,n=cm.bytes[d->file]-at;
 if(n>B64_MAP_CHUNK)n=B64_MAP_CHUNK;
 m[0]=B64_QW_MAPCHUNK; m[1]=(uint8_t)d->file; b64_put_le32(m+2,ch); m[6]=(uint8_t)n; m[7]=(uint8_t)(n>>8);
 memcpy(m+8,cm.file[d->file]+at,n);
 qws_send(c,m,8u+n);
 d->sent[ch%WINDOW]=qws.step|1u; ++d->chunks_sent;
}
/* Once per service step, for a client still joining (QWS_INFO). */
void qws_custom_send(qws_client_t *c, int32_t k)
{
 dl_t *d; uint32_t ch,budget=PER_STEP;
 if(!cm.on || k<0 || k>=GAME_NET_PLAYERS_MAX || !(d=&cm.dl[k])->on)return;
 for(ch=d->base;ch<d->sent_hi && budget;++ch) {
  uint32_t s=d->sent[ch%WINDOW];
  if(!d->acked[ch%WINDOW] && (!s || qws.step-s>=RESEND_STEPS)) { chunk(c,d,ch); ++d->resent; --budget; }
 }
 while(budget && d->sent_hi<d->chunks && d->sent_hi<d->base+WINDOW) { chunk(c,d,d->sent_hi++); --budget; }
}
