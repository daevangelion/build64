/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc). */
#include <stdarg.h>
#include <string.h>
#include "b64/engine.h"
#include "b64/eng.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/res.h"
#include "b64/snd.h"
#include "b64/render.h"
#include "b64/net.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/core/frame.h"
static b64_state_t state;
uint32_t b64_tick_due_us;
extern void game_declare(game_decl_t *out) __attribute__((weak));
/* The declaration (Blood's until b64_rate_boot), the engine ticks of the
 * clock and the view fraction's state. */
static game_decl_t decl={30u,GAME_PAD_BLOOD,0u,0u,NULL,0u,NULL};
#if B64_SW
static uint32_t rate_n;
static int rate_one;
#endif
void b64_rate_set(const game_decl_t *d)
{
#if B64_SW
 if((d->tick_hz!=30u && d->tick_hz!=40u) || d->pad_layout>GAME_PAD_DUKE || d->packet_bytes>GAME_PACKET_MAX ||
    d->tile_numbers>32256u)
#else
 /* frame.h: no schedule, Blood's pad table and no packets in this build */
 if(d->tick_hz!=30u || d->pad_layout!=GAME_PAD_BLOOD || d->packet_bytes || d->tile_numbers>32256u)
#endif
  sys_error("game: declared rate %lu Hz, pad layout %lu, packet %lu bytes, tile numbers %lu",(unsigned long)d->tick_hz,
            (unsigned long)d->pad_layout,(unsigned long)d->packet_bytes,(unsigned long)d->tile_numbers);
#if B64_SW
 decl=*d; rate_n=0;
 b64_input_layout(d->pad_layout);
#else
 decl=*d;
#endif
}
void b64_rate_boot(void)
{
 static int booted;
 game_decl_t d={30u,GAME_PAD_BLOOD,0u,0u,NULL,0u,NULL};
 if(booted)return;
 booted=1;
 if(game_declare)game_declare(&d);
 b64_rate_set(&d);
 /* (Blood's declaration logs nothing: its logs stay as they were.) */
 if(d.tick_hz!=30u || d.pad_layout!=GAME_PAD_BLOOD || d.packet_bytes || d.tile_numbers)
  log_printf("game: rate %lu Hz pad %lu packet %lu tiles %lu\n",(unsigned long)d.tick_hz,(unsigned long)d.pad_layout,
             (unsigned long)d.packet_bytes,(unsigned long)d.tile_numbers);
}
const game_decl_t *b64_game_decl(void) { return &decl; }
#if B64_SW
uint32_t b64_rate_step(void)
{
 ++rate_n;
 return rate_n*decl.tick_hz/B64_TICK_HZ-(rate_n-1u)*decl.tick_hz/B64_TICK_HZ;
}
void b64_rate_restart(void) { rate_n=0; }
void b64_rate_single(int on) { rate_one=on; }
int32_t eng_view_frac(void)
{
 if(rate_one)return 0;
 return (int32_t)(65536u*((decl.tick_hz*rate_n)%B64_TICK_HZ)/B64_TICK_HZ);
}
#else
int32_t eng_view_frac(void) { return 0; }
#endif
static void be32(uint8_t *p, uint32_t x)
{ p[0]=(uint8_t)(x>>24); p[1]=(uint8_t)(x>>16); p[2]=(uint8_t)(x>>8); p[3]=(uint8_t)x; }
void b64_eng_boot(void)
{
 sys_memory_boot();
 b64_eng_start(0);
 b64_io_init(sys_cart_size());
 b64_render_boot();
 b64_mem_log(); log_printf("b64 boot ok\n"); log_flush();
}
void b64_eng_start(uint32_t seed)
{ memset(&state,0,sizeof(state)); state.seed=seed; }
void b64_eng_tick(b64_input_t input)
{
 uint8_t bytes[4]; unsigned i;
 state.input=input;
 bytes[0]=(uint8_t)(input.buttons>>8); bytes[1]=(uint8_t)input.buttons;
 bytes[2]=(uint8_t)input.x; bytes[3]=(uint8_t)input.y;
 state.input_crc=b64_crc32(state.input_crc,bytes,4);
 ++state.tick;
 b64_io_frame();
 for (i=0;i<64;++i) b64_io_pump();
 b64_scene_tick();
 b64_snd_tick(state.tick-1u);
}
uint32_t b64_state_hash(const b64_state_t *s)
{
 uint8_t p[16];
 be32(p,s->tick); be32(p+4,s->seed); be32(p+8,s->input_crc);
 p[12]=(uint8_t)(s->input.buttons>>8); p[13]=(uint8_t)s->input.buttons;
 p[14]=(uint8_t)s->input.x; p[15]=(uint8_t)s->input.y;
 return b64_crc32(0,p,sizeof(p));
}
const b64_state_t *b64_eng_state(void) { return &state; }
void b64_pace_begin(b64_pace_t *p,uint32_t now)
{
 memset(p,0,sizeof(*p));
 p->next=now; p->last_due=p->batch_due=now-B64_FRAME_US; p->start=p->win_start=now;
}
uint32_t b64_pace_due(b64_pace_t *p,uint32_t now,uint32_t most)
{
 uint32_t late=now-p->next,due;
 if(late>=0x80000000u)return 0;   /* the next tick is still ahead */
 due=late/B64_FRAME_US+1u;
 if(due>most) { p->dropped+=due-most; p->win_dropped+=due-most; p->next+=(due-most)*B64_FRAME_US; due=most; }
 return due;
}
uint32_t b64_pace_take(b64_pace_t *p,uint32_t now)
{
 uint32_t at=p->next;
 if(!p->run) { p->batch_due=p->last_due; p->batch_start=now; }
 p->tick_start=now;
 p->next+=B64_FRAME_US; p->last_due=at; ++p->run; ++p->ticks; ++p->win_ticks;
 b64_tick_due_us=at;
 return at;
}
int b64_pace_more(b64_pace_t *p,uint32_t now)
{
 /* Another tick as long as the last one took would end past the budget. */
 if((uint32_t)(now-p->batch_start)+(uint32_t)(now-p->tick_start)<=B64_PACE_BUSY_US)return 1;
 ++p->capped; ++p->win_capped;
 return 0;
}
void b64_pace_serve(void)
{
 uint32_t t0=sys_time_us();
 do { b64_io_pump(); b64_snd_pump(); }
 while(b64_io_pending() && b64_io_frame_bytes()<B64_IO_FRAME && (uint32_t)(sys_time_us()-t0)<B64_PACE_SERVE_US);
}
static void pace_window(b64_pace_t *p,uint32_t tick,uint32_t now)
{
 uint32_t us=now-p->win_start;
 log_printf("pace: tick=%lu window_us=%lu ticks=%lu frames=%lu dropped=%lu capped=%lu tick_us=%lu frame_us=%lu latency_worst_us=%lu\n",
            (unsigned long)tick,
            (unsigned long)us,(unsigned long)p->win_ticks,(unsigned long)p->win_frames,(unsigned long)p->win_dropped,
            (unsigned long)p->win_capped,
            (unsigned long)(p->win_ticks ? p->win_sim/p->win_ticks : 0u),(unsigned long)(p->win_frames ? p->win_draw/p->win_frames : 0u),
            (unsigned long)p->win_latency);
 p->win_start=now; p->win_ticks=p->win_frames=p->win_dropped=p->win_capped=p->win_latency=p->win_sim=p->win_draw=0;
}
void b64_pace_frame(b64_pace_t *p,uint32_t tick,uint32_t drawn,uint32_t done)
{
 uint32_t latency=done-p->batch_due,run=p->run<B64_PACE_BATCH ? p->run : B64_PACE_BATCH;
 if(!p->run)return;
 ++p->batches[run]; ++p->frames; ++p->win_frames; p->run=0;
 p->win_sim+=drawn-p->batch_start; p->win_draw+=done-drawn;
 /* The host's loop runs ahead of its due times (no clock): no latency. */
 if(latency>=0x80000000u)latency=0;
 if(latency>p->latency_worst) { p->latency_worst=latency; p->latency_tick=tick; }
 if(latency>p->win_latency)p->win_latency=latency;
 if(p->win_ticks>=B64_TICK_HZ)pace_window(p,tick,done);
}
void b64_pace_restart(b64_pace_t *p,uint32_t now)
{
 p->next=now; p->last_due=p->batch_due=now-B64_FRAME_US; ++p->restarts;
}
void b64_pace_report(const b64_pace_t *p,uint32_t now)
{
 log_printf("pace: ticks=%lu frames=%lu dropped=%lu capped=%lu restarts=%lu batches=%lu,%lu,%lu,%lu elapsed_us=%lu latency_worst_us=%lu at_tick=%lu\n",
            (unsigned long)p->ticks,(unsigned long)p->frames,(unsigned long)p->dropped,(unsigned long)p->capped,(unsigned long)p->restarts,
            (unsigned long)p->batches[1],(unsigned long)p->batches[2],(unsigned long)p->batches[3],(unsigned long)p->batches[4],
            (unsigned long)(now-p->start),(unsigned long)p->latency_worst,(unsigned long)p->latency_tick);
}
void *eng_game_state_alloc(uint32_t bytes)
{ return b64_mem_alloc(B64_MEM_state,bytes); }
/* The origin of the service calls that follow; only the online server's
 * event capture reads it (docs/design/net-qw.md 4.6). */
void eng_net_origin(int32_t player,uint32_t flags)
{ b64_qw_origin_player=player; b64_qw_origin_flags=flags; }
void eng_log(const char *fmt,...)
{
 va_list ap;
 va_start(ap,fmt); log_vprintf(fmt,ap); va_end(ap);
}
