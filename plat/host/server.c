/* SPDX-License-Identifier: MIT */
/* The dedicated server (docs/design/net.md section 5, docs/design/net-qw.md,
 * architecture D26): the host build without a window, the only authority.
 * This file is the UDP link (net.md 4.2: sessions, tokens, resume); the
 * game and the QuakeWorld-model protocol above it are engine/net/qws_*.c
 * (engine/net/qws.h). Link client k plays slot k.
 *
 *   b64-server --cart ROM --route ROUTE [--port 27464] [--slots N] [--ticks N]
 *              [--tick-us 33333] [--frame-bytes 1200] [--wait-clients 1]
 *              [--cmdlog PATH] [--replay CMDLOG] [--exit-at T[:MAP]]
 *              [--selftest N [--selftest-loss PCT] [--selftest-delay STEPS]]
 *              [--bots N [--bot-skill S | --bot-skills S1,S2,...] [--bot-seed X]
 *               [--bot-cache DIR] [--bot-statue N]] [--bot-check 1]
 *              [--drop-packs]
 *              [--name NAME] [--public] [--master URL | --no-master]
 *              [--no-portmap] [--test-protocol N] [--test-flags N]
 *              [--map FILE.MAP [--art DIR] [--cook-host B64HOST]]
 *
 * ROUTE: a compiled `game NAME play` scene; its match block (or co-op
 * defaults) and map start the match, --slots overrides its players,
 * --drop-packs (no value) turns the match's drop packs on
 * (docs/specs/blood-droppack.md; clients do not choose it). The
 * service clock (30 Hz real time, or --tick-us) runs from the start: joins,
 * frames, timeouts. The game clock starts once --wait-clients clients are
 * PLAYING (0: at once) and runs --ticks game ticks (0: the route's); then
 * DROP shutdown x3 and exit 0. --replay runs the cmdlog's ticks offline
 * and exits 1 when a state hash differs. --exit-at: after game tick T the
 * map changes as if the game exited to MAP (default the current one).
 * --selftest N: N in-process clients (engine/net/qws_vclient.c) on slots
 * 0..N-1 with the route's input runs; exit 1 when one saw a world hash
 * differ, an update to an absent sprite, a reliable gap, no hash, a
 * record holding words of two ticks or a move record naming an absent
 * body (blood-net.md 8). --selftest-break MASK switches those two rules
 * off for negative controls (1: records, 2: the own body).
 * --map: a custom map (docs/specs/net-custommaps.md) in place of the
 * route's: the map and the ART files of DIR checked by the clients' own
 * readers (tools/cook/n64_custom.py check; the server does not start on
 * a refusal), cooked for the PC (the server plays the full map, from the
 * cache plat/host/custom.h names), announced in MAPINFO and served in
 * chunks to joining clients. --cook-host (default: b64-host beside this
 * program) runs the N64 fit proof against a cart of this ROM's size: the
 * status flag PC_ONLY when it fails.
 * --bots N (docs/specs/blood-bots.md 7): N computer players on free slots
 * (highest first), skill 1-5 each (--bot-skill for all, --bot-skills per
 * bot, default 3), their random numbers from --bot-seed (default the
 * route's seed). A human joining a full server takes the newest bot's
 * slot; a bot comes back when a slot has been free 5 s. Bots do not count
 * for --wait-clients. The walk graph is cached in --bot-cache (default
 * $B64_WORK/cache/bots; "-" none). --bot-statue N: the N-th bot plays no
 * input (the fairness test). --bot-check 1: build the graph of the
 * route's map, report reachability (spec 8.1) and exit. --tick-us 0: no
 * pacing (offline bot matches as fast as the host runs).
 * Datagrams: a 12-byte header, version u8, type u8, client id BE16, seq
 * BE32, ack BE32, then the payload. Types: HELLO (token BE32, 0 for a new
 * slot), WELCOME (token BE32, server tick BE32, tick rate BE16), DATA
 * (messages, each BE16 length and bytes; empty: keepalive), BYE. */
/* The server list (docs/specs/net-master.md 2): a STATUS datagram from any
 * address (also a LAN broadcast) gets a STATUS_REPLY (include/b64/net.h:
 * protocol, game port, players, bots, slots, flags, mode, --name, map);
 * no session is touched. --public: a heartbeat to the master (--master
 * URL, else plat/host/status.c host_master_url; --no-master: none) every
 * 60 s and when the map, the players or the bots change, at most every
 * 21 s (the master takes one per 20 s); and the UDP port mapped on the
 * gateway (plat/host/portmap.c; --no-portmap: not). --test-protocol N:
 * the status and heartbeats name protocol N (tests of the browsers'
 * greyed entries; the game still speaks B64_QW_PROTOCOL). --test-flags N:
 * the status and heartbeats carry the custom-map flags N (B64_NET_STATUS_
 * CUSTOM 1, PC_ONLY 2; tests of the N64 browser's PC ONLY rows; the map
 * is still the route's). */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "b64/engine.h"
#include "b64/limits.h"
#include "b64/mem.h"
#include "b64/code.h"
#include "b64/snd.h"
#include "b64/net.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/net/qws.h"
#include "engine/net/custom.h"
#include "engine/res/sha256.h"
#include "plat/host/host.h"
#include "plat/host/custom.h"
#define UDP_HEADER 12u
#define LINKS GAME_NET_PLAYERS_MAX
#define LINK_SILENCE_US 70000000u   /* the link's own backstop; the protocol's timeouts are 20 s / 60 s */
enum { T_HELLO = 1, T_WELCOME = 2, T_DATA = 3, T_BYE = 4 };
typedef struct {
 int used, virt; struct sockaddr_in addr; uint32_t token, seq_out, seq_in; uint64_t last_us;
 uint32_t dgrams, gaps;
} link_t;
static link_t links[LINKS];
static int sock=-1, slots;
static volatile sig_atomic_t stop;
static host_status_t me;   /* this server's status: the fixed fields; status_now() fills the rest */
static uint64_t now_us(void)
{ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }
static void wr32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }
static void wr16(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v>>8); p[1]=(uint8_t)v; }
static void on_signal(int s) { (void)s; stop=1; }
static void send_to(link_t *c, unsigned id, unsigned type, const uint8_t *payload, uint32_t bytes)
{
 uint8_t d[UDP_HEADER+2u+B64_NET_MSG_MAX];
 if(sock<0 || bytes>sizeof(d)-UDP_HEADER)return;
 d[0]=B64_NET_VERSION; d[1]=(uint8_t)type; wr16(d+2,id); wr32(d+4,++c->seq_out); wr32(d+8,c->seq_in);
 if(bytes)memcpy(d+UDP_HEADER,payload,bytes);
 (void)sendto(sock,d,UDP_HEADER+bytes,0,(const struct sockaddr *)&c->addr,sizeof(c->addr));
}
/* qws_link_send: one message in one DATA datagram. */
static void link_send(int32_t k, const void *msg, uint32_t bytes)
{
 uint8_t p[2u+B64_NET_MSG_MAX];
 if(k<0 || k>=LINKS || !links[k].used || links[k].virt || bytes>B64_NET_MSG_MAX)return;
 wr16(p,bytes); memcpy(p+2,msg,bytes);
 send_to(&links[k],(unsigned)k,T_DATA,p,2u+bytes);
}
static int same(const struct sockaddr_in *a, const struct sockaddr_in *b)
{ return a->sin_addr.s_addr==b->sin_addr.s_addr && a->sin_port==b->sin_port; }
/* The status now: players (clients past the link, the selftest's too),
 * bots, the custom-map flags, the mode and map. */
static const host_status_t *status_now(void)
{
 int k; uint8_t players=0;
 for(k=0;k<slots;++k)players+=(uint8_t)(links[k].used && qws.c[k] && qws.c[k]->state!=QWS_FREE);
 me.players=players; me.bots=(uint8_t)host_status_bots; me.flags=host_status_custom;
 me.mode=(uint8_t)qws.cfg.match.mode; me.slots=(uint8_t)slots;
 strncpy(me.map,qws.map,B64_NET_STATUS_MAP_MAX); me.map[B64_NET_STATUS_MAP_MAX]=0;
 return &me;
}
/* with_id: the query is B64_NET_STATUS_QUERY_BYTES long (an older
 * browser's shorter one gets no id: never a reply longer than the query). */
static void status_reply(const struct sockaddr_in *to, const uint8_t *query, int with_id)
{
 uint8_t d[UDP_HEADER+B64_NET_STATUS_FIXED+B64_NET_STATUS_NAME_MAX+B64_NET_STATUS_MAP_MAX+B64_NET_STATUS_ID_BYTES];
 memcpy(d,query,UDP_HEADER);   /* version, the nonce in seq */
 d[1]=B64_NET_UDP_STATUS_REPLY; d[2]=0xff; d[3]=0xff; wr32(d+8,0);
 (void)sendto(sock,d,UDP_HEADER+host_status_write(status_now(),d+UDP_HEADER,with_id),0,(const struct sockaddr *)to,sizeof(*to));
}
/* ---- heartbeats (--public) ---- */
#define HB_EVERY_US 60000000u
#define HB_GAP_US 21000000u
static struct {
 const char *url;            /* the master; NULL: no heartbeats */
 host_fetch_t f;
 int busy, last_http;
 uint64_t last_try;
 char sent[64];              /* what the last heartbeat said: map, players, bots, flags */
 char body[512], answer[512], target[600];
} hb;
static void heartbeat(uint64_t now)
{
 const host_status_t *s; char what[64]; int http;
 if(!hb.url)return;
 if(hb.busy) {
  if(host_fetch_step(&hb.f,&http))return;
  hb.busy=0;
  if(http!=hb.last_http || http!=200)
   log_printf("master: heartbeat %d%s%s\n",http,http==200 ? "" : " ",http==200 ? "" : hb.answer[0] ? hb.answer : "(no answer)");
  hb.last_http=http;
  return;
 }
 s=status_now();
 snprintf(what,sizeof(what),"%s/%u/%u/%u",s->map,s->players,s->bots,s->flags);
 if(hb.last_try && now-hb.last_try<HB_GAP_US)return;
 if(hb.last_try && now-hb.last_try<HB_EVERY_US && !strcmp(what,hb.sent))return;
 host_status_json(s,hb.body,sizeof(hb.body));
 hb.last_try=now; strcpy(hb.sent,what);
 if(host_fetch_start(&hb.f,hb.target,hb.body,10u,hb.answer,sizeof(hb.answer))) {
  log_printf("master: no curl: heartbeats off\n"); hb.url=NULL; return;
 }
 hb.busy=1;
}
static void receive(uint64_t now)
{
 uint8_t d[2048]; struct sockaddr_in from; socklen_t fl=sizeof(from); ssize_t n; int k;
 if(sock<0)return;
 while((n=recvfrom(sock,d,sizeof(d),0,(struct sockaddr *)&from,&fl))>=0) {
  link_t *c=NULL; uint32_t id,seq;
  fl=sizeof(from);
  if((uint32_t)n<UDP_HEADER || d[0]!=B64_NET_VERSION)continue;
  id=(uint32_t)(d[2]<<8 | d[3]); seq=rd32(d+4);
  if(d[1]==B64_NET_UDP_STATUS) {
   if(n>=(ssize_t)B64_NET_STATUS_QUERY_MIN)status_reply(&from,d,n>=(ssize_t)B64_NET_STATUS_QUERY_BYTES);
   continue;
  }
  if(d[1]==T_HELLO && n>=(ssize_t)UDP_HEADER+4) {
   uint32_t token=rd32(d+UDP_HEADER); uint8_t w[10];
   for(k=0;k<slots && !c;++k)if(links[k].used && !links[k].virt && token && links[k].token==token)c=&links[k];
   if(c)log_printf("server: client %d resumed from %s:%u\n",(int)(c-links),inet_ntoa(from.sin_addr),ntohs(from.sin_port));
   for(k=0;k<slots && !c;++k)if(links[k].used && !links[k].virt && same(&links[k].addr,&from))c=&links[k];
   /* a free slot without a bot, else the newest bot's */
   for(k=0;k<slots && !c;++k)if(!links[k].used && !qws_bot_is(k))c=&links[k];
   if(!c && (k=qws_bot_newest())>=0 && !links[k].used)c=&links[k];
   if(c && !c->used) {
    k=(int)(c-links);
    c=&links[k]; memset(c,0,sizeof(*c)); c->used=1;
    c->token=(uint32_t)now*2654435761u ^ (uint32_t)(k+1)*40503u ^ (uint32_t)(now>>32);
    if(!c->token)c->token=1;
    log_printf("server: client %d joined from %s:%u\n",k,inet_ntoa(from.sin_addr),ntohs(from.sin_port));
   }
   if(!c) { link_t tmp; memset(&tmp,0,sizeof(tmp)); tmp.addr=from; send_to(&tmp,0xffffu,T_BYE,NULL,0); continue; }
   c->addr=from; c->last_us=now; c->seq_in=seq;
   wr32(w,c->token); wr32(w+4,qws.tick); wr16(w+8,30);
   send_to(c,(unsigned)(c-links),T_WELCOME,w,sizeof(w));
   /* every HELLO is a client (re)starting its session: a new join (net-qw.md 8.3) */
   qws_link_join((int32_t)(c-links));
   log_flush();
   continue;
  }
  if(id>=(uint32_t)slots || !links[id].used || links[id].virt || !same(&links[id].addr,&from))continue;
  c=&links[id]; c->last_us=now; ++c->dgrams;
  if(seq>c->seq_in+1u && c->seq_in)c->gaps+=seq-c->seq_in-1u;
  if(seq>c->seq_in)c->seq_in=seq;
  if(d[1]==T_BYE) { log_printf("server: client %lu left\n",(unsigned long)id); qws_link_leave((int32_t)id); c->used=0; continue; }
  if(d[1]==T_DATA) {
   uint32_t at=UDP_HEADER;
   while(at+2u<=(uint32_t)n) {
    uint32_t m=(uint32_t)(d[at]<<8 | d[at+1]);
    if(!m || at+2u+m>(uint32_t)n)break;
    qws_link_message((int32_t)id,d+at+2,m);
    at+=2u+m;
   }
  }
 }
}
static uint8_t route_data[B64_ROUTE_MAX];
static uint8_t *custom_map_bytes, *custom_art_bytes;
static void sha_file(const uint8_t *p, uint32_t n, uint8_t out[32])
{ b64_sha256_t s; b64_sha256_init(&s); b64_sha256_update(&s,p,n); b64_sha256_final(&s,out); }
/* --map: checked, cooked, mounted, announced (see the head comment). */
static void custom_map(const char *map, const char *art, const char *host_bin, b64_qw_server_cfg_t *cfg)
{
 const char *dir=host_map_cache(),*cart=host_cart_path(),*base,*args[20];
 char blob[1100],out[1100],fit[1100],logp[1100],hm[65],ha[65],slot_s[16],why[48];
 b64_mapinfo_t mi; long n; uint32_t k=0,i,slot_at; int rc;
 if(!dir || !cart)sys_error("server: --map needs --cart and a cache directory");
 memset(&mi,0,sizeof(mi));
 base=strrchr(map,'/'); base=base ? base+1 : map;
 for(i=0;i<12u && base[i] && base[i]!='.';++i)mi.name[i]=(char)(base[i]>='A' && base[i]<='Z' ? base[i]+32 : base[i]);
 snprintf(logp,sizeof(logp),"%s/cook.log",dir);
 snprintf(blob,sizeof(blob),"%s/server-%ld.art",dir,(long)getpid());
 args[k++]="check"; args[k++]="--map"; args[k++]=map;
 if(art) { args[k++]="--art"; args[k++]=art; args[k++]="--blob"; args[k++]=blob; }
 args[k]=NULL;
 if((rc=host_cook_run(args,logp)))sys_error("server: --map %s%s%s refused by the readers (exit %d; %s)",map,art ? " --art " : "",art ? art : "",rc,logp);
 if((n=host_read_file(map,&custom_map_bytes,B64_MAP_MAX))<=0)sys_error("server: --map %s unreadable",map);
 mi.map_bytes=(uint32_t)n; sha_file(custom_map_bytes,mi.map_bytes,mi.map_sha);
 if(art) {
  if((n=host_read_file(blob,&custom_art_bytes,B64_ART_MAX))<=0)sys_error("server: art blob unreadable");
  mi.art_bytes=(uint32_t)n; sha_file(custom_art_bytes,mi.art_bytes,mi.art_sha); mi.flags|=B64_MAPINFO_ART;
 }
 host_hex(mi.map_sha,32,hm); host_hex(mi.art_sha,32,ha);
 if(art) { char cached[1100]; snprintf(cached,sizeof(cached),"%s/%s.art",dir,ha); (void)rename(blob,cached); snprintf(blob,sizeof(blob),"%s",cached); }
 snprintf(out,sizeof(out),"%s/%08lx-%.16s-%.16s-pc.b64c",dir,(unsigned long)host_content_id(),hm,ha);
 if(access(out,R_OK)) {
  k=0; args[k++]="cook"; args[k++]="--rom"; args[k++]=cart; args[k++]="--map"; args[k++]=map;
  if(art) { args[k++]="--art-blob"; args[k++]=blob; }
  args[k++]="--target"; args[k++]="pc"; args[k++]="--name"; args[k++]=mi.name; args[k++]="-o"; args[k++]=out; args[k]=NULL;
  if((rc=host_cook_run(args,logp)))sys_error("server: --map %s: the cook failed (exit %d; %s)",map,rc,logp);
 }
 if(host_overlay_mount_file(out,mi.map_sha,mi.art_sha,why))sys_error("server: --map %s: %s",map,why);
 /* the N64 fit proof against a cart of this ROM's size */
 slot_at=(sys_cart_size()+0xffffu)&~0xffffu;
 if(host_bin && !access(host_bin,X_OK) && slot_at<B64_SLOT_END) {
  snprintf(slot_s,sizeof(slot_s),"%lu",(unsigned long)(B64_SLOT_END-slot_at));
  snprintf(fit,sizeof(fit),"%s/%08lx-%.16s-%.16s-n64-%s.b64c",dir,(unsigned long)host_content_id(),hm,ha,slot_s);
  k=0; args[k++]="cook"; args[k++]="--rom"; args[k++]=cart; args[k++]="--map"; args[k++]=map;
  if(art) { args[k++]="--art-blob"; args[k++]=blob; }
  args[k++]="--target"; args[k++]="n64"; args[k++]="--slot"; args[k++]=slot_s; args[k++]="--host"; args[k++]=host_bin;
  args[k++]="--name"; args[k++]=mi.name; args[k++]="-o"; args[k++]=fit; args[k]=NULL;
  rc=access(fit,R_OK) ? host_cook_run(args,logp) : 0;
  if(rc==3)mi.flags|=B64_MAPINFO_PC_ONLY;
  else if(rc)log_printf("server: the N64 fit proof did not run (exit %d; %s)\n",rc,logp);
 } else log_printf("server: no N64 fit proof (no --cook-host)\n");
 log_printf("server: custom map %s map_bytes=%lu art_bytes=%lu map_sha=%s art_sha=%s pc_only=%d\n",mi.name,(unsigned long)mi.map_bytes,
            (unsigned long)mi.art_bytes,hm,ha,(mi.flags&B64_MAPINFO_PC_ONLY) ? 1 : 0);
 memset(cfg->map,0,sizeof(cfg->map)); memcpy(cfg->map,mi.name,sizeof(mi.name));
 qws_custom_set(&mi,custom_map_bytes,custom_art_bytes);
 /* the server browser's status flags (docs/specs/net-master.md) */
 server_status_set_custom((uint8_t)(B64_NET_STATUS_CUSTOM|((mi.flags&B64_MAPINFO_PC_ONLY) ? B64_NET_STATUS_PC_ONLY : 0u)));
}
static unsigned long num(const char *s, const char *opt)
{
 char *e; unsigned long v=strtoul(s,&e,10);
 if(e==s || *e)sys_error("server: %s takes a number, not \"%s\"",opt,s);
 return v;
}
int main(int argc,char **argv)
{
 const char *cart=NULL,*route_path=NULL,*cmdlog=NULL,*replay=NULL,*exit_at=NULL,*map=NULL,*art=NULL,*cook_host=NULL;
 const char *name="build64",*master=NULL; int public=0,no_master=0,portmap=1; long test_protocol=-1,test_flags=-1;
 char host_default[1024];
 unsigned port=27464; int k; uint32_t limit=0,tick_us=33333u,frame_bytes=B64_NET_MSG_MAX,wait_clients=1,selftest=0,loss=0,delay=0,brk=0;
 int32_t want_slots=0; int started=0,status=0,drop_packs=0;
 int32_t bots=0,bot_skills[GAME_NET_PLAYERS_MAX],nskills=0,statue=0; uint32_t bot_seed=0; int have_seed=0,bot_check=0;
 const char *bot_cache=NULL; char cache_dir[1024];
 b64_route_t route; b64_qw_server_cfg_t cfg; struct sockaddr_in a; uint64_t next=0,late=0;
 for(k=1;k<argc;++k) {
  const char *o=argv[k],*v;
  if(!strcmp(o,"--drop-packs")) { drop_packs=1; continue; }
  if(!strcmp(o,"--public")) { public=1; continue; }
  if(!strcmp(o,"--no-master")) { no_master=1; continue; }
  if(!strcmp(o,"--no-portmap")) { portmap=0; continue; }
  v=k+1<argc ? argv[k+1] : NULL;
  if(!v)sys_error("server: %s needs a value",o);
  ++k;
  if(!strcmp(o,"--cart"))cart=v;
  else if(!strcmp(o,"--route"))route_path=v;
  else if(!strcmp(o,"--port"))port=(unsigned)num(v,o);
  else if(!strcmp(o,"--slots"))want_slots=(int32_t)num(v,o);
  else if(!strcmp(o,"--ticks"))limit=(uint32_t)num(v,o);
  else if(!strcmp(o,"--tick-us"))tick_us=(uint32_t)num(v,o);
  else if(!strcmp(o,"--frame-bytes"))frame_bytes=(uint32_t)num(v,o);
  else if(!strcmp(o,"--wait-clients"))wait_clients=(uint32_t)num(v,o);
  else if(!strcmp(o,"--cmdlog"))cmdlog=v;
  else if(!strcmp(o,"--replay"))replay=v;
  else if(!strcmp(o,"--exit-at"))exit_at=v;
  else if(!strcmp(o,"--selftest"))selftest=(uint32_t)num(v,o);
  else if(!strcmp(o,"--selftest-loss"))loss=(uint32_t)num(v,o);
  else if(!strcmp(o,"--selftest-delay"))delay=(uint32_t)num(v,o);
  else if(!strcmp(o,"--selftest-break"))brk=(uint32_t)num(v,o);
  else if(!strcmp(o,"--name"))name=v;
  else if(!strcmp(o,"--master"))master=v;
  else if(!strcmp(o,"--test-protocol"))test_protocol=(long)num(v,o);
  else if(!strcmp(o,"--test-flags"))test_flags=(long)num(v,o);
  else if(!strcmp(o,"--map"))map=v;
  else if(!strcmp(o,"--art"))art=v;
  else if(!strcmp(o,"--cook-host"))cook_host=v;
  else if(!strcmp(o,"--bots"))bots=(int32_t)num(v,o);
  else if(!strcmp(o,"--bot-skill")) { bot_skills[0]=(int32_t)num(v,o); nskills=1; }
  else if(!strcmp(o,"--bot-skills")) {
   const char *p=v; nskills=0;
   while(*p && nskills<GAME_NET_PLAYERS_MAX) {
    char *e; bot_skills[nskills++]=(int32_t)strtol(p,&e,10);
    if(e==p || (*e && *e!=','))sys_error("server: --bot-skills takes S1,S2,..., not \"%s\"",v);
    p=*e ? e+1 : e;
   }
  }
  else if(!strcmp(o,"--bot-seed")) { bot_seed=(uint32_t)num(v,o); have_seed=1; }
  else if(!strcmp(o,"--bot-cache"))bot_cache=v;
  else if(!strcmp(o,"--bot-statue"))statue=(int32_t)num(v,o);
  else if(!strcmp(o,"--bot-check"))bot_check=(int)num(v,o);
  else sys_error("usage: b64-server --cart ROM --route ROUTE [--port N] [--slots N] [--ticks N] [--tick-us N] [--frame-bytes N] "
                 "[--wait-clients N] [--cmdlog PATH] [--replay CMDLOG] [--exit-at T[:MAP]] [--selftest N] [--selftest-loss PCT] "
                 "[--selftest-delay STEPS] [--bots N] [--bot-skill S] [--bot-skills S1,S2,...] [--bot-seed X] [--bot-cache DIR] "
                 "[--bot-statue N] [--bot-check 1] [--drop-packs] [--name NAME] [--public] [--master URL | --no-master] "
                 "[--no-portmap] [--test-protocol N] [--test-flags N] [--map FILE.MAP [--art DIR] [--cook-host B64HOST]]");
 }
 if(art && !map)sys_error("server: --art needs --map");
 if(tick_us && (tick_us<1000u || tick_us>1000000u))sys_error("--tick-us takes 0 or 1000..1000000");
 for(k=0;k<nskills;++k)if(bot_skills[k]<1 || bot_skills[k]>5)sys_error("server: bot skills are 1..5");
 {
  const char *c;
  if(!*name || strlen(name)>B64_NET_STATUS_NAME_MAX)sys_error("server: --name takes 1..%u characters",(unsigned)B64_NET_STATUS_NAME_MAX);
  for(c=name;*c;++c)if(*c<0x20 || *c>0x7e)sys_error("server: --name takes printable ASCII");
  if(master && no_master)sys_error("server: --master and --no-master");
  if(test_protocol>65535)sys_error("server: --test-protocol takes 0..65535");
  if(test_flags>3)sys_error("server: --test-flags takes 0..3");
 }
 if(!route_path)sys_error("server: --route is required (a `game NAME play` scene)");
 if(cart && sys_cart_open(cart)<0)sys_error("cart: cannot open %s",cart);
 /* A PC program, never a cart: no map's closure meets the cart's frame
  * limits here (an N64 client of a map too large for it gets PC ONLY from
  * the fit proof below and plays every map thin, without the closure). */
 b64_eng_boot(); code_unbounded(); code_boot(); b64_snd_boot();
 memset(&route,0,sizeof(route));
 {
  FILE *f=fopen(route_path,"rb"); size_t n;
  if(!f)sys_error("route: cannot open %s",route_path);
  n=fread(route_data,1,sizeof(route_data),f); fclose(f);
  if(b64_route_open(&route,route_data,(uint32_t)n))sys_error("route: invalid bytecode");
  if(!route.game || !route.play || !route.map)sys_error("route: the server runs a `game NAME play` scene with a map");
 }
 b64_eng_start(route.seed);
 if(replay) { status=qws_replay(replay,route.seed); sys_quit(status); }
 qws_match_of_route(&route,want_slots,&cfg);
 if(drop_packs)cfg.match.drop_packs=1;
 log_printf("server: drop packs %s\n",cfg.match.drop_packs ? "on" : "off");
 if(map) {
  const char *slash=strrchr(argv[0],'/');
  if(!cook_host && slash && (size_t)(slash-argv[0])+10u<sizeof(host_default)) {
   snprintf(host_default,sizeof(host_default),"%.*s/b64-host",(int)(slash-argv[0]),argv[0]); cook_host=host_default;
  }
  custom_map(map,art,cook_host,&cfg);
 }
 cfg.frame_bytes=frame_bytes;
 slots=cfg.slots;
 if(selftest>(uint32_t)slots)sys_error("server: --selftest %lu above %ld slots",(unsigned long)selftest,(long)slots);
 b64_qw_server_start(&cfg);
 qws.seed=route.seed;
 qws.test_break=brk;
 if(bots<0 || bots+(int32_t)selftest>slots)sys_error("server: --bots %ld with %ld slots",(long)bots,(long)slots);
 if(bots || bot_check) {
  if(!bot_cache) {
   const char *w=getenv("B64_WORK"),*h=getenv("HOME");
   if(w)snprintf(cache_dir,sizeof(cache_dir),"%s/cache",w);
   else snprintf(cache_dir,sizeof(cache_dir),"%s/work/build64/cache",h ? h : ".");
   (void)mkdir(cache_dir,0777);
   strncat(cache_dir,"/bots",sizeof(cache_dir)-strlen(cache_dir)-1);
   bot_cache=cache_dir;
  } else if(!strcmp(bot_cache,"-"))bot_cache=NULL;
  qws_bot_options(bots ? bots : 1,bot_skills,nskills,have_seed ? bot_seed : route.seed,bot_cache,statue);
  if(bot_check)sys_quit(qws_bot_check() ? 3 : 0);
  qws_bot_start();
 }
 if(exit_at) {
  const char *c=strchr(exit_at,':');
  qws.exit_at=(uint32_t)strtoul(exit_at,NULL,10);
  if(c)strncpy(qws.exit_map,c+1,sizeof(qws.exit_map)-1u);
 }
 if(cmdlog)b64_qw_server_cmdlog(cmdlog);
 if(port) {
  sock=socket(AF_INET,SOCK_DGRAM,0);
  memset(&a,0,sizeof(a)); a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_ANY); a.sin_port=htons((uint16_t)port);
  if(sock<0 || bind(sock,(const struct sockaddr *)&a,sizeof(a)))sys_error("server: udp port %u: %s",port,strerror(errno));
  fcntl(sock,F_SETFL,O_NONBLOCK);
 }
 qws_link_send=link_send;
 /* the status's fixed fields; heartbeats and the port mapping (--public) */
 me.protocol=(uint16_t)(test_protocol>=0 ? test_protocol : B64_QW_PROTOCOL); me.port=(uint16_t)port;
 me.id=host_status_new_id();   /* this run's: replies and heartbeats (a browser's rows merge on it) */
 if(test_flags>=0)server_status_set_custom((uint8_t)test_flags);
 strcpy(me.name,name);
 log_printf("server: id=%016llx\n",(unsigned long long)me.id);
 if(public) {
  const char *url=no_master ? "" : master ? master : host_master_url();
  if(!port)sys_error("server: --public needs a UDP port");
  if(*url) {
   size_t n=strlen(url);
   if(n+16u>sizeof(hb.target))sys_error("server: --master URL too long");
   snprintf(hb.target,sizeof(hb.target),"%.*s/heartbeat",(int)(n && url[n-1u]=='/' ? n-1u : n),url);
   hb.url=url;
  }
  log_printf("server: public name=\"%s\" master=%s portmap=%s\n",name,*url ? url : "none (not listed; LAN only)",
             portmap ? "on" : "off");
  log_flush();
  if(portmap)host_portmap_start(port);
 }
 signal(SIGINT,on_signal); signal(SIGTERM,on_signal);
 for(k=0;k<(int)selftest;++k) { links[k].used=1; links[k].virt=1; }
 if(selftest)qws_vclient_start((int32_t)selftest,loss,delay,&route);
 if(!limit)limit=route.ticks;
 log_printf("qw-server: start map=%s slots=%ld port=%u frame_bytes=%lu\n",qws.map,(long)slots,port,(unsigned long)qws.cfg.frame_bytes);
 log_flush();
 next=now_us();
 while(!stop) {
  uint64_t now=now_us();
  receive(now);
  heartbeat(now);
  for(k=0;k<slots;++k) {
   link_t *c=&links[k];
   if(!c->used || c->virt)continue;
   if(now-c->last_us>LINK_SILENCE_US) { log_printf("server: client %d link silent\n",k); qws_link_leave(k); c->used=0; }
   else if(qws.c[k]->state==QWS_FREE && now-c->last_us>5000000u)c->used=0;   /* dropped or gone: the slot is free */
  }
  if(tick_us && now<next) {
   struct pollfd p; int wait=(int)((next-now)/1000u);
   p.fd=sock; p.events=POLLIN; p.revents=0;
   (void)poll(&p,sock>=0 ? 1u : 0u,wait>0 ? wait : 0);
   if(now_us()<next)continue;
   now=now_us();
  }
  if(tick_us && now-next>4u*tick_us) { late+=(now-next)/tick_us; next=now; }
  next+=tick_us;
  if(!started && (uint32_t)qws_playing()>=wait_clients) {
   started=1;
   log_printf("qw-server: clock starts tick=%lu playing=%ld\n",(unsigned long)qws.tick,(long)qws_playing());
   log_flush();
  }
  qws_step(started);
  if(started && qws.gtick>=limit)break;
 }
 qws_end();
 if(hb.busy)host_fetch_stop(&hb.f);
 host_portmap_stop();
 log_printf("server: late_steps=%lu\n",(unsigned long)late);
 for(k=0;k<slots;++k)if(links[k].dgrams)
  log_printf("server: client %d dgrams=%lu seq_gaps=%lu\n",k,(unsigned long)links[k].dgrams,(unsigned long)links[k].gaps);
 log_flush();
 if(selftest && qws_vclient_failed())status=1;
 sys_quit(status);
}
