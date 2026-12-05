/* SPDX-License-Identifier: MIT */
/* The QW client's session (docs/design/net-qw.md 3, 8, 9.2, 9.5), code
 * unit `net`: SERVERINFO, the thin map load's net part, JOIN, the join
 * image (fragments in the borrowed tile arena, decoded by unit `save`
 * through the resident caller, XOR'd onto B0, installed), READY, the
 * usercmds and their lead, timeouts, statistics. Frames, prediction and
 * interpolation: qw_client_apply.c.
 *
 * Memory: the game state row only (thin mode, 9.5). The client (qwc_t,
 * the link's arena when the client opened the link) is the row's first
 * allocation at the start and again after every row reset at a thin map
 * load: the bump allocator hands out the same address and a reset leaves
 * the bytes, so the session survives the reset; the map's part follows.
 * The unit's own static state is one pointer (unit data stays resident). */
#include <string.h>
#include <stddef.h>
#include "b64/net.h"
#include "b64/mem.h"
#include "b64/eng.h"
#include "b64/snd.h"
#include "b64/tiles.h"
#include "engine/net/qw_client.h"
#include "engine/net/link.h"
#include "engine/res/packint.h"
#include "engine/save/call.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/snd/snd_sys.h"
#ifdef B64_HOST
#include <stdio.h>
#include <stdlib.h>
#include "engine/snd/snd_sys.h"
#endif
#define SEC_US 1000000u
qwc_t *qwc;
static const char *const state_names[]={"IDLE","LOADING_MAP","JOINING","PLAYING","INTERRUPTED","DROPPED","BROWSING"};

void qwc_set_state(int32_t s)
{
 if(b64_qw_call.state==s)return;
 b64_qw_call.state=s;
 log_printf("qw-client: state=%s tick=%lu\n",state_names[s],(unsigned long)qwc->ticks);
 log_flush();
}
void qwc_send(const void *msg, uint32_t bytes)
{ if(!b64_net_send(msg,bytes))qwc->st.bytes_up+=bytes; }
static void give_back_arena(void)
{
 if(qwc->jbuf) { b64_tiles_return(); qwc->jbuf=NULL; }
}
void qwc_drop(const char *why)
{
 uint32_t n=0;
 while(why[n] && n<sizeof(b64_qw_call.drop)-1u) { b64_qw_call.drop[n]=why[n]; ++n; }
 b64_qw_call.drop[n]=0;
 give_back_arena();
 qwc_set_state(B64_QW_DROPPED);
}

/* ---- start (9.2) ---- */
#ifdef B64_HOST
/* B64_QW_SNDLOG=1: one line per sound start and stop request, with the
 * client path that made it (test/run/net-qw.py's duplicate check). */
static void snd_observe(int32_t kind, int32_t sfx, uint32_t owner, uint32_t flags, int32_t again, int32_t looping)
{
 static const char *const kinds[]={"play","ambient","ambient-voice","stop","end-loop","stop-all","ambient-clear"};
 static const char *const paths[]={"other","server","reliable","predict","replay","tick","join"};
 qwc_t *c=qwc;
 if(!c || !c->snd_log)return;
 log_printf("qw-snd: tick=%lu path=%s kind=%s sfx=%ld owner=%lx flags=%lx seq=%lu again=%ld looping=%ld\n",(unsigned long)c->snd_tick,
            paths[c->snd_path],kinds[kind],(long)sfx,(unsigned long)owner,(unsigned long)flags,(unsigned long)c->snd_seq,(long)again,
            (long)looping);
 log_flush();   /* a frame's burst overflows the log ring */
}
#endif
static uint32_t content_id(void)
{
 const b64_filetable_t *t=pack_table();
 return b64_crc32(0,t->bytes,B64_FILE_HEADER+t->count*B64_FILE_ENTRY);
}
static int start(const b64_qw_join_t *join)
{
 qwc_t *c; int had=b64_qw_call.on && qwc && qwc->own_link;
 if(!game_net_layout || !game_net_predict || !game_set_mode || !game_net_thin_map_start || !game_view)
  sys_error("qw: online play needs a game with its online calls (make B64_GAME)");
 b64_mem_reset(B64_MEM_state);
 c=qwc=b64_mem_alloc(B64_MEM_state,sizeof(qwc_t));
 /* a second start keeps the link this client opened (its state is in the arena) */
 if(had)memset((uint8_t *)c+offsetof(qwc_t,rx),0,sizeof(*c)-offsetof(qwc_t,rx));
 else memset(c,0,sizeof(*c));
 c->own_link=(uint8_t)had;
 c->join=*join;
 if(!c->join.rate)c->join.rate=1;
 if(!c->join.reach)c->join.reach=B64_QW_REACH_N64;
 c->slot=-1; c->delay=1; c->fault_world=c->fault_predict=-1;
 memset(&b64_qw_call.drop,0,sizeof(b64_qw_call.drop));
 b64_qw_call.on=1; b64_qw_call.thin=1; b64_qw_call.player=-1; b64_qw_call.state=-1;
 b64_qw_call.overlay=&c->ovl; b64_qw_call.dl_phase=0; b64_qw_call.dl_done=b64_qw_call.dl_total=0;
 b64_overlay_unmount();   /* a custom map of an earlier session */
 b64_qw_call.list=NULL;
 b64_qw_online=1;
 /* No pointer into the row survives: the resident caller makes the game
  * thin through this pointer (net.c), as it starts the thin map. */
 b64_qw_call.set_mode=game_set_mode; b64_qw_call.thin_start=game_net_thin_map_start;
 game_net_layout(&c->layout);
 c->excl=qw_excl_fields(c->layout.excl_sprite);
 c->content=content_id();
 c->st.slack_min=INT32_MAX; c->st.slack_max=INT32_MIN;
 c->t_heard=sys_time_us();
#ifdef B64_HOST
 {
  /* B64_QW_FAULT=world:T or predict:T (the desync control, net-qw.md 11.2) */
  const char *e=getenv("B64_QW_FAULT"); long t;
  if(e && sscanf(e,"world:%ld",&t)==1)c->fault_world=(int32_t)t;
  if(e && sscanf(e,"predict:%ld",&t)==1)c->fault_predict=(int32_t)t;
  e=getenv("B64_QW_SNDLOG");
  c->snd_log=e && *e && *e!='0';
  b64_snd_observe=c->snd_log ? snd_observe : NULL;
 }
#endif
 qwc_set_state(B64_QW_IDLE);
 if(!b64_net_on) {
  if(b64_net_open(c->arena,sizeof(c->arena))) { qwc_drop("no link"); return -1; }
  c->own_link=1;
 }
 log_printf("qw-client: start name=%s rate=%ld reach=%ld link=%s content=%08lx\n",c->join.name,(long)c->join.rate,
            (long)c->join.reach,c->own_link ? "opened" : "open",(unsigned long)c->content);
 return 0;
}

/* ---- SERVERINFO (8.1 step 1) ---- */
static int layout_equal(const game_net_layout_t *a, const game_net_layout_t *b)
{
 return a->move_bytes==b->move_bytes && a->hud_bytes==b->hud_bytes && a->global_bytes==b->global_bytes &&
        a->sprite_extra==b->sprite_extra && a->sector_extra==b->sector_extra && a->wall_extra==b->wall_extra &&
        a->tags==b->tags && a->excl_sprite==b->excl_sprite && a->client_sprites==b->client_sprites &&
        a->oneshot_buttons==b->oneshot_buttons && a->strip_buttons==b->strip_buttons;
}
static void want_map(const char *name)
{
 memcpy(b64_qw_call.map,name,sizeof(b64_qw_call.map));
 b64_qw_call.map[sizeof(b64_qw_call.map)-1u]=0;
 b64_qw_call.load=1;
 qwc->mapped=0; qwc->ready=0; qwc->cmds_on=0;
 qwc_set_state(B64_QW_LOADING_MAP);
 { uint8_t m=B64_QW_LOADING; qwc_send(&m,1); }
 qwc->t_loading=sys_time_us();
}
static void custom_begin(const char *map);
static void on_info(const uint8_t *msg, uint32_t bytes)
{
 qwc_t *c=qwc; qw_info_t i;
 if(qw_info_read(msg,bytes,&i))return;
 if(b64_qw_call.state==B64_QW_PLAYING || b64_qw_call.state==B64_QW_INTERRUPTED) {
  /* 8.3: the link reconnected and the server reset this client: a new
   * join from step 1 (the map loaded again for its B0). A SERVERINFO the
   * server sent before this session's frames is stale. */
  if((int32_t)(i.tick-c->frame_tick)<=0)return;
  log_printf("qw-client: rejoin tick=%lu\n",(unsigned long)i.tick);
  give_back_arena();
  qwc_set_state(B64_QW_IDLE);
 }
 if(b64_qw_call.state!=B64_QW_IDLE)return;
 if(i.protocol!=B64_QW_PROTOCOL) { qwc_drop("different protocol"); return; }
 if(i.content!=c->content) { qwc_drop("different game data"); return; }
 if(!layout_equal(&i.layout,&c->layout)) { qwc_drop("different game layout"); return; }
 if(i.slot>=GAME_NET_PLAYERS_MAX) { qwc_drop("bad player slot"); return; }
 c->info=i; c->slot=(int32_t)i.slot; b64_qw_call.player=c->slot;
 c->t_info=sys_time_us(); c->mapchange=0;
 log_printf("qw-client: serverinfo map=%s slot=%lu mode=%ld players=%ld pool=%ld b0=%08lx\n",i.map,(unsigned long)i.slot,
            (long)i.match.mode,(long)i.match.players,(long)i.spritepool,(unsigned long)i.b0_crc);
 if(c->mi_have) { custom_begin(i.map); return; }
 want_map(i.map);
}

/* ---- a custom map (docs/specs/net-custommaps.md 2, 4) ----
 * The server's MAPINFO comes with SERVERINFO; the bridge (on the PC with
 * the SC64, or the host transport's own, plat/host/custom.c) downloads,
 * cooks and writes the slot, reporting progress in MAPREADY; the slot is
 * checked and mounted by unit `mapload` through the resident caller
 * (QWC_REQ_OVERLAY); then the map loads as a built-in one. */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }
static void on_mapinfo(const uint8_t *msg, uint32_t bytes)
{
 qwc_t *c=qwc; b64_mapinfo_t mi;
 if(b64_mapinfo_read(msg,bytes,&mi))return;
 if(!c->mi_have)log_printf("qw-client: mapinfo name=%s map_bytes=%lu art_bytes=%lu flags=%lu\n",mi.name,(unsigned long)mi.map_bytes,
                           (unsigned long)mi.art_bytes,(unsigned long)mi.flags);
 c->mi=mi; c->mi_have=1;
}
/* The slot the bridge wrote, to the resident caller's mount. */
static uint32_t custom_mount(void)
{
 qwc_t *c=qwc; b64_overlay_call_t *o=&c->ovl;
 memset(o,0,sizeof(*o));
 o->rom=c->slot_rom; o->bytes=c->slot_bytes; o->content=c->content;
 memcpy(o->map_sha,c->mi.map_sha,32); memcpy(o->art_sha,c->mi.art_sha,32);
 c->overlay_pending=1; c->custom_wait=0;
 return QWC_REQ_OVERLAY;
}
static void custom_begin(const char *map)
{
 qwc_t *c=qwc; uint32_t n;
 for(n=0;n<16u && c->mi.name[n]==map[n] && map[n];++n) { }
 if(n>=16u || c->mi.name[n]!=map[n]) { qwc_drop("custom map name"); return; }
 if(c->mounted && !memcmp(c->mounted_sha,c->mi.map_sha,32) && !memcmp(c->mounted_sha+32,c->mi.art_sha,32)) { want_map(map); return; }
 qwc_set_state(B64_QW_LOADING_MAP);
 { uint8_t m=B64_QW_LOADING; qwc_send(&m,1); }
 c->t_loading=sys_time_us(); c->custom_wait=1;
 log_printf("qw-client: custom map %s: waiting for the bridge\n",c->mi.name);
}
/* MAPREADY and MAPREFUSE (the bridge's link messages). */
static uint32_t on_bridge(const uint8_t *msg, uint32_t bytes)
{
 qwc_t *c=qwc;
 if(msg[0]==B64_NET_MSG_MAPREFUSE) {
  char why[48]; uint32_t n=0;
  while(n+1u<bytes && n<sizeof(why)-1u && msg[1u+n]) { why[n]=(char)msg[1u+n]; ++n; }
  why[n]=0;
  log_printf("qw-client: bridge refused the custom map: %s\n",why);
  qwc_drop(n ? why : "custom map refused");
  return QWC_REQ_NONE;
 }
 if(bytes!=B64_MAPREADY_BYTES || !msg[1] || msg[1]>B64_MAP_PHASE_READY)return QWC_REQ_NONE;
 b64_qw_call.dl_phase=msg[1]; b64_qw_call.dl_done=be32(msg+2); b64_qw_call.dl_total=be32(msg+6);
 if(msg[1]!=B64_MAP_PHASE_READY)return QWC_REQ_NONE;
 c->slot_rom=be32(msg+10); c->slot_bytes=be32(msg+14); c->slot_have=1;
 log_printf("qw-client: bridge slot rom=%lu bytes=%lu\n",(unsigned long)c->slot_rom,(unsigned long)c->slot_bytes);
 return c->custom_wait ? custom_mount() : QWC_REQ_NONE;
}
/* The mount's answer (the resident caller ran it between two receives). */
static void custom_mounted(void)
{
 qwc_t *c=qwc;
 c->overlay_pending=0;
 if(c->ovl.result) { log_printf("qw-client: custom map refused: %s\n",c->ovl.why); qwc_drop(c->ovl.why); return; }
 if(strcmp(c->ovl.name,c->mi.name)) { b64_overlay_unmount(); qwc_drop("custom map: not the server's map"); return; }
 c->mounted=1; memcpy(c->mounted_sha,c->mi.map_sha,32); memcpy(c->mounted_sha+32,c->mi.art_sha,32);
 b64_qw_call.dl_phase=0;
 want_map(c->ovl.name);
}

/* ---- the thin map load (8.1 step 2, 9.5): inside b64_game_map_start ---- */
static void *row(uint32_t bytes) { void *p=b64_mem_alloc(B64_MEM_state,bytes); memset(p,0,bytes); return p; }
static void b0_image(qw_image_t *im)
{
 qwc_map_t *m=qwc->m;
 memset(im,0,sizeof(*im));
 im->sectors=sector; im->walls=wall; im->sprites=sprite;
 im->numsectors=numsectors; im->numwalls=numwalls; im->spritepool=m->pool;
 im->present=m->present; im->keys=m->keys;
 im->e_sec=qwc->layout.sector_extra; im->e_spr=qwc->layout.sprite_extra; im->e_wall=qwc->layout.wall_extra;
}
/* The net part of a thin map load; 0 when it dropped. The resident caller
 * then runs the game's mode switch and thin map start, then join(). */
static uint32_t mapped(const game_map_t *map)
{
 qwc_t *c=qwc; qwc_map_t *m; qw_image_t im; int32_t p,i; uint32_t cap,nb,crc;
 b64_mem_stats_t ms;
 (void)map;
 b64_mem_reset(B64_MEM_state);
 if(b64_mem_alloc(B64_MEM_state,sizeof(qwc_t))!=(void *)c)sys_error("qw: the client moved in the state row");
 p=build_spritepool-(int32_t)c->layout.client_sprites;
 if(p<1 || (!c->mapchange && p!=c->info.spritepool)) {
  log_printf("qw-client: sprite pool %ld, server %ld\n",(long)p,(long)c->info.spritepool);
  qwc_drop("different map data"); return 0;
 }
 m=c->m=row(sizeof(qwc_map_t));
 m->pool=p; m->own=-1;
 m->keys=row((uint32_t)p*4u);
 m->present=row(bitmap_size((uint32_t)p));
 m->sprmap=row((uint32_t)p);
 m->move=row(c->layout.move_bytes); m->hud=row(c->layout.hud_bytes); m->global=row(c->layout.global_bytes);
 m->ring_move=row(QWC_RING*(uint32_t)c->layout.move_bytes);
 qw_boxes_build(&m->boxes,row(qw_boxes_bytes(numsectors)));
 m->ctx.boxes=&m->boxes; m->ctx.layout=&c->layout;
 memset(m->sprmap,QWC_NOSAMPLE,(uint32_t)p);
 for(i=0;i<(int32_t)QWC_SPR;++i)m->spr[i].index=-1;
 for(i=0;i<(int32_t)QWC_SEC;++i)m->sec[i].index=-1;
 for(i=0;i<(int32_t)QWC_WALL;++i)m->wall[i].index=-1;
 for(i=0;i<p;++i) {
  m->keys[i]=(uint32_t)i;
  if(sprite[i].statnum!=MAXSTATUS)m->present[i>>3]|=(uint8_t)(1u<<(i&7));
 }
 /* B0's CRC (8.1): the image of the tables as bound, in the tile arena. */
 b0_image(&im);
 nb=qw_image_bytes(&im);
 {
  uint8_t *a=b64_tiles_borrow(&cap);
  if(nb>cap) { b64_tiles_return(); qwc_drop("map too large for the join image"); return 0; }
  memset(a,0,nb); qw_image_xor(a,&im); crc=Bcrc32(a,(int)nb,0);
  b64_tiles_return();
 }
 c->jimage=nb;
 if(!c->mapchange && crc!=c->info.b0_crc) {
  log_printf("qw-client: b0 crc %08lx, server %08lx\n",(unsigned long)crc,(unsigned long)c->info.b0_crc);
  qwc_drop("different map data"); return 0;
 }
 build_net_reserve(p,m->keys);
 b64_mem_stats(B64_MEM_state,&ms);
 c->st.row_engine=ms.used;
 c->info.b0_crc=crc;
 b64_qw_call.match=&c->info.match;
 return 1;
}
/* After the game's thin map start: its part of the row, JOIN (8.1 step 3). */
static void join(void)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; b64_mem_stats_t ms;
 b64_mem_stats(B64_MEM_state,&ms);
 c->st.row_game=ms.used-c->st.row_engine;
 if(ms.used>c->st.row_peak)c->st.row_peak=ms.used;
 (void)game_net_move_record(c->slot,m->move);
 (void)game_net_hud_record(c->slot,m->hud);
 (void)game_net_global_record(m->global);
 log_printf("qw-client: map %s row engine=%lu game=%lu b0=%08lx image=%lu\n",b64_qw_call.map,(unsigned long)c->st.row_engine,
            (unsigned long)c->st.row_game,(unsigned long)c->info.b0_crc,(unsigned long)c->jimage);
 c->mapped=1; c->have_frame=0; c->ready=0; c->jgot=0; c->jfrags=0; c->jresent=0; c->jid=0;
 c->mapchange=0; c->rel_init=0; c->ev_init=0;   /* the server's sequences start again per join */
 memset(c->jbits,0,sizeof(c->jbits));
 {
  qw_join_t j; uint8_t b[16];
  j.base=0; j.base_crc=c->info.b0_crc; j.reach=(uint32_t)c->join.reach;
  qwc_send(b,qw_join_write(b,&j));
 }
 c->t_join=sys_time_us();
 qwc_set_state(B64_QW_JOINING);
}

/* ---- JOIN_DATA (8.1 steps 4, 5) ---- */
static void send_jack(void)
{
 qw_jack_t a; uint8_t b[32]; uint32_t k,f;
 memset(&a,0,sizeof(a));
 a.id=qwc->jid;
 for(f=0;f<qwc->jfrags && (qwc->jbits[f>>3]>>(f&7)&1u);++f) { }
 a.first=f;
 for(k=0;k<QW_JACK_BITS && f+k<qwc->jfrags;++k)if(qwc->jbits[(f+k)>>3]>>((f+k)&7)&1u)a.bits[k>>3]|=(uint8_t)(1u<<(k&7));
 qwc_send(b,qw_jack_write(b,&a));
 qwc->t_jack=sys_time_us();
}
static uint32_t on_jdata(const uint8_t *msg, uint32_t bytes)
{
 qwc_t *c=qwc; qw_jdata_t d; uint32_t k;
 if(b64_qw_call.state!=B64_QW_JOINING || !c->mapped || c->ready || c->decoding || qw_jdata_read(msg,bytes,&d))return QWC_REQ_NONE;
 if(!c->jbuf) {
  c->jid=d.id; c->jtotal=d.total; c->jcrc=d.crc;
  c->jfrags=(d.total+B64_QW_JOIN_FRAG-1u)/B64_QW_JOIN_FRAG;
  c->jbuf=b64_tiles_borrow(&c->jcap);
  if(!d.total || c->jfrags>8u*sizeof(c->jbits) || ((d.total+15u)&~15u)+c->jimage+sizeof(qw_engine_t)>c->jcap) {
   log_printf("qw-client: join image %lu bytes in %lu of arena\n",(unsigned long)d.total,(unsigned long)c->jcap);
   qwc_drop("join image too large"); return QWC_REQ_NONE;
  }
 }
 if(d.id!=c->jid || d.total!=c->jtotal || d.offset%B64_QW_JOIN_FRAG)return QWC_REQ_NONE;
 k=d.offset/B64_QW_JOIN_FRAG;
 if(c->jbits[k>>3]>>(k&7)&1u) { ++c->jresent; return QWC_REQ_NONE; }
 c->jbits[k>>3]|=(uint8_t)(1u<<(k&7));
 memcpy(c->jbuf+d.offset,d.data,d.bytes);
 if(++c->jgot<c->jfrags)return QWC_REQ_NONE;
 send_jack();
 if(Bcrc32(c->jbuf,(int)c->jtotal,0)!=c->jcrc) {
  /* every fragment again */
  log_printf("qw-client: join image crc mismatch, again\n");
  memset(c->jbits,0,sizeof(c->jbits)); c->jgot=0;
  return QWC_REQ_NONE;
 }
 memset(&save_call,0,sizeof(save_call));
 save_call.src=c->jbuf; save_call.bytes=c->jtotal;
 save_call.dst=c->jbuf+((c->jtotal+15u)&~15u); save_call.capacity=c->jimage;
 c->decoding=1;
 return QWC_REQ_DECODE;
}
static void install(void)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; qw_image_t im; uint8_t *img=save_call.dst,*x,b[8];
 qw_engine_t *e=(qw_engine_t *)(void *)(img+((c->jimage+15u)&~15u)); int32_t i; uint32_t j,p=(uint32_t)m->pool;
 c->decoding=0;
 if(save_call.result!=(int32_t)c->jimage) {
  log_printf("qw-client: join decode %ld of %lu\n",(long)save_call.result,(unsigned long)c->jimage);
  qwc_drop("join image decode failed"); return;
 }
 /* image ^ B0 ^ B0 (the live tables are still B0) */
 b0_image(&im); qw_image_xor(img,&im);
 im.engine=e; qw_image_load(img,&im);
 build_net_relink(m->present);
 build_walls_moved();
 x=img+(uint32_t)numsectors*40u+(uint32_t)numwalls*32u+p*44u+bitmap_size(p)+p*4u;
 for(i=0;i<numsectors;++i,x+=c->layout.sector_extra)if(c->layout.sector_extra)game_net_set_sector_extra(i,x);
 for(j=0;j<p;++j,x+=c->layout.sprite_extra)if(c->layout.sprite_extra)game_net_set_sprite_extra((int32_t)j,x);
 for(i=0;i<numwalls;++i,x+=c->layout.wall_extra)if(c->layout.wall_extra)game_net_set_wall_extra(i,x);
 eng_snd_ambient_clear();
 QWC_SND_PATH(QWC_SND_JOIN,c->frame_tick,0);
 for(j=0;j<e->ambients;++j)
  (void)eng_snd_ambient(e->ambient[j][0],e->ambient[j][1],e->ambient[j][2],e->ambient[j][3],e->ambient[j][4],
                        e->ambient[j][5],e->ambient[j][6]);
 if(e->snd_track>0)eng_snd_music(e->snd_track,e->snd_loop);
 if(e->music_episode>0 || e->music_level>0)eng_music_play(e->music_episode,e->music_level);
 QWC_SND_PATH(QWC_SND_OTHER,c->frame_tick,0);
 give_back_arena();
 c->ready=1;
 qwc_send(b,qw_ready_write(b,c->jid));
 c->t_ready=sys_time_us();
 c->st.join_bytes=c->jtotal; c->st.join_resent=c->jresent; c->st.join_us=c->t_ready-c->t_info;
 log_printf("qw-join: bytes=%lu fragments=%lu resent=%lu us=%lu\n",(unsigned long)c->jtotal,(unsigned long)c->jfrags,
            (unsigned long)c->jresent,(unsigned long)c->st.join_us);
 log_flush();
}

/* ---- receive (9.2) ---- */
static void on_drop(const uint8_t *msg, uint32_t bytes)
{
 uint32_t reason; char text[64];
 if(qw_drop_read(msg,bytes,&reason,text))return;
 log_printf("qw-client: drop reason=%lu text=%s\n",(unsigned long)reason,text);
 qwc_drop(text[0] ? text : "dropped");
}
static void timers(void)
{
 qwc_t *c=qwc; uint32_t now=sys_time_us(); int32_t s=b64_qw_call.state;
 if(s==B64_QW_DROPPED || s==B64_QW_BROWSING || s<0)return;
 if(s==B64_QW_PLAYING || s==B64_QW_INTERRUPTED) {
  uint32_t quiet=now-c->t_frame;
  if(quiet>=15u*SEC_US) { qwc_drop("server not responding"); return; }
  if(quiet>=SEC_US) {
   if(s==B64_QW_PLAYING)qwc_set_state(B64_QW_INTERRUPTED);
   /* the overlay line (8.3), renewed while it lasts */
   if(now-c->t_msg>=2u*SEC_US) { eng_msg("CONNECTION PROBLEM",0,1000); c->t_msg=now; }
  }
  return;
 }
 if(now-c->t_heard>=15u*SEC_US) { qwc_drop("server not responding"); return; }
 if(s==B64_QW_JOINING) {
  if(!c->jgot && now-c->t_join>=SEC_US/2u) {
   qw_join_t j; uint8_t b[16];
   j.base=0; j.base_crc=c->info.b0_crc; j.reach=(uint32_t)c->join.reach;
   qwc_send(b,qw_join_write(b,&j)); c->t_join=now;
  }
  if(c->jbuf && !c->decoding && now-c->t_jack>=SEC_US/10u)send_jack();
  if(c->ready && now-c->t_ready>=SEC_US/10u) { uint8_t b[8]; qwc_send(b,qw_ready_write(b,c->jid)); c->t_ready=now; }
 }
}
static void stats(b64_qw_client_stats_t *o);
/* The status words for bridge.py (net.md 3.7, names in its STATUS_NAMES):
 * the client's end-report figures, the main-loop passes since the last
 * words (worst, and over the session), the link's and the transport's
 * counters, the audio output's. */
static void status_words(void)
{
 qwc_t *c=qwc; b64_qw_client_stats_t s; const b64_net_stats_t *n=b64_net_stats();
 uint32_t w[B64_NET_STATUS_WORDS], snd[4], k=0, i;
 if(!n)return;
 stats(&s); sys_snd_counters(snd);
 if(c->pass_max>c->pass_max_all)c->pass_max_all=c->pass_max;
 w[k++]=0x42363453u; w[k++]=++c->status_seq; w[k++]=c->ticks; w[k++]=(uint32_t)b64_qw_call.state;
 w[k++]=s.frames_applied; w[k++]=s.frames_late; w[k++]=s.frames_lost; w[k++]=s.hash_checks; w[k++]=s.hash_mismatches;
 w[k++]=s.pred_ticks; w[k++]=s.pred_exact; w[k++]=s.replays;
 w[k++]=s.us_receive; w[k++]=s.us_apply; w[k++]=s.us_reconcile; w[k++]=s.us_interp;
 for(i=0;i<4u;++i)w[k++]=c->us_n[i] ? c->us_sum[i]/c->us_n[i] : 0u;
 w[k++]=c->pass_max; w[k++]=c->pass_max_all; w[k++]=c->pass_slow; w[k++]=c->passes;
 w[k++]=n->frames_in; w[k++]=n->frames_out; w[k++]=n->bad_in; w[k++]=n->cmds; w[k++]=n->cmd_errors; w[k++]=n->cmd_waits;
 w[k++]=n->cmds ? n->cmd_us_sum/n->cmds : 0u; w[k++]=n->cmd_us_max;
 w[k++]=n->steps; w[k++]=n->steps ? n->step_us_sum/n->steps : 0u; w[k++]=n->step_us_max; w[k++]=n->skipped_pi;
 for(i=0;i<4u;++i)w[k++]=snd[i];
 w[k++]=n->crc_bad_in; w[k++]=n->crc_fixed_in; w[k++]=n->read_us_max;
 sys_net_status(w,k);
 c->pass_max=0; c->t_status=sys_time_us();
}
/* ---- the server browser (docs/specs/net-master.md 3) ---- */
/* LIST_REQ goes once the bridge has answered this link's HELLO (a LINK
 * message): staged before, a HELLO frame would drop it. */
static void list_request(void)
{
 qwc_t *c=qwc;
 memset(&c->list,0,sizeof(c->list));
 b64_qw_call.list=&c->list;
 c->list_want=1;
 qwc_set_state(B64_QW_BROWSING);
}
static void list_send(void)
{
 uint8_t b=B64_NET_MSG_LIST_REQ;
 if(!qwc->list_want || !qwc->link_heard)return;
 qwc->list_want=0;
 qwc_send(&b,1);
}
/* LIST_ENTRY (include/b64/net.h B64_NET_LIST_ENTRY_FIXED). */
static void on_entry(const uint8_t *m, uint32_t bytes)
{
 b64_net_list_t *l=&qwc->list; b64_net_server_t *e; uint32_t nl,ml;
 if(bytes<1u+B64_NET_LIST_ENTRY_FIXED || l->count>=B64_NET_LIST_MAX)return;
 nl=m[15]; ml=m[16];
 if(nl>B64_NET_STATUS_NAME_MAX || ml>B64_NET_STATUS_MAP_MAX || 1u+B64_NET_LIST_ENTRY_FIXED+nl+ml>bytes)return;
 e=&l->e[l->count++];
 memset(e,0,sizeof(*e));
 e->state=m[2]; e->ping_ms=(uint16_t)(m[3]<<8 | m[4]);
 e->ip=(uint32_t)m[5]<<24 | (uint32_t)m[6]<<16 | (uint32_t)m[7]<<8 | m[8];
 e->port=(uint16_t)(m[9]<<8 | m[10]);
 e->players=m[11]; e->bots=m[12]; e->slots=m[13]; e->flags=m[14];
 memcpy(e->name,m+17,nl); memcpy(e->map,m+17+nl,ml);
 log_printf("qw-client: list %u state=%u ping=%u addr=%lu.%lu.%lu.%lu:%u players=%u bots=%u slots=%u flags=%u map=%s name=%s\n",
            (unsigned)(l->count-1u),e->state,e->ping_ms,(unsigned long)(e->ip>>24),(unsigned long)(e->ip>>16&255u),
            (unsigned long)(e->ip>>8&255u),(unsigned long)(e->ip&255u),e->port,e->players,e->bots,e->slots,e->flags,e->map,e->name);
}
/* CONNECT: entry index u8, IPv4 BE32, port BE16; then the wait for SERVERINFO. */
static void connect_to(uint32_t i)
{
 qwc_t *c=qwc; const b64_net_server_t *e; uint8_t b[8];
 if(b64_qw_call.state!=B64_QW_BROWSING || i>=c->list.count)return;
 e=&c->list.e[i];
 b[0]=B64_NET_MSG_CONNECT; b[1]=(uint8_t)i;
 b[2]=(uint8_t)(e->ip>>24); b[3]=(uint8_t)(e->ip>>16); b[4]=(uint8_t)(e->ip>>8); b[5]=(uint8_t)e->ip;
 b[6]=(uint8_t)(e->port>>8); b[7]=(uint8_t)e->port;
 qwc_send(b,sizeof(b));
 log_printf("qw-client: connect %lu %s\n",(unsigned long)i,e->name);
 c->t_heard=sys_time_us();
 qwc_set_state(B64_QW_IDLE);
}
static uint32_t receive(void)
{
 qwc_t *c=qwc; uint32_t n,t0=sys_time_us(),r=QWC_REQ_NONE;
 if(c->pass_t) {
  uint32_t pass=t0-c->pass_t;
  if(pass>c->pass_max)c->pass_max=pass;
  if(pass>=50000u)++c->pass_slow;
 }
 c->pass_t=t0; ++c->passes;
 if(t0-c->t_status>=SEC_US)status_words();
 if(c->decoding) {
  install();
  if(b64_qw_call.state==B64_QW_DROPPED)return QWC_REQ_NONE;
 }
 if(c->overlay_pending)custom_mounted();
 if(b64_qw_call.state==B64_QW_DROPPED || b64_qw_call.state<0)return QWC_REQ_NONE;
 while(r==QWC_REQ_NONE && (n=b64_net_recv(c->rx,sizeof(c->rx)))!=0) {
  const uint8_t *msg=c->rx;
  c->st.bytes_down+=n;
  if(msg[0]==B64_NET_MSG_MAPREADY || msg[0]==B64_NET_MSG_MAPREFUSE) {
   c->t_heard=sys_time_us();   /* the bridge works for this session: the server's silence waits */
   r=on_bridge(msg,n);
   if(b64_qw_call.state==B64_QW_DROPPED)break;
   continue;
  }
  if(msg[0]==B64_NET_MSG_LINK) { c->link_heard=1; continue; }
  if(b64_qw_call.state==B64_QW_BROWSING) {
   /* a server the bridge was joined to before LIST_REQ may still speak */
   if(msg[0]==B64_NET_MSG_LIST_ENTRY)on_entry(msg,n);
   else if(msg[0]==B64_NET_MSG_LIST_END) { c->list.done=1; log_printf("qw-client: list end entries=%u\n",c->list.count); }
   continue;
  }
  c->t_heard=sys_time_us();
  switch(msg[0]) {
  case B64_QW_SERVERINFO: on_info(msg,n); break;
  case B64_QW_MAPINFO: on_mapinfo(msg,n); break;
  case B64_QW_JOIN_DATA: r=on_jdata(msg,n); break;
  case B64_QW_FRAME: if(c->mapped && c->ready)qwc_frame(msg,n); break;
  case B64_QW_DROP: on_drop(msg,n); break;
  default: break;
  }
  if(b64_qw_call.state==B64_QW_DROPPED || b64_qw_call.load)break;
 }
 if(r==QWC_REQ_NONE && c->custom_wait && c->slot_have && b64_qw_call.state==B64_QW_LOADING_MAP)r=custom_mount();
 list_send();
 timers();
 n=sys_time_us()-t0;
 if(n>c->st.us_receive)c->st.us_receive=n;
 c->us_sum[0]+=n; ++c->us_n[0];
 return r;
}

/* ---- usercmds (3.2, 3.3) ---- */
/* Two pad samples as one usercmd (3.3). */
static void merge(game_input_t *a, const game_input_t *b)
{
 a->forward=b->forward; a->strafe=b->strafe;
 a->turn+=b->turn; a->look+=b->look; a->buttons|=b->buttons;
 if(!a->weapon)a->weapon=b->weapon;
}
static void predict(uint32_t t, const game_input_t *in)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; qwc_ring_t *e=&m->ring[t%QWC_RING]; int32_t own=m->own;
 const qwc_ring_t *prev=&m->ring[(t-1u)%QWC_RING];
 /* While prediction holds (8.3), the game's angle stays where the last
  * prediction left it; the usercmd's angle (3.2: the predicted angle
  * before it, which the server's restoration after a substituted run
  * adopts, 3.4) goes on along the turns, as the replay will make it. */
 int held_before=prev->valid && prev->tick==t-1u && !prev->predicted && prev->held;
 uint32_t angle=held_before ? (uint32_t)prev->ang_after : (uint32_t)game_net_player_angle(c->slot);
 memset(e,0,sizeof(*e));
 e->tick=t; e->valid=1; e->in=*in;
 e->angle=angle;
 /* at most 16 usercmds past the last frame (8.3) */
 if(own>=0 && t-c->last_u<=16u) {
  QWC_SND_PATH(QWC_SND_PREDICT,t,0);
  game_net_predict(c->slot,in,1);
  QWC_SND_PATH(QWC_SND_OTHER,c->frame_tick,0);
  e->predicted=1;
  if(c->fault_predict>=0 && t>=(uint32_t)c->fault_predict) {
   sprite[own].x+=1; c->fault_predict=-1; c->fault_tick=t; c->fault_on=1;
   log_printf("qw-client: fault predict tick=%lu sprite=%ld\n",(unsigned long)t,(long)own);
  }
 }
 if(e->predicted)e->ang_after=game_net_player_angle(c->slot);
 else { e->held=1; e->ang_after=(int32_t)((angle+(uint32_t)in->turn)&0x7ffffffu); ++c->held; }
 (void)game_net_move_record(c->slot,m->ring_move+(t%QWC_RING)*c->layout.move_bytes);
 if(own>=0) {
  e->spr=sprite[own];
  if(e->spr.sectnum>=0 && e->spr.sectnum<numsectors) { e->fz=sector[e->spr.sectnum].floorz; e->cz=sector[e->spr.sectnum].ceilingz; }
 }
 c->newest_cmd=t;
}
static void send_cmd(void)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; qw_cmd_t q; uint32_t k,n;
 memset(&q,0,sizeof(q));
 q.ack=c->newest; q.ack_bits=c->ack_bits;
 q.flags=(c->have_frame ? QW_CF_ACK : 0u) | (c->refresh ? QW_CF_REFRESH : 0u) |
         (uint32_t)(c->join.rate==2 ? 1 : c->join.rate==-2 ? 2 : 0)<<QW_CF_RATE_SHIFT;
 if(c->refresh)--c->refresh;
 if(c->join.name[0] && !c->name_acked) {
  /* the name, reliable-up seq 1, until the server acknowledges it */
  q.rel_present=1; q.rel_seq=1; q.rel_type=QW_RUP_NAME;
  for(n=0;n<15u && c->join.name[n];++n)q.rel[n]=(uint8_t)c->join.name[n];
  q.rel_bytes=n;
 }
 q.tick=c->newest_cmd;
 n=c->loss_hold ? B64_QW_CMDS_PER_MSG : B64_QW_CMDS_NORMAL;
 for(k=0;k<n;++k) {
  const qwc_ring_t *e=&m->ring[(c->newest_cmd-k)%QWC_RING];
  if(!e->valid || e->tick!=c->newest_cmd-k)break;
  q.cmd[k]=e->in; q.angle[k]=e->angle;
 }
 q.count=k;
 if(!k)return;
 n=qw_cmd_write(m->tx,sizeof(m->tx),&q);
 if(n)qwc_send(m->tx,n);
}
/* One client tick (9.2): usercmds stamped for (newest frame tick + lead),
 * the lead kept by the slack (3.3), each predicted, CMD sent. */
static void cmd(const game_input_t *in)
{
 qwc_t *c=qwc; int32_t s=b64_qw_call.state; uint32_t now=sys_time_us(),emit=1,k,est;
 game_input_t one=*in;
 ++c->ticks;
 b64_net_tick();   /* the transport's one receive poll of the tick */
 if(s==B64_QW_LOADING_MAP) {
  if(now-c->t_loading>=SEC_US) { uint8_t b=B64_QW_LOADING; qwc_send(&b,1); c->t_loading=now; }
  return;
 }
 if((s!=B64_QW_PLAYING && s!=B64_QW_INTERRUPTED) || !c->have_frame)return;
 qwc_decay();
 /* The sound listener, as local play's: the own body and its angle at the
  * tick's start (the thin game runs no tick that would set it; without
  * it every 3D voice took its gain from the map origin). */
 if(c->m->own>=0) {
  const spritetype *o=&sprite[c->m->own];
  eng_snd_listener(o->x,o->y,o->z,o->ang);
 }
 if(c->loss_hold) { --c->loss_hold; ++c->wide_ticks; }
 ++c->since_frame;
 est=c->frame_tick+c->since_frame;   /* the server's tick as estimated from the newest frame */
 if(!c->cmds_on) {
  c->cmds_on=1; c->next_cmd=c->frame_tick+3u; c->last_u=c->acked_newest=c->frame_tick; c->slack_cool=30;
 }
 /* The lead (3.3): slack (the newest usercmd tick the server holds minus
  * its tick) kept in 1..1+jitter. Late: extra usercmds from the same pad
  * sample, one per tick, until the deficit is made up; too far ahead (at
  * once when more than 2 over, else after 1 s): pad samples merged, one
  * tick at a time. Then a second for the server's answer to show. */
 if(c->slack_cool>0)--c->slack_cool;
 else if(c->slack<1 && c->slack>-32) { c->lead_extra=(uint8_t)(1-c->slack<16 ? 1-c->slack : 16); c->slack_cool=30; }
 else if(c->slack>c->delay+1) {
  if(c->slack>c->delay+3 || ++c->slack_high>=30) {
   int32_t over=c->slack-(c->delay+2)/2;   /* down to the middle of 1..1+jitter */
   c->lead_merge=(uint8_t)(over<1 ? 1 : over<31 ? over : 31); c->slack_high=0; c->slack_cool=30;
  }
 } else c->slack_high=0;
 {
  /* Bounds from the estimated server tick (the newest frame's plus the
   * ticks since): never behind it (skip to it), never past the server's
   * window (3.3: 16 ahead of its tick when the usercmd arrives, a round
   * trip after the estimate; dropped usercmds would read as late). */
  int32_t lead=(int32_t)(c->next_cmd-est);
  if(lead<1) { c->next_cmd=est+1u; c->lead_extra=0; }
  else if(lead>=(int32_t)c->rtt+B64_QW_CMD_AHEAD_MAX-4) { c->lead_extra=0; if(!c->lead_merge)c->lead_merge=1; }
 }
 if(c->lead_extra) { emit=2; --c->lead_extra; }
 else if(c->lead_merge) {
  if(!b64_qw_call.cmd_input) { if(c->merge_pending)merge(&c->merged,&one); else { c->merged=one; c->merge_pending=1; } }
  --c->lead_merge; emit=0;
 }
 if(emit && c->merge_pending) { merge(&c->merged,&one); one=c->merged; c->merge_pending=0; }
 for(k=0;k<emit;++k) {
  if(b64_qw_call.cmd_input)b64_qw_call.cmd_input(c->next_cmd,&one);
  predict(c->next_cmd,&one);
  c->m->ring[c->next_cmd++%QWC_RING].est=est;
  ++c->cmds_made;
 }
 if(c->newest_cmd)send_cmd();
 QWC_SND_PATH(QWC_SND_TICK,c->frame_tick+c->since_frame-(uint32_t)c->delay,0);
 game_net_client_tick(c->frame_tick+c->since_frame-(uint32_t)c->delay);
 QWC_SND_PATH(QWC_SND_OTHER,c->frame_tick,0);
}

/* ---- statistics (11.3) ---- */
static uint32_t err_pct(uint32_t pct)
{
 uint32_t n=0,k,seen=0,want;
 for(k=0;k<64u;++k)n+=qwc->err_hist[k];
 want=(n*pct+99u)/100u;
 for(k=0;k<64u && want;++k) if((seen+=qwc->err_hist[k])>=want)return (k+1u)*8u;
 return 0;
}
static void stats(b64_qw_client_stats_t *o)
{
 *o=qwc->st;
 o->pred_err_p50=err_pct(50); o->pred_err_p95=err_pct(95);
 o->render_delay_q16=qwc->delay<<16;
 if(o->slack_min==INT32_MAX)o->slack_min=o->slack_max=0;
}
static void report(void)
{
 b64_qw_client_stats_t s;
 status_words();   /* the end's figures stay in SC64 memory for bridge.py */
 stats(&s);
 log_printf("qw-client: end slot=%ld state=%s drop_reason=%s\n",(long)qwc->slot,
            state_names[b64_qw_call.state<0 ? 0 : b64_qw_call.state],b64_qw_call.drop[0] ? b64_qw_call.drop : "none");
#define U(f) (unsigned long)s.f
 /* one line in three pieces (a log call keeps at most B64_LOG_LINE_MAX bytes) */
 log_printf("qw-client-stats: frames_applied=%lu frames_late=%lu frames_lost=%lu bytes_down=%lu bytes_up=%lu bytes_down_max=%lu "
            "hash_checks=%lu hash_mismatches=%lu refreshes=%lu pred_ticks=%lu pred_exact=%lu pred_substituted=%lu ",
            U(frames_applied),U(frames_late),U(frames_lost),U(bytes_down),U(bytes_up),U(bytes_down_max),U(hash_checks),
            U(hash_mismatches),U(refreshes),U(pred_ticks),U(pred_exact),U(pred_substituted));
 log_printf("pred_snaps=%lu replays=%lu replays_skipped=%lu wide_ticks=%lu pred_err_p50=%lu pred_err_p95=%lu pred_err_max=%lu events=%lu events_stale=%lu "
            "reliable_applied=%lu reliable_peak=%lu slack_min=%ld slack_max=%ld render_delay_q16=%ld ",
            U(pred_snaps),U(replays),(unsigned long)qwc->replays_skipped,(unsigned long)qwc->wide_ticks,U(pred_err_p50),U(pred_err_p95),U(pred_err_max),U(events),U(events_stale),
            U(reliable_applied),U(reliable_peak),(long)s.slack_min,(long)s.slack_max,(long)s.render_delay_q16);
 log_printf("join_bytes=%lu join_resent=%lu join_us=%lu us_receive=%lu us_apply=%lu us_reconcile=%lu us_interp=%lu "
            "row_peak=%lu row_engine=%lu row_game=%lu ",
            U(join_bytes),U(join_resent),U(join_us),U(us_receive),U(us_apply),U(us_reconcile),U(us_interp),U(row_peak),
            U(row_engine),U(row_game));
 /* the means per call (receive: per loop pass; apply and reconcile: per applied frame; interpolation: per drawn frame) */
#define AVG(i) (unsigned long)(qwc->us_n[i] ? qwc->us_sum[i]/qwc->us_n[i] : 0u)
 log_printf("us_receive_avg=%lu us_apply_avg=%lu us_reconcile_avg=%lu us_interp_avg=%lu\n",AVG(0),AVG(1),AVG(2),AVG(3));
#undef AVG
#undef U
 log_printf("qw-client-held: usercmds=%lu\n",(unsigned long)qwc->held);
 /* the link check (test/run/net.sh): usercmds made, the newest, and the
  * newest a frame acknowledged as this client's own (U not substituted) */
 log_printf("qw-client-cmds: made=%lu newest=%lu acked_newest=%lu\n",(unsigned long)qwc->cmds_made,
            (unsigned long)qwc->newest_cmd,(unsigned long)qwc->acked_newest);
 b64_net_report();   /* the link's and the transport's counters */
 log_flush();
}

/* ---- leaving (9.5) ---- */
static void stop(void)
{
 uint8_t b=B64_QW_BYE;
 qwc_send(&b,1); qwc_send(&b,1); qwc_send(&b,1);
 give_back_arena();
 log_printf("qw-client: bye\n");
 qwc_set_state(B64_QW_IDLE);
}
static void local(void)
{
 /* The link's state lives in the row: closed (the BYEs flushed) before
  * the row is reused. */
 if(qwc && qwc->own_link)b64_net_close();
 give_back_arena();
 qwc=NULL;
#ifdef B64_HOST
 b64_snd_observe=NULL;
#endif
 b64_mem_reset(B64_MEM_state);
 /* the resident caller then switches the game back (net.c b64_qw_local) */
 b64_qw_call.on=0; b64_qw_call.thin=0; b64_qw_call.load=0; b64_qw_call.player=-1; b64_qw_call.state=B64_QW_IDLE;
 b64_qw_call.list=NULL;
 b64_qw_online=0;
}

uint32_t b64_qw_unit(uint32_t op)
{
 b64_qw_call_t *a=&b64_qw_call;
 uint32_t r=0;
 if((op>>24)!=QWC_OP_START && (op>>24)!=QWC_OP_LOCAL && !qwc)sys_error("qw: client operation %lu before start",(unsigned long)(op>>24));
 switch(op>>24) {
 case QWC_OP_START: r=(uint32_t)start(a->ptr); break;
 case QWC_OP_RECEIVE: r=receive(); break;
 case QWC_OP_CMD: cmd(a->ptr); break;
 case QWC_OP_VIEW: qwc_view(a->ptr); break;
 case QWC_OP_PRESENT_BEGIN: qwc_present_begin(a->value); break;
 case QWC_OP_PRESENT_END: qwc_present_end(); break;
 case QWC_OP_VIEW_SPRITES: qwc_view_sprites(a->ptr,a->value); break;
 case QWC_OP_STOP: stop(); break;
 case QWC_OP_STATS: stats(a->ptr); break;
 case QWC_OP_REPORT: report(); break;
 case QWC_OP_MAPPED: r=mapped(a->ptr); break;
 case QWC_OP_JOIN: join(); break;
 case QWC_OP_LOCAL: local(); break;
 case QWC_OP_LIST: list_request(); break;
 case QWC_OP_CONNECT: connect_to((uint32_t)a->value); break;
 default: sys_error("qw: client operation %lu",(unsigned long)(op>>24));
 }
 return r;
}
