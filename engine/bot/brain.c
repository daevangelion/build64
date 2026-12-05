/* SPDX-License-Identifier: MIT */
/* The bots' brain (docs/specs/blood-bots.md 4 and 5): senses and memory,
 * goal choice by the game's utility scores, GOAP planning over the game's
 * action table, the executors, the per-tick combat layer, skills, and the
 * statistics the server logs. A bot reads only its own state, what it saw
 * (view cone and line of sight), what it heard (the server's sound events)
 * and the static map; every decision uses its own random numbers. Output:
 * one game_input_t per tick, the slot's usercmd. Host only. */
#include <stdlib.h>
#include <string.h>
#include "engine/bot/bot.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"

#define TICKS(ms) ((ms)*30/1000)
#define ITEMS_MAX 1024
#define NOISES 16
#define PLAN_MAX 8
#define DEG(d) ((d)*2048/360)
/* Graph nodes a bot's searches expand per tick at most (spec 8.5: the
 * worst tick stays under 3 ms; a larger search goes on next tick). */
#define BOT_EXPAND 1500
#define BOT_ASTAR_MAX 12000
enum { IT_UNKNOWN, IT_PRESENT, IT_ABSENT };
enum { NAV_MOVING, NAV_ARRIVED, NAV_FAILED };

typedef struct {
 int32_t react, aim_err10, turn, cone, hear, think;
 int leads, strafes, avoid_splash;
} skill_t;
/* spec 5's table, tuned (its starting points, the order kept) so that
 * skill 5 beats three skill-1 bots (spec 8.3): reaction ms, aim error deg
 * x10 (1 sigma), turn deg/s, view cone deg, hearing units, goal choice ms,
 * leads, strafes, avoids splash */
static const skill_t skills[5]={
 {800,120,150,80,3072,1200,0,0,0},
 {450,60,270,100,6144,800,0,1,0},
 {330,40,360,110,8192,600,1,1,1},
 {220,25,540,120,10240,500,1,1,1},
 {120,10,900,140,12288,350,1,1,1},
};

typedef struct {
 int32_t x, y, z, vx, vy;    /* last seen; velocity 16.16 units per tick */
 uint32_t seen, first;       /* tick last seen, tick this sighting run began */
 uint8_t known, visible;
} enemy_t;
typedef struct { int32_t x, y, z; uint32_t tick; } noise_t;
typedef struct { uint8_t state; uint32_t tick; } item_mem_t;

typedef struct {
 int32_t path[BG_PATH_MAX], np, ip;
 int32_t dest_node, px, py, pz; int has_point, stop;
 int32_t prog_best, prog_ip; uint32_t prog_tick; int tries;
 /* operating a mover: 1 going to its switch, 2 using, 3 waiting */
 int op, op_use, op_pressed; int32_t op_mover, op_x, op_y, op_node; uint32_t op_until, op_press, cross_ok, op_probe, plan_tick;
 int op_sw;                   /* the rank of the switch in use (bg_trigger_point): the next is tried when the way to it fails */
 int op_remote, sub_pending;  /* the switch is away from the mover; the way to it is searched (sa) */
 int32_t sub[BG_PATH_MAX], nsub, isub;
 int32_t sub_from; int sub_tight;   /* 1 + the waypoint a skip ahead left (0 none); skips off after one failed */
 uint32_t sub_skip;                 /* when that skip was */
 int pending;                 /* 1: the path search waits for budget, 2: it runs (sa) */
 int32_t a_used;              /* nodes that search expanded so far */
 int cross_tried;             /* walked into a sliding way its probe found shut */
 uint32_t probes;             /* live probes of the way: run and jump in turn */
 uint32_t ride_since;         /* on a lift's or slide's start with the mover standing in its start state, since */
 uint32_t ride_until;         /* that wait's end (the stand-still watch leaves the bot on the mover until then) */
 int tight;                   /* after a way that failed: a waypoint is passed only standing on it */
} nav_t;

typedef struct {
 int on, statue, skill; skill_t sk; uint32_t rng; int32_t slot;
 /* body now */
 int32_t x, y, z, ang, ang0, vx, vy, eye; int16_t sector; int alive; int32_t sprite_ix;   /* ang0: the body's facing at the tick's start */
 game_bot_self_t self; int32_t health_was; uint32_t dead_since;
 int32_t dmg_ring[64]; uint32_t dmg_tick[64]; int dmg_head;
 /* memory */
 enemy_t en[GAME_NET_PLAYERS_MAX];
 noise_t noise[NOISES]; int noise_head; uint32_t fire_heard;
 item_mem_t item[ITEMS_MAX]; uint32_t visited[ITEMS_MAX], looked[ITEMS_MAX];
 uint32_t item_avoid[ITEMS_MAX];   /* a way to the item failed: left out of the view until then */
 /* the match-start belief (item_known_present), for the fairness test:
  * 1 the item went while the bot held that belief, taken by a player it
  * never perceived; 2 the bot then saw the spawn empty (corrected) */
 uint8_t belief[ITEMS_MAX];
 /* brain */
 int goal; int32_t plan[PLAN_MAX], plan_arg[PLAN_MAX], nplan, step; uint32_t step_tick, next_think, last_plan;
 uint32_t limit_tick, step_limit;   /* a GOTO step's time: 30 s more than its path when it began */
 int replan, heavy; uint64_t facts; uint8_t vis_was;
 game_bot_view_t view; uint32_t view_tick;
 /* s: the last whole flood (goal choice), sf: the next one while it runs,
  * sa: A*; budget: node expansions left this tick */
 bg_search_t s, sf, sa; int32_t flood_root, sf_root; uint32_t flood_tick; int32_t budget;
 int32_t blk[8], blk_on[8]; uint32_t blk_until[8]; int nblk_on;  /* edges that failed it lately (30 s) */
 int32_t bmv[4], bmv_on[4]; uint32_t bmv_until[4]; int nbmv_on;  /* movers that stayed shut (30 s) */
 nav_t nav; int32_t nav_goal_x, nav_goal_y; int32_t nav_target;
 int nav_kind;   /* 1: face where it goes unless fighting; 2: face it in a fight too (a switch or door to use) */
 /* the way to an item a short interruption (a medkit, a weapon switch, a
  * fight) took the plan from: taken up again where it was, switch and lift
  * state included, when the next plan goes for the same item with the
  * body still near where it left it (held_x, y, z) */
 nav_t nav_held; int32_t held_item, held_x, held_y, held_z; uint32_t held_tick;
 /* the mover a switch away from it was pressed for: waited for, not
  * operated again, until it could have come and gone; run_until: the end
  * of its travel and stay (the run to it, not slowed by strafing) */
 int32_t pressed_m; uint32_t pressed_until, run_until;
 /* combat */
 int32_t aim_err; uint32_t aim_until; int strafe; uint32_t strafe_until, dodge_until, unstick_until; int fire_phase;
 int32_t target;   /* engaged player, -1 none */
 int16_t want_sprite; int32_t want_step; uint32_t want_tick;   /* the pack a GOTO_ITEM step goes for (live indexes shift) */
 uint32_t repo_until, repo_next;   /* moving off a spot it stood on too long */
 /* stuck watch (acceptance 8.2) */
 int32_t sw_x, sw_y, sw_z; uint32_t sw_tick; int sw_counted;
 bot_stats_t st;
} bot_t;
static bot_t bots[BOT_MAX];
static const game_bot_action_t *act; static int32_t nact;
static const game_bot_goal_t *goals; static int32_t ngoals;
static int32_t *scores; static int32_t scores_cap;   /* one per goal, sized from game_bot_goals' count */
static game_bot_item_t live[ITEMS_MAX]; static int32_t nlive; static uint32_t live_tick=0xffffffffu;
static uint8_t present_was[ITEMS_MAX]; static int16_t pack_sprite_was[ITEMS_MAX]; static int32_t npack_was;
static uint32_t now;

static uint32_t rnd(bot_t *b) { b->rng^=b->rng<<13; b->rng^=b->rng>>17; b->rng^=b->rng<<5; return b->rng; }
static int32_t rnd_range(bot_t *b, int32_t n) { return n>0 ? (int32_t)(rnd(b)%(uint32_t)n) : 0; }
static uint32_t isqrt64(uint64_t v)
{
 uint64_t r=0,c=(uint64_t)1<<62;
 while(c>v)c>>=2;
 while(c) { if(v>=r+c) { v-=r+c; r=(r>>1)+c; } else r>>=1; c>>=2; }
 return (uint32_t)r;
}
static int32_t dist2d(int32_t dx, int32_t dy) { return (int32_t)isqrt64((uint64_t)((int64_t)dx*dx+(int64_t)dy*dy)); }
static int32_t angdiff(int32_t a, int32_t b) { return ((a-b+1024)&2047)-1024; }

static void live_items(void)
{
 if(live_tick==now)return;
 live_tick=now;
 nlive=game_bot_items(live,ITEMS_MAX);
 if(nlive>ITEMS_MAX)nlive=ITEMS_MAX;
}

/* ---- set up ---- */
static int32_t players;
static void tables(void)
{
 act=game_bot_actions(&nact); goals=game_bot_goals(&ngoals);
 if(nact<0)nact=0;
 if(ngoals<0)ngoals=0;
 if(ngoals>scores_cap) {
  free(scores);
  scores=malloc((size_t)ngoals*sizeof(int32_t));
  if(!scores)sys_error("bots: out of memory (goals)");
  scores_cap=ngoals;
 }
}
void bot_reset_map(int32_t count)
{
 int32_t k;
 players=count<GAME_NET_PLAYERS_MAX ? count : GAME_NET_PLAYERS_MAX;
 tables();
 live_tick=0xffffffffu; nlive=0; npack_was=0;
 memset(present_was,0,sizeof(present_was));
 for(k=0;k<BOT_MAX;++k)if(bots[k].on) {
  bot_t *b=&bots[k];
  memset(b->en,0,sizeof(b->en)); memset(b->item,0,sizeof(b->item)); memset(b->visited,0,sizeof(b->visited));
  memset(b->item_avoid,0,sizeof(b->item_avoid)); b->flood_root=-1; b->flood_tick=0; b->sf.running=b->sa.running=0;
  memset(b->belief,0,sizeof(b->belief));
  memset(&b->nav,0,sizeof(b->nav)); b->nplan=0; b->goal=-1; b->replan=1; b->next_think=0; b->noise_head=0;
  memset(b->noise,0,sizeof(b->noise)); b->target=-1; b->sw_tick=0; b->sw_counted=0; b->health_was=-1;
  b->repo_until=b->repo_next=0; b->held_item=-1; b->pressed_until=b->run_until=0;
 }
}
void bot_begin(int32_t slot, int32_t skill, uint32_t seed)
{
 bot_t *b=&bots[slot]; int on=b->on;
 bg_search_t s=b->s,sf=b->sf,sa=b->sa; bot_stats_t st=b->st;
 memset(b,0,sizeof(*b));
 /* searches are kept for the server's life; statistics while the bot stays */
 b->s=s; b->sf=sf; b->sa=sa;
 if(!b->s.g)bg_search_alloc(&b->s);
 if(!b->sf.g)bg_search_alloc(&b->sf);
 if(!b->sa.g)bg_search_alloc(&b->sa);
 b->s.running=b->sf.running=b->sa.running=0;
 b->flood_root=-1;
 if(on)b->st=st;
 if(skill<1)skill=1;
 if(skill>5)skill=5;
 b->on=1; b->slot=slot; b->skill=skill; b->sk=skills[skill-1];
 b->rng=seed*2654435761u ^ (uint32_t)(slot+1)*0x9e3779b9u; if(!b->rng)b->rng=1;
 b->goal=-1; b->replan=1; b->target=-1; b->health_was=-1; b->want_sprite=-1; b->held_item=-1;
 tables();
}
void bot_end(int32_t slot)
{
 bot_t *b=&bots[slot];
 b->on=0;
}
void bot_set_statue(int32_t slot) { bots[slot].statue=1; }
void bot_stats(int32_t slot, bot_stats_t *out) { *out=bots[slot].st; }

/* ---- senses ---- */
/* A player body's feet: the body sprite's z is its middle (measured 8,732
 * above the floor it stands on); standing, the floor under it. */
static int32_t feet_of(const spritetype *sp)
{
 int32_t fz;
 if(sp->sectnum<0 || sp->sectnum>=numsectors)return sp->z+bg.body.height_stand/2;
 fz=getflorzofslope(sp->sectnum,sp->x,sp->y);
 return fz-sp->z<=bg.body.height_stand && fz>=sp->z ? fz : sp->z+bg.body.height_stand/2;
}
static int player_pos(int32_t p, int32_t *x, int32_t *y, int32_t *z, int16_t *sect)
{
 int32_t s=game_net_player_sprite(p);
 if(s<0 || s>=build_spritepool || sprite[s].statnum==MAXSTATUS)return 0;
 *x=sprite[s].x; *y=sprite[s].y; *z=feet_of(&sprite[s]); *sect=sprite[s].sectnum;
 return 1;
}
static int in_cone(const bot_t *b, int32_t x, int32_t y)
{
 return klabs(angdiff(getangle(x-b->x,y-b->y),b->ang))<=DEG(b->sk.cone)/2;
}
static void see_enemies(bot_t *b, int32_t slots)
{
 int32_t j;
 for(j=0;j<slots;++j) {
  enemy_t *e=&b->en[j]; int32_t x,y,z; int16_t s; int vis=0;
  if(j==b->slot)continue;
  if(((now+(uint32_t)j+(uint32_t)b->slot)&1u))continue;   /* each enemy every 2 ticks */
  if(player_pos(j,&x,&y,&z,&s) && in_cone(b,x,y) && b->sector>=0 && s>=0 &&
     (cansee(b->x,b->y,b->z-b->eye,b->sector,x,y,z-bg.body.eye_stand,s) ||
      cansee(b->x,b->y,b->z-b->eye,b->sector,x,y,z-bg.body.height_stand/2,s)))vis=1;
  if(vis) {
   if(!game_net_player_alive(j)) { e->known=0; e->visible=0; continue; }   /* seen dead: not a target */
   if(!e->visible || now-e->seen>30u)e->first=now;
   if(e->known && now-e->seen<=4u && now>e->seen) {
    e->vx=(int32_t)(((int64_t)(x-e->x)<<16)/(int64_t)(now-e->seen));
    e->vy=(int32_t)(((int64_t)(y-e->y)<<16)/(int64_t)(now-e->seen));
   } else e->vx=e->vy=0;
   e->x=x; e->y=y; e->z=z; e->seen=now; e->known=1; e->visible=1;
   b->st.perceived_mask|=1u<<j;
  } else if(e->visible) {
   e->visible=0;
  }
 }
}
static void forget(bot_t *b, int32_t slots)
{
 int32_t j;
 for(j=0;j<slots;++j) {
  enemy_t *e=&b->en[j];
  if(!e->known || e->visible)continue;
  if(now-e->seen>300u) { e->known=0; continue; }
  /* the spot is in view and empty */
  if(now-e->seen>15u && !((now+(uint32_t)j)&3u) && in_cone(b,e->x,e->y) && dist2d(e->x-b->x,e->y-b->y)<4096) {
   int16_t s=-1; updatesector(e->x,e->y,&s);
   if(s>=0 && b->sector>=0 && cansee(b->x,b->y,b->z-b->eye,b->sector,e->x,e->y,e->z-bg.body.height_stand/2,s))e->known=0;
  }
 }
}
static int item_known_present(const bot_t *b, int32_t i)
{
 const item_mem_t *m=&b->item[i];
 if(m->state==IT_PRESENT)return 1;
 /* item control: from skill 3 a bot times the respawns it saw or heard,
  * and knows every spawn holds its item when the map starts (a spawn not
  * seen since counts as present until the bot sees otherwise) */
 if(m->state==IT_UNKNOWN && b->skill>=3 && i<bg.items)return 1;
 if(m->state==IT_ABSENT && b->skill>=3 && bg.item[i].respawn_ticks>0 && now-m->tick>=(uint32_t)bg.item[i].respawn_ticks)return 1;
 return 0;
}
/* The bot's own look at spawn i (in sight, or standing there): present or
 * not. A start belief found wrong is counted (spec 8.6). */
static void item_looked(bot_t *b, int32_t i, int present)
{
 if(present) { b->item[i].state=IT_PRESENT; b->belief[i]=0; return; }
 if(b->belief[i]==1 && b->item[i].state==IT_UNKNOWN) { b->belief[i]=2; ++b->st.belief_fixed; }
 if(b->item[i].state!=IT_ABSENT || item_known_present(b,i)) { b->item[i].state=IT_ABSENT; b->item[i].tick=now; }
}
static void see_items(bot_t *b)
{
 /* of the item spawns in range and in the view cone, the three looked at
  * longest ago get a sight line each tick (a spawn passed in a glance is
  * seen; a round over all of them missed most) */
 int32_t i,k,n=bg.items<ITEMS_MAX ? bg.items : ITEMS_MAX,pick[3],np=0;
 live_items();
 if(b->sector<0)return;
 for(i=0;i<n;++i) {
  const game_bot_item_t *it=&bg.item[i]; int64_t dx=it->x-b->x,dy=it->y-b->y;
  if(dx*dx+dy*dy>(int64_t)6144*6144 || it->sector<0 || !in_cone(b,it->x,it->y))continue;
  if(np<3) { pick[np++]=i; continue; }
  for(k=0;k<3;++k)if(b->looked[pick[k]]>b->looked[i]) {
   int32_t w=k,j;
   for(j=k+1;j<3;++j)if(b->looked[pick[j]]>b->looked[pick[w]])w=j;
   pick[w]=i; break;
  }
 }
 for(k=0;k<np;++k) {
  const game_bot_item_t *it; i=pick[k]; it=&bg.item[i];
  b->looked[i]=now;
  if(!cansee(b->x,b->y,b->z-b->eye,b->sector,it->x,it->y,it->z-256,it->sector))continue;
  item_looked(b,i,i<nlive && live[i].present);
  if(dist2d(it->x-b->x,it->y-b->y)<512)b->visited[i]=now;
 }
}
void bot_hear(int32_t x, int32_t y, int32_t z, int32_t rel)
{
 int32_t k;
 if(rel<=0)return;
 if(rel>256)rel=256;
 for(k=0;k<BOT_MAX;++k) {
  bot_t *b=&bots[k]; int32_t d,range,i,j; noise_t *n;
  if(!b->on || b->statue || !b->alive)continue;
  d=dist2d(x-b->x,y-b->y);
  range=(int32_t)((int64_t)b->sk.hear*rel/80);
  if(d>range || d<96)continue;   /* too far; or its own */
  n=&b->noise[b->noise_head++%NOISES]; n->x=x; n->y=y; n->z=z; n->tick=now;
  /* an item spawn there: heard it taken */
  for(i=0;i<bg.items && i<ITEMS_MAX;++i)
   if(klabs(bg.item[i].x-x)<96 && klabs(bg.item[i].y-y)<96 && klabs(bg.item[i].z-z)<0x2000) { b->item[i].state=IT_ABSENT; b->item[i].tick=now; }
  /* at a visible enemy: it fired; dodge */
  for(j=0;j<GAME_NET_PLAYERS_MAX;++j)
   if(b->en[j].visible && klabs(b->en[j].x-x)<256 && klabs(b->en[j].y-y)<256)b->fire_heard=now;
 }
}

/* ---- the view and the facts (6.4) ---- */
/* Where a bot goes for item i: its standing point, else the point nearest it. */
static int32_t item_node(int32_t i)
{
 int32_t n=i<bg.items ? bg.item_node[i] : -1;
 if(n<0 && i<nlive)n=bg_nearest(live[i].x,live[i].y,live[i].z,live[i].sector);
 return n;
}
static int32_t item_cost(const bot_t *b, int32_t i) { return bg_flood_cost(&b->s,item_node(i)); }
static void build_view(bot_t *b, int32_t slots)
{
 game_bot_view_t *v=&b->view; int32_t j,i,k,c;
 memset(v,0,sizeof(*v));
 /* enemies nearest first */
 for(j=0;j<slots;++j) {
  const enemy_t *e=&b->en[j]; int32_t d;
  if(j==b->slot || !e->known)continue;
  d=dist2d(e->x-b->x,e->y-b->y);
  for(k=v->enemies;k>0 && v->enemy_dist[k-1]>d;--k) {
   v->enemy_player[k]=v->enemy_player[k-1]; v->enemy_dist[k]=v->enemy_dist[k-1]; v->enemy_visible[k]=v->enemy_visible[k-1];
  }
  v->enemy_player[k]=(int16_t)j; v->enemy_dist[k]=d; v->enemy_visible[k]=e->visible; ++v->enemies;
 }
 /* known present items by path cost */
 live_items();
 for(i=0;i<nlive;++i) {
  int known=i<bg.items ? item_known_present(b,i) : 0;
  if(i>=bg.items && live[i].present && dist2d(live[i].x-b->x,live[i].y-b->y)<4096 && b->sector>=0 && live[i].sector>=0 &&
     cansee(b->x,b->y,b->z-b->eye,b->sector,live[i].x,live[i].y,live[i].z-256,live[i].sector))known=1;   /* a pack in sight */
  if(i<bg.items && i<ITEMS_MAX && b->item_avoid[i]>now)known=0;   /* its way failed lately */
  if(i<bg.items && bg.item_node[i]<0)known=0;   /* no standing point there (bots-check lists it) */
  if(!known || (c=item_cost(b,i))<0)continue;
  if(v->items==64 && v->item_cost[63]<=c)continue;
  k=v->items<64 ? v->items++ : 63;
  for(;k>0 && v->item_cost[k-1]>c;--k) { v->item_index[k]=v->item_index[k-1]; v->item_cost[k]=v->item_cost[k-1]; }
  v->item_index[k]=(int16_t)i; v->item_cost[k]=c;
 }
 for(k=0;k<64;++k)if(now-b->dmg_tick[k]<=60u)v->damage_recent+=b->dmg_ring[k];
 b->view_tick=now;
}

/* ---- the plan (GOAP) ---- */
static int32_t best_item(bot_t *b, int32_t cls, int32_t *cost)
{
 int32_t k,best=-1; int64_t bw=0;
 for(k=0;k<b->view.items;++k) {
  int32_t i=b->view.item_index[k],val;
  if(i>=nlive || live[i].cls!=cls)continue;
  val=game_bot_item_value(b->slot,i);
  if(val<=0)continue;
  /* worth per path tick */
  if(best<0 || (int64_t)val*1024/(b->view.item_cost[k]+30)>bw) { bw=(int64_t)val*1024/(b->view.item_cost[k]+30); best=i; *cost=b->view.item_cost[k]; }
 }
 return best;
}
static int32_t enemy_goal(const bot_t *b, int32_t *x, int32_t *y, int32_t *z, int fair)
{
 int32_t j,best=-1,bd=0x7fffffff;
 for(j=0;j<GAME_NET_PLAYERS_MAX;++j) {
  const enemy_t *e=&b->en[j]; int32_t d;
  if(!e->known || j==b->slot)continue;
  d=dist2d(e->x-b->x,e->y-b->y);
  if(d<bd) { bd=d; best=j; *x=e->x; *y=e->y; *z=e->z; }
 }
 (void)fair;
 return best;
}
/* Cost of action a now, -1 when not available; *arg its target. */
static int32_t action_cost(bot_t *b, int32_t a, int32_t *arg)
{
 const game_bot_action_t *x=&act[a]; int32_t c=x->cost,cost=0,i,ex,ey,ez;
 *arg=x->arg;
 switch(x->exec) {
 case GAME_BOT_EXEC_GOTO_ITEM: case GAME_BOT_EXEC_PICKUP:
  i=best_item(b,x->arg,&cost);
  if(i<0)return -1;
  *arg=i; return c+(x->exec==GAME_BOT_EXEC_GOTO_ITEM ? cost : 0);
 case GAME_BOT_EXEC_ATTACK:
  return enemy_goal(b,&ex,&ey,&ez,1)>=0 ? c : -1;
 case GAME_BOT_EXEC_GOTO_ENEMY: {
  int32_t n;
  if(enemy_goal(b,&ex,&ey,&ez,1)<0)return -1;
  n=bg_nearest(ex,ey,ez,-1);
  cost=bg_flood_cost(&b->s,n);
  return cost<0 ? -1 : c+cost;
 }
 case GAME_BOT_EXEC_SELECT:
  if(x->arg>0 && x->arg<32 && !(b->self.weapons_owned>>x->arg&1u))return -1;
  return c;
 case GAME_BOT_EXEC_INVENTORY:
  return x->arg>=0 && x->arg<GAME_BOT_INV_KINDS && b->self.inv[x->arg]>0 ? c : -1;
 default: return c;
 }
}
typedef struct { uint64_t f; int32_t g, parent, action, arg, depth; } gnode_t;
#define GOAP_NODES 256
static gnode_t gn[GOAP_NODES];
static int sat(uint64_t f, uint64_t set, uint64_t clr) { return (f&set)==set && !(f&clr); }
static int32_t act_costs[256],act_args[256];
/* The actions' costs and targets now, once per goal choice. */
static void price_actions(bot_t *b)
{
 int32_t a;
 if(nact>256)nact=256;
 for(a=0;a<nact;++a)act_costs[a]=action_cost(b,a,&act_args[a]);
}
static int plan_goal(bot_t *b, int32_t goal)
{
 int32_t n=1,a,open; const int32_t *costs=act_costs,*args=act_args; const game_bot_goal_t *g=&goals[goal];
 uint8_t closed[GOAP_NODES];
 gn[0].f=b->facts; gn[0].g=0; gn[0].parent=-1; gn[0].action=-1; gn[0].depth=0;
 memset(closed,0,sizeof(closed));
 for(;;) {
  int32_t i,best=-1;
  for(i=0;i<n;++i)if(!closed[i] && (best<0 || gn[i].g<gn[best].g))best=i;
  if(best<0)return 0;
  closed[best]=1;
  if(sat(gn[best].f,g->want_set,g->want_clear)) {
   int32_t len=0,k;
   for(k=best;gn[k].parent>=0;k=gn[k].parent)++len;
   if(!len)return 0;   /* already satisfied: nothing to do */
   b->nplan=len;
   for(k=best;gn[k].parent>=0;k=gn[k].parent) { --len; b->plan[len]=gn[k].action; b->plan_arg[len]=gn[k].arg; }
   b->step=0; b->step_tick=now;
   return 1;
  }
  if(gn[best].depth>=PLAN_MAX)continue;
  for(a=0;a<nact;++a) {
   const game_bot_action_t *x=&act[a]; uint64_t f;
   if(costs[a]<0 || !sat(gn[best].f,x->pre_set,x->pre_clear))continue;
   f=(gn[best].f|x->eff_set)&~x->eff_clear;
   if(f==gn[best].f)continue;
   for(open=0;open<n;++open)if(gn[open].f==f)break;
   if(open<n) {
    if(closed[open] || gn[open].g<=gn[best].g+costs[a])continue;
   } else {
    if(n>=GOAP_NODES)continue;
    open=n++; closed[open]=0;
   }
   gn[open].f=f; gn[open].g=gn[best].g+costs[a]+1; gn[open].parent=best; gn[open].action=a; gn[open].arg=args[a];
   gn[open].depth=gn[best].depth+1;
  }
 }
}

/* ---- navigation ---- */
static int near_node(const bot_t *b, int32_t n)
{
 const bg_node_t *d=&bg.node[n];
 int32_t r=b->nav.tight ? bg.body.radius/2 : bg.body.radius*2;
 /* water nodes lie on the bottom; a body swims anywhere above them */
 return dist2d(d->x-b->x,d->y-b->y)<=r && ((d->flags&BGN_WATER) || klabs(d->z-b->z)<=bg.body.step_up*2+1024);
}
/* Waypoint n, reached from prev (-1 none), passed: near it, on a mover
 * only with the mover in the waypoint's state (BB7: a lift's floor taken
 * as passed under the raised lift skipped the switch run), and on top
 * after a jump (a body under the ledge in mid-jump that took it as passed
 * let go of the jump and fell back) */
static int passed(const bot_t *b, int32_t prev, int32_t n)
{
 const bg_edge_t *e;
 if(!near_node(b,n))return 0;
 if(prev>=0 && bg.node[n].mover>=0 && bg_mover_state(bg.node[n].mover)!=bg.node[n].mstate)return 0;
 e=prev>=0 ? bg_edge_between(prev,n) : NULL;
 return !e || !(e->kind==BGK_JUMP || e->kind==BGK_LEAP || (e->flags&BGE_JUMP)) || b->z-bg.node[n].z<=bg.body.step_up;
}
static int nav_plan(bot_t *b)
{
 nav_t *v=&b->nav; int32_t from=bg_nearest(b->x,b->y,b->z,b->sector);
 v->ip=0; v->op=0; v->prog_best=0x7fffffff; v->prog_ip=0; v->prog_tick=now; v->cross_tried=0; v->pending=0;
 v->ride_since=0;
 /* off the graph (in the air, carried by a mover between its ends): plan when it lands */
 if(from<0 && v->dest_node>=0 && now-v->plan_tick<60u) { v->np=0; v->pending=1; return 1; }
 /* from where the last goal choice's flood started, its tree has every
  * shortest path (and says where nothing leads) */
 if(from>=0 && from==b->flood_root && now-b->flood_tick<90u) { v->np=bg_flood_path(&b->s,v->dest_node,v->path,BG_PATH_MAX); return v->np>0; }
 if(from<0 || v->dest_node<0) { v->np=-1; return 0; }
 /* else A*, spread over ticks (nav_search) */
 bg_search_begin(&b->sa,from,v->dest_node,0);
 v->np=0; v->pending=2; v->a_used=0;
 return 1;
}
/* The A* of nav_plan, within this tick's budget: NAV_MOVING while it runs. */
static int nav_search(bot_t *b)
{
 nav_t *v=&b->nav; int32_t before=b->budget; int done;
 if(v->pending==1) {
  if(b->budget<=0)return NAV_MOVING;
  if(!nav_plan(b))return NAV_FAILED;
  if(v->pending==1)return NAV_MOVING;   /* not on the graph yet */
  if(!v->pending)return NAV_ARRIVED;   /* planned from the flood: go on */
 }
 done=bg_search_run(&b->sa,&b->budget);
 v->a_used+=before-b->budget;
 if(!done && v->a_used<BOT_ASTAR_MAX)return NAV_MOVING;
 b->sa.running=0;
 v->pending=0;
 v->np=done ? bg_search_path(&b->sa,v->path,BG_PATH_MAX,NULL) : -1;
 v->ip=0; v->prog_best=0x7fffffff; v->prog_ip=0; v->prog_tick=now;
 return v->np>0 ? NAV_ARRIVED : NAV_FAILED;
}
/* lazy: a moving target; the path is kept up to half a second */
static void nav_set_lazy(bot_t *b, int32_t node, int has_point, int32_t px, int32_t py, int32_t pz, int stop, int lazy)
{
 nav_t *v=&b->nav;
 if(node==v->dest_node && (v->np>0 || v->pending) && v->has_point==has_point && v->px==px && v->py==py)return;
 if(lazy && (v->np>0 || v->pending) && now-v->plan_tick<15u) { v->px=px; v->py=py; v->pz=pz; return; }
 memset(v,0,sizeof(*v));
 v->dest_node=node; v->has_point=has_point; v->px=px; v->py=py; v->pz=pz; v->stop=stop;
 v->plan_tick=now;
 if(node<0)v->np=-1;
 else v->pending=1;
}
static void nav_set(bot_t *b, int32_t node, int has_point, int32_t px, int32_t py, int32_t pz, int stop)
{ nav_set_lazy(b,node,has_point,px,py,pz,stop,0); }
static void nav_clear(bot_t *b) { memset(&b->nav,0,sizeof(b->nav)); b->nav.dest_node=-1; }
/* Edge a -> c failed this bot (no progress, a way that stayed shut): its
 * searches leave it out for 30 s. */
static void block_edge(bot_t *b, int32_t a, int32_t c)
{
 const bg_edge_t *e=bg_edge_between(a,c); int k,old=0;
 if(!e)return;
 for(k=0;k<8;++k) {
  if(b->blk_until[k]>now && b->blk[k]==(int32_t)(e-bg.edge))return;
  if(b->blk_until[k]<b->blk_until[old])old=k;
 }
 b->blk[old]=(int32_t)(e-bg.edge); b->blk_until[old]=now+900u;
 b->flood_root=-1; b->sf.running=0;   /* the flood's tree still has that way: search again */
}
static void blocked_now(bot_t *b)
{
 int k;
 b->nblk_on=0;
 for(k=0;k<8;++k)if(b->blk_until[k]>now)b->blk_on[b->nblk_on++]=b->blk[k];
 b->s.blocked=b->sa.blocked=b->blk_on; b->s.nblocked=b->sa.nblocked=b->nblk_on;
 b->nbmv_on=0;
 for(k=0;k<4;++k)if(b->bmv_until[k]>now)b->bmv_on[b->nbmv_on++]=b->bmv[k];
 b->s.blocked_movers=b->sa.blocked_movers=b->bmv_on; b->s.nblocked_movers=b->sa.nblocked_movers=b->nbmv_on;
 b->sf.blocked=b->blk_on; b->sf.nblocked=b->nblk_on; b->sf.blocked_movers=b->bmv_on; b->sf.nblocked_movers=b->nbmv_on;
}
static void block_mover(bot_t *b, int32_t m)
{
 int k,old=0;
 for(k=0;k<4;++k) {
  if(b->bmv_until[k]>now && b->bmv[k]==m)return;
  if(b->bmv_until[k]<b->bmv_until[old])old=k;
 }
 b->bmv[old]=m; b->bmv_until[old]=now+900u;
 b->flood_root=-1; b->sf.running=0;
 blocked_now(b);
}
static void steer_to(bot_t *b, int32_t x, int32_t y, int32_t z, int kind, int stop, game_input_t *in)
{
 game_bot_pose_t p; uint32_t keep=in->buttons; int blocked=0;
 memset(&p,0,sizeof(p)); p.x=b->x; p.y=b->y; p.z=b->z; p.sector=b->sector;
 p.flags=b->self.air<bg.body.air_ticks && b->self.air>0 ? GAME_BOT_POSE_WATER : GAME_BOT_POSE_GROUND;
 if(dist2d(b->vx>>16,b->vy>>16)<bg.vmax/8 && !b->nav.op)blocked=(now&15u)<2u;
 bg_steer(&p,b->vx,b->vy,b->ang,x,y,z,kind,stop,blocked,in);
 in->buttons|=keep;
}
/* How long a bot waits for mover m to come: its travel and a second and a
 * half, at most 2.5 s, so that a wait, a walk-through that fails (1 s)
 * and the turn away stay under the 5 s of spec 8.2. */
static uint32_t op_wait(int32_t m)
{
 int32_t t=bg.mover[m].travel_ticks+45;
 return (uint32_t)(t<75 ? t : 75);
}
/* A live probe of a sliding way: the game's movement tick by tick costs
 * as much as a search, so it runs only in a tick with nothing else, one
 * controller (run, then jump) per tick, and takes the rest of the budget. */
static int live_probe(bot_t *b, int32_t to)
{
 int ok=bg_probe_live(b->x,b->y,b->z,b->sector,to,b->nav.probes++&1 ? BGK_JUMP : BGK_RUN);
 b->budget=0;
 return ok;
}
/* Operating mover m by its rank-th nearest switch from (sx,sy), the way's
 * start: at the mover (op 2), or the way to a switch away from it searched
 * over the next ticks (op 1). 0 when it has no switch of that rank. */
static int op_switch(bot_t *b, int32_t m, int rank, int32_t sx, int32_t sy)
{
 nav_t *v=&b->nav; bg_trigger_t tp; int32_t from,to;
 if(!bg_trigger_point(m,sx,sy,rank,&tp))return 0;
 v->op_sw=rank; v->op_x=tp.x; v->op_y=tp.y; v->op_use=tp.use; v->nsub=0; v->isub=0; v->op_remote=!tp.here; v->sub_pending=0;
 if(tp.here) { v->op=2; return 1; }
 from=bg_nearest(b->x,b->y,b->z,b->sector); to=bg_nearest(tp.x,tp.y,getflorzofslope(tp.sector,tp.x,tp.y),tp.sector);
 if(from>=0 && to>=0) { bg_search_begin_switch(&b->sa,from,to,m); v->sub_pending=1; }
 v->op=1; v->prog_best=0x7fffffff; v->prog_tick=now; v->op_until=now+900u;   /* the walk has its own progress check */
 return 1;
}
/* One tick along the path. */
/* Along the sub-path (to a switch, or back from one): 1 at its end, -1 when
 * it makes no progress for 2 s, else 0. */
static int follow_sub(bot_t *b, game_input_t *in)
{
 nav_t *v=&b->nav; const bg_node_t *sn; const bg_edge_t *se; int32_t dd;
 /* the waypoints passed, steering on to the next in the same tick (a
  * switch run back to its lift has no ticks to spare) */
 while(v->isub<v->nsub && passed(b,v->isub>0 ? v->sub[v->isub-1] : -1,v->sub[v->isub])) {
  ++v->isub; v->prog_best=0x7fffffff; v->prog_tick=now; v->sub_from=0; v->tight=0;
 }
 if(v->isub>=v->nsub)return 1;
 /* straight ahead past plain edges, as along the main path */
 if(!v->sub_tight && !((now+(uint32_t)b->slot)&3u)) {
  int32_t k,last=v->isub;
  for(k=v->isub+1;k<v->nsub && k<=v->isub+4;++k) {
   const bg_edge_t *ke=bg_edge_between(v->sub[k-1],v->sub[k]);
   if(!ke || ke->kind!=BGK_RUN || ke->mover>=0 || ke->flags)break;
   if(bg_clear(b->x,b->y,b->z,b->sector,bg.node[v->sub[k]].x,bg.node[v->sub[k]].y,bg.node[v->sub[k]].z))last=k;
  }
  if(last!=v->isub) {
   v->sub_from=v->isub+1; v->isub=last; v->sub_skip=now;
   v->prog_best=dist2d(bg.node[v->sub[last]].x-b->x,bg.node[v->sub[last]].y-b->y);   /* not progress */
  }
 }
 sn=&bg.node[v->sub[v->isub]];
 dd=dist2d(sn->x-b->x,sn->y-b->y);
 se=v->isub>0 ? bg_edge_between(v->sub[v->isub-1],v->sub[v->isub]) : NULL;
 if(se && se->kind==BGK_RIDE) {
  /* a lift on the way to a switch: stand on it, press USE when that is
   * what moves it; it moving is progress, standing still past its wait
   * gives the way up */
  const bg_node_t *an=&bg.node[v->sub[v->isub-1]]; int32_t sx,sy; int st=bg_mover_state(se->mover);
  bg_mover_shift(se->mover,an->mstate,&sx,&sy);
  steer_to(b,an->x+sx,an->y+sy,an->z,BGK_RUN,1,in);
  if(bg.mover[se->mover].trigger==GAME_BOT_TRIG_USE && !(now%20u))in->buttons|=GAME_IN_USE;
  if(st<0)v->prog_tick=now;
  else if(now-v->prog_tick>op_wait(se->mover))return -1;
  b->nav_goal_x=an->x+sx; b->nav_goal_y=an->y+sy; b->nav_kind=1;
  return 0;
 }
 /* half a second without ground gained: a skip whose straight line does
  * not go (a corner the line test missed) goes back to the waypoint it
  * left, one by one from there; else the waypoint passed at a body's
  * width was a corner cut, and it is walked onto first */
 if(now-v->prog_tick>=15u && now-v->sub_skip>=15u && dd>=v->prog_best-64 && se && se->kind==BGK_RUN && se->mover<0 && !se->flags &&
    klabs(sn->z-b->z)<=bg.body.step_up) {
  if(v->sub_from && v->sub_from-1<v->isub) { v->isub=v->sub_from-1; v->sub_from=0; v->sub_tight=1; v->prog_best=0x7fffffff; v->prog_tick=now; return 0; }
  if(!v->tight && v->isub>0) { --v->isub; v->tight=1; v->prog_best=0x7fffffff; v->prog_tick=now; return 0; }
 }
 if(dd<v->prog_best-64) { v->prog_best=dd; v->prog_tick=now; }
 else if(now-v->prog_tick>=60u)return -1;
 steer_to(b,sn->x,sn->y,sn->z,se && se->kind!=BGK_CROSS && se->kind!=BGK_RIDE ? se->kind : BGK_RUN,v->isub==v->nsub-1,in);
 /* a door its own USE opens, shut on the way: press as the body walks into it */
 if(se && se->mover>=0 && se->kind!=BGK_TELE && bg.mover[se->mover].trigger==GAME_BOT_TRIG_USE &&
    bg_mover_state(se->mover)!=se->mstate) {
  if(!(now%15u))in->buttons|=GAME_IN_USE;
  b->nav_goal_x=sn->x; b->nav_goal_y=sn->y; b->nav_kind=dd<=bg.body.use_reach*2 ? 2 : 1;
  return 0;
 }
 b->nav_goal_x=sn->x; b->nav_goal_y=sn->y; b->nav_kind=1;
 return 0;
}
static int nav_step(bot_t *b, game_input_t *in)
{
 nav_t *v=&b->nav; const bg_edge_t *e=NULL; int32_t prev,cur,d; const bg_node_t *t;
 if(v->pending) {
  int r=nav_search(b);
  if(r!=NAV_ARRIVED)return r;
 }
 if(v->np<=0)return NAV_FAILED;
 /* operating a mover */
 if(v->op) {
  int st=bg_mover_state(v->op_mover); const bg_edge_t *oe=bg_edge_between(v->path[v->ip-1],v->path[v->ip]);
  /* a ride's lift is operated to leave its start state */
  int open=oe && oe->kind!=BGK_CROSS && (oe->kind==BGK_RIDE ? st!=oe->mstate : st==oe->mstate);
  /* a sliding or rotating way: probe it again now and then */
  if(oe && oe->kind==BGK_CROSS && v->op!=1 && now-v->op_probe>=15u && b->budget>=BOT_EXPAND) {
   v->op_probe=now;
   if(live_probe(b,v->path[v->ip])) { open=1; v->cross_ok=now+oe->ticks*2u+30u; }
  }
  /* open: on along the path (from the way to a switch, a new path) */
  if(!oe || open) {
   int away=v->op==1 && !near_node(b,v->path[v->ip-1]);
   v->op=0; v->prog_tick=now; v->prog_best=0x7fffffff;
   if(away) return nav_plan(b) ? NAV_MOVING : NAV_FAILED;
  }
  else if(now>v->op_until && oe->kind==BGK_CROSS && !v->cross_tried) {
   /* the probe stands still; the way may be open to a moving body: walk it once */
   v->op=0; v->cross_tried=1; v->cross_ok=now+oe->ticks*2u+30u; v->prog_tick=now; v->prog_best=0x7fffffff;
   block_mover(b,v->op_mover);   /* other plans keep away from it meanwhile */
  }
  else if(now>v->op_until) {
   v->op=0; ++b->st.path_replans;
   block_edge(b,v->path[v->ip-1],v->path[v->ip]); block_mover(b,v->op_mover);
   if(++v->tries>3)return NAV_FAILED;
   if(!nav_plan(b))return NAV_FAILED;
   return NAV_MOVING;
  }
  else {
   if(v->op==1) {
    /* to the switch; when the way there fails, the next nearest switch */
    int r; const bg_node_t *on=&bg.node[v->path[v->ip-1]];
    if(v->sub_pending) {
     if(b->budget<=0 || !bg_search_run(&b->sa,&b->budget))return NAV_MOVING;
     v->sub_pending=0; b->sa.running=0;
     v->nsub=bg_search_path(&b->sa,v->sub,BG_PATH_MAX,NULL);
     v->sub_tight=0; v->sub_from=0;
     if(v->nsub<0) {   /* no way to the switch */
      v->nsub=0;
      if(!op_switch(b,v->op_mover,v->op_sw+1,on->x,on->y))v->op_until=now;
      return NAV_MOVING;
     }
     v->prog_best=0x7fffffff; v->prog_tick=now;
    }
    r=follow_sub(b,in);
    if(r<0) {   /* the way to the switch fails */
     if(!op_switch(b,v->op_mover,v->op_sw+1,on->x,on->y))v->op_until=now;
     return NAV_MOVING;
    }
    if(!r)return NAV_MOVING;
    v->op=2; v->op_until=now+30u+op_wait(v->op_mover);   /* at the switch: turn, press, wait */
   }
   if(v->op==2) {
    int32_t want=getangle(v->op_x-b->x,v->op_y-b->y),dd=dist2d(v->op_x-b->x,v->op_y-b->y);
    b->nav_goal_x=v->op_x; b->nav_goal_y=v->op_y; b->nav_kind=1;
    if(!v->op_use) { steer_to(b,v->op_x,v->op_y,b->z,BGK_RUN,1,in); if(dd<bg.body.radius)v->op=3; return NAV_MOVING; }
    if(dd>bg.body.use_reach*3/4) { steer_to(b,v->op_x,v->op_y,b->z,BGK_RUN,1,in); return NAV_MOVING; }
    b->nav_kind=2;   /* the switch is faced even in a fight (the combat layer's aim gives way) */
    if(klabs(angdiff(want,b->ang0))<DEG(20) && now-v->op_press>=8u) {
     in->buttons|=GAME_IN_USE; v->op_press=now; v->op=3;
     /* the first press leaves at least a second to see it work; presses
      * again do not stretch the wait */
     if(!v->op_pressed) {
      v->op_pressed=1;
      if(v->op_until<now+30u)v->op_until=now+30u;
      if(v->op_remote) {
       /* a switch away from the mover: the way on is searched again from
        * here (the best way onto the moved mover, not back the way it
        * came), and the mover is waited for, not operated again, while it
        * could still be on its way */
       b->pressed_m=v->op_mover;
       b->pressed_until=now+op_wait(v->op_mover);
       b->run_until=now+(uint32_t)(bg.mover[v->op_mover].travel_ticks+bg.mover[v->op_mover].return_ticks);
       return nav_plan(b) ? NAV_MOVING : NAV_FAILED;
      }
     }
    }
     return NAV_MOVING;
   }
   /* waiting at the edge's start */
   {
    const bg_node_t *sn=&bg.node[v->path[v->ip-1]];
    steer_to(b,sn->x,sn->y,sn->z,BGK_RUN,1,in);
    /* pressed again only once a swing would be over (a second press
     * mid-way turns a door back) */
    if(v->op_use && now-v->op_press>(uint32_t)(bg.mover[v->op_mover].travel_ticks+15>45 ? bg.mover[v->op_mover].travel_ticks+15 : 45) &&
       bg_mover_state(v->op_mover)>=0 && dist2d(v->op_x-b->x,v->op_y-b->y)<=bg.body.use_reach*3/4) v->op=2;
   }
   return NAV_MOVING;
  }
 }
 /* the waypoints passed */
 while(v->ip<v->np && passed(b,v->ip>0 ? v->path[v->ip-1] : -1,v->path[v->ip])) {
  if(v->ip+1<v->np) {
   const bg_edge_t *ne=bg_edge_between(v->path[v->ip],v->path[v->ip+1]);
   /* a lift ride starts here: aim at its far end, so the RIDE branch below operates it */
   if(ne && ne->kind==BGK_RIDE && !near_node(b,v->path[v->ip+1])) { ++v->ip; v->tight=0; break; }
  }
  ++v->ip;
  v->tight=0;
 }
 if(v->ip>=v->np) {
  if(!v->has_point)return NAV_ARRIVED;
  d=dist2d(v->px-b->x,v->py-b->y);
  if(d<=bg.body.radius)return NAV_ARRIVED;
  steer_to(b,v->px,v->py,v->pz,BGK_RUN,v->stop,in);
  b->nav_goal_x=v->px; b->nav_goal_y=v->py; b->nav_kind=1;
  if(now-v->prog_tick>60u) { if(d>=v->prog_best-32) { ++b->st.path_replans; return NAV_FAILED; } v->prog_best=d; v->prog_tick=now; }
  if(d<v->prog_best && now==v->prog_tick)v->prog_best=d;
  return NAV_MOVING;
 }
 cur=v->path[v->ip]; prev=v->ip>0 ? v->path[v->ip-1] : -1;
 if(prev>=0)e=bg_edge_between(prev,cur);
 /* lifts: stand on it until it carries us; one that stands still in its
  * start state (no bot input moves it from where the body is: an ENTER
  * trigger already used, a switch elsewhere) is given up after a wait */
 if(e && e->kind==BGK_RIDE) {
  /* the start point, carried along with a slide's floor */
  const bg_node_t *sn=&bg.node[prev]; int32_t sx,sy,m=e->mover,wait=(int32_t)op_wait(m); int st=bg_mover_state(m);
  /* from the end it was moved to, one that comes back by itself is waited for */
  if(e->mstate!=0 && bg.mover[m].return_ticks>0 && bg.mover[m].return_ticks+30>wait)wait=bg.mover[m].return_ticks+30;
  bg_mover_shift(e->mover,sn->mstate,&sx,&sy);
  steer_to(b,sn->x+sx,sn->y+sy,sn->z,BGK_RUN,1,in);
  /* one only a switch moves, standing in its start state with the body
   * at the ride's start (and not one that comes back by itself from
   * there): the switch first (pressed lately: it comes, or the wait
   * below gives the ride up) */
  if(st==e->mstate && near_node(b,prev) && !(e->mstate!=0 && bg.mover[m].return_ticks>0) &&
     bg.mover[m].trigger!=GAME_BOT_TRIG_USE && bg.mover[m].trigger!=GAME_BOT_TRIG_ENTER &&
     bg.mover[m].trigger!=GAME_BOT_TRIG_TIMED && bg.mover[m].trigger!=GAME_BOT_TRIG_START &&
     !(m==b->pressed_m && now<b->pressed_until+(uint32_t)wait)) {
   v->op_mover=m; v->op_until=now+op_wait(m); v->op_pressed=0; v->op_remote=0; v->sub_pending=0;
   if(op_switch(b,m,0,sn->x,sn->y))return NAV_MOVING;
  }
  if(bg.mover[m].trigger==GAME_BOT_TRIG_USE && !(now%20u))in->buttons|=GAME_IN_USE;
  if(st<0)v->prog_tick=now;   /* it moves: carrying the body, or coming */
  if(st!=e->mstate || b->sector!=sn->sector)v->ride_since=0;
  else if(!v->ride_since)v->ride_since=now;
  v->ride_until=v->ride_since ? v->ride_since+(uint32_t)wait : 0;
  if((v->ride_since && now>v->ride_until) || now-v->prog_tick>(uint32_t)(bg.mover[m].travel_ticks*2+(wait+15>90 ? wait+15 : 90))) {
   ++b->st.path_replans;
   block_edge(b,prev,cur); block_mover(b,m);
   if(++v->tries>3 || !nav_plan(b))return NAV_FAILED;
  }
  return NAV_MOVING;
 }
 /* a closed door or a lift elsewhere: operate it first */
 if(e && e->mover>=0 && e->kind!=BGK_TELE && e->kind!=BGK_CROSS && b->sector==bg.mover[e->mover].sector && bg_mover_state(e->mover)<0) {
  /* on the mover while it moves (a ride's top reached early by the
   * waypoint test): stand on it until it stops */
  steer_to(b,b->x,b->y,b->z,BGK_RUN,1,in);
  v->prog_tick=now;
  return NAV_MOVING;
 }
 if(e && e->kind==BGK_CROSS && near_node(b,prev) && now>=v->cross_ok) {
  if(bg_mover_stays(e->mover))v->cross_ok=now+e->ticks*2u+30u;   /* nothing there moves: walked as it is */
  else {
   if(b->budget<BOT_EXPAND) { steer_to(b,bg.node[prev].x,bg.node[prev].y,bg.node[prev].z,BGK_RUN,1,in); return NAV_MOVING; }
   /* moving ground: try the way first */
   if(live_probe(b,cur))v->cross_ok=now+e->ticks*2u+30u;
   v->op_probe=now;
  }
 }
 if(e && e->mover>=0 && e->kind!=BGK_TELE && near_node(b,prev) &&
    (e->kind==BGK_CROSS ? now>=v->cross_ok : bg_mover_state(e->mover)!=e->mstate)) {
  v->op_mover=e->mover; v->op_until=now+op_wait(e->mover); v->op_pressed=0; v->op_remote=0; v->sub_pending=0;
  if(e->mover==b->pressed_m && now<b->pressed_until) {
   /* pressed from its switch on the way here: it comes (a sliding or
    * rotating way is probed meanwhile, then walked once) */
   v->op=3; v->op_use=0; v->op_pressed=1; v->op_until=b->pressed_until; v->op_x=b->x; v->op_y=b->y;
   return NAV_MOVING;
  }
  if(!op_switch(b,e->mover,0,bg.node[prev].x,bg.node[prev].y)) { v->op=3; v->op_use=0; v->op_x=b->x; v->op_y=b->y; }
  return NAV_MOVING;
 }
 /* straight ahead past plain edges */
 if(!((now+(uint32_t)b->slot)&3u)) {
  int32_t k,last=v->ip;
  for(k=v->ip+1;k<v->np && k<=v->ip+4;++k) {
   const bg_edge_t *ke=bg_edge_between(v->path[k-1],v->path[k]);
   if(!ke || ke->kind!=BGK_RUN || ke->mover>=0 || (ke->flags&~BGE_DROP) || (ke->flags&BGE_DROP))break;
   if(bg_clear(b->x,b->y,b->z,b->sector,bg.node[v->path[k]].x,bg.node[v->path[k]].y,bg.node[v->path[k]].z))last=k;
  }
  if(last!=v->ip && !v->tight) {
   /* a skip ahead is not progress: the second's watch goes on */
   v->ip=last; cur=v->path[v->ip]; e=bg_edge_between(v->path[v->ip-1],cur);
   v->prog_ip=v->ip; v->prog_best=dist2d(bg.node[cur].x-b->x,bg.node[cur].y-b->y);
  }
 }
 t=&bg.node[cur];
 if(e && e->kind==BGK_SWIM && prev>=0) {
  /* up through the linked surface: over the start node (where the probe went up) */
  steer_to(b,bg.node[prev].x,bg.node[prev].y,b->z,BGK_RUN,1,in);
  in->buttons|=GAME_IN_JUMP;
  if(now-v->prog_tick>=150u) { ++b->st.path_replans; block_edge(b,prev,cur); blocked_now(b); if(++v->tries>3 || !nav_plan(b))return NAV_FAILED; }
  return NAV_MOVING;
 }
 if(e && e->kind==BGK_DIVE && prev>=0 && dist2d(t->x-b->x,t->y-b->y)>2048) {
  /* down through the linked floor: over the dive point until the water elsewhere takes the body */
  if(v->ip!=v->prog_ip) { v->prog_ip=v->ip; v->prog_best=0x7fffffff; v->prog_tick=now; }
  steer_to(b,bg.node[prev].x,bg.node[prev].y,b->z,BGK_DIVE,1,in);
  b->nav_goal_x=bg.node[prev].x; b->nav_goal_y=bg.node[prev].y; b->nav_kind=1;
  if(now-v->prog_tick>=150u) { ++b->st.path_replans; block_edge(b,prev,cur); blocked_now(b); if(++v->tries>3 || !nav_plan(b))return NAV_FAILED; }
  return NAV_MOVING;
 }
 steer_to(b,t->x,t->y,t->z,!e ? BGK_RUN : e->kind==BGK_CROSS ? (e->flags&BGE_JUMP ? BGK_JUMP : BGK_RUN) : e->kind,
          v->ip==v->np-1 && !v->has_point && v->stop,in);
 b->nav_goal_x=t->x; b->nav_goal_y=t->y; b->nav_kind=1;
 /* progress (spec 3.6): 64 units along the path per second */
 d=dist2d(t->x-b->x,t->y-b->y);
 if(v->ip!=v->prog_ip) { v->prog_ip=v->ip; v->prog_best=d; v->prog_tick=now; }
 else if(d<v->prog_best-64) { v->prog_best=d; v->prog_tick=now; }
 else if(now-v->prog_tick>=(e && e->kind==BGK_SWIM ? 150u : 30u)) {   /* swimming up gains no ground until the link */
  ++b->st.path_replans;
  b->unstick_until=now+12u;
  v->tight=1;   /* the next waypoints are walked onto, not cut */
  if(v->ip>0) {
   block_edge(b,v->path[v->ip-1],v->path[v->ip]);
   if(e && e->mover>=0 && e->kind!=BGK_TELE)block_mover(b,e->mover);   /* a way through a mover that failed */
   blocked_now(b);
  }
  if(++v->tries>3)return NAV_FAILED;
  if(!nav_plan(b))return NAV_FAILED;
 }
 return NAV_MOVING;
}

/* ---- goal choice ---- */
/* A real threat (spec 4's re-plan on damage, made firm): hurt in the last
 * 2 s by a tenth of full health, or under half of it. */
static int threatened(const bot_t *b)
{
 int32_t full=b->self.health_max>0 ? b->self.health_max : 100;
 return b->view.damage_recent*10>=full || b->self.health*2<full;
}
/* Commitment: a plan going for an item at most COMMIT_TICKS of path away
 * is finished unless a real threat appears; the goal choice then waits
 * (an enemy in sight alone does not end it: the combat layer fights on
 * the way). Without it a bot drops a far item for every score swing and
 * never reaches one behind a switch or a lift. */
#define COMMIT_TICKS 1200
static int committed(bot_t *b)
{
 const game_bot_action_t *x; int32_t i,c;
 if(!b->nplan || b->step>=b->nplan || b->goal<0)return 0;
 x=&act[b->plan[b->step]]; i=b->plan_arg[b->step];
 if(x->exec!=GAME_BOT_EXEC_GOTO_ITEM && x->exec!=GAME_BOT_EXEC_PICKUP)return 0;
 if(i<0 || i>=bg.items || i>=ITEMS_MAX || !item_known_present(b,i) || b->item_avoid[i]>now)return 0;
 c=item_cost(b,i);
 return c>=0 && c<=COMMIT_TICKS && !threatened(b);
}
static void think(bot_t *b, int32_t slots)
{
 int32_t g,tries,was_act=-1,was_arg=0; int priced=0;
 int32_t root=bg_nearest(b->x,b->y,b->z,b->sector);
 /* off the graph (in the air, carried by a mover): the plan goes on */
 if(root<0 && b->flood_tick && b->nplan && b->step<b->nplan) { b->next_think=now+10u; return; }
 if(root<0 && !b->flood_tick) { b->flood_root=-1; bg_flood(&b->s,-1,0); b->flood_tick=now; }   /* an empty one */
 /* the whole-graph flood the choice reads, run over as many ticks as its
  * size needs (BOT_EXPAND nodes a tick); the old plan goes on meanwhile */
 if(!b->sf.running && root>=0 && (root!=b->flood_root || now-b->flood_tick>=10u || !b->flood_tick)) {
  bg_search_begin(&b->sf,root,-1,0); b->sf_root=root;
 }
 if(b->sf.running) {
  bg_search_t t;
  b->heavy=1;
  if(!bg_search_run(&b->sf,&b->budget))return;   /* think again next tick */
  t=b->s; b->s=b->sf; b->sf=t;
  b->flood_root=b->sf_root; b->flood_tick=now;
 }
 build_view(b,slots);
 b->facts=game_bot_facts(b->slot,&b->view);
 if(committed(b)) { b->replan=0; b->next_think=now+(uint32_t)TICKS(b->sk.think); return; }
 if(b->nplan && b->step<b->nplan) { was_act=b->plan[b->step]; was_arg=b->plan_arg[b->step]; }
 if(ngoals) { memset(scores,0,(size_t)ngoals*sizeof(int32_t)); game_bot_scores(b->slot,&b->view,b->facts,scores); }
 if(b->goal>=0 && b->goal<ngoals && scores[b->goal]>0)scores[b->goal]+=scores[b->goal]/8+1;   /* keep the current goal */
 for(tries=0;tries<ngoals;++tries) {
  int32_t best=-1;
  for(g=0;g<ngoals;++g)if(scores[g]>0 && (best<0 || scores[g]>scores[best]))best=g;
  if(best<0)break;
  if(best==b->goal && b->nplan && !b->replan && b->step<b->nplan) { b->next_think=now+(uint32_t)TICKS(b->sk.think); return; }
  if(!priced) { price_actions(b); priced=1; }
  if(plan_goal(b,best)) {
   const game_bot_action_t *x=&act[b->plan[0]];
   if(best!=b->goal || b->replan)++b->st.replans;
   /* the same step on the same target: its way (a switch half operated,
    * a lift boarded) goes on */
   if(b->plan[0]!=was_act || b->plan_arg[0]!=was_arg) {
    int resume=(x->exec==GAME_BOT_EXEC_GOTO_ITEM || x->exec==GAME_BOT_EXEC_PICKUP) && b->plan_arg[0]==b->held_item &&
               b->held_item>=0 && now-b->held_tick<300u && dist2d(b->x-b->held_x,b->y-b->held_y)<=bg.body.radius*4 &&
               klabs(b->z-b->held_z)<=bg.body.step_up*2;
    if(was_act>=0 && (act[was_act].exec==GAME_BOT_EXEC_GOTO_ITEM || act[was_act].exec==GAME_BOT_EXEC_PICKUP) && was_arg>=0 &&
       was_arg<bg.items && (b->nav.np>0 || b->nav.op)) {
     b->nav_held=b->nav; b->held_item=was_arg; b->held_tick=now; b->held_x=b->x; b->held_y=b->y; b->held_z=b->z;
    }
    if(resume) {
     b->nav=b->nav_held; b->held_item=-1;
     b->nav.prog_tick=now; b->nav.prog_best=0x7fffffff; b->nav.ride_since=0;
     if(b->nav.op && b->nav.op_until<now+30u)b->nav.op_until=now+30u;
    } else nav_clear(b);
    if((x->exec==GAME_BOT_EXEC_GOTO_ITEM || x->exec==GAME_BOT_EXEC_PICKUP) && b->plan_arg[0]>=0 && b->plan_arg[0]<nlive)
     ++b->st.sought[live[b->plan_arg[0]].cls<9 ? live[b->plan_arg[0]].cls : 8];
    /* a spawn seen empty after a wrong start belief: not again before its respawn could pass */
    if((x->exec==GAME_BOT_EXEC_GOTO_ITEM || x->exec==GAME_BOT_EXEC_PICKUP) && b->plan_arg[0]>=0 && b->plan_arg[0]<bg.items &&
       b->plan_arg[0]<ITEMS_MAX && b->belief[b->plan_arg[0]]==2 && b->item[b->plan_arg[0]].state==IT_ABSENT &&
       now-b->item[b->plan_arg[0]].tick<(uint32_t)bg.item[b->plan_arg[0]].respawn_ticks)++b->st.belief_again;
   }
   b->goal=best; b->replan=0; b->last_plan=now;
   b->next_think=now+(uint32_t)TICKS(b->sk.think);
   return;
  }
  scores[best]=0;
 }
 /* nothing plannable: roam the item spawns */
 b->goal=-1; b->replan=0; b->nplan=0;
 for(g=0;g<nact;++g)if(act[g].exec==GAME_BOT_EXEC_ROAM) { b->nplan=1; b->plan[0]=g; b->plan_arg[0]=0; b->step=0; b->step_tick=now; nav_clear(b); break; }
 b->next_think=now+(uint32_t)TICKS(b->sk.think);
}

/* ---- the combat layer ---- */
static int32_t gauss(bot_t *b)
{
 int32_t s=0,k;
 for(k=0;k<4;++k)s+=rnd_range(b,2048)-1024;
 return s;   /* sigma about 1182 */
}
static int32_t engage(bot_t *b)
{
 int32_t j,best=-1,bd=0x7fffffff;
 for(j=0;j<GAME_NET_PLAYERS_MAX;++j) {
  const enemy_t *e=&b->en[j]; int32_t d;
  if(j==b->slot || !e->visible || now-e->first<(uint32_t)TICKS(b->sk.react))continue;
  d=dist2d(e->x-b->x,e->y-b->y);
  if(d<bd) { bd=d; best=j; }
 }
 if(best>=0 && !(b->st.perceived_mask>>best&1u))++b->st.aim_unknown;   /* never: senses gate targets */
 return best;
}
static void turn_to(bot_t *b, int32_t want, game_input_t *in)
{
 int32_t d=angdiff(want,b->ang),lim=DEG(b->sk.turn)/30;
 if(d>lim)d=lim;
 if(d<-lim)d=-lim;
 in->turn=d*65536;
 b->ang=(b->ang+d)&2047;
}
static void combat(bot_t *b, game_input_t *in, int *faced)
{
 const enemy_t *e; game_bot_weapon_t w; int32_t d,ax,ay,want,tol;
 b->target=engage(b);
 *faced=0;
 if(b->target<0)return;
 e=&b->en[b->target];
 game_bot_weapon(b->self.weapon,0,&w);
 d=dist2d(e->x-b->x,e->y-b->y);
 ax=e->x; ay=e->y;
 if(b->sk.leads && w.valid && w.speed>0) {
  int32_t t=d/w.speed;
  ax+=(int32_t)(((int64_t)e->vx*t)>>16); ay+=(int32_t)(((int64_t)e->vy*t)>>16);
 }
 if(now>=b->aim_until) {
  b->aim_err=(int32_t)((int64_t)gauss(b)*DEG(b->sk.aim_err10)/10/1182);
  b->aim_until=now+10u+(uint32_t)rnd_range(b,20);
 }
 want=(getangle(ax-b->x,ay-b->y)+b->aim_err)&2047;
 turn_to(b,want,in);
 *faced=1;
 if(b->self.look>64 || b->self.look<-64)in->buttons|=GAME_IN_LOOKCENTER;
 if(!w.valid)return;
 if(w.range>0 && d>w.range)return;
 if(b->sk.avoid_splash && w.self_splash && w.splash>0 && d<w.splash*3/2)return;
 /* on target within about a body's width, or 4 degrees */
 tol=getangle(d>0 ? d : 1,bg.body.radius*2);
 if(tol<DEG(4))tol=DEG(4);
 if(klabs(angdiff(getangle(ax-b->x,ay-b->y),b->ang))>tol)return;
 if(!b->self.weapon_ready)return;
 if(w.thrown || w.detonate) { if(!(b->fire_phase++&7))in->buttons|=GAME_IN_FIRE; }
 else in->buttons|=GAME_IN_FIRE;
}

/* ---- executors ---- */
static int action_done(const bot_t *b)
{
 const game_bot_action_t *x=&act[b->plan[b->step]];
 return (x->eff_set || x->eff_clear) && sat(b->facts,x->eff_set,x->eff_clear);
}
static void flee_target(bot_t *b)
{
 int32_t k,best=-1,bs=-0x7fffffff,tries=0,looks=0; int16_t es[GAME_NET_PLAYERS_MAX];
 for(k=0;k<GAME_NET_PLAYERS_MAX;++k) { es[k]=-1; if(b->en[k].visible)updatesector(b->en[k].x,b->en[k].y,&es[k]); }
 for(k=0;k<bg.nodes && tries<400;k+=1+rnd_range(b,7)) {
  int32_t c=bg_flood_cost(&b->s,k),j,dmin=0x7fffffff,sc;
  if(c<45 || c>240)continue;
  ++tries;
  for(j=0;j<GAME_NET_PLAYERS_MAX;++j)if(b->en[j].visible) {
   int32_t dd=dist2d(b->en[j].x-bg.node[k].x,b->en[j].y-bg.node[k].y);
   if(dd<dmin)dmin=dd;
  }
  if(dmin==0x7fffffff)dmin=2048;
  sc=dmin-c*4;
  if(sc>bs && looks<24) {   /* sight checks are the cost: at most 24 a choice */
   int hidden=1;
   ++looks;
   for(j=0;j<GAME_NET_PLAYERS_MAX && hidden;++j) {
    if(!b->en[j].visible)continue;
    if(es[j]>=0 && cansee(b->en[j].x,b->en[j].y,b->en[j].z-bg.body.eye_stand,es[j],bg.node[k].x,bg.node[k].y,bg.node[k].z-bg.body.eye_stand,bg.node[k].sector))hidden=0;
   }
   if(hidden) { bs=sc; best=k; }
  }
 }
 if(best>=0)nav_set(b,best,0,0,0,0,1);
 else nav_clear(b);
}
static void roam_target(bot_t *b)
{
 int32_t k,best=-1; uint32_t oldest=0xffffffffu; noise_t *n=NULL;
 for(k=0;k<NOISES;++k)if(b->noise[k].tick && now-b->noise[k].tick<90u && (!n || b->noise[k].tick>n->tick))n=&b->noise[k];
 if(n && rnd_range(b,3)) {
  int16_t s=-1; updatesector(n->x,n->y,&s);
  nav_set(b,bg_nearest(n->x,n->y,n->z,s),0,0,0,0,0);
  if(b->nav.np>0)return;
 }
 for(k=0;k<bg.items && k<ITEMS_MAX;++k) {
  uint32_t v=b->visited[k]+(uint32_t)rnd_range(b,300);
  if(bg.item_node[k]<0 || bg_flood_cost(&b->s,bg.item_node[k])<0)continue;
  if(dist2d(bg.item[k].x-b->x,bg.item[k].y-b->y)<512)continue;   /* here already */
  if(v<oldest) { oldest=v; best=k; }
 }
 if(best>=0) { b->nav_target=best; nav_set(b,bg.item_node[best],1,bg.item[best].x,bg.item[best].y,bg.item[best].z,0); }
 else {
  /* no item spawn it can reach now (a mover it gave up on): walk somewhere it can */
  int32_t tries;
  b->nav_target=-1;
  for(tries=0;tries<96;++tries) {
   int32_t n=rnd_range(b,bg.nodes),c=bg_flood_cost(&b->s,n);
   if(c>=30 && c<=300) { nav_set(b,n,0,0,0,0,0); break; }
  }
 }
}
static int best_weapon(bot_t *b)
{
 int32_t w,best=0,br=-1;
 for(w=1;w<32;++w) {
  game_bot_weapon_t x;
  if(!(b->self.weapons_owned>>w&1u))continue;
  game_bot_weapon(w,0,&x);
  if(!x.valid || x.ammo_type>=GAME_BOT_AMMO_TYPES || (x.ammo_type && b->self.ammo[x.ammo_type]<=0))continue;
  if(x.rating>br) { br=x.rating; best=w; }
 }
 return best;
}
static const uint32_t inv_button[GAME_BOT_INV_KINDS]={GAME_IN_MEDKIT,0,GAME_IN_CRYSTALBALL,GAME_IN_BEASTVISION,GAME_IN_JUMPBOOTS,0,0,0};
/* The current action's movement and buttons; 1 when it ended (done or failed). */
static int execute(bot_t *b, game_input_t *in, int faced)
{
 const game_bot_action_t *x=&act[b->plan[b->step]]; int32_t arg=b->plan_arg[b->step],r;
 uint32_t age=now-b->step_tick;
 switch(x->exec) {
 case GAME_BOT_EXEC_GOTO_ITEM: case GAME_BOT_EXEC_PICKUP: {
  int32_t n;
  live_items();
  if(arg<0 || arg>=nlive)return 1;
  if(arg>=bg.items) {
   /* a pack: followed by its sprite, as packs come and go and the live list's indexes shift */
   int32_t k;
   if(b->want_tick!=b->step_tick || b->want_step!=b->step) { b->want_tick=b->step_tick; b->want_step=b->step; b->want_sprite=live[arg].sprite; }
   for(k=bg.items;k<nlive && live[k].sprite!=b->want_sprite;++k);
   if(k>=nlive || !live[k].present)return 1;
   arg=k;
  }
  if(arg<bg.items && b->item[arg].state==IT_ABSENT && !item_known_present(b,arg)) { b->replan=1; return 1; }
  n=item_node(arg);
  if(b->limit_tick!=b->step_tick || !b->step_limit) {
   int32_t c=item_cost(b,arg);
   b->limit_tick=b->step_tick; b->step_limit=900u+(c>0 ? (uint32_t)c : 0u);
  }
  nav_set(b,n,1,live[arg].x,live[arg].y,live[arg].z,0);
  r=nav_step(b,in);
  if(r==NAV_ARRIVED) {
   if(arg<bg.items) {
    item_looked(b,arg,live[arg].present); b->visited[arg]=now;
    /* there and it is still there (out of a body's reach): not again for a while */
    if(live[arg].present && arg<ITEMS_MAX)b->item_avoid[arg]=now+450u;
   }
   return 1;
  }
  if(r==NAV_FAILED) {
   ++b->st.goals_dropped; b->replan=1;
   if(arg<bg.items && arg<ITEMS_MAX)b->item_avoid[arg]=now+450u;   /* 15 s: another goal or item meanwhile */
   return 1;
  }
  return age>b->step_limit;
 }
 case GAME_BOT_EXEC_SELECT: {
  int32_t w=arg>0 ? arg : best_weapon(b);
  if(!w || b->self.weapon==w || age>45u)return 1;
  if(!(age%15u))in->weapon=(uint8_t)w;
  return 0;
 }
 case GAME_BOT_EXEC_INVENTORY:
  if(arg>=0 && arg<GAME_BOT_INV_KINDS && inv_button[arg] && age<2u)in->buttons|=inv_button[arg];
  return age>=2u;
 case GAME_BOT_EXEC_ATTACK: {
  int32_t j=b->target>=0 ? b->target : enemy_goal(b,&r,&r,&r,1);
  const enemy_t *e;
  if(j<0)return 1;
  if(!(b->st.perceived_mask>>j&1u))++b->st.path_unknown;
  e=&b->en[j];
  if(!e->known)return 1;
  if(arg==1 && faced && (in->buttons&GAME_IN_FIRE)) { in->buttons&=~GAME_IN_FIRE; in->buttons|=GAME_IN_ALTFIRE; }
  if(e->visible) {
   game_bot_weapon_t w; int32_t d=dist2d(e->x-b->x,e->y-b->y),want;
   game_bot_weapon(b->self.weapon,arg==1,&w);
   want=w.valid && w.range>0 ? w.range*3/5 : 1024;
   if(w.valid && w.splash>0 && want<w.splash*2)want=w.splash*2;
   /* a splash weapon's distance stays inside its range: else it never fires */
   if(w.valid && w.range>0 && want>w.range-512)want=w.range-512 > 512 ? w.range-512 : 512;
   if(d>want+256) {
    int16_t s=-1; updatesector(e->x,e->y,&s);
    if(bg_clear(b->x,b->y,b->z,b->sector,e->x,e->y,e->z))steer_to(b,e->x,e->y,e->z,BGK_RUN,0,in);
    else { nav_set_lazy(b,bg_nearest(e->x,e->y,e->z,s),0,0,0,0,0,1); (void)nav_step(b,in); }
   } else if(d<want-256) {
    /* back off where there is room, else sideways (a back to the wall is
     * no way to keep the distance) */
    int32_t ux=(int32_t)((int64_t)(b->x-e->x)*512/(d>0 ? d : 1)),uy=(int32_t)((int64_t)(b->y-e->y)*512/(d>0 ? d : 1)),k;
    static const int8_t dirs[3][2]={{1,0},{0,1},{0,-1}};   /* back, left, right */
    for(k=0;k<3;++k) {
     int32_t px=b->x+ux*dirs[k][0]-uy*dirs[k][1]*(b->strafe<0 ? -1 : 1),py=b->y+uy*dirs[k][0]+ux*dirs[k][1]*(b->strafe<0 ? -1 : 1);
     if(bg_clear(b->x,b->y,b->z,b->sector,px,py,b->z)) { steer_to(b,px,py,b->z,BGK_RUN,0,in); break; }
    }
   }
   return age>600u;
  }
  {
   int16_t s=-1; updatesector(e->x,e->y,&s);
   nav_set(b,bg_nearest(e->x,e->y,e->z,s),1,e->x,e->y,e->z,1);
   r=nav_step(b,in);
   if(r!=NAV_MOVING) { b->en[j].known=r==NAV_ARRIVED ? 0 : b->en[j].known; return 1; }
  }
  return age>450u;
 }
 case GAME_BOT_EXEC_GOTO_ENEMY: {
  int32_t ex,ey,ez,j=enemy_goal(b,&ex,&ey,&ez,1); int16_t s=-1;
  if(j<0)return 1;
  if(!(b->st.perceived_mask>>j&1u))++b->st.path_unknown;
  if(b->en[j].visible)return 1;
  updatesector(ex,ey,&s);
  nav_set(b,bg_nearest(ex,ey,ez,s),1,ex,ey,ez,1);
  r=nav_step(b,in);
  if(r==NAV_ARRIVED) { b->en[j].known=0; return 1; }
  if(r==NAV_FAILED) { ++b->st.goals_dropped; return 1; }
  return age>600u;
 }
 case GAME_BOT_EXEC_FLEE: {
  int j,vis=0;
  for(j=0;j<GAME_NET_PLAYERS_MAX;++j)vis|=b->en[j].visible;
  if(!vis && age>60u)return 1;
  if((b->nav.np<=0 && !b->nav.pending) || !(age%45u))flee_target(b);
  r=nav_step(b,in);
  return r!=NAV_MOVING || age>300u;
 }
 case GAME_BOT_EXEC_ROAM:
  if(b->nav.np<=0 && !b->nav.op && !b->nav.pending) {
   int32_t c;
   roam_target(b);
   c=bg_flood_cost(&b->s,b->nav.dest_node);
   b->limit_tick=b->step_tick; b->step_limit=600u+(c>0 ? (uint32_t)c : 0u);
  }
  r=nav_step(b,in);
  if(r==NAV_ARRIVED) { if(b->nav_target>=0 && b->nav_target<ITEMS_MAX)b->visited[b->nav_target]=now; return 1; }
  if(r==NAV_FAILED) { ++b->st.goals_dropped; nav_clear(b); return 1; }
  return age>(b->limit_tick==b->step_tick ? b->step_limit : 600u);
 case GAME_BOT_EXEC_USE: {
  int32_t ux,uy;
  if(arg>=0 && arg<numwalls) { ux=(wall[arg].x+wall[wall[arg].point2].x)/2; uy=(wall[arg].y+wall[wall[arg].point2].y)/2; }
  else if(arg<=-2 && -2-arg<build_spritepool) { ux=sprite[-2-arg].x; uy=sprite[-2-arg].y; }
  else return 1;
  if(dist2d(ux-b->x,uy-b->y)>bg.body.use_reach*3/4) {
   int16_t s=-1; updatesector(ux,uy,&s);
   nav_set(b,bg_nearest(ux,uy,b->z,s),1,ux,uy,b->z,1);
   r=nav_step(b,in);
   return r==NAV_FAILED || age>600u;
  }
  if(!faced)turn_to(b,getangle(ux-b->x,uy-b->y),in);
  if(klabs(angdiff(getangle(ux-b->x,uy-b->y),b->ang))<DEG(15)) { in->buttons|=GAME_IN_USE; return 1; }
  return age>90u;
 }
 case GAME_BOT_EXEC_RESPAWN:
  if(!(now&3u))in->buttons|=GAME_IN_USE;
  return b->alive;
 default: return 1;
 }
}

/* ---- the tick ---- */
/* A bot that stood within 64 units for over 3 s (a standoff out of range,
 * a way that failed): it walks to a point 0.5-5 s away for up to 1.5 s,
 * still fighting, then plans again. 1 when it found one. */
static int repo_start(bot_t *b)
{
 int32_t k,best=-1,tries;
 if(b->flood_root<0 || !bg.nodes)return 0;
 for(tries=0;tries<96 && best<0;++tries) {
  int32_t n=rnd_range(b,bg.nodes),c=bg_flood_cost(&b->s,n);
  if(c<15 || c>150 || dist2d(bg.node[n].x-b->x,bg.node[n].y-b->y)<256)continue;
  best=n;
 }
 for(k=0;best<0 && k<bg.nodes;++k) {   /* a small graph: the first fit */
  int32_t c=bg_flood_cost(&b->s,k);
  if(c>=15 && c<=150 && dist2d(bg.node[k].x-b->x,bg.node[k].y-b->y)>=256)best=k;
 }
 b->repo_next=now+90u;   /* one try per 3 s */
 if(best<0) { b->unstick_until=now+12u; return 0; }   /* nowhere in the graph: step off blind */
 nav_set(b,best,0,0,0,0,0);
 if(b->nav.np<0 && !b->nav.pending) { nav_clear(b); return 0; }
 b->repo_until=now+45u;
 return 1;
}
static void body(bot_t *b)
{
 int32_t s=game_net_player_sprite(b->slot),ox=b->x,oy=b->y;
 b->sprite_ix=s;
 game_bot_self(b->slot,&b->self);
 b->alive=game_net_player_alive(b->slot) && b->self.alive;
 if(s>=0 && s<build_spritepool && sprite[s].statnum!=MAXSTATUS) {
  b->x=sprite[s].x; b->y=sprite[s].y; b->z=feet_of(&sprite[s]); b->sector=sprite[s].sectnum;
 } else b->sector=-1;
 b->ang=(int32_t)((uint32_t)game_net_player_angle(b->slot)>>16)&2047;
 b->ang0=b->ang;
 b->vx=(b->x-ox)*65536; b->vy=(b->y-oy)*65536;
 if(klabs(b->x-ox)>bg.vmax*4 || klabs(b->y-oy)>bg.vmax*4)b->vx=b->vy=0;   /* respawn or teleport */
 b->eye=bg.body.eye_stand;
 if(b->health_was>=0 && b->alive && b->self.health<b->health_was) {
  int k=b->dmg_head++&63;
  b->dmg_ring[k]=b->health_was-b->self.health; b->dmg_tick[k]=now;
  if(now-b->last_plan>=10u)b->replan=1;
 }
 b->health_was=b->alive ? b->self.health : -1;
}
void bot_think(int32_t slot, uint32_t tick, game_input_t *in)
{
 bot_t *b=&bots[slot]; int32_t slots=players,j; int faced=0; uint8_t vis=0;
 memset(in,0,sizeof(*in));
 now=tick;
 if(!b->on)return;
 body(b);
 b->heavy=0;
 b->budget=BOT_EXPAND;
 blocked_now(b);
 ++b->st.ticks;
 if(b->statue)return;
 if(!b->alive) {
  if(!b->dead_since)b->dead_since=now;
  nav_clear(b); b->nplan=0; b->goal=-1; b->target=-1; b->held_item=-1;
  b->repo_until=0; b->run_until=0;
  if(now-b->dead_since>=(uint32_t)TICKS(b->sk.react) && (now&3u)==0u)in->buttons|=GAME_IN_USE;
  return;
 }
 if(b->dead_since) { b->dead_since=0; b->replan=1; b->sw_tick=0; }
 {
 uint32_t t0=sys_time_us(),t1,t2,t3;
 see_enemies(b,slots);
 forget(b,slots);
 see_items(b);
 for(j=0;j<GAME_NET_PLAYERS_MAX;++j)vis|=(uint8_t)(b->en[j].visible<<j);
 if(vis!=b->vis_was) { b->vis_was=vis; if(now-b->last_plan>=6u)b->replan=1; }
 t1=sys_time_us();
 if(b->replan || now>=b->next_think || !b->nplan)think(b,slots);
 else if(!((now+(uint32_t)slot)%6u)) { build_view(b,slots); b->facts=game_bot_facts(slot,&b->view); }
 in->buttons=0;
 t2=sys_time_us();
 if(t1-t0>b->st.us_sense)b->st.us_sense=t1-t0;
 if(t2-t1>b->st.us_think)b->st.us_think=t2-t1;
 combat(b,in,&faced);
 b->nav_kind=0;
 if(b->repo_until && now>=b->repo_until) { b->repo_until=0; nav_clear(b); b->replan=1; }
 if(b->self.air>0 && b->self.air<bg.body.air_ticks && b->flood_root>=0 && (bg.node[b->flood_root].flags&BGN_WATER) &&
    bg.node[b->flood_root].air>=0x3fffffff) {
  /* under water where no way of the graph leads to air (the water's
   * surface is a linked sector elsewhere): swim straight up */
  in->buttons|=GAME_IN_JUMP; in->forward=1024;
  b->nav_kind=0; nav_clear(b);
 } else if(now<b->repo_until) {
  if(nav_step(b,in)!=NAV_MOVING) {
   /* no way off from here: step off blind and try again in a second */
   b->repo_until=0; nav_clear(b); b->replan=1;
   if(b->sw_tick && now-b->sw_tick>75u) { b->unstick_until=now+12u; b->repo_next=now+30u; }
  }
 } else if(b->sw_tick && now-b->sw_tick>75u && now>=b->repo_next &&
           !(b->nav.op>=2 && (b->nav.op==3 || b->nav.op_pressed) && now<b->nav.op_until) && !(b->nav.ride_since && now<b->nav.ride_until)) {
  /* in one spot for 2.5 s, not waiting for a mover (plans that keep
   * changing restart their own progress watch, and a switch not pressed
   * yet is no wait): the way in use is left out, and the bot walks off
   * to a point a few seconds away */
  const nav_t *v=&b->nav;
  if(v->ip>0 && v->ip<v->np) {
   const bg_edge_t *e=bg_edge_between(v->path[v->ip-1],v->path[v->ip]);
   if(e && e->kind!=BGK_RIDE)block_edge(b,v->path[v->ip-1],v->path[v->ip]);
   blocked_now(b);
  }
  if(repo_start(b))(void)nav_step(b,in);
 } else if(b->nplan && b->step<b->nplan) {
  int ended=execute(b,in,faced);
  if(ended || action_done(b)) {
   ++b->step; b->step_tick=now; nav_clear(b);
   /* a plan that ended at once waits a quarter second before the next */
   if(b->step>=b->nplan) { b->nplan=0; b->next_think=now-b->last_plan<3u ? now+8u : now; }
  }
 } else if(b->nav.np>0 || b->nav.op) (void)nav_step(b,in);
 t3=sys_time_us();
 if(t3-t2>b->st.us_exec)b->st.us_exec=t3-t2;
 }
 /* facing: a switch or door to use, else the enemy, else where it goes */
 if(b->nav_kind==2 || (!faced && b->nav_kind)) {
  b->ang=b->ang0;
  turn_to(b,getangle(b->nav_goal_x-b->x,b->nav_goal_y-b->y),in);
 }
 /* strafe and dodge under fire (not on a switch run: the mover pressed
  * for comes and goes by itself, and strafing halves the run's speed) */
 if(b->target>=0 && b->sk.strafes && now>=b->run_until) {
  int32_t base=in->strafe,s,k; int dodge_jump=0;
  if(now>=b->strafe_until) { b->strafe=rnd_range(b,2) ? 1 : -1; b->strafe_until=now+15u+(uint32_t)rnd_range(b,30); }
  if(now-b->fire_heard<10u && now>=b->dodge_until) { b->strafe=-b->strafe; b->dodge_until=now+10u; dodge_jump=b->skill>=4 && rnd_range(b,3)==0; }
  /* not off a ledge over a pit: the other way, else none */
  for(k=0;k<2;++k) {
   s=base+b->strafe*1600;
   s=s>2048 ? 2048 : s<-2048 ? -2048 : s;
   if(!bg_input_drops(b->x,b->y,b->z,b->sector,b->ang,in->forward,s))break;
   b->strafe=-b->strafe;
  }
  if(k==2)s=base;
  else if(dodge_jump)in->buttons|=GAME_IN_JUMP;
  in->strafe=(int16_t)s;
 }
 if(now<b->unstick_until) {
  int k;
  if(now+11u==b->unstick_until)b->strafe=rnd_range(b,2) ? 1 : -1;
  for(k=0;k<2 && bg_input_drops(b->x,b->y,b->z,b->sector,b->ang,-1024,b->strafe*2048);++k)b->strafe=-b->strafe;
  if(k<2) {
   in->strafe=(int16_t)(b->strafe*2048); in->forward=(int16_t)-1024;
   if(now+6u==b->unstick_until)in->buttons|=GAME_IN_JUMP;
  }
 }
 in->buttons|=GAME_IN_RUN;
}

/* ---- statistics after a tick ---- */
/* The player whose body is nearest (x,y) within 1,024 units, -1 none (a
 * pickup reaches farther than the body's radius). */
static int32_t taker(int32_t x, int32_t y)
{
 int32_t k,bd=1025,best=-1;
 for(k=0;k<players;++k) {
  int32_t px,py,pz,d; int16_t s;
  if(!game_net_player_alive(k) || !player_pos(k,&px,&py,&pz,&s))continue;
  d=dist2d(px-x,py-y);
  if(d<bd) { bd=d; best=k; }
 }
 return best;
}
static bot_t *bot_of(int32_t slot) { return slot>=0 && slot<BOT_MAX && bots[slot].on ? &bots[slot] : NULL; }
void bot_after_tick(uint32_t tick)
{
 int32_t i,k,npack=0; int16_t packs[ITEMS_MAX];
 now=tick;
 live_tick=0xffffffffu; live_items();
 /* pickups: an item gone with a bot standing on it */
 for(i=0;i<nlive;++i) {
  if(i<bg.items) {
   if(present_was[i] && !live[i].present) {
    int32_t t=taker(live[i].x,live[i].y); bot_t *b=bot_of(t);
    if(b)++b->st.pickups[live[i].cls<9 ? live[i].cls : 8];
    /* the other bots that believe it is there from the map start, taken
     * by a player they never perceived (spec 8.6's case: they may go once,
     * see it gone, and know nothing of the taker) */
    if(i<ITEMS_MAX)for(k=0;k<BOT_MAX;++k) {
     bot_t *o=&bots[k];
     if(o->on && t>=0 && k!=t && o->item[i].state==IT_UNKNOWN && o->skill>=3 && !(o->st.perceived_mask>>t&1u))o->belief[i]=1;
    }
   }
   present_was[i]=live[i].present;
  } else if(npack<ITEMS_MAX)packs[npack++]=live[i].sprite;
 }
 for(i=0;i<npack_was;++i) {
  int gone=1,j;
  for(j=0;j<npack && gone;++j)if(packs[j]==pack_sprite_was[i])gone=0;
  if(gone && pack_sprite_was[i]>=0 && pack_sprite_was[i]<build_spritepool) {
   const spritetype *p=&sprite[pack_sprite_was[i]];
   bot_t *b=bot_of(taker(p->x,p->y));
   if(b) {
    ++b->st.pickups[GAME_BOT_ITEM_PACK];
    if(b->want_sprite==pack_sprite_was[i] && b->nplan && b->step<b->nplan && act[b->plan[b->step]].exec<=GAME_BOT_EXEC_PICKUP &&
       b->want_step==b->step && b->want_tick==b->step_tick)++b->st.pack_sought;
   }
  }
 }
 memcpy(pack_sprite_was,packs,(size_t)npack*sizeof(int16_t)); npack_was=npack;
 /* stuck watch: 64 units from a point for 5 s while alive */
 for(k=0;k<BOT_MAX;++k) {
  bot_t *b=&bots[k]; int32_t x,y,z; int16_t s;
  if(!b->on || b->statue)continue;
  if(!game_net_player_alive(k) || !player_pos(k,&x,&y,&z,&s)) { b->sw_tick=0; continue; }
  /* progress in three dimensions: a lift's ride counts */
  if(!b->sw_tick || dist2d(x-b->sw_x,y-b->sw_y)+klabs(z-b->sw_z)/16>=64) { b->sw_x=x; b->sw_y=y; b->sw_z=z; b->sw_tick=now; b->sw_counted=0; continue; }
  if(now-b->sw_tick>b->st.stuck_max_ticks)b->st.stuck_max_ticks=now-b->sw_tick;
  if(now-b->sw_tick>150u && !b->sw_counted) {
   const nav_t *v=&b->nav; const bg_edge_t *e=v->ip>0 && v->ip<v->np ? bg_edge_between(v->path[v->ip-1],v->path[v->ip]) : NULL;
   b->sw_counted=1; ++b->st.stuck5;
   log_printf("qw-server-bot-stuck: slot=%ld tick=%lu at=%ld,%ld,%ld sector=%d goal=%d exec=%d np=%ld ip=%ld op=%d mover=%ld edge_kind=%d "
              "edge_mover=%d to=%ld repo=%d\n",(long)k,(unsigned long)now,(long)x,(long)y,(long)z,s,b->goal,
              b->nplan && b->step<b->nplan ? act[b->plan[b->step]].exec : -1,(long)v->np,(long)v->ip,v->op,(long)(v->op ? v->op_mover : -1),
              e ? e->kind : -1,e ? e->mover : -1,(long)(v->ip<v->np && v->np>0 ? v->path[v->ip] : -1),now<b->repo_until);
  }
 }
}
