/* SPDX-License-Identifier: MIT */
/* Host loopback test of the QW client (engine/net/qw_client*.c) on a
 * synthetic world, no game data and no server process: this program plays
 * a minimal server with qw.h's writer (a model of the client per field, no
 * loss, every frame hashed) and stubs the link, the pools, the tile arena
 * and the game's online calls. It runs the whole join (SERVERINFO, the map's
 * net part and B0 CRC, JOIN, fragments in and out of order, JOIN_ACK, the
 * save codec's decode between unit calls, install, READY) and 240 frames of
 * sector, wall and sprite changes (moves, sector and status changes with
 * entry keys, removes, places, extras, records, events, reliable events),
 * duplicate and late frames, the usercmd stream, prediction with one outside
 * push (replay, smoothing), exact frames that keep the predicted chain (no
 * replay; a forced replay gives the same chain; an own sprite field the
 * prediction did not make, and the push, replay), the desync fault (negative
 * control), and checks the client's tables, chain order and world hash
 * against the server's. `make qwc-loop` (part of `make unit`). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/net/qw_client.h"
#include "engine/net/link.h"
#include "engine/res/packint.h"
#include "engine/save/call.h"
#include "engine/world/test/support.h"
#include "b64/mem.h"
#include "b64/snd.h"
#include "engine/snd/snd_sys.h"
#include "b64/tiles.h"
#include "engine/core/log.h"

static unsigned fails, checks;
#define CHECK(c) do { ++checks; if(!(c)) { ++fails; printf("qwc-loop: FAIL line %d: %s\n",__LINE__,#c); } } while(0)
static uint32_t rng=777u;
static uint32_t rnd(void) { rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng; }

/* ---- stubs: clock, log, link, pools, tile arena, pack, sound, messages ---- */
static uint32_t now_us=1000u;
uint32_t sys_time_us(void) { return now_us; }
static int verbose;
static char last_line[256];
void log_printf(const char *fmt, ...)
{
 va_list a; va_start(a,fmt); vsnprintf(last_line,sizeof(last_line),fmt,a); va_end(a);
 if(verbose)fputs(last_line,stdout);
}
void log_flush(void) { }
uint8_t b64_net_on, b64_qw_online;
b64_qw_call_t b64_qw_call;
save_call_t save_call;
#define QMAX 256
typedef struct { uint8_t b[B64_NET_MSG_MAX]; uint32_t n; } msg_t;
static msg_t up[QMAX], down[QMAX]; static uint32_t nup, ndown, down_at;
int b64_net_open(void *arena, uint32_t bytes) { (void)arena; (void)bytes; b64_net_on=1; return 0; }
static int net_ticks;
void b64_net_tick(void) { ++net_ticks; }
const b64_net_stats_t *b64_net_stats(void) { return NULL; }
void sys_net_status(const uint32_t *words, uint32_t count) { (void)words; (void)count; }
void sys_snd_counters(uint32_t out[4]) { out[0]=out[1]=out[2]=out[3]=0; }
void b64_net_report(void) { }
void b64_net_close(void) { b64_net_on=0; }
int b64_net_send(const void *m, uint32_t n)
{ if(nup>=QMAX || n>B64_NET_MSG_MAX)return -1; memcpy(up[nup].b,m,n); up[nup++].n=n; return 0; }
uint32_t b64_net_recv(void *out, uint32_t cap)
{
 msg_t *m;
 if(down_at>=ndown) { ndown=down_at=0; return 0; }
 m=&down[down_at++];
 if(m->n>cap)return 0;
 memcpy(out,m->b,m->n); return m->n;
}
static void push(const uint8_t *b, uint32_t n) { if(ndown<QMAX) { memcpy(down[ndown].b,b,n); down[ndown++].n=n; } }
static uint8_t state_row[262144] __attribute__((aligned(16)));
static uint32_t state_used, state_peak;
void *b64_mem_alloc(int pool, uint32_t bytes)
{
 uint32_t at=(state_used+15u)&~15u;
 if(pool!=B64_MEM_state || at+bytes>sizeof(state_row)) { printf("qwc-loop: pool overflow %lu\n",(unsigned long)bytes); exit(1); }
 state_used=at+bytes; if(state_used>state_peak)state_peak=state_used;
 return state_row+at;
}
void b64_mem_reset(int pool) { if(pool==B64_MEM_state)state_used=0; }
void b64_mem_stats(int pool, b64_mem_stats_t *out) { memset(out,0,sizeof(*out)); if(pool==B64_MEM_state)out->used=state_used; }
static uint8_t arena[1u<<20] __attribute__((aligned(16)));
static int borrowed, borrows;
uint8_t *b64_tiles_borrow(uint32_t *bytes)
{ if(borrowed) { printf("qwc-loop: arena borrowed twice\n"); exit(1); } borrowed=1; ++borrows; *bytes=sizeof(arena); return arena; }
void b64_tiles_return(void) { if(!borrowed) { printf("qwc-loop: arena returned unborrowed\n"); exit(1); } borrowed=0; }
static uint8_t table_bytes[B64_FILE_HEADER+3u*B64_FILE_ENTRY]={'B','6','4','P',1,2,3};
static b64_filetable_t table={table_bytes,3,4096};
b64_filetable_t *pack_table(void) { return &table; }
void b64_overlay_unmount(void) { }
uint32_t b64_crc32(uint32_t crc, const uint8_t *p, uint32_t n) { return Bcrc32(p,(int)n,crc); }
static int snd_plays, snd_moves, ambients, msgs, names, music, listeners;
int eng_snd_play(int32_t sfx, uint32_t owner, int32_t x, int32_t y, int32_t z, int32_t v, int32_t p, uint32_t f)
{
 (void)owner; (void)y; (void)z; (void)v; (void)p; (void)f; CHECK(x==sfx*16); ++snd_plays;
 if(sfx==10)CHECK(msgs==1);   /* frame 10 carries both: its reliable events first (net-qw.md 9.3 step 6) */
 return 0;
}
void (*b64_snd_observe)(int32_t, int32_t, uint32_t, uint32_t, int32_t, int32_t);
int b64_snd_looping(uint32_t owner, int32_t sfx) { (void)owner; (void)sfx; return 0; }
void eng_snd_move(uint32_t owner, int32_t x, int32_t y, int32_t z) { (void)owner; (void)x; (void)y; (void)z; ++snd_moves; }
void eng_snd_listener(int32_t x, int32_t y, int32_t z, int32_t a) { (void)x; (void)y; (void)z; (void)a; ++listeners; }
void eng_snd_set_volume(uint32_t owner, int32_t v) { (void)owner; (void)v; }
void eng_snd_stop(uint32_t owner) { (void)owner; }
void eng_snd_end_loop(uint32_t owner) { (void)owner; }
void eng_snd_stop_all(void) { }
int eng_snd_ambient(int32_t sfx, int32_t x, int32_t y, int32_t z, int32_t n, int32_t f, int32_t v)
{ (void)x; (void)y; (void)z; (void)n; (void)f; (void)v; CHECK(sfx==50+ambients); ++ambients; return 0; }
void eng_snd_ambient_clear(void) { ambients=0; }
void eng_snd_music(int32_t track, int32_t loop) { CHECK(track==4 && loop==1); ++music; }
void eng_music_play(int32_t e, int32_t l) { (void)e; (void)l; }
void eng_music_stop(void) { }
void eng_msg(const char *t, int32_t pal, int32_t pri) { (void)t; (void)pal; (void)pri; }
void eng_msg_to(int32_t player, const char *t, int32_t pal, int32_t pri)
{ CHECK(player==-1 && !strcmp(t,"HELLO") && pal==3 && pri==7); ++msgs; }

/* ---- stubs: the game's online calls (a toy game: the move record is the
 * own sprite's x; prediction adds the usercmd's forward to it) ---- */
#define P 40
#define OWN 3
static const game_net_layout_t layout={16,8,12,4,12,0,0,(1u<<18)|(1u<<19),0,0,0};
static uint8_t cl_sprx[P][4], cl_secx[64][12], cl_hud[8], cl_global[12];
static int thin_starts, unviews;
void game_set_mode(int32_t mode) { (void)mode; }
void game_net_layout(game_net_layout_t *out) { *out=layout; }
static void put32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
uint32_t game_net_move_record(int32_t pl, uint8_t *out)
{ (void)pl; memset(out,0,layout.move_bytes); put32(out,(uint32_t)sprite[OWN].x); return layout.move_bytes; }
uint32_t game_net_hud_record(int32_t pl, uint8_t *out) { (void)pl; memcpy(out,cl_hud,8); return 8; }
uint32_t game_net_global_record(uint8_t *out) { memcpy(out,cl_global,12); return 12; }
void game_net_sprite_extra(int32_t i, uint8_t *out) { memcpy(out,cl_sprx[i],4); }
void game_net_sector_extra(int32_t i, uint8_t *out) { memcpy(out,cl_secx[i],12); }
void game_net_wall_extra(int32_t i, uint8_t *out) { (void)i; (void)out; }
void game_net_set_sprite_extra(int32_t i, const uint8_t *b) { memcpy(cl_sprx[i],b,4); }
void game_net_set_sector_extra(int32_t i, const uint8_t *b) { memcpy(cl_secx[i],b,12); }
void game_net_set_wall_extra(int32_t i, const uint8_t *b) { (void)i; (void)b; }
void game_net_set_move_record(int32_t pl, const uint8_t *b) { (void)pl; (void)b; }
void game_net_set_hud_record(int32_t pl, const uint8_t *b) { (void)pl; memcpy(cl_hud,b,8); }
void game_net_set_global_record(const uint8_t *b) { memcpy(cl_global,b,12); }
int32_t game_net_player_sprite(int32_t pl) { (void)pl; return OWN; }
int32_t game_net_player_angle(int32_t pl) { (void)pl; return 0; }
int32_t game_net_player_alive(int32_t pl) { (void)pl; return 1; }
void game_net_thin_map_start(const game_map_t *m, const game_match_t *mt, int32_t pl)
{ (void)m; (void)mt; CHECK(pl==1); (void)b64_mem_alloc(B64_MEM_state,1000); ++thin_starts; }
void game_net_predict(int32_t pl, const game_input_t *cmd, int32_t first) { (void)pl; (void)first; sprite[OWN].x+=cmd->forward; }
void game_net_unview(void) { ++unviews; }
void game_net_event(const void *b, uint32_t n) { CHECK(n==18 && ((const uint8_t *)b)[0]==GAME_NET_EV_NAME); ++names; }
static uint32_t client_ticks;
void game_net_client_tick(uint32_t t) { (void)t; ++client_ticks; }
void game_view(int32_t pl, int32_t layout_, game_view_t *out)
{ (void)pl; (void)layout_; memset(out,0,sizeof(*out)); out->x=sprite[OWN].x; out->z=sprite[OWN].z; }

/* ---- the world: 6 sectors in a row, 4 walls each ---- */
#define NS 6
#define NW 24
static void build_world(void)
{
 int32_t s,k,i;
 tw_world_new(NS,NW,0,P,4,TW_MINLINES);
 for(s=0;s<NS;++s) {
  sector[s].wallptr=(int16_t)(4*s); sector[s].wallnum=4;
  sector[s].ceilingz=-16384; sector[s].floorz=8192+s*256;
  for(k=0;k<4;++k) {
   walltype *w=&wall[4*s+k];
   w->x=s*1024+((k==1 || k==2) ? 1024 : 0); w->y=(k>=2) ? 1024 : 0;
   w->point2=(int16_t)(4*s+(k+1)%4); w->nextwall=w->nextsector=-1;
  }
  if(s>0) { wall[4*s+3].nextsector=(int16_t)(s-1); wall[4*(s-1)+1].nextsector=(int16_t)s; }
 }
 for(i=0;i<20;++i) {
  sprite[i].sectnum=(int16_t)(i%NS); sprite[i].statnum=(int16_t)(i%3);
  sprite[i].x=(i%NS)*1024+100+i*7; sprite[i].y=500; sprite[i].z=4096; sprite[i].picnum=(int16_t)(100+i);
  sprite[i].ang=(int16_t)(i*90); sprite[i].xrepeat=sprite[i].yrepeat=64; sprite[i].cstat=1;
 }
 tw_world_rebind(20);
}

/* ---- the server's world and its model of the client ---- */
static sectortype srv_sec[NS], mod_sec[NS];
static walltype srv_wall[NW+1], mod_wall[NW+1];
static spritetype srv_spr[P], mod_spr[P];
static uint8_t srv_present[(P+7)/8], mod_present[(P+7)/8];
static uint32_t srv_keys[P], next_key=P;
static uint8_t srv_sprx[P][4], mod_sprx[P][4], srv_secx[NS][12], mod_secx[NS][12];
static uint8_t srv_move[16], mod_move[16], srv_hud[8], mod_hud[8], srv_global[12], mod_global[12];
static game_input_t cmds[4096]; static uint8_t have_cmd[4096];
static int pbit(const uint8_t *b, int i) { return b[i>>3]>>(i&7)&1; }
static void pset(uint8_t *b, int i, int on) { if(on)b[i>>3]|=(uint8_t)(1u<<(i&7)); else b[i>>3]&=(uint8_t)~(1u<<(i&7)); }
/* tables of the bound world <-> the server's */
static sectortype *cl_sec; static walltype *cl_wall; static spritetype *cl_spr;
static void bind_server(void) { cl_sec=sector; cl_wall=wall; cl_spr=sprite; sector=srv_sec; wall=srv_wall; sprite=srv_spr; }
static void bind_client(void) { sector=cl_sec; wall=cl_wall; sprite=cl_spr; }
static uint32_t server_hash(void)
{
 uint32_t h; bind_server();
 h=qw_world_hash(P,srv_present,srv_keys,qw_excl_fields(layout.excl_sprite),-1,NULL);
 bind_client(); return h;
}
static void image_of(qw_image_t *im, sectortype *s, walltype *w, spritetype *p, uint8_t *present, uint32_t *keys, int extras)
{
 memset(im,0,sizeof(*im));
 im->sectors=s; im->walls=w; im->sprites=p; im->numsectors=NS; im->numwalls=NW; im->spritepool=P;
 im->present=present; im->keys=keys; im->e_sec=12; im->e_spr=4; im->e_wall=0;
 if(extras) { im->sector_extra=&srv_secx[0][0]; im->sprite_extra=&srv_sprx[0][0]; }
}
static uint32_t b0_crc;
static uint8_t b0_present[(P+7)/8]; static uint32_t b0_keys[P];
static sectortype b0_sec[NS]; static walltype b0_wall[NW+1]; static spritetype b0_spr[P];
static uint32_t b0(void)
{
 static uint8_t img[65536]; qw_image_t im; uint32_t n; int i;
 memcpy(b0_sec,sector,sizeof(b0_sec)); memcpy(b0_wall,wall,sizeof(b0_wall)); memcpy(b0_spr,sprite,sizeof(b0_spr));
 for(i=0;i<P;++i) { b0_keys[i]=(uint32_t)i; pset(b0_present,i,sprite[i].statnum!=MAXSTATUS); }
 image_of(&im,b0_sec,b0_wall,b0_spr,b0_present,b0_keys,0);
 n=qw_image_bytes(&im); memset(img,0,n); qw_image_xor(img,&im);
 return Bcrc32(img,(int)n,0);
}

/* The server's own lists are not kept: keys give the chain order. */
static void srv_move_sector(int i, int s)
{ if(srv_spr[i].sectnum!=s || srv_spr[i].statnum==MAXSTATUS) { srv_spr[i].sectnum=(int16_t)s; srv_keys[i]=next_key++; } }

/* One frame: every dirty field (against the model), the records, events,
 * reliable events, the hash; the model then equals the server (no loss). */
static uint16_t frame_no=100;
static uint32_t rel_seq=1000, ev_seq=50;
static uint32_t build_frame(uint8_t *out, uint32_t tick, uint32_t cmd_tick, int subst, int with_rel)
{
 static uint8_t boxes_mem[256]; qw_boxes_t boxes; qw_ctx_t ctx={&boxes,&layout}; qw_fw_t f; qw_frame_t h;
 qw_item_t it; uint32_t excl=qw_excl_fields(layout.excl_sprite),n,mask[2],k; int i; unsigned fl;
 bind_server(); sector=b0_sec; wall=b0_wall; qw_boxes_build(&boxes,boxes_mem); bind_client(); bind_server();
 memset(&h,0,sizeof(h));
 h.frame=frame_no++; h.tick=tick; h.cmd_tick=cmd_tick; h.substituted=(uint32_t)subst; h.slack=2; h.rel_up_ack=1;
 h.flags=QW_FF_HASH|QW_FF_MOVE|QW_FF_HUD|QW_FF_GLOBAL; h.key_base=next_key;
 qw_frame_begin(&f,out,B64_NET_MSG_MAX,&ctx,&h);
 /* sectors */
 for(i=0,n=0;i<NS;++i) {
  memset(&it,0,sizeof(it)); it.index=i;
  for(fl=0;fl<QW_S_COUNT;++fl)if(qw_sector_field(&srv_sec[i],fl)!=qw_sector_field(&mod_sec[i],fl)) { it.fields|=1u<<fl; it.v[fl]=qw_sector_field(&srv_sec[i],fl); }
  for(k=0;k<12u;++k)if(srv_secx[i][k]!=mod_secx[i][k]) { it.xmask|=1u<<k; it.x[k]=srv_secx[i][k]; }
  if(!it.fields && !it.xmask)continue;
  if(!n++)qw_section(&f,QW_SEC_SECTORS);
  qw_put_sector(&f,&it);
 }
 for(i=0,n=0;i<NW;++i) {
  memset(&it,0,sizeof(it)); it.index=i;
  for(fl=0;fl<QW_W_COUNT;++fl)if(qw_wall_field(&srv_wall[i],fl)!=qw_wall_field(&mod_wall[i],fl)) { it.fields|=1u<<fl; it.v[fl]=qw_wall_field(&srv_wall[i],fl); }
  if(!it.fields)continue;
  if(!n++)qw_section(&f,QW_SEC_WALLS);
  qw_put_wall(&f,&it);
 }
 for(i=0,n=0;i<P;++i)if(pbit(mod_present,i) && !pbit(srv_present,i)) { if(!n++)qw_section(&f,QW_SEC_REMOVES); qw_put_remove(&f,i); }
 for(i=0,n=0;i<P;++i) {
  if(!pbit(srv_present,i))continue;
  memset(&it,0,sizeof(it)); it.index=i; it.key=srv_keys[i];
  if(!pbit(mod_present,i)) {
   it.op=QW_OP_PLACE; it.fields=QW_P_ALL&~excl; it.xmask=15u;
   for(fl=0;fl<QW_P_COUNT;++fl)it.v[fl]=qw_sprite_field(&srv_spr[i],fl);
   memcpy(it.x,srv_sprx[i],4);
  } else {
   for(fl=0;fl<QW_P_COUNT;++fl)
    if(!(excl>>fl&1u) && qw_sprite_field(&srv_spr[i],fl)!=qw_sprite_field(&mod_spr[i],fl)) { it.fields|=1u<<fl; it.v[fl]=qw_sprite_field(&srv_spr[i],fl); }
   for(k=0;k<4u;++k)if(srv_sprx[i][k]!=mod_sprx[i][k]) { it.xmask|=1u<<k; it.x[k]=srv_sprx[i][k]; }
   if(!it.fields && !it.xmask)continue;
   if(it.fields>>QW_P_SECTNUM&1u)it.v[QW_P_SECTNUM]=srv_spr[i].sectnum;
  }
  if(!n++)qw_section(&f,QW_SEC_SPRITES);
  qw_put_sprite(&f,&it,srv_spr[i].sectnum);
 }
 qw_section(&f,QW_SEC_RECORDS);
 mask[0]=mask[1]=0; for(k=0;k<3u;++k)if(memcmp(srv_global+4*k,mod_global+4*k,4))mask[0]|=1u<<k;
 qw_put_record(&f,srv_global,12,mask);
 mask[0]=0; for(k=0;k<4u;++k)if(memcmp(srv_move+4*k,mod_move+4*k,4))mask[0]|=1u<<k;
 qw_put_record(&f,srv_move,16,mask);
 mask[0]=0; for(k=0;k<2u;++k)if(memcmp(srv_hud+4*k,mod_hud+4*k,4))mask[0]|=1u<<k;
 qw_put_record(&f,srv_hud,8,mask);
 if(!(tick%10u)) {
  qw_event_t e; memset(&e,0,sizeof(e));
  qw_section(&f,QW_SEC_EVENTS);
  e.seq=ev_seq++; e.type=QW_EV_SND; e.sfx=(int32_t)tick; e.x=(int32_t)tick; e.owner=9; qw_put_event(&f,&e);
  e.seq=ev_seq++; e.type=QW_EV_SNDMOVE; e.owner=9; qw_put_event(&f,&e);
 }
 if(with_rel) {
  qw_rel_t r; memset(&r,0,sizeof(r));
  qw_section(&f,QW_SEC_RELIABLE);
  r.seq=rel_seq; r.type=QW_REL_NAME; r.bytes=18; r.data[0]=GAME_NET_EV_NAME; r.data[1]=2; memcpy(r.data+2,"bob",3);
  qw_put_reliable(&f,&r);
  r.seq=rel_seq+1u; r.type=QW_REL_MSG; r.data[0]=0xff; put32(r.data+1,3); put32(r.data+5,7); memcpy(r.data+9,"HELLO",5); r.bytes=14;
  qw_put_reliable(&f,&r);
 }
 h.hash=0;
 bind_client();
 h.hash=server_hash();
 n=qw_frame_finish(&f,&h);
 CHECK(n>0);
 /* the model is the server now */
 memcpy(mod_sec,srv_sec,sizeof(mod_sec)); memcpy(mod_wall,srv_wall,sizeof(mod_wall));
 for(i=0;i<P;++i)if(pbit(srv_present,i))mod_spr[i]=srv_spr[i];
 memcpy(mod_present,srv_present,sizeof(mod_present)); memcpy(mod_sprx,srv_sprx,sizeof(mod_sprx));
 memcpy(mod_secx,srv_secx,sizeof(mod_secx));
 memcpy(mod_move,srv_move,16); memcpy(mod_hud,srv_hud,8); memcpy(mod_global,srv_global,12);
 return n;
}
static uint32_t client_op(int op, void *ptr) { b64_qw_call.ptr=ptr; return b64_qw_unit((uint32_t)op<<24); }
static void client_receive(void)
{
 while(client_op(QWC_OP_RECEIVE,NULL)==QWC_REQ_DECODE)
  save_call.result=codec_decode(save_call.src,save_call.bytes,save_call.dst,save_call.capacity);
}
static int same_sprite(const spritetype *a, const spritetype *b)
{
 unsigned f;
 for(f=0;f<QW_P_COUNT;++f)if(qw_sprite_field(a,f)!=qw_sprite_field(b,f))return 0;
 return 1;
}
/* The ring's predictions after U equal the saved ones (position, sprite, move record). */
static int same_chain(const qwc_ring_t *ring, const uint8_t *moves, uint32_t u)
{
 const qwc_map_t *m=qwc->m; uint32_t t,k,n=0;
 for(t=u+1u;(int32_t)(qwc->newest_cmd-t)>=0;++t,++n) {
  k=t%QWC_RING;
  if(!m->ring[k].valid || m->ring[k].tick!=t || !same_sprite(&m->ring[k].spr,&ring[k].spr) ||
     memcmp(m->ring_move+k*layout.move_bytes,moves+k*layout.move_bytes,layout.move_bytes))return 0;
 }
 return n>0;
}
/* the server takes the client's CMDs */
static int refresh_seen;
static void server_read_up(void)
{
 uint32_t k,j; qw_cmd_t c;
 for(k=0;k<nup;++k) {
  if(up[k].b[0]!=B64_QW_CMD || qw_cmd_read(up[k].b,up[k].n,&c))continue;
  /* a refresh: every sprite is dirty (placed again) */
  if(c.flags&QW_CF_REFRESH) { refresh_seen=1; memset(mod_present,0,sizeof(mod_present)); }
  for(j=0;j<c.count;++j) { uint32_t t=c.tick-j; if(t<4096u && !have_cmd[t]) { have_cmd[t]=1; cmds[t]=c.cmd[j]; } }
 }
 nup=0;
}
/* every networked field of present slots, chain order by key */
static void compare_tables(int records)
{
 int i,s; uint32_t excl=qw_excl_fields(layout.excl_sprite); unsigned fl; int bad=0;
 static int told;
 for(i=0;i<NS;++i)for(fl=0;fl<QW_S_COUNT;++fl)bad|=(qw_sector_field(&sector[i],fl)!=qw_sector_field(&srv_sec[i],fl))<<0;
 for(i=0;i<NW;++i)for(fl=0;fl<QW_W_COUNT;++fl)bad|=(qw_wall_field(&wall[i],fl)!=qw_wall_field(&srv_wall[i],fl))<<1;
 for(i=0;i<P;++i) {
  if(pbit(srv_present,i)!=build_net_present((int16_t)i)) { bad|=4; if(!told)printf("present %d\n",i); }
  if(!pbit(srv_present,i) || i==OWN)continue;
  for(fl=0;fl<QW_P_COUNT;++fl)if(!(excl>>fl&1u) && qw_sprite_field(&sprite[i],fl)!=qw_sprite_field(&srv_spr[i],fl)) {
   bad|=8; if(!told)printf("sprite %d field %u %ld %ld\n",i,fl,(long)qw_sprite_field(&sprite[i],fl),(long)qw_sprite_field(&srv_spr[i],fl));
  }
  bad|=(memcmp(cl_sprx[i],srv_sprx[i],4)!=0)<<4;
 }
 for(s=0;s<NS;++s) {
  int32_t last=-1;
  for(i=headspritesect[s];i>=0;i=nextspritesect[i]) {
   bad|=(!pbit(srv_present,i) || (i!=OWN && srv_spr[i].sectnum!=s))<<5;
   if(i!=OWN) { bad|=((int64_t)srv_keys[i]<last)<<6; last=(int32_t)srv_keys[i]; }
  }
 }
 bad|=(memcmp(cl_secx,srv_secx,sizeof(srv_secx))!=0)<<7;
 if(records)bad|=(memcmp(cl_hud,srv_hud,8)!=0)<<8 | (memcmp(cl_global,srv_global,12)!=0)<<9;
 if(bad && !told) {
  told=1; printf("qwc-loop: tables differ, mask %x\n",bad);
  for(s=0;s<NS;++s) { printf(" sector %d:",s); for(i=headspritesect[s];i>=0;i=nextspritesect[i])printf(" %d/%lu",i,(unsigned long)srv_keys[i]); printf("\n"); }
 }
 CHECK(!bad);
}
static void mutate(uint32_t t)
{
 int i=1+(int)(rnd()%19u),k;   /* not slot 0: the desync fault's sprite */
 if(i==OWN)i=4;
 if(pbit(srv_present,i)) { srv_spr[i].x+=(int32_t)(rnd()%64u)-32; srv_spr[i].ang=(int16_t)((srv_spr[i].ang+5)&2047); srv_spr[i].zvel=(int16_t)t; }
 if(!(t%3u))srv_sec[2].floorz+=64;
 if(!(t%5u)) { srv_wall[2].x+=8; srv_wall[3].x+=8; }
 if(!(t%7u)) { k=5+(int)(rnd()%10u); if(pbit(srv_present,k))srv_move_sector(k,(int)(rnd()%NS)); }
 if(!(t%9u)) { k=5+(int)(rnd()%10u); if(pbit(srv_present,k))srv_spr[k].statnum=(int16_t)((srv_spr[k].statnum+1)%5); }
 if(!(t%11u)) { k=10+(int)(rnd()%10u); pset(srv_present,k,0); srv_spr[k].statnum=MAXSTATUS; }
 if(!(t%13u)) {
  for(k=20;k<P && pbit(srv_present,k);++k) { }
  if(k<P) {
   memset(&srv_spr[k],0,sizeof(srv_spr[k]));
   srv_spr[k].x=2048+(int32_t)t; srv_spr[k].y=300; srv_spr[k].statnum=1; srv_spr[k].picnum=7; srv_spr[k].xrepeat=32;
   srv_move_sector(k,2); pset(srv_present,k,1); srv_sprx[k][1]=(uint8_t)t;
  }
 }
 if(!(t%4u))srv_secx[1][3]=(uint8_t)t;
 if(!(t%6u))put32(srv_hud,t);
 if(!(t%8u))put32(srv_global+8,t*3u);
 if(t==150u)srv_spr[25].x+=5000;   /* a jump (no-lerp) of an absent or present slot */
}

int main(int argc, char **argv)
{
 uint8_t msg[B64_NET_MSG_MAX], *enc; static uint8_t img[65536], work[B64_SAVE_CODEC_WORK] __attribute__((aligned(16)));
 qw_info_t info; qw_image_t im; b64_qw_join_t join; b64_qw_client_stats_t st; game_map_t map;
 uint32_t n,k,t,total,frags,u_push=0; int32_t enc_n; uint32_t hash_ok_before;
 verbose=argc>1 && argv[1][0]=='-';
 tw_tables_generate();
 build_world();
 b0_crc=b0();
 /* the server: the map start changed the world (moves, deletes, new sprites) */
 memcpy(srv_sec,sector,sizeof(srv_sec)); memcpy(srv_wall,wall,sizeof(srv_wall)); memcpy(srv_spr,sprite,sizeof(srv_spr));
 for(k=0;k<P;++k) { srv_keys[k]=k; pset(srv_present,(int)k,sprite[k].statnum!=MAXSTATUS); }
 srv_spr[2].x+=77; srv_spr[8].statnum=MAXSTATUS; pset(srv_present,8,0);
 srv_move_sector(9,4); srv_move_sector(4,4);   /* 9 then 4 enter sector 4 after its own sprites */
 srv_spr[22]=srv_spr[1]; srv_spr[22].x+=300; srv_keys[22]=next_key++; pset(srv_present,22,1);
 srv_sec[3].floorz-=1024; srv_wall[9].x+=16; srv_secx[0][0]=9; srv_sprx[5][2]=4;
 put32(srv_move,(uint32_t)srv_spr[OWN].x); put32(srv_hud,0x11); put32(srv_global,0x22);
 /* the client starts */
 memset(&join,0,sizeof(join)); strcpy(join.name,"alice"); join.rate=1;
 CHECK(client_op(QWC_OP_START,&join)==0 && b64_qw_call.state==B64_QW_IDLE && b64_qw_call.on && b64_qw_call.thin);
 /* SERVERINFO with the wrong content first: nothing (it is dropped) is not tested; the right one */
 memset(&info,0,sizeof(info));
 info.protocol=B64_QW_PROTOCOL; info.content=b64_crc32(0,table_bytes,sizeof(table_bytes)); info.slot=1; info.rate=1;
 info.b0_crc=b0_crc; info.spritepool=P; info.match.mode=GAME_MODE_BLOODBATH; info.match.players=4; strcpy(info.map,"synth");
 info.layout=layout;
 n=qw_info_write(msg,sizeof(msg),&info); push(msg,n);
 client_receive();
 CHECK(b64_qw_call.state==B64_QW_LOADING_MAP && b64_qw_call.load && !strcmp(b64_qw_call.map,"synth") && b64_qw_call.player==1);
 CHECK(nup==1 && up[0].b[0]==B64_QW_LOADING); nup=0;
 b64_qw_call.load=0;
 memset(&map,0,sizeof(map)); strcpy(map.name,"synth");
 /* as net.c b64_qw_thin_start: the net part, the game's calls through the handed-out pointers, JOIN */
 CHECK(client_op(QWC_OP_MAPPED,&map)==1 && b64_qw_call.set_mode==game_set_mode && b64_qw_call.thin_start==game_net_thin_map_start);
 b64_qw_call.set_mode(GAME_RUN_THIN);
 b64_qw_call.thin_start(&map,b64_qw_call.match,b64_qw_call.player);
 client_op(QWC_OP_JOIN,NULL);
 CHECK(b64_qw_call.state==B64_QW_JOINING && thin_starts==1 && !borrowed && borrows==1);
 { qw_join_t j; CHECK(nup==1 && !qw_join_read(up[0].b,up[0].n,&j) && j.base==0 && j.base_crc==b0_crc && j.reach==B64_QW_REACH_N64); }
 nup=0;
 /* JOIN_DATA: the server's image xor B0, coded; fragments 1.. first, 0 last */
 image_of(&im,srv_sec,srv_wall,srv_spr,srv_present,srv_keys,1);
 {
  qw_engine_t e; memset(&e,0,sizeof(e)); e.ambients=2; e.ambient[0][0]=50; e.ambient[1][0]=51; e.snd_track=4; e.snd_loop=1;
  im.engine=&e;
  n=qw_image_bytes(&im); memset(img,0,n); qw_image_xor(img,&im);
 }
 image_of(&im,b0_sec,b0_wall,b0_spr,b0_present,b0_keys,0); qw_image_xor(img,&im);
 { static uint8_t encbuf[65536]; enc=encbuf; }
 enc_n=codec_encode(img,n,enc,65536u,work);
 CHECK(enc_n>0);
 total=(uint32_t)enc_n; frags=(total+B64_QW_JOIN_FRAG-1u)/B64_QW_JOIN_FRAG;
 for(k=frags;k-->0;) {
  qw_jdata_t d; d.id=77; d.offset=k*B64_QW_JOIN_FRAG; d.total=total; d.crc=Bcrc32(enc,(int)total,0);
  d.bytes=total-d.offset<B64_QW_JOIN_FRAG ? total-d.offset : B64_QW_JOIN_FRAG; d.data=enc+d.offset;
  n=qw_jdata_write(msg,&d); push(msg,n); if(k==frags-1u)push(msg,n);   /* one duplicate */
 }
 client_receive();
 CHECK(!borrowed);
 {
  uint32_t ready=0,jack=0,id=0; qw_jack_t a;
  for(k=0;k<nup;++k) {
   if(!qw_ready_read(up[k].b,up[k].n,&id) && id==77)++ready;
   if(!qw_jack_read(up[k].b,up[k].n,&a))++jack;
  }
  CHECK(ready==1 && jack>=1);
 }
 nup=0;
 CHECK(ambients==2 && music==1);
 /* installed: the tables, keys, present bits, extras equal the server's */
 compare_tables(0);   /* the records come with the frames */
 { qwc_map_t *m=qwc->m; CHECK(qw_world_hash(P,m->present,m->keys,qw_excl_fields(layout.excl_sprite),-1,NULL)==server_hash()); }
 CHECK(qwc->st.join_bytes==total && qwc->st.row_engine>0 && qwc->st.row_game>=1000u);
 /* frames: the first one makes the client PLAYING */
 for(t=1;t<=240u;++t) {
  int subst=!have_cmd[t];
  /* the client before this frame: replays, skipped usercmds, the predicted chain */
  static qwc_ring_t ring0[QWC_RING]; static uint8_t moves0[QWC_RING*16u];
  uint32_t rep0=qwc->st.replays,skip0=qwc->replays_skipped; spritetype own0=sprite[OWN]; int32_t off0=qwc->off[0];
  memcpy(ring0,qwc->m->ring,sizeof(ring0)); memcpy(moves0,qwc->m->ring_move,QWC_RING*layout.move_bytes);
  now_us+=33333u;
  mutate(t);
  /* the own body: the usercmd for t (forward), a push at 120 */
  if(have_cmd[t])srv_spr[OWN].x+=cmds[t].forward;
  if(t==120u) { srv_spr[OWN].x+=100; u_push=t; }
  if(t==90u)srv_spr[OWN].picnum=(int16_t)(srv_spr[OWN].picnum+1);   /* a field the prediction does not make */
  put32(srv_move,(uint32_t)srv_spr[OWN].x);
  n=build_frame(msg,t,t,subst,t==10u || t==11u);
  push(msg,n);
  if(t==30u) { push(msg,n); }                    /* a duplicate */
  if(t==60u) { uint8_t old[B64_NET_MSG_MAX]; memcpy(old,msg,n); old[1]=(uint8_t)(old[1]-5u); push(old,n); }  /* a late one */
  if(t==81u)qwc->refresh=1;                      /* the comparison cannot be made: replay */
  client_receive();
  if(t==81u)qwc->refresh=0;                      /* (not sent: the server's model stays) */
  CHECK(b64_qw_call.state==B64_QW_PLAYING);
  /* an exact frame: the predicted chain stands, no replay */
  if(t==80u)CHECK(!subst && qwc->st.replays==rep0 && qwc->replays_skipped>skip0 && same_sprite(&sprite[OWN],&own0) &&
                  same_chain(ring0,moves0,t));
  /* the next one, replayed: the same chain (6.3 step 2 equals step 3) */
  if(t==81u)CHECK(!subst && qwc->st.replays>rep0 && qwc->replays_skipped==skip0 && same_sprite(&sprite[OWN],&own0) &&
                  same_chain(ring0,moves0,t) && qwc->off[0]==off0);
  /* negative controls: exact position, another own field differs; the push (a miss) */
  if(t==90u)CHECK(qwc->st.replays>rep0 && qwc->replays_skipped==skip0 && sprite[OWN].picnum==srv_spr[OWN].picnum &&
                  own0.picnum!=srv_spr[OWN].picnum);
  if(t==120u)CHECK(qwc->st.replays>rep0 && qwc->replays_skipped==skip0 && !same_chain(ring0,moves0,t));
  if(t!=200u && t!=201u)compare_tables(1);   /* the fault's frame and the next */
  if(t==199u) { qwc->fault_world=0; }             /* the desync control at the next frame */
  {
   game_input_t in; memset(&in,0,sizeof(in)); in.forward=3;
   client_op(QWC_OP_CMD,&in);
  }
  server_read_up();
  /* after the push: the table holds the server's x plus the usercmds after U, the view smooths it */
  if(t==120u)CHECK(sprite[OWN].x==qwc->m->shadow.x+3*(int32_t)(qwc->newest_cmd-u_push) && qwc->off[0]<0 && qwc->off[0]>-100);
  if(t==100u) {
   /* walls 2 and 3 held from 95, moved at 100: drawn at 98 held, at 99.5 half way; then exact again */
   int32_t x=srv_wall[2].x;
   qwc->delay=3; b64_qw_call.value=0;
   client_op(QWC_OP_PRESENT_BEGIN,NULL);
   CHECK(wall[2].x==x-8 && wall[3].x==srv_wall[3].x-8);
   client_op(QWC_OP_PRESENT_END,NULL);
   qwc->delay=2; b64_qw_call.value=32768;
   client_op(QWC_OP_PRESENT_BEGIN,NULL);
   CHECK(wall[2].x==x-4 && wall[3].x==srv_wall[3].x-4);
   client_op(QWC_OP_PRESENT_END,NULL);
   CHECK(wall[2].x==x && wall[3].x==srv_wall[3].x);
   qwc->delay=1;
  }
 }
 hash_ok_before=qwc->st.hash_checks-qwc->st.hash_mismatches;
 client_op(QWC_OP_STATS,&st);
 if(verbose)client_op(QWC_OP_REPORT,NULL);
 CHECK(st.frames_applied==240u && st.frames_late==2u && st.frames_lost==0u);
 CHECK(st.hash_checks==240u && st.hash_mismatches==1u && refresh_seen);   /* the fault, once */
 CHECK(hash_ok_before==239u);
 CHECK(st.pred_ticks>200u && st.pred_exact==st.pred_ticks-1u && st.replays>0u);
 CHECK(qwc->replays_skipped>0u);
 CHECK(st.events==48u && snd_plays==24 && snd_moves==24 && names==1 && msgs==1 && st.reliable_applied==2u);
 CHECK(listeners>0);   /* the online client sets the sound listener (net-qw.md 11.2, gain) */
 CHECK(unviews==240 && client_ticks==240u);
 CHECK(st.row_peak<=sizeof(state_row) && st.row_engine<49152u);
 printf("qwc-loop: row engine=%lu game=%lu peak=%lu join=%lu bytes, %u checks, %u failed\n",(unsigned long)st.row_engine,
        (unsigned long)st.row_game,(unsigned long)st.row_peak,(unsigned long)st.join_bytes,checks,fails);
 return fails!=0;
}
