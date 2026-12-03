/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc): integer
 * tick-window route VM and the boot scene's policy. The wire format
 * (b64/route.h), the map hook and the cart read check are build64's. */
#include <string.h>
#include "b64/route.h"
#include "b64/res.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/limits.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/test/play.h"
extern void b64_scene_load(const char *map) __attribute__((weak));
extern void b64_scene_frame(const b64_route_t *route,uint32_t tick) __attribute__((weak));
#define BOOT_READ_BYTES 8192u
static b64_io_req_t boot_read;
static int boot_read_active;
static uint32_t scene_ticks;
static uint32_t scene_flags;
static uint32_t clock_wrap_start;
static int clock_wrap_active;
static const b64_route_t *scene_route;
/* A route longer than its image's head (b64/route.h B64_ROUTE_EMBED): read
 * from the ROM in pieces. Stream 0 the events (at open first the CRC's
 * bytes, then every run), 1 + k player k's runs; per stream two halves of
 * a window in the I/O staging pool. `blk`: the piece each half holds (-1
 * none). `counting`: the open's own reads are not ticks that waited. */
typedef struct { uint32_t base, end; int32_t blk[2]; b64_io_req_t req[2]; uint8_t *buf; } rstream_t;
static struct {
 rstream_t s[1+B64_ROUTE_PORTS];
 uint32_t on, reads, waits, counting;
} rs;
__attribute__((noinline)) static void piece_read(rstream_t *s,unsigned h,uint32_t b)
{
 b64_io_req_t *q=&s->req[h]; uint32_t at=s->base+b*B64_ROUTE_PIECE;
 if(q->state==B64_IO_QUEUED || q->state==B64_IO_ACTIVE)b64_io_drain();
 memset(q,0,sizeof(*q));
 q->dst=s->buf+h*B64_ROUTE_PIECE; q->offset=B64_ROUTE_ROM_OFFSET+at;
 q->size=s->end-at<B64_ROUTE_PIECE ? s->end-at : B64_ROUTE_PIECE;
 if(b64_io_submit_first(q))sys_error("route: read of %lu bytes at %lu refused",(unsigned long)q->size,(unsigned long)at);
 s->blk[h]=(int32_t)b; ++rs.reads;
}
/* The bytes at route offset `at` (an item in [base, end), never across a
 * piece: the pieces hold whole runs and events), landed; the next piece
 * asked for ahead. */
__attribute__((noinline)) static const uint8_t *piece(rstream_t *s,uint32_t at)
{
 uint32_t b=(at-s->base)/B64_ROUTE_PIECE; unsigned h=b&1u;
 if(s->blk[h]!=(int32_t)b)piece_read(s,h,b);
 if(s->req[h].state!=B64_IO_DONE) {
  rs.waits+=rs.counting; b64_io_drain();
  if(s->req[h].state!=B64_IO_DONE)sys_error("route: cart read failed at %lu",(unsigned long)s->req[h].offset);
 }
 if(s->base+(b+1u)*B64_ROUTE_PIECE<s->end && s->blk[h^1u]!=(int32_t)(b+1u))piece_read(s,h^1u,b+1u);
 return s->buf+h*B64_ROUTE_PIECE+(at-s->base-b*B64_ROUTE_PIECE);
}
__attribute__((noinline,cold)) static void stream_set(unsigned k,uint32_t base,uint32_t end)
{
 rstream_t *s=&rs.s[k];
 b64_io_drain();
 s->base=base; s->end=end; s->blk[0]=s->blk[1]=-1;
 s->req[0].state=s->req[1].state=B64_IO_IDLE;
}
/* Route bytes at offset `at` of stream k (in memory: the route itself). */
static const uint8_t *route_at(const b64_route_t *r,unsigned k,uint32_t at)
{ return rs.on ? piece(&rs.s[k],at) : r->data+at; }
void b64_route_report(void)
{
 if(rs.on)log_printf("route: from the ROM reads=%lu waited=%lu\n",(unsigned long)rs.reads,(unsigned long)rs.waits);
}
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
 base=*flags&~(B64_ROUTE_GAME_HASH|B64_ROUTE_GAME_EVERY|B64_ROUTE_GAME_PAD|B64_ROUTE_GAME_MATCH);
 if(base!=0 && base!=B64_ROUTE_GAME_PLAY && base!=(B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_FRONT) &&
    base!=(B64_ROUTE_GAME_PLAY|B64_ROUTE_GAME_START))return -1;
 /* The hash interval: flag 8, a play or front-end scene; 0 without it. */
 if((*flags&B64_ROUTE_GAME_HASH) ? (!base || *hash>B64_ROUTE_PLAY_TICKS) : *hash!=0)return -1;
 /* One frame per tick: play scenes only. */
 if((*flags&B64_ROUTE_GAME_EVERY) && !base)return -1;
 /* Scripted pad input: play scenes without input runs only. */
 if((*flags&B64_ROUTE_GAME_PAD) && (!base || *runs))return -1;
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
int b64_route_open(b64_route_t *r,const uint8_t *p,uint32_t have)
{
 uint32_t count,ticks,i,last=0,length=0,version,poses,probe,game=0,runs=0,flags=0,session=0,hash=0,events,mb=0,play,n,head,crc,k;
 memset(r,0,sizeof(*r));
 rs.on=rs.counting=0;
 /* `have` bytes in memory: the whole route, or the head of a longer one */
 if(!p || have<B64_ROUTE_HEADER || memcmp(p,"B64R",4) || (n=b64_be32(p+8))<have || n>B64_ROUTE_MAX)return -1;
 version=b64_be32(p+4); poses=b64_be32(p+28)>>16; probe=b64_be32(p+28)&0xffffu;
 if(probe>=B64_PROBE_COUNT || poses>B64_ROUTE_POSES ||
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
 play=flags&~B64_ROUTE_GAME_MATCH;
 if(count && game && !play)return -1;
 events=head+B64_ROUTE_RUN_BYTES*runs;
 if(!ticks || ticks>(play ? B64_ROUTE_PLAY_TICKS : B64_SCENE_TICKS_MAX) || count>(play ? B64_ROUTE_PLAY_EVENTS : B64_ROUTE_OPS) ||
    n!=events+12*count+B64_ROUTE_POSE_BYTES*poses)return -1;
 r->data=p;
 if(have<n) {
  /* the rest from the ROM: the CRC's bytes through stream 0 */
  if(!rs.s[0].buf) {
   uint8_t *buf=b64_mem_alloc(B64_MEM_io,(1u+B64_ROUTE_PORTS)*2u*B64_ROUTE_PIECE);
   for(k=0;k<=B64_ROUTE_PORTS;++k)rs.s[k].buf=buf+k*2u*B64_ROUTE_PIECE;
  }
  rs.on=1;
  crc=b64_crc32(0,p+32,have-32);
  stream_set(0,have,n);
  for(i=have;i<n;i+=B64_ROUTE_PIECE)crc=b64_crc32(crc,piece(&rs.s[0],i),n-i<B64_ROUTE_PIECE ? n-i : B64_ROUTE_PIECE);
  stream_set(0,head,n);
 } else crc=b64_crc32(0,p+32,n-32);
 if(crc!=b64_be32(p+24))return -1;
 while(length<32 && p[32+length]) {
  uint8_t c=p[32+length];
  if(!((c>='a' && c<='z') || (length && ((c>='0' && c<='9') || c=='_' || c=='-'))))return -1;
  ++length;
 }
 if(length==32)return -1;
 for(i=length;i<32;++i)if(p[32+i])return -1;
 if(game && !length)return -1;
 for(i=0;i<runs;++i) {
  const uint8_t *e=route_at(r,0,head+B64_ROUTE_RUN_BYTES*i);
  if(!b64_be32(e) || b64_be32(e)>(play || mb ? B64_ROUTE_PLAY_TICKS : B64_SCENE_TICKS_MAX) || e[21] || e[22] || e[23])return -1;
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
     (b64_be32(e+24)&0xfffeu) || b64_be32(e+28))return -1;
  last=t;
 }
 if((probe==B64_PROBE_SAVE_CUT || probe==B64_PROBE_SAVE_CORRUPT) && !(flags&B64_ROUTE_GAME_FRONT))return -1;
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
 if(rs.on) {
  /* the scene's streams, their first pieces landed */
  stream_set(0,events,events+12u*count);
  for(k=0;k<B64_ROUTE_PORTS;++k) {
   uint32_t at=head+B64_ROUTE_RUN_BYTES*r->run_first[k];
   stream_set(1u+k,at,at+B64_ROUTE_RUN_BYTES*r->run_count[k]);
  }
  for(k=0;k<=B64_ROUTE_PORTS;++k)if(rs.s[k].base<rs.s[k].end)(void)piece(&rs.s[k],rs.s[k].base);
  b64_io_drain();
  rs.counting=1;
 }
 return 0;
}
int b64_route_endless(const b64_route_t *r,int harness)
{ return !harness && r->play && !r->runs && !r->pads; }
/* Ticks are asked in order: each player's cursor (run, its first tick)
 * moves forward and restarts only for an earlier tick or another route. */
static const b64_route_t *input_route;
static const uint8_t *input_data;
static uint32_t input_run[B64_ROUTE_PORTS],input_first[B64_ROUTE_PORTS];
void b64_route_game_input(const b64_route_t *r,uint32_t player,uint32_t tick,game_input_t *out)
{
 uint32_t base,k;
 memset(out,0,sizeof(*out));
 if(!r->game || !tick || player>=B64_ROUTE_PORTS)return;
 if(r!=input_route || r->data!=input_data) {
  input_route=r; input_data=r->data;
  for(k=0;k<B64_ROUTE_PORTS;++k) { input_run[k]=0; input_first[k]=1; }
 }
 if(tick<input_first[player]) { input_run[player]=0; input_first[player]=1; }
 base=B64_ROUTE_HEADER+B64_ROUTE_GAME_BLOCK+(r->match ? B64_ROUTE_MATCH_BYTES : 0u)+B64_ROUTE_RUN_BYTES*r->run_first[player];
 for(;input_run[player]<r->run_count[player];++input_run[player]) {
  const uint8_t *e=route_at(r,1u+player,base+B64_ROUTE_RUN_BYTES*input_run[player]);
  uint32_t length=b64_be32(e);
  if(tick-input_first[player]<length) {
   out->forward=(int16_t)(uint16_t)((uint16_t)e[4]<<8 | e[5]);
   out->strafe=(int16_t)(uint16_t)((uint16_t)e[6]<<8 | e[7]);
   out->turn=(int32_t)b64_be32(e+8); out->look=(int32_t)b64_be32(e+12);
   out->buttons=b64_be32(e+16); out->weapon=e[20];
   return;
  }
  input_first[player]+=length;
 }
}
void b64_route_pose(const b64_route_t *r,uint32_t index,b64_pose_t *out)
{
 const uint8_t *e=r->data+B64_ROUTE_HEADER+12*r->count+B64_ROUTE_POSE_BYTES*index;
 if(index>=r->poses)sys_error("route: pose %lu of %lu",(unsigned long)index,(unsigned long)r->poses);
 out->tick=b64_be32(e); out->x=(int32_t)b64_be32(e+4); out->y=(int32_t)b64_be32(e+8); out->z=(int32_t)b64_be32(e+12);
 out->ang_q16=(int32_t)b64_be32(e+16); out->horiz_q16=(int32_t)b64_be32(e+20);
 out->sect=(int32_t)(b64_be32(e+24)>>16); out->flags=b64_be32(e+24)&0xffffu;
}
b64_input_t b64_route_tick(b64_route_t *r,uint32_t tick)
{
 r->shot=0;
 while(r->next<r->count) {
  const uint8_t *p=route_at(r,0,r->events+12*r->next);
  uint32_t word=b64_be32(p+8); b64_input_t *in=&r->inputs[(word&B64_ROUTE_EVENT_PORT)>>8];
  if(b64_be32(p)!=tick)break;
  in->buttons=(uint16_t)((uint16_t)p[4]<<8 | p[5]);
  r->shot|=word&B64_ROUTE_EVENT_SHOT;
  in->x=(int8_t)(p[6]<128 ? (int)p[6] : (int)p[6]-256);
  in->y=(int8_t)(p[7]<128 ? (int)p[7] : (int)p[7]-256);
  ++r->next;
 }
 r->input=r->inputs[0];
 return r->input;
}
/* M0 policy belongs to its boot scene, not the generic residency engine. */
static void boot_unit_frame(uint32_t tick,void *context)
{
 uint32_t value;
 (void)context;
 if(tick==0 || tick==4)code_load("test");
 else if(tick==2 || tick==6)code_unload("test");
 if(code_is_loaded("test")) {
  value=code_call("test",tick);
  if(value!=156u+tick)sys_error("code test rodata mismatch");
  log_printf("code: call test tick=%lu value=%lu\n",(unsigned long)tick,(unsigned long)value);
 }
 if(tick<=6) { code_log();log_flush(); }
}
/* The boot scene reads the start of the cart through engine/io: two pieces,
 * one DMA each, straight into the I/O staging pool. */
static void boot_read_begin(void)
{
 if(sys_cart_size()<BOOT_READ_BYTES) {
  log_printf("io: boot-read skipped cart=%lu\n",(unsigned long)sys_cart_size());
  return;
 }
 memset(&boot_read,0,sizeof(boot_read));
 boot_read.dst=b64_mem_alloc(B64_MEM_io,BOOT_READ_BYTES);
 boot_read.size=BOOT_READ_BYTES;
 if(b64_io_submit(&boot_read))sys_error("io: boot-read rejected");
 boot_read_active=1;
}
static void boot_read_poll(void)
{
 if(!boot_read_active || boot_read.state==B64_IO_QUEUED || boot_read.state==B64_IO_ACTIVE)return;
 boot_read_active=0;
 if(boot_read.state!=B64_IO_DONE || boot_read.done!=BOOT_READ_BYTES)sys_error("io: boot-read failed");
 /* Every N64 ROM image starts with this word (PI bus configuration). */
 if(b64_be32(boot_read.dst)!=0x80371240u)sys_error("io: boot-read word %08lx",(unsigned long)b64_be32(boot_read.dst));
 log_printf("io: boot-read bytes=%lu pieces=%lu word=%08lx crc=%08lx tick=%lu\n",(unsigned long)boot_read.done,
  (unsigned long)(BOOT_READ_BYTES/B64_IO_PIECE),(unsigned long)b64_be32(boot_read.dst),
  (unsigned long)b64_crc32(0,boot_read.dst,BOOT_READ_BYTES),(unsigned long)scene_ticks);
}
static void clock_wrap_begin(void)
{
 sys_test_clock_rebase(UINT32_MAX-250000u);
 clock_wrap_start=sys_time_us();
 if((uint32_t)(clock_wrap_start-(UINT32_MAX-250000u))>=100000u)
  sys_error("clock-wrap test rebase did not activate before wrap");
 clock_wrap_active=1;
}
void b64_scene_clock_report(void)
{
 uint32_t now,elapsed,crossed;
 if(!clock_wrap_active)return;
 now=sys_time_us();elapsed=now-clock_wrap_start;
 crossed=(uint32_t)(((uint64_t)clock_wrap_start+elapsed)>>32);
 if(!crossed)sys_error("clock-wrap test did not cross the 32-bit clock boundary");
 log_printf("clock-wrap: start=%08lx end=%08lx elapsed_us=%lu crossed=%lu\n",
  (unsigned long)clock_wrap_start,(unsigned long)now,(unsigned long)elapsed,(unsigned long)crossed);
 clock_wrap_active=0;
}
void b64_scene_begin(const b64_route_t *route)
{
 clock_wrap_active=0;boot_read_active=0;scene_ticks=0;scene_route=route;
 if(!route->map) {
  uint32_t pages;
  (void)sys_code_find("test",&pages);
  if(pages<4)sys_error("code test unit requires two page pairs");
  code_loading_begin();code_set_frame_handler(boot_unit_frame,NULL);code_loading_end();
  boot_read_begin();
 } else if(route->game) {
  code_loading_begin();code_set_frame_handler(NULL,NULL);
  log_printf("scene: game %s map %s\n",route->game,route->map); log_flush();
  if(route->front)b64_front_begin(route);
  else b64_trace_begin(route);
  code_loading_end();
 } else {
  if(!b64_scene_load)sys_error("scene map loader not linked: %s",route->map);
  code_loading_begin();code_set_frame_handler(NULL,NULL);
  log_printf("scene: load map %s\n",route->map); log_flush();
  b64_scene_load(route->map);
  code_loading_end();
 }
 if(route->probe==B64_PROBE_CLOCK_WRAP)clock_wrap_begin();
 /* The loop's clock starts after this (the map loads above are not owed). */
 scene_flags=0;
}
void b64_scene_tick(void)
{
 ++scene_ticks;
 boot_read_poll();
 /* A game scene runs one game tick per scene tick and draws in
  * b64_scene_draw; a front-end scene runs the front end, which runs the
  * game. */
 if(scene_route && scene_route->front)b64_front_tick(scene_route,scene_ticks);
 else if(scene_route && scene_route->game)b64_trace_tick(scene_route,scene_ticks);
 /* A map scene draws the world once per tick (engine/test/scene3d.c). */
 else if(scene_route && scene_route->map && b64_scene_frame)b64_scene_frame(scene_route,scene_ticks-1);
}
/* Only a play scene runs ticks back to back, unless it renders every tick
 * (`render every-tick`: frame-time measurement); every other scene's tick
 * is its frame (a map scene's pose, the boot scene's unit steps). */
uint32_t b64_scene_batch(void)
{ return scene_route && scene_route->game && scene_route->play && !scene_route->every ? B64_PACE_BATCH : 1u; }
void b64_scene_mark(uint32_t flags) { scene_flags|=flags; }
uint32_t b64_scene_after(void)
{
 uint32_t flags=scene_flags;
 scene_flags=0;
 if(scene_route && scene_ticks==scene_route->ticks)flags|=B64_SCENE_DRAW;
 return flags;
}
void b64_scene_draw(void)
{
 if(!scene_route || !scene_route->game || !scene_route->play || !scene_ticks)return;
 if(scene_route->front)b64_front_draw(scene_route,scene_ticks);
 else b64_trace_draw(scene_route,scene_ticks);
}
