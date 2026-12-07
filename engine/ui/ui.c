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
 * rebuilt base or stream differs is refused. The picanm records the game
 * changed (sw-sim.md 5.1) follow S in the difference, plain (the base
 * covers S alone), counted in the info; a load writes them back over the
 * cooked table before the first draw. It also carries the cart id
 * of the UI section (the two-cart set: docs/formats/n64-ui.md 2): a save
 * of another cart is listed as such and never loaded.
 *
 * Local multiplayer (docs/architecture.md D23): MULTIPLAYER on the main
 * menu edits a match (b64_ui.mp), the join screen starts it once every
 * player's controller is connected (players on ports 1..n); the game then
 * reads pad k for player k, any player's START pauses (the pause menu
 * reads that player's pad; saving and loading are greyed out), a frag or
 * time limit ends the match on the match-end screen (game_match_stats),
 * from which START plays the same match again and B quits to the title. */
/*
 * Cutscenes (Shadow Warrior builds, B64_SW; b64/game.h game_cutscene,
 * docs/specs/sw-audio.md 7): at boot, before the title screen, the game is
 * asked for animation 0; a level end whose stop names a cutscene fades the
 * last game picture to black (32 steps of 5/120 s, 40 engine ticks: M_FADE)
 * and asks for it. A cutscene the game started is ticked and presented
 * every engine tick in place of the frame (M_CUT) until it ends; then the
 * title, or the statistics screen as after any level end. */
/*
 * Online play (docs/design/net-qw.md, D26; engine/ui/online.h): JOIN
 * SERVER, the main menu's last row when the platform has a link transport
 * (the cart: the SummerCart64 answered; the PC: always, after its server
 * screen), starts the client (b64_play_online_begin) with the front's
 * units gone. The client's loop: the receive every main-loop pass
 * (b64_front_pass), per tick the pad as in local play
 * (b64_play_online_tick), its draw (b64_play_online_draw). Until the join
 * is installed the frame is the front's LOADING screen: unit `front` stays
 * loaded through the join's thin map start (it has no AI closure; the
 * frames a map start keeps free hold `front` and `net`). START opens the
 * online menu (RESUME, DISCONNECT) over the running game, whose ticks go
 * on with no input; a DROP, a timeout or DISCONNECT end the client and go
 * to the title, which shows why.
 * The server browser (docs/specs/net-master.md 3): JOIN SERVER through a
 * bridge (b64_ui.net 1), or the PC's SERVER BROWSER, starts the client the
 * same way and asks for the server list; the front's SERVER BROWSER screen
 * (the menus' mode, ui.mode M_TITLE) shows b64_ui.servers. Picking an
 * entry sends CONNECT and goes on as JOIN SERVER: LOADING, the join, play;
 * B leaves as DISCONNECT. */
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
#include "engine/ui/front.h"
#include "engine/ui/online.h"
#include "engine/render/split.h"
#include "engine/code/boot.h"
#include "b64/net.h"
#include "build_id.h" /* B64_TEST: the save controls (probes save-cut, save-corrupt) */
#define UI_SECTION_ID 38u
#define UI_SECTION_MAX 8192u
#define UI_SECTION_CART 28u  /* the cart id in the UI section's header */
#define INFO_VERSION 1u
#define INFO_VERSION_ANIM 2u /* the same with picanm records (their count at INFO_ANIM, not 0) */
#define INFO_CART 68u        /* the cart id in a save's info block (0 before the two-cart set: the whole game) */
#define INFO_ANIM 72u        /* the picanm records after S (n64-save.md 3.1) */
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
/* M_LEVEL: the loading screen is drawn, the map loads on the next tick;
 * M_LOGO: the logo screen plays (version 2 sections, n64-ui.md 6.5, 6.7);
 * M_FADE, M_CUT: a cutscene's fade and play (B64_SW). */
enum { M_TITLE, M_PLAY, M_PAUSE, M_STATS, M_SAVE, M_WRITE, M_LOAD, M_MATCH_END, M_LEVEL, M_LOGO, M_FADE, M_CUT };
static struct {
 const b64_route_t *route;
 /* online: M_PLAY and M_PAUSE are the client's play and online menu */
 int mode, pause_pending, have_map, online;
 /* M_LEVEL's action after the loading screen (NEW_GAME, CONTINUE) and its arguments */
 uint8_t level_action, level_x, level_y;
 /* held, stick: the menus' pad (port menu_port: the player who paused a
  * match, else pad 1); latched, game_held: one player's game; pads: a
  * match's players (code unit split, engine/ui/split.c) */
 uint16_t held, stick, latched, game_held;
 unsigned menu_port;
 split_pad_state_t pads;
 uint32_t game_ticks, clock, frames, shots, scene_tick;
 int32_t episode, level, skill;
 uint32_t cart;   /* this cart's id (UI section header) */
 game_stop_t stop;
#if B64_SW
 /* M_FADE: 1/120 s since the stop, the step shown; M_CUT: the animation,
  * started (the game started it) */
 uint32_t fade, fade_step;
 int32_t cut_anim;
 uint8_t cut_started;
#endif
 /* The save or load in progress. */
 uint32_t slot, arena_bytes, raw, payload, write_start, write_frames;
 uint8_t *arena;
 uint8_t info[B64_SAVE_INFO_BYTES];
 /* The tests' controls (B64_PROBE_SAVE_CUT, _CORRUPT): writes so far. */
 uint32_t writes, control_crc;
 /* The settings record's write runs. */
 uint8_t writing;
 /* The settings swap (settings_save in a match): 1 the record is written
  * with `save` in front's frames, 2 written and `save` gone, front due;
  * its start, write end and front's return (us). */
 uint8_t swap;
 uint32_t swap_us[3];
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
#if B64_UI_EXT
static uint32_t be16r(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
const char *b64_ui_name(unsigned kind,unsigned e,const char *map,int32_t *best,int32_t *par)
{
 const uint8_t *s=b64_ui.section,*r; uint32_t n,i,k;
 if(best)*best=-1;
 if(par)*par=-1;
 if(!s || be16r(s+4)!=2u)return NULL;
 for(r=s+be16r(s+32u+4u*FX_NAMES),n=be16r(s+34u+4u*FX_NAMES),i=0;i<n;++i,r+=12) {
  uint32_t text=be16r(r+2);
  if(r[0]!=kind)continue;
  if(kind==FRONT_NAME_LEVEL) {
   const char *m=(const char *)s+be16r(r+4);
   if(!map)return NULL;
   for(k=0;m[k] && (m[k]|32)==(map[k]|32);++k) { }
   if(m[k] || map[k])continue;
   if(best && be16r(r+6)!=FRONT_NONE)*best=(int32_t)be16r(r+6);
   if(par && be16r(r+8)!=FRONT_NONE)*par=(int32_t)be16r(r+8);
  }
  else if(r[1]!=e)continue;
  return text==FRONT_NONE ? NULL : (const char *)s+text;
 }
 return NULL;
}
#else
const char *b64_ui_name(unsigned kind,unsigned e,const char *map,int32_t *best,int32_t *par)
{ (void)kind; (void)e; (void)map; if(best)*best=-1; if(par)*par=-1; return NULL; }
#endif
const char *b64_ui_level_title(int32_t e,int32_t l)
{
#if B64_UI_EXT
 const char *t=b64_ui_name(FRONT_NAME_LEVEL,0,game_level_map(e,l),NULL,NULL);
 if(t)return t;
#endif
 return game_level_title(e,l);
}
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
/* Online: the join is installed (the game is drawn). */
static int online_live(void)
{ int s=b64_qw_client_state(); return s==B64_QW_PLAYING || s==B64_QW_INTERRUPTED; }
/* Units: wanted while a menu is up or a save runs; never across a local
 * map start. Online, `front` only while joining or under the online menu.
 * A match's menus load `front` only (saving and loading are refused in a
 * match): beside the largest match closures there is no room for both
 * (docs/design/codefit.md). */
static int want_units(void) { return ui.mode!=M_PLAY || (ui.online && !online_live()); }
static int want_save(void) { return !ui.online && !b64_ui.match; }
/* The settings record's write, a few medium operations a menu tick; done
 * whole before the store serves a save or a load and before unit `save`
 * goes (play, a map start). */
__attribute__((noinline,cold)) static void settings_pump(uint32_t budget)
{
 int r;
 if(!ui.writing || !code_is_loaded("save"))return;
 r=b64_save_pump(budget);
 if(r>0)return;
 ui.writing=0;
 log_printf("ui: settings %s\n",r ? "write failed" : "written");
}
__attribute__((noinline,cold)) static void settings_finish(void)
{ while(ui.writing && code_is_loaded("save"))settings_pump(WRITE_BUDGET_US); }
static void planner(uint32_t frame,void *context)
{
 (void)frame; (void)context;
 if(!want_units()) {
  settings_finish();
  if(code_is_loaded("front"))code_unload("front");
  if(code_is_loaded("save"))code_unload("save");
  return;
 }
 /* The settings swap's write: front stays out until `save` is gone. */
 if(ui.swap==1)return;
 /* One load per frame: a synchronous pack read, which needs engine/io
  * idle; the reads the last frame left in flight land first (on the cart
  * they still are here). */
 if(!code_is_loaded("front") || (!code_is_loaded("save") && want_save()))b64_io_drain();
 if(!code_is_loaded("front")) {
  code_load("front");
  if(ui.swap) {
   ui.swap=0;
   log_printf("ui: settings swap us=%lu out_in_us=%lu write_us=%lu back_us=%lu\n",
              (unsigned long)(sys_time_us()-ui.swap_us[0]),(unsigned long)(ui.swap_us[1]-ui.swap_us[0]),
              (unsigned long)(ui.swap_us[2]-ui.swap_us[1]),(unsigned long)(sys_time_us()-ui.swap_us[2]));
  }
 }
 else if(!code_is_loaded("save") && want_save())code_load("save");
}
static int units_ready(void) { return code_is_loaded("front") && code_is_loaded("save"); }
static void units_off(void)
{
 settings_finish();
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
 settings_finish();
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
 b64_render_sharp=o->textures; b64_draw2d_edge_x=o->edge_x; b64_draw2d_edge_y=o->edge_y;
 log_printf("ui: options fx=%u music=%u layout=%u turn=%u look=%u (volume fx=%ld music=%ld of 255) textures=%u edge=%u,%u"
            " crosshair=%u crosshair_size=%u\n",
            o->fx,o->music,o->layout,o->turn,o->look,(long)o->fx*17,(long)o->music*17,o->textures,o->edge_x,o->edge_y,
            o->crosshair,o->crosshair_size);
 log_flush();
}
/* b64/eng.h: the option while the front end runs, else the game's default
 * (a scene without the front end, the server: as a cart without a record). */
int32_t eng_crosshair(void)
{
 return (ui.route ? b64_ui.options.crosshair : b64_game_decl()->crosshair)!=0u;
}
/* The options at boot: this cart's settings record when the medium holds
 * an intact one whose values are all in range (unit front checks them and
 * takes them), else the defaults. */
__attribute__((noinline,cold)) static void settings_load(void)
{
 if(b64_ui.has_medium)(void)b64_save_settings(ui.cart,b64_ui.settings,0);
 log_printf("ui: settings %s\n",code_call("front",B64_UI_OP_OPTIONS) ? "defaults" : "read");
}
/* Leaving the options menu with changed options (the front put them in
 * b64_ui.settings): the record written. A match's menus have no `save`
 * (want_save): the settings swap writes it at once in front's frames, so
 * the options outlive a power-off as anywhere else; until front is back
 * the paused view is drawn without the menu and the pads are ignored. */
__attribute__((noinline,cold)) static void settings_save(void)
{
 if(!b64_ui.has_medium)return;
 settings_finish();
 if(!code_is_loaded("save")) {
  ui.swap_us[0]=sys_time_us();
  front_off(); save_on();
  ui.swap=1; ui.swap_us[1]=sys_time_us();
 }
 ui.writing=!b64_save_settings(ui.cart,b64_ui.settings,1);
 if(!ui.writing)log_printf("ui: settings write refused\n");
}
/* The settings swap's tick: the write pumped; once done `save` goes and the
 * planner brings front back. */
__attribute__((noinline,cold)) static void settings_swap_step(void)
{
 settings_pump(WRITE_BUDGET_US);
 if(ui.writing)return;
 ui.swap_us[2]=sys_time_us();
 code_loading_begin(); code_unload("save"); code_loading_end();
 ui.swap=2;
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
  d->other=(uint8_t)(s[i].state==B64_SAVE_OK && b64_be32(s[i].info+INFO_CART)!=ui.cart);
  d->episode=s[i].info[16]; d->level=s[i].info[17]; d->skill=s[i].info[18];
  d->ticks=b64_be32(s[i].info+20);
  memcpy(d->map,s[i].info,B64_UI_MAP-1u); d->map[B64_UI_MAP-1u]=0;
  memcpy(d->title,s[i].info+36,B64_UI_NAME); d->title[B64_UI_NAME-1u]=0;
  log_printf("ui: slot %lu state=%u seq=%lu bytes=%lu map=%.16s ticks=%lu cart=%lu%s\n",(unsigned long)i,s[i].state,
             (unsigned long)s[i].seq,(unsigned long)s[i].bytes,(const char *)s[i].info,(unsigned long)d->ticks,
             (unsigned long)b64_be32(s[i].info+INFO_CART),d->other ? " other-cart" : "");
 }
 log_flush();
}
#if B64_UI_EXT
static void logo_begin(void);
#endif
#if B64_SW
/* ---- cutscenes ---- */
#define FADE_STEPS 32u
#define FADE_UNITS 5u   /* 1/120 s a step */
int32_t game_cutscene(int32_t anim) __attribute__((weak));
int32_t game_cutscene(int32_t anim) { (void)anim; return -1; }
void game_cutscene_end(int32_t anim) __attribute__((weak));
void game_cutscene_end(int32_t anim) { (void)anim; }
/* After the cutscene (or none): the title at boot, else the statistics.
 * The tile arena came back empty: the frozen view's tiles now (the
 * screen's come with its opening). */
static void cut_end(void)
{
 /* the game told of the end (played out or skipped) of one it started */
 if(ui.cut_started)game_cutscene_end(ui.cut_anim);
 log_printf("ui: cutscene %ld %s, %s next at scene_tick=%lu\n",(long)ui.cut_anim,ui.cut_started ? "over" : "none",
            ui.have_map ? "statistics" : "title",(unsigned long)ui.scene_tick);
 log_flush();
 if(!ui.have_map) { ui.mode=M_TITLE; open_screen(B64_UI_TITLE); return; }
 if(ui.cut_started) { b64_io_drain(); b64_play_warm(); }
 ui.mode=M_STATS; ui.pause_pending=1;
}
/* M_CUT's tick: the game asked on the first, then the player ticked with
 * the buttons that went down. */
static void cut_tick(uint16_t pressed)
{
 if(!ui.cut_started) {
  ui.cut_started=1;
  if(!game_cutscene(ui.cut_anim))return;
  ui.cut_started=0;
  cut_end();
  return;
 }
 if(!eng_cut_tick(pressed))cut_end();
}
static void cut_begin(int32_t anim)
{
 ui.mode=M_CUT; ui.cut_anim=anim; ui.cut_started=0;
}
/* M_FADE's tick: 4/120 s on; the step's black over the frozen view; past
 * the last step (black shown for a frame), the cutscene. */
static void fade_tick(void)
{
 uint32_t step;
 ui.fade+=4u;
 if(ui.fade>FADE_STEPS*FADE_UNITS) { b64_play_fade(0); cut_begin(ui.stop.cutscene); cut_tick(0); return; }
 step=ui.fade/FADE_UNITS;
 if(step==ui.fade_step)return;
 ui.fade_step=step;
 b64_play_fade(step*255u/FADE_STEPS);
 log_printf("ui: fade step=%lu alpha=%lu scene_tick=%lu\n",(unsigned long)step,(unsigned long)(step*255u/FADE_STEPS),
            (unsigned long)ui.scene_tick);
 log_flush();
}
#endif
/* The boot's step after the logo screen (or none): the intro, else the
 * title. */
static void after_logo(void)
{
#if B64_SW
 /* The intro (animation 0) before the title: its first tick asks the game. */
 cut_begin(0);
#else
 ui.mode=M_TITLE; open_screen(B64_UI_TITLE);
#endif
}
void b64_front_begin(const b64_route_t *route)
{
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
 /* The game's level table and the pack's episodes (code unit init,
  * engine/ui/init_front.c). */
 (void)code_run("init",INIT_OP_FRONT_TABLES);
 ui.cart=b64_ui.section_bytes>=32u ? b64_be32(b64_ui.section+UI_SECTION_CART) : 0u;
 /* the connected pads (the match's defaults: the front unit, engine/ui/front_menu.c) */
 b64_ui.pads=(uint8_t)(route->pads ? route->pad_mask : b64_input_connected());
 b64_ui.net=(uint8_t)(sys_net_link ? sys_net_link() : 0);
 b64_ui.pak=(uint8_t)(sys_display_modes ? sys_display_modes() : 1u);
 units_on();
 b64_ui.has_medium=b64_save_mount()==0;
 refresh_slots();
 settings_load();
 code_set_frame_handler(planner,NULL);
 apply_options();
 after_logo();
#if B64_UI_EXT
 logo_begin();
#endif
 log_printf("ui: front end game %s episodes=%u skills=%u absent=%02x cart=%lu medium=%u section=%lu scripted=%u\n",
            route->game,b64_ui.episodes,b64_ui.skills,b64_ui.absent,(unsigned long)ui.cart,b64_ui.has_medium,
            (unsigned long)b64_ui.section_bytes,route->pads ? 1u : 0u);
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
/* On from the end screen: the map the game names (b64_play_carry). */
static int32_t level_of(const char *map);
static void next_level(void)
{
 units_off();
 b64_play_carry(&ui.stop,game_episode_first_map(ui.episode),ui.game_ticks);
 ui.have_map=1; ui.level=level_of(b64_play_map());
 start_play();
}
#if B64_UI_EXT
/* The section's picture `id` has a tile (version 2: its count passes id). */
static int section_picture(unsigned id)
{
 const uint8_t *s=b64_ui.section;
 return be16r(s+4)==2u && id<be16r(s+14) && (int16_t)be16r(s+be16r(s+12)+16u*id)>=0;
}
/* A version 2 layout number, -1 when the section has none. */
static int32_t section_layout(unsigned id)
{
 const uint8_t *s=b64_ui.section;
 return be16r(s+4)==2u && id<be16r(s+22) ? (int16_t)be16r(s+be16r(s+20)+2u*id) : -1;
}
/* Action a (NEW_GAME, CONTINUE) behind the loading screen when the section
 * has one (picture LOADING, n64-ui.md 6.5): the screen names the level and
 * is drawn this tick, the map loads on the next (M_LEVEL). 0: none. */
static int level_screen(uint8_t a,uint8_t x,uint8_t y,const char *title)
{
 if(!section_picture(PX_LOADING))return 0;
 ui.level_action=a; ui.level_x=x; ui.level_y=y;
 copy_name(b64_ui.level_title,title);
 ui.mode=M_LEVEL; open_screen(B64_UI_LEVEL);
 log_printf("ui: loading screen tick %lu %s\n",(unsigned long)ui.scene_tick,b64_ui.level_title);
 return 1;
}
static void level_step(void)
{
 if(ui.level_action==B64_UI_NEW_GAME)new_game(ui.level_x,ui.level_y);
 else next_level();
}
/* The logo screen (n64-ui.md 6.7): cutscene row LOGO_CUT held LOGO_TIME
 * clock units, any button ends it; then the boot goes on (after_logo). */
static void logo_begin(void)
{
 uint16_t hold; int32_t row=section_layout(LX_LOGO_CUT),time=section_layout(LX_LOGO_TIME);
 if(row<0 || time<=0 || eng_cut_frames(row)!=1)return;
 hold=(uint16_t)time;
 if(eng_cut_start(row,&hold,0xffffu,NULL,NULL,NULL))return;
 ui.mode=M_LOGO;
 log_printf("ui: logo cut=%ld time=%ld\n",(long)row,(long)time);
}
static void logo_step(uint16_t pressed)
{
 if(eng_cut_tick(pressed))return;
 after_logo();   /* the cut had the arena: the title's tiles again (or the intro's) */
}
#else
static int level_screen(uint8_t a,uint8_t x,uint8_t y,const char *title) { (void)a; (void)x; (void)y; (void)title; return 0; }
#endif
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
#if B64_PC
 if(!ui.route->pads)sys_pad_game(ui.menu_port,in);
#endif
}
static void ticked(void);
#if B64_TEST
#define LEVEL_END_TICK 100u
/* The probe LEVEL_END (include/b64/route.h): after game tick 100 the level
 * ends as at the episode's last exit (the game did not stop: no next map
 * is loaded, the end screen continues to the title). */
static int level_end_probe(void)
{
 if(ui.route->probe!=B64_PROBE_LEVEL_END || ui.game_ticks!=LEVEL_END_TICK || b64_ui.match)return 0;
 memset(&ui.stop,0,sizeof(ui.stop));
 ui.stop.reason=GAME_STOP_EPISODE_END;
 log_printf("ui: probe level-end after game tick %lu\n",(unsigned long)ui.game_ticks);
 return 1;
}
#else
#define level_end_probe() 0
#endif
/* The engine tick's game ticks (the game's rate, sw-sim.md 1.2): a stop or
 * a menu ends them; the second of two sees the pads as held (2.3). */
static void play_tick(b64_input_t pad,uint16_t pressed)
{
 game_input_t in;
 uint32_t k;
 /* A pause logs the play loops so far (the pad smoke's log has no end). */
 if(pressed&B64_PAD_START) { ui.mode=M_PAUSE; ui.pause_pending=1; b64_play_loops(); return; }
 if(ui.online) { game_input_of(pad,&in); b64_play_online_tick(&in); return; }
 for(k=b64_rate_step();k--;) {
  game_input_of(pad,&in);
  b64_play_tick(&in,1); ticked();
  if(ui.mode!=M_PLAY || ui.stop.reason!=GAME_STOP_NONE)break;
 }
}
/* A match's game tick (unit split): any player's START pauses, that
 * player's pad then runs the menu. */
static void match_tick(b64_input_t pad)
{
 split_pads_t a;
 uint32_t k;
 for(k=b64_rate_step();k--;) {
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
  if(ui.mode!=M_PLAY || ui.stop.reason!=GAME_STOP_NONE)break;
 }
}
/* After a game tick: the game's stop, the state hash. */
static void ticked(void)
{
 ++ui.game_ticks;
 if(b64_play_stop(&ui.stop) || level_end_probe()) {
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
   copy_name(b64_ui.level_title,ui.level>=0 ? b64_ui_level_title(ui.episode,ui.level) : b64_play_map());
   log_printf("ui: level end map %s reason=%ld kills=%ld/%ld secrets=%ld/%ld time=%ld game_tick=%lu\n",b64_play_map(),
              (long)ui.stop.reason,(long)s.kills,(long)s.total_kills,(long)s.secrets,(long)s.total_secrets,
              (long)s.time_ticks,(unsigned long)ui.game_ticks);
#if B64_SW
   if(ui.stop.cutscene) {
    log_printf("ui: cutscene %d after the fade, scene_tick=%lu\n",ui.stop.cutscene,(unsigned long)ui.scene_tick);
    log_flush();
    ui.mode=M_FADE; ui.fade=0; ui.fade_step=0;
   } else
#endif
   { ui.mode=M_STATS; ui.pause_pending=1; }
  }
 }
 hash(ui.game_ticks);
}
/* ---- online play ---- */
/* The client stopped (dropped: its reason on the title, which the front
 * shows in capitals), to the title. */
static void online_leave(int dropped)
{
 if(dropped)strncpy(b64_ui.note,b64_qw_client_drop_reason(),B64_UI_NAME-1u);
 log_printf("ui: online end dropped=%d %s\n",dropped,b64_ui.note);
 b64_qw_client_report();
 units_off();   /* the game's mode switch runs its units in the frames the menus leave */
 b64_play_online_end();
 ui.online=0; ui.have_map=0; b64_ui.servers=NULL; units_on(); to_title();
}
b64_qw_join_t b64_ui_join;
/* b64_ui_join filled (the front, or b64-pc --connect); from the title.
 * browse: the server browser first (the client asks for the list). */
static void online_join(int browse)
{
#if B64_PC
 /* browsing, the PC's link opens with no server: its own browser finds them */
 if(b64_ui.net==2)sys_net_address(browse ? "" : b64_ui.net_address);
#endif
 /* LOADING until the join is installed: `save` goes, the planner brings
  * `front` back for it */
 open_screen(browse ? B64_UI_BROWSER : B64_UI_JOINING); units_off(); ui.have_map=0;
 if(b64_play_online_begin(&b64_ui_join)) {
  log_printf("ui: no link\n");
  b64_play_online_end();   /* the start reset the game state row: local mode again */
  units_on(); to_title(); return;
 }
 ui.online=1;
 if(!browse) { start_play(); return; }
 log_printf("ui: server browser\n");
 b64_qw_client_list_request();
 b64_ui.servers=b64_qw_client_list();
}
#if B64_PC
int32_t b64_front_frac_q16;
void b64_front_join(void) { online_join(0); }
#endif
uint32_t b64_front_pass(void)
{
 int s;
 if(!ui.online)return 0;
 s=b64_qw_client_state();
 /* the server's map: the menus' units leave first (the planner brings
  * `front` back for the LOADING screen once the map's closure is in) */
 b64_play_online_receive(units_off);
 return s==b64_qw_client_state() ? B64_FRONT_ONLINE : B64_FRONT_ONLINE|B64_SCENE_RESTART;
}
/* Before a client tick: the client dropped (to the title; IDLE is the
 * wait for SERVERINFO); under the online menu, or on the tick START opens
 * it, the tick with no input (play_tick runs the others). */
static void online_tick(uint16_t pressed)
{
 if(b64_qw_client_state()==B64_QW_DROPPED) { online_leave(1); return; }
 if(ui.mode!=M_PLAY || (pressed&B64_PAD_START)) { game_input_t in; memset(&in,0,sizeof(in)); b64_play_online_tick(&in); }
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
/* The picanm records after a stream of n bytes in the arena; the cooked
 * table read into the arena from `scratch` on (n64-save.md 3.1); -1 when
 * they do not fit. */
#if B64_SW
static int32_t anim_records(uint32_t n,uint32_t scratch)
{
 uint32_t room=b64_tiles_cooked_room();
 if(scratch<n || scratch>ui.arena_bytes-room)return -1;
 b64_io_drain();
 return b64_save_anim_diff(ui.arena+n,scratch-n,ui.arena+scratch,room);
}
static int anim_restore(uint32_t n,uint32_t records,uint32_t scratch)
{
 if(scratch>ui.arena_bytes)return -1;
 b64_io_drain();
 return (int)b64_save_anim_restore(ui.arena+n,records,ui.arena+scratch,ui.arena_bytes-scratch);
}
#else
/* A build without Shadow Warrior saves no picanm records (as before them):
 * nothing to read or write back. */
static uint32_t b64_tiles_cooked_room(void) { return 0u; }
static int b64_tiles_anims_changed(void) { return 0; }
static int32_t anim_records(uint32_t n,uint32_t scratch) { (void)n; (void)scratch; return -1; }
static int anim_restore(uint32_t n,uint32_t records,uint32_t scratch) { (void)n; (void)records; (void)scratch; return -1; }
#endif
static void finish_busy(int busy)
{
 if(ui.arena) { b64_tiles_return(); ui.arena=NULL; }
 b64_ui.busy=(uint8_t)busy;
}
/* The snapshot: the game's stream as its difference from the base, encoded.
 * 0 = the write started; -2 = the payload is larger than the store holds;
 * -1 = any other refusal. */
static int save_snapshot(void)
{
 uint32_t t0=sys_time_us(),t1,t2,t3,n,room,max=b64_save_payload_max(),crc,base_crc,i,nonzero=0,records=0,total,top,cooked=0;
 uint8_t *payload,*work; int32_t coded,freed,k; const char *map=b64_play_map(); char name[16];
 front_off();
 ui.arena=b64_tiles_borrow(&ui.arena_bytes);
 /* The arena's top: the codec's scratch, also the room for the cooked
  * table (n64-save.md 3.1) read there once the payload is made, when the
  * saved or the base's picanm is to be written back. */
 cooked=pad16(b64_tiles_cooked_room());
 top=cooked>B64_SAVE_CODEC_WORK ? cooked : B64_SAVE_CODEC_WORK;
 if(ui.arena_bytes<top+max+16u)return -1;
 room=ui.arena_bytes-top-pad16(max);
 n=game_save(ui.arena,room);
 if(n>room) { log_printf("ui: save stream %lu bytes, room %lu\n",(unsigned long)n,(unsigned long)room); return -1; }
 /* The game's free records (n64-save.md 3.1): their bitmaps in the codec's
  * scratch, unused until the encode. */
 work=ui.arena+ui.arena_bytes-B64_SAVE_CODEC_WORK;
 (void)b64_save_free_scan(n,work);
 /* The picanm records after S, the cooked table read just below the
  * codec's scratch (the free bitmaps stay; the payload is not made yet). */
 if(b64_tiles_anims_changed()) {
  k=anim_records(n,ui.arena_bytes-B64_SAVE_CODEC_WORK-cooked);
  if(k<0) { log_printf("ui: save picanm records do not fit\n"); return -1; }
  records=(uint32_t)k;
 }
 total=n+B64_SAVE_ANIM_RECORD*records;
 if(total>room) { log_printf("ui: save stream %lu bytes, room %lu\n",(unsigned long)total,(unsigned long)room); return -1; }
 t1=sys_time_us();
 /* The base: the same map right after a new game at the same skill. */
 strncpy(name,map,sizeof(name)-1u); name[sizeof(name)-1u]=0;
 game_new(ui.episode,ui.skill);
 load_map(name);
 base_crc=xor_base(ui.arena,n);
 t2=sys_time_us();
 save_on();
 freed=b64_save_free_apply(ui.arena,n,work);
 for(i=0;i<n;++i)nonzero+=ui.arena[i]!=0;
 payload=ui.arena+pad16(total);
 coded=b64_save_encode(ui.arena,total,payload,max,work);
 t3=sys_time_us();
 /* Back to the saved state, its free slots as the base's: undo the
  * difference, load it over the base. A load gives exactly this state. */
 if(xor_base(ui.arena,n)!=base_crc)sys_error("ui: the base changed during a save");
 crc=b64_crc32(0,ui.arena,n);
 if(game_load(ui.arena,n))sys_error("ui: game_load refused the stream it saved");
 /* The base's map start may have written picanm too: the saved table back. */
 if((records || b64_tiles_anims_changed()) && anim_restore(n,records,ui.arena_bytes-cooked))
  sys_error("ui: the saved picanm records were not written back");
 log_printf("ui: save snapshot map=%s stream=%lu freed=%ld changed=%lu payload=%ld max=%lu capture_us=%lu base_us=%lu encode_us=%lu restore_us=%lu\n",
            name,(unsigned long)n,(long)freed,(unsigned long)nonzero,(long)coded,(unsigned long)max,(unsigned long)(t1-t0),
            (unsigned long)(t2-t1),(unsigned long)(t3-t2),(unsigned long)(sys_time_us()-t3));
 if(records)log_printf("ui: save picanm records=%lu\n",(unsigned long)records);
 if(coded<0) { log_printf("ui: save too large: payload over %lu bytes\n",(unsigned long)max); return -2; }
 memset(ui.info,0,sizeof(ui.info));
 memcpy(ui.info,name,strlen(name));
 ui.info[16]=(uint8_t)ui.episode; ui.info[17]=(uint8_t)(ui.level<0 ? 255 : ui.level); ui.info[18]=(uint8_t)ui.skill;
 ui.info[19]=records ? INFO_VERSION_ANIM : INFO_VERSION;
 be32w(ui.info+20,ui.game_ticks); be32w(ui.info+24,n); be32w(ui.info+28,base_crc); be32w(ui.info+32,crc);
 be32w(ui.info+INFO_CART,ui.cart);
 be32w(ui.info+INFO_ANIM,records);
 if(ui.level>=0)copy_name((char *)ui.info+36,b64_ui_level_title(ui.episode,ui.level));
 ui.raw=n; ui.payload=(uint32_t)coded;
 if(b64_save_write_begin(ui.slot,ui.info,payload,(uint32_t)coded))return -1;
 ui.write_start=sys_time_us(); ui.write_frames=0;
 return 0;
}
/* Load a slot: 0 = the game runs the saved state; -1 = refused before the
 * map was touched; -2 = refused after (the map is a base, not the save). */
static int load_slot(uint32_t slot)
{
 b64_save_slot_t s[B64_SAVE_SLOTS]; uint32_t t0=sys_time_us(),t1,n,max=b64_save_payload_max(),base_crc,crc,records,total;
 int32_t got,raw; uint8_t *payload; char name[17];
 front_off();
 b64_save_slots(s);
 if(slot>=B64_SAVE_SLOTS || s[slot].state!=B64_SAVE_OK ||
    (s[slot].info[19]!=INFO_VERSION && s[slot].info[19]!=INFO_VERSION_ANIM)) {
  log_printf("ui: load refused slot %lu state=%u\n",(unsigned long)slot,slot<B64_SAVE_SLOTS ? s[slot].state : 255u);
  return -1;
 }
 if(b64_be32(s[slot].info+INFO_CART)!=ui.cart) {
  log_printf("ui: load refused slot %lu: a save of cart %lu, this is cart %lu\n",(unsigned long)slot,
             (unsigned long)b64_be32(s[slot].info+INFO_CART),(unsigned long)ui.cart);
  return -1;
 }
 n=b64_be32(s[slot].info+24);
 records=b64_be32(s[slot].info+INFO_ANIM);
 /* (tile numbers are checked against the tables once the map is bound) */
 if((s[slot].info[19]==INFO_VERSION_ANIM)!=(records!=0) || records>B64_TILE_MODEL_BASE) {
  log_printf("ui: load refused slot %lu: picanm records %lu\n",(unsigned long)slot,(unsigned long)records);
  return -1;
 }
 total=n+B64_SAVE_ANIM_RECORD*records;
 ui.arena=b64_tiles_borrow(&ui.arena_bytes);
 if(ui.arena_bytes<pad16(max)+pad16(total))return -1;
 payload=ui.arena+ui.arena_bytes-pad16(max);
 got=b64_save_read(slot,payload,pad16(max));
 if(got<0) { log_printf("ui: load refused slot %lu: read check\n",(unsigned long)slot); return -1; }
 raw=b64_save_decode(payload,(uint32_t)got,ui.arena,ui.arena_bytes-pad16(max));
 if(raw!=(int32_t)total) { log_printf("ui: load refused slot %lu: payload decodes to %ld of %lu\n",(unsigned long)slot,(long)raw,(unsigned long)total); return -1; }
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
 /* sw-sim.md 5.1: the saved picanm records over the cooked table, before
  * the first draw. */
 if(records || b64_tiles_anims_changed()) {
  if(anim_restore(n,records,pad16(total))) { log_printf("ui: load refused slot %lu: picanm records\n",(unsigned long)slot); return -2; }
  if(records)log_printf("ui: load picanm records=%lu\n",(unsigned long)records);
 }
 b64_msg_clear();   /* blood-view.md 5.7: a loaded game starts with no messages */
 ui.game_ticks=b64_be32(s[slot].info+20);
 log_printf("ui: load done slot=%lu map=%s stream=%lu payload=%ld game_tick=%lu read_decode_us=%lu map_load_us=%lu\n",
            (unsigned long)slot,name,(unsigned long)n,(long)got,(unsigned long)ui.game_ticks,(unsigned long)(t1-t0),
            (unsigned long)(sys_time_us()-t1));
 return 0;
}
/* The tests' save controls (test builds; decided, done and logged in code
 * unit `save`): 1 when the probe did nothing at `event`, else after its
 * power-on, with the medium's state. */
static int save_control(uint32_t event)
{
 uint32_t probe=ui.route->probe; int r;
 if(!B64_TEST || (probe!=B64_PROBE_SAVE_CUT && probe!=B64_PROBE_SAVE_CORRUPT))return 1;
 r=b64_save_test_control(probe,event,ui.slot,ui.writes,ui.payload);
 if(r<=0)b64_ui.has_medium=r==0;
 return r;
}
static void write_step(void)
{
 int r=b64_save_pump(WRITE_BUDGET_US);
 ++ui.write_frames;
 if(r>0)return;
 finish_busy(r ? B64_UI_SAVE_FAILED : B64_UI_SAVED);
 log_printf("ui: save %s slot=%lu payload=%lu frames=%lu write_us=%lu\n",r ? "failed" : "done",(unsigned long)ui.slot,
            (unsigned long)ui.payload,(unsigned long)ui.write_frames,(unsigned long)(sys_time_us()-ui.write_start));
 if(!r) { ++ui.writes; if(save_control(B64_SAVE_CONTROL_DONE)<=0)refresh_slots(); }
 else (void)save_control(B64_SAVE_CONTROL_FAILED);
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
#if B64_UI_EXT
 if(ui.mode==M_LOGO) { eng_cut_present(); ++ui.frames; return; }
#endif
#if B64_SW
 /* a cutscene in place of the frame; a fade has no menu */
 if(ui.mode==M_CUT) { eng_cut_present(); ++ui.frames; return; }
 if(ui.mode==M_FADE)menu=0;
#endif
 if(ui.online) {
  /* joining: LOADING (or the online menu) on its own background; then the
   * game, the online menu over it */
  b64_ui.in_game=(uint8_t)online_live();
  if(!b64_ui.in_game && !ui.pause_pending && code_is_loaded("front"))menu=1;
#if B64_PC
  b64_play_online_draw(tick,b64_front_frac_q16,menu ? draw_ui : NULL);
#else
  b64_play_online_draw(tick,0,menu ? draw_ui : NULL);
#endif
 } else if(ui.mode==M_PLAY || (ui.have_map && ui.mode!=M_TITLE)) {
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
 case B64_UI_SETTINGS: settings_save(); break;
 case B64_UI_NEW_MATCH: match_begin(&b64_ui.start); break;
 case B64_UI_NEW_GAME:
  if(level_screen(a,x,y,b64_ui_level_title(x,0)))break;
  new_game(x,y); break;
 case B64_UI_RESUME:
  /* online: the front's screen is LOADING again (a map change's) */
  if(ui.online)open_screen(B64_UI_JOINING);
  log_printf("ui: resume game tick %lu\n",(unsigned long)ui.game_ticks); start_play(); break;
 case B64_UI_JOIN: if(ui.mode==M_TITLE && !ui.online)online_join(0); break;
 case B64_UI_BROWSE: if(ui.mode==M_TITLE && !ui.online)online_join(1); break;
 case B64_UI_REFRESH: if(ui.online && b64_qw_client_state()==B64_QW_BROWSING)b64_qw_client_list_request(); break;
 case B64_UI_CONNECT:
  if(!ui.online || b64_qw_client_state()!=B64_QW_BROWSING)break;
  b64_qw_client_connect(x);
  open_screen(B64_UI_JOINING); start_play(); break;
 case B64_UI_DISCONNECT: if(ui.online)online_leave(0); break;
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
  { int32_t l=level_of(ui.stop.next_map);
   if(level_screen(a,0,0,l>=0 ? b64_ui_level_title(ui.episode,l) : ui.stop.next_map))break; }
  next_level(); break;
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
#if B64_PC
 b64_ui.typed_count=(uint8_t)sys_text_read(b64_ui.typed,sizeof(b64_ui.typed));
#endif
 if(ui.online)online_tick(pressed);
 switch(ui.mode) {
 case M_PLAY:
  if(b64_play_player_count()>1)match_tick(pad); else play_tick(pad,pressed);
  break;
 case M_SAVE:
  /* The frame with the busy line was drawn last tick: now the snapshot. */
  if(!units_ready())break;
  /* The power-cut control: the second write stops after its erase and two
   * payload pages (every E1M1 payload has more pages than that). */
  (void)save_control(B64_SAVE_CONTROL_ARM);
  { int s=save_snapshot();
   if(s) { finish_busy(s==-2 ? B64_UI_SAVE_TOO_LARGE : B64_UI_SAVE_FAILED); ui.mode=M_PAUSE; log_printf("ui: save failed\n"); break; } }
  ui.mode=M_WRITE; break;
 case M_WRITE: write_step(); break;
#if B64_UI_EXT
 case M_LEVEL: level_step(); break;   /* the loading screen was drawn last tick */
 case M_LOGO: logo_step(pressed); break;
#endif
#if B64_SW
 case M_FADE: fade_tick(); break;
 case M_CUT: cut_tick(pressed); break;
#endif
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
  /* The settings swap (settings_save): pads ignored until front is back. */
  if(ui.swap) { if(ui.swap==1)settings_swap_step(); break; }
  /* Menus: the front unit, once the planner has it loaded. */
  if(!code_is_loaded("front"))break;
  if(ui.pause_pending) {
   ui.pause_pending=0;
   open_screen(ui.mode==M_STATS ? B64_UI_STATS : ui.mode==M_MATCH_END ? B64_UI_MATCH_END :
               ui.online ? B64_UI_NET_PAUSE : B64_UI_PAUSE);
  }
  b64_ui.pressed=pressed;
  (void)code_call("front",B64_UI_OP_INPUT);
  action();
  settings_pump(WRITE_BUDGET_US);
 }
 /* Play ticks run as many as are due before a frame; every other tick
  * (menus, a save or load in steps) is its own frame, and so is a tick
  * with a picture. */
 if(ui.mode!=M_PLAY || route->shot)b64_scene_mark(B64_SCENE_DRAW);
}
void b64_front_draw(const b64_route_t *route,uint32_t tick)
{
 draw(tick);
 if(route->shot) {
  if(sys_shot_index(ui.shots++)<0)sys_error("ui: picture %lu failed",(unsigned long)ui.shots-1u);
  /* SCREEN EDGE (test/run/hudedge-checks.py): the setting and where the
   * message lines began */
  log_printf("hud: shot %lu edge=%u,%u msg_left=%ld\n",(unsigned long)ui.shots-1u,(unsigned)b64_draw2d_edge_x,
             (unsigned)b64_draw2d_edge_y,(long)b64_msg_left);
 }
#if B64_PC
 /* (online, the PC draws a tick more than once) */
 if(ui.online)return;
#endif
 if(tick==route->ticks) {
  /* a test scene that ends online (test/scenes/net-qw-n64-bb1.route) */
  if(ui.online)b64_qw_client_report();
  log_printf("front: ticks=%lu frames=%lu game_ticks=%lu mode=%d shots=%lu writes=%lu\n",(unsigned long)tick,
             (unsigned long)ui.frames,(unsigned long)ui.game_ticks,ui.mode,(unsigned long)ui.shots,(unsigned long)ui.writes);
  b64_play_loops();
  log_flush();
  if(!ui.shots && sys_shot_index(0)<0)sys_error("ui: picture failed");
 }
}
