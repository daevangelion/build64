/* SPDX-License-Identifier: MIT */
/* Bot slots of the QW server (docs/specs/blood-bots.md 7; host only). A
 * bot is a player slot without a link: its state stays QWS_FREE, `bot` is
 * set, and its usercmd comes from engine/bot/ each tick, logged in the
 * cmdlog like a client's (the replay needs no bot code). Bots take free
 * slots from the highest down; a human joining a full server takes the
 * newest bot's slot; a bot comes back when a slot has been free 5 s.
 * The walk graph is prepared at every map start with the bots in it,
 * before the game clock runs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "engine/net/qws.h"
#ifdef B64_PC
/* The PC client links the server's files unused; it has no bots (spec 2). */
void qws_bot_options(int32_t count, const int32_t *skills, int32_t nskills, uint32_t seed, const char *cache, int32_t statue)
{ (void)count; (void)skills; (void)nskills; (void)seed; (void)cache; (void)statue; }
void qws_bot_start(void) {}
void qws_bot_map(void) {}
void qws_bot_fill(void) {}
void qws_bot_leave(int32_t k) { (void)k; }
int qws_bot_is(int32_t k) { (void)k; return 0; }
int32_t qws_bot_newest(void) { return -1; }
int qws_bot_input(int32_t k, game_input_t *in) { (void)k; (void)in; return 0; }
void qws_bot_hear(int32_t x, int32_t y, int32_t z, int32_t rel) { (void)x; (void)y; (void)z; (void)rel; }
void qws_bot_after_tick(void) {}
void qws_bot_report(void) {}
int qws_bot_check(void) { return 0; }
#else
#include "engine/bot/bot.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"

static const char *const names[GAME_NET_PLAYERS_MAX]={"BOT-Ash","BOT-Bane","BOT-Crow","BOT-Dusk","BOT-Ember","BOT-Fang","BOT-Grim","BOT-Hex"};
/* The server status's bot count (plat/host/status.c, docs/specs/net-master.md),
 * weak: a host build without the status replies links. */
extern void server_status_set_bots(int32_t bots) __attribute__((weak));
static struct {
 int32_t want, skills[GAME_NET_PLAYERS_MAX], nskills, statue; uint32_t seed; char cache[512];
 int32_t order[GAME_NET_PLAYERS_MAX]; uint32_t joins;   /* per slot: join order, 0 none */
 int32_t skill_of[GAME_NET_PLAYERS_MAX], name_of[GAME_NET_PLAYERS_MAX];
 uint64_t us_sum[GAME_NET_PLAYERS_MAX]; uint32_t us_max[GAME_NET_PLAYERS_MAX], us_n[GAME_NET_PLAYERS_MAX];
 /* the thread's CPU time (spec 8.5): the wall time less what other processes took */
 uint64_t cpu_sum[GAME_NET_PLAYERS_MAX]; uint32_t cpu_max[GAME_NET_PLAYERS_MAX];
 uint64_t tick_us_sum; uint32_t tick_us_max, tick_n;
 int graph;   /* prepared for this map */
} qb;

void qws_bot_options(int32_t count, const int32_t *skills, int32_t nskills, uint32_t seed, const char *cache, int32_t statue)
{
 int32_t k;
 if(count && (!game_bot_probe || !game_bot_body || !game_bot_movers || !game_bot_mover_set || !game_bot_items || !game_bot_spawns ||
    !game_bot_item_value || !game_bot_self || !game_bot_weapon || !game_bot_actions || !game_bot_goals || !game_bot_facts ||
    !game_bot_scores || !game_state_hash || !game_match_stats))
  sys_error("qw-server: this build's game has no bot interface (docs/specs/blood-bots.md 6)");
 memset(&qb,0,sizeof(qb));
 qb.want=count; qb.seed=seed; qb.nskills=nskills; qb.statue=statue;
 for(k=0;k<nskills && k<GAME_NET_PLAYERS_MAX;++k)qb.skills[k]=skills[k];
 if(cache)strncpy(qb.cache,cache,sizeof(qb.cache)-1);
}
int qws_bot_is(int32_t k) { return k>=0 && k<qws.slots && qws.c[k]->bot; }
int32_t qws_bot_newest(void)
{
 int32_t k,best=-1;
 for(k=0;k<qws.slots;++k)if(qws.c[k]->bot && (best<0 || qb.order[k]>qb.order[best]))best=k;
 return best;
}
static int32_t active(void)
{
 int32_t k,n=0;
 for(k=0;k<qws.slots;++k)n+=qws.c[k]->bot!=0;
 return n;
}
/* The slot enters the running match as a bot. */
static void enter(int32_t k, int32_t nth)
{
 qws_client_t *c=qws.c[k]; uint8_t ev[18]; int32_t skill=qb.nskills ? qb.skills[nth<qb.nskills ? nth : qb.nskills-1] : 3;
 c->bot=1; qb.order[k]=(int32_t)++qb.joins; qb.skill_of[k]=skill; qb.name_of[k]=nth;
 memset(c->name,0,sizeof(c->name)); strncpy(c->name,names[nth%GAME_NET_PLAYERS_MAX],sizeof(c->name)-1);
 qws_player_slot(k,1,c->name);
 qws_name_event(ev,k,c->name);
 qws_rel_all(QW_REL_NAME,ev,sizeof(ev),QWS_JOINING);
 log_printf("qw-server: bot slot=%ld name=%s skill=%ld tick=%lu\n",(long)k,c->name,(long)skill,(unsigned long)qws.gtick);
 if(server_status_set_bots)server_status_set_bots(active());
}
static void graph_now(void)
{
 if(qb.graph)return;
 bg_prepare(qws.map,qws.map_crc,qb.cache[0] ? qb.cache : NULL);
 bot_reset_map(qws.slots);
 qb.graph=1;
}
static void begin(int32_t k)
{
 bot_begin(k,qb.skill_of[k],qb.seed+(uint32_t)qb.name_of[k]*7919u);
 if(qb.name_of[k]==qb.statue-1)bot_set_statue(k);
}
/* At the server's start: the first `want` bots, highest slots first. */
void qws_bot_start(void)
{
 int32_t k,n=0;
 for(k=qws.slots-1;k>=0 && n<qb.want;--k)if(qws.c[k]->state==QWS_FREE && !qws.c[k]->bot) { enter(k,n); ++n; }
 if(n) { graph_now(); for(k=0;k<qws.slots;++k)if(qws.c[k]->bot)begin(k); }
}
/* After every map load (all slots left): the bots enter again. */
void qws_bot_map(void)
{
 int32_t k; uint8_t ev[18];
 qb.graph=0;
 if(!active())return;
 for(k=0;k<qws.slots;++k)if(qws.c[k]->bot) {
  qws_player_slot(k,1,qws.c[k]->name);
  qws_name_event(ev,k,qws.c[k]->name);
  qws_rel_all(QW_REL_NAME,ev,sizeof(ev),QWS_JOINING);
 }
 graph_now();
 for(k=0;k<qws.slots;++k)if(qws.c[k]->bot)begin(k);
}
/* The bot of slot k leaves (a human takes the slot). */
void qws_bot_leave(int32_t k)
{
 uint8_t ev[18];
 if(!qws_bot_is(k))return;
 log_printf("qw-server: bot leaves slot=%ld for a client tick=%lu\n",(long)k,(unsigned long)qws.gtick);
 qws_player_slot(k,0,NULL);
 qws.c[k]->bot=0; memset(qws.c[k]->name,0,sizeof(qws.c[k]->name));
 bot_end(k);
 qws_name_event(ev,k,"");
 if(server_status_set_bots)server_status_set_bots(active());
 qws_rel_all(QW_REL_NAME,ev,sizeof(ev),QWS_JOINING);
}
/* Each service step: a slot free for 5 s gets a bot back. */
void qws_bot_fill(void)
{
 int32_t k,used[GAME_NET_PLAYERS_MAX],n;
 if(qws.mode!=QWS_RUN || active()>=qb.want)return;
 memset(used,0,sizeof(used));
 for(k=0;k<qws.slots;++k)if(qws.c[k]->bot)used[qb.name_of[k]]=1;
 for(k=qws.slots-1;k>=0 && active()<qb.want;--k) {
  qws_client_t *c=qws.c[k];
  if(c->bot || c->state!=QWS_FREE || (c->ever && qws.step-c->last_msg<150u))continue;
  for(n=0;n<GAME_NET_PLAYERS_MAX && used[n];++n);
  if(n>=GAME_NET_PLAYERS_MAX)break;
  used[n]=1;
  enter(k,n);
  graph_now();
  begin(k);
 }
}
static uint32_t cpu_us(void)
{
 struct timespec t;
 clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);
 return (uint32_t)((uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u);
}
int qws_bot_input(int32_t k, game_input_t *in)
{
 uint32_t t0,c0,us;
 if(!qws_bot_is(k))return 0;
 t0=sys_time_us(); c0=cpu_us();
 bot_think(k,qws.gtick+1u,in);
 us=sys_time_us()-t0;
 qb.us_sum[k]+=us; ++qb.us_n[k];
 if(us>qb.us_max[k])qb.us_max[k]=us;
 us=cpu_us()-c0;
 qb.cpu_sum[k]+=us;
 if(us>qb.cpu_max[k])qb.cpu_max[k]=us;
 return 1;
}
void qws_bot_hear(int32_t x, int32_t y, int32_t z, int32_t rel) { if(qb.want)bot_hear(x,y,z,rel); }
void qws_bot_after_tick(void) { if(active())bot_after_tick(qws.gtick); }
/* The end lines per bot (spec 7). */
void qws_bot_report(void)
{
 game_match_stats_t ms; int32_t k;
 memset(&ms,0,sizeof(ms));
 if(!qb.joins)return;
 game_match_stats(&ms);
 for(k=0;k<qws.slots;++k) {
  bot_stats_t s; int32_t j,kills=0;
  if(!qb.order[k])continue;
  bot_stats(k,&s);
  for(j=0;j<8;++j)if(j!=k)kills+=ms.frag_info[k][j];
  log_printf("qw-server-bot: slot=%ld name=%s skill=%ld frags=%ld kills=%ld deaths=%ld pickups=%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu "
             "replans=%lu path_replans=%lu goals_dropped=%lu stuck5=%lu stuck_max_ticks=%lu us_avg=%lu us_max=%lu "
             "aim_unknown=%lu path_unknown=%lu perceived=%02lx us_sense=%lu us_think=%lu us_exec=%lu us_cpu_avg=%lu us_cpu_max=%lu "
             "pack_sought=%lu sought=%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu belief_fixed=%lu belief_again=%lu\n",
             (long)k,qws.c[k]->name[0] ? qws.c[k]->name : names[qb.name_of[k]],(long)qb.skill_of[k],(long)ms.frags[k],(long)kills,
             (long)ms.deaths[k],(unsigned long)s.pickups[0],(unsigned long)s.pickups[1],(unsigned long)s.pickups[2],
             (unsigned long)s.pickups[3],(unsigned long)s.pickups[4],(unsigned long)s.pickups[5],(unsigned long)s.pickups[6],
             (unsigned long)s.pickups[7],(unsigned long)s.pickups[8],(unsigned long)s.replans,(unsigned long)s.path_replans,
             (unsigned long)s.goals_dropped,(unsigned long)s.stuck5,(unsigned long)s.stuck_max_ticks,
             (unsigned long)(qb.us_n[k] ? qb.us_sum[k]/qb.us_n[k] : 0u),(unsigned long)qb.us_max[k],(unsigned long)s.aim_unknown,
             (unsigned long)s.path_unknown,(unsigned long)s.perceived_mask,(unsigned long)s.us_sense,(unsigned long)s.us_think,
             (unsigned long)s.us_exec,(unsigned long)(qb.us_n[k] ? qb.cpu_sum[k]/qb.us_n[k] : 0u),(unsigned long)qb.cpu_max[k],
             (unsigned long)s.pack_sought,(unsigned long)s.sought[0],(unsigned long)s.sought[1],(unsigned long)s.sought[2],
             (unsigned long)s.sought[3],(unsigned long)s.sought[4],(unsigned long)s.sought[5],(unsigned long)s.sought[6],
             (unsigned long)s.sought[7],(unsigned long)s.sought[8],(unsigned long)s.belief_fixed,(unsigned long)s.belief_again);
 }
 {
  uint32_t classes=0;
  for(k=0;k<bg.items;++k)classes|=1u<<(bg.item[k].cls&31);
  /* item_classes_reachable: the classes with an item the graph reaches from a start (spec 8.2) */
  log_printf("qw-server-bots: graph nodes=%ld edges=%ld build_ms=%lu load_ms=%lu cached=%d item_classes=%lx item_classes_reachable=%lx\n",
             (long)bg.nodes,(long)bg.edges,(unsigned long)bg.build_ms,(unsigned long)bg.load_ms,bg.cached,(unsigned long)classes,
             (unsigned long)bg.reach_classes);
 }
}
/* --bot-check: the graph of the route's map, its reachability report. */
int qws_bot_check(void)
{
 int32_t k,bad;
 for(k=qws.slots-1;k>=0;--k)if(!qws.c[k]->bot) { enter(k,0); break; }
 graph_now();
 bad=bg_check(qws.map);
 return bad;
}
#endif
