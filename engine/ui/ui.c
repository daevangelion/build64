/* SPDX-License-Identifier: MIT */
/* The front end's driver (include/b64/ui.h), resident: a front-end scene
 * (route `game NAME front`) from the title through new game, play, pause,
 * save, load and level end. The screens are code unit `front`, the save
 * store and codec code unit `save` (docs/formats/n64-save.md); both are
 * loaded at the title and while the game is paused, never across a map
 * start (a map start keeps ENG_CODE_FRAMES_FREE code frames free and
 * these two live in them).
 *
 * A save (docs/formats/n64-save.md section 3) holds the game's stream as
 * its difference from the stream the same map gives right after
 * game_new + game_map_start (the base), compressed. The stream (hundreds
 * of KiB) is held in the tile cache's arena, lent for the operation:
 *   save  game_save -> S in the arena; map reloaded (the base is live);
 *         the base streamed (game_save_sink) XOR into S -> D; D encoded;
 *         the base streamed XOR again -> S; game_load(S); the payload
 *         written to the slot over the next frames; the arena given back
 *   load  payload read and decoded -> D; game_new, map loaded (the base
 *         is live); the base streamed XOR into D -> S; checks; game_load
 * The info block of a copy names the map, episode, level, skill, game
 * ticks, stream bytes and the CRC-32 of the base and of S: a load whose
 * rebuilt base or stream differs is refused.
 *
 * Local multiplayer (docs/architecture.md D23): MULTIPLAYER on the main
 * menu edits a match (b64_ui.mp), the join screen starts it once every
 * player's controller is connected (players on ports 1..n); the game then
 * reads pad k for player k, any player's START pauses (the pause menu
 * reads that player's pad; saving and loading are greyed out), a frag or
 * time limit ends the match on the match-end screen (game_match_stats),
 * from which START plays the same match again and B quits to the title. */
#include <string.h>
#include "b64/ui.h"
#include "b64/save.h"
#include "b64/game.h"
#include "b64/eng.h"
#include "b64/in.h"
#include "b64/code.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/tiles.h"
#include "b64/render.h"
#include "b64/snd.h"
#include "b64/engine.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "engine/test/play.h"
#include "engine/res/glue.h"
#include "engine/ui/msg.h"
#include "engine/render/split.h"
#include "build_id.h" /* B64_TEST: the save controls (probes save-cut, save-corrupt) */
#define UI_SECTION_ID 38u
#define UI_SECTION_MAX 8192u
#define INFO_VERSION 1u
#define WRITE_BUDGET_US 8000u
/* The game's front-end services (include/b64/game.h); weak so that a build
 * without a game links, and a front-end scene then fails closed. */
extern uint32_t game_save(uint8_t *buffer, uint32_t capacity) __attribute__((weak));
extern int game_load(const uint8_t *buffer, uint32_t bytes) __attribute__((weak));
extern uint32_t game_save_sink(void (*sink)(const uint8_t *bytes, uint32_t count, void *ctx), void *ctx) __attribute__((weak));
extern void game_new(int32_t episode, int32_t skill) __attribute__((weak));
extern int32_t game_episode_count(void) __attribute__((weak));
extern const char *game_episode_title(int32_t e) __attribute__((weak));
extern const char *game_episode_first_map(int32_t e) __attribute__((weak));
extern int32_t game_level_count(int32_t e) __attribute__((weak));
extern const char *game_level_map(int32_t e, int32_t l) __attribute__((weak));
extern const char *game_level_title(int32_t e, int32_t l) __attribute__((weak));
extern int32_t game_skill_count(void) __attribute__((weak));
extern const char *game_skill_name(int32_t s) __attribute__((weak));
extern void game_level_stats(game_level_stats_t *out) __attribute__((weak));
b64_ui_t b64_ui;
enum { M_TITLE, M_PLAY, M_PAUSE, M_STATS, M_SAVE, M_WRITE, M_LOAD, M_MATCH_END };
static struct {
 const b64_route_t *route;
 int mode, pause_pending, have_map;
 /* held, stick: the menus' pad (port menu_port: the player who paused a
  * match, else pad 1); latched, game_held: one player's game; pads: a
  * match's players (code unit split, engine/ui/split.c) */
 uint16_t held, stick, latched, game_held;
 unsigned menu_port;
 split_pad_state_t pads;
 uint32_t game_ticks, clock, frames, shots, scene_tick;
 int32_t episode, level, skill;
 game_stop_t stop;
 /* The save or load in progress. */
 uint32_t slot, arena_bytes, raw, payload, write_start, write_frames;
 uint8_t *arena;
 uint8_t info[B64_SAVE_INFO_BYTES];
 /* The tests' controls (B64_PROBE_SAVE_CUT, _CORRUPT): writes so far. */
 uint32_t writes, control_crc;
 uint8_t section[UI_SECTION_MAX] __attribute__((aligned(16)));
} ui;
static void be32w(uint8_t *p,uint32_t v) { p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }
int b64_ui_section_load(void)
{
 b64_file_t file;
 if(!b64_pack_has(UI_SECTION_ID)) { b64_ui.section=NULL; b64_ui.section_bytes=0; return 0; }
 b64_pack_find(UI_SECTION_ID,&file);
 if(file.size>UI_SECTION_MAX)sys_error("ui: UI section of %lu bytes, room %lu",(unsigned long)file.size,(unsigned long)UI_SECTION_MAX);
 b64_pack_load(UI_SECTION_ID,ui.section,UI_SECTION_MAX);
 b64_ui.section=ui.section; b64_ui.section_bytes=file.size;
 return 1;
}
static void copy_name(char *dst,const char *src)
{ uint32_t i=0; if(src)for(;i<B64_UI_NAME-1u && src[i];++i)dst[i]=src[i]; dst[i]=0; }
/* Pad `port` of the tick: the route's events in a scripted scene, else the
 * controller. */
static b64_input_t pad_of(unsigned port)
{
 if(ui.route->pads)return port ? ui.route->inputs[port] : b64_eng_state()->input;
 return b64_input_read(port);
}
/* The stick past half counts as the D-pad in the menus: one press when it
 * crosses, as a button going down (held, it does not repeat). */
static uint16_t stick_of(b64_input_t pad)
{
 uint16_t stick=0;
 if(pad.y>40)stick|=B64_PAD_UP; else if(pad.y< -40)stick|=B64_PAD_DOWN;
 if(pad.x>40)stick|=B64_PAD_RIGHT; else if(pad.x< -40)stick|=B64_PAD_LEFT;
 return stick;
}
/* Units: wanted while a menu is up or a save runs; never across a map start. */
static int want_units(void) { return ui.mode!=M_PLAY; }
static void planner(uint32_t frame,void *context)
{
 (void)frame; (void)context;
 if(!want_units()) {
  if(code_is_loaded("front"))code_unload("front");
  if(code_is_loaded("save"))code_unload("save");
  return;
 }
 /* One load per frame: a synchronous pack read, which needs engine/io
  * idle; the reads the last frame left in flight land first (on the cart
  * they still are here). */
 if(!code_is_loaded("front") || !code_is_loaded("save"))b64_io_drain();
 if(!code_is_loaded("front"))code_load("front");
 else if(!code_is_loaded("save"))code_load("save");
}
static int units_ready(void) { return code_is_loaded("front") && code_is_loaded("save"); }
static void units_off(void)
{
 code_loading_begin();
 if(code_is_loaded("front"))code_unload("front");
 if(code_is_loaded("save"))code_unload("save");
 code_loading_end();
}
static void units_on(void)
{
 code_loading_begin();
 b64_io_drain();
 if(!code_is_loaded("front"))code_load("front");
 if(!code_is_loaded("save"))code_load("save");
 code_loading_end();
}
/* A save or a load runs the game's save services (game_new, game_save,
 * game_save_sink, game_load) with `save` alone loaded: the frames `front`
 * leaves are the game's for its transient units (eng_code_run). The planner
 * loads `front` again on the next frame of a menu. */
static void front_off(void)
{
 code_loading_begin();
 if(code_is_loaded("front"))code_unload("front");
 code_loading_end();
}
static void save_on(void)
{
 code_loading_begin();
 b64_io_drain();
 if(!code_is_loaded("save"))code_load("save");
 code_loading_end();
}
static void open_screen(int screen)
{
 b64_ui.screen=(uint8_t)screen; b64_ui.action=B64_UI_NONE;
 (void)code_call("front",B64_UI_OP_OPEN);
 /* The screens' tiles now, so that their first frame is whole: synchronous
  * pack reads, after the reads in flight land. */
 b64_io_drain(); (void)code_call("front",B64_UI_OP_PRELOAD);
}
/* Back to the title: the map's voices, ambient sources and music end with
 * it (the game is not told), so the title is as silent as at boot. */
static void to_title(void)
{
 eng_snd_stop_all(); eng_snd_ambient_clear(); eng_snd_music(0,0);
 ui.mode=M_TITLE; open_screen(B64_UI_TITLE);
}
static void apply_options(void)
{
 const b64_ui_options_t *o=&b64_ui.options;
 eng_snd_volume((int32_t)o->fx*17,(int32_t)o->music*17);
 log_printf("ui: options fx=%u music=%u layout=%u turn=%u look=%u (volume fx=%ld music=%ld of 255)\n",o->fx,o->music,
            o->layout,o->turn,o->look,(long)o->fx*17,(long)o->music*17);
 log_flush();
}
/* The slot list for the screens, from the store's table and the info blocks. */
static void refresh_slots(void)
{
 b64_save_slot_t s[B64_SAVE_SLOTS]; uint32_t i;
 memset(b64_ui.slot,0,sizeof(b64_ui.slot));
 if(!b64_ui.has_medium)return;
 b64_save_slots(s);
 for(i=0;i<B64_SAVE_SLOTS;++i) {
  b64_ui_slot_t *d=&b64_ui.slot[i];
  d->state=s[i].state;
  if(s[i].state==B64_SAVE_EMPTY)continue;
  d->episode=s[i].info[16]; d->level=s[i].info[17]; d->skill=s[i].info[18];
  d->ticks=b64_be32(s[i].info+20);
  memcpy(d->map,s[i].info,B64_UI_MAP-1u); d->map[B64_UI_MAP-1u]=0;
  memcpy(d->title,s[i].info+36,B64_UI_NAME); d->title[B64_UI_NAME-1u]=0;
  log_printf("ui: slot %lu state=%u seq=%lu bytes=%lu map=%.16s ticks=%lu\n",(unsigned long)i,s[i].state,
             (unsigned long)s[i].seq,(unsigned long)s[i].bytes,(const char *)s[i].info,(unsigned long)d->ticks);
 }
 log_flush();
}
void b64_front_begin(const b64_route_t *route)
{
 int32_t e,n;
 if(!game_save || !game_load || !game_save_sink || !game_new || !game_episode_count || !game_episode_title ||
    !game_episode_first_map || !game_level_count || !game_level_map || !game_level_title || !game_skill_count ||
    !game_skill_name || !game_level_stats)
  sys_error("ui: the game %s lacks the front-end services of b64/game.h",route->game);
 memset(&ui,0,sizeof(ui)); memset(&b64_ui,0,sizeof(b64_ui));
 ui.route=route;
 if(!B64_TEST && (route->probe==B64_PROBE_SAVE_CUT || route->probe==B64_PROBE_SAVE_CORRUPT))
  sys_error("ui: save probe %lu requires B64_TEST=1",(unsigned long)route->probe);
 b64_play_boot(route);   /* loads the UI section (b64_ui_section_load) */
 if(!b64_ui.section)sys_error("ui: the pack has no UI section %lu (n64_pack --ui)",(unsigned long)UI_SECTION_ID);
 b64_tiles_bind(0);
 /* The game's level table. */
 n=game_episode_count(); if(n>(int32_t)B64_UI_EPISODES)n=(int32_t)B64_UI_EPISODES;
 b64_ui.episodes=(uint8_t)(n>0 ? n : 0);
 for(e=0;e<n;++e) {
  int32_t levels=game_level_count(e);
  copy_name(b64_ui.episode[e],game_episode_title(e));
  b64_ui.levels[e]=(uint8_t)(levels<0 ? 0 : levels>255 ? 255 : levels);
 }
 n=game_skill_count(); if(n>(int32_t)B64_UI_SKILLS)n=(int32_t)B64_UI_SKILLS;
 b64_ui.skills=(uint8_t)(n>0 ? n : 0);
 for(e=0;e<n;++e)copy_name(b64_ui.skill[e],game_skill_name(e));
 b64_ui.skill_default=(uint8_t)(b64_ui.skills/2u);
 b64_ui.options.fx=12; b64_ui.options.music=12; b64_ui.options.layout=0; b64_ui.options.turn=5; b64_ui.options.look=5;
 /* the connected pads (the match's defaults: the front unit, engine/ui/front_menu.c) */
 b64_ui.pads=(uint8_t)(route->pads ? route->pad_mask : b64_input_connected());
 units_on();
 b64_ui.has_medium=b64_save_mount()==0;
 refresh_slots();
 code_set_frame_handler(planner,NULL);
 apply_options();
 ui.mode=M_TITLE; open_screen(B64_UI_TITLE);
 log_printf("ui: front end game %s episodes=%u skills=%u medium=%u section=%lu scripted=%u\n",route->game,b64_ui.episodes,
            b64_ui.skills,b64_ui.has_medium,(unsigned long)b64_ui.section_bytes,route->pads ? 1u : 0u);
 log_flush();
}
/* ---- the game ---- */
static void start_play(void)
{
 ui.mode=M_PLAY;
 /* Buttons held when play starts (the menu's last press; in a match every
  * pad's at the first game tick) reach the game only after they are let go. */
 ui.latched=ui.held; ui.game_held=0;
 ui.pads.fresh=1; ui.menu_port=0;
}
static void load_map(const char *name)
{
 units_off();
 b64_play_load(name); ui.have_map=1;
}
/* The state hash line of a game tick (test/run/m5-checks.py): scripted
 * scenes only, on the game ticks of the route's interval (`hash every N`:
 * the multiples of N, 0 the new game's tick 0 only; default every tick).
 * It costs about 140 ms on the cart (E4M5), more than four game ticks: the
 * game played from the pad could not keep 30 Hz with it, and a scripted
 * scene that must run at the game's own pace (tools/video) thins it. */
static void hash(uint32_t tick)
{
 uint32_t n=ui.route->hash_every;
 if(ui.route->pads && (n ? !(tick%n) : !tick))b64_play_hash(tick);
}
static void new_game(int32_t episode,int32_t skill)
{
 b64_play_single(); b64_ui.match=0;
 ui.episode=episode; ui.level=0; ui.skill=skill; ui.game_ticks=0;
 log_printf("ui: new game episode=%ld skill=%ld map %s\n",(long)episode,(long)skill,game_episode_first_map(episode));
 log_flush();
 units_off();
 game_new(episode,skill);
 load_map(game_episode_first_map(episode));
 hash(0);
 start_play();
}
/* ---- local multiplayer (the screens, the match's checks and its
 * game_match_t: unit front) ---- */
static void match_begin(const game_match_t *g)
{
 const char *map=game_level_map(g->episode,g->level);
 if(!map)sys_error("ui: no map for episode %ld level %ld",(long)g->episode,(long)g->level);
 ui.episode=g->episode; ui.level=g->level; ui.skill=g->skill; ui.game_ticks=0;
 b64_game_loading(1); b64_play_match(g); b64_game_loading(0);
 b64_ui.match=1;
 load_map(map);
 hash(0);
 start_play();
}
/* To the title (pad 1 runs the menus again); out of a match, one player's
 * game again. */
static void leave(void)
{
 ui.menu_port=0;
 if(b64_ui.match) { b64_play_single(); b64_ui.match=0; ui.have_map=0; }
 to_title();
}
/* The level the loaded map is, in the game's table (-1 when not listed). */
static int32_t level_of(const char *map)
{
 int32_t l,n=game_level_count(ui.episode);
 for(l=0;l<n;++l) {
  const char *m=game_level_map(ui.episode,l); uint32_t i=0;
  if(!m)continue;
  while(m[i] && map[i] && (m[i]|32)==(map[i]|32))++i;
  if(!m[i] && !map[i])return l;
 }
 return -1;
}
static void game_input_of(b64_input_t pad,game_input_t *in)
{
 const b64_ui_options_t *o=&b64_ui.options;
 uint16_t b=pad.buttons&(uint16_t)~ui.latched&(uint16_t)~B64_PAD_START;
 if(o->layout==1) {
  uint16_t z=b&B64_PAD_Z,r=b&B64_PAD_R;
  b=(uint16_t)((b&~(B64_PAD_Z|B64_PAD_R))|(z ? B64_PAD_R : 0)|(r ? B64_PAD_Z : 0));
 }
 pad.buttons=b;
 b64_input_game(pad,ui.game_held,in); ui.game_held=b;
 in->turn=in->turn*(int32_t)o->turn/5;
 in->look=in->look*(int32_t)o->look/5;
}
static void ticked(void);
static void play_tick(b64_input_t pad,uint16_t pressed)
{
 game_input_t in;
 /* A pause logs the play loops so far (the pad smoke's log has no end). */
 if(pressed&B64_PAD_START) { ui.mode=M_PAUSE; ui.pause_pending=1; b64_play_loops(); return; }
 game_input_of(pad,&in);
 b64_play_tick(&in,1); ticked();
}
/* A match's game tick (unit split): any player's START pauses, that
 * player's pad then runs the menu. */
static void match_tick(b64_input_t pad)
{
 split_pads_t a;
 a.op=SPLIT_PADS; a.route=ui.route; a.state=&ui.pads; a.players=b64_play_player_count(); a.game_tick=ui.game_ticks;
 a.pad0=pad;
 (void)code_call("split",(uint32_t)(uintptr_t)&a);
 if(a.paused>=0) {
  ui.mode=M_PAUSE; ui.pause_pending=1; ui.menu_port=(unsigned)a.paused;
  ui.held=a.pad.buttons; ui.stick=stick_of(a.pad);
  b64_play_loops();
  return;
 }
 b64_play_tick(a.in,a.players); ticked();
}
/* After a game tick: the game's stop, the state hash. */
static void ticked(void)
{
 ++ui.game_ticks;
 if(b64_play_stop(&ui.stop)) {
  if(ui.stop.reason==GAME_STOP_RESTART) {
   log_printf("ui: restart map %s after game tick %lu\n",b64_play_map(),(unsigned long)ui.game_ticks);
   units_off(); b64_play_carry(&ui.stop,game_episode_first_map(ui.episode),ui.game_ticks);
  } else if(ui.stop.reason==GAME_STOP_MATCH_END) {
   ui.mode=M_MATCH_END; ui.pause_pending=1;
  } else {
   game_level_stats_t s;
   game_level_stats(&s);
   b64_ui.kills=s.kills; b64_ui.kills_total=s.total_kills; b64_ui.secrets=s.secrets;
   b64_ui.secrets_total=s.total_secrets; b64_ui.level_ticks=s.time_ticks;
   copy_name(b64_ui.level_title,ui.level>=0 ? game_level_title(ui.episode,ui.level) : b64_play_map());
   log_printf("ui: level end map %s reason=%ld kills=%ld/%ld secrets=%ld/%ld time=%ld game_tick=%lu\n",b64_play_map(),
              (long)ui.stop.reason,(long)s.kills,(long)s.total_kills,(long)s.secrets,(long)s.total_secrets,
              (long)s.time_ticks,(unsigned long)ui.game_ticks);
   ui.mode=M_STATS; ui.pause_pending=1;
  }
 }
 hash(ui.game_ticks);
}
/* ---- saves ---- */
typedef struct { uint8_t *buffer; uint32_t bytes, at, crc; } xor_sink_t;
static void xor_sink(const uint8_t *bytes,uint32_t count,void *context)
{
 xor_sink_t *x=context; uint32_t i;
 x->crc=b64_crc32(x->crc,bytes,count);
 for(i=0;i<count && x->at+i<x->bytes;++i)x->buffer[x->at+i]^=bytes[i];
 x->at+=count;
}
/* The base streamed XOR into buffer[0..bytes); returns its CRC. */
static uint32_t xor_base(uint8_t *buffer,uint32_t bytes)
{
 xor_sink_t x; x.buffer=buffer; x.bytes=bytes; x.at=0; x.crc=0;
 (void)game_save_sink(xor_sink,&x);
 return x.crc;
}
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
static void finish_busy(int busy)
{
 if(ui.arena) { b64_tiles_return(); ui.arena=NULL; }
 b64_ui.busy=(uint8_t)busy;
}
/* The snapshot: the game's stream as its difference from the base, encoded. */
static int save_snapshot(void)
{
 uint32_t t0=sys_time_us(),t1,t2,t3,n,room,max=b64_save_payload_max(),crc,base_crc,i,nonzero=0;
 uint8_t *payload,*work; int32_t coded; const char *map=b64_play_map(); char name[16];
 front_off();
 ui.arena=b64_tiles_borrow(&ui.arena_bytes);
 if(ui.arena_bytes<B64_SAVE_CODEC_WORK+max+16u)return -1;
 room=ui.arena_bytes-B64_SAVE_CODEC_WORK-pad16(max);
 n=game_save(ui.arena,room);
 if(n>room) { log_printf("ui: save stream %lu bytes, room %lu\n",(unsigned long)n,(unsigned long)room); return -1; }
 crc=b64_crc32(0,ui.arena,n);
 t1=sys_time_us();
 /* The base: the same map right after a new game at the same skill. */
 strncpy(name,map,sizeof(name)-1u); name[sizeof(name)-1u]=0;
 game_new(ui.episode,ui.skill);
 load_map(name);
 base_crc=xor_base(ui.arena,n);
 for(i=0;i<n;++i)nonzero+=ui.arena[i]!=0;
 t2=sys_time_us();
 save_on();
 payload=ui.arena+pad16(n); work=ui.arena+ui.arena_bytes-B64_SAVE_CODEC_WORK;
 coded=b64_save_encode(ui.arena,n,payload,max,work);
 t3=sys_time_us();
 /* Back to the saved state: undo the difference, load it over the base. */
 if(xor_base(ui.arena,n)!=base_crc || b64_crc32(0,ui.arena,n)!=crc)sys_error("ui: the base changed during a save");
 if(game_load(ui.arena,n))sys_error("ui: game_load refused the stream it saved");
 log_printf("ui: save snapshot map=%s stream=%lu changed=%lu payload=%ld max=%lu capture_us=%lu base_us=%lu encode_us=%lu restore_us=%lu\n",
            name,(unsigned long)n,(unsigned long)nonzero,(long)coded,(unsigned long)max,(unsigned long)(t1-t0),
            (unsigned long)(t2-t1),(unsigned long)(t3-t2),(unsigned long)(sys_time_us()-t3));
 if(coded<0)return -1;
 memset(ui.info,0,sizeof(ui.info));
 memcpy(ui.info,name,strlen(name));
 ui.info[16]=(uint8_t)ui.episode; ui.info[17]=(uint8_t)(ui.level<0 ? 255 : ui.level); ui.info[18]=(uint8_t)ui.skill;
 ui.info[19]=INFO_VERSION;
 be32w(ui.info+20,ui.game_ticks); be32w(ui.info+24,n); be32w(ui.info+28,base_crc); be32w(ui.info+32,crc);
 if(ui.level>=0)copy_name((char *)ui.info+36,game_level_title(ui.episode,ui.level));
 ui.raw=n; ui.payload=(uint32_t)coded;
 if(b64_save_write_begin(ui.slot,ui.info,payload,(uint32_t)coded))return -1;
 ui.write_start=sys_time_us(); ui.write_frames=0;
 return 0;
}
/* Load a slot: 0 = the game runs the saved state; -1 = refused before the
 * map was touched; -2 = refused after (the map is a base, not the save). */
static int load_slot(uint32_t slot)
{
 b64_save_slot_t s[B64_SAVE_SLOTS]; uint32_t t0=sys_time_us(),t1,n,max=b64_save_payload_max(),base_crc,crc;
 int32_t got,raw; uint8_t *payload; char name[17];
 front_off();
 b64_save_slots(s);
 if(slot>=B64_SAVE_SLOTS || s[slot].state!=B64_SAVE_OK || s[slot].info[19]!=INFO_VERSION) {
  log_printf("ui: load refused slot %lu state=%u\n",(unsigned long)slot,slot<B64_SAVE_SLOTS ? s[slot].state : 255u);
  return -1;
 }
 n=b64_be32(s[slot].info+24);
 ui.arena=b64_tiles_borrow(&ui.arena_bytes);
 if(ui.arena_bytes<pad16(max)+pad16(n))return -1;
 payload=ui.arena+ui.arena_bytes-pad16(max);
 got=b64_save_read(slot,payload,pad16(max));
 if(got<0) { log_printf("ui: load refused slot %lu: read check\n",(unsigned long)slot); return -1; }
 raw=b64_save_decode(payload,(uint32_t)got,ui.arena,ui.arena_bytes-pad16(max));
 if(raw!=(int32_t)n) { log_printf("ui: load refused slot %lu: payload decodes to %ld of %lu\n",(unsigned long)slot,(long)raw,(unsigned long)n); return -1; }
 t1=sys_time_us();
 memcpy(name,s[slot].info,16); name[16]=0;
 ui.episode=s[slot].info[16]; ui.level=s[slot].info[17]==255 ? -1 : s[slot].info[17]; ui.skill=s[slot].info[18];
 game_new(ui.episode,ui.skill);
 load_map(name);
 base_crc=xor_base(ui.arena,n); crc=b64_crc32(0,ui.arena,n);
 if(base_crc!=b64_be32(s[slot].info+28) || crc!=b64_be32(s[slot].info+32)) {
  log_printf("ui: load refused slot %lu: base crc %08lx want %08lx, stream crc %08lx want %08lx\n",(unsigned long)slot,
             (unsigned long)base_crc,(unsigned long)b64_be32(s[slot].info+28),(unsigned long)crc,(unsigned long)b64_be32(s[slot].info+32));
  return -2;
 }
 if(game_load(ui.arena,n)) { log_printf("ui: load refused slot %lu: game_load\n",(unsigned long)slot); return -2; }
 b64_msg_clear();   /* blood-view.md 5.7: a loaded game starts with no messages */
 ui.game_ticks=b64_be32(s[slot].info+20);
 log_printf("ui: load done slot=%lu map=%s stream=%lu payload=%ld game_tick=%lu read_decode_us=%lu map_load_us=%lu\n",
            (unsigned long)slot,name,(unsigned long)n,(long)got,(unsigned long)ui.game_ticks,(unsigned long)(t1-t0),
            (unsigned long)(sys_time_us()-t1));
 return 0;
}
/* The tests' controls, after a save committed (test builds). */
static void save_controls(uint32_t slot)
{
#if B64_TEST
 if(ui.route->probe==B64_PROBE_SAVE_CORRUPT && ui.writes==1) {
  int r=b64_save_test_corrupt(slot,ui.payload/2u);
  log_printf("ui: control corrupt slot=%lu offset=%lu result=%d; power-on\n",(unsigned long)slot,(unsigned long)(ui.payload/2u),r);
  b64_ui.has_medium=b64_save_mount()==0; refresh_slots();
 }
#else
 (void)slot;
#endif
}
static void write_step(void)
{
 int r=b64_save_pump(WRITE_BUDGET_US);
 ++ui.write_frames;
 if(r>0)return;
 finish_busy(r ? B64_UI_SAVE_FAILED : B64_UI_SAVED);
 log_printf("ui: save %s slot=%lu payload=%lu frames=%lu write_us=%lu\n",r ? "failed" : "done",(unsigned long)ui.slot,
            (unsigned long)ui.payload,(unsigned long)ui.write_frames,(unsigned long)(sys_time_us()-ui.write_start));
 if(!r) { ++ui.writes; save_controls(ui.slot); }
#if B64_TEST
 else if(ui.route->probe==B64_PROBE_SAVE_CUT) {
  log_printf("ui: control power cut during the write of slot %lu; power-on\n",(unsigned long)ui.slot);
  b64_ui.has_medium=b64_save_mount()==0;
 }
#endif
 refresh_slots();
 /* The cache was lent to the save (the map reloaded for the base emptied
  * it): the menu's tiles and the frozen view's again. */
 b64_io_drain(); (void)code_call("front",B64_UI_OP_PRELOAD); b64_play_warm();
 ui.mode=M_PAUSE;
}
/* ---- frames ---- */
static void draw_ui(void) { (void)code_call("front",B64_UI_OP_DRAW); }
/* A menu over a map draws on the frozen game view (docs/formats/n64-ui.md
 * section 4). Pause keeps the game's 2D layer under its dim (HUD, weapon
 * and message lines as they were); the statistics screen drops it: the
 * level is over, and its message lines crossed the level-title banner. */
static void draw(uint32_t tick)
{
 b64_gpu_counts_t counts;
 int menu=ui.mode!=M_PLAY && !ui.pause_pending && code_is_loaded("front");
 if(ui.arena)return;   /* the arena is lent: nothing to draw with; the last frame stays */
 if(ui.mode==M_PLAY || (ui.have_map && ui.mode!=M_TITLE)) {
  b64_ui.in_game=1;
  b64_play_draw(tick,menu ? draw_ui : NULL,!(menu && (ui.mode==M_STATS || ui.mode==M_MATCH_END)));
 } else {
  b64_ui.in_game=0;
  b64_render_frame_2d((int32_t)ui.clock,menu ? draw_ui : NULL,&counts);
 }
 ++ui.frames;
}
static void action(void)
{
 uint8_t a=b64_ui.action,x=b64_ui.arg0,y=b64_ui.arg1;
 b64_ui.action=B64_UI_NONE;
 switch(a) {
 case B64_UI_NONE: break;
 case B64_UI_OPTIONS: apply_options(); break;
 case B64_UI_NEW_MATCH: match_begin(&b64_ui.start); break;
 case B64_UI_NEW_GAME: new_game(x,y); break;
 case B64_UI_RESUME: log_printf("ui: resume game tick %lu\n",(unsigned long)ui.game_ticks); start_play(); break;
 case B64_UI_QUIT:
  log_printf("ui: quit to title at game tick %lu\n",(unsigned long)ui.game_ticks);
  leave(); break;
 case B64_UI_SAVE:
  if(ui.mode!=M_PAUSE || x>=B64_SAVE_SLOTS || !b64_ui.has_medium || b64_ui.match)break;
  ui.slot=x; b64_ui.busy=B64_UI_SAVING; ui.mode=M_SAVE;
  log_printf("ui: save slot=%u at game tick %lu\n",x,(unsigned long)ui.game_ticks); break;
 case B64_UI_LOAD:
  if(x>=B64_SAVE_SLOTS || b64_ui.match)break;
  ui.slot=x; b64_ui.busy=B64_UI_LOADING; ui.mode=M_LOAD;
  log_printf("ui: load slot=%u\n",x); break;
 case B64_UI_CONTINUE:
  if(ui.mode!=M_STATS)break;
  if(ui.stop.reason==GAME_STOP_EPISODE_END) { ui.have_map=0; leave(); break; }
  units_off();
  b64_play_carry(&ui.stop,game_episode_first_map(ui.episode),ui.game_ticks);
  ui.have_map=1; ui.level=level_of(b64_play_map());
  start_play(); break;
 default: sys_error("ui: unknown action %u",a);
 }
 /* The action's line out before a map load's lines can push it from the log. */
 if(a!=B64_UI_NONE)log_flush();
}
void b64_front_tick(const b64_route_t *route,uint32_t tick)
{
 /* The menus and a single player read pad menu_port (a match's other
  * pads: match_tick). */
 b64_input_t pad=pad_of(ui.menu_port);
 uint16_t stick=stick_of(pad),pressed;
 pressed=(uint16_t)((pad.buttons&~ui.held)|(stick&~ui.stick));
 ui.held=pad.buttons; ui.stick=stick; ui.latched&=pad.buttons; ui.clock+=4; ui.scene_tick=tick;
 if(!route->pads)b64_ui.pads=(uint8_t)b64_input_connected();
 b64_ui.clock=(int32_t)ui.clock;
 switch(ui.mode) {
 case M_PLAY:
  if(b64_play_player_count()>1)match_tick(pad); else play_tick(pad,pressed);
  break;
 case M_SAVE:
  /* The frame with the busy line was drawn last tick: now the snapshot. */
  if(!units_ready())break;
#if B64_TEST
  /* The power-cut control: the second write stops after its erase and two
   * payload pages (every E1M1 payload has more pages than that). */
  if(route->probe==B64_PROBE_SAVE_CUT && ui.writes==1) {
   log_printf("ui: control power cut armed after 3 operations\n");
   b64_save_test_cut(3);
  }
#endif
  if(save_snapshot()) { finish_busy(B64_UI_SAVE_FAILED); ui.mode=M_PAUSE; log_printf("ui: save failed\n"); break; }
  ui.mode=M_WRITE; break;
 case M_WRITE: write_step(); break;
 case M_LOAD: {
  int r;
  if(!units_ready())break;
  r=load_slot(ui.slot);
  /* The map's warm-up ran on the base's start view with the cache lent:
   * the loaded view's tiles now, so its first frame is whole. */
  if(!r) { finish_busy(B64_UI_IDLE); b64_io_drain(); b64_play_warm(); hash(ui.game_ticks); start_play(); break; }
  finish_busy(B64_UI_LOAD_FAILED);
  if(r==-2) { ui.have_map=0; units_on(); to_title(); b64_ui.busy=B64_UI_LOAD_FAILED; }
  else { ui.mode=ui.have_map ? M_PAUSE : M_TITLE; units_on(); (void)code_call("front",B64_UI_OP_PRELOAD); }
  break;
 }
 default:
  /* Menus: the front unit, once the planner has it loaded. */
  if(!code_is_loaded("front"))break;
  if(ui.pause_pending) {
   ui.pause_pending=0;
   open_screen(ui.mode==M_STATS ? B64_UI_STATS : ui.mode==M_MATCH_END ? B64_UI_MATCH_END : B64_UI_PAUSE);
  }
  b64_ui.pressed=pressed;
  (void)code_call("front",B64_UI_OP_INPUT);
  action();
 }
 /* Play ticks run as many as are due before a frame; every other tick
  * (menus, a save or load in steps) is its own frame, and so is a tick
  * with a picture. */
 if(ui.mode!=M_PLAY || route->shot)b64_scene_mark(B64_SCENE_DRAW);
}
void b64_front_draw(const b64_route_t *route,uint32_t tick)
{
 draw(tick);
 if(route->shot && sys_shot_index(ui.shots++)<0)sys_error("ui: picture %lu failed",(unsigned long)ui.shots-1u);
 if(tick==route->ticks) {
  log_printf("front: ticks=%lu frames=%lu game_ticks=%lu mode=%d shots=%lu writes=%lu\n",(unsigned long)tick,
             (unsigned long)ui.frames,(unsigned long)ui.game_ticks,ui.mode,(unsigned long)ui.shots,(unsigned long)ui.writes);
  b64_play_loops();
  log_flush();
  if(!ui.shots && sys_shot_index(0)<0)sys_error("ui: picture failed");
 }
}
