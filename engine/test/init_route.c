/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): b64_route_open's check of a
 * route's bytes (engine/test/route.c, b64/route.h), run once at boot. From
 * engine/test/route.c (ported from MIT tr64 fee7054, originally ac3n64
 * 04134cc; the wire format and the cart read check are build64's). */
#include <string.h>
#include "b64/route.h"
#include "b64/res.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/limits.h"
#include "engine/test/routeint.h"
#include "engine/code/boot.h"
#include "build_id.h"   /* B64_TEST: the test-only probes */
/* Stream k covers route bytes [base, end); nothing held. */
static void stream_set(unsigned k,uint32_t base,uint32_t end)
{
 route_stream_t *s=&route_rom.s[k];
 b64_io_drain();
 s->base=base; s->end=end; s->blk[0]=s->blk[1]=-1;
 s->req[0].state=s->req[1].state=B64_IO_IDLE;
}
/* Route bytes at offset `at` of stream k (in memory: the route itself). */
static const uint8_t *route_at(const b64_route_t *r,unsigned k,uint32_t at)
{ return route_rom.on ? route_piece(&route_rom.s[k],at) : r->data+at; }
/* Version 3's game block: a valid name, a run count, the flags, the session
 * word, the state hash interval. */
static int game_block(const uint8_t *g,uint32_t *runs,uint32_t *flags,uint32_t *session,uint32_t *hash)
{
 uint32_t length=0,i,base;
 while(length<16 && g[length]) {
  uint8_t c=g[length];
  if(!((c>='a' && c<='z') || (length && ((c>='0' && c<='9') || c=='_' || c=='-'))))return -1;
  ++length;
 }
 if(!length || length==16)return -1;
 for(i=length;i<16;++i)if(g[i])return -1;
 *runs=b64_be32(g+16); *flags=b64_be32(g+20); *session=b64_be32(g+24); *hash=b64_be32(g+28);
 base=*flags&~(B64_ROUTE_GAME_HASH|B64_ROUTE_GAME_EVERY|B64_ROUTE_GAME_PAD|B64_ROUTE_GAME_MATCH|B64_ROUTE_GAME_PACKETS);
 if(base!=0 && base!=B64_ROUTE_GAME_PLAY && base!=(B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT) &&
    base!=(B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_START))return -1;
 /* The hash interval: flag 8, a play or front-end scene; 0 without it. */
 if((*flags&B64_ROUTE_GAME_HASH) ? (!base || *hash>B64_ROUTE_PLAY_TICKS) : *hash!=0)return -1;
 /* One frame per tick: play scenes only. */
 if((*flags&B64_ROUTE_GAME_EVERY) && !base)return -1;
 /* Scripted pad input: play scenes without input runs only. */
 if((*flags&B64_ROUTE_GAME_PAD) && (!base || *runs))return -1;
 /* Packet runs: a trace or play scene on runs, not a front-end scene. */
 if((*flags&B64_ROUTE_GAME_PACKETS) && (!*runs || (*flags&B64_ROUTE_GAME_FRONT)))return -1;
 if(*session && ((*session&~(B64_ROUTE_SESSION|0xff00u|GAME_SESSION_GOD|GAME_SESSION_GIVE1800|GAME_SESSION_NOEXIT)) ||
                 !(*session&B64_ROUTE_SESSION) || ((*session>>8)&0xffu)>4u || (*flags&B64_ROUTE_GAME_FRONT)))return -1;
 /* A match replaces the session. */
 if(*session && (*flags&B64_ROUTE_GAME_MATCH))return -1;
 /* A trace runs on its input runs; a play scene on its runs, its events or
  * the pad; a front-end scene on its events or the pad. */
 if(*flags&B64_ROUTE_GAME_FRONT)return *runs ? -1 : 0;
 if(base)return *runs<=B64_ROUTE_PLAY_RUNS ? 0 : -1;
 if(*flags&B64_ROUTE_GAME_MATCH)return *runs && *runs<=B64_ROUTE_PLAY_RUNS ? 0 : -1;
 return *runs && *runs<=B64_ROUTE_GAME_RUNS ? 0 : -1;
}
/* The match block (route.h): its layout, its runs per player against the
 * run count, its connected pads; its values are checked with the match
 * (code unit split, engine/test/split.c split_route). */
static int match_block(b64_route_t *r,const uint8_t *m,uint32_t runs)
{
 uint32_t k,sum=0,players=b64_be32(m+4),mask=b64_be32(m+52);
 if(players>B64_ROUTE_PORTS || !mask || mask>15u)return -1;
 for(k=0;k<B64_ROUTE_PORTS;++k) {
  uint32_t c=b64_be32(m+56u+4u*k);
  if(k>=players && c)return -1;
  r->run_first[k]=sum; r->run_count[k]=c; sum+=c;
 }
 if(sum!=runs)return -1;
 r->match=m; r->players=players; r->pad_mask=mask;
 return 0;
}
int init_route_open(void)
{
 b64_route_t *r=init_route_call.out; const uint8_t *p=init_route_call.data; uint32_t have=init_route_call.have;
 uint32_t count,ticks,i,last=0,length=0,version,poses,probe,game=0,runs=0,flags=0,session=0,hash=0,events,mb=0,play,n,head,crc,k;
 memset(r,0,sizeof(*r));
 route_rom.on=route_rom.counting=0;
 /* `have` bytes in memory: the whole route, or the head of a longer one */
 if(!p || have<B64_ROUTE_HEADER || memcmp(p,"B64R",4) || (n=b64_be32(p+8))<have || n>B64_ROUTE_MAX)return -1;
 version=b64_be32(p+4); poses=b64_be32(p+28)>>16; probe=b64_be32(p+28)&0xffffu;
 /* LEVEL_END, the last probe, is a test build's only */
 if(probe>=(B64_TEST ? B64_PROBE_COUNT : B64_PROBE_LEVEL_END) || poses>B64_ROUTE_POSES ||
    !((version==B64_ROUTE_VERSION && !poses) || (version==B64_ROUTE_VERSION_POSES && poses) ||
      (version==B64_ROUTE_VERSION_GAME && !poses)))return -1;
 ticks=b64_be32(p+12); count=b64_be32(p+20);
 if(version==B64_ROUTE_VERSION_GAME) {
  game=B64_ROUTE_GAME_BLOCK;
  if(have<B64_ROUTE_HEADER+game || game_block(p+B64_ROUTE_HEADER,&runs,&flags,&session,&hash) || (count && !flags) ||
     ((flags&B64_ROUTE_GAME_PAD) && !count))return -1;
  if(flags&B64_ROUTE_GAME_MATCH) {
   mb=B64_ROUTE_MATCH_BYTES;
   if(have<B64_ROUTE_HEADER+game+mb || match_block(r,p+B64_ROUTE_HEADER+game,runs))return -1;
  }
 }
 head=B64_ROUTE_HEADER+game+mb;
 if(have<n && (!game || have!=head))return -1;
 /* A trace with a match block is still a trace. */
 play=flags&~(B64_ROUTE_GAME_MATCH|B64_ROUTE_GAME_PACKETS);
 if(count && game && !play)return -1;
 events=head+B64_ROUTE_RUN_BYTES*runs;
 if(!ticks || ticks>(play ? B64_ROUTE_PLAY_TICKS : B64_SCENE_TICKS_MAX) ||
    count>(play ? B64_ROUTE_PLAY_EVENTS : B64_ROUTE_OPS) ||
    n!=events+12*count+B64_ROUTE_POSE_BYTES*poses)return -1;
 r->data=p;
 if(have<n) {
  /* the rest from the ROM: the CRC's bytes through stream 0 */
  if(!route_rom.s[0].buf) {
   uint8_t *buf=b64_mem_alloc(B64_MEM_io,(1u+B64_ROUTE_PORTS)*2u*B64_ROUTE_PIECE);
   for(k=0;k<=B64_ROUTE_PORTS;++k)route_rom.s[k].buf=buf+k*2u*B64_ROUTE_PIECE;
  }
  route_rom.on=1;
  crc=b64_crc32(0,p+32,have-32);
  stream_set(0,have,n);
  for(i=have;i<n;i+=B64_ROUTE_PIECE)
   crc=b64_crc32(crc,route_piece(&route_rom.s[0],i),n-i<B64_ROUTE_PIECE ? n-i : B64_ROUTE_PIECE);
  stream_set(0,head,n);
 } else crc=b64_crc32(0,p+32,n-32);
 if(crc!=b64_be32(p+24))return -1;
 /* the map's name: [a-z][a-z0-9_-]*, or with a leading `$` (Shadow
  * Warrior's map files, tools/routec/routec.py) */
 if(p[32]=='$')++length;
 while(length<32 && p[32+length]) {
  uint8_t c=p[32+length];
  if(!((c>='a' && c<='z') || (length>(p[32]=='$') && ((c>='0' && c<='9') || c=='_' || c=='-'))))return -1;
  ++length;
 }
 if(length==32 || (p[32]=='$' && length==1))return -1;
 for(i=length;i<32;++i)if(p[32+i])return -1;
 if(game && !length)return -1;
 for(i=0;i<runs;++i) {
  const uint8_t *e=route_at(r,0,head+B64_ROUTE_RUN_BYTES*i);
  if(!b64_be32(e) || b64_be32(e)>(play || mb ? B64_ROUTE_PLAY_TICKS : B64_SCENE_TICKS_MAX))return -1;
  /* A packet run: its byte count, then zero after the packet; otherwise 3 zero bytes after the weapon. */
  if(flags&B64_ROUTE_GAME_PACKETS) {
   if(e[4]!=B64_ROUTE_PACKET_BYTES)return -1;
   for(k=5u+B64_ROUTE_PACKET_BYTES;k<B64_ROUTE_RUN_BYTES;++k)if(e[k])return -1;
  } else if(e[21] || e[22] || e[23])return -1;
 }
 for(i=0;i<count;++i) {
  const uint8_t *e=route_at(r,0,events+12*i);
  uint32_t t=b64_be32(e),word=b64_be32(e+8),port=(word&B64_ROUTE_EVENT_PORT)>>8,key;
  int x=e[6]<128 ? e[6] : (int)e[6]-256;
  int y=e[7]<128 ? e[7] : (int)e[7]-256;
  /* Ordered by tick, then (a match's) port. */
  if(t>=ticks || t>=(1u<<30) || x < -80 || x>80 || y < -80 || y>80)return -1;
  if(mb ? (word&~(B64_ROUTE_EVENT_SHOT|B64_ROUTE_EVENT_PORT)) || !(r->pad_mask>>port&1u) : word>(play ? B64_ROUTE_EVENT_SHOT : 0u))
   return -1;
  key=t<<2|port;
  if(i && key<=last)return -1;
  /* A game scene's events without the pad flag are pictures only. */
  if(game && !(flags&B64_ROUTE_GAME_PAD) && (e[4] || e[5] || e[6] || e[7]))return -1;
  last=key;
 }
 last=0;
 for(i=0;i<poses;++i) {
  const uint8_t *e=p+B64_ROUTE_HEADER+12*count+B64_ROUTE_POSE_BYTES*i;
  uint32_t t=b64_be32(e);
  if(!length || t>=ticks || (i ? t<=last : t!=0) || b64_be32(e+16)>=(2048u<<16) || (e[24]&0xc0u) ||
     (b64_be32(e+24)&0xfffcu) || b64_be32(e+28))return -1;
  last=t;
 }
 if((probe==B64_PROBE_SAVE_CUT || probe==B64_PROBE_SAVE_CORRUPT) && !(flags&B64_ROUTE_GAME_FRONT))return -1;
 if(B64_TEST && probe==B64_PROBE_LEVEL_END && !(flags&B64_ROUTE_GAME_FRONT))return -1;
 if(probe==B64_PROBE_NET_RETIRED)return -1;
 r->map=length ? (const char *)p+32 : NULL;
 r->ticks=ticks; r->seed=b64_be32(p+16); r->count=count; r->probe=probe; r->poses=poses;
 r->pads=!game || (flags&B64_ROUTE_GAME_PAD) ? count : 0u;
 r->events=events;
 if(game) {
  r->game=(const char *)p+B64_ROUTE_HEADER; r->runs=runs; r->play=flags&B64_ROUTE_GAME_PLAY;
  if(!mb) { r->run_count[0]=runs; r->players=1; r->pad_mask=1; }
  r->front=(flags&B64_ROUTE_GAME_FRONT)!=0;
  r->start=(flags&B64_ROUTE_GAME_START)!=0; r->session=session;
  r->every=(flags&B64_ROUTE_GAME_EVERY)!=0;
  r->hash_every=(flags&B64_ROUTE_GAME_HASH) ? hash : 1u;
 }
 if(route_rom.on) {
  /* the scene's streams, their first pieces landed */
  stream_set(0,events,events+12u*count);
  for(k=0;k<B64_ROUTE_PORTS;++k) {
   uint32_t at=head+B64_ROUTE_RUN_BYTES*r->run_first[k];
   stream_set(1u+k,at,at+B64_ROUTE_RUN_BYTES*r->run_count[k]);
  }
  for(k=0;k<=B64_ROUTE_PORTS;++k)if(route_rom.s[k].base<route_rom.s[k].end)(void)route_piece(&route_rom.s[k],route_rom.s[k].base);
  b64_io_drain();
  route_rom.counting=1;
 }
 return 0;
}
