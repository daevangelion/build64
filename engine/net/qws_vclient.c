/* SPDX-License-Identifier: MIT */
/* In-process test clients of the QW server (host only; b64-server
 * --selftest N): each plays slot k on the route's input runs and is a
 * client as far as the wire goes: SERVERINFO -> JOIN -> JOIN_DATA (save
 * codec decode, XOR B0, qw_image_load) -> READY -> FRAMEs applied with the
 * shared reader (engine/net/qw.h) into its own copy of the tables, acks
 * and CMDs back, with optional loss and delay. On every frame with a hash
 * it computes qw_world_hash over its copy and logs a difference with the
 * first fields that differ. It never predicts: its own body is written
 * by frames like any sprite. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/net/qws.h"
#include "b64/save.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"

enum { VC_INFO, VC_JOINING, VC_READY, VC_PLAYING, VC_DROPPED };
#define VC_QUEUE 128
typedef struct { uint32_t due, bytes; uint8_t b[B64_NET_MSG_MAX]; } vc_msg_t;
typedef struct {
 int on, state; int32_t k;
 uint32_t join_id, total, got, frags; uint8_t *payload, *have;
 sectortype *sec; walltype *wl; spritetype *spr; uint8_t *present, *sx, *px, *wx; uint32_t *keys;
 uint8_t rec[QWS_RECS][512];
 uint16_t newest; int any; uint32_t bits;
 uint32_t rel_next, ev_next;
 vc_msg_t q[VC_QUEUE]; uint32_t qhead, qcount;
 /* statistics */
 uint32_t frames, late, lost_down, lost_up, bytes, hashes, hash_bad, update_absent, remove_absent, rel, rel_gap, events, join_bytes;
 uint32_t diffs_logged;
 /* blood-net.md 8: records applied whole from one tick; the body the move record names present */
 int32_t body; uint32_t rec_checks, rec_mixed, body_checks, body_absent, body_changes, mixed_logged;
} vc_t;
static vc_t vc[GAME_NET_PLAYERS_MAX];
static int32_t vcount; static uint32_t vloss, vdelay, rng=12345u;
static const b64_route_t *vroute;
static uint8_t *decoded;

static void *zalloc(size_t n)
{
 void *p=calloc(1,n);
 if(!p)sys_error("qw-vclient: out of memory");
 return p;
}
static int lost(void)
{
 if(!vloss)return 0;
 rng=rng*1103515245u+12345u;
 return (rng>>16)%100u<vloss;
}
int qws_vclient_owns(int32_t k) { return k>=0 && k<vcount && vc[k].on; }
void qws_vclient_deliver(int32_t k, const void *msg, uint32_t bytes)
{
 vc_t *v=&vc[k]; vc_msg_t *m;
 if(lost()) { ++v->lost_down; return; }
 if(v->qcount>=VC_QUEUE || bytes>B64_NET_MSG_MAX) { ++v->lost_down; return; }
 m=&v->q[(v->qhead+v->qcount)%VC_QUEUE];
 m->due=qws.step+vdelay; m->bytes=bytes; memcpy(m->b,msg,bytes);
 ++v->qcount;
}
static void up(vc_t *v, const uint8_t *msg, uint32_t n)
{
 if(lost()) { ++v->lost_up; return; }
 qws_link_message(v->k,msg,n);
}
void qws_vclient_start(int32_t count, uint32_t loss_pct, uint32_t delay, const b64_route_t *route)
{
 int32_t k;
 vcount=count; vloss=loss_pct; vdelay=delay; vroute=route;
 qws.vcount=count;
 decoded=zalloc(4u*1024u*1024u);
 for(k=0;k<count;++k) {
  vc_t *v=&vc[k];
  memset(v,0,sizeof(*v));
  v->on=1; v->k=k; v->state=VC_INFO;
  v->payload=zalloc(4u*1024u*1024u); v->have=zalloc(4096u);
  v->sec=zalloc(QWS_SECT_MAX*sizeof(sectortype)); v->wl=zalloc((QWS_WALL_MAX+1)*sizeof(walltype));
  v->spr=zalloc(QWS_SPR_MAX*sizeof(spritetype));
  v->present=zalloc(bitmap_size(QWS_SPR_MAX)); v->keys=zalloc(QWS_SPR_MAX*4u);
  v->sx=zalloc(QWS_SECT_MAX*QWS_SX); v->px=zalloc(QWS_SPR_MAX*QWS_PX); v->wx=zalloc(QWS_WALL_MAX*QWS_WX);
  qws_link_join(k);
 }
}
static void image_into(vc_t *v, qw_image_t *im, qw_engine_t *e)
{
 memset(im,0,sizeof(*im));
 im->sectors=v->sec; im->walls=v->wl; im->sprites=v->spr; im->numsectors=numsectors; im->numwalls=numwalls;
 im->spritepool=build_spritepool; im->present=v->present; im->keys=v->keys;
 im->sector_extra=v->sx; im->sprite_extra=v->px; im->wall_extra=v->wx;
 im->e_sec=qws.layout.sector_extra; im->e_spr=qws.layout.sprite_extra; im->e_wall=qws.layout.wall_extra; im->engine=e;
}
static void join_done(vc_t *v)
{
 qw_image_t im; qw_engine_t e; int32_t n; uint32_t k; uint8_t b[8];
 code_loading_begin(); if(!code_is_loaded("save"))code_load("save"); code_loading_end();
 n=b64_save_decode(v->payload,v->total,decoded,4u*1024u*1024u);
 code_loading_begin(); code_unload("save"); code_loading_end();
 if(n!=(int32_t)qws.image_bytes)sys_error("qw-vclient: join image decoded %ld bytes, want %lu",(long)n,(unsigned long)qws.image_bytes);
 for(k=0;k<qws.image_bytes;++k)decoded[k]^=qws.b0[k];
 image_into(v,&im,&e);
 qw_image_load(decoded,&im);
 v->join_bytes=v->total; v->state=VC_READY; v->any=0; v->rel_next=1; v->ev_next=1; v->body=-1;
 up(v,b,qw_ready_write(b,v->join_id));
}
static int32_t sect_of(int32_t i, void *arg) { const vc_t *v=arg; return v->spr[i].sectnum; }
static void diff_report(vc_t *v, uint32_t want, uint32_t got)
{
 int32_t i; unsigned f; uint32_t n=0;
 log_printf("qw-vclient: client=%ld hash mismatch frame=%lu server=%08lx client=%08lx\n",(long)v->k,(unsigned long)v->newest,
            (unsigned long)want,(unsigned long)got);
 if(v->diffs_logged>=3u)return;
 ++v->diffs_logged;
 for(i=0;i<numsectors && n<8u;++i)for(f=0;f<QW_S_COUNT;++f)if(QW_S_GEOM_MASK>>f&1u && qw_sector_field(&v->sec[i],f)!=qw_sector_field(&sector[i],f)) {
  log_printf("qw-vclient:  sector %ld field %u client %ld server %ld\n",(long)i,f,(long)qw_sector_field(&v->sec[i],f),(long)qw_sector_field(&sector[i],f)); ++n;
 }
 for(i=0;i<numwalls && n<8u;++i)for(f=0;f<QW_W_COUNT;++f)if(QW_W_GEOM_MASK>>f&1u && qw_wall_field(&v->wl[i],f)!=qw_wall_field(&wall[i],f)) {
  log_printf("qw-vclient:  wall %ld field %u client %ld server %ld\n",(long)i,f,(long)qw_wall_field(&v->wl[i],f),(long)qw_wall_field(&wall[i],f)); ++n;
 }
 for(i=0;i<build_spritepool && n<16u;++i) {
  int cp=v->present[i>>3]>>(i&7)&1,sp=qws.c[v->k]->t.pres[i];
  if(cp!=sp) { log_printf("qw-vclient:  sprite %ld present client %d model %d\n",(long)i,cp,sp); ++n; continue; }
  if(!cp)continue;
  if(v->keys[i]!=qws.keys[i]) { log_printf("qw-vclient:  sprite %ld key client %lu server %lu\n",(long)i,(unsigned long)v->keys[i],(unsigned long)qws.keys[i]); ++n; }
  for(f=0;f<QW_P_COUNT;++f)if(!(qws.excl>>f&1u) && qw_sprite_field(&v->spr[i],f)!=qw_sprite_field(&sprite[i],f)) {
   log_printf("qw-vclient:  sprite %ld field %u client %ld server %ld\n",(long)i,f,(long)qw_sprite_field(&v->spr[i],f),
              (long)qw_sprite_field(&sprite[i],f)); ++n;
  }
 }
}
static void apply_frame(vc_t *v, const uint8_t *msg, uint32_t bytes)
{
 qw_fr_t r; unsigned sec; qw_item_t it; qw_event_t e; qw_rel_t rel; uint16_t d;
 uint32_t es=qws.layout.sector_extra,ep=qws.layout.sprite_extra,ew=qws.layout.wall_extra,b,f;
 if(bytes<QW_FRAME_FIXED)return;
 d=(uint16_t)(qw_rd16(msg+1)-v->newest);
 if(v->any && (!d || d>=0x8000u)) { ++v->late; return; }
 if(qw_frame_read(&r,msg,bytes,&qws.ctx,sect_of,v))sys_error("qw-vclient: malformed frame");
 while((sec=qw_next_section(&r))!=QW_SEC_COUNT) {
  switch(sec) {
  case QW_SEC_SECTORS:
   while(qw_next_item(&r,&it)) {
    for(f=0;f<QW_S_COUNT;++f)if(it.fields>>f&1u)qw_sector_set(&v->sec[it.index],f,it.v[f]);
    for(b=0;b<es;++b)if(it.xmask>>b&1u)v->sx[(uint32_t)it.index*es+b]=it.x[b];
   }
   break;
  case QW_SEC_WALLS:
   while(qw_next_item(&r,&it)) {
    for(f=0;f<QW_W_COUNT;++f)if(it.fields>>f&1u)qw_wall_set(&v->wl[it.index],f,it.v[f]);
    for(b=0;b<ew;++b)if(it.xmask>>b&1u)v->wx[(uint32_t)it.index*ew+b]=it.x[b];
   }
   break;
  case QW_SEC_REMOVES:
   while(qw_next_item(&r,&it)) {
    if(!(v->present[it.index>>3]>>(it.index&7)&1u))++v->remove_absent;
    v->present[it.index>>3]&=(uint8_t)~(1u<<(it.index&7));
   }
   break;
  case QW_SEC_SPRITES:
   while(qw_next_item(&r,&it)) {
    int pres=v->present[it.index>>3]>>(it.index&7)&1u;
    if(it.op==QW_OP_UPDATE && !pres)++v->update_absent;
    if(it.op==QW_OP_PLACE)v->present[it.index>>3]|=(uint8_t)(1u<<(it.index&7));
    for(f=0;f<QW_P_COUNT;++f)if(it.fields>>f&1u)qw_sprite_set(&v->spr[it.index],f,it.v[f]);
    if(it.op==QW_OP_PLACE || (it.fields>>QW_P_SECTNUM&1u))v->keys[it.index]=it.key;
    for(b=0;b<ep;++b)if(it.xmask>>b&1u)v->px[(uint32_t)it.index*ep+b]=it.x[b];
   }
   break;
  case QW_SEC_RECORDS: {
   uint32_t fl=r.h.flags; unsigned k,last=0;
   const struct qws_tickrec *tr=&qws.ring[r.h.tick&63u];
   int known=tr->gen==qws.map_gen && tr->tick==r.h.tick;
   for(k=0;k<QWS_RECS;++k)if(fl>>(k+1u)&1u)last=k;
   for(k=0;k<QWS_RECS;++k)if(fl>>(k+1u)&1u) {
    uint32_t n=k==QWS_REC_GLOBAL ? qws.layout.global_bytes : k==QWS_REC_MOVE ? qws.layout.move_bytes : qws.layout.hud_bytes;
    (void)qw_get_record(&r,v->rec[k],n,k==last);
    /* what the game would be handed: the record of exactly one tick */
    if(known) {
     ++v->rec_checks;
     if(memcmp(v->rec[k],tr->rec[k][v->k],n)) {
      uint32_t w;
      ++v->rec_mixed;
      if(v->mixed_logged++<3u)for(w=0;w<(n+3u)/4u;++w)if(memcmp(v->rec[k]+4u*w,tr->rec[k][v->k]+4u*w,4u))
       log_printf("qw-vclient: client=%ld record %u word %lu from another tick (frame tick %lu)\n",(long)v->k,k,(unsigned long)w,
                  (unsigned long)r.h.tick);
     }
     if(k==QWS_REC_MOVE) {
      if(v->body>=0 && tr->body[v->k]!=v->body)++v->body_changes;   /* a new body: a respawn */
      v->body=tr->body[v->k];
     }
    }
   }
   break;
  }
  case QW_SEC_EVENTS:
   while(qw_next_event(&r,&e))if(e.seq>=v->ev_next) { v->ev_next=e.seq+1u; ++v->events; }
   break;
  default:
   while(qw_next_reliable(&r,&rel)) {
    if(rel.seq<v->rel_next)continue;
    if(rel.seq>v->rel_next) { ++v->rel_gap; continue; }
    ++v->rel_next; ++v->rel;
   }
   break;
  }
 }
 if(r.br.bad)sys_error("qw-vclient: frame read past its end");
 v->bits=v->any ? (d>=32u ? 0u : (v->bits<<d)|(1u<<(d-1u))) : 0u;
 v->newest=(uint16_t)r.h.frame; v->any=1;
 ++v->frames; v->bytes+=bytes;
 if(v->state==VC_READY)v->state=VC_PLAYING;
 /* the body the applied move record names is in the table (blood-net.md 8.1) */
 if(v->body>=0) {
  ++v->body_checks;
  if(!(v->present[v->body>>3]>>(v->body&7)&1u) || v->spr[v->body].sectnum<0) {
   if(v->body_absent++<3u)log_printf("qw-vclient: client=%ld body %ld absent after frame %lu tick %lu\n",(long)v->k,(long)v->body,
                                    (unsigned long)r.h.frame,(unsigned long)r.h.tick);
  }
 }
 if(r.h.flags&QW_FF_HASH) {
  sectortype *s0=sector; walltype *w0=wall; spritetype *p0=sprite; uint32_t h;
  sector=v->sec; wall=v->wl; sprite=v->spr;
  h=qw_world_hash(build_spritepool,v->present,v->keys,qws.excl,-1,NULL);
  sector=s0; wall=w0; sprite=p0;
  ++v->hashes;
  if(h!=r.h.hash) { ++v->hash_bad; diff_report(v,r.h.hash,h); }
 }
}
static void message(vc_t *v, const uint8_t *m, uint32_t n)
{
 uint8_t b[B64_NET_MSG_MAX];
 switch(m[0]) {
 case B64_QW_SERVERINFO: {
  qw_info_t i; qw_join_t j;
  if(qw_info_read(m,n,&i))sys_error("qw-vclient: SERVERINFO");
  if(v->state==VC_PLAYING || v->state==VC_READY)v->state=VC_INFO;   /* a map change */
  if(v->state!=VC_INFO && v->state!=VC_JOINING)break;
  j.base=0; j.base_crc=Bcrc32(qws.b0,(int)qws.image_bytes,0); j.reach=B64_QW_REACH_N64;
  up(v,b,qw_join_write(b,&j));
  v->state=VC_JOINING;
  break;
 }
 case B64_QW_JOIN_DATA: {
  qw_jdata_t d; uint32_t f;
  if(v->state!=VC_JOINING || qw_jdata_read(m,n,&d))break;
  if(d.id!=v->join_id) {
   v->join_id=d.id; v->total=d.total; v->frags=(d.total+B64_QW_JOIN_FRAG-1u)/B64_QW_JOIN_FRAG; v->got=0;
   if(d.total>4u*1024u*1024u || v->frags>4096u)sys_error("qw-vclient: join payload %lu",(unsigned long)d.total);
   memset(v->have,0,4096u);
  }
  f=d.offset/B64_QW_JOIN_FRAG;
  if(!v->have[f]) { v->have[f]=1; ++v->got; memcpy(v->payload+d.offset,d.data,d.bytes); }
  if(v->got==v->frags) {
   if(Bcrc32(v->payload,(int)v->total,0)!=d.crc)sys_error("qw-vclient: join payload CRC");
   join_done(v);
  }
  break;
 }
 case B64_QW_FRAME: if(v->state==VC_READY || v->state==VC_PLAYING)apply_frame(v,m,n); break;
 case B64_QW_DROP: {
  uint32_t reason; char text[64];
  if(!qw_drop_read(m,n,&reason,text))log_printf("qw-vclient: client=%ld dropped reason=%lu %s\n",(long)v->k,(unsigned long)reason,text);
  v->state=VC_DROPPED; v->on=0;
  break;
 }
 default: break;
 }
}
void qws_vclient_step(void)
{
 int32_t k;
 for(k=0;k<vcount;++k) {
  vc_t *v=&vc[k]; uint8_t b[B64_NET_MSG_MAX];
  if(!v->on)continue;
  while(v->qcount && v->q[v->qhead].due<=qws.step) {
   vc_msg_t *m=&v->q[v->qhead];
   v->qhead=(v->qhead+1u)%VC_QUEUE; --v->qcount;
   message(v,m->b,m->bytes);
   if(!v->on)break;
  }
  if(!v->on)continue;
  if(v->state==VC_JOINING && v->frags) {
   qw_jack_t a; uint32_t i;
   memset(&a,0,sizeof(a)); a.id=v->join_id; a.first=0;
   while(a.first<v->frags && v->have[a.first])++a.first;
   for(i=0;i<QW_JACK_BITS && a.first+i<v->frags;++i)if(v->have[a.first+i])a.bits[i>>3]|=(uint8_t)(1u<<(i&7));
   up(v,b,qw_jack_write(b,&a));
  } else if(v->state==VC_READY) up(v,b,qw_ready_write(b,v->join_id));
  else if(v->state==VC_PLAYING) {
   qw_cmd_t c; uint32_t i,n,players=vroute && vroute->players ? vroute->players : 1u;
   memset(&c,0,sizeof(c));
   c.ack=v->newest; c.ack_bits=v->bits; c.flags=QW_CF_ACK;
   c.tick=qws.tick+2u; c.count=B64_QW_CMDS_NORMAL;
   for(i=0;i<c.count;++i) {
    if(vroute && c.tick-i>=1u)b64_route_game_input(vroute,(uint32_t)k%players,c.tick-i,&c.cmd[i]);
    c.angle[i]=game_net_player_angle ? (uint32_t)game_net_player_angle(k) : 0u;
   }
   n=qw_cmd_write(b,sizeof(b),&c);
   if(!n)sys_error("qw-vclient: CMD");
   up(v,b,n);
  }
 }
}
void qws_vclient_report(void)
{
 int32_t k;
 for(k=0;k<vcount;++k) {
  const vc_t *v=&vc[k];
  log_printf("qw-vclient: client=%ld state=%d frames=%lu bytes=%lu late=%lu lost_down=%lu lost_up=%lu hashes=%lu hash_bad=%lu "
             "update_absent=%lu remove_absent=%lu reliable=%lu reliable_gaps=%lu events=%lu join_bytes=%lu\n",(long)k,v->state,
             (unsigned long)v->frames,(unsigned long)v->bytes,(unsigned long)v->late,(unsigned long)v->lost_down,
             (unsigned long)v->lost_up,(unsigned long)v->hashes,(unsigned long)v->hash_bad,(unsigned long)v->update_absent,
             (unsigned long)v->remove_absent,(unsigned long)v->rel,(unsigned long)v->rel_gap,(unsigned long)v->events,
             (unsigned long)v->join_bytes);
  log_printf("qw-vclient-rules: client=%ld record_checks=%lu record_mixed=%lu body_checks=%lu body_absent=%lu body_changes=%lu\n",
             (long)k,(unsigned long)v->rec_checks,(unsigned long)v->rec_mixed,(unsigned long)v->body_checks,
             (unsigned long)v->body_absent,(unsigned long)v->body_changes);
 }
}
int qws_vclient_failed(void)
{
 int32_t k; int bad=0;
 for(k=0;k<vcount;++k)
  if(vc[k].hash_bad || vc[k].update_absent || vc[k].rel_gap || !vc[k].hashes || vc[k].rec_mixed || vc[k].body_absent ||
     !vc[k].rec_checks || !vc[k].body_checks)bad=1;
 return bad;
}
