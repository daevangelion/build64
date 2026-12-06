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
#include "b64/net.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/test/play.h"
#include "engine/test/routeint.h"
#include "engine/code/boot.h"
extern void b64_scene_load(const char *map) __attribute__((weak));
extern void b64_scene_frame(const b64_route_t *route,uint32_t tick) __attribute__((weak));
#define BOOT_READ_BYTES 8192u
static b64_io_req_t boot_read;
static int boot_read_active;
static uint32_t scene_ticks;
static uint32_t scene_flags;
/* A game scene's game ticks (its route's clock, docs/specs/sw-sim.md 1.2);
 * paced: a real-time play scene, whose engine ticks run the game's rate
 * schedule (b64_rate_step), with game_time when that rate is not the
 * engine's (the route's pad events then come per game tick); last: this
 * engine tick ran the scene's last tick; ended: it has run. */
static uint32_t game_ticks;
static int paced, last, ended;
#if B64_SW
static int game_time;
#else
#define game_time 0   /* frame.h: 30 Hz games only, the engine's rate */
#endif
static uint32_t clock_wrap_start;
static int clock_wrap_active;
static const b64_route_t *scene_route;
/* A route longer than its image's head (engine/test/routeint.h). */
route_rom_t route_rom;
init_route_call_t init_route_call;
__attribute__((noinline)) static void piece_read(route_stream_t *s,unsigned h,uint32_t b)
{
 b64_io_req_t *q=&s->req[h]; uint32_t at=s->base+b*B64_ROUTE_PIECE;
 if(q->state==B64_IO_QUEUED || q->state==B64_IO_ACTIVE)b64_io_drain();
 memset(q,0,sizeof(*q));
 q->dst=s->buf+h*B64_ROUTE_PIECE; q->offset=B64_ROUTE_ROM_OFFSET+at;
 q->size=s->end-at<B64_ROUTE_PIECE ? s->end-at : B64_ROUTE_PIECE;
 if(b64_io_submit_first(q))sys_error("route: read of %lu bytes at %lu refused",(unsigned long)q->size,(unsigned long)at);
 s->blk[h]=(int32_t)b; ++route_rom.reads;
}
/* The bytes at route offset `at` (an item in [base, end), never across a
 * piece: the pieces hold whole runs and events), landed; the next piece
 * asked for ahead. */
__attribute__((noinline)) const uint8_t *route_piece(route_stream_t *s,uint32_t at)
{
 uint32_t b=(at-s->base)/B64_ROUTE_PIECE; unsigned h=b&1u;
 if(s->blk[h]!=(int32_t)b)piece_read(s,h,b);
 if(s->req[h].state!=B64_IO_DONE) {
  route_rom.waits+=route_rom.counting; b64_io_drain();
  if(s->req[h].state!=B64_IO_DONE)sys_error("route: cart read failed at %lu",(unsigned long)s->req[h].offset);
 }
 if(s->base+(b+1u)*B64_ROUTE_PIECE<s->end && s->blk[h^1u]!=(int32_t)(b+1u))piece_read(s,h^1u,b+1u);
 return s->buf+h*B64_ROUTE_PIECE+(at-s->base-b*B64_ROUTE_PIECE);
}
/* Route bytes at offset `at` of stream k (in memory: the route itself). */
static const uint8_t *route_at(const b64_route_t *r,unsigned k,uint32_t at)
{ return route_rom.on ? route_piece(&route_rom.s[k],at) : r->data+at; }
void b64_route_report(void)
{
 if(route_rom.on)
  log_printf("route: from the ROM reads=%lu waited=%lu\n",(unsigned long)route_rom.reads,(unsigned long)route_rom.waits);
}
/* The check runs in code unit `init` (boot only: every caller opens its
 * route before the first frame). */
int b64_route_open(b64_route_t *r,const uint8_t *p,uint32_t have)
{
 init_route_call.out=r; init_route_call.data=p; init_route_call.have=have;
 return (int)code_run("init",INIT_OP_ROUTE_OPEN);
}
int b64_route_endless(const b64_route_t *r,int harness)
{ return !harness && r->play && !r->runs && !r->pads; }
/* Ticks are asked in order: each player's cursor (run, its first tick)
 * moves forward and restarts only for an earlier tick or another route. */
static const b64_route_t *input_route;
static const uint8_t *input_data;
static uint32_t input_run[B64_ROUTE_PORTS],input_first[B64_ROUTE_PORTS];
#if B64_SW
/* A packet run's bytes fit game_input_t.packet and the run (b64/route.h). */
typedef char route_packet_fits[B64_ROUTE_PACKET_BYTES<=GAME_PACKET_MAX && 5u+B64_ROUTE_PACKET_BYTES<=B64_ROUTE_RUN_BYTES ? 1 : -1];
#endif
void b64_route_game_input(const b64_route_t *r,uint32_t player,uint32_t tick,game_input_t *out)
{
 uint32_t base,k;
#if B64_SW
 uint32_t packets;
#endif
 memset(out,0,sizeof(*out));
 if(!r->game || !tick || player>=B64_ROUTE_PORTS)return;
#if B64_SW
 /* PACKETS (b64/route.h): the game's own packet, one per game tick; a game
  * that declares another packet size (Blood: none) never sees one. A
  * build without Shadow Warrior has no packet runs (as no game takes one). */
 packets=b64_be32((const uint8_t *)r->game+20)&B64_ROUTE_GAME_PACKETS;
 if(packets) {
  if(b64_game_decl()->packet_bytes!=B64_ROUTE_PACKET_BYTES)
   sys_error("route: packet runs of %lu bytes, the game declares %lu",(unsigned long)B64_ROUTE_PACKET_BYTES,
             (unsigned long)b64_game_decl()->packet_bytes);
  out->packet_bytes=(uint8_t)B64_ROUTE_PACKET_BYTES;
 }
#endif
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
#if B64_SW
   if(packets) { memcpy(out->packet,e+5,B64_ROUTE_PACKET_BYTES); return; }
#endif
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
static void route_events(b64_route_t *r,uint32_t tick)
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
}
b64_input_t b64_route_tick(b64_route_t *r,uint32_t tick)
{
 /* A scene on game time reads its events before each game tick (b64_scene_tick). */
 if(!(game_time && r==scene_route))route_events(r,tick);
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
 clock_wrap_active=0;boot_read_active=0;scene_ticks=0;scene_route=route;game_ticks=0;last=ended=0;
 paced=route->game && route->play && !route->front && !route->every;
#if B64_SW
 game_time=0;
#endif
 b64_rate_restart();
 /* Traces and every-tick scenes run one game tick per scene tick and draw after it. */
 b64_rate_single(route->game && !route->front && !paced);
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
#if B64_SW
  game_time=paced && b64_game_decl()->tick_hz!=B64_TICK_HZ;
#endif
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
 last=0;
 boot_read_poll();
 /* A game scene runs its game ticks (one per scene tick, or the rate's
  * schedule in a real-time play scene: a stop or a picture ends the
  * engine tick) and draws in b64_scene_draw; a front-end scene runs the
  * front end, which runs the game. */
 if(scene_route && scene_route->front)b64_front_tick(scene_route,scene_ticks);
 else if(scene_route && scene_route->game) {
  b64_route_t *r=(b64_route_t *)scene_route;
  uint32_t k=paced ? b64_rate_step() : 1u;
  while(k--) {
   if(game_time)route_events(r,game_ticks);
   ++game_ticks;
   if(b64_trace_tick(r,game_ticks) || r->shot || game_ticks==r->ticks)break;
 }
  if(game_ticks==r->ticks)last=ended=1;
  return;
 }
 /* A map scene draws the world once per tick (engine/test/scene3d.c). */
 else if(scene_route && scene_route->map && b64_scene_frame)b64_scene_frame(scene_route,scene_ticks-1);
 if(scene_route && scene_ticks==scene_route->ticks)last=ended=1;
}
int b64_scene_ended(void) { return ended; }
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
 if(last)flags|=B64_SCENE_DRAW;
 return flags;
}
void b64_scene_draw(void)
{
 if(!scene_route || !scene_route->game || !scene_route->play || !scene_ticks)return;
 if(scene_route->front)b64_front_draw(scene_route,scene_ticks);
 else b64_trace_draw(scene_route,game_ticks);
}
