/* SPDX-License-Identifier: MIT */
/* The QW server (docs/design/net-qw.md 1, 3, 8, 11.1; host only): the
 * game as in local play with player slots = the match's players, one
 * client per slot; the join (8.1), usercmd intake, substitution and
 * validation (3.3, 3.4), the tick, map change (8.2), timeouts (8.3), the
 * cmdlog and its replay (11.1), the log lines and statistics.
 *
 * Clocks: the service step runs at 30 Hz from the server's start (joins,
 * timeouts, frames); the game tick runs only once the clock started
 * (plat/host/server.c: --wait-clients) and not while a map change or the
 * match-end pause is going out. FRAME's server tick is the map's tick T (0
 * at each map start); the cmdlog, --ticks and the end line count game
 * ticks G over all maps.
 *
 * cmdlog lines (text): `qwlog 1 seed=S slots=N map=M match=m0,...,m12`,
 * then in order `slot G K ACTIVE NAMEHEX` (game_net_player_slot after game
 * tick G), `exitat G MAP` (--exit-at), `cmd G K forward strafe turn look
 * buttons weapon` (the usercmd game tick G used for slot K, after
 * validation and angle restoration; zero inputs are left out), `hash G
 * HHHHHHHHLLLLLLLL` (game_state_hash after game tick G). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/net/qws.h"
#include "b64/code.h"
#include "b64/io.h"
#include "b64/snd.h"
#include "b64/map.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/res/glue.h"
#include "engine/res/packint.h"
#include "engine/ui/msg.h"

qws_t qws;
void (*qws_link_send)(int32_t client, const void *msg, uint32_t bytes);

static uint32_t wrap27(uint32_t a, uint32_t b)
{
 uint32_t d=(a-b)&0x7ffffffu;
 return d>=0x4000000u ? d-0x8000000u : d;
}
void qws_send(qws_client_t *c, const void *msg, uint32_t bytes)
{
 if(qws_vclient_owns(c->link))qws_vclient_deliver(c->link,msg,bytes);
 else if(qws_link_send)qws_link_send(c->link,msg,bytes);
}
static int32_t slot_of(const qws_client_t *c) { return c->link; }
static void hex_name(char out[33], const char *name)
{
 unsigned n=0;
 for(;n<15u && name[n];++n)sprintf(out+2*n,"%02x",(unsigned)(uint8_t)name[n]);
 if(!n) { out[0]='-'; out[1]=0; } else out[2*n]=0;
}
/* Selftest only: the records and bodies as frames of this map tick show
 * them, for the clients' check that an applied record is whole from one
 * tick (blood-net.md 8); stored again after anything that changes them
 * between ticks (a slot on or off, the map start). */
static void ring_store(void)
{
 struct qws_tickrec *r; int32_t k;
 if(!qws.vcount)return;
 r=&qws.ring[qws.tick&63u];
 r->gen=qws.map_gen; r->tick=qws.tick;
 memset(r->rec,0,sizeof(r->rec));
 for(k=0;k<qws.slots;++k) {
  r->body[k]=game_net_player_sprite(k);
  if(game_net_move_record)(void)game_net_move_record(k,r->rec[QWS_REC_MOVE][k]);
  if(game_net_hud_record)(void)game_net_hud_record(k,r->rec[QWS_REC_HUD][k]);
  if(game_net_global_record)(void)game_net_global_record(r->rec[QWS_REC_GLOBAL][k]);
 }
}
/* game_net_player_slot with the capture on, logged for the replay. */
static void player_slot(int32_t k, int32_t active, const char *name)
{
 if(!game_net_player_slot)sys_error("qw-server: this build's game has no game_net_player_slot");
 b64_qw_capture=&qws_capture;
 game_net_player_slot(k,active,active ? name : NULL);
 b64_qw_capture=NULL; b64_qw_origin_player=-1; b64_qw_origin_flags=0;
 if(qws.cmdlog) { char h[33]; hex_name(h,active ? name : ""); fprintf(qws.cmdlog,"slot %lu %ld %ld %s\n",(unsigned long)qws.gtick,(long)k,(long)active,h); }
 ring_store();
}
void qws_player_slot(int32_t k, int32_t active, const char *name) { player_slot(k,active,name); }
static void send_info(qws_client_t *c)
{
 qw_info_t i; uint8_t b[256]; uint32_t n;
 memset(&i,0,sizeof(i));
 i.protocol=B64_QW_PROTOCOL; i.content=qws.content; i.slot=(uint32_t)slot_of(c); i.rate=1; i.tick=qws.tick;
 i.b0_crc=qws.b0_crc; i.b1_crc=0; i.spritepool=build_spritepool; i.match=qws.match;
 memcpy(i.map,qws.map,sizeof(i.map)); i.layout=qws.layout;
 n=qw_info_write(b,sizeof(b),&i);
 qws_custom_info(c);   /* a custom map's MAPINFO first: the client reads it before SERVERINFO */
 qws_send(c,b,n);
}
static void client_reset(qws_client_t *c)
{
 c->loading=0; c->drop_pending=0; c->join_id=0; c->payload_bytes=0; c->frags=0;
 qws_custom_reset(c->link);
 memset(c->qhas,0,sizeof(c->qhas)); memset(c->subst_tick,0,sizeof(c->subst_tick));
 c->have_last=0; c->subst_run=0; c->any_cmd=0; c->newest_cmd=0; c->used_tick=0; c->used_subst=0;
 c->rup_any=0; c->rup_seq=0; c->rtt_ticks=0;
 qws_events_reset(c);
}
/* The slot leaves the match: body removed, the empty name to everyone. */
static void slot_off(qws_client_t *c)
{
 uint8_t ev[18]; int32_t k=slot_of(c);
 if(c->state!=QWS_PLAYING)return;
 c->state=QWS_INFO;
 player_slot(k,0,NULL);
 qws_name_event(ev,k,"");
 qws_rel_all(QW_REL_NAME,ev,sizeof(ev),QWS_JOINING);
}
static void leave(qws_client_t *c)
{
 slot_off(c);
 c->state=QWS_FREE;
 client_reset(c);
}
uint32_t qws_drop(qws_client_t *c, uint32_t reason, const char *text, const char *log_reason)
{
 uint8_t b[80]; uint32_t n=qw_drop_write(b,reason,text);
 if(c->drop_pending || c->state==QWS_FREE)return 0;
 qws_send(c,b,n); qws_send(c,b,n); qws_send(c,b,n);
 log_printf("qw-server: drop client=%ld reason=%s\n",(long)slot_of(c),log_reason);
 c->drop_pending=1;   /* left at the end of this step, outside any game call */
 return 0;
}
void qws_link_join(int32_t k)
{
 qws_client_t *c;
 if(k<0 || k>=qws.slots)return;
 c=qws.c[k];
 if(c->bot)qws_bot_leave(k);
 if(c->state!=QWS_FREE)leave(c);
 client_reset(c);
 c->state=QWS_INFO; c->link=k; c->ever=1; c->last_msg=c->last_cmd=qws.step;
 send_info(c);
}
void qws_link_leave(int32_t k)
{
 qws_client_t *c;
 if(k<0 || k>=qws.slots || qws.c[k]->state==QWS_FREE)return;
 c=qws.c[k];
 log_printf("qw-server: bye client=%ld\n",(long)k);
 leave(c);
}
/* A frame of this join the client applied: its bit, the newest applied,
 * and the reliables its unbroken run carried (4.6: every frame carries
 * the run from the oldest unacknowledged one, so all of it arrived). */
static void mark_applied(qws_client_t *c, uint16_t f)
{
 uint16_t ahead=(uint16_t)(f-c->init_frame),sent=(uint16_t)(c->frame-c->init_frame);
 if(!ahead || ahead>sent)return;   /* only frames of this join that were sent */
 c->t.applied[f>>3]|=(uint8_t)(1u<<(f&7));
 if((uint16_t)(f-c->ack_newest)<0x8000u)c->ack_newest=f;
 if((uint16_t)(c->frame-f)<256u && c->frame_rel_hi[f&255u]>c->rel_acked)c->rel_acked=c->frame_rel_hi[f&255u];
 /* the body the client's move record names now (blood-net.md 8.1) */
 if((uint16_t)(c->frame-f)<256u && c->frame_body[f&255u]!=-2 &&
    (!c->move_acked_any || (uint16_t)(f-c->move_acked_frame)<0x8000u)) {
  c->move_acked_frame=f; c->move_acked_any=1; c->body_acked=c->frame_body[f&255u];
 }
}
static void on_cmd(qws_client_t *c, const uint8_t *msg, uint32_t bytes)
{
 qw_cmd_t m; uint32_t i,prev;
 if(qw_cmd_read(msg,bytes,&m))return;
 c->last_cmd=qws.step;
 if(m.flags&QW_CF_ACK) {
  uint16_t a=(uint16_t)m.ack;
  mark_applied(c,a);
  for(i=0;i<32u;++i)if(m.ack_bits>>i&1u)mark_applied(c,(uint16_t)(a-1u-i));
  if((uint16_t)(c->frame-a)<256u)c->rtt_ticks=qws.step-c->frame_tick[a&255u];
 }
 c->rate=(int32_t)((m.flags&QW_CF_RATE_MASK)>>QW_CF_RATE_SHIFT);
 if((m.flags&QW_CF_REFRESH) && (!c->refreshed || qws.step-c->refresh_step>30u)) {
  qws_model_refresh(c); c->refresh_step=qws.step; c->refreshed=1; ++qws.refreshes;
  log_printf("qw-server: refresh client=%ld tick=%lu\n",(long)slot_of(c),(unsigned long)qws.tick);
 }
 if(m.rel_present && (!c->rup_any || m.rel_seq!=c->rup_seq)) {
  c->rup_any=1; c->rup_seq=m.rel_seq;
  if(m.rel_type==QW_RUP_NAME) {
   uint8_t ev[18]; uint32_t n=m.rel_bytes<15u ? m.rel_bytes : 15u;
   memset(c->name,0,sizeof(c->name)); memcpy(c->name,m.rel,n);
   qws_name_event(ev,slot_of(c),c->name);
   qws_rel_all(QW_REL_NAME,ev,sizeof(ev),QWS_PLAYING);
  } else if(m.rel_type==QW_RUP_CHAT) {
   uint8_t b[9+80]; uint32_t n=0,t=0;
   b[0]=0xff; qw_le32(b+1,0); qw_le32(b+5,1);
   while(n<15u && c->name[n] && n<80u) { b[9+n]=(uint8_t)c->name[n]; ++n; }
   if(n<79u) { b[9+n++]=':'; b[9+n++]=' '; }
   while(t<m.rel_bytes && n<80u)b[9+n++]=m.rel[t++];
   qws_rel_all(QW_REL_MSG,b,9u+n,QWS_PLAYING);
  }
 }
 prev=c->newest_cmd;   /* the newest usercmd tick of any CMD received before this one */
 for(i=0;i<m.count;++i) {
  uint32_t U=m.tick-i,s=U&31u;
  if((int32_t)(U-qws.tick)<=0) {
   if(c->subst_tick[s]==U && U) {
    /* the first copy of a substituted usercmd. Recovered: no CMD received
     * before carried it and this CMD did not make it (a CMD adds at most 2
     * new usercmds), so its first carrier was lost, and that carrier, about
     * i ticks earlier, would have been in time. Else late: the lead did
     * not cover the round trip (3.3). */
    int carrier_lost=c->any_cmd && (int32_t)(U-prev)>0 && (i>=2u || (i==1u && (int32_t)(m.tick-prev)>2));
    if(carrier_lost && i>qws.tick-U)++c->st.cmds_recovered; else ++c->st.cmds_late;
    c->subst_tick[s]=0;
   }
   /* not used, but the slack reports how late it came (3.3), so the client's lead catches up */
   if(!c->any_cmd || (int32_t)(U-c->newest_cmd)>0) { c->newest_cmd=U; c->any_cmd=1; }
   continue;
  }
  if(U-qws.tick>B64_QW_CMD_AHEAD_MAX) { if(!i)++c->st.cmds_dropped; continue; }
  if(c->qhas[s] && c->qtick[s]==U)continue;   /* the first copy wins */
  c->q[s]=m.cmd[i]; c->qtick[s]=U; c->qangle[s]=m.angle[i]; c->qhas[s]=1; ++c->st.cmds;
  if(!c->any_cmd || (int32_t)(U-c->newest_cmd)>0)c->newest_cmd=U;
  c->any_cmd=1;
 }
}
static void on_ready(qws_client_t *c)
{
 uint8_t ev[18]; int32_t k=slot_of(c),j; uint32_t us=sys_time_us()-c->join_t0;
 qws_model_init(c);
 c->state=QWS_PLAYING; c->last_cmd=qws.step; c->loading=0;
 c->join_us=us; c->join_bytes=c->payload_bytes; c->join_frags=c->frags;   /* the last join's, kept past a leave */
 log_printf("qw-server: join client=%ld slot=%ld base_crc=%08lx bytes=%lu fragments=%lu resent=%lu us=%lu tick=%lu\n",(long)k,(long)k,
            (unsigned long)qws.b0_crc,(unsigned long)c->payload_bytes,(unsigned long)c->frags,(unsigned long)c->join_resent,
            (unsigned long)us,(unsigned long)c->join_tick);
 log_printf("qw-server: ready client=%ld tick=%lu\n",(long)k,(unsigned long)qws.tick);
 if(!c->name[0]) { memcpy(c->name,"player ",7); c->name[7]=(char)('1'+k); c->name[8]=0; }
 player_slot(k,1,c->name);
 /* every slot's name to the new client, its name to everyone else */
 for(j=0;j<qws.slots;++j) {
  qws_client_t *o=qws.c[j];
  qws_name_event(ev,j,o->state==QWS_PLAYING || o->bot ? o->name : "");
  qws_rel_push(c,QW_REL_NAME,ev,sizeof(ev));
  if(j!=k && o->state>=QWS_JOINING) { qws_name_event(ev,k,c->name); qws_rel_push(o,QW_REL_NAME,ev,sizeof(ev)); }
 }
}
void qws_link_message(int32_t k, const uint8_t *msg, uint32_t bytes)
{
 qws_client_t *c;
 if(k<0 || k>=qws.slots || !bytes)return;
 c=qws.c[k];
 if(c->state==QWS_FREE || c->drop_pending)return;
 /* a custom map's download, while joining only (never in play); it does
  * not count as the client's sign of life: LOADING does (8.3) */
 if(msg[0]==B64_QW_MAPREQ || msg[0]==B64_QW_MAPACK) { if(c->state==QWS_INFO)qws_custom_message(c,k,msg,bytes); return; }
 c->last_msg=qws.step;
 switch(msg[0]) {
 case B64_QW_CMD: if(c->state==QWS_PLAYING)on_cmd(c,msg,bytes); break;
 case B64_QW_LOADING: c->loading=1; break;
 case B64_QW_JOIN: {
  qw_join_t j;
  if(c->state!=QWS_INFO || qw_join_read(msg,bytes,&j))break;
  if(j.base!=0 || j.base_crc!=qws.b0_crc) {
   (void)qws_drop(c,B64_QW_DROP_DATA,"different game data","data");
   break;
  }
  client_reset(c);
  c->reach=j.reach ? (int32_t)j.reach : B64_QW_REACH_N64;
  c->join_id=++qws.join_ids; c->join_tick=qws.tick; c->join_t0=sys_time_us();
  (void)qws_join_build(c);
  c->state=QWS_JOINING;
  break;
 }
 case B64_QW_JOIN_ACK: {
  qw_jack_t a; uint32_t i;
  if(c->state!=QWS_JOINING || qw_jack_read(msg,bytes,&a) || a.id!=c->join_id)break;
  for(i=0;i<QW_JACK_BITS;++i)if(a.bits[i>>3]>>(i&7)&1u) {
   uint32_t f=a.first+i;
   if(f<c->frags && !c->frag_acked[f]) { c->frag_acked[f]=1; ++c->frags_acked; }
  }
  break;
 }
 case B64_QW_READY: {
  uint32_t id;
  if(c->state==QWS_JOINING && !qw_ready_read(msg,bytes,&id) && id==c->join_id)on_ready(c);
  break;
 }
 case B64_QW_BYE:
  log_printf("qw-server: bye client=%ld\n",(long)k);
  leave(c);
  break;
 default: break;
 }
}
int32_t qws_playing(void)
{
 int32_t k,n=0;
 for(k=0;k<qws.slots;++k)n+=qws.c[k]->state==QWS_PLAYING;
 return n;
}

/* ---- usercmds into the tick (3.4) ---- */
static void validate(game_input_t *in)
{
 if(in->forward<-2048)in->forward=-2048;
 if(in->forward>2048)in->forward=2048;
 if(in->strafe<-2048)in->strafe=-2048;
 if(in->strafe>2048)in->strafe=2048;
 in->buttons&=0x7fffffu&~qws.layout.strip_buttons;
 /* weapon: game.h names no largest weapon number, so it is passed as is */
}
static void input_for(int32_t k, uint32_t T, game_input_t *in)
{
 qws_client_t *c=qws.c[k]; uint32_t s=T&31u;
 memset(in,0,sizeof(*in));
 if(qws_bot_input(k,in)) { validate(in); return; }
 if(c->state!=QWS_PLAYING)return;
 c->used_tick=T;
 if(c->qhas[s] && c->qtick[s]==T) {
  *in=c->q[s]; validate(in);
  c->last=*in; c->have_last=1;
  if(c->subst_run && game_net_player_angle)
   in->turn+=(int32_t)wrap27(c->qangle[s],(uint32_t)game_net_player_angle(k));
  c->subst_run=0; c->used_subst=0; c->qhas[s]=0;
  return;
 }
 ++c->st.cmds_substituted; c->subst_tick[s]=T; ++c->subst_run; c->used_subst=1;
 if(!c->have_last || qws.step-c->last_cmd>(uint32_t)qws.cfg.zombie_ticks)return;
 *in=c->last;
 in->buttons&=~qws.layout.oneshot_buttons; in->weapon=0; in->turn=0; in->look=0;
}

/* ---- maps (8.2) ---- */
static void load_map(const char *name)
{
 game_map_t map; int32_t k;
 if(name!=qws.map) { strncpy(qws.map,name,sizeof(qws.map)-1u); qws.map[sizeof(qws.map)-1u]=0; }
 b64_game_loading(1);
 b64_game_map(qws.map,&map);
 qws.map_crc=map.crc;
 qws_world_bind();
 b64_msg_clear();
 b64_qw_capture=&qws_capture;
 b64_game_map_start(&map,game_map_start);
 b64_qw_capture=NULL; b64_qw_origin_player=-1; b64_qw_origin_flags=0;
 b64_game_loading(0);
 /* the match has `slots` players; the ones without a client leave until READY */
 for(k=0;k<qws.slots;++k) {
  game_net_player_slot(k,0,NULL);
 }
 qws_world_after();
 qws.move_count=0; qws.tick=0;
 ++qws.map_gen;
 ring_store();
 /* the bots enter again and the walk graph is ready before the clock runs */
 qws_bot_map();
}
static void map_name(const game_stop_t *st, char out[16])
{
 unsigned i; int bad=0;
 for(i=0;i<13u && st->next_map[i];++i) {
  char ch=st->next_map[i];
  if(ch>='A' && ch<='Z')ch=(char)(ch-'A'+'a');
  if(!((ch>='a' && ch<='z') || (ch>='0' && ch<='9') || ch=='_' || ch=='-'))bad=1;
  out[i]=ch;
 }
 if(bad || !i || i>12u)sys_error("qw-server: the game exits to map \"%.15s\", not a map name",st->next_map);
 out[i]=0;
}
static void next_map_of(const game_stop_t *st, char out[16])
{
 if(st->reason==GAME_STOP_RESTART)memcpy(out,qws.map,16);
 else if(st->reason==GAME_STOP_EPISODE_END)memcpy(out,qws.first_map,16);
 else map_name(st,out);
}
static void new_match(void)
{
 b64_game_loading(1);
 b64_qw_capture=&qws_capture;
 game_new_match(&qws.match);
 b64_qw_capture=NULL;
 b64_game_loading(0);
}
static void do_mapchange(void)
{
 int32_t k;
 log_printf("qw-server: mapchange map=%s reason=%ld tick=%lu\n",qws.next_map,(long)qws.next_reason,(unsigned long)qws.gtick);
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k];
  if(c->state==QWS_PLAYING)c->state=QWS_INFO;   /* the slot is left by the map start below */
  else if(c->state==QWS_JOINING)c->state=QWS_INFO;
 }
 load_map(qws.next_map);
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k];
  if(c->state==QWS_FREE)continue;
  client_reset(c); c->state=QWS_INFO; c->last_msg=qws.step; c->loading=1;
  send_info(c);
 }
 qws.mode=QWS_RUN;
}
static void mapchange_begin(int32_t reason)
{
 uint8_t b[72]; unsigned k; const int32_t *m=&qws.match.mode;
 memset(b,0,sizeof(b));
 memcpy(b,qws.next_map,16);
 for(k=0;k<13u;++k)qw_le32(b+16u+4u*k,(uint32_t)m[k]);
 qw_le32(b+68,(uint32_t)reason);
 qws.next_reason=reason;
 if(qws.replay) { do_mapchange(); return; }
 qws_rel_all(QW_REL_MAPCHANGE,b,sizeof(b),QWS_JOINING);
 qws.mode=QWS_MAPWAIT; qws.wait_until=qws.step+30u;
}
static void stop_begin(const game_stop_t *st)
{
 qws.stop=*st;
 if(st->reason==GAME_STOP_MATCH_END) {
  uint8_t g[512];
  memset(g,0,sizeof(g));
  if(game_net_global_record)(void)game_net_global_record(g);
  log_printf("qw-server: matchend tick=%lu\n",(unsigned long)qws.gtick);
  if(qws.replay) { new_match(); map_name(st,qws.next_map); mapchange_begin(st->reason); return; }
  qws_rel_all(QW_REL_MATCHEND,g,qws.layout.global_bytes,QWS_JOINING);
  qws.mode=QWS_MATCHWAIT; qws.wait_until=qws.step+300u;
  return;
 }
 next_map_of(st,qws.next_map);
 mapchange_begin(st->reason);
}

/* ---- the tick ---- */
static uint64_t last_hash;
static void run_tick(game_input_t *in)
{
 game_stop_t st; uint32_t G=qws.gtick+1u;
 code_frame(G);
 b64_io_frame();
 { int n; for(n=0;n<64;++n)b64_io_pump(); }
 b64_qw_capture=&qws_capture;
 game_tick(in,qws.slots);
 b64_qw_capture=NULL; b64_qw_origin_player=-1; b64_qw_origin_flags=0;
 /* The voice model plays as in local play (host main: tick, then pump), so
  * voices end when their samples do and eng_snd_playing answers as
  * there. Without the pump no voice ever ended: the table filled, the
  * game's looped channels were refused, found not playing and started
  * again every tick, and every client restarted them every tick. */
 b64_snd_tick(qws.gtick);
 b64_snd_pump();
 qws.gtick=G; ++qws.tick;
 qws_world_after();
 qws_events_tick();
 qws_bot_after_tick();
 ring_store();
 if(qws.game_hash && game_state_hash) {
  uint64_t h=game_state_hash();
  last_hash=h;
  if(qws.cmdlog)fprintf(qws.cmdlog,"hash %lu %08lx%08lx\n",(unsigned long)G,(unsigned long)(uint32_t)(h>>32),(unsigned long)(uint32_t)h);
  if(qws.replay) {
   log_printf("tick %lu %08lx%08lx\n",(unsigned long)G,(unsigned long)(uint32_t)(h>>32),(unsigned long)(uint32_t)h);
   log_flush();
  }
 }
 memset(&st,0,sizeof(st));
 game_stop_info(&st);
 {
  /* the server's word on each player's alive (blood-net.md 6), on every
   * change: the angle check's ground truth (a client learns it a round
   * trip late when the frame carrying it is lost) */
  int32_t k;
  for(k=0;k<qws.slots && game_net_player_alive;++k) {
   uint8_t a=(uint8_t)(game_net_player_alive(k)!=0 ? 2 : 1);
   if(a!=qws.alive_was[k]) { qws.alive_was[k]=a; log_printf("qw-server: alive client=%ld tick=%lu alive=%d\n",(long)k,(unsigned long)G,a-1); }
  }
 }
 if(st.reason==GAME_STOP_NONE && qws.exit_at && G==qws.exit_at) {
  st.reason=GAME_STOP_EXIT_NORMAL;
  memcpy(st.next_map,qws.exit_map[0] ? qws.exit_map : qws.map,16);
 }
 if(st.reason!=GAME_STOP_NONE)stop_begin(&st);
}
static void live_tick(void)
{
 game_input_t in[GAME_NET_PLAYERS_MAX]; int32_t k; uint32_t T=qws.tick+1u;
 for(k=0;k<qws.slots;++k) {
  input_for(k,T,&in[k]);
  if(qws.cmdlog && (in[k].forward || in[k].strafe || in[k].turn || in[k].look || in[k].buttons || in[k].weapon))
   fprintf(qws.cmdlog,"cmd %lu %ld %d %d %ld %ld %lu %u\n",(unsigned long)(qws.gtick+1u),(long)k,(int)in[k].forward,
           (int)in[k].strafe,(long)in[k].turn,(long)in[k].look,(unsigned long)in[k].buttons,(unsigned)in[k].weapon);
 }
 run_tick(in);
}
static void send_frags(qws_client_t *c)
{
 uint32_t sent=0,tries=0,crc=Bcrc32(c->payload,(int)c->payload_bytes,0);
 while(sent<8u && tries<c->frags) {
  uint32_t f=c->frag_next; uint8_t b[QW_JDATA_HEADER+B64_QW_JOIN_FRAG]; qw_jdata_t d;
  c->frag_next=(c->frag_next+1u)%c->frags; ++tries;
  if(c->frag_acked[f] || (c->frag_at[f] && qws.step+1u-c->frag_at[f]<15u))continue;
  if(c->frag_at[f])++c->join_resent;
  c->frag_at[f]=qws.step+1u;
  d.id=c->join_id; d.offset=f*B64_QW_JOIN_FRAG; d.total=c->payload_bytes; d.crc=crc;
  d.bytes=c->payload_bytes-d.offset<B64_QW_JOIN_FRAG ? c->payload_bytes-d.offset : B64_QW_JOIN_FRAG;
  d.data=c->payload+d.offset;
  qws_send(c,b,qw_jdata_write(b,&d));
  ++sent; ++c->join_sent;
 }
}
void qws_step(int run)
{
 int32_t k; uint32_t t0; int ticked=0;
 qws_vclient_step();
 qws_bot_fill();
 t0=sys_time_us();   /* the server's own work: the tick and the frames */
 if(run && qws.mode==QWS_RUN) { live_tick(); ticked=1; }
 if(qws.mode==QWS_MAPWAIT) {
  int pending=0;
  for(k=0;k<qws.slots;++k)if(qws.c[k]->state>=QWS_JOINING && qws.c[k]->rel_count)pending=1;
  if(!pending || qws.step>=qws.wait_until)do_mapchange();
 } else if(qws.mode==QWS_MATCHWAIT && qws.step>=qws.wait_until) {
  new_match();
  map_name(&qws.stop,qws.next_map);
  mapchange_begin(qws.stop.reason);
 }
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k];
  if(c->state==QWS_FREE)continue;
  if(!c->drop_pending) {
   uint32_t idle=c->state==QWS_PLAYING ? qws.step-c->last_cmd : qws.step-c->last_msg;
   uint32_t limit=(uint32_t)(c->state!=QWS_PLAYING && c->loading ? qws.cfg.timeout_loading_ticks : qws.cfg.timeout_ticks);
   if(idle>limit) {
    uint8_t b[80]; uint32_t n=qw_drop_write(b,B64_QW_DROP_TIMEOUT,"timed out");
    qws_send(c,b,n); qws_send(c,b,n); qws_send(c,b,n);
    log_printf("qw-server: timeout client=%ld\n",(long)k);
    c->drop_pending=1;
   }
  }
  if(c->drop_pending) { leave(c); continue; }
  if(c->state==QWS_INFO) { if(!((qws.step-c->last_msg)%15u))send_info(c); qws_custom_send(c,k); }
  else if(c->state==QWS_JOINING)send_frags(c);
  else if(c->state==QWS_PLAYING) {
   if(c->rate==1) { qws_frame_send(c,k); qws_frame_send(c,k); }
   else if(c->rate!=2 || !(qws.step&1u))qws_frame_send(c,k);
  }
 }
 if(ticked) {
  uint32_t us=sys_time_us()-t0;
  qws.tick_us_sum+=us; ++qws.tick_us_n; if(us>qws.tick_us_max)qws.tick_us_max=us;
  if(!(qws.gtick%300u)) {
   log_printf("qw-server: tick=%lu tick_us_avg=%lu tick_us_max=%lu\n",(unsigned long)qws.gtick,
              (unsigned long)(qws.tick_us_sum/qws.tick_us_n),(unsigned long)qws.tick_us_max);
   /* the usercmd counters so far (cumulative), per connected client */
   for(k=0;k<qws.slots;++k) {
    b64_qw_server_stats_t s;
    if(qws.c[k]->state==QWS_FREE)continue;
    b64_qw_server_stats(k,&s);
    log_printf("qw-server: cmds client=%ld tick=%lu cmds=%lu subst=%lu late=%lu recovered=%lu dropped=%lu\n",(long)k,(unsigned long)qws.gtick,
               (unsigned long)s.cmds,(unsigned long)s.cmds_substituted,(unsigned long)s.cmds_late,(unsigned long)s.cmds_recovered,
               (unsigned long)s.cmds_dropped);
   }
   if(qws.cmdlog)fflush(qws.cmdlog);
  }
 }
 /* every step's lines out now: the harness times them (join, ready,
  * mapchange, matchend, drop, timeout, hash) */
 log_flush();
 ++qws.step;
}

/* ---- start, statistics, end ---- */
void qws_match_of_route(const b64_route_t *route, int32_t slots, b64_qw_server_cfg_t *cfg)
{
 int32_t *m=&cfg->match.mode; unsigned k;
 memset(cfg,0,sizeof(*cfg));
 if(route->match) {
  for(k=0;k<13u;++k)m[k]=(int32_t)b64_be32(route->match+4u*k);
  cfg->match.drop_packs=b64_be32(route->match+72)!=0;
 }
 else {
  cfg->match.mode=GAME_MODE_COOP; cfg->match.skill=2; cfg->match.monsters=1; cfg->match.weapons=1; cfg->match.items=1;
 }
 if(slots<=0)slots=route->match && cfg->match.players>0 ? cfg->match.players : 1;
 if(slots>GAME_NET_PLAYERS_MAX)sys_error("qw-server: %ld slots (1..%d)",(long)slots,GAME_NET_PLAYERS_MAX);
 cfg->slots=slots; cfg->match.players=slots;
 if(route->map)strncpy(cfg->map,route->map,sizeof(cfg->map)-1u);
 cfg->frame_bytes=B64_NET_MSG_MAX; cfg->timeout_ticks=600; cfg->timeout_loading_ticks=1800; cfg->zombie_ticks=60;
}
void b64_qw_server_start(const b64_qw_server_cfg_t *cfg)
{
 int32_t k; const b64_filetable_t *ft=pack_table();
 FILE *keep=qws.cmdlog;
 memset(&qws,0,sizeof(qws));
 qws.cmdlog=keep;
 qws.cfg=*cfg;
 if(!qws.cfg.frame_bytes)qws.cfg.frame_bytes=B64_NET_MSG_MAX;
 if(qws.cfg.frame_bytes<64u || qws.cfg.frame_bytes>B64_NET_MSG_MAX)sys_error("qw-server: --frame-bytes 64..%u",B64_NET_MSG_MAX);
 if(!qws.cfg.timeout_ticks)qws.cfg.timeout_ticks=600;
 if(!qws.cfg.timeout_loading_ticks)qws.cfg.timeout_loading_ticks=1800;
 if(!qws.cfg.zombie_ticks)qws.cfg.zombie_ticks=60;
 qws.slots=cfg->slots; qws.match=cfg->match; qws.match.players=qws.slots;
 if(qws.slots<1 || qws.slots>GAME_NET_PLAYERS_MAX)sys_error("qw-server: %ld slots",(long)qws.slots);
 if(!game_init || !game_new_match || !game_map_start || !game_tick || !game_stop_info || !game_net_layout ||
    !game_net_player_slot || !game_net_player_sprite)
  sys_error("qw-server: this build links no game with the online interface (make B64_GAME=blood)");
 b64_qw_online=1;
 qws_snd_log_init();
 qws_world_alloc();
 qws.ring=calloc(64,sizeof(*qws.ring));
 if(!qws.ring)sys_error("qw-server: out of memory");
 for(k=0;k<qws.slots;++k) {
  qws.c[k]=calloc(1,sizeof(qws_client_t));
  if(!qws.c[k])sys_error("qw-server: out of memory");
  qws.c[k]->link=k;
  qws_track_alloc(qws.c[k]);
  qws_events_reset(qws.c[k]);
 }
 /* content id: the pack's whole file table (every section's CRC in it) */
 qws.content=ft && ft->bytes ? b64_crc32(0,ft->bytes,B64_FILE_HEADER+ft->count*B64_FILE_ENTRY) : 0u;
 b64_game_loading(1);
 b64_game_boot();
 (void)b64_ui_section_load();
 b64_msg_begin();
 game_init();
 b64_game_loading(0);
 game_net_layout(&qws.layout);
 if(qws.layout.move_bytes>256u || qws.layout.hud_bytes>512u || qws.layout.global_bytes>512u || qws.layout.sector_extra>QWS_SX ||
    qws.layout.sprite_extra>QWS_PX || qws.layout.wall_extra>QWS_WX)
  sys_error("qw-server: the game's net layout exceeds game.h's limits");
 qws.excl=qw_excl_fields(qws.layout.excl_sprite);
 memcpy(qws.first_map,cfg->map,sizeof(qws.first_map)); qws.first_map[15]=0;
 new_match();
 /* the boot's lines out before the map's: boot and first map load together
  * outgrow the log ring (cp09: 4.3 KB of B64_LOG_RING_BYTES 4,096) */
 log_flush();
 load_map(cfg->map);
 log_printf("qw-server: content=%08lx b0_crc=%08lx image_bytes=%lu spritepool=%ld sectors=%ld walls=%ld\n",(unsigned long)qws.content,
            (unsigned long)qws.b0_crc,(unsigned long)qws.image_bytes,(long)build_spritepool,(long)numsectors,(long)numwalls);
}
void b64_qw_server_tick(void) { qws_step(1); }
void b64_qw_server_cmdlog(const char *path)
{
 unsigned k; const int32_t *m=&qws.match.mode;
 qws.cmdlog=fopen(path,"w");
 if(!qws.cmdlog)sys_error("qw-server: cmdlog %s",path);
 qws.game_hash=1;
 fprintf(qws.cmdlog,"qwlog 1 seed=%lu slots=%ld map=%s match=",(unsigned long)qws.seed,(long)qws.slots,qws.first_map);
 for(k=0;k<13u;++k)fprintf(qws.cmdlog,"%s%ld",k ? "," : "",(long)m[k]);
 /* drop_packs, the 14th word (a cmdlog of 13 words: 0) */
 fprintf(qws.cmdlog,",%ld\n",(long)qws.match.drop_packs);
 /* --exit-at is known before the first tick; the replay needs it as early */
 if(qws.exit_at)fprintf(qws.cmdlog,"exitat %lu %s\n",(unsigned long)qws.exit_at,qws.exit_map[0] ? qws.exit_map : "-");
}
void b64_qw_server_stats(int32_t k, b64_qw_server_stats_t *out)
{
 const qws_client_t *c; uint32_t n=0,b;
 memset(out,0,sizeof(*out));
 if(k<0 || k>=qws.slots)return;
 c=qws.c[k];
 *out=c->st;
 out->bytes_down_mean=c->st.frames ? (uint32_t)(c->bytes_sum/c->st.frames) : 0u;
 for(b=0;b<=B64_NET_MSG_MAX;++b) { n+=c->hist[b]; if(c->st.frames && (uint64_t)n*100u>=(uint64_t)c->st.frames*95u) { out->bytes_down_p95=b; break; } }
}
void qws_end(void)
{
 int32_t k;
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k];
  if(c->state!=QWS_FREE) {
   uint8_t b[80]; uint32_t n=qw_drop_write(b,B64_QW_DROP_SHUTDOWN,"server shut down");
   qws_send(c,b,n); qws_send(c,b,n); qws_send(c,b,n);
  }
 }
 log_printf("qw-server: end ticks=%lu\n",(unsigned long)qws.gtick);
 for(k=0;k<qws.slots;++k) {
  b64_qw_server_stats_t s; const uint32_t *d;
  if(!qws.c[k]->ever)continue;
  b64_qw_server_stats(k,&s); d=s.deferred_max_ticks;
  log_printf("qw-server-client: client=%ld frames=%lu bytes_down_mean=%lu bytes_down_p95=%lu bytes_down_max=%lu frames_cut=%lu "
             "deferred=%lu,%lu,%lu,%lu,%lu,%lu,%lu cmds=%lu subst=%lu late=%lu recovered=%lu dropped=%lu events_stale=%lu reliable_peak=%lu "
             "hashes=%lu us_vis=%lu us_track=%lu us_enc=%lu\n",(long)k,(unsigned long)s.frames,(unsigned long)s.bytes_down_mean,
             (unsigned long)s.bytes_down_p95,(unsigned long)s.bytes_down_max,(unsigned long)s.frames_cut,(unsigned long)d[0],
             (unsigned long)d[1],(unsigned long)d[2],(unsigned long)d[3],(unsigned long)d[4],(unsigned long)d[5],(unsigned long)d[6],
             (unsigned long)s.cmds,(unsigned long)s.cmds_substituted,(unsigned long)s.cmds_late,(unsigned long)s.cmds_recovered,
             (unsigned long)s.cmds_dropped,
             (unsigned long)s.events_stale,(unsigned long)s.reliable_peak,(unsigned long)s.hashes,(unsigned long)s.us_visibility,
             (unsigned long)s.us_tracking,(unsigned long)s.us_encode);
  log_printf("qw-server-cost: client=%ld us_vis_avg=%lu us_track_avg=%lu us_enc_avg=%lu join_bytes=%lu join_fragments=%lu join_us=%lu "
             "over_budget=%lu cut_essential=%lu\n",
             (long)k,(unsigned long)(s.frames ? qws.c[k]->us_sum[0]/s.frames : 0u),
             (unsigned long)(s.frames ? qws.c[k]->us_sum[1]/s.frames : 0u),(unsigned long)(s.frames ? qws.c[k]->us_sum[2]/s.frames : 0u),
             (unsigned long)qws.c[k]->join_bytes,(unsigned long)qws.c[k]->join_frags,(unsigned long)qws.c[k]->join_us,
             (unsigned long)qws.c[k]->essential_over,(unsigned long)qws.c[k]->essential_cut);
 }
 qws_vclient_report();
 qws_bot_report();
 if(qws.cmdlog) { fclose(qws.cmdlog); qws.cmdlog=NULL; }
 log_flush();
}

/* ---- --replay (11.1) ---- */
static int unhex_name(const char *h, char out[16])
{
 unsigned n=0,v;
 memset(out,0,16);
 if(!strcmp(h,"-"))return 0;
 while(h[2*n] && h[2*n+1] && n<15u) { if(sscanf(h+2*n,"%2x",&v)!=1)return -1; out[n++]=(char)v; }
 return 0;
}
int qws_replay(const char *path, uint32_t seed)
{
 FILE *f=fopen(path,"r"); char line[512],map[16],name[16],hx[40]; b64_qw_server_cfg_t cfg;
 game_input_t in[GAME_NET_PLAYERS_MAX]; uint32_t ticks=0,bad=0; long slots,w[14]={0}; unsigned long s0; int n;
 int32_t *m=&cfg.match.mode;
 if(!f)sys_error("qw-replay: cannot open %s",path);
 memset(&cfg,0,sizeof(cfg));
 if(!fgets(line,sizeof(line),f) || (n=sscanf(line,"qwlog 1 seed=%lu slots=%ld map=%15s match=%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld",
    &s0,&slots,map,&w[0],&w[1],&w[2],&w[3],&w[4],&w[5],&w[6],&w[7],&w[8],&w[9],&w[10],&w[11],&w[12],&w[13]))<16)
  sys_error("qw-replay: %s is not a cmdlog",path);
 for(n=0;n<13;++n)m[n]=(int32_t)w[n];
 cfg.match.drop_packs=(int32_t)w[13];
 if((uint32_t)s0!=seed)log_printf("qw-replay: cmdlog seed %lu, engine seed %lu\n",s0,(unsigned long)seed);
 cfg.slots=(int32_t)slots; memcpy(cfg.map,map,16); cfg.map[15]=0;
 cfg.frame_bytes=B64_NET_MSG_MAX;
 b64_qw_server_start(&cfg);
 qws.replay=1; qws.game_hash=1;
 memset(in,0,sizeof(in));
 while(fgets(line,sizeof(line),f)) {
  unsigned long g,lo,hi; long k,a,fw,st,tu,lk,wp; char hs[17];
  if(sscanf(line,"slot %lu %ld %ld %39s",&g,&k,&a,hx)==4) {
   if(g!=qws.gtick || k<0 || k>=qws.slots || unhex_name(hx,name))sys_error("qw-replay: bad line %s",line);
   player_slot((int32_t)k,(int32_t)a,name);
  } else if(sscanf(line,"exitat %lu %15s",&g,map)==2) {
   qws.exit_at=(uint32_t)g;
   if(strcmp(map,"-"))memcpy(qws.exit_map,map,16);
  } else if(sscanf(line,"cmd %lu %ld %ld %ld %ld %ld %lu %ld",&g,&k,&fw,&st,&tu,&lk,&lo,&wp)==8) {
   if(g!=qws.gtick+1u || k<0 || k>=qws.slots)sys_error("qw-replay: bad line %s",line);
   in[k].forward=(int16_t)fw; in[k].strafe=(int16_t)st; in[k].turn=(int32_t)tu; in[k].look=(int32_t)lk;
   in[k].buttons=(uint32_t)lo; in[k].weapon=(uint8_t)wp;
  } else if(sscanf(line,"hash %lu %16s",&g,hs)==2) {
   if(g!=qws.gtick+1u)sys_error("qw-replay: hash of tick %lu, replay at %lu",g,(unsigned long)qws.gtick+1u);
   run_tick(in);
   memset(in,0,sizeof(in));
   ++ticks;
   if(sscanf(hs,"%8lx%8lx",&hi,&lo)!=2 || (uint32_t)(last_hash>>32)!=(uint32_t)hi || (uint32_t)last_hash!=(uint32_t)lo) {
    if(++bad<=5)log_printf("qw-replay: tick %lu differs: live %s replay %08lx%08lx\n",g,hs,
                           (unsigned long)(uint32_t)(last_hash>>32),(unsigned long)(uint32_t)last_hash);
   }
  }
 }
 fclose(f);
 log_printf("qw-replay: ticks=%lu mismatches=%lu\n",(unsigned long)ticks,(unsigned long)bad);
 log_flush();
 return bad ? 1 : 0;
}
