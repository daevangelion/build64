/* SPDX-License-Identifier: MIT */
/* Code unit `front`: the front end's screens (include/b64/ui.h) - title,
 * main menu, episode and skill lists, save slots, options, pause, level
 * end, and local multiplayer's (D23) match settings, join screen and match
 * end - as a menu stack kept in b64_ui.menu, drawn with the cooked UI
 * section's pictures, fonts and strings (docs/formats/n64-ui.md). OPEN
 * resets the stack, INPUT reads b64_ui.pressed and may set an action, DRAW
 * only draws, PRELOAD puts every tile the screens draw in the tile cache
 * (returns the tiles refused). No writable state in this unit.
 *
 * Online play (D26): JOIN SERVER, the main menu's last row when the
 * platform has a link transport (b64_ui.net), opens the SERVER BROWSER
 * through a bridge (the cart), joins at once a host test client given an
 * address, and on the PC opens the server screen: SERVER BROWSER, then
 * ADDRESS and NAME, text fields edited from the keyboard (b64_ui.typed: A
 * opens a field, Enter or Esc closes it), then CONNECT.
 * The SERVER BROWSER (B64_UI_BROWSER, docs/specs/net-master.md 3):
 * SEARCHING... until the list is whole, then on a dark panel a header
 * (NAME, MAP, PLAYERS), one row per server (name, map, players/slots,
 * ping; NO REPLY for one that did not answer), greyed and passed over by
 * the cursor when it cannot be joined (another protocol, on the N64 a
 * custom map only the PC can load), and REFRESH; A joins a row, B leaves.
 * The online menu (B64_UI_NET_PAUSE): RESUME, DISCONNECT. While joining
 * (B64_UI_JOINING): LOADING... on the menu picture; for a custom map the
 * bridge's progress under it (docs/specs/net-custommaps.md 2): the phase,
 * bytes and percent, and a bar. */
#include <string.h>
#include "b64/ui.h"
#include "b64/in.h"
#include "b64/eng.h"
#include "b64/game.h"
#include "engine/ui/front.h"
#include "engine/ui/online.h"
#include "engine/test/play.h"
#include "b64/render.h"
#include "b64/gpu.h"
#include "b64/limits.h"
#include "engine/net/qw_client.h"
/* b64_ui.menu: the stack depth, the chosen episode, then per level the
 * menu id and its cursor; the server screen's field being edited (0 none,
 * 1 + its row). */
enum { M_DEPTH, M_EPISODE, M_ID, M_CUR = M_ID + 8, M_EDIT = M_CUR + 8, M_END };
typedef char front_menu_fits[M_END<=(int)sizeof(b64_ui.menu) ? 1 : -1];
enum { MN_TITLE, MN_MAIN, MN_EPISODE, MN_SKILL, MN_LOAD, MN_SAVE, MN_OPTIONS, MN_PAUSE, MN_STATS, MN_MP, MN_JOIN,
       MN_MATCH_END, MN_SERVER, MN_NET_PAUSE, MN_LOADING, MN_BROWSER };
/* The server screen's rows (PC). */
enum { SV_BROWSER, SV_ADDRESS, SV_NAME, SV_CONNECT, SV_COUNT };
/* The server browser's lines: the step and the lines shown at once under
 * the header (servers and REFRESH, the small font). */
#define BR_STEP 12
#define BR_ROWS 10u
enum { OPT_FX, OPT_MUSIC, OPT_LAYOUT, OPT_TURN, OPT_LOOK, OPT_TEXTURES, OPT_EDGE, OPT_COUNT };
/* The MULTIPLAYER screen's rows (b64_ui.mp), START last. */
enum { MP_MODE, MP_PLAYERS, MP_EPISODE, MP_LEVEL, MP_SKILL, MP_MONSTERS, MP_WEAPONS, MP_ITEMS, MP_RESPAWN, MP_FF, MP_KEYS,
       MP_DROP, MP_FRAGS, MP_MINUTES, MP_START, MP_COUNT };
typedef char front_drop_fits[B64_UI_SETTINGS_DROP>=sizeof(b64_ui_options_t) &&
                             B64_UI_SETTINGS_DROP<B64_SAVE_SETTINGS_BYTES ? 1 : -1];
/* One read-only table: the MIPS compiler puts const objects of 8 bytes or
 * less in .sdata, which a unit may not hold (writable sections stay
 * resident). The main menu's MULTIPLAYER is its last row, so that the
 * single-player rows keep their places. Options: label, lowest, highest
 * and default value. MP rows: label, lowest and highest value (episode,
 * level and skill bounds come from the game's table); the frag and minute
 * limits' steps. */
enum { T_MAIN = 0, MAIN_ITEMS = 4, T_PAUSE = 4, PAUSE_ITEMS = 5, T_NAME = 9, T_LO = T_NAME + OPT_COUNT,
       T_HI = T_LO + OPT_COUNT, T_DEF = T_HI + OPT_COUNT, T_BUSY = T_DEF + OPT_COUNT,
       T_MP_NAME = T_BUSY + 6, T_MP_LO = T_MP_NAME + MP_COUNT, T_MP_HI = T_MP_LO + MP_COUNT,
       T_FRAGS = T_MP_HI + MP_COUNT, FRAG_STEPS = 11, T_MINUTES = T_FRAGS + FRAG_STEPS, MINUTE_STEPS = 8,
       T_END = T_MINUTES + MINUTE_STEPS };
static const uint8_t table[T_END] = {
 S_NEW_GAME, S_LOAD_GAME, S_OPTIONS, S_MULTIPLAYER,
 S_RESUME, S_SAVE_GAME, S_LOAD_GAME, S_OPTIONS, S_QUIT,
 S_FX, S_MUSIC, S_CONTROLS, S_TURN, S_LOOK, S_TEXTURES, S_EDGE,
 0, 0, 0, 1, 1, 0, 0,
 15, 15, 1, 9, 9, 1, 6,
 12, 12, 0, 5, 5, 0, 0,
 0, S_SAVING, S_LOADING, S_SAVED, S_SAVE_FAILED, S_LOAD_FAILED,
 S_MODE, S_PLAYERS, S_EPISODE, S_MAP, S_SKILL, S_MONSTERS, S_WEAPONS, S_ITEMS, S_SPAWN, S_FF, S_KEYS, S_DROP_PACKS,
 S_FRAG_LIMIT, S_TIME_LIMIT, S_START,
 GAME_MODE_COOP, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
 GAME_MODE_TEAMS, GAME_PLAYERS_MAX, 0, 0, 0, 2, 3, 2, 2, 1, 2, 1, FRAG_STEPS-1, MINUTE_STEPS-1, 0,
 0, 5, 10, 15, 20, 25, 30, 40, 50, 75, 100,
 0, 5, 10, 15, 20, 30, 45, 60
};
static unsigned depth(void) { return b64_ui.menu[M_DEPTH]; }
static unsigned top(void) { return b64_ui.menu[M_ID+depth()-1u]; }
static unsigned cursor(void) { return b64_ui.menu[M_CUR+depth()-1u]; }
static void set_cursor(unsigned c) { b64_ui.menu[M_CUR+depth()-1u]=(uint8_t)c; }
static void reset(unsigned id) { b64_ui.menu[M_DEPTH]=1; b64_ui.menu[M_ID]=(uint8_t)id; b64_ui.menu[M_CUR]=0; }
static void push(unsigned id,unsigned c)
{
 unsigned d=depth();
 if(d>=8u)return;
 b64_ui.menu[M_ID+d]=(uint8_t)id; b64_ui.menu[M_CUR+d]=(uint8_t)c; b64_ui.menu[M_DEPTH]=(uint8_t)(d+1u);
}
/* The episode list's rows: the game's episodes but those absent from this
 * cart (b64_ui.absent), in the game's order. */
static unsigned episode_rows(void)
{
 unsigned e,n=0;
 for(e=0;e<b64_ui.episodes;++e)n+=!((b64_ui.absent>>e)&1u);
 return n;
}
static unsigned episode_at(unsigned row)
{
 unsigned e;
 for(e=0;e<b64_ui.episodes;++e)if(!((b64_ui.absent>>e)&1u) && !row--)return e;
 return 0;
}
static unsigned items(unsigned id)
{
 switch(id) {
 case MN_MAIN: return MAIN_ITEMS+(b64_ui.net!=0);
 case MN_EPISODE: return episode_rows();
 case MN_SKILL: return b64_ui.skills;
 case MN_LOAD: case MN_SAVE: return B64_SAVE_SLOTS;
 case MN_OPTIONS: return OPT_COUNT;
 case MN_PAUSE: return PAUSE_ITEMS;
 case MN_MP: return MP_COUNT;
 case MN_SERVER: return SV_COUNT;
 case MN_NET_PAUSE: return 2;
 case MN_BROWSER: return b64_ui.servers && b64_ui.servers->done ? b64_ui.servers->count+1u : 0u;
 default: return 0;
 }
}
static uint8_t *option(unsigned i)
{
 b64_ui_options_t *o=&b64_ui.options;
 return i==OPT_FX ? &o->fx : i==OPT_MUSIC ? &o->music : i==OPT_LAYOUT ? &o->layout : i==OPT_TURN ? &o->turn :
        i==OPT_LOOK ? &o->look : i==OPT_TEXTURES ? &o->textures : &o->edge;
}
static void act(unsigned action,unsigned arg0,unsigned arg1)
{ b64_ui.action=(uint8_t)action; b64_ui.arg0=(uint8_t)arg0; b64_ui.arg1=(uint8_t)arg1; }
static void step_option(unsigned i,int dir)
{
 uint8_t *v=option(i); int n=*v+dir;
 if(n<table[T_LO+i] || n>table[T_HI+i])return;
 *v=(uint8_t)n; act(B64_UI_OPTIONS,0,0);
}
/* B64_UI_OP_OPTIONS: the options of the settings record's bytes when every
 * value is in its range, else every option its default (1); the bytes
 * then hold the options taken. */
static uint32_t options_whole(void)
{
 unsigned i; uint32_t r=0;
 memcpy(&b64_ui.options,b64_ui.settings,sizeof(b64_ui.options));
 for(i=0;i<OPT_COUNT && *option(i)>=table[T_LO+i] && *option(i)<=table[T_HI+i];++i) { }
 if(i<OPT_COUNT) { for(i=0;i<OPT_COUNT;++i)*option(i)=table[T_DEF+i]; r=1; }
 memcpy(b64_ui.settings,&b64_ui.options,sizeof(b64_ui.options));
 return r;
}
static int loadable(unsigned slot)
{ return b64_ui.has_medium && b64_ui.slot[slot].state==B64_SAVE_OK && !b64_ui.slot[slot].other; }
/* ---- online play ---- */
/* A server the browser may join: not one of another protocol, on the N64
 * not a custom map only the PC can load. One that did not answer may be
 * tried (the join gives up after 15 s): a server the bridge was given. */
static int joinable(const b64_net_server_t *e)
{
#if !B64_PC
 if(e->flags&B64_NET_STATUS_PC_ONLY)return 0;
#endif
 return e->state!=B64_NET_LIST_PROTOCOL;
}
#if B64_PC
/* A server screen field (row SV_ADDRESS or SV_NAME) and its room. */
static char *field(unsigned row,unsigned *room)
{
 *room=row==SV_ADDRESS ? sizeof(b64_ui.net_address) : sizeof(b64_ui_join.name);
 return row==SV_ADDRESS ? b64_ui.net_address : b64_ui_join.name;
}
/* The edited field takes the tick's typed characters. */
static void edit(void)
{
 unsigned room,i,n; char *f=field(b64_ui.menu[M_EDIT]-1u,&room);
 for(i=0;i<b64_ui.typed_count && i<sizeof(b64_ui.typed);++i) {
  char c=b64_ui.typed[i];
  n=(unsigned)strlen(f);
  if(c=='\r' || c==27) { b64_ui.menu[M_EDIT]=0; return; }
  if(c=='\b') { if(n)f[n-1u]=0; }
  else if(c>=32 && c<127 && n+1u<room) { f[n]=c; f[n+1u]=0; }
 }
}
#endif
/* The join's rate and reach; the player's name until one is given: PLAYER
 * (the string's trailing space dropped). */
static void join_defaults(void)
{
 char *e,*n=b64_ui_join.name;
 b64_ui_join.rate=1; b64_ui_join.reach=b64_ui.net==2 ? B64_QW_REACH_PC : B64_QW_REACH_N64;
 if(n[0])return;
 e=front_copy(n,front_string(S_PLAYER));
 while(e>n && e[-1]==' ')*--e=0;
}
/* ---- local multiplayer ---- */
static uint8_t *mp_value(unsigned row)
{
 b64_ui_match_t *m=&b64_ui.mp;
 switch(row) {
 case MP_MODE: return &m->mode;
 case MP_PLAYERS: return &m->players;
 case MP_EPISODE: return &m->episode;
 case MP_LEVEL: return &m->level;
 case MP_SKILL: return &m->skill;
 case MP_MONSTERS: return &m->monsters;
 case MP_WEAPONS: return &m->weapons;
 case MP_ITEMS: return &m->items;
 case MP_RESPAWN: return &m->respawn;
 case MP_FF: return &m->ff;
 case MP_KEYS: return &m->keys;
 case MP_DROP: return &m->drop;
 case MP_FRAGS: return &m->frags;
 default: return &m->minutes;
 }
}
/* An episode the match's mode may play: BloodBath's for BloodBath and
 * teams, the others for co-op; one with levels. */
static int mp_episode_ok(unsigned e)
{
 return e<b64_ui.episodes && b64_ui.levels[e] && !((b64_ui.absent>>e)&1u) &&
        !(b64_ui.ep_flags[e]&GAME_EP_BLOODBATH_ONLY)==(b64_ui.mp.mode==GAME_MODE_COOP);
}
/* The game's front-end services this unit reads itself (include/b64/game.h;
 * the driver checked the game at begin). */
extern const char *game_level_title(int32_t e, int32_t l) __attribute__((weak));
extern int32_t game_episode_flags(int32_t episode) __attribute__((weak));
extern void game_match_stats(game_match_stats_t *out) __attribute__((weak));
/* The edited match made whole: an episode its mode may play, a level and
 * skill in range, the level's title for the screen. */
static void mp_fix(void)
{
 b64_ui_match_t *m=&b64_ui.mp; unsigned e;
 if(!mp_episode_ok(m->episode)) {
  for(e=0;e<b64_ui.episodes && !mp_episode_ok(e);++e) { }
  m->episode=(uint8_t)(e<b64_ui.episodes ? e : 0); m->level=0;
 }
 if(m->episode<b64_ui.episodes && m->level>=b64_ui.levels[m->episode])m->level=0;
 b64_ui.mp_level[0]=0;
 if(game_level_title && m->episode<b64_ui.episodes && b64_ui.levels[m->episode]) {
  const char *t=game_level_title(m->episode,m->level); unsigned i=0;
  for(;t && i<B64_UI_NAME-1u && t[i];++i)b64_ui.mp_level[i]=t[i];
  b64_ui.mp_level[i]=0;
 }
}
/* The MULTIPLAYER screen's first opening: the episodes' flags and the
 * match's defaults (co-op of two with monsters; the frag limit 20, no time
 * limit: D23; DROP PACKS as the settings record keeps it, else off; the
 * rest as the game's own multiplayer menu opens). */
static void mp_open(void)
{
 b64_ui_match_t *m=&b64_ui.mp; unsigned e;
 if(!m->players) {
  for(e=0;e<b64_ui.episodes;++e)b64_ui.ep_flags[e]=(uint8_t)(game_episode_flags ? game_episode_flags((int32_t)e) : 0);
  m->mode=GAME_MODE_COOP; m->players=2; m->skill=b64_ui.skill_default; m->monsters=1; m->ff=1; m->frags=20;
  m->drop=b64_ui.settings[B64_UI_SETTINGS_DROP]==1u;
 }
 mp_fix();
}
/* Leaving the MULTIPLAYER screen (B, or START to the join screen): the
 * settings record written when DROP PACKS changed since it was read or
 * written. */
static void mp_keep(void)
{
 if(b64_ui.settings[B64_UI_SETTINGS_DROP]==b64_ui.mp.drop)return;
 b64_ui.settings[B64_UI_SETTINGS_DROP]=b64_ui.mp.drop;
 act(B64_UI_SETTINGS,0,0);
}
/* The match-end screen's numbers (game_match_stats). */
static void match_end_open(void)
{
 game_match_stats_t s; unsigned k;
 s.players=0; s.mode=0; s.time_ticks=0; s.team_score[0]=s.team_score[1]=0;
 for(k=0;k<4u;++k)s.frags[k]=s.deaths[k]=0;
 if(game_match_stats)game_match_stats(&s);
 b64_ui.end_players=(uint8_t)(s.players<0 ? 0 : s.players>4 ? 4 : s.players); b64_ui.end_mode=(uint8_t)s.mode;
 for(k=0;k<4u;++k) { b64_ui.end_frags[k]=(int16_t)s.frags[k]; b64_ui.end_deaths[k]=(int16_t)s.deaths[k]; }
 b64_ui.end_team[0]=(int16_t)s.team_score[0]; b64_ui.end_team[1]=(int16_t)s.team_score[1]; b64_ui.end_ticks=s.time_ticks;
 eng_log("front: match end players=%ld frags=%ld,%ld,%ld,%ld teams=%ld,%ld time=%ld\n",(long)s.players,(long)s.frags[0],
         (long)s.frags[1],(long)s.frags[2],(long)s.frags[3],(long)s.team_score[0],(long)s.team_score[1],(long)s.time_ticks);
}
/* The step of a limit (frags, minutes) holding v, else the first. */
static unsigned limit_step(unsigned first,unsigned steps,unsigned v)
{
 unsigned i;
 for(i=0;i<steps;++i)if(table[first+i]==v)return i;
 return 0;
}
/* The frag and time limits are BloodBath's and teams'. */
static int mp_row_on(unsigned row) { return (row!=MP_FRAGS && row!=MP_MINUTES) || b64_ui.mp.mode!=GAME_MODE_COOP; }
static void mp_step(unsigned row,int dir)
{
 b64_ui_match_t *m=&b64_ui.mp; unsigned i,n;
 if(row>=MP_START || !mp_row_on(row))return;
 if(row==MP_EPISODE) {
  for(i=1,n=b64_ui.episodes;i<n;++i) {
   unsigned e=(m->episode+(dir>0 ? i : n-i))%n;
   if(mp_episode_ok(e)) { m->episode=(uint8_t)e; m->level=0; mp_fix(); return; }
  }
  return;
 }
 if(row==MP_LEVEL || row==MP_SKILL) {
  unsigned top=row==MP_LEVEL ? (m->episode<b64_ui.episodes ? b64_ui.levels[m->episode] : 0u) : b64_ui.skills;
  uint8_t *v=mp_value(row); int k=*v+dir;
  if(k<0 || k>=(int)top)return;
  *v=(uint8_t)k; mp_fix(); return;
 }
 if(row==MP_FRAGS || row==MP_MINUTES) {
  unsigned first=row==MP_FRAGS ? T_FRAGS : T_MINUTES,steps=row==MP_FRAGS ? FRAG_STEPS : MINUTE_STEPS;
  int k=(int)limit_step(first,steps,*mp_value(row))+dir;
  if(k<0 || k>=(int)steps)return;
  *mp_value(row)=table[first+(unsigned)k]; return;
 }
 {
  uint8_t *v=mp_value(row); int k=*v+dir;
  if(k<table[T_MP_LO+row] || k>table[T_MP_HI+row])return;
  *v=(uint8_t)k; mp_fix();
 }
}
/* Every player's pad connected (players 0..n-1 on ports 0..n-1). */
static int mp_ready(void) { unsigned need=(1u<<b64_ui.mp.players)-1u; return (b64_ui.pads&need)==need; }
/* The menu's match as the game's (b64_ui.start, B64_UI_NEW_MATCH). */
static void mp_start(void)
{
 const b64_ui_match_t *m=&b64_ui.mp; game_match_t *g=&b64_ui.start;
 memset(g,0,sizeof(*g));
 g->mode=m->mode; g->players=m->players; g->episode=m->episode; g->level=m->level; g->skill=m->skill;
 g->monsters=m->monsters; g->weapons=m->weapons; g->items=m->items; g->respawn=m->respawn; g->friendly_fire=m->ff;
 g->keys=m->keys;
 g->drop_packs=m->drop;
 if(m->mode!=GAME_MODE_COOP) { g->frag_limit=m->frags; g->time_limit_ticks=(int32_t)m->minutes*60*30; }
 act(B64_UI_NEW_MATCH,0,0);
}
/* An episode with no levels (the shareware's episodes 2-4: titles without
 * maps) is listed but cannot be chosen; the cursor passes over it. Row i of
 * the episode list is episode episode_at(i): an episode whose maps are not
 * on this cart (b64_ui.absent) has no row. */
static int selectable(unsigned id,unsigned i)
{
 /* a match is not saved or loaded (D23) */
 if(id==MN_PAUSE)return !b64_ui.match || (i!=1u && i!=2u);
 if(id==MN_MP)return mp_row_on(i);
 if(id==MN_BROWSER)return i>=b64_ui.servers->count || joinable(&b64_ui.servers->e[i]);
 return id!=MN_EPISODE || (i<episode_rows() && b64_ui.levels[episode_at(i)]);
}
/* The first selectable row of id at or after c, going by dir (+1, -1), with
 * wrap-around; c itself when none is. */
static unsigned next_row(unsigned id,unsigned c,int dir)
{
 unsigned n=items(id),i,r=c;
 for(i=0;i<n;++i) {
  r=dir>0 ? (r+1u<n ? r+1u : 0u) : (r ? r-1u : n-1u);
  if(selectable(id,r))return r;
 }
 return c;
}
static void choose(unsigned id,unsigned c)
{
 if(!selectable(id,c))return;
 switch(id) {
 case MN_MAIN:
  if(c==0 && b64_ui.episodes) {
   unsigned first=selectable(MN_EPISODE,0) ? 0u : next_row(MN_EPISODE,0,1);
   if(selectable(MN_EPISODE,first))push(MN_EPISODE,first);
  }
  else if(c==1)push(MN_LOAD,0);
  else if(c==2)push(MN_OPTIONS,0);
  else if(c==3) { push(MN_MP,0); mp_open(); }
  else if(c==MAIN_ITEMS) {
   join_defaults();
#if B64_PC
   if(b64_ui.net==2)push(MN_SERVER,b64_ui.net_address[0] ? SV_CONNECT : SV_ADDRESS);
   else
#endif
   act(b64_ui.net==1 ? B64_UI_BROWSE : B64_UI_JOIN,0,0);
  }
  break;
 case MN_EPISODE:
  if(!b64_ui.skills)break;
  b64_ui.menu[M_EPISODE]=(uint8_t)episode_at(c);
  push(MN_SKILL,b64_ui.skill_default<b64_ui.skills ? b64_ui.skill_default : 0u);
  break;
 case MN_SKILL: act(B64_UI_NEW_GAME,b64_ui.menu[M_EPISODE],c); break;
 case MN_LOAD: if(loadable(c))act(B64_UI_LOAD,c,0); break;
 case MN_SAVE: if(b64_ui.has_medium)act(B64_UI_SAVE,c,0); break;
 case MN_OPTIONS: if(c==OPT_LAYOUT || c==OPT_TEXTURES)step_option(c,*option(c) ? -1 : 1); break;
 case MN_MP: if(c==MP_START) { mp_keep(); push(MN_JOIN,0); } else mp_step(c,1); break;
#if B64_PC
 case MN_SERVER:
  if(c==SV_BROWSER)act(B64_UI_BROWSE,0,0);
  else if(c==SV_CONNECT) { if(b64_ui.net_address[0])act(B64_UI_JOIN,0,0); }
  else b64_ui.menu[M_EDIT]=(uint8_t)(c+1u);
  break;
#endif
 case MN_BROWSER:
  if(c==b64_ui.servers->count)act(B64_UI_REFRESH,0,0);
  else act(B64_UI_CONNECT,c,0);
  break;
 case MN_NET_PAUSE: act(c ? B64_UI_DISCONNECT : B64_UI_RESUME,0,0); break;
 case MN_PAUSE:
  if(c==0)act(B64_UI_RESUME,0,0);
  else if(c==1)push(MN_SAVE,0);
  else if(c==2)push(MN_LOAD,0);
  else if(c==3)push(MN_OPTIONS,0);
  else act(B64_UI_QUIT,0,0);
  break;
 default: break;
 }
}
static void back(void)
{
 if(depth()>1u) {
  /* leaving the options: the record written when they changed */
  if(top()==MN_OPTIONS && memcmp(b64_ui.settings,&b64_ui.options,sizeof(b64_ui.options))) {
   memcpy(b64_ui.settings,&b64_ui.options,sizeof(b64_ui.options));
   act(B64_UI_SETTINGS,0,0);
  }
  if(top()==MN_MP)mp_keep();
  b64_ui.menu[M_DEPTH]=(uint8_t)(depth()-1u);
  return;
 }
 if(top()==MN_MAIN)reset(MN_TITLE);
 else if(top()==MN_PAUSE || top()==MN_NET_PAUSE)act(B64_UI_RESUME,0,0);
 else if(top()==MN_BROWSER)act(B64_UI_DISCONNECT,0,0);
}
static void input(void)
{
 uint16_t p=b64_ui.pressed; unsigned id,n,c;
 if(b64_ui.busy==B64_UI_SAVING || b64_ui.busy==B64_UI_LOADING)return;
 /* A result line stays up until the next press, which only clears it. */
 if(b64_ui.busy!=B64_UI_IDLE) { if(p)b64_ui.busy=B64_UI_IDLE; return; }
 if(b64_ui.note[0]) { if(p)b64_ui.note[0]=0; return; }
#if B64_PC
 /* A text field being edited takes the keyboard's characters, no buttons. */
 if(b64_ui.menu[M_EDIT]) { edit(); return; }
#endif
 /* The browser's cursor kept on a row it may take when the list comes. */
 if(depth() && top()==MN_BROWSER && (n=items(MN_BROWSER))!=0) {
  c=cursor();
  if(c>=n)c=n-1u;
  if(!selectable(MN_BROWSER,c))c=next_row(MN_BROWSER,c,1);
  set_cursor(c);
 }
 if(!p || !depth())return;
 id=top(); n=items(id); c=cursor();
 if(id==MN_TITLE) { if(p&(B64_PAD_START|B64_PAD_A))reset(MN_MAIN); return; }
 if(id==MN_STATS) { if(p&(B64_PAD_START|B64_PAD_A))act(B64_UI_CONTINUE,0,0); return; }
 if(id==MN_MATCH_END) {
  /* the same match again, or the title */
  const game_match_t *g=b64_play_current_match();
  if((p&(B64_PAD_START|B64_PAD_A)) && g) { b64_ui.start=*g; act(B64_UI_NEW_MATCH,0,0); }
  else if(p&B64_PAD_B)act(B64_UI_QUIT,0,0);
  return;
 }
 if(id==MN_JOIN) {
  if(p&B64_PAD_B)back();
  else if((p&(B64_PAD_START|B64_PAD_A)) && mp_ready())mp_start();
  return;
 }
 /* START on the pause root resumes; elsewhere it is A. */
 if((p&B64_PAD_START) && (id==MN_PAUSE || id==MN_NET_PAUSE)) { act(B64_UI_RESUME,0,0); return; }
 if(c>=n && n)c=n-1u;
 if(p&B64_PAD_B)back();
 else if(p&(B64_PAD_A|B64_PAD_START)) { if(n)choose(id,c); }
 else if(p&B64_PAD_UP) { if(n)set_cursor(next_row(id,c,-1)); }
 else if(p&B64_PAD_DOWN) { if(n)set_cursor(next_row(id,c,1)); }
 else if(id==MN_OPTIONS && (p&(B64_PAD_LEFT|B64_PAD_RIGHT)))step_option(c,p&B64_PAD_LEFT ? -1 : 1);
 else if(id==MN_MP && (p&(B64_PAD_LEFT|B64_PAD_RIGHT)))mp_step(c,p&B64_PAD_LEFT ? -1 : 1);
}
/* ---- drawing ---- */
static unsigned row_style(unsigned i,int enabled) { return !enabled ? ST_OFF : i==cursor() ? ST_SELECT : ST_ITEM; }
static void banner(const char *title)
{
 front_picture(PIC_BANNER);
 front_text_fit(ST_BANNER,front_layout(L_ITEM_X),front_layout(L_BANNER_Y),title,FRONT_CENTRE,front_layout(L_BANNER_W));
}
/* A plain list under its title: the step shrinks to keep ITEM_ROWS rows' height. */
static void list(unsigned id,unsigned title)
{
 int32_t step=front_layout(L_ITEM_STEP),rows=front_layout(L_ITEM_ROWS),y=front_layout(L_ITEM_Y),x=front_layout(L_ITEM_X);
 unsigned i,n=items(id); int32_t e[4];
 b64_draw2d_inset(e);
 banner(front_string(title));
 if((int32_t)n>rows)step=step*rows/(int32_t)n;
 for(i=0;i<n;++i) {
  const char *text=id==MN_MAIN ? front_string(i<MAIN_ITEMS ? table[T_MAIN+i] : S_JOIN_SERVER) :
                   id==MN_PAUSE ? front_string(table[T_PAUSE+i]) :
                   id==MN_NET_PAUSE ? front_string(i ? S_DISCONNECT : S_RESUME) :
                   id==MN_EPISODE ? b64_ui.episode[episode_at(i)] : b64_ui.skill[i];
  front_text_fit(row_style(i,selectable(id,i)),x,y+(int32_t)i*step,text,FRONT_CENTRE,
                 2*(x<160 ? x-e[0] : 320-x-e[2])-16);
 }
}
/* Text built here is bounded: section strings are at most 31 characters
 * (front_check), numbers at most 10 digits. */
static char *mmss(char *p,uint32_t seconds)
{
 p=front_number(p,seconds/60u,1); *p++=':'; return front_number(p,seconds%60u,2);
}
/* SCREEN EDGE's guide while its row is selected: a white frame one pixel
 * wide at the inset edge of the whole screen, over everything drawn, for
 * lining up with the television's edge. */
static void guide(void)
{
 int32_t x=4*b64_draw2d_edge,y=3*b64_draw2d_edge,r=B64_WIDTH-x,b=B64_HEIGHT-y; uint8_t white[4];
 memset(white,255,sizeof(white));
 b64_draw2d_flush();
 b64_gpu_tint(white,x,y,r,y+1); b64_gpu_tint(white,x,b-1,r,b);
 b64_gpu_tint(white,x,y+1,x+1,b-1); b64_gpu_tint(white,r-1,y+1,r,b-1);
}
static void options(void)
{
 int32_t y=front_layout(L_ITEM_Y),step=front_layout(L_ITEM_STEP); unsigned i;
 for(i=0;i<OPT_COUNT;++i,y+=step) {
  unsigned s=row_style(i,1),v=*option(i); char num[12];
  front_text(s,0,front_layout(L_OPT_LABEL_X),y,front_string(table[T_NAME+i]),FRONT_LEFT);
  if(i==OPT_LAYOUT)front_text(s,0,front_layout(L_OPT_VALUE_X),y,front_string(v ? S_SWAPPED : S_STANDARD),FRONT_RIGHT);
  else if(i==OPT_TEXTURES)front_text(s,0,front_layout(L_OPT_VALUE_X),y,front_string(v ? S_SHARP : S_SMOOTH),FRONT_RIGHT);
  else { front_number(num,v,1); front_text(s,0,front_layout(L_OPT_VALUE_X),y,num,FRONT_RIGHT); }
 }
 if(cursor()==OPT_EDGE)guide();
}
#if B64_PC
/* The server screen: SERVER BROWSER, each field's label, its text right of
 * it (a cursor while edited), CONNECT under them. */
static void server(void)
{
 int32_t y=front_layout(L_ITEM_Y),step=front_layout(L_ITEM_STEP),lx=front_layout(L_OPT_LABEL_X)-24;
 int32_t vx=front_layout(L_OPT_VALUE_X)+24; unsigned i,room; char line[52],*e;
 banner(front_string(S_JOIN_SERVER));
 front_text(row_style(SV_BROWSER,1),0,front_layout(L_ITEM_X),y,front_string(S_BROWSER),FRONT_CENTRE);
 for(i=SV_ADDRESS,y+=step;i<SV_CONNECT;++i,y+=step) {
  unsigned s=row_style(i,1);
  const char *label=front_string(i==SV_ADDRESS ? S_ADDRESS : S_NAME);
  e=front_copy(line,field(i,&room));
  if(b64_ui.menu[M_EDIT]==i+1u && (b64_ui.clock&32)) { e[0]='_'; e[1]=0; }
  front_text(s,0,lx,y,label,FRONT_LEFT);
  front_text_fit(s,vx,y,line,FRONT_RIGHT,vx-lx-front_width(s,0,label)-12);
 }
 front_text(row_style(SV_CONNECT,b64_ui.net_address[0]!=0),0,front_layout(L_ITEM_X),y+step/2,front_string(S_CONNECT),
            FRONT_CENTRE);
}
#endif
/* s in capitals (the fonts' letters) into p, cut to `room` pixels in the
 * small font of `style`. */
static const char *caps_fit(char *p,const char *s,unsigned style,int32_t room)
{
 char *e=front_copy(p,s),*q;
 for(q=p;*q;++q)if(*q>='a' && *q<='z')*q=(char)(*q-32);
 while(e>p && front_width(style,1,p)>room)*--e=0;
 return p;
}
/* The server browser: on a dark panel inside the screen edge (the menu
 * picture's figures stand behind the rows), a header (NAME, MAP, PLAYERS;
 * a ping carries its MS), then per server its name, map, players/slots
 * and ping, or why it cannot be joined, in the bridge's order (by ping);
 * REFRESH the last line. The lines scroll with the cursor, whose line is
 * lit. Columns from the panel's right: ping, players right-aligned, map,
 * and the name in what is left. */
static void browser(void)
{
 const b64_net_list_t *l=b64_ui.servers;
 const uint8_t panel[4]={0,0,0,176},lit[4]={255,255,255,40};
 int32_t e[4],left,right,x0,xm,xp,xr,y,h; unsigned i,n,c=cursor(),first,shown; char line[40];
 banner(front_string(S_BROWSER));
 if(!l || !l->done) {
  front_text(ST_BUSY,0,front_layout(L_ITEM_X),front_layout(L_BUSY_Y),front_string(S_SEARCHING),FRONT_CENTRE);
  return;
 }
 b64_draw2d_inset(e);
 left=16+e[0]; right=B64_WIDTH-16-e[2]; x0=left+6; xr=right-6; xp=xr-50; xm=xp-80;
 n=l->count+1u;
 if(c>=n)c=n-1u;
 first=c>=BR_ROWS ? c-BR_ROWS+1u : 0u;
 shown=n-first<BR_ROWS ? n-first : BR_ROWS;
 y=front_layout(L_ITEM_Y)-10+e[1]; h=front_height(ST_ITEM,1);
 /* the panel and the cursor's line under the text: the pictures so far first */
 b64_draw2d_flush();
 b64_gpu_tint(panel,left,y-4,right,y+BR_STEP*(int32_t)shown+h+4);
 b64_gpu_tint(lit,left,y+BR_STEP*(int32_t)(c-first+1u)-2,right,y+BR_STEP*(int32_t)(c-first+1u)+h+2);
 front_text(ST_BANNER,1,x0,y,front_string(S_NAME),FRONT_LEFT);
 front_text(ST_BANNER,1,xm,y,front_string(S_MAP),FRONT_LEFT);
 front_text(ST_BANNER,1,xp,y,front_string(S_PLAYERS),FRONT_RIGHT);
 for(i=first,y+=BR_STEP;i<first+shown;++i,y+=BR_STEP) {
  const b64_net_server_t *sv=&l->e[i]; unsigned s,why=0; char *p;
  if(i==l->count) { front_text(row_style(i,1),1,(left+right)/2,y,front_string(S_REFRESH),FRONT_CENTRE); break; }
  s=row_style(i,joinable(sv));
  front_text(s,1,x0,y,caps_fit(line,sv->name,s,xm-x0-6),FRONT_LEFT);
  if(sv->state==B64_NET_LIST_UNREACHABLE)why=S_NO_REPLY;
  else if(sv->state==B64_NET_LIST_PROTOCOL)why=S_OTHER_VERSION;
  if(why) { front_text(s,1,xr,y,front_string(why),FRONT_RIGHT); continue; }
  front_text(s,1,xm,y,caps_fit(line,sv->map,s,xp-xm-36),FRONT_LEFT);
  p=front_number(line,sv->players,1); *p++='/'; front_number(p,sv->slots,1);
  front_text(s,1,xp,y,line,FRONT_RIGHT);
#if !B64_PC
  if(sv->flags&B64_NET_STATUS_PC_ONLY) { front_text(s,1,xr,y,front_string(S_PC_ONLY),FRONT_RIGHT); continue; }
#endif
  front_copy(front_number(line,sv->ping_ms,1),front_string(S_MS));
  front_text(s,1,xr,y,line,FRONT_RIGHT);
 }
 if(!l->count)front_text(ST_BUSY,0,front_layout(L_ITEM_X),front_layout(L_NOTE_Y),front_string(S_NO_SERVERS),FRONT_CENTRE);
}
static void slots(int saving)
{
 int32_t y=front_layout(L_SLOT_Y),x=front_layout(L_SLOT_TEXT_X),e[4]; unsigned i;
 b64_draw2d_inset(e);
 for(i=0;i<B64_SAVE_SLOTS;++i,y+=front_layout(L_SLOT_STEP)) {
  const b64_ui_slot_t *s=&b64_ui.slot[i];
  unsigned st=row_style(i,b64_ui.has_medium && (saving || (s->state==B64_SAVE_OK && !s->other)));
  char num[12],line[96],*p; const char *m;
  front_number(num,i+1u,1);
  front_text(st,0,front_layout(L_SLOT_NUM_X),y,num,FRONT_LEFT);
  if(s->state!=B64_SAVE_OK) {
   front_text(st,0,x,y,front_string(s->state==B64_SAVE_EMPTY ? S_EMPTY : S_DAMAGED),FRONT_LEFT);
   continue;
  }
  front_text_fit(st,x,y,s->other ? front_string(S_OTHER_CART) : s->title,FRONT_LEFT,312-x-e[2]);
  /* The level by its own game's name for it (E1M1, CP01), not its place
   * in the combined episode list. */
  for(p=line,m=s->map;*m;++m)*p++=*m>='a' && *m<='z' ? (char)(*m-'a'+'A') : *m;
  *p++=' '; *p++=' '; mmss(p,s->ticks/30u);
  front_text(ST_DETAIL,0,x,y+front_layout(L_SLOT_DETAIL_DY),line,FRONT_LEFT);
 }
 if(!b64_ui.has_medium)front_text(ST_BUSY,0,front_layout(L_ITEM_X),front_layout(L_NOTE_Y),front_string(S_NO_MEDIUM),FRONT_CENTRE);
}
static void stat_row(int32_t y,unsigned label,const char *value)
{
 front_text(ST_ITEM,0,front_layout(L_STAT_LABEL_X),y,front_string(label),FRONT_LEFT);
 front_text(ST_SELECT,0,front_layout(L_STAT_VALUE_X),y,value,FRONT_RIGHT);
}
static void fraction(char *p,int32_t a,int32_t b)
{
 p=front_copy(front_number(p,a<0 ? 0u : (uint32_t)a,1),front_string(S_OF));
 front_number(p,b<0 ? 0u : (uint32_t)b,1);
}
static void stats(void)
{
 int32_t y=front_layout(L_STAT_Y),step=front_layout(L_STAT_STEP); char line[64];
 banner(b64_ui.level_title);
 fraction(line,b64_ui.kills,b64_ui.kills_total);
 stat_row(y,S_KILLS,line);
 fraction(line,b64_ui.secrets,b64_ui.secrets_total);
 stat_row(y+step,S_SECRETS,line);
 mmss(line,b64_ui.level_ticks<0 ? 0u : (uint32_t)b64_ui.level_ticks/30u);
 stat_row(y+2*step,S_TIME,line);
 front_text(ST_PROMPT,0,front_layout(L_ITEM_X),front_layout(L_STAT_PROMPT_Y),front_string(S_PRESS_START),FRONT_CENTRE);
}
/* ---- local multiplayer's screens ---- */
/* The MULTIPLAYER rows' step: 15 rows in the small font, the last above
 * the bottom zone SCREEN EDGE moves up (engine/ui/front_text.c edge_dy). */
#define MP_STEP 11
/* A row's value as text (p: room for 40 characters). */
static const char *mp_text(unsigned row,char *p)
{
 const b64_ui_match_t *m=&b64_ui.mp; unsigned v=*mp_value(row);
 switch(row) {
 case MP_MODE: return front_string(v==GAME_MODE_TEAMS ? S_TEAMS : v==GAME_MODE_BLOODBATH ? S_BLOODBATH : S_COOP);
 case MP_EPISODE: return m->episode<b64_ui.episodes ? b64_ui.episode[m->episode] : "";
 case MP_LEVEL: return b64_ui.mp_level;
 case MP_SKILL: return m->skill<b64_ui.skills ? b64_ui.skill[m->skill] : "";
 case MP_MONSTERS: return front_string(v==2 ? S_RESPAWN : v ? S_ON : S_NONE);
 case MP_WEAPONS: return front_string(v==3 ? S_MARKERS : v==2 ? S_RESPAWN : v ? S_PERMANENT : S_NO_RESPAWN);
 case MP_ITEMS: return front_string(v==2 ? S_MARKERS : v ? S_RESPAWN : S_NO_RESPAWN);
 case MP_RESPAWN: return front_string(v==2 ? S_AWAY : v ? S_NEAR_WEAPONS : S_RANDOM);
 case MP_FF: return front_string(v ? S_ON : S_OFF);
 case MP_DROP: return front_string(v ? S_ON : S_OFF);
 case MP_KEYS: return front_string(v==2 ? S_SHARED : v ? S_KEPT : S_LOST);
 case MP_FRAGS: case MP_MINUTES:
  if(!v)return front_string(S_OFF);
  front_copy(front_number(p,v,1),row==MP_MINUTES ? front_string(S_MINUTES) : "");
  return p;
 case MP_PLAYERS: front_number(p,v,1); return p;
 default: return "";
 }
}
static void mp_settings(void)
{
 int32_t y=front_layout(L_ITEM_Y)-12,lx=front_layout(L_OPT_LABEL_X)-24,vx=front_layout(L_OPT_VALUE_X)+24; unsigned i;
 char num[40];
 banner(front_string(S_MULTIPLAYER));
 for(i=0;i<MP_COUNT;++i,y+=MP_STEP) {
  unsigned s=row_style(i,mp_row_on(i));
  if(i==MP_START) { front_text(s,0,front_layout(L_ITEM_X),y+4,front_string(S_START),FRONT_CENTRE); break; }
  front_text(s,1,lx,y,front_string(table[T_MP_NAME+i]),FRONT_LEFT);
  front_text(s,1,vx,y,mp_text(i,num),FRONT_RIGHT);
 }
}
/* "PLAYER n" into p. */
static char *player_name(char *p,unsigned n) { return front_number(front_copy(p,front_string(S_PLAYER)),n+1u,1); }
static void mp_join(void)
{
 int32_t y=front_layout(L_STAT_Y),step=front_layout(L_STAT_STEP); unsigned i; char line[48];
 banner(front_string(S_MULTIPLAYER));
 for(i=0;i<GAME_PLAYERS_MAX;++i,y+=step) {
  int here=(b64_ui.pads>>i)&1u;
  if(i>=b64_ui.mp.players)continue;
  player_name(line,i);
  front_text(ST_ITEM,0,front_layout(L_STAT_LABEL_X),y,line,FRONT_LEFT);
  front_text(here ? ST_SELECT : ST_OFF,0,front_layout(L_STAT_VALUE_X),y,front_string(here ? S_READY : S_NO_PAD),FRONT_RIGHT);
 }
 if(mp_ready())
  front_text(ST_PROMPT,0,front_layout(L_ITEM_X),front_layout(L_STAT_PROMPT_Y)+40,front_string(S_PRESS_START),FRONT_CENTRE);
}
static void match_end(void)
{
 int32_t y=front_layout(L_STAT_Y),step=front_layout(L_STAT_STEP)*3/4; unsigned i; char line[48],*p;
 banner(front_string(S_MATCH_OVER));
 if(b64_ui.end_mode==GAME_MODE_TEAMS) {
  for(i=0;i<2u;++i,y+=step) {
   front_number(line,b64_ui.end_team[i]<0 ? 0u : (uint32_t)b64_ui.end_team[i],1);
   stat_row(y,i ? S_BLUE : S_RED,line);
  }
 }
 /* player, frags, then deaths in the small font right of them, bottoms
  * level: below the frags they ran into them and into the next row */
 for(i=0;i<b64_ui.end_players && i<4u;++i,y+=step) {
  player_name(line,i);
  front_text(ST_ITEM,0,front_layout(L_STAT_LABEL_X),y,line,FRONT_LEFT);
  p=front_copy(front_number(line,b64_ui.end_frags[i]<0 ? 0u : (uint32_t)b64_ui.end_frags[i],1),"  ");
  front_copy(p,front_string(S_FRAGS));
  front_text(ST_SELECT,0,front_layout(L_STAT_VALUE_X),y,line,FRONT_RIGHT);
  p=front_copy(front_number(line,b64_ui.end_deaths[i]<0 ? 0u : (uint32_t)b64_ui.end_deaths[i],1)," ");
  front_copy(p,front_string(S_DEATHS));
  front_text(ST_DETAIL,1,front_layout(L_STAT_VALUE_X)+6,y+front_height(ST_SELECT,0)-front_height(ST_DETAIL,1),line,
             FRONT_LEFT);
 }
 mmss(line,b64_ui.end_ticks<0 ? 0u : (uint32_t)b64_ui.end_ticks/30u);
 stat_row(y,S_TIME,line);
 front_text(ST_PROMPT,0,front_layout(L_ITEM_X),front_layout(L_STAT_PROMPT_Y)+40,front_string(S_AGAIN),FRONT_CENTRE);
}
/* A custom map's progress (b64_qw_call, the bridge's MAPREADY): the phase,
 * KB done of total and percent, a bar of 20 cells. */
static void custom_progress(void)
{
 static const char *const phases[]={"","DOWNLOADING MAP","COOKING MAP","WRITING MAP","MAP READY"};
 char line[48],*p; uint32_t done=b64_qw_call.dl_done,total=b64_qw_call.dl_total,pct,k;
 int32_t x=front_layout(L_ITEM_X),y=front_layout(L_BUSY_Y)+front_height(ST_BUSY,0)+4;
 unsigned phase=b64_qw_call.dl_phase<5u ? b64_qw_call.dl_phase : 0u;
 pct=total ? (uint32_t)((uint64_t)(done<total ? done : total)*100u/total) : 0u;
 front_text(ST_DETAIL,1,x,y,phases[phase],FRONT_CENTRE);
 y+=front_height(ST_DETAIL,1)+2;
 p=front_number(line,(done+1023u)/1024u,1); p=front_copy(p," / "); p=front_number(p,(total+1023u)/1024u,1);
 p=front_copy(p," KB  "); p=front_number(p,pct,1); front_copy(p,"%");
 front_text(ST_DETAIL,1,x,y,line,FRONT_CENTRE);
 y+=front_height(ST_DETAIL,1)+2;
 for(k=0;k<20u;++k)line[k]=k<pct/5u ? '#' : '-';
 line[20]=0;
 front_text(ST_DETAIL,1,x,y,line,FRONT_CENTRE);
}
static void draw(void)
{
 unsigned id=top();
 if(id==MN_TITLE)front_picture(PIC_TITLE);
 else front_picture(b64_ui.in_game ? PIC_DIM : PIC_MENU);
 switch(id) {
 case MN_TITLE:
  if(front_layout(L_TITLE_Y)>=0)
   front_text(ST_BANNER,0,front_layout(L_ITEM_X),front_layout(L_TITLE_Y),front_string(S_TITLE),FRONT_CENTRE);
  if(b64_ui.note[0]) {
   /* why online play ended, in capitals (the fonts' letters) */
   char line[B64_UI_NAME],*p;
   for(front_copy(line,b64_ui.note),p=line;*p;++p)if(*p>='a' && *p<='z')*p=(char)(*p-32);
   front_text_fit(ST_BUSY,front_layout(L_ITEM_X),front_layout(L_BUSY_Y),line,FRONT_CENTRE,300);
  }
  else if(b64_ui.busy==B64_UI_IDLE)
   front_text(ST_PROMPT,0,front_layout(L_ITEM_X),front_layout(L_PROMPT_Y),front_string(S_PRESS_START),FRONT_CENTRE);
  break;
 case MN_MAIN: list(id,S_MAIN); break;
 case MN_PAUSE: list(id,S_PAUSED); break;
 case MN_NET_PAUSE: list(id,S_ONLINE); break;
 case MN_LOADING:
  front_text(ST_BUSY,0,front_layout(L_ITEM_X),front_layout(L_BUSY_Y),front_string(S_LOADING),FRONT_CENTRE);
  if(b64_qw_call.dl_phase)custom_progress();
  break;
 case MN_BROWSER: browser(); break;
#if B64_PC
 case MN_SERVER: server(); break;
#endif
 case MN_EPISODE: list(id,S_EPISODE); break;
 case MN_SKILL: list(id,S_SKILL); break;
 case MN_LOAD: banner(front_string(S_LOAD_GAME)); slots(0); break;
 case MN_SAVE: banner(front_string(S_SAVE_GAME)); slots(1); break;
 case MN_OPTIONS: banner(front_string(S_OPTIONS)); options(); break;
 case MN_STATS: stats(); break;
 case MN_MP: mp_settings(); break;
 case MN_JOIN: mp_join(); break;
 case MN_MATCH_END: match_end(); break;
 default: break;
 }
 if(b64_ui.busy!=B64_UI_IDLE && b64_ui.busy<T_END-T_BUSY)
  front_text(ST_BUSY,0,front_layout(L_ITEM_X),front_layout(L_BUSY_Y),
             front_string(b64_ui.busy==B64_UI_SAVE_TOO_LARGE ? S_SAVE_TOO_LARGE : table[T_BUSY+b64_ui.busy]),FRONT_CENTRE);
}
uint32_t b64_unit_front(uint32_t op)
{
 switch(op) {
 case B64_UI_OP_OPEN:
  front_check();
  b64_ui.menu[M_EPISODE]=0; b64_ui.menu[M_EDIT]=0;
  reset(b64_ui.screen==B64_UI_MAIN ? MN_MAIN : b64_ui.screen==B64_UI_PAUSE ? MN_PAUSE :
        b64_ui.screen==B64_UI_STATS ? MN_STATS : b64_ui.screen==B64_UI_MATCH_END ? MN_MATCH_END :
        b64_ui.screen==B64_UI_NET_PAUSE ? MN_NET_PAUSE : b64_ui.screen==B64_UI_JOINING ? MN_LOADING :
        b64_ui.screen==B64_UI_BROWSER ? MN_BROWSER : MN_TITLE);
  if(b64_ui.screen==B64_UI_MATCH_END)match_end_open();
  break;
 case B64_UI_OP_INPUT: input(); break;
 case B64_UI_OP_DRAW: if(depth())draw(); break;
 case B64_UI_OP_PRELOAD: front_check(); return front_preload();
 case B64_UI_OP_OPTIONS: return options_whole();
 default: sys_error("front: op %lu",(unsigned long)op);
 }
 return 0;
}
