/* SPDX-License-Identifier: MIT */
/* The QW server's events (docs/design/net-qw.md 4.6; host only): while
 * the game runs (game_tick, game_map_start, game_net_player_slot) the
 * engine's sound, music and message services report their calls here
 * (b64_qw_capture), and they become transient events (SND, SNDMOVE) and
 * reliable messages (SNDCTL, ambients, music, MSG) per client, plus the
 * engine state a join image carries (the ambient table and the music).
 * Reliable data layouts (little endian; agreed with the client):
 *   MSG       player i8 (-1 all), pal i32, priority i32, text (no NUL, <= 80)
 *   SNDCTL    op u8 (B64_QW_SNDCTL_*), owner u32, value i32
 *   AMBIENT   sfx, x, y, z, near, far, vol: 7 x i32; AMBIENT_CLEAR: none
 *   SNDMUSIC  track i32, loop i32; MUSIC episode i32, level i32 (stop: -1, -1)
 *   NAME      the 18 game_net_event bytes; MAPCHANGE map[16], match 13 x
 *             i32, reason i32; MATCHEND the global record. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/net/qws.h"
#include "b64/snd.h"
#include "b64/eng.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/snd/snd_sys.h"

static void le32(uint8_t *p, int32_t v) { qw_le32(p,(uint32_t)v); }
/* B64_QW_SNDLOG=1: one line per client per sound start the game makes
 * (sent, or why not) with the server model's `again` (snd_sys.h), and one
 * per SNDCTL sent (test/run/net-qw.py's duplicate check). */
static int snd_log;
static int32_t snd_again;
static void snd_observe(int32_t kind, int32_t sfx, uint32_t owner, uint32_t flags, int32_t again, int32_t looping)
{
 (void)sfx; (void)owner; (void)flags; (void)looping;
 if(kind==B64_SND_OBS_PLAY)snd_again=again;
}
void qws_snd_log_init(void)
{
 const char *e=getenv("B64_QW_SNDLOG");
 snd_log=e && *e && *e!='0';
 b64_snd_observe=snd_log ? snd_observe : NULL;
}
void qws_events_reset(qws_client_t *c)
{
 c->rel_seq=0; c->rel_head=1; c->rel_count=0; c->rel_bytes=0; c->rel_acked=0;
 memset(c->frame_rel_hi,0,sizeof(c->frame_rel_hi));
 c->ev_seq=0; c->ev_head=1; c->ev_count=0;
 memset(c->owners,0,sizeof(c->owners)); c->owner_next=0;
}
void qws_rel_push(qws_client_t *c, uint32_t type, const void *data, uint32_t bytes)
{
 qws_rel_t *r;
 if(bytes>QW_REL_BYTES_MAX)bytes=QW_REL_BYTES_MAX;
 if(c->rel_count>=QWS_REL_RING) {
  (void)qws_drop(c,B64_QW_DROP_RELIABLE,"reliable overflow","reliable");
  return;
 }
 r=&c->rel[(c->rel_head+c->rel_count)%QWS_REL_RING];
 memset(r,0,sizeof(*r));
 r->r.seq=++c->rel_seq; r->r.type=type; r->r.bytes=bytes; r->tick=qws.gtick;
 if(bytes)memcpy(r->r.data,data,bytes);
 ++c->rel_count; c->rel_bytes+=bytes;
 if(c->rel_bytes>c->st.reliable_peak)c->st.reliable_peak=c->rel_bytes;
 if(c->state==QWS_PLAYING && c->rel_bytes>B64_QW_RELIABLE_MAX)
  (void)qws_drop(c,B64_QW_DROP_RELIABLE,"reliable overflow","reliable");
}
/* Every client in min_state or later (JOINING: its reliable stream starts
 * at its join image's tick). */
void qws_rel_all(uint32_t type, const void *data, uint32_t bytes, int min_state)
{
 int32_t k;
 for(k=0;k<qws.slots;++k)if(qws.c[k]->state>=min_state)qws_rel_push(qws.c[k],type,data,bytes);
}
void qws_name_event(uint8_t out[18], int32_t slot, const char *name)
{
 unsigned n=0;
 memset(out,0,18);
 out[0]=GAME_NET_EV_NAME; out[1]=(uint8_t)slot;
 if(name)while(n<15u && name[n]) { out[2+n]=(uint8_t)name[n]; ++n; }
}
/* eng_net_origin: flags 0 skip that player's client, ONLY send to it alone. */
static int origin_skips(int32_t k)
{
 if(b64_qw_origin_player<0)return 0;
 if(b64_qw_origin_flags&ENG_NET_ONLY)return k!=b64_qw_origin_player;
 return k==b64_qw_origin_player;
}
static void owner_heard(qws_client_t *c, uint32_t owner)
{
 uint32_t k;
 if(!owner)return;
 for(k=0;k<QWS_OWNERS;++k)if(c->owners[k].owner==owner) { c->owners[k].tick=qws.gtick; return; }
 c->owners[c->owner_next].owner=owner; c->owners[c->owner_next].tick=qws.gtick;
 c->owner_next=(c->owner_next+1u)%QWS_OWNERS;
}
/* Heard a SND of `owner` in the last 10 s. */
static int owner_recent(const qws_client_t *c, uint32_t owner)
{
 uint32_t k;
 for(k=0;k<QWS_OWNERS;++k)if(c->owners[k].owner==owner && owner && qws.gtick-c->owners[k].tick<=300u)return 1;
 return 0;
}
/* The tick of the newest SND of `owner` sent to c (owner_recent holds). */
static uint32_t owner_tick(const qws_client_t *c, uint32_t owner)
{
 uint32_t k;
 for(k=0;k<QWS_OWNERS;++k)if(c->owners[k].owner==owner)return c->owners[k].tick;
 return qws.gtick;
}
static void ev_push(qws_client_t *c, const qw_event_t *e, int32_t loud)
{
 qws_ev_t *x;
 if(c->ev_count>=QWS_EV_RING) { ++c->st.events_stale; ++c->ev_head; --c->ev_count; }
 x=&c->ev[(c->ev_head+c->ev_count)%QWS_EV_RING];
 memset(x,0,sizeof(*x));
 x->e=*e; x->e.seq=++c->ev_seq; x->tick=qws.gtick; x->loud=loud;
 ++c->ev_count;
}
static uint32_t isqrt64(uint64_t v)
{
 uint64_t r=0,b=(uint64_t)1<<62;
 while(b>v)b>>=2;
 while(b) { if(v>=r+b) { v-=r+b; r=(r>>1)+b; } else r>>=1; b>>=2; }
 return (uint32_t)r;
}
static void cap_snd_play(int32_t sfx, uint32_t owner, int32_t x, int32_t y, int32_t z, int32_t vol, int32_t pitch, uint32_t flags)
{
 qw_event_t e; int32_t k,rel=vol>0 ? vol : b64_snd_relvol(sfx);
 memset(&e,0,sizeof(e));
 e.type=QW_EV_SND; e.sfx=sfx; e.owner=owner; e.x=x>>4; e.y=y>>4; e.z=z>>8; e.vol=vol; e.pitch=pitch; e.flags=flags;
 if(rel<0)return;   /* plays nothing anywhere */
 if((flags&ENG_SND_3D) && !(flags&ENG_SND_RAWVOL))qws_bot_hear(x,y,z,rel);   /* bots hear positioned sounds */
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k]; int32_t loud=rel*80; const char *why=NULL;
  if(c->state!=QWS_PLAYING)continue;
  if(origin_skips(k))why="origin";
  else if((flags&ENG_SND_3D) && !(flags&ENG_SND_RAWVOL)) {
   /* the snd.h rule at the player's body: relVol*80/max(64,(r>>2)+(r>>3)) >= 1 */
   int32_t ps=game_net_player_sprite ? game_net_player_sprite(k) : -1;
   if(ps>=0 && ps<build_spritepool && sprite[ps].statnum!=MAXSTATUS) {
    int64_t dx=(x-sprite[ps].x)>>4,dy=(y-sprite[ps].y)>>4,dz=(z-sprite[ps].z)>>8;
    uint32_t r=isqrt64((uint64_t)(dx*dx+dy*dy+dz*dz)),d=(r>>2)+(r>>3);
    if(d<64u)d=64u;
    loud=(int32_t)((int64_t)rel*80/(int64_t)d);
    if(loud<1)why="far";
   }
  }
  if(snd_log) {
   /* flushed line by line: a tick's burst overflows the log ring */
   log_printf("qws-snd: tick=%lu client=%ld sfx=%ld owner=%lx flags=%lx seq=%lu sent=%s again=%ld\n",(unsigned long)qws.gtick+1u,
              (long)k,(long)sfx,(unsigned long)owner,(unsigned long)flags,(unsigned long)(why ? 0u : c->ev_seq+1u),why ? why : "yes",
              (long)snd_again);
   log_flush();
  }
  if(why)continue;
  owner_heard(c,owner);
  ev_push(c,&e,loud);
 }
}
static void cap_snd_move(uint32_t owner, int32_t x, int32_t y, int32_t z)
{
 uint32_t k;
 for(k=0;k<qws.move_count;++k)if(qws.moves[k].owner==owner)break;
 if(k==qws.move_count) { if(qws.move_count>=QWS_MOVES)return; ++qws.move_count; }
 qws.moves[k].owner=owner; qws.moves[k].x=x; qws.moves[k].y=y; qws.moves[k].z=z;
}
/* A control after a start of the same owner in the same tick: the client
 * applies a frame's reliable events before its transient ones (9.3 step
 * 6), so the control would reach only the voices from before the tick and
 * the start would come after it. The start, not sent yet, takes the
 * control instead: dropped by a stop, its loop flags cleared by an end of
 * loop, its volume replaced. */
static void fold(qws_client_t *c, int32_t op, uint32_t owner, int32_t value)
{
 uint32_t q;
 if(op!=B64_QW_SNDCTL_STOP_ALL && !owner)return;   /* the voice table ignores owner 0 */
 for(q=0;q<c->ev_count;++q) {
  qws_ev_t *x=&c->ev[(c->ev_head+q)%QWS_EV_RING];
  if(x->tick!=qws.gtick || x->e.type!=QW_EV_SND || (op!=B64_QW_SNDCTL_STOP_ALL && x->e.owner!=owner))continue;
  if(op==B64_QW_SNDCTL_STOP || op==B64_QW_SNDCTL_STOP_ALL)x->e.type=0;
  else if(op==B64_QW_SNDCTL_END_LOOP)x->e.flags&=~(uint32_t)(ENG_SND_LOOP|ENG_SND_LOOPALL);
  else if(op==B64_QW_SNDCTL_VOLUME && (value>0 || (x->e.flags&ENG_SND_RAWVOL)))x->e.vol=value;
  if(snd_log) {
   log_printf("qws-sndfold: tick=%lu client=%ld op=%ld seq=%lu\n",(unsigned long)qws.gtick+1u,(long)c->link,(long)op,
              (unsigned long)x->e.seq);
   log_flush();
  }
 }
}
/* A volume control for an owner whose newest queued control is a volume
 * not yet written into any frame, with no start of that owner since: that
 * one takes the new value (its seq is returned) instead of a second
 * reliable event. Without it a client that stops acknowledging (killed,
 * cut off) gathers one reliable event per looped channel per tick, about
 * 4 KiB in 13 s on BB1, and is dropped for reliable overflow before its
 * 20 s timeout (8.3); a live client's controls go out in the next frame
 * and are seldom merged. */
static uint32_t volume_merge(qws_client_t *c, uint32_t owner, int32_t value)
{
 uint32_t q=c->rel_count;
 while(q--) {
  qws_rel_t *x=&c->rel[(c->rel_head+q)%QWS_REL_RING];
  if(x->r.type!=QW_REL_SNDCTL)continue;
  if(x->r.data[0]==B64_QW_SNDCTL_STOP_ALL)return 0;
  if(qw_rd32(x->r.data+1)!=owner)continue;
  if(x->r.data[0]!=B64_QW_SNDCTL_VOLUME || x->sent || owner_tick(c,owner)>=x->tick)return 0;
  le32(x->r.data+5,value);
  return x->r.seq;
 }
 return 0;
}
static void cap_snd_ctl(int32_t op, uint32_t owner, int32_t value)
{
 uint8_t b[9]; int32_t k;
 b[0]=(uint8_t)op; qw_le32(b+1,owner); le32(b+5,value);
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k]; uint32_t merged;
  if(c->state!=QWS_PLAYING)continue;
  if(op!=B64_QW_SNDCTL_STOP_ALL && !owner_recent(c,owner))continue;
  fold(c,op,owner,value);
  merged=op==B64_QW_SNDCTL_VOLUME ? volume_merge(c,owner,value) : 0u;
  if(snd_log) {
   log_printf("qws-sndctl: tick=%lu client=%ld op=%ld owner=%lx seq=%lu merged=%d\n",(unsigned long)qws.gtick+1u,(long)k,
              (long)op,(unsigned long)owner,(unsigned long)(merged ? merged : c->rel_seq+1u),merged ? 1 : 0);
   log_flush();
  }
  if(!merged)qws_rel_push(c,QW_REL_SNDCTL,b,sizeof(b));
 }
}
static void cap_snd_ambient(int32_t sfx, int32_t x, int32_t y, int32_t z, int32_t nr, int32_t fr, int32_t vol)
{
 int32_t a[7]={sfx,x,y,z,nr,fr,vol}; uint8_t b[28]; unsigned k;
 if(qws.engine.ambients<QW_AMBIENTS) { memcpy(qws.engine.ambient[qws.engine.ambients],a,sizeof(a)); ++qws.engine.ambients; }
 for(k=0;k<7u;++k)le32(b+4u*k,a[k]);
 qws_rel_all(QW_REL_AMBIENT,b,sizeof(b),QWS_JOINING);
}
static void cap_snd_ambient_clear(void)
{
 qws.engine.ambients=0; memset(qws.engine.ambient,0,sizeof(qws.engine.ambient));
 qws_rel_all(QW_REL_AMBIENT_CLEAR,NULL,0,QWS_JOINING);
}
static void cap_snd_music(int32_t track, int32_t loop)
{
 uint8_t b[8];
 qws.engine.snd_track=track; qws.engine.snd_loop=loop;
 le32(b,track); le32(b+4,loop);
 qws_rel_all(QW_REL_SNDMUSIC,b,sizeof(b),QWS_JOINING);
}
static void cap_music(int32_t episode, int32_t level)
{
 uint8_t b[8];
 qws.engine.music_episode=episode; qws.engine.music_level=level;
 le32(b,episode); le32(b+4,level);
 qws_rel_all(QW_REL_MUSIC,b,sizeof(b),QWS_JOINING);
}
static void cap_msg(int32_t player, const char *text, int32_t pal, int32_t priority)
{
 uint8_t b[9+80]; uint32_t n=0; int32_t k;
 b[0]=(uint8_t)(int8_t)player; le32(b+1,pal); le32(b+5,priority);
 if(text)while(n<80u && text[n]) { b[9+n]=(uint8_t)text[n]; ++n; }
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k];
  if(c->state<QWS_JOINING || (player>=0 && player!=k) || origin_skips(k))continue;
  qws_rel_push(c,QW_REL_MSG,b,9u+n);
 }
}
const b64_qw_capture_t qws_capture={cap_snd_play,cap_snd_move,cap_snd_ctl,cap_snd_ambient,cap_snd_ambient_clear,
                                    cap_snd_music,cap_music,cap_msg};
/* After the tick: each owner's last SNDMOVE to the clients that heard it. */
void qws_events_tick(void)
{
 uint32_t m; int32_t k;
 for(m=0;m<qws.move_count;++m) {
  qw_event_t e;
  memset(&e,0,sizeof(e));
  e.type=QW_EV_SNDMOVE; e.owner=qws.moves[m].owner;
  e.x=qws.moves[m].x>>4; e.y=qws.moves[m].y>>4; e.z=qws.moves[m].z>>8;
  for(k=0;k<qws.slots;++k) {
   qws_client_t *c=qws.c[k];
   if(c->state==QWS_PLAYING && owner_recent(c,e.owner))ev_push(c,&e,0);
  }
 }
 qws.move_count=0;
}
