/* SPDX-License-Identifier: MIT */
/* Game scenes (route version 3, docs/architecture.md section 9): boot the
 * game, set the route's session (game_session) if it has one, load the map,
 * hand it to the game, then one game tick per scene tick. A trace takes
 * each tick's input from the route's input runs; a play scene from its
 * input runs when it has any, else from the route's pad events when it has
 * any, else from the pad sampled up to the tick's due time (docs/controls.md),
 * so a scripted scene's ticks never depend on frame timing. A play scene
 * is drawn by the frame loop (b64_trace_draw) after the ticks that were
 * due, at most B64_PACE_BATCH of them (engine/core/frame.h), and always
 * after a tick with a picture and after the last; a scene that measures
 * frame time (`render every-tick`) draws every tick (a play scene with a
 * start picture also draws the map start before game tick 1,
 * again until a frame needs no stand-in tile or START_FRAMES were drawn,
 * logging its camera as `play: start view=...`): the game's camera (game_view), the
 * world with the game's sprite pass (game_view_sprites) and its 2D layer
 * (game_draw_2d). Drawing reads the game's state and never changes it: the
 * host (one tick per frame) and the cart (as many as were due) log the
 * same state hashes. After every tick the
 * game's stop is polled (include/b64/game.h): RESTART loads the map again,
 * EXIT_NORMAL and EXIT_SECRET load the map the game names (it must be in
 * the pack: fatal, naming it, otherwise), EPISODE_END the scene's first
 * map; then game_map_start.
 * The game's state hash is logged after the map start and after every tick
 * as `tick N HHHHHHHHLLLLLLLL` (high word first);
 * test/run/trace-compare.py compares two such logs line by line.
 * The game's entry points are weak: a build without a game links, and a
 * game scene then fails closed, naming the game it needs.
 * The parts a front-end scene (engine/ui/ui.c) drives itself are the
 * b64_play_* functions of engine/test/play.h. */
#include <string.h>
#include "b64/route.h"
#include "b64/game.h"
#include "b64/in.h"
#include "b64/engine.h"
#include "b64/render.h"
#include "b64/masks.h"
#include "b64/tiles.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/code.h"
#include "b64/net.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/res/glue.h"
#include "engine/test/play.h"
#include "engine/test/pcprof.h"
#include "engine/ui/msg.h"
#include "engine/render/split.h"
#include "engine/net/qw_client.h"
#include "engine/code/boot.h"
#include "game_select.h" /* B64_GAME_NAME: the game this build links (make B64_GAME) */
#ifdef B64_HOST
#include <stdio.h>
#include <stdlib.h>
#include "statlog.h"
#endif
extern void game_init(void) __attribute__((weak));
extern void game_session(int32_t skill,uint32_t flags) __attribute__((weak));
extern void game_map_start(const game_map_t *map) __attribute__((weak));
extern void game_tick(const game_input_t *input,int32_t count) __attribute__((weak));
extern uint64_t game_state_hash(void) __attribute__((weak));
extern void game_stop_info(game_stop_t *out) __attribute__((weak));
extern void game_view(int32_t player,int32_t layout,game_view_t *out) __attribute__((weak));
extern int32_t game_view_sprites(spritetype *tsprite,int32_t count,int32_t capacity,const game_view_t *view) __attribute__((weak));
extern void game_draw_2d(const game_view_t *view) __attribute__((weak));
static struct {
 game_view_t views[GAME_PLAYERS_MAX];   /* each player's camera of the frame (views[0]: single player's) */
 uint16_t held[GAME_PLAYERS_MAX];       /* the pads' buttons at the last tick, by player */
 int32_t players;                      /* players of the game, views a frame */
 game_match_t match; int matched;      /* the match b64_play_match started (matched: one was) */
 int drawn, game_2d, online;  /* game_2d: this frame draws the game's 2D layer and the messages; online: a QW client's view */
 int online_warm;             /* online: the server's map loaded, its start view not yet warmed (b64_play_online_receive) */
 uint32_t online_count, online_base;  /* online: frames left of the join's first ONLINE_START_FRAMES; play.standins at the join */
 uint32_t frames, skips, undrawn, worst_us, worst_tick, last_us, standins, shots;
 uint32_t sprites_held, vanished, vanished_anim; /* sprites (b64_render_stats_t), start frames included */
 uint32_t short_frames, short_views;  /* play frames with split views under their full reach; those views */
 uint32_t effects_dropped, effects_frames, effects_max, effects_px; /* effect sprites the detail rule left out; frames with any; most in a frame; largest, pixels */
#if B64_SW
 /* the tile cache over the play frames (`play-tiles:`): pieces read and
  * their bytes, evictions, the largest working set and its tick, and the
  * frames' draw time */
 uint32_t tile_requests, tile_bytes, tile_evictions, working_max, working_tick;
 uint64_t draw_sum_us;
#endif
 b64_render_stats_t worst; /* the worst frame's counts and split */
 b64_gpu_counts_t last;    /* the last drawn frame's counts (a picture's line) */
 void (*ui)(void);
 int every;          /* a frame-time scene (`render every-tick`): one frame per tick */
 uint32_t hash_due;  /* such a scene's tick + 1 whose state hash waits for the tick's frame */
 /* The play loop (docs/architecture.md 4.2): the game ticks run since the
  * last drawn frame, then that frame. A loop's tick time runs from the
  * entry of its first game_tick to the start of its frame (b64_play_draw),
  * less the state hashing in it (test-only work); its draw time is the
  * frame's (b64_gpu_counts_t done_us). */
 struct {
  uint32_t open, t0, hash_us, load;  /* game ticks in the open loop; its first game_tick's entry; hashing in it; a map load ran in it */
  uint32_t due, etick, clocked;      /* the last game tick's due time (b64_tick_due_us) and engine tick; clocked: both set */
  uint32_t mark_etick;               /* the engine tick of the last B64_SCENE_RESTART mark */
  uint32_t loops, over_target, over_limit, loads, dropped, batches[B64_PACE_BATCH+1u];
  uint64_t sum_us;
  uint32_t worst_us, worst_at, worst_ticks, worst_tick_us, worst_draw_us;
  uint32_t tick_worst_us, tick_worst_at, draw_worst_us, draw_worst_at;
 } loop;
} play;
static int booted;   /* the game resources and game_init, once */
/* Online: the stand-ins of the join's first frames are logged
 * (`play: online start`), the measure of the start view's warm. */
#define ONLINE_START_FRAMES 60u
void b64_play_hash(uint32_t tick)
{
 uint32_t t0=sys_time_us(); uint64_t hash=game_state_hash();
 log_printf("tick %lu %08lx%08lx\n",(unsigned long)tick,(unsigned long)(uint32_t)(hash>>32),(unsigned long)(uint32_t)hash);
 log_flush();
 if(play.loop.open)play.loop.hash_us+=sys_time_us()-t0;
}
/* The loop's clock starts again after this scene tick's frame (frame.h):
 * the due time of the next game tick does not count dropped ticks. */
static void restart_mark(void)
{
 play.loop.mark_etick=b64_eng_state()->tick;
 b64_rate_restart();   /* the rate schedule's engine ticks count from the restart (sw-sim.md 1.2) */
 b64_scene_mark(B64_SCENE_RESTART);
}
/* The game's camera of the frame's view `index`, moved to the camera of the
 * view drawn (a view through a linked surface or a mirror has its own). */
static int32_t sprites_hook(spritetype *tsprite,int32_t count,int32_t capacity,const b64_view_t *view,uint32_t index)
{
 game_view_t v=play.views[index<GAME_PLAYERS_MAX ? index : 0];
 v.x=view->x; v.y=view->y; v.z=view->z; v.ang_q16=view->ang_q16; v.horiz_q16=view->horiz_q16; v.sect=view->sect;
 v.pass=view->pass;
 if(play.online)b64_qw_view_sprites(tsprite,count);   /* other sprites at the render time (net-qw.md 7.2) */
 return game_view_sprites(tsprite,count,capacity,&v);
}
/* A view's 2D layer: the game's, its messages, and with a single view the
 * front end's; after split views the front end's over the whole screen. */
static void overlay_hook(uint32_t view,int32_t horizon_q8)
{
 b64_draw2d_begin(horizon_q8,play.views[0].clock);
 if(view==0u)b64_msg_left=-1;   /* the frame's message lines from its first view on */
 if(view<GAME_PLAYERS_MAX) {
  const game_view_t *g=&play.views[view];
  if(play.players>1)b64_draw2d_view((uint32_t)play.players,view);
  if(play.game_2d) {
   game_draw_2d(g);
   b64_msg_draw(g->clock,g->player,g->layout);   /* blood-view.md 5.5: messages over the HUD, under the menus */
  }
 }
 if(play.ui && (view==B64_RENDER_SCREEN || play.players==1))play.ui();
 b64_draw2d_end();
}
static char current[16]; /* the map being played */
/* Viewport layout of a game of `players` (b64/game.h GAME_LAYOUT_*). */
static int32_t layout_of(int32_t players)
{ return players<=1 ? GAME_LAYOUT_FULL : players==2 ? GAME_LAYOUT_HALF : GAME_LAYOUT_QUARTER; }
#if B64_SW
static uint32_t fade;   /* b64_play_fade: black over the view, 0..255 */
void b64_play_fade(uint32_t alpha) { fade=alpha<255u ? alpha : 255u; }
#endif
/* Player k's camera of the frame (game_view) as the renderer's view. */
static void view_of(int32_t k,b64_view_t *v)
{
 const game_view_t *g=&play.views[k];
 memset(&play.views[k],0,sizeof(play.views[k]));   /* b64/game.h: fields a game does not set read none */
 game_view(play.online ? b64_qw_client_player() : k,layout_of(play.players),&play.views[k]);
 if(play.online)b64_qw_client_view(&play.views[k]);
 v->x=g->x; v->y=g->y; v->z=g->z; v->ang_q16=g->ang_q16; v->horiz_q16=g->horiz_q16;
 v->sect=g->sect; v->visibility=g->visibility; v->clock=g->clock;
 v->tilt=g->tilt; v->palette=g->palette;
 v->tint_r=g->tint_r; v->tint_g=g->tint_g; v->tint_b=g->tint_b; v->tint_a=g->tint_a;
#if B64_SW
 if(fade) {
  /* Black at `fade` over the game's tint over the view, as one tint:
   * alpha f + t (1 - f), colour c t (1 - f) / that alpha. */
  uint32_t keep=(uint32_t)g->tint_a*(255u-fade)/255u,a=fade+keep;
  v->tint_r=(uint8_t)(g->tint_r*keep/a); v->tint_g=(uint8_t)(g->tint_g*keep/a); v->tint_b=(uint8_t)(g->tint_b*keep/a);
  v->tint_a=(uint8_t)a;
 }
#endif
 v->game=g; v->pass=GAME_VIEW_MAIN;
}
void b64_play_load(const char *name)
{
 game_map_t map;
#ifdef B64_SHARP
 b64_render_sharp=1;   /* measurement builds (B64_SHARP=1): play and trace scenes drawn with TEXTURES SHARP */
#endif
 b64_qw_local();   /* leaving online play: the game state row back to local mode (net-qw.md 9.5) */
 play.online=0;
 if(name!=current) { strncpy(current,name,sizeof(current)-1u); current[sizeof(current)-1u]=0; }
 b64_game_loading(1);
 b64_game_map(name,&map);
#ifdef B64_HOST
 b64_statlog_load(name);
#endif
 if(play.drawn)b64_render_map();
 b64_msg_clear();   /* blood-view.md 5.7: a level starts with no messages */
 if(play.drawn)b64_msg_preload();
 b64_game_map_start(&map,game_map_start);
#ifdef B64_HOST
 b64_statlog_check(0);   /* the map start's changes */
#endif
 /* The start view's tiles now, behind the loading screen. */
 b64_play_warm();
 b64_game_loading(0);
 if(play.loop.open)play.loop.load=1;
 restart_mark();
}
void b64_play_warm(void)
{
 b64_view_t v; b64_tile_stats_t before,after; int32_t k;
 if(!play.drawn)return;
 /* every player's start view, as one loading screen */
 b64_tiles_stats(&before);
 for(k=0;k<play.players;++k) { view_of(k,&v); b64_render_warm(&v); }
 b64_tiles_stats(&after);
 log_printf("play: warm %s tiles=%lu bytes=%lu refused=%lu refused_bytes=%lu\n",current,
            (unsigned long)(after.preloads-before.preloads),(unsigned long)(after.preload_bytes-before.preload_bytes),
            (unsigned long)(after.preload_refused-before.preload_refused),
            (unsigned long)(after.preload_refused_bytes-before.preload_refused_bytes));
}
const char *b64_play_map(void) { return current; }
/* The pack's name of the map the game names: lower case, [a-z0-9_-], 1..12;
 * a build that runs Shadow Warrior also takes its maps' leading `$`
 * ($bullet: tools/routec/routec.py `map`). */
static void map_name(const game_stop_t *stop,char out[16])
{
 unsigned i; int bad=0;
 for(i=0;i<13 && stop->next_map[i];++i) {
  char c=stop->next_map[i];
  if(c>='A' && c<='Z')c=(char)(c-'A'+'a');
  if(!((c>='a' && c<='z') || (c>='0' && c<='9') || c=='_' || c=='-' || (B64_SW && !i && c=='$')))bad=1;
  out[i]=c;
 }
 if(bad || !i || i>12)sys_error("trace: the game exits to map \"%.15s\", not a map name",stop->next_map);
 out[i]=0;
}
/* Unit `split` (engine/render/split.h) stays loaded for a match, from
 * before its map starts: every map start's closure counts its frames. */
static void split_load(void)
{
 if(!code_is_loaded("split")) { code_loading_begin(); code_load("split"); code_loading_end(); }
}
void b64_play_boot(const b64_route_t *route)
{
 /* the build's game against the route (code unit init, engine/test/init_play.c) */
 init_route_call.route=route; (void)code_run("init",INIT_OP_PLAY_CHECK);
 memset(&play,0,sizeof(play));
 play.players=1;
 play.every=route->play && route->every;
 b64_game_loading(1);
 b64_game_boot();
#if B64_SW
 /* Shadow Warrior's game_init checks the bound tile set's tables (to
  * tile 6143, sw-sim.md 5.2): tile set 0 bound here, after the tiles' boot
  * (Main, 2026-12-06); b64_front_begin's and the map's own binds of the
  * same set are then no-ops. */
 if(b64_pack_present())b64_tiles_bind(0);
#endif
 (void)b64_ui_section_load();   /* the message font (and the front end's look) */
 b64_msg_begin();
 game_init();
 booted=1;
 if(route->session) {
  game_session((int32_t)((route->session>>8)&0xffu),route->session&0xffu);
  log_printf("trace: session skill=%lu flags=%lu\n",(unsigned long)((route->session>>8)&0xffu),
             (unsigned long)(route->session&0xffu));
 }
 if(route->match) {
  /* the scene's match block, checked by unit split (a front-end scene's
   * gives the connected pads only) */
  game_match_t match; split_route_t a;
  split_load();
  a.op=SPLIT_ROUTE; a.route=route; a.match=&match;
  if(code_call("split",(uint32_t)(uintptr_t)&a))sys_error("trace: the scene's match block is refused");
  if(route->players)b64_play_match(&match); else b64_play_single();
 }
 b64_game_loading(0);
 play.drawn=route->play!=0;
 if(route->play) {
  b64_render_hooks_t hooks;
  hooks.sprites=sprites_hook; hooks.overlay=overlay_hook;
  b64_render_set_hooks(&hooks);
 }
}
void b64_play_match(const game_match_t *m)
{
 split_match_t a;
 /* unit split checks the match and gives it to the game */
 split_load();
 a.op=SPLIT_MATCH; a.match=m;
 (void)code_call("split",(uint32_t)(uintptr_t)&a);
 play.match=*m; play.matched=1; play.players=m->players;
 memset(play.held,0,sizeof(play.held));
}
void b64_play_single(void)
{
 if(code_is_loaded("split")) {
  uint32_t op=SPLIT_SINGLE;
  (void)code_call("split",(uint32_t)(uintptr_t)&op);
  code_loading_begin(); code_unload("split"); code_loading_end();
 }
 play.players=1; play.matched=0;
}
const game_match_t *b64_play_current_match(void) { return play.matched ? &play.match : NULL; }
int32_t b64_play_player_count(void) { return play.players; }

/* ---- online play (docs/design/net-qw.md 9.2, the QW client's loop) ---- */
static void online_hooks(void)
{
 b64_render_hooks_t hooks;
 hooks.sprites=sprites_hook; hooks.overlay=overlay_hook;
 b64_render_set_hooks(&hooks);
}
int b64_play_online_begin(const b64_qw_join_t *join)
{
#ifdef B64_SHARP
 b64_render_sharp=1;   /* measurement builds (B64_SHARP=1): online play drawn with TEXTURES SHARP too */
#endif
 if(!booted) {
  memset(&play,0,sizeof(play));
  b64_game_loading(1); b64_game_boot(); (void)b64_ui_section_load(); b64_msg_begin(); game_init(); b64_game_loading(0);
  booted=1;
 }
 if(play.matched)b64_play_single();
 play.players=1; play.drawn=1; play.online=1;
 online_hooks();
 return b64_qw_client_start(join);
}
void b64_play_online_tick(const game_input_t *in) { b64_qw_client_cmd(in); }
/* The server's map (8.1 step 2, 8.2): loaded and bound for drawing; the
 * thin map start (unit net) in place of game_map_start. */
void b64_play_online_receive(void (*before_load)(void))
{
 game_map_t map;
 b64_net_pump();
 b64_qw_client_receive();
 /* The join's first frame has placed the player: the start view's tiles
  * now, as b64_play_load does for a local map (the state change restarts
  * the frame loop's clock, b64_front_pass). */
 if(play.online_warm && b64_qw_client_state()==B64_QW_PLAYING) {
  play.online_warm=0; b64_play_warm();
  play.online_count=ONLINE_START_FRAMES; play.online_base=play.standins;
 }
 if(!b64_qw_call.load)return;
 b64_qw_call.load=0;
 if(before_load)before_load();
 memcpy(current,b64_qw_call.map,sizeof(current));
 b64_game_loading(1);
 b64_game_map(current,&map);
 b64_render_map();
 b64_msg_clear(); b64_msg_preload();
 b64_game_map_start(&map,b64_qw_thin_start);
 b64_game_loading(0);
 play.online_warm=1;
 restart_mark();
}
/* The local player's view at the render time; a frame without the world
 * (ui only) until the join is installed. */
void b64_play_online_draw(uint32_t tick,int32_t frac_q16,void (*ui)(void))
{
 int s=b64_qw_client_state();
 if(s!=B64_QW_PLAYING && s!=B64_QW_INTERRUPTED) { b64_gpu_counts_t c; b64_render_frame_2d(0,ui,&c); return; }
 b64_qw_present_begin(frac_q16);
 b64_play_draw(tick,ui,1);
 b64_qw_present_end();
}
/* BYE, then the game back to local mode at once (net-qw.md 9.5): the menus
 * after online play (NEW GAME, LOAD GAME, a match) call the game's local
 * services before any map load, and a thin game has no local state. */
void b64_play_online_end(void) { b64_qw_client_stop(); b64_qw_local(); }
void b64_trace_begin(const b64_route_t *route)
{
 b64_play_boot(route);
 b64_play_load(route->map);
 log_printf("trace: game %s map %s %s runs=%lu events=%lu ticks=%lu\n",route->game,route->map,
            route->play ? (route->runs ? "play input" : route->pads ? "play scripted" : "play pad") : "trace",
            (unsigned long)route->runs,
            (unsigned long)route->count,(unsigned long)route->ticks);
 b64_play_hash(0);
}
/* The frame target and the gate's limit of a play loop (tick + draw):
 * docs/architecture.md 4.2. */
#define LOOP_TARGET_US 33333u
#define LOOP_LIMIT_US 50000u
/* A loop's line (`play-loop:`): every loop of a frame-time scene, flushed
 * after the frame (outside the loop); in the real-time loop the loops over
 * the target and those with a map load, as frame lines. A loop with a load
 * is a loading screen: counted (loads), not timed. */
static void loop_record(uint32_t tick,uint32_t tick_us,uint32_t draw_us)
{
 uint32_t ticks=play.loop.open,loop=tick_us+draw_us;
#define LOOP_LINE "play-loop: tick=%lu ticks=%lu tick_us=%lu draw_us=%lu loop_us=%lu hash_us=%lu load=%lu\n",(unsigned long)tick, \
 (unsigned long)ticks,(unsigned long)tick_us,(unsigned long)draw_us,(unsigned long)loop,(unsigned long)play.loop.hash_us, \
 (unsigned long)play.loop.load
 if(play.every) { log_printf(LOOP_LINE); log_flush(); }
 else if(loop>LOOP_TARGET_US || play.loop.load)log_frame_printf(LOOP_LINE);
#undef LOOP_LINE
 if(play.loop.load)++play.loop.loads;
 else {
  ++play.loop.loops; play.loop.sum_us+=loop;
  ++play.loop.batches[ticks<B64_PACE_BATCH ? ticks : B64_PACE_BATCH];
  play.loop.over_target+=loop>LOOP_TARGET_US; play.loop.over_limit+=loop>LOOP_LIMIT_US;
  if(loop>play.loop.worst_us) {
   play.loop.worst_us=loop; play.loop.worst_at=tick; play.loop.worst_ticks=ticks;
   play.loop.worst_tick_us=tick_us; play.loop.worst_draw_us=draw_us;
  }
  if(tick_us>play.loop.tick_worst_us) { play.loop.tick_worst_us=tick_us; play.loop.tick_worst_at=tick; }
  if(draw_us>play.loop.draw_worst_us) { play.loop.draw_worst_us=draw_us; play.loop.draw_worst_at=tick; }
 }
 play.loop.open=play.loop.hash_us=play.loop.load=0;
}
void b64_play_loops(void)
{
 log_printf("play-loops: loops=%lu over_target=%lu over_limit=%lu mean_us=%lu worst_us=%lu worst_at=%lu worst_ticks=%lu "
            "worst_tick_us=%lu worst_draw_us=%lu tick_worst_us=%lu tick_worst_at=%lu draw_worst_us=%lu draw_worst_at=%lu "
            "loads=%lu dropped=%lu batches=%lu,%lu,%lu,%lu\n",
            (unsigned long)play.loop.loops,(unsigned long)play.loop.over_target,(unsigned long)play.loop.over_limit,
            (unsigned long)(play.loop.loops ? (uint32_t)(play.loop.sum_us/play.loop.loops) : 0u),
            (unsigned long)play.loop.worst_us,(unsigned long)play.loop.worst_at,(unsigned long)play.loop.worst_ticks,
            (unsigned long)play.loop.worst_tick_us,(unsigned long)play.loop.worst_draw_us,
            (unsigned long)play.loop.tick_worst_us,(unsigned long)play.loop.tick_worst_at,
            (unsigned long)play.loop.draw_worst_us,(unsigned long)play.loop.draw_worst_at,
            (unsigned long)play.loop.loads,(unsigned long)play.loop.dropped,
            (unsigned long)play.loop.batches[1],(unsigned long)play.loop.batches[2],(unsigned long)play.loop.batches[3],
            (unsigned long)play.loop.batches[4]);
 log_flush();
}
/* A frame's counts (and its time on the cart) as one log line, with the
 * first view's tint alpha; a per-frame statistic: it yields to every other
 * line, and the next flush counts the ones the log did not keep
 * (engine/core/log.c). The gate's frame limit: docs/architecture.md 4.2. */
#define FRAME_LIMIT_US 50000u
static void frame_line(const char *tag,uint32_t tick,const b64_render_stats_t *s,unsigned tint)
{
 log_frame_printf("%s: tick=%lu frame_us=%lu build_us=%lu collect_us=%lu submit_us=%lu surface_us=%lu bind_us=%lu geometry_us=%lu "
            "sectors=%lu sprites=%lu dropped=%lu dropped_px=%lu items=%lu polygons=%lu uploads=%lu palettes=%lu upload_bytes=%lu standins=%lu held=%lu "
            "hits=%lu misses=%lu evictions=%lu denied=%lu requests=%lu resident=%lu working=%lu tint=%u\n",tag,
            (unsigned long)tick,(unsigned long)s->gpu.done_us,(unsigned long)s->build_us,(unsigned long)s->collect_us,
            (unsigned long)s->submit_us,(unsigned long)s->surface_us,(unsigned long)s->bind_us,(unsigned long)s->geometry_us,
            (unsigned long)s->sectors,(unsigned long)s->sprites,(unsigned long)s->effects_dropped,(unsigned long)s->effects_px,
            (unsigned long)s->items,
            (unsigned long)s->gpu.polygons,
            (unsigned long)s->gpu.texture_uploads,(unsigned long)s->gpu.palette_uploads,(unsigned long)s->gpu.upload_bytes,
            (unsigned long)s->standins,(unsigned long)s->held,(unsigned long)s->tiles.hits,(unsigned long)s->tiles.misses,
            (unsigned long)s->tiles.evictions,(unsigned long)s->tiles.denied,(unsigned long)s->tiles.requests,
            (unsigned long)s->tiles.resident_bytes,(unsigned long)s->tiles.frame_bytes,tint);
}
/* Draw the frame: the game's camera, the world, the game's 2D layer, then ui.
 * Every frame over the gate's 50 ms is logged (`play-over:`, cart); the
 * host logs every frame's counts with B64_FRAME_LOG set (`play-frame:`).
 * The host flushes after them, so it keeps every one; the cart flushes
 * only at events (a flush costs frame time) and keeps those a quarter of
 * the log ring has room for between flushes (`log: D bytes dropped, S
 * frame lines suppressed` counts the rest). */
void b64_play_draw(uint32_t tick,void (*ui)(void),int game_2d)
{
 b64_view_t v[GAME_PLAYERS_MAX]; b64_render_stats_t stats; int32_t k;
 uint32_t tick_us=play.loop.open ? sys_time_us()-play.loop.t0-play.loop.hash_us : 0u;
#ifdef B64_HOST
 static int every=-1;
 if(every<0)every=getenv("B64_FRAME_LOG")!=NULL;
#endif
 for(k=0;k<play.players;++k)view_of(k,&v[k]);
#ifdef B64_HOST
 {
  /* B64_VIEW_AT=FIRST,LAST,X,Y,Z,ANG,HORIZ,SECT: player 1's camera at
   * that place over ticks FIRST..LAST, the world the game's (host
   * diagnostics: a fixed camera on something the game moves). */
  static int on=-1; static long a[8];
  if(on<0) { const char *e=getenv("B64_VIEW_AT"); on=e && sscanf(e,"%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld",&a[0],&a[1],&a[2],&a[3],&a[4],&a[5],&a[6],&a[7])==8; }
  if(on && (long)tick>=a[0] && (long)tick<=a[1]) {
   v[0].x=(int32_t)a[2]; v[0].y=(int32_t)a[3]; v[0].z=(int32_t)a[4];
   v[0].ang_q16=(int32_t)(a[5]<<16); v[0].horiz_q16=(int32_t)(a[6]<<16); v[0].sect=(int32_t)a[7];
  }
 }
 b64_statlog_check(0);
#endif
 play.ui=ui; play.game_2d=game_2d;
 if(play.players>1)b64_render_views(v,(uint32_t)play.players,&stats);
 else b64_render_frame(&v[0],&stats);
#ifdef B64_HOST
 b64_statlog_check(0);
#endif
 play.ui=NULL;
 ++play.frames; play.last_us=stats.gpu.done_us; play.standins+=stats.standins; play.last=stats.gpu;
 if(play.online_count && !--play.online_count)
  log_printf("play: online start frames=%lu standins=%lu\n",(unsigned long)ONLINE_START_FRAMES,(unsigned long)(play.standins-play.online_base));
#if B64_SW
 play.tile_requests+=stats.tiles.requests; play.tile_bytes+=stats.tiles.request_bytes; play.tile_evictions+=stats.tiles.evictions;
 if(stats.tiles.frame_bytes>play.working_max) { play.working_max=stats.tiles.frame_bytes; play.working_tick=tick; }
 play.draw_sum_us+=stats.gpu.done_us;
#endif
 play.sprites_held+=stats.held; play.vanished+=stats.vanished; play.vanished_anim+=stats.vanished_anim;
 play.short_views+=stats.short_views; play.short_frames+=stats.short_views!=0u;
 play.effects_dropped+=stats.effects_dropped; play.effects_frames+=stats.effects_dropped!=0;
 if(stats.effects_dropped>play.effects_max)play.effects_max=stats.effects_dropped;
 if(stats.effects_px>play.effects_px)play.effects_px=stats.effects_px;
 if(stats.gpu.done_us>=play.worst_us) { play.worst_us=stats.gpu.done_us; play.worst_tick=tick; play.worst=stats; }
 if(stats.gpu.done_us>FRAME_LIMIT_US)frame_line("play-over",tick,&stats,v[0].tint_a);
#ifdef B64_HOST
 if(every) {
  frame_line("play-frame",tick,&stats,v[0].tint_a);
  log_frame_printf("play-cam: tick=%lu x=%ld y=%ld z=%ld ang=%ld horiz=%ld sect=%ld\n",(unsigned long)tick,(long)v[0].x,(long)v[0].y,
                   (long)v[0].z,(long)(v[0].ang_q16>>16),(long)(v[0].horiz_q16>>16),(long)v[0].sect);
 }
 {
  /* B64_SHOT_TICKS=FIRST,LAST,STEP: a picture of every STEPth frame's tick
   * in FIRST..LAST as B64_SHOT_DIR/tNNNNN.ppm (host diagnostics). */
  static long first=-1,last,step; static const char *dir;
  if(first==-1) {
   const char *e=getenv("B64_SHOT_TICKS"); dir=getenv("B64_SHOT_DIR");
   first=-2;
   if(e && dir && sscanf(e,"%ld,%ld,%ld",&first,&last,&step)!=3)first=-2;
   if(step<1)step=1;
  }
  if(first>=0 && (long)tick>=first && (long)tick<=last && !(((long)tick-first)%step)) {
   char path[512];
   snprintf(path,sizeof(path),"%s/t%05lu.ppm",dir,(unsigned long)tick);
   (void)sys_shot(path);
  }
 }
 if(every || stats.gpu.done_us>FRAME_LIMIT_US)log_flush();
#endif
 if(play.loop.open)loop_record(tick,tick_us,stats.gpu.done_us);
 if(b64_pcprof_drawn)b64_pcprof_drawn();
}
/* The start picture's frames at most: the tile cache fills from the cart
 * within the read budget per frame (docs/architecture.md 4.2). */
#define START_FRAMES 60u
void b64_play_tick(const game_input_t *input,int32_t count)
{
 uint32_t due=b64_tick_due_us,etick=b64_eng_state()->tick,now;
 if(b64_pcprof_tick)b64_pcprof_tick(0);
 now=sys_time_us();
 if(!play.loop.open++)play.loop.t0=now;
 /* Ticks the real-time loop dropped (D22) before this one: the due times
  * of game ticks in consecutive scene ticks are a tick apart, more by one
  * tick per dropped tick, unless the clock started again between them. */
 if(play.loop.clocked && etick==play.loop.etick+1u && play.loop.mark_etick!=play.loop.etick) {
  uint32_t gap=due-play.loop.due;
  if(gap<0x80000000u && gap/B64_FRAME_US>1u)play.loop.dropped+=gap/B64_FRAME_US-1u;
 }
 play.loop.clocked=1; play.loop.due=due; play.loop.etick=etick;
 game_tick(input,count);
#ifdef B64_HOST
 b64_statlog_check(1);
#endif
 if(b64_pcprof_tick)b64_pcprof_tick(1);
}
int32_t b64_play_stop(game_stop_t *stop)
{
 memset(stop,0,sizeof(*stop));
 game_stop_info(stop);
 return stop->reason;
}
void b64_play_carry(const game_stop_t *stop,const char *first,uint32_t tick)
{
 char next[16];
 switch(stop->reason) {
 case GAME_STOP_NONE: break;
 case GAME_STOP_RESTART:
  log_printf("trace: restart map %s after tick %lu\n",current,(unsigned long)tick);
  b64_play_load(current); break;
 case GAME_STOP_EPISODE_END:
  log_printf("trace: episode end, back to map %s after tick %lu\n",first,(unsigned long)tick);
  b64_play_load(first); break;
 case GAME_STOP_EXIT_NORMAL: case GAME_STOP_EXIT_SECRET:
 case GAME_STOP_MATCH_END:
  map_name(stop,next);
  if(stop->reason!=GAME_STOP_MATCH_END)
   log_printf("trace: %s exit to map %s after tick %lu\n",stop->reason==GAME_STOP_EXIT_SECRET ? "secret" : "normal",
              next,(unsigned long)tick);
  else {
   /* a scene: the match again on the map the game names (the same map,
    * D23: no rotation), scores reset by a new game_new_match */
   if(!play.matched)sys_error("trace: match end after tick %lu without a match",(unsigned long)tick);
   log_printf("trace: match end, again on map %s after tick %lu\n",next,(unsigned long)tick);
   b64_game_loading(1); b64_play_match(&play.match); b64_game_loading(0);
  }
  b64_play_load(next); break;
 default: sys_error("trace: the game stopped with reason %ld after tick %lu",(long)stop->reason,(unsigned long)tick);
 }
}
int b64_trace_tick(const b64_route_t *route,uint32_t tick)
{
 game_input_t input[GAME_PLAYERS_MAX]; game_stop_t stop; int32_t k; int stopped=0;
 /* Player k: pad k (the route's port-k events in a scripted scene), or
  * player k's input runs. Of two game ticks in one engine tick the second
  * sees the pad as held (no press actions, sw-sim.md 2.3). */
 for(k=0;k<play.players;++k) {
  if(route->play && !route->runs) {
   b64_input_t pad=route->pads ? route->inputs[k] : b64_input_read((unsigned)k);
   b64_input_game(pad,play.held[k],&input[k]); play.held[k]=pad.buttons;
#if B64_PC
   if(!route->pads)sys_pad_game((unsigned)k,&input[k]);
#endif
  } else b64_route_game_input(route,(uint32_t)k,tick,&input[k]);
 }
 /* The map start's picture: the state before game tick 1, drawn until its
  * tiles are resident (drawing does not change the simulation). */
 if(route->play && route->start && tick==1) {
  /* Not play frames: the play line's counts and worst frame leave them out. */
  uint32_t frames=0,standins,worst_us=play.worst_us,worst_tick=play.worst_tick,counted=play.frames,all=play.standins;
  uint32_t short_frames=play.short_frames,short_views=play.short_views;
  b64_render_stats_t worst=play.worst;
  /* Each is a frame of its own: a new cart read allowance (architecture
   * 4.2; without it the reads stalled after the first frame's 32 KiB). */
  do {
   b64_io_frame(); standins=play.standins; b64_play_draw(0,NULL,1); standins=play.standins-standins;
  } while(++frames<START_FRAMES && standins);
  play.worst_us=worst_us; play.worst_tick=worst_tick; play.frames=counted; play.standins=all; play.worst=worst;
  play.short_frames=short_frames; play.short_views=short_views;
  log_printf("play: start view=%ld,%ld,%ld ang_q16=%ld horiz_q16=%ld sect=%ld frames=%lu standins=%lu frame_us=%lu\n",(long)play.views[0].x,
             (long)play.views[0].y,(long)play.views[0].z,(long)play.views[0].ang_q16,(long)play.views[0].horiz_q16,(long)play.views[0].sect,
             (unsigned long)frames,(unsigned long)standins,(unsigned long)play.last_us);
  if(sys_shot_index(play.shots++)<0)sys_error("play: start picture failed");
  /* Those frames were loading, not owed game time. */
  restart_mark();
 }
 b64_play_tick(input,play.players);
 if(b64_play_stop(&stop)) { b64_play_carry(&stop,route->map,tick); stopped=1; }
 /* The state hash costs about 128 ms a tick on the cart: a play scene may
  * log it on every Nth tick only (`hash every N`; 0: the last tick). A
  * frame-time scene logs it after the tick's frame, outside the loop it
  * times (the frame does not change the state). */
 if(tick<=route->ticks && (tick==route->ticks || (route->hash_every && !(tick%route->hash_every)))) {
  if(play.every)play.hash_due=tick+1u; else b64_play_hash(tick);
 }
 if(tick==route->ticks) {
  /* The simulation's texel queries (engine/res/masks.c) over the scene. */
  b64_masks_stats_t m; b64_masks_stats(&m);
  log_printf("masks: queries=%lu misses=%lu read_bytes=%lu outside=%lu\n",(unsigned long)m.queries,(unsigned long)m.misses,
             (unsigned long)m.bytes,(unsigned long)build_texel_outside());
 }
 if(!route->play)return stopped;
 ++play.undrawn;
 if(route->shot)b64_scene_mark(B64_SCENE_DRAW);
 return stopped;
}
void b64_trace_draw(const b64_route_t *route,uint32_t tick)
{
 /* The ticks run since the last frame that no frame showed. */
 if(play.undrawn)play.skips+=play.undrawn-1u;
 play.undrawn=0;
 b64_play_draw(tick,NULL,1);
 if(play.hash_due) { b64_play_hash(play.hash_due-1u); play.hash_due=0; }
 /* The route's pictures (`at T shot NAME`): the frame of this tick, in order. */
 if(route->shot) {
  const b64_gpu_counts_t *c=&play.last;
  log_printf("play: shot %lu tick %lu frame_us=%lu triangles=%lu uploads=%lu palettes=%lu tints=%lu command_bytes=%lu\n",
             (unsigned long)play.shots,(unsigned long)tick,(unsigned long)c->done_us,(unsigned long)c->triangles,
             (unsigned long)c->texture_uploads,(unsigned long)c->palette_uploads,(unsigned long)c->tints,
             (unsigned long)c->command_bytes);
  if(sys_shot_index(play.shots++)<0)sys_error("play: picture %lu failed",(unsigned long)play.shots-1u);
  /* SCREEN EDGE (test/run/hudedge-checks.py): the setting and where the
   * message lines began */
  log_printf("hud: shot %lu edge=%u,%u msg_left=%ld\n",(unsigned long)play.shots-1u,(unsigned)b64_draw2d_edge_x,
             (unsigned)b64_draw2d_edge_y,(long)b64_msg_left);
 }
 if(tick==route->ticks) {
  log_printf("play: ticks=%lu frames=%lu skipped=%lu worst_frame_us=%lu at_tick=%lu standins=%lu shots=%lu view=%ld,%ld,%ld sect=%ld "
             "short_frames=%lu short_views=%lu held=%lu vanished=%lu vanished_anim=%lu\n",
             (unsigned long)tick,(unsigned long)play.frames,(unsigned long)play.skips,(unsigned long)play.worst_us,
             (unsigned long)play.worst_tick,(unsigned long)play.standins,(unsigned long)play.shots,(long)play.views[0].x,(long)play.views[0].y,
             (long)play.views[0].z,(long)play.views[0].sect,(unsigned long)play.short_frames,(unsigned long)play.short_views,
             (unsigned long)play.sprites_held,(unsigned long)play.vanished,
             (unsigned long)play.vanished_anim);
  /* The effects' detail (docs/design/render.md 10), start frames included. */
  log_printf("play-effects: dropped=%lu frames=%lu most=%lu largest_px=%lu\n",(unsigned long)play.effects_dropped,
             (unsigned long)play.effects_frames,(unsigned long)play.effects_max,(unsigned long)play.effects_px);
#ifdef B64_STANDIN_LOG
  { extern void r_standin_flush(void); r_standin_flush(); }
#endif
  {
   /* Tiles the cart's pack lacks (tools/cook/carts.py; must be 0; music: snd-music missing). */
   b64_tile_stats_t ts;
   b64_tiles_stats(&ts);
   log_printf("play-res: absent_tiles=%lu\n",(unsigned long)ts.absent);
#if B64_SW
   /* the tile cache over every frame drawn (a start picture's frames
    * included), the half-resolution set's measurements (n64-tiles.md 6) */
   log_printf("play-tiles: frames=%lu standins=%lu requests=%lu request_bytes=%lu evictions=%lu working_max=%lu at_tick=%lu "
              "resident=%lu arena=%lu layer_reads=%lu draw_mean_us=%lu\n",(unsigned long)play.frames,
              (unsigned long)play.standins,(unsigned long)play.tile_requests,(unsigned long)play.tile_bytes,
              (unsigned long)play.tile_evictions,(unsigned long)play.working_max,(unsigned long)play.working_tick,
              (unsigned long)ts.resident_bytes,(unsigned long)ts.arena_bytes,(unsigned long)ts.layer_reads,
              (unsigned long)(play.frames ? play.draw_sum_us/play.frames : 0u));
#endif
  }
  {
   const b64_render_stats_t *w=&play.worst;
   log_printf("play-worst: tick=%lu frame_us=%lu build_us=%lu flood_us=%lu collect_us=%lu sort_us=%lu submit_us=%lu "
              "surface_us=%lu bind_us=%lu geometry_us=%lu poly_us=%lu material_us=%lu gpu_submit_us=%lu\n",
              (unsigned long)play.worst_tick,(unsigned long)w->gpu.done_us,(unsigned long)w->build_us,(unsigned long)w->flood_us,
              (unsigned long)w->collect_us,(unsigned long)w->sort_us,(unsigned long)w->submit_us,(unsigned long)w->surface_us,
              (unsigned long)w->bind_us,(unsigned long)w->geometry_us,(unsigned long)w->gpu.poly_us,(unsigned long)w->gpu.material_us,
              (unsigned long)w->gpu.submit_us);
   log_printf("play-worst-counts: sectors=%lu walls=%lu sprites=%lu culled=%lu portals=%lu items=%lu polygons=%lu triangles=%lu "
              "uploads=%lu palettes=%lu upload_bytes=%lu command_bytes=%lu standins=%lu dropped=%lu\n",
              (unsigned long)w->sectors,(unsigned long)w->walls,(unsigned long)w->sprites,(unsigned long)w->sprites_culled,
              (unsigned long)w->portals,(unsigned long)w->items,(unsigned long)w->gpu.polygons,(unsigned long)w->gpu.triangles,
              (unsigned long)w->gpu.texture_uploads,(unsigned long)w->gpu.palette_uploads,(unsigned long)w->gpu.upload_bytes,
              (unsigned long)w->gpu.command_bytes,(unsigned long)w->standins,(unsigned long)w->effects_dropped);
  }
  b64_play_loops();
  log_flush();
  /* Without route pictures, the last frame is the scene's picture. */
  if(!play.shots && sys_shot_index(0)<0)sys_error("play: picture failed");
 }
}
