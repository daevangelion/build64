/* SPDX-License-Identifier: MIT */
/* The probed walk graph (docs/specs/blood-bots.md 3): standing points over
 * every floor, edges kept only where the game's own movement
 * (game_bot_probe) carries a body there alive, movers probed in both end
 * states, teleports and lifts linked, the world state hash checked equal
 * after building; the per-map cache; A* and Dijkstra over it; the
 * straight-line check that smooths paths. Host only (engine/bot/bot.h).
 *
 * Edges are crossed by a closed-loop controller (bg_steer) one tick at a
 * time: the builder records what the controller of an edge kind did from
 * its start node, and a bot runs the same controller from wherever it is,
 * so small drifts are corrected instead of replayed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "engine/bot/bot.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"

bg_graph_t bg;
static int32_t strafe_sign=1;

#define GRID 384          /* standing point spacing: two body radii */
#define CELL 512          /* spatial grid cell */
#define REACH 800         /* neighbours probed from a node */
#define PICK 24           /* at most this many neighbours probed per node */
#define DROP_MAX 0x20000  /* largest drop probed (z units) */
#define LEAP_MAX 4096     /* longest running jump looked for */
#define LEAP_NEAR 1152    /* nodes this near a drop take a run at it */

static uint32_t isqrt64(uint64_t v)
{
 uint64_t r=0,b=(uint64_t)1<<62;
 while(b>v)b>>=2;
 while(b) { if(v>=r+b) { v-=r+b; r=(r>>1)+b; } else r>>=1; b>>=2; }
 return (uint32_t)r;
}
static int32_t dist2d(int32_t dx, int32_t dy) { return (int32_t)isqrt64((uint64_t)((int64_t)dx*dx+(int64_t)dy*dy)); }
static int32_t cosa(int32_t a) { return sintable[(a+512)&2047]; }
static int32_t sina(int32_t a) { return sintable[a&2047]; }

/* The floor a body at p would stand on `ahead` units further toward
 * (tx,ty): its z, or p->z when that point is outside the map. */
static int32_t floor_ahead(const game_bot_pose_t *p, int32_t tx, int32_t ty, int32_t ahead)
{
 int32_t dx=tx-p->x,dy=ty-p->y,d=dist2d(dx,dy),x,y; int16_t s=p->sector;
 if(d<=0 || s<0)return p->z;
 x=p->x+(int32_t)((int64_t)dx*ahead/d); y=p->y+(int32_t)((int64_t)dy*ahead/d);
 updatesector(x,y,&s);
 return s>=0 ? getflorzofslope(s,x,y) : p->z;
}

/* ---- the controller ---- */
void bg_steer(const game_bot_pose_t *p, int32_t vx, int32_t vy, int32_t face, int32_t tx, int32_t ty, int32_t tz,
              int kind, int stop, int blocked, game_input_t *out)
{
 int32_t dx=tx-p->x,dy=ty-p->y,d=dist2d(dx,dy),vd=bg.vmax,cx,cy,m,fw,st;
 memset(out,0,sizeof(*out));
 out->buttons=GAME_IN_RUN;
 if(kind==BGK_SWIM) { out->buttons|=GAME_IN_JUMP; return; }   /* straight up through the water's linked surface */
 if(stop && d<bg.brake)vd=(int32_t)((int64_t)bg.vmax*isqrt64((uint64_t)d*65536u/(uint32_t)(bg.brake>0 ? bg.brake : 1))>>8);
 if(d>0) {
  /* desired velocity (16.16 units per tick) and twice it less the current one */
  int64_t dvx=(int64_t)dx*vd/d*65536,dvy=(int64_t)dy*vd/d*65536;
  cx=(int32_t)((2*dvx-vx)>>8); cy=(int32_t)((2*dvy-vy)>>8);
 } else { cx=-(vx>>8); cy=-(vy>>8); }
 /* to input scale: vmax (16.16 >> 8) = 2048 */
 m=dist2d(cx,cy);
 {
  int64_t full=(int64_t)bg.vmax*256;
  int64_t sx=full ? (int64_t)cx*2048/full : 0,sy=full ? (int64_t)cy*2048/full : 0;
  int64_t len=isqrt64((uint64_t)(sx*sx+sy*sy));
  (void)m;
  if(len>2048) { sx=sx*2048/len; sy=sy*2048/len; }
  fw=(int32_t)((sx*cosa(face)+sy*sina(face))>>14);
  st=(int32_t)((sx*sina(face)-sy*cosa(face))>>14)*strafe_sign;
 }
 if(fw>2048)fw=2048;
 if(fw<-2048)fw=-2048;
 if(st>2048)st=2048;
 if(st<-2048)st=-2048;
 out->forward=(int16_t)fw; out->strafe=(int16_t)st;
 if(kind==BGK_DIVE) { out->buttons|=GAME_IN_CROUCH; return; }   /* over the linked floor: sink */
 if(kind==BGK_CROUCH) {
  /* into a low opening above: jump standing, crouch in the air */
  if((p->flags&GAME_BOT_POSE_GROUND) && blocked && p->z-tz>bg.body.step_up/2)out->buttons|=GAME_IN_JUMP;
  else out->buttons|=GAME_IN_CROUCH;
 }
 if(p->flags&GAME_BOT_POSE_WATER) {
  if(tz<p->z-2048)out->buttons|=GAME_IN_JUMP;
  else if(tz>p->z+2048)out->buttons|=GAME_IN_CROUCH;
 } else if(kind==BGK_JUMP && (p->flags&GAME_BOT_POSE_GROUND) && (blocked || p->z-tz>bg.body.step_up))
  out->buttons|=GAME_IN_JUMP;
 else if(kind==BGK_LEAP && (p->flags&GAME_BOT_POSE_GROUND) && d>bg.body.radius*2) {
  /* at the lip: the floor two ticks ahead (at least a body's width) falls away */
  int32_t v=dist2d(vx>>16,vy>>16)*2;
  if(blocked || floor_ahead(p,tx,ty,v>bg.body.radius ? v : bg.body.radius)-p->z>bg.body.step_up)out->buttons|=GAME_IN_JUMP;
 }
}

/* ---- probing ---- */
static game_bot_pose_t pose_at(int32_t x, int32_t y, int32_t z, int16_t sect, int32_t ang)
{
 game_bot_pose_t p; memset(&p,0,sizeof(p));
 p.x=x; p.y=y; p.z=z; p.sector=sect; p.ang=ang<<16; p.flags=GAME_BOT_POSE_GROUND;
 return p;
}
static int probe1(const game_bot_pose_t *from, const game_input_t *cmd, game_bot_pose_t *to)
{
 game_bot_pose_t f=*from; f.damage=0;
 ++bg.probes; ++bg.probe_ticks;
 return game_bot_probe(&f,cmd,1,to);
}
/* Blocking floor sprites are ground too (bridges over a pit): sprite k's
 * footprint box, 0 when k is not one. */
static int floor_sprite(int32_t k, int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1)
{
 const spritetype *sp=&sprite[k]; int32_t w,h,e;
 if(sp->statnum==MAXSTATUS || (sp->cstat&CSTAT_SPRITE_ALIGNMENT)!=CSTAT_SPRITE_ALIGNMENT_FLOOR || !(sp->cstat&CSTAT_SPRITE_BLOCK) ||
    sp->sectnum<0 || sp->sectnum>=numsectors || sp->picnum<0 || !tilesiz)return 0;
 w=tilesiz[sp->picnum].x*sp->xrepeat>>2; h=tilesiz[sp->picnum].y*sp->yrepeat>>2;
 e=(w>h ? w : h)*724>>10;   /* half the diagonal: any rotation */
 if(e<=0)return 0;
 *x0=sp->x-e; *y0=sp->y-e; *x1=sp->x+e; *y1=sp->y+e;
 return 1;
}
/* A blocking sprite (a pillar, a statue; not a floor sprite or a player
 * body, whether a player's now or one the server frees at its first tick:
 * any sprite of a player body's tile and status) that a body standing at
 * x, y, z would be inside: its index, else -1. A body put there walks out
 * of it, but none walks in (BB7's lift statue). */
static int32_t blocking_sprite_at(int32_t x, int32_t y, int32_t z)
{
 int32_t k,j,np=0; int16_t pic[GAME_NET_PLAYERS_MAX],stat[GAME_NET_PLAYERS_MAX];
 for(j=0;j<GAME_NET_PLAYERS_MAX && game_net_player_sprite;++j) {
  int32_t s=game_net_player_sprite(j);
  if(s>=0 && s<build_spritepool && sprite[s].statnum!=MAXSTATUS) { pic[np]=sprite[s].picnum; stat[np]=sprite[s].statnum; ++np; }
 }
 for(k=0;k<build_spritepool;++k) {
  const spritetype *sp=&sprite[k]; int32_t cd,h,bot;
  if(sp->statnum==MAXSTATUS || !(sp->cstat&CSTAT_SPRITE_BLOCK) || (sp->cstat&CSTAT_SPRITE_ALIGNMENT)==CSTAT_SPRITE_ALIGNMENT_FLOOR)continue;
  cd=bg.body.radius+(sp->clipdist<<2);
  if(klabs(sp->x-x)>=cd || klabs(sp->y-y)>=cd || dist2d(sp->x-x,sp->y-y)>=cd)continue;
  h=tilesiz && sp->picnum>=0 ? tilesiz[sp->picnum].y*sp->yrepeat<<2 : 0;
  bot=sp->cstat&CSTAT_SPRITE_YCENTER ? sp->z+h/2 : sp->z;
  if(bot<=z-bg.body.height_stand || bot-h>=z-bg.body.step_up)continue;   /* over the head, or stepped over */
  for(j=0;j<np && !(pic[j]==sp->picnum && stat[j]==sp->statnum);++j);
  if(j<np)continue;   /* a player body: it moves, or goes at the first tick */
  return k;
 }
 return -1;
}
/* A settled standing point at x, y in `sect` on the ground at fz: the pose
 * after a few idle ticks; -1 when no body fits or stands there unhurt, or
 * it stands inside a blocking sprite. */
static int settle_at(int32_t x, int32_t y, int16_t sect, int32_t fz, game_bot_pose_t *out)
{
 int32_t cz,sfz,t; game_bot_pose_t p,q; game_input_t in; int crouch=0;
 if(sect<0 || sect>=numsectors || !inside(x,y,sect))return -1;
 getzsofslope(sect,x,y,&cz,&sfz);
 if(fz>sfz)fz=sfz;
 if(fz-cz<bg.body.height_crouch)return -1;
 if(fz-cz<bg.body.height_stand)crouch=1;
 p=pose_at(x,y,fz,sect,0);
 memset(&in,0,sizeof(in));
 if(crouch) { in.buttons=GAME_IN_CROUCH; p.flags|=GAME_BOT_POSE_CROUCH; }
 for(t=0;t<6;++t) {
  int rc=probe1(&p,&in,&q);
  if(rc)return -1;
  if((q.flags&GAME_BOT_POSE_DEAD) || q.damage>0)return -1;
  p=q;
 }
 if(!(p.flags&(GAME_BOT_POSE_GROUND|GAME_BOT_POSE_WATER)))return -1;
 if(blocking_sprite_at(p.x,p.y,p.z)>=0)return -1;
 *out=p;
 return 0;
}
static int settle(int32_t x, int32_t y, int16_t sect, game_bot_pose_t *out)
{
 int32_t cz,fz;
 if(sect<0 || sect>=numsectors)return -1;
 getzsofslope(sect,x,y,&cz,&fz);
 return settle_at(x,y,sect,fz,out);
}
static int32_t node_cap;
/* builder-time dedupe grid (coarse, rebuilt as nodes come) */
static int32_t *dd_head,*dd_next,dd_w,dd_h,dd_x0,dd_y0;
static int32_t dd_cell(int32_t x, int32_t y)
{
 int32_t cx=(x-dd_x0)/CELL,cy=(y-dd_y0)/CELL;
 if(cx<0)cx=0;
 if(cy<0)cy=0;
 if(cx>=dd_w)cx=dd_w-1;
 if(cy>=dd_h)cy=dd_h-1;
 return cy*dd_w+cx;
}
static int32_t dd_find(int32_t x, int32_t y, int32_t z, int16_t mover, uint8_t ms, int32_t r)
{
 int32_t cx,cy,c0=dd_cell(x-r,y-r),c1=dd_cell(x+r,y+r);
 for(cy=c0/dd_w;cy<=c1/dd_w;++cy)for(cx=c0%dd_w;cx<=c1%dd_w;++cx) {
  int32_t i;
  for(i=dd_head[cy*dd_w+cx];i>=0;i=dd_next[i]) {
   const bg_node_t *n=&bg.node[i];
   if(n->mover!=mover || (mover>=0 && n->mstate!=ms))continue;
   if(klabs(n->x-x)<=r && klabs(n->y-y)<=r && klabs(n->z-z)<=0x1000)return i;
  }
 }
 return -1;
}
static int is_door_lift(int32_t m);
static int32_t add_node(const game_bot_pose_t *p, int16_t mover, uint8_t ms, uint8_t flags)
{
 int32_t i,c,m2=p->sector>=0 && p->sector<numsectors ? bg.sector_mover[p->sector] : -1;
 bg_node_t *n;
 /* the mover of the sector the body settled in, not of the one sampled: a
  * pose pushed off a small lift onto the floor beside it stands there in
  * any state of the lift (and a body there does not ride it). Movers the
  * sampling did not set are in state 0. */
 if(!is_door_lift(m2))m2=-1;
 if(m2!=mover) { ms=0; mover=(int16_t)m2; }
 i=dd_find(p->x,p->y,p->z,mover,ms,bg.body.radius);
 if(i>=0) { bg.node[i].flags|=flags; return i; }
 if(bg.nodes>=node_cap)return -1;
 i=bg.nodes++;
 n=&bg.node[i]; memset(n,0,sizeof(*n));
 n->x=p->x; n->y=p->y; n->z=p->z; n->sector=p->sector; n->mover=mover; n->mstate=ms;
 n->flags=flags;
 if(p->flags&GAME_BOT_POSE_WATER)n->flags|=BGN_WATER;
 if(p->flags&GAME_BOT_POSE_CROUCH)n->flags|=BGN_CROUCH;
 if(p->sector>=0 && bg.sector_mover[p->sector]>=0) {
  int32_t m=bg.sector_mover[p->sector]; int k=bg.mover[m].kind;
  if(((k==GAME_BOT_MOVER_SLIDE || k==GAME_BOT_MOVER_ROTATE) && !bg.slide[m].ok) || k==GAME_BOT_MOVER_PATH)n->flags|=BGN_MOVING;
 }
 c=dd_cell(n->x,n->y); dd_next[i]=dd_head[c]; dd_head[c]=i;
 return i;
}
static int32_t try_node_at(int32_t x, int32_t y, int16_t sect, int32_t fz, int16_t mover, uint8_t ms, uint8_t flags)
{
 game_bot_pose_t p;
 if(settle_at(x,y,sect,fz,&p))return -1;
 return add_node(&p,mover,ms,flags);
}
static int32_t try_node(int32_t x, int32_t y, int16_t sect, int16_t mover, uint8_t ms, uint8_t flags)
{
 game_bot_pose_t p;
 if(settle(x,y,sect,&p))return -1;
 return add_node(&p,mover,ms,flags);
}
static void sector_box(int16_t s, int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1)
{
 int32_t w,e=sector[s].wallptr+sector[s].wallnum;
 *x0=*y0=0x7fffffff; *x1=*y1=-0x7fffffff;
 for(w=sector[s].wallptr;w<e;++w) {
  if(wall[w].x<*x0)*x0=wall[w].x;
  if(wall[w].y<*y0)*y0=wall[w].y;
  if(wall[w].x>*x1)*x1=wall[w].x;
  if(wall[w].y>*y1)*y1=wall[w].y;
 }
}
/* Standing points of one sector: a world-aligned grid, one point each side
 * of every opening, the centre if nothing else fits. */
static void sample_sector(int16_t s, int16_t mover, uint8_t ms)
{
 int32_t x0,y0,x1,y1,x,y,w,e=sector[s].wallptr+sector[s].wallnum,before=bg.nodes,r=bg.body.radius;
 if(sector[s].wallnum<3)return;
 sector_box(s,&x0,&y0,&x1,&y1);
 for(y=(y0/GRID-1)*GRID+GRID/2;y<=y1;y+=GRID)for(x=(x0/GRID-1)*GRID+GRID/2;x<=x1;x+=GRID)
  if(x>=x0 && y>=y0)(void)try_node(x,y,s,mover,ms,0);
 for(w=sector[s].wallptr;w<e;++w) {
  const walltype *a=&wall[w],*b=&wall[a->point2];
  int32_t dx=b->x-a->x,dy=b->y-a->y,len=dist2d(dx,dy),mx=(a->x+b->x)/2,my=(a->y+b->y)/2,k;
  if(a->nextsector<0 || len<r)continue;
  for(k=1;k<=2;++k) {
   int32_t off=(r+8)*k,px=mx-(int32_t)((int64_t)dy*off/len),py=my+(int32_t)((int64_t)dx*off/len);
   if(!inside(px,py,s)) { px=mx+(int32_t)((int64_t)dy*off/len); py=my-(int32_t)((int64_t)dx*off/len); }
   if(try_node(px,py,s,mover,ms,0)>=0)break;
  }
 }
 if(bg.nodes==before) {
  int64_t sx=0,sy=0;
  for(w=sector[s].wallptr;w<e;++w) { sx+=wall[w].x; sy+=wall[w].y; }
  (void)try_node((int32_t)(sx/sector[s].wallnum),(int32_t)(sy/sector[s].wallnum),s,mover,ms,0);
 }
 /* the floor sprites of the sector: a grid over each */
 for(w=0;w<build_spritepool;++w) {
  int32_t sx0,sy0,sx1,sy1;
  if(sprite[w].sectnum!=s || !floor_sprite(w,&sx0,&sy0,&sx1,&sy1))continue;
  for(y=(sy0/GRID-1)*GRID+GRID/2;y<=sy1;y+=GRID)for(x=(sx0/GRID-1)*GRID+GRID/2;x<=sx1;x+=GRID)
   if(x>=sx0 && y>=sy0)(void)try_node_at(x,y,s,sprite[w].z,mover,ms,0);
  (void)try_node_at(sprite[w].x,sprite[w].y,s,sprite[w].z,mover,ms,0);
 }
}
/* A mover with two end states the builder can set: doors, lifts, and
 * slides and rotating doors game_bot_mover_set moves. */
static int is_door_lift(int32_t m)
{
 return m>=0 && (bg.mover[m].kind==GAME_BOT_MOVER_DOOR || bg.mover[m].kind==GAME_BOT_MOVER_LIFT ||
                 ((bg.mover[m].kind==GAME_BOT_MOVER_SLIDE || bg.mover[m].kind==GAME_BOT_MOVER_ROTATE) && bg.slide[m].ok));
}
/* A switch a bot uses (a wall or sprite to USE) moves both m and p. */
static int shares_switch(int32_t m, int32_t p)
{
 const game_bot_mover_t *a=&bg.mover[m],*b=&bg.mover[p]; int i,j;
 for(i=0;i<a->ntrig && i<GAME_BOT_MOVER_TRIGGERS;++i) {
  if((a->trig_kind[i]!=GAME_BOT_TRIG_USE && a->trig_kind[i]!=GAME_BOT_TRIG_SWITCH) ||
     (a->trig_wall[i]<0 && a->trig_sprite[i]<0 && a->trig_sector[i]<0))continue;
  for(j=0;j<b->ntrig && j<GAME_BOT_MOVER_TRIGGERS;++j)
   if((b->trig_kind[j]==GAME_BOT_TRIG_USE || b->trig_kind[j]==GAME_BOT_TRIG_SWITCH) && a->trig_wall[i]==b->trig_wall[j] &&
      a->trig_sprite[i]==b->trig_sprite[j] && a->trig_sector[i]==b->trig_sector[j])return 1;
 }
 return 0;
}

/* ---- edges (builder) ---- */
typedef struct { int32_t a; bg_edge_t e; } tmp_edge_t;
static tmp_edge_t *te; static int32_t te_n,te_cap;
static void tmp_add(int32_t a, const bg_edge_t *e)
{
 if(te_n>=te_cap) {
  te_cap=te_cap ? te_cap*2 : 65536;
  te=realloc(te,(size_t)te_cap*sizeof(*te));
  if(!te)sys_error("bots: out of memory (edges)");
 }
 te[te_n].a=a; te[te_n].e=*e; ++te_n;
}
/* One probe of edge a -> b by controller `kind`; 0 kept, 1 blocked, 2 other failure. */
static int32_t probe_cap;   /* live probes: at most this many ticks (spec 8.5's 3 ms a tick) */
static int probe_run(game_bot_pose_t p, int32_t az, int32_t bi, int kind, bg_edge_t *e)
{
 const bg_node_t *b=&bg.node[bi];
 int32_t d=dist2d(b->x-p.x,b->y-p.y),tmax=3*d/(bg.vmax>0 ? bg.vmax : 1)+24+(kind==BGK_JUMP ? 30 : 0),t,dmg=0,blk=0,vx=0,vy=0;
 int32_t face=p.ang>>16&2047; int jumped=0,blocked_fail=0;
 game_bot_pose_t q; game_input_t in;
 if(p.flags&GAME_BOT_POSE_WATER)tmax+=klabs(b->z-p.z)/96+30;   /* swimming up or down takes longer */
 if(kind==BGK_LEAP)tmax+=30;
 if(b->z-p.z>bg.body.step_up)tmax+=(b->z-p.z)/1024+10;          /* the fall */
 if(probe_cap && tmax>probe_cap)tmax=probe_cap;
 if(b->mover>=0 && e->mover<0) { e->mover=b->mover; e->mstate=b->mstate; }
 for(t=0;t<tmax;++t) {
  int32_t m;
  bg_steer(&p,vx,vy,face,b->x,b->y,b->z,kind,1,blk>0,&in);
  if(in.buttons&GAME_IN_JUMP)jumped=1;
  if(probe1(&p,&in,&q))return 2;
  dmg+=q.damage;
  if((q.flags&GAME_BOT_POSE_DEAD) || dmg>BG_FALL_DAMAGE_MAX)return 2;
  if(q.flags&GAME_BOT_POSE_WATER)e->flags|=BGE_WATER;
  m=q.sector>=0 && q.sector<numsectors ? bg.sector_mover[q.sector] : -1;
  if(m>=0) {
   if(is_door_lift(m) && e->mover<0) { e->mover=(int16_t)m; e->mstate=(uint8_t)(bg_mover_state(m)>0); }
   else if(!is_door_lift(m) && bg.mover[m].kind!=GAME_BOT_MOVER_TELEPORT)e->flags|=BGE_MOVING;
  }
  if(q.flags&GAME_BOT_POSE_BLOCKED) { if(++blk>=(kind==BGK_JUMP || kind==BGK_LEAP || jumped ? 12 : 5)) { blocked_fail=1; break; } }
  else blk=0;
  vx=(int32_t)(((int64_t)(q.x-p.x))<<16); vy=(int32_t)(((int64_t)(q.y-p.y))<<16);
  p=q;
  if((p.flags&(GAME_BOT_POSE_GROUND|GAME_BOT_POSE_WATER)) && klabs(p.x-b->x)<=bg.body.radius && klabs(p.y-b->y)<=bg.body.radius &&
     dist2d(p.x-b->x,p.y-b->y)<=bg.body.radius && klabs(p.z-b->z)<=bg.body.step_up+256) {
   e->to=bi; e->ticks=(uint16_t)(t+1); e->kind=(uint8_t)kind; e->damage=(uint8_t)dmg;
   if(jumped)e->flags|=BGE_JUMP;
   if(kind==BGK_CROUCH)e->flags|=BGE_CROUCH;
   if(dmg)e->flags|=BGE_HAZARD;
   if(b->z-az>bg.body.step_up)e->flags|=BGE_DROP;
   return 0;
  }
 }
 return blocked_fail ? 1 : 2;
}
static int probe_edge(int32_t ai, int32_t bi, int kind, bg_edge_t *e)
{
 const bg_node_t *a=&bg.node[ai],*b=&bg.node[bi];
 game_bot_pose_t p=pose_at(a->x,a->y,a->z,a->sector,getangle(b->x-a->x,b->y-a->y));
 memset(e,0,sizeof(*e)); e->mover=-1;
 if(a->flags&BGN_CROUCH)p.flags|=GAME_BOT_POSE_CROUCH;
 if(a->flags&BGN_WATER)p.flags=GAME_BOT_POSE_WATER;
 if(a->mover>=0) { e->mover=a->mover; e->mstate=a->mstate; }
 return probe_run(p,a->z,bi,kind,e);
}
int bg_probe_live(int32_t x, int32_t y, int32_t z, int16_t sector, int32_t to, int kind)
{
 bg_edge_t e; game_bot_pose_t p; int ok;
 if(to<0 || sector<0)return 0;
 p=pose_at(x,y,z,sector,getangle(bg.node[to].x-x,bg.node[to].y-y));
 memset(&e,0,sizeof(e)); e.mover=-1;
 probe_cap=40;
 ok=probe_run(p,z,to,kind,&e)==0;
 probe_cap=0;
 return ok;
}
static int edge_try(int32_t ai, int32_t bi, bg_edge_t *e)
{
 const bg_node_t *a=&bg.node[ai],*b=&bg.node[bi];
 int32_t rise=a->z-b->z; int r;
 if((a->flags|b->flags)&BGN_CROUCH)return probe_edge(ai,bi,BGK_CROUCH,e)==0;
 r=probe_edge(ai,bi,BGK_RUN,e);
 if(!r)return 1;
 if(rise<=bg.body.jump_up+bg.body.step_up && (r==1 || rise>bg.body.step_up/2) && probe_edge(ai,bi,BGK_JUMP,e)==0)return 1;
 if(r==1 && probe_edge(ai,bi,BGK_CROUCH,e)==0)return 1;
 return 0;
}
/* movers in state 1 with the one probed (shares_switch), NULL none */
static const uint8_t *with_m;
/* nodes active in the world with mover `m` in state `ms` (all others in 0,
 * but those with_m marks in ms too) */
static int node_live(const bg_node_t *n, int32_t m, int ms)
{
 if(n->mover<0)return 1;
 if(n->mover==m || (with_m && with_m[n->mover]))return n->mstate==ms;
 return n->mstate==0;
}
typedef struct { int32_t n, d; } cand_t;
static int cand_cmp(const void *x, const void *y)
{
 const cand_t *a=x,*b=y;
 return a->d!=b->d ? (a->d<b->d ? -1 : 1) : (a->n<b->n ? -1 : a->n>b->n);
}
static int32_t box_m[4]; static int box_on;
static int in_box(const bg_node_t *n)
{ return !box_on || (n->x>=box_m[0] && n->x<=box_m[2] && n->y>=box_m[1] && n->y<=box_m[3]); }
static int have_edge(int32_t a, int32_t b)
{
 int32_t i;
 for(i=te_n-1;i>=0 && i>=te_n-4096;--i)if(te[i].a==a && te[i].e.to==b)return 1;
 return 0;
}
static void probe_from(int32_t ai, int32_t m, int ms)
{
 const bg_node_t *a=&bg.node[ai]; cand_t c[256]; int32_t nc=0,cx,cy,c0,c1,i,k,taken=0,ok[PICK],nok=0;
 c0=dd_cell(a->x-REACH,a->y-REACH); c1=dd_cell(a->x+REACH,a->y+REACH);
 for(cy=c0/dd_w;cy<=c1/dd_w;++cy)for(cx=c0%dd_w;cx<=c1%dd_w;++cx)for(i=dd_head[cy*dd_w+cx];i>=0;i=dd_next[i]) {
  const bg_node_t *b=&bg.node[i]; int32_t d,rise;
  if(i==ai || !node_live(b,m,ms))continue;
  if(m>=0 && !in_box(a) && !in_box(b))continue;
  if(a->mover>=0 && a->mover==b->mover && a->mstate!=b->mstate)continue;
  d=dist2d(b->x-a->x,b->y-a->y);
  rise=a->z-b->z;
  /* from water a body swims up as far as the water goes */
  if(d>REACH || (rise>bg.body.jump_up+bg.body.step_up+512 && !((a->flags&BGN_WATER) && rise<=DROP_MAX)) || -rise>DROP_MAX)continue;
  if(nc<256) { c[nc].n=i; c[nc].d=d; ++nc; }
 }
 qsort(c,(size_t)nc,sizeof(*c),cand_cmp);
 for(k=0;k<nc && taken<PICK;++k) {
  const bg_node_t *b=&bg.node[c[k].n]; bg_edge_t e; int32_t ang=getangle(b->x-a->x,b->y-a->y),j,redundant=0;
  /* a point beyond one already reached in about the same direction on
   * the same floor is reached through it */
  for(j=0;j<nok && !redundant;++j) {
   const bg_node_t *o=&bg.node[ok[j]];
   if(klabs(((getangle(o->x-a->x,o->y-a->y)-ang+1024)&2047)-1024)<=128 && klabs(o->z-b->z)<=bg.body.step_up/2)redundant=1;
  }
  if(redundant)continue;
  /* a sight line at half a crouch, or from the eye (a drop off a ledge
   * whose lip hides the floor below) */
  if(!cansee(a->x,a->y,a->z-bg.body.height_crouch/2,a->sector,b->x,b->y,b->z-bg.body.height_crouch/2,b->sector) &&
     !cansee(a->x,a->y,a->z-bg.body.eye_stand,a->sector,b->x,b->y,b->z-bg.body.height_crouch/2,b->sector))continue;
  if(m>=0 && have_edge(ai,c[k].n))continue;
  ++taken;
  if(edge_try(ai,c[k].n,&e)) {
   if(m>=0 && e.mover<0) { e.mover=(int16_t)m; e.mstate=(uint8_t)ms; }
   tmp_add(ai,&e);
   ok[nok++]=c[k].n;
  }
 }
}
static int te_cmp(const void *x, const void *y)
{
 const tmp_edge_t *a=x,*b=y;
 if(a->a!=b->a)return a->a<b->a ? -1 : 1;
 if(a->e.to!=b->e.to)return a->e.to<b->e.to ? -1 : 1;
 if(a->e.mover!=b->e.mover)return a->e.mover<b->e.mover ? -1 : 1;  /* -1 (none) first */
 return a->e.ticks<b->e.ticks ? -1 : a->e.ticks>b->e.ticks;
}
static void finish_edges(void)
{
 int32_t i,n=0;
 qsort(te,(size_t)te_n,sizeof(*te),te_cmp);
 free(bg.edge);
 bg.edge=malloc((size_t)(te_n ? te_n : 1)*sizeof(bg_edge_t));
 if(!bg.edge)sys_error("bots: out of memory (edges)");
 for(i=0;i<bg.nodes;++i) { bg.node[i].nedge=0; bg.node[i].edge0=0; }
 for(i=0;i<te_n;++i) {
  /* one edge per pair: the unconditional one if any, else the cheapest */
  if(i && te[i].a==te[i-1].a && te[i].e.to==te[i-1].e.to)continue;
  if(!bg.node[te[i].a].nedge)bg.node[te[i].a].edge0=(uint32_t)n;
  if(bg.node[te[i].a].nedge<0xffff) { ++bg.node[te[i].a].nedge; bg.edge[n++]=te[i].e; }
 }
 bg.edges=n;
}
static int seg_cross(int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t cx, int64_t cy, int64_t dx, int64_t dy, int64_t *t_num, int64_t *t_den);
/* Edges through sliding, rotating and path sectors in any state: pairs of
 * points on the same floor whose straight line crosses the sector, the
 * nearest four per point, where no probed edge exists. */
static void cross_edges(void)
{
 int32_t m,*list=malloc(4096*sizeof(int32_t)),i,sorted;
 if(!list)sys_error("bots: out of memory");
 qsort(te,(size_t)te_n,sizeof(*te),te_cmp);
 sorted=te_n;   /* the probed edges; cross edges are appended after them */
 for(m=0;m<bg.movers;++m) {
  const game_bot_mover_t *v=&bg.mover[m]; int32_t x0,y0,x1,y1,n=0,a,b,s=v->sector;
  if((v->kind!=GAME_BOT_MOVER_SLIDE && v->kind!=GAME_BOT_MOVER_ROTATE && v->kind!=GAME_BOT_MOVER_PATH) || s<0 || is_door_lift(m))continue;
  sector_box((int16_t)s,&x0,&y0,&x1,&y1);
  for(i=0;i<bg.nodes && n<4096;++i) {
   const bg_node_t *nd=&bg.node[i];
   if(nd->mover>=0 && nd->mstate)continue;
   if(nd->x>=x0-REACH && nd->x<=x1+REACH && nd->y>=y0-REACH && nd->y<=y1+REACH)list[n++]=i;
  }
  for(a=0;a<n;++a) {
   cand_t c[64]; int32_t nc=0,k,lo=0,hi=sorted;
   const bg_node_t *na=&bg.node[list[a]];
   while(lo<hi) { int32_t mid=(lo+hi)/2; if(te[mid].a<list[a])lo=mid+1; else hi=mid; }
   for(b=0;b<n;++b) {
    const bg_node_t *nb=&bg.node[list[b]]; int32_t d=dist2d(nb->x-na->x,nb->y-na->y),w,e,crosses=0,j;
    /* not probed: no more rise than a standing jump makes */
    if(a==b || d>REACH || na->z-nb->z>bg.body.jump_up || nb->z-na->z>bg.body.fall_safe)continue;
    e=sector[s].wallptr+sector[s].wallnum;
    for(w=sector[s].wallptr;w<e && !crosses;++w) {
     int64_t tn,td; const walltype *p=&wall[w],*q=&wall[p->point2];
     if(seg_cross(na->x,na->y,nb->x,nb->y,p->x,p->y,q->x,q->y,&tn,&td))crosses=1;
    }
    if(!crosses && !inside(na->x,na->y,(int16_t)s) && !inside(nb->x,nb->y,(int16_t)s))continue;
    for(j=lo;j<sorted && te[j].a==list[a];++j)if(te[j].e.to==list[b])break;
    if(j<sorted && te[j].a==list[a])continue;
    if(nc<64) { c[nc].n=list[b]; c[nc].d=d; ++nc; }
   }
   qsort(c,(size_t)nc,sizeof(*c),cand_cmp);
   for(k=0;k<nc && k<4;++k) {
    bg_edge_t ed; memset(&ed,0,sizeof(ed));
    ed.to=c[k].n; ed.kind=BGK_CROSS; ed.flags=BGE_MOVING; ed.mover=(int16_t)m; ed.mstate=1;
    if(na->z-bg.node[c[k].n].z>bg.body.step_up)ed.flags|=BGE_JUMP;
    if(bg.node[c[k].n].z-na->z>bg.body.step_up)ed.flags|=BGE_DROP;
    ed.ticks=(uint16_t)(c[k].d*3/(2*(bg.vmax>0 ? bg.vmax : 1))+8);
    tmp_add(list[a],&ed);
   }
  }
 }
 free(list);
}
/* water nodes: ticks to air, by reverse edges from every dry node */
static void water_air(void)
{
 int32_t *dist=malloc((size_t)bg.nodes*sizeof(int32_t)),i,changed=1,pass;
 if(!dist)sys_error("bots: out of memory");
 for(i=0;i<bg.nodes;++i)dist[i]=bg.node[i].flags&BGN_WATER ? 0x3fffffff : 0;
 for(pass=0;changed && pass<64;++pass) {
  changed=0;
  for(i=0;i<bg.nodes;++i) {
   uint32_t k;
   if(!(bg.node[i].flags&BGN_WATER))continue;
   for(k=0;k<bg.node[i].nedge;++k) {
    const bg_edge_t *e=&bg.edge[bg.node[i].edge0+k];
    if(dist[e->to]+e->ticks<dist[i]) { dist[i]=dist[e->to]+e->ticks; changed=1; }
   }
  }
 }
 for(i=0;i<bg.nodes;++i)bg.node[i].air=bg.node[i].flags&BGN_WATER ? dist[i] : 0;
 free(dist);
}
/* Water whose surface is a linked sector elsewhere: from a water node on
 * a coarse grid, swim straight up; when the body comes out far away in
 * one tick (the link), a SWIM edge to the node nearest where it came out. */
static void swim_exits(void)
{
 int32_t i,n0=bg.nodes,done[1024],nd=0;
 for(i=0;i<n0;++i) {
  const bg_node_t *a=&bg.node[i]; game_bot_pose_t p,q; game_input_t in; int32_t t,k,best=-1,bd=2049; int linked=0;
  if(!(a->flags&BGN_WATER) || a->mover>=0)continue;
  for(k=0;k<nd;++k)if(bg.node[done[k]].sector==a->sector && dist2d(bg.node[done[k]].x-a->x,bg.node[done[k]].y-a->y)<1024)break;
  if(k<nd || nd>=1024)continue;
  done[nd++]=i;
  p=pose_at(a->x,a->y,a->z,a->sector,0); p.flags=GAME_BOT_POSE_WATER;
  memset(&in,0,sizeof(in)); in.buttons=GAME_IN_JUMP;
  for(t=0;t<150;++t) {
   if(probe1(&p,&in,&q) || (q.flags&GAME_BOT_POSE_DEAD))break;
   if(dist2d(q.x-p.x,q.y-p.y)>1024) { linked=1; break; }
   p=q;
  }
  if(!linked || q.sector<0)continue;
  {
   int32_t cx,cy,c0=dd_cell(q.x-2048,q.y-2048),c1=dd_cell(q.x+2048,q.y+2048);
   for(cy=c0/dd_w;cy<=c1/dd_w;++cy)for(cx=c0%dd_w;cx<=c1%dd_w;++cx)for(k=dd_head[cy*dd_w+cx];k>=0;k=dd_next[k]) {
    const bg_node_t *b=&bg.node[k]; int32_t d=dist2d(b->x-q.x,b->y-q.y);
    if(b->mover>=0 || (b->flags&BGN_WATER) || klabs(b->z-q.z)>0x4000)continue;
    if(d<bd && cansee(q.x,q.y,b->z-bg.body.height_crouch/2,q.sector,b->x,b->y,b->z-bg.body.height_crouch/2,b->sector)) { bd=d; best=k; }
   }
  }
  if(best>=0) {
   bg_edge_t e; memset(&e,0,sizeof(e));
   e.to=best; e.ticks=(uint16_t)(t+1+bd/(bg.vmax>0 ? bg.vmax : 1)); e.kind=BGK_SWIM; e.flags=BGE_WATER; e.mover=-1;
   tmp_add(i,&e);
  }
 }
}
/* Water entered through a floor linked to it elsewhere (a pool whose
 * surface is a sector's floor): from points of every sector, away from
 * its walls and where no body stands, a body left to sink for 3 s
 * (CROUCH) that comes out in water far away marks a dive point. The point
 * becomes a water node with a DIVE edge to the water node nearest where
 * the body came out, and the dry nodes that see it get a run edge to it. */
static void dive_entries(void)
{
 int32_t s,n0=bg.nodes,found=0,r=bg.body.radius;
 for(s=0;s<numsectors;++s) {
  int32_t x0,y0,x1,y1,x,y;
  if(sector[s].wallnum<3 || bg.sector_mover[s]>=0)continue;
  sector_box((int16_t)s,&x0,&y0,&x1,&y1);
  for(y=(y0/GRID-1)*GRID+GRID/2;y<=y1;y+=GRID*2)for(x=(x0/GRID-1)*GRID+GRID/2;x<=x1;x+=GRID*2) {
   int32_t t,w,e=sector[s].wallptr+sector[s].wallnum,near=0,fz,cx,cy,c0,c1,k,best=-1,bd=2049,p;
   game_bot_pose_t a,q; int wet=0;
   if(x<x0 || y<y0 || !inside(x,y,(int16_t)s))continue;
   for(w=sector[s].wallptr;w<e && !near;++w) {
    const walltype *pw=&wall[w],*qw=&wall[pw->point2]; int64_t dx=qw->x-pw->x,dy=qw->y-pw->y,l2=dx*dx+dy*dy,tt;
    tt=l2 ? ((int64_t)(x-pw->x)*dx+(int64_t)(y-pw->y)*dy)*1024/l2 : 0;
    if(tt<0)tt=0;
    if(tt>1024)tt=1024;
    if(dist2d((int32_t)(x-pw->x-dx*tt/1024),(int32_t)(y-pw->y-dy*tt/1024))<r*2)near=1;
   }
   if(near || dd_find(x,y,getflorzofslope((int16_t)s,x,y),-1,0,GRID/2)>=0)continue;
   fz=getflorzofslope((int16_t)s,x,y);
   a=pose_at(x,y,fz,(int16_t)s,0); q=a;
   /* one probe of the whole sink: a pose under a water surface does not
    * start a probe, so tick by tick would stop at the surface */
   {
    static game_input_t sink[60]; game_bot_pose_t o;
    for(t=0;t<60;++t) { memset(&sink[t],0,sizeof(sink[t])); sink[t].buttons=GAME_IN_CROUCH; }
    ++bg.probes; bg.probe_ticks+=60;
    if(!game_bot_probe(&a,sink,60,&o) && !(o.flags&GAME_BOT_POSE_DEAD) && !o.damage && dist2d(o.x-a.x,o.y-a.y)>1024) {
     wet=(o.flags&GAME_BOT_POSE_WATER)!=0; q=o;
    }
   }
   if(!wet)continue;
   c0=dd_cell(q.x-2048,q.y-2048); c1=dd_cell(q.x+2048,q.y+2048);
   for(cy=c0/dd_w;cy<=c1/dd_w;++cy)for(cx=c0%dd_w;cx<=c1%dd_w;++cx)for(k=dd_head[cy*dd_w+cx];k>=0;k=dd_next[k]) {
    const bg_node_t *b=&bg.node[k]; int32_t d=dist2d(b->x-q.x,b->y-q.y);
    if(k<n0 && b->mover<0 && (b->flags&BGN_WATER) && d<bd) { bd=d; best=k; }
   }
   if(best<0)continue;
   a.flags=GAME_BOT_POSE_WATER;   /* a body anywhere above it is there */
   p=add_node(&a,-1,0,0);
   if(p<0)break;
   {
    bg_edge_t ed; memset(&ed,0,sizeof(ed));
    ed.to=best; ed.ticks=(uint16_t)(t+1+bd/(bg.vmax>0 ? bg.vmax : 1)+15); ed.kind=BGK_DIVE; ed.flags=BGE_WATER; ed.mover=-1;
    tmp_add(p,&ed); ++found;
   }
   /* in: from the dry points around that see it, a straight run */
   c0=dd_cell(x-REACH,y-REACH); c1=dd_cell(x+REACH,y+REACH);
   for(cy=c0/dd_w;cy<=c1/dd_w;++cy)for(cx=c0%dd_w;cx<=c1%dd_w;++cx)for(k=dd_head[cy*dd_w+cx];k>=0;k=dd_next[k]) {
    const bg_node_t *b=&bg.node[k]; int32_t d=dist2d(b->x-x,b->y-y); bg_edge_t ed;
    if(k==p || k>=n0 || b->mover>=0 || (b->flags&(BGN_WATER|BGN_CROUCH)) || d>REACH || klabs(b->z-fz)>bg.body.step_up ||
       !cansee(b->x,b->y,b->z-bg.body.height_crouch/2,b->sector,x,y,fz-bg.body.height_crouch/2,(int16_t)s))continue;
    memset(&ed,0,sizeof(ed));
    ed.to=p; ed.ticks=(uint16_t)(d*3/(2*(bg.vmax>0 ? bg.vmax : 1))+4); ed.kind=BGK_RUN; ed.flags=BGE_WATER; ed.mover=-1;
    tmp_add(k,&ed);
   }
  }
 }
 log_printf("bots: dive points %ld\n",(long)found);
}
/* Distance from node a to the nearest opening of its sector whose floor
 * lies more than a step below it (a drop); 0x7fffffff none. */
static int32_t near_drop(const bg_node_t *a)
{
 int32_t w,e,best=0x7fffffff;
 if(a->sector<0)return best;
 e=sector[a->sector].wallptr+sector[a->sector].wallnum;
 for(w=sector[a->sector].wallptr;w<e;++w) {
  const walltype *p=&wall[w],*q=&wall[p->point2]; int64_t dx=q->x-p->x,dy=q->y-p->y,l2=dx*dx+dy*dy,t,cx,cy; int32_t d;
  if(p->nextsector<0 || getflorzofslope(p->nextsector,(p->x+q->x)/2,(p->y+q->y)/2)-a->z<=bg.body.step_up)continue;
  t=l2 ? ((int64_t)(a->x-p->x)*dx+(int64_t)(a->y-p->y)*dy)*1024/l2 : 0;
  if(t<0)t=0;
  if(t>1024)t=1024;
  cx=p->x+dx*t/1024; cy=p->y+dy*t/1024;
  d=dist2d((int32_t)(a->x-cx),(int32_t)(a->y-cy));
  if(d<best)best=d;
 }
 return best;
}
/* From node a along angle `ang`: over a gap (a floor more than a step
 * below) to the first floor that rises again by more than a step, within
 * a jump's height above a and a safe fall below; the landing point a body
 * further in. 0 when the ray meets a wall, a low ceiling or no landing. */
static int leap_ray(const bg_node_t *a, int32_t ang, int32_t *lx, int32_t *ly, int32_t *lz, int16_t *ls)
{
 int32_t t,dx=cosa(ang),dy=sina(ang),prev=a->z; int16_t s=a->sector; int gap=0;
 for(t=128;t<=LEAP_MAX;t+=128) {
  int32_t x=a->x+(int32_t)((int64_t)dx*t>>14),y=a->y+(int32_t)((int64_t)dy*t>>14),cz,fz;
  updatesector(x,y,&s);
  if(s<0)return 0;
  getzsofslope(s,x,y,&cz,&fz);
  if(cz>a->z-bg.body.height_stand || fz-cz<bg.body.height_stand)return 0;   /* a wall or low ceiling across */
  if(a->z-fz>bg.body.jump_up)return 0;                                         /* a wall too high */
  if(!gap) {
   if(fz-prev>bg.body.step_up)gap=1;
   else if(prev-fz>bg.body.step_up)return 0;   /* up before any gap: walking */
  } else if(prev-fz>bg.body.step_up && fz-a->z<=bg.body.fall_safe) {
   x+=(int32_t)((int64_t)dx*bg.body.radius*2>>14); y+=(int32_t)((int64_t)dy*bg.body.radius*2>>14);
   updatesector(x,y,&s);
   if(s<0)return 0;
   *lx=x; *ly=y; *lz=getflorzofslope(s,x,y); *ls=s;
   return 1;
  }
  prev=fz;
 }
 return 0;
}
/* Running jumps over gaps (spec 3.2's run-jump), with every mover at its
 * start: from each node near a drop, a ray each 1/16 turn; where one
 * lands, a probe of the leap controller to the node nearest there. */
static void leap_edges(void)
{
 int32_t i,n0=bg.nodes,found=0,tried=0;
 for(i=0;i<n0;++i) {
  const bg_node_t *a=&bg.node[i]; int32_t k,got[16],ngot=0;
  if(!node_live(a,-1,0) || (a->flags&(BGN_WATER|BGN_CROUCH)) || near_drop(a)>LEAP_NEAR)continue;
  for(k=0;k<16;++k) {
   int32_t lx,ly,lz,best=-1,bd=513,cx,cy,c0,c1,j,g; int16_t ls; bg_edge_t e;
   if(!leap_ray(a,k*128,&lx,&ly,&lz,&ls))continue;
   c0=dd_cell(lx-512,ly-512); c1=dd_cell(lx+512,ly+512);
   for(cy=c0/dd_w;cy<=c1/dd_w;++cy)for(cx=c0%dd_w;cx<=c1%dd_w;++cx)for(j=dd_head[cy*dd_w+cx];j>=0;j=dd_next[j]) {
    const bg_node_t *b=&bg.node[j]; int32_t d=dist2d(b->x-lx,b->y-ly);
    if(d<bd && b->sector==ls && klabs(b->z-lz)<=1024 && node_live(b,-1,0) && !(b->flags&(BGN_WATER|BGN_CROUCH))) { bd=d; best=j; }
   }
   if(best<0)continue;
   for(g=0;g<ngot && got[g]!=best;++g);
   if(g<ngot)continue;
   got[ngot++]=best; ++tried;
   if(probe_edge(i,best,BGK_LEAP,&e)==0) { tmp_add(i,&e); ++found; }
  }
 }
 log_printf("bots: leaps %ld of %ld tried\n",(long)found,(long)tried);
}
/* the spatial grid of the final nodes */
static void grid_build(void)
{
 int32_t i,x0=0x7fffffff,y0=0x7fffffff,x1=-0x7fffffff,y1=-0x7fffffff,n;
 free(bg.cell0); free(bg.cell_node);
 for(i=0;i<bg.nodes;++i) {
  if(bg.node[i].x<x0)x0=bg.node[i].x;
  if(bg.node[i].y<y0)y0=bg.node[i].y;
  if(bg.node[i].x>x1)x1=bg.node[i].x;
  if(bg.node[i].y>y1)y1=bg.node[i].y;
 }
 if(!bg.nodes) { x0=y0=x1=y1=0; }
 bg.gx0=x0; bg.gy0=y0; bg.gw=(x1-x0)/CELL+1; bg.gh=(y1-y0)/CELL+1;
 n=bg.gw*bg.gh;
 bg.cell0=calloc((size_t)n+1,sizeof(int32_t)); bg.cell_node=malloc((size_t)(bg.nodes ? bg.nodes : 1)*sizeof(int32_t));
 if(!bg.cell0 || !bg.cell_node)sys_error("bots: out of memory (grid)");
 for(i=0;i<bg.nodes;++i)++bg.cell0[((bg.node[i].y-y0)/CELL)*bg.gw+(bg.node[i].x-x0)/CELL+1];
 for(i=0;i<n;++i)bg.cell0[i+1]+=bg.cell0[i];
 {
  int32_t *fill=malloc((size_t)n*sizeof(int32_t));
  if(!fill)sys_error("bots: out of memory (grid)");
  memcpy(fill,bg.cell0,(size_t)n*sizeof(int32_t));
  for(i=0;i<bg.nodes;++i)bg.cell_node[fill[((bg.node[i].y-y0)/CELL)*bg.gw+(bg.node[i].x-x0)/CELL]++]=i;
  free(fill);
 }
}

/* ---- movers at run time ---- */
int bg_mover_state(int32_t m)
{
 const game_bot_mover_t *v; const sectortype *s;
 if(m<0 || m>=bg.movers)return 0;
 v=&bg.mover[m];
 if(v->sector<0 || v->sector>=numsectors)return 0;
 s=&sector[v->sector];
 if(v->kind==GAME_BOT_MOVER_SLIDE || v->kind==GAME_BOT_MOVER_ROTATE) {
  const walltype *w; int k;
  if(!bg.slide[m].ok)return 0;
  w=&wall[bg.slide[m].wall];
  for(k=0;k<2;++k)if(klabs(w->x-bg.slide[m].x[k])<=64 && klabs(w->y-bg.slide[m].y[k])<=64)return k;
  return -1;
 }
 if(klabs(s->floorz-v->floorz[0])<=512 && klabs(s->ceilingz-v->ceilingz[0])<=512)return 0;
 if(klabs(s->floorz-v->floorz[1])<=512 && klabs(s->ceilingz-v->ceilingz[1])<=512)return 1;
 return -1;
}
void bg_mover_shift(int32_t m, int st, int32_t *dx, int32_t *dy)
{
 *dx=*dy=0;
 if(m<0 || m>=bg.movers || bg.mover[m].kind!=GAME_BOT_MOVER_SLIDE || !bg.slide[m].ok || bg.mover[m].sector<0 || st<0 || st>1)return;
 *dx=wall[bg.slide[m].wall].x-bg.slide[m].x[st];
 *dy=wall[bg.slide[m].wall].y-bg.slide[m].y[st];
}
static int usable_trigger(int k) { return k==GAME_BOT_TRIG_ENTER || k==GAME_BOT_TRIG_USE || k==GAME_BOT_TRIG_SWITCH; }
static int trigger_at(const game_bot_mover_t *v, int i, int32_t *px, int32_t *py, int16_t *ps, int *use);
int bg_mover_stays(int32_t m)
{
 return m>=0 && m<bg.movers && (bg.mover[m].kind==GAME_BOT_MOVER_SLIDE || bg.mover[m].kind==GAME_BOT_MOVER_ROTATE) && !bg.slide[m].ok;
}
/* Mover m can be brought to state ms by a bot (or comes back by itself). */
static int openable(int32_t m, int ms)
{
 const game_bot_mover_t *v=&bg.mover[m]; int i;
 if(ms==0 && v->return_ticks>0)return 1;
 if(v->trigger==GAME_BOT_TRIG_TIMED || v->trigger==GAME_BOT_TRIG_START)return 1;   /* moves by itself */
 if(usable_trigger(v->trigger))return 1;
 if(bg.mover_shut && bg.mover_shut[m])return 0;   /* no switch of it a body gets to from the starts */
 if(ms==1 && bg.mover_late && bg.mover_late[m])return 0;   /* back before a body from its switch gets there */
 for(i=0;i<v->ntrig && i<GAME_BOT_MOVER_TRIGGERS;++i) {
  int32_t px,py; int16_t ps; int use;
  if(trigger_at(v,i,&px,&py,&ps,&use))return 1;
 }
 return 0;
}
int32_t bg_edge_cost(const bg_edge_t *e, int *open)
{
 /* moving ground: a probed way (a bridge) costs a second more, a CROSS more below */
 int32_t c=e->ticks+e->damage*30+(e->flags&BGE_MOVING ? 30 : 0)+(e->flags&BGE_JUMP ? 4 : 0);
 *open=0;
 if(e->kind==BGK_CROSS) {
  if(bg_mover_stays(e->mover))return c;   /* turns or slides by nothing: ground that stays */
  return openable(e->mover,1) ? c+bg.mover[e->mover].travel_ticks*2+60 : -1;
 }
 if(e->kind==BGK_RIDE) {
  if(!openable(e->mover,!e->mstate))return -1;   /* nothing a bot does moves it off this end */
  c+=bg.mover[e->mover].travel_ticks+15;
 }
 else if(e->mover>=0) {
  int st=bg_mover_state(e->mover);
  if(st!=e->mstate) {
   if(!openable(e->mover,e->mstate))return -1;
   *open=1;
   c+=bg.mover[e->mover].travel_ticks*2+30;
   if(!usable_trigger(bg.mover[e->mover].trigger))c+=120;
  }
 }
 return c;
}
const bg_edge_t *bg_edge_between(int32_t a, int32_t b)
{
 uint32_t k;
 if(a<0 || b<0)return NULL;
 for(k=0;k<bg.node[a].nedge;++k)if(bg.edge[bg.node[a].edge0+k].to==b)return &bg.edge[bg.node[a].edge0+k];
 return NULL;
}
/* Switch i of mover v: where a body stands to operate it, 0 when none (a
 * sprite switch above a standing eye's USE reach over the floor under it,
 * or under that floor, is shot, not used: BB2's lift switch 76). */
static int trigger_at(const game_bot_mover_t *v, int i, int32_t *px, int32_t *py, int16_t *ps, int *use)
{
 *use=1;
 if(!usable_trigger(v->trig_kind[i]))return 0;
 if(v->trig_wall[i]>=0 && v->trig_wall[i]<numwalls) {
  const walltype *a=&wall[v->trig_wall[i]];
  *px=(a->x+wall[a->point2].x)/2; *py=(a->y+wall[a->point2].y)/2; *ps=(int16_t)sectorofwall(v->trig_wall[i]);
 } else if(v->trig_sprite[i]>=0 && v->trig_sprite[i]<build_spritepool && sprite[v->trig_sprite[i]].statnum!=MAXSTATUS) {
  const spritetype *sp=&sprite[v->trig_sprite[i]]; int32_t fz;
  if(sp->sectnum<0 || sp->sectnum>=numsectors)return 0;
  fz=getflorzofslope(sp->sectnum,sp->x,sp->y);
  if(sp->z>fz || fz-sp->z>bg.body.eye_stand+bg.body.use_reach*16)return 0;   /* z: 16 per x, y unit */
  *px=sp->x; *py=sp->y; *ps=sp->sectnum;
 } else if(v->trig_sector[i]>=0 && v->trig_sector[i]<numsectors) {
  int64_t sx=0,sy=0; int32_t w,e; int16_t s=v->trig_sector[i];
  e=sector[s].wallptr+sector[s].wallnum;
  for(w=sector[s].wallptr;w<e;++w) { sx+=wall[w].x; sy+=wall[w].y; }
  *px=(int32_t)(sx/(sector[s].wallnum ? sector[s].wallnum : 1)); *py=(int32_t)(sy/(sector[s].wallnum ? sector[s].wallnum : 1)); *ps=s;
  *use=v->trig_kind[i]!=GAME_BOT_TRIG_ENTER;
 } else return 0;
 return 1;
}
/* Where a body operates mover m, seen from (x,y): the point to go to and
 * what to aim USE at, by its rank-th nearest switch (each place once); 0
 * when only waiting helps, or no switch of that rank. */
int bg_trigger_point(int32_t m, int32_t x, int32_t y, int rank, bg_trigger_t *out)
{
 const game_bot_mover_t *v=&bg.mover[m]; int i,k,n=0,best=-1; int32_t bd=0x7fffffff;
 int32_t px[GAME_BOT_MOVER_TRIGGERS],py[GAME_BOT_MOVER_TRIGGERS],dist[GAME_BOT_MOVER_TRIGGERS];
 int16_t ps[GAME_BOT_MOVER_TRIGGERS]; uint8_t use[GAME_BOT_MOVER_TRIGGERS],taken[GAME_BOT_MOVER_TRIGGERS];
 memset(out,0,sizeof(*out)); out->sector=-1;
 if(v->trigger==GAME_BOT_TRIG_USE || v->trigger==GAME_BOT_TRIG_ENTER) {
  /* the mover's own sector: its nearest wall */
  int32_t w,e=sector[v->sector].wallptr+sector[v->sector].wallnum;
  if(rank)return 0;
  for(w=sector[v->sector].wallptr;w<e;++w) {
   int32_t mx=(wall[w].x+wall[wall[w].point2].x)/2,my=(wall[w].y+wall[wall[w].point2].y)/2,d=dist2d(mx-x,my-y);
   if(d<bd) { bd=d; out->x=mx; out->y=my; }
  }
  out->sector=v->sector; out->use=v->trigger==GAME_BOT_TRIG_USE; out->here=1;
  return 1;
 }
 for(i=0;i<v->ntrig && i<GAME_BOT_MOVER_TRIGGERS;++i) {
  int u;
  if(!trigger_at(v,i,&px[n],&py[n],&ps[n],&u))continue;
  for(k=0;k<n && (px[k]!=px[n] || py[k]!=py[n]);++k);
  if(k<n)continue;   /* one switch listed again (another kind) */
  dist[n]=dist2d(px[n]-x,py[n]-y); use[n]=(uint8_t)u; taken[n]=0; ++n;
 }
 if(rank>=n)return 0;
 for(i=0;i<=rank;++i) {
  for(best=-1,bd=0x7fffffff,k=0;k<n;++k)if(!taken[k] && dist[k]<bd) { bd=dist[k]; best=k; }
  if(best<0)return 0;
  taken[best]=1;
 }
 out->x=px[best]; out->y=py[best]; out->sector=ps[best]; out->use=use[best];
 out->here=0;
 return 1;
}

/* ---- straight lines ---- */
static int seg_cross(int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t cx, int64_t cy, int64_t dx, int64_t dy, int64_t *t_num, int64_t *t_den)
{
 int64_t rx=bx-ax,ry=by-ay,sx=dx-cx,sy=dy-cy,den=rx*sy-ry*sx,tn,un;
 if(!den)return 0;
 tn=(cx-ax)*sy-(cy-ay)*sx; un=(cx-ax)*ry-(cy-ay)*rx;
 if(den<0) { den=-den; tn=-tn; un=-un; }
 if(tn<=0 || tn>den || un<0 || un>den)return 0;
 *t_num=tn; *t_den=den;
 return 1;
}
/* The sectors a straight line crosses (16 at most kept), for the corner check. */
typedef struct { int16_t s[16]; int n; } sect_set_t;
static void sect_add(sect_set_t *v, int16_t s)
{
 int k;
 for(k=0;k<v->n;++k)if(v->s[k]==s)return;
 if(v->n<16)v->s[v->n++]=s;
}
static int line_clear(int32_t x0, int32_t y0, int16_t s, int32_t x1, int32_t y1, int32_t z0, sect_set_t *seen)
{
 int32_t steps,fz=getflorzofslope(s,x0,y0),prevw=-1; (void)z0;
 for(steps=0;steps<48;++steps) {
  int32_t w,e=sector[s].wallptr+sector[s].wallnum,hit=-1; int64_t bn=0,bd=1;
  sect_add(seen,s);
  if(inside(x1,y1,s))return 1;
  for(w=sector[s].wallptr;w<e;++w) {
   const walltype *a=&wall[w],*b=&wall[a->point2]; int64_t tn,td;
   if(w==prevw)continue;
   if(seg_cross(x0,y0,x1,y1,a->x,a->y,b->x,b->y,&tn,&td) && (hit<0 || tn*bd<bn*td)) { hit=w; bn=tn; bd=td; }
  }
  if(hit<0)return 0;
  {
   const walltype *a=&wall[hit]; int16_t ns=a->nextsector; int32_t ix,iy,nf,nc;
   if(ns<0 || (a->cstat&CSTAT_WALL_BLOCK))return 0;
   ix=x0+(int32_t)((int64_t)(x1-x0)*bn/bd); iy=y0+(int32_t)((int64_t)(y1-y0)*bn/bd);
   getzsofslope(ns,ix,iy,&nc,&nf);
   if(fz-nf>bg.body.step_up || nf-fz>bg.body.step_up || nf-nc<bg.body.height_stand)return 0;
   if(bg.sector_mover[ns]>=0)return 0;
   fz=nf; prevw=a->nextwall; s=ns;
  }
 }
 return 0;
}
static int64_t pt_seg_d2(int64_t px, int64_t py, int64_t ax, int64_t ay, int64_t bx, int64_t by)
{
 int64_t dx=bx-ax,dy=by-ay,l2=dx*dx+dy*dy,t;
 if(l2>0) {
  t=(px-ax)*dx+(py-ay)*dy;
  if(t>=l2) { ax=bx; ay=by; }
  else if(t>0) { ax+=dx*t/l2; ay+=dy*t/l2; }
 }
 return (px-ax)*(px-ax)+(py-ay)*(py-ay);
}
/* No wall a body can not pass (solid, blocking, a step or a low opening)
 * of the sectors crossed comes within the body's radius of the line: the
 * three parallel lines miss a corner that pokes in between them. */
static int corners_clear(const sect_set_t *v, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
 /* three quarters of the radius: a body standing against a wall is a radius from it */
 int64_t r=bg.body.radius*3/4,r2=r*r; int k;
 for(k=0;k<v->n;++k) {
  int32_t w,e=sector[v->s[k]].wallptr+sector[v->s[k]].wallnum;
  for(w=sector[v->s[k]].wallptr;w<e;++w) {
   const walltype *a=&wall[w],*b=&wall[a->point2]; int64_t tn,td;
   if(a->nextsector>=0 && !(a->cstat&CSTAT_WALL_BLOCK)) {
    int32_t nc,nf,mx=(a->x+b->x)/2,my=(a->y+b->y)/2;
    getzsofslope(a->nextsector,mx,my,&nc,&nf);
    if(klabs(nf-getflorzofslope(v->s[k],mx,my))<=bg.body.step_up && nf-nc>=bg.body.height_stand)continue;
   }
   if(seg_cross(x0,y0,x1,y1,a->x,a->y,b->x,b->y,&tn,&td) || pt_seg_d2(a->x,a->y,x0,y0,x1,y1)<r2 ||
      pt_seg_d2(b->x,b->y,x0,y0,x1,y1)<r2 || pt_seg_d2(x1,y1,a->x,a->y,b->x,b->y)<r2)return 0;
  }
 }
 return 1;
}
/* No blocking sprite (a pillar, a statue; not a floor sprite or a player)
 * stands within the body's radius of the line at the body's height. */
static int sprites_clear(int32_t x0, int32_t y0, int32_t z0, int32_t x1, int32_t y1)
{
 int32_t k,r=bg.body.radius,lx=x0<x1 ? x0 : x1,hx=x0<x1 ? x1 : x0,ly=y0<y1 ? y0 : y1,hy=y0<y1 ? y1 : y0;
 for(k=0;k<build_spritepool;++k) {
  const spritetype *sp=&sprite[k]; int32_t cd,h,bot,j;
  if(sp->statnum==MAXSTATUS || !(sp->cstat&CSTAT_SPRITE_BLOCK) ||
     (sp->cstat&CSTAT_SPRITE_ALIGNMENT)==CSTAT_SPRITE_ALIGNMENT_FLOOR)continue;
  cd=r+(sp->clipdist<<2);
  if(sp->x<lx-cd || sp->x>hx+cd || sp->y<ly-cd || sp->y>hy+cd)continue;
  h=tilesiz && sp->picnum>=0 ? tilesiz[sp->picnum].y*sp->yrepeat<<2 : 0;
  bot=sp->cstat&CSTAT_SPRITE_YCENTER ? sp->z+h/2 : sp->z;
  if(bot<=z0-bg.body.height_stand || bot-h>=z0-bg.body.step_up)continue;   /* over the head, or stepped over */
  for(j=0;j<GAME_NET_PLAYERS_MAX && game_net_player_sprite;++j)if(game_net_player_sprite(j)==k)break;
  if(game_net_player_sprite && j<GAME_NET_PLAYERS_MAX)continue;   /* a player: it moves */
  if(pt_seg_d2(sp->x,sp->y,x0,y0,x1,y1)<(int64_t)cd*cd)return 0;
 }
 return 1;
}
/* Three parallel lines a radius apart; their sectors into `seen`. */
static int lines_clear(int32_t x0, int32_t y0, int32_t z0, int16_t sector0, int32_t x1, int32_t y1, int32_t z1, sect_set_t *seen)
{
 int32_t dx=x1-x0,dy=y1-y0,d=dist2d(dx,dy),r=bg.body.radius,k;
 seen->n=0;
 if(sector0<0 || sector0>=numsectors)return 0;
 if(klabs(z1-z0)>bg.body.step_up*2)return 0;
 if(!d)return 1;
 for(k=-1;k<=1;++k) {
  int32_t ox=(int32_t)((int64_t)-dy*r*k/d),oy=(int32_t)((int64_t)dx*r*k/d); int16_t s=sector0;
  if(k) { updatesector(x0+ox,y0+oy,&s); if(s<0)return 0; }
  if(!line_clear(x0+ox,y0+oy,s,x1+ox,y1+oy,z0,seen))return 0;
 }
 return 1;
}
int bg_clear(int32_t x0, int32_t y0, int32_t z0, int16_t sector0, int32_t x1, int32_t y1, int32_t z1)
{
 sect_set_t seen;
 return lines_clear(x0,y0,z0,sector0,x1,y1,z1,&seen) && corners_clear(&seen,x0,y0,x1,y1) && sprites_clear(x0,y0,z0,x1,y1);
}
int bg_input_drops(int32_t x, int32_t y, int32_t z, int16_t sector, int32_t face, int32_t fw, int32_t st)
{
 /* the input's direction in the world (bg_steer's mapping turned round) */
 int64_t dx=(int64_t)fw*cosa(face)+(int64_t)st*strafe_sign*sina(face),dy=(int64_t)fw*sina(face)-(int64_t)st*strafe_sign*cosa(face);
 int64_t d=isqrt64((uint64_t)(dx*dx+dy*dy)); int k;
 const int32_t ahead[3]={bg.body.radius,bg.body.radius*3,bg.brake+bg.body.radius};
 if(!d || sector<0 || sector>=numsectors)return 0;
 for(k=0;k<3;++k) {
  int32_t px=x+(int32_t)(dx*ahead[k]/d),py=y+(int32_t)(dy*ahead[k]/d); int16_t s=sector;
  updatesector(px,py,&s);
  if(s>=0 && getflorzofslope(s,px,py)-z>bg.body.fall_safe)return 1;
 }
 return 0;
}

/* ---- nearest node ---- */
int32_t bg_nearest(int32_t x, int32_t y, int32_t z, int16_t sect)
{
 cand_t c[64]; int32_t nc=0,cx,cy,k,i,cx0,cy0,cx1,cy1,best=-1,bestd=0x7fffffff;
 if(!bg.nodes)return -1;
 cx0=(x-bg.gx0-CELL)/CELL; cy0=(y-bg.gy0-CELL)/CELL; cx1=(x-bg.gx0+CELL)/CELL; cy1=(y-bg.gy0+CELL)/CELL;
 if(cx0<0)cx0=0;
 if(cy0<0)cy0=0;
 if(cx1>=bg.gw)cx1=bg.gw-1;
 if(cy1>=bg.gh)cy1=bg.gh-1;
 for(cy=cy0;cy<=cy1;++cy)for(cx=cx0;cx<=cx1;++cx)for(k=bg.cell0[cy*bg.gw+cx];k<bg.cell0[cy*bg.gw+cx+1];++k) {
  const bg_node_t *n; int32_t d;
  i=bg.cell_node[k]; n=&bg.node[i];
  d=dist2d(n->x-x,n->y-y)+klabs(n->z-z)/64;
  if(n->mover>=0 && bg_mover_state(n->mover)!=n->mstate)d+=2048;
  if(d<bestd) { bestd=d; best=i; }
  if(nc<64) { c[nc].n=i; c[nc].d=d; ++nc; }
 }
 if(!nc)return -1;
 qsort(c,(size_t)nc,sizeof(*c),cand_cmp);
 for(k=0;k<nc && k<6;++k) {
  const bg_node_t *n=&bg.node[c[k].n]; sect_set_t seen;
  if(lines_clear(x,y,z,sect,n->x,n->y,n->z,&seen))return c[k].n;
 }
 return best;
}

/* ---- searches ---- */
void bg_search_alloc(bg_search_t *s)
{
 memset(s,0,sizeof(*s));
 s->g=malloc(BG_NODES_MAX*sizeof(int32_t)); s->parent=malloc(BG_NODES_MAX*sizeof(int32_t));
 s->bhead=malloc(BG_BUCKETS*sizeof(int32_t));
 s->seen=calloc(BG_NODES_MAX,sizeof(uint32_t)); s->closed=calloc(BG_NODES_MAX,sizeof(uint32_t));
 if(!s->g || !s->parent || !s->bhead || !s->seen || !s->closed)sys_error("bots: out of memory (search)");
}
void bg_search_free(bg_search_t *s)
{
 free(s->g); free(s->parent); free(s->bhead); free(s->seen); free(s->closed); free(s->qnode); free(s->qnext); free(s->qkey);
 memset(s,0,sizeof(*s));
}
/* A consistent estimate (ticks at full run): keys popped never decrease, as
 * a bucket queue needs. */
static int32_t heur(int32_t n, int32_t to)
{
 if(bg.teleports || bg.vmax<=0)return 0;
 return dist2d(bg.node[n].x-bg.node[to].x,bg.node[n].y-bg.node[to].y)/bg.vmax;
}
/* Dijkstra (to < 0) or A* with circular buckets keyed by g (+ heuristic):
 * every key pushed lies within BG_BUCKETS of the one popped (edge costs
 * are clamped below that). Resumable: bg_search_run expands at most
 * `budget` nodes per call, so a bot spreads a large search over ticks. */
void bg_search_begin(bg_search_t *s, int32_t from, int32_t to, int32_t limit)
{
 int32_t need=bg.edges+bg.nodes+4,i;
 if(s->qcap<need) {
  free(s->qnode); free(s->qnext); free(s->qkey);
  s->qnode=malloc((size_t)need*sizeof(int32_t)); s->qnext=malloc((size_t)need*sizeof(int32_t)); s->qkey=malloc((size_t)need*sizeof(int32_t));
  if(!s->qnode || !s->qnext || !s->qkey)sys_error("bots: out of memory (search)");
  s->qcap=need;
 }
 ++s->stamp;
 for(i=0;i<BG_BUCKETS;++i)s->bhead[i]=-1;
 s->to=to; s->limit=limit; s->running=from>=0; s->found=0;
 s->sw_mover=-1;
 if(from<0)return;
 s->g[from]=0; s->parent[from]=-1; s->seen[from]=s->stamp;
 s->cur=to>=0 ? heur(from,to) : 0;
 s->qnode[0]=from; s->qkey[0]=s->cur; s->qnext[0]=-1; s->bhead[s->cur&(BG_BUCKETS-1)]=0; s->qn=1; s->pending=1;
}
void bg_search_begin_switch(bg_search_t *s, int32_t from, int32_t to, int32_t m)
{
 bg_search_begin(s,from,to,0);
 s->sw_mover=m;
}
int bg_search_run(bg_search_t *s, int32_t *budget)
{
 int32_t qn=s->qn,pending=s->pending,cur=s->cur,to=s->to,limit=s->limit,left=*budget;
 if(!s->running)return 1;
 while(pending) {
  int32_t q,n; uint32_t k; const bg_node_t *nd;
  if(left--<=0) { s->qn=qn; s->pending=pending; s->cur=cur; *budget=0; return 0; }
  while(s->bhead[cur&(BG_BUCKETS-1)]<0)++cur;
  q=s->bhead[cur&(BG_BUCKETS-1)]; s->bhead[cur&(BG_BUCKETS-1)]=s->qnext[q]; --pending;
  n=s->qnode[q];
  if(s->closed[n]==s->stamp)continue;          /* an older, longer entry */
  s->closed[n]=s->stamp;
  nd=&bg.node[n];
  if(n==to) { s->found=1; break; }
  if(limit && s->g[n]>limit)break;
  for(k=0;k<nd->nedge;++k) {
   uint32_t ei=nd->edge0+k; const bg_edge_t *e=&bg.edge[ei]; int open=0; int32_t c=bg.ecost[ei],g,key;
   if(c==-2)c=bg_edge_cost(e,&open);
   if(c<0)continue;
   /* the way to mover sw_mover's switch: not through that mover moved
    * (a switch behind its own door), nor past a mover only a switch
    * elsewhere moves (the walk presses USE only at doors on its way) */
   if(s->sw_mover>=0 && e->mover>=0 && (e->kind==BGK_CROSS ? e->mover==s->sw_mover :
      open && (e->mover==s->sw_mover || (bg.mover[e->mover].trigger!=GAME_BOT_TRIG_USE && bg.mover[e->mover].trigger!=GAME_BOT_TRIG_ENTER))))
    continue;
   /* deep water: not into it, but out of it (toward air) always */
   if((bg.node[e->to].flags&BGN_WATER) && bg.node[e->to].air*2>bg.body.air_ticks &&
      !((nd->flags&BGN_WATER) && bg.node[e->to].air<nd->air))continue;
   if(c>BG_BUCKETS/2)c=BG_BUCKETS/2;
   for(q=0;q<s->nblocked;++q)if(s->blocked[q]==(int32_t)ei)break;
   if(q<s->nblocked)continue;
   /* a mover that failed this bot: none of its ways (but off it when on it) */
   if(e->mover>=0 && s->nblocked_movers && (open || e->kind==BGK_CROSS || e->kind==BGK_RIDE || nd->mover!=e->mover)) {
    for(q=0;q<s->nblocked_movers;++q)if(s->blocked_movers[q]==e->mover)break;
    if(q<s->nblocked_movers)continue;
   }
   g=s->g[n]+c;
   if(s->seen[e->to]==s->stamp && g>=s->g[e->to])continue;
   s->seen[e->to]=s->stamp; s->g[e->to]=g; s->parent[e->to]=n;
   key=g+(to>=0 ? heur(e->to,to) : 0);
   if(key<cur)key=cur;
   if(qn>=s->qcap)continue;
   s->qnode[qn]=e->to; s->qkey[qn]=key; s->qnext[qn]=s->bhead[key&(BG_BUCKETS-1)]; s->bhead[key&(BG_BUCKETS-1)]=qn; ++qn; ++pending;
  }
 }
 s->running=0;
 *budget=left>0 ? left : 0;
 return 1;
}
static int32_t unwind(const bg_search_t *s, int32_t n, int32_t *path, int32_t max)
{
 int32_t len=0,k,i;
 for(k=n;k>=0 && len<BG_PATH_MAX*8;k=s->parent[k])++len;
 if(len>max)return -1;
 for(i=len-1,k=n;i>=0;--i,k=s->parent[k])path[i]=k;
 return len;
}
int32_t bg_path(bg_search_t *s, int32_t from, int32_t to, int32_t *path, int32_t max, int32_t *cost)
{
 int32_t cap=12000;
 if(from<0 || to<0)return -1;
 bg_search_begin(s,from,to,0);
 if(!bg_search_run(s,&cap))s->running=0;   /* not found within the cap */
 return bg_search_path(s,path,max,cost);
}
int32_t bg_search_path(const bg_search_t *s, int32_t *path, int32_t max, int32_t *cost)
{
 if(s->to<0 || !s->found)return -1;
 if(cost)*cost=s->g[s->to];
 return unwind(s,s->to,path,max);
}
void bg_flood(bg_search_t *s, int32_t from, int32_t limit)
{
 int32_t all=0x7fffffff;
 bg_search_begin(s,from,-1,limit);
 (void)bg_search_run(s,&all);
}
int32_t bg_flood_cost(const bg_search_t *s, int32_t n) { return n>=0 && s->g && s->seen[n]==s->stamp ? s->g[n] : -1; }
int32_t bg_flood_path(const bg_search_t *s, int32_t n, int32_t *path, int32_t max)
{ return bg_flood_cost(s,n)<0 ? -1 : unwind(s,n,path,max); }

/* ---- calibration ---- */
static void calibrate(const game_bot_pose_t *at)
{
 int32_t a,best=0,t; game_input_t in; game_bot_pose_t p,q;
 bg.vmax=bg.body.run_speed>0 ? bg.body.run_speed : 64; bg.brake=bg.vmax*4; bg.vel_q16=0;
 for(a=0;a<2048;a+=256) {
  int32_t moved,v=0,xv=0,slide; game_bot_pose_t s0;
  p=*at; p.ang=a<<16; p.xvel=p.yvel=p.zvel=0;
  memset(&in,0,sizeof(in)); in.forward=2048; in.buttons=GAME_IN_RUN;
  for(t=0;t<30;++t) {
   int rc=probe1(&p,&in,&q);
   if(rc || (q.flags&GAME_BOT_POSE_BLOCKED))break;
   v=dist2d(q.x-p.x,q.y-p.y); xv=dist2d(q.xvel,q.yvel); p=q;
  }
  if(t<30)continue;
  moved=v;
  s0=p; memset(&in,0,sizeof(in));
  for(t=0;t<30;++t) { if(probe1(&p,&in,&q))break; p=q; }
  slide=dist2d(p.x-s0.x,p.y-s0.y);
  if(moved>best) {
   best=moved; bg.vmax=moved; bg.brake=slide>moved ? slide : moved;
   bg.vel_q16=xv ? (int32_t)(((int64_t)moved<<16)/xv) : 0;
   /* which way a positive strafe goes: the player's left is angle - 512 */
   {
    game_bot_pose_t r=*at,o; int32_t lx,ly; int64_t dot;
    r.ang=a<<16; memset(&in,0,sizeof(in)); in.strafe=2048; in.buttons=GAME_IN_RUN;
    for(t=0;t<8;++t) { if(probe1(&r,&in,&o))break; r=o; }
    lx=sina(a); ly=-cosa(a);
    dot=(int64_t)(r.x-at->x)*lx+(int64_t)(r.y-at->y)*ly;
    strafe_sign=dot<0 ? -1 : 1;
   }
  }
 }
 log_printf("bots: calibrate vmax=%ld brake=%ld vel_q16=%ld strafe_sign=%d radius=%ld step_up=%ld jump_up=%ld height=%ld/%ld "
            "fall_safe=%ld use_reach=%ld air_ticks=%ld\n",(long)bg.vmax,(long)bg.brake,(long)bg.vel_q16,strafe_sign,(long)bg.body.radius,
            (long)bg.body.step_up,(long)bg.body.jump_up,(long)bg.body.height_stand,(long)bg.body.height_crouch,(long)bg.body.fall_safe,
            (long)bg.body.use_reach,(long)bg.body.air_ticks);
}

/* ---- cache ---- */
typedef struct {
 char magic[4]; uint32_t version, crc, nodes, edges, items, spawns, movers, body_crc;
 int32_t vmax, brake, vel_q16, strafe_sign, teleports;
 char map[16];
} cache_head_t;
static void cache_path(char *out, size_t n, const char *dir, const char *map, uint32_t crc, uint32_t body_crc)
{ snprintf(out,n,"%s/%s-%08lx-v%lu-%08lx.bwg",dir,map,(unsigned long)crc,(unsigned long)BG_VERSION,(unsigned long)body_crc); }
static int cache_load(const char *path, uint32_t crc, uint32_t body_crc)
{
 FILE *f=fopen(path,"rb"); cache_head_t h; int ok=0;
 if(!f)return 0;
 if(fread(&h,sizeof(h),1,f)==1 && !memcmp(h.magic,"BWG1",4) && h.version==BG_VERSION && h.crc==crc && h.body_crc==body_crc &&
    h.items==(uint32_t)bg.items && h.spawns==(uint32_t)bg.spawns && h.movers==(uint32_t)bg.movers && h.nodes<=BG_NODES_MAX) {
  bg.nodes=(int32_t)h.nodes; bg.edges=(int32_t)h.edges;
  bg.edge=malloc((size_t)(bg.edges ? bg.edges : 1)*sizeof(bg_edge_t));
  if(!bg.edge)sys_error("bots: out of memory");
  ok=fread(bg.node,sizeof(bg_node_t),(size_t)bg.nodes,f)==(size_t)bg.nodes &&
     fread(bg.edge,sizeof(bg_edge_t),(size_t)bg.edges,f)==(size_t)bg.edges &&
     fread(bg.item_node,sizeof(int32_t),(size_t)bg.items,f)==(size_t)bg.items &&
     fread(bg.spawn_node,sizeof(int32_t),(size_t)bg.spawns,f)==(size_t)bg.spawns &&
     fread(bg.slide,sizeof(*bg.slide),(size_t)bg.movers,f)==(size_t)bg.movers;
  bg.vmax=h.vmax; bg.brake=h.brake; bg.vel_q16=h.vel_q16; strafe_sign=h.strafe_sign; bg.teleports=h.teleports;
 }
 fclose(f);
 if(!ok) { free(bg.edge); bg.edge=NULL; bg.nodes=bg.edges=0; }
 return ok;
}
static void cache_save(const char *path, const char *dir, const char *map, uint32_t crc, uint32_t body_crc)
{
 char tmp[1100]; FILE *f; cache_head_t h; int ok;
 (void)mkdir(dir,0777);
 snprintf(tmp,sizeof(tmp),"%s.tmp",path);
 f=fopen(tmp,"wb");
 if(!f) { log_printf("bots: cannot write the graph cache %s\n",path); return; }
 memset(&h,0,sizeof(h)); memcpy(h.magic,"BWG1",4);
 h.version=BG_VERSION; h.crc=crc; h.nodes=(uint32_t)bg.nodes; h.edges=(uint32_t)bg.edges; h.items=(uint32_t)bg.items;
 h.spawns=(uint32_t)bg.spawns; h.movers=(uint32_t)bg.movers; h.body_crc=body_crc;
 h.vmax=bg.vmax; h.brake=bg.brake; h.vel_q16=bg.vel_q16; h.strafe_sign=strafe_sign; h.teleports=bg.teleports;
 strncpy(h.map,map,sizeof(h.map)-1);
 ok=fwrite(&h,sizeof(h),1,f)==1 && fwrite(bg.node,sizeof(bg_node_t),(size_t)bg.nodes,f)==(size_t)bg.nodes &&
    fwrite(bg.edge,sizeof(bg_edge_t),(size_t)bg.edges,f)==(size_t)bg.edges &&
    fwrite(bg.item_node,sizeof(int32_t),(size_t)bg.items,f)==(size_t)bg.items &&
    fwrite(bg.spawn_node,sizeof(int32_t),(size_t)bg.spawns,f)==(size_t)bg.spawns &&
    fwrite(bg.slide,sizeof(*bg.slide),(size_t)bg.movers,f)==(size_t)bg.movers;
 if(fclose(f) || !ok || rename(tmp,path)) { remove(tmp); log_printf("bots: cannot write the graph cache %s\n",path); }
}

/* ---- the build ---- */
static int32_t node_for(int32_t x, int32_t y, int32_t z, int16_t sect, uint8_t flag)
{
 static const int8_t off[9][2]={{0,0},{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,-1},{1,-1},{-1,1}};
 int k; int16_t s=sect; int32_t r=bg.body.radius+4,i,j;
 for(k=0;k<9;++k) {
  int32_t px=x+off[k][0]*r,py=y+off[k][1]*r,cz,fz;
  s=sect; updatesector(px,py,&s);
  if(s<0)continue;
  /* the ground under the point: the floor, or the nearest floor sprite at or below z */
  getzsofslope(s,px,py,&cz,&fz);
  for(j=0;j<build_spritepool;++j) {
   int32_t x0,y0,x1,y1;
   if(sprite[j].sectnum!=s || !floor_sprite(j,&x0,&y0,&x1,&y1) || px<x0 || px>x1 || py<y0 || py>y1)continue;
   if(sprite[j].z>=z-1024 && sprite[j].z<fz)fz=sprite[j].z;
  }
  i=try_node_at(px,py,s,fz,(int16_t)(bg.sector_mover[s]>=0 && is_door_lift(bg.sector_mover[s]) ? bg.sector_mover[s] : -1),0,flag);
  if(i>=0)return i;
 }
 return -1;
}
static void build(void)
{
 int32_t i,m,s; uint32_t t0=sys_time_us(); uint8_t *part;
 game_bot_pose_t cal;
 node_cap=BG_NODES_MAX; te_n=0;
 /* dedupe grid over the map's walls */
 {
  int32_t x0=0x7fffffff,y0=0x7fffffff,x1=-0x7fffffff,y1=-0x7fffffff;
  for(i=0;i<numwalls;++i) {
   if(wall[i].x<x0)x0=wall[i].x;
   if(wall[i].y<y0)y0=wall[i].y;
   if(wall[i].x>x1)x1=wall[i].x;
   if(wall[i].y>y1)y1=wall[i].y;
  }
  dd_x0=x0; dd_y0=y0; dd_w=(x1-x0)/CELL+1; dd_h=(y1-y0)/CELL+1;
  dd_head=malloc((size_t)dd_w*(size_t)dd_h*sizeof(int32_t)); dd_next=malloc(BG_NODES_MAX*sizeof(int32_t));
  if(!dd_head || !dd_next)sys_error("bots: out of memory");
  for(i=0;i<dd_w*dd_h;++i)dd_head[i]=-1;
 }
 /* calibration from the first spawn that has room */
 memset(&cal,0,sizeof(cal));
 for(i=0;i<bg.spawns;++i) { if(!settle(bg.spawn[i].x,bg.spawn[i].y,bg.spawn[i].sector,&cal))break; }
 if(i==bg.spawns)sys_error("bots: no player start of this map is a standing point");
 calibrate(&cal);
 /* slides and rotating doors: where game_bot_mover_set puts them (a game
  * without it leaves them); the wall point that moves farthest tells the
  * state (a slide's walls all move alike; a door turns about one end) */
 for(m=0;m<bg.movers;++m) if((bg.mover[m].kind==GAME_BOT_MOVER_SLIDE || bg.mover[m].kind==GAME_BOT_MOVER_ROTATE) && bg.mover[m].sector>=0) {
  int32_t w0=sector[bg.mover[m].sector].wallptr,nw=sector[bg.mover[m].sector].wallnum,w,far=0,*p1=malloc(((size_t)nw+1)*2*sizeof(int32_t));
  if(!p1)sys_error("bots: out of memory");
  game_bot_mover_set(m,1);
  for(w=0;w<nw;++w) { p1[2*w]=wall[w0+w].x; p1[2*w+1]=wall[w0+w].y; }
  game_bot_mover_set(m,0);
  bg.slide[m].wall=w0;
  for(w=0;w<nw;++w) {
   int32_t d=dist2d(p1[2*w]-wall[w0+w].x,p1[2*w+1]-wall[w0+w].y);
   if(d>far) { far=d; bg.slide[m].wall=w0+w; }
  }
  w=bg.slide[m].wall-w0;
  bg.slide[m].x[0]=wall[w0+w].x; bg.slide[m].y[0]=wall[w0+w].y; bg.slide[m].x[1]=p1[2*w]; bg.slide[m].y[1]=p1[2*w+1];
  free(p1);
  /* the state test allows 64 units: an end that close to the other is no move */
  bg.slide[m].ok=far>128;
  log_printf("bots: %s mover %ld sector %d %s\n",bg.mover[m].kind==GAME_BOT_MOVER_SLIDE ? "slide" : "rotate",(long)m,bg.mover[m].sector,
             bg.slide[m].ok ? "moves" : "stays (crossed as moving ground)");
 }
 /* standing points with every mover at its start (state 0) */
 for(s=0;s<numsectors;++s) {
  m=bg.sector_mover[s];
  sample_sector((int16_t)s,(int16_t)(is_door_lift(m) ? m : -1),0);
 }
 for(i=0;i<bg.spawns;++i)bg.spawn_node[i]=node_for(bg.spawn[i].x,bg.spawn[i].y,bg.spawn[i].z,bg.spawn[i].sector,BGN_SPAWN);
 for(i=0;i<bg.items;++i)bg.item_node[i]=node_for(bg.item[i].x,bg.item[i].y,bg.item[i].z,bg.item[i].sector,BGN_ITEM);
 /* the other end state of every door and lift */
 for(m=0;m<bg.movers;++m) if(is_door_lift(m) && bg.mover[m].sector>=0) {
  game_bot_mover_set(m,1);
  sample_sector(bg.mover[m].sector,(int16_t)m,1);
  game_bot_mover_set(m,0);
 }
 log_printf("bots: nodes=%ld (%lu ms)\n",(long)bg.nodes,(unsigned long)((sys_time_us()-t0)/1000u));
 /* edges with every mover in state 0 */
 box_on=0;
 for(i=0;i<bg.nodes;++i)if(node_live(&bg.node[i],-1,0))probe_from(i,-1,0);
 /* edges near each door and lift in state 1 */
 part=calloc((size_t)bg.movers+1,1);
 if(!part)sys_error("bots: out of memory");
 for(m=0;m<bg.movers;++m) if(is_door_lift(m) && bg.mover[m].sector>=0) {
  int32_t x0,y0,x1,y1,dx=0,dy=0,u0,v0,u1,v1;
  sector_box(bg.mover[m].sector,&x0,&y0,&x1,&y1);
  if(bg.mover[m].kind==GAME_BOT_MOVER_SLIDE) { dx=bg.slide[m].x[1]-bg.slide[m].x[0]; dy=bg.slide[m].y[1]-bg.slide[m].y[0]; }
  game_bot_mover_set(m,1);
  /* the box covers both ends (a slide's way, a door's swing) */
  sector_box(bg.mover[m].sector,&u0,&v0,&u1,&v1);
  box_m[0]=(u0<x0 ? u0 : x0)-REACH; box_m[1]=(v0<y0 ? v0 : y0)-REACH; box_m[2]=(u1>x1 ? u1 : x1)+REACH; box_m[3]=(v1>y1 ? v1 : y1)+REACH;
  box_on=1;
  for(i=0;i<bg.nodes;++i)if(node_live(&bg.node[i],m,1) && in_box(&bg.node[i]))probe_from(i,m,1);
  game_bot_mover_set(m,0);
  /* again with the movers a switch of m moves too (BB2: one switch lifts
   * a floor and opens the door at its top): the ways that need both */
  {
   int32_t p; int any=0;
   memset(part,0,(size_t)bg.movers);
   for(p=0;p<bg.movers;++p)if(p!=m && is_door_lift(p) && bg.mover[p].sector>=0 && shares_switch(m,p)) { part[p]=1; any=1; }
   if(any) {
    game_bot_mover_set(m,1);
    for(p=0;p<bg.movers;++p)if(part[p])game_bot_mover_set(p,1);
    with_m=part;
    for(i=0;i<bg.nodes;++i)if(node_live(&bg.node[i],m,1) && in_box(&bg.node[i]))probe_from(i,m,1);
    with_m=NULL;
    for(p=0;p<bg.movers;++p)if(part[p])game_bot_mover_set(p,0);
    game_bot_mover_set(m,0);
   }
  }
  /* lifts and slides: ride between the two ends, from a point on the
   * floor to the same point of the floor at the other end */
  if(bg.mover[m].kind==GAME_BOT_MOVER_LIFT || bg.mover[m].kind==GAME_BOT_MOVER_SLIDE) {
   int32_t a,b;
   for(a=0;a<bg.nodes;++a)if(bg.node[a].mover==m)for(b=0;b<bg.nodes;++b)
    if(bg.node[b].mover==m && bg.node[b].mstate!=bg.node[a].mstate &&
       dist2d(bg.node[b].x-bg.node[a].x-(bg.node[a].mstate ? -dx : dx),bg.node[b].y-bg.node[a].y-(bg.node[a].mstate ? -dy : dy))<=bg.body.radius*2) {
     bg_edge_t e; memset(&e,0,sizeof(e));
     e.to=b; e.ticks=(uint16_t)(bg.mover[m].travel_ticks+10); e.kind=BGK_RIDE; e.flags=BGE_RIDE;
     e.mover=(int16_t)m; e.mstate=bg.node[a].mstate;
     tmp_add(a,&e);
    }
  }
 }
 box_on=0;
 free(part);
 swim_exits();
 dive_entries();
 leap_edges();
 cross_edges();
 /* teleports: every point in the entry sector to the arrival's point */
 bg.teleports=0;
 for(m=0;m<bg.movers;++m) if(bg.mover[m].kind==GAME_BOT_MOVER_TELEPORT && bg.mover[m].sector>=0 && bg.mover[m].dest_sector>=0) {
  int32_t d=node_for(bg.mover[m].dest_x,bg.mover[m].dest_y,bg.mover[m].dest_z,bg.mover[m].dest_sector,0);
  if(d<0)continue;
  if(!dd_head)break;
  for(i=0;i<bg.nodes;++i)if(bg.node[i].sector==bg.mover[m].sector && i!=d) {
   bg_edge_t e; memset(&e,0,sizeof(e));
   e.to=d; e.ticks=2; e.kind=BGK_TELE; e.flags=BGE_TELE; e.mover=-1;
   tmp_add(i,&e); ++bg.teleports;
  }
 }
 finish_edges();
 water_air();
 free(dd_head); free(dd_next); dd_head=dd_next=NULL;
 free(te); te=NULL; te_n=te_cap=0;
 bg.build_ms=(sys_time_us()-t0)/1000u;
}
/* nodes near the item spawns / starts after a cache load: same rule as
 * the build (the indexes are stored) */
void bg_free(void)
{
 free(bg.node); free(bg.edge); free(bg.mover); free(bg.sector_mover); free(bg.item); free(bg.item_node); free(bg.spawn);
 free(bg.spawn_node); free(bg.cell0); free(bg.cell_node); free(bg.ecost); free(bg.slide); free(bg.mover_reach); free(bg.mover_late);
 free(bg.mover_shut);
 memset(&bg,0,sizeof(bg));
}
/* Movers that come back by themselves and only switches elsewhere move:
 * the path from the nearest switch to a way that needs one moved, timed
 * at the body's run speed (a walked edge takes its length over run_speed;
 * jumps, rides, swims and the rest their probed ticks). When that is
 * longer than its travel and its stay, no body that pressed the switch
 * gets there in time, and those ways are left out. */
static int32_t edge_run_ticks(int32_t a, const bg_edge_t *e)
{
 const bg_node_t *p=&bg.node[a],*q=&bg.node[e->to];
 int32_t t;
 if(e->kind!=BGK_RUN || bg.vmax<=0)return e->ticks;
 t=(dist2d(q->x-p->x,q->y-p->y)+bg.vmax-1)/bg.vmax;
 return t<e->ticks ? t : e->ticks;
}
static void mover_timing(void)
{
 bg_search_t s; int32_t m,*path=malloc(BG_PATH_MAX*sizeof(int32_t));
 bg.mover_reach=malloc(((size_t)bg.movers+1)*sizeof(int32_t)); bg.mover_late=calloc((size_t)bg.movers+1,1);
 if(!bg.mover_reach || !bg.mover_late || !path)sys_error("bots: out of memory");
 bg_search_alloc(&s);
 for(m=0;m<bg.movers;++m) {
  const game_bot_mover_t *v=&bg.mover[m]; int i; int32_t best=-1;   /* run-speed ticks */
  bg.mover_reach[m]=-1;
  if(!is_door_lift(m) || v->return_ticks<=0 || usable_trigger(v->trigger) || v->trigger==GAME_BOT_TRIG_TIMED ||
     v->trigger==GAME_BOT_TRIG_START)continue;
  for(i=0;i<v->ntrig && i<GAME_BOT_MOVER_TRIGGERS;++i) {
   int32_t px,py,sn,a,ca=-1,na=-1; int16_t ps; int use; const bg_edge_t *ea=NULL;
   if(!trigger_at(v,i,&px,&py,&ps,&use) || ps<0)continue;
   sn=bg_nearest(px,py,getflorzofslope(ps,px,py),ps);
   if(sn<0)continue;
   bg_flood(&s,sn,0);
   /* the way in nearest this switch by path cost */
   for(a=0;a<bg.nodes;++a) {
    int32_t c=bg_flood_cost(&s,a); uint32_t k;
    if(c<0 || (ca>=0 && c>=ca) || (bg.node[a].mover==m && bg.node[a].mstate==1))continue;
    for(k=0;k<bg.node[a].nedge;++k) {
     const bg_edge_t *e=&bg.edge[bg.node[a].edge0+k];
     if(e->mover==m && e->mstate==1) { ca=c; na=a; ea=e; break; }
    }
   }
   if(na>=0) {
    /* that path and the step onto the mover, at run speed */
    int32_t np=bg_flood_path(&s,na,path,BG_PATH_MAX),k,t=edge_run_ticks(na,ea);
    for(k=1;k<np;++k)t+=edge_run_ticks(path[k-1],bg_edge_between(path[k-1],path[k]));
    if(np>0 && (best<0 || t<best))best=t;
   }
  }
  bg.mover_reach[m]=best;
  /* an eighth more for steering (turns, the press, starting off) */
  bg.mover_late[m]=best>=0 && best+best/8>v->travel_ticks+v->return_ticks;
 }
 bg_search_free(&s);
 free(path);
}
/* Movers only switches move (no USE or ENTER of their own, not timed)
 * whose switches a body gets to from the starts: those of the movers
 * known so far to open the ways to more. The rest (a switch in the room
 * behind its own door, one hung out of USE reach and shot: BB2's movers
 * 16-19) are shut to the searches. */
static void mover_switches(void)
{
 bg_search_t s; int32_t m,i,k,nshut=0; int changed=1;
 uint8_t *seen=malloc((size_t)bg.nodes+1);
 bg.mover_shut=calloc((size_t)bg.movers+1,1);
 if(!seen || !bg.mover_shut)sys_error("bots: out of memory");
 for(m=0;m<bg.movers;++m) {
  const game_bot_mover_t *v=&bg.mover[m];
  bg.mover_shut[m]=!usable_trigger(v->trigger) && v->trigger!=GAME_BOT_TRIG_TIMED && v->trigger!=GAME_BOT_TRIG_START;
 }
 bg_search_alloc(&s);
 while(changed) {
  changed=0;
  memset(seen,0,(size_t)bg.nodes+1);
  for(i=0;i<bg.spawns;++i) {
   if(bg.spawn_node[i]<0)continue;
   bg_flood(&s,bg.spawn_node[i],0);
   for(k=0;k<bg.nodes;++k)if(bg_flood_cost(&s,k)>=0)seen[k]=1;
  }
  for(m=0;m<bg.movers;++m)if(bg.mover_shut[m]) {
   const game_bot_mover_t *v=&bg.mover[m];
   for(i=0;i<v->ntrig && i<GAME_BOT_MOVER_TRIGGERS;++i) {
    int32_t px,py,sn; int16_t ps; int use;
    if(!trigger_at(v,i,&px,&py,&ps,&use) || ps<0)continue;
    sn=bg_nearest(px,py,getflorzofslope(ps,px,py),ps);
    if(sn>=0 && seen[sn]) { bg.mover_shut[m]=0; changed=1; break; }
   }
  }
 }
 bg_search_free(&s);
 free(seen);
 for(m=0;m<bg.movers;++m)if(bg.mover_shut[m] && bg.mover[m].ntrig)++nshut;
 log_printf("bots: %ld movers with switches no start gets to\n",(long)nshut);
}
void bg_prepare(const char *map, uint32_t crc, const char *cache_dir)
{
 uint64_t h0,h1; int32_t i; uint32_t body_crc,t0; char path[1024];
 bg_free();
 game_bot_body(&bg.body);
 if(bg.body.radius<=0)sys_error("bots: the game's body has radius %ld",(long)bg.body.radius);
 bg.movers=game_bot_movers(NULL,0);
 bg.mover=calloc((size_t)bg.movers+1,sizeof(game_bot_mover_t));
 bg.sector_mover=malloc((size_t)(numsectors+1)*sizeof(int16_t));
 bg.node=malloc(BG_NODES_MAX*sizeof(bg_node_t));
 bg.slide=calloc((size_t)bg.movers+1,sizeof(*bg.slide));
 if(!bg.mover || !bg.sector_mover || !bg.node || !bg.slide)sys_error("bots: out of memory");
 bg.movers=game_bot_movers(bg.mover,bg.movers);
 for(i=0;i<numsectors;++i)bg.sector_mover[i]=-1;
 for(i=0;i<bg.movers;++i)if(bg.mover[i].sector>=0 && bg.mover[i].sector<numsectors)bg.sector_mover[bg.mover[i].sector]=(int16_t)i;
 bg.items=game_bot_items(NULL,0);
 bg.item=calloc((size_t)bg.items+1,sizeof(game_bot_item_t)); bg.item_node=malloc(((size_t)bg.items+1)*sizeof(int32_t));
 bg.spawns=game_bot_spawns(NULL,0);
 bg.spawn=calloc((size_t)bg.spawns+1,sizeof(game_bot_pose_t)); bg.spawn_node=malloc(((size_t)bg.spawns+1)*sizeof(int32_t));
 if(!bg.item || !bg.item_node || !bg.spawn || !bg.spawn_node)sys_error("bots: out of memory");
 bg.items=game_bot_items(bg.item,bg.items);
 bg.spawns=game_bot_spawns(bg.spawn,bg.spawns);
 /* only the map's spawns count; packs come and go */
 for(i=0;i<bg.items;++i)if(bg.item[i].cls==GAME_BOT_ITEM_PACK) { bg.items=i; break; }
 for(i=0;i<bg.items;++i)bg.item_node[i]=-1;
 for(i=0;i<bg.spawns;++i)bg.spawn_node[i]=-1;
 body_crc=Bcrc32(&bg.body,(int)sizeof(bg.body),0);
 cache_path(path,sizeof(path),cache_dir,map,crc,body_crc);
 t0=sys_time_us();
 if(cache_dir && cache_load(path,crc,body_crc)) {
  bg.cached=1; bg.load_ms=(sys_time_us()-t0)/1000u;
  log_printf("bots: graph %s loaded from cache: nodes=%ld edges=%ld load_ms=%lu\n",map,(long)bg.nodes,(long)bg.edges,(unsigned long)bg.load_ms);
  log_flush();
 } else {
  h0=game_state_hash();
  build();
  for(i=0;i<bg.movers;++i)if(is_door_lift(i))game_bot_mover_set(i,0);
  h1=game_state_hash();
  log_printf("bots: graph %s built: nodes=%ld edges=%ld probes=%lu teleports=%d build_ms=%lu hash_before=%08lx%08lx hash_after=%08lx%08lx\n",
             map,(long)bg.nodes,(long)bg.edges,(unsigned long)bg.probes,bg.teleports,(unsigned long)bg.build_ms,
             (unsigned long)(uint32_t)(h0>>32),(unsigned long)(uint32_t)h0,(unsigned long)(uint32_t)(h1>>32),(unsigned long)(uint32_t)h1);
  log_flush();
  if(h0!=h1)sys_error("bots: building the walk graph of %s changed the world state; the match does not start",map);
  if(cache_dir)cache_save(path,cache_dir,map,crc,body_crc);
 }
 grid_build();
 bg.ecost=malloc((size_t)(bg.edges ? bg.edges : 1)*sizeof(int32_t));
 if(!bg.ecost)sys_error("bots: out of memory");
 for(i=0;i<bg.edges;++i) {
  const bg_edge_t *e=&bg.edge[i]; int open;
  bg.ecost[i]=e->mover>=0 || e->kind==BGK_RIDE || e->kind==BGK_CROSS || (bg.node[e->to].flags&BGN_WATER) ? -2 : bg_edge_cost(e,&open);
 }
 mover_switches();
 mover_timing();
 {
  /* the item classes with an item some start reaches (spec 8.2 counts only those) */
  bg_search_t s; int32_t j;
  bg_search_alloc(&s);
  for(i=0;i<bg.spawns;++i) {
   if(bg.spawn_node[i]<0)continue;
   bg_flood(&s,bg.spawn_node[i],0);
   for(j=0;j<bg.items;++j)if(bg_flood_cost(&s,bg.item_node[j])>=0)bg.reach_classes|=1u<<(bg.item[j].cls&31);
  }
  bg_search_free(&s);
 }
}

/* ---- --bot-check (spec 8.1) ---- */
int bg_check(const char *map)
{
 bg_search_t s; int32_t i,j,bad=0,n_targets=bg.items+bg.spawns;
 uint32_t *fail=calloc((size_t)n_targets+1,sizeof(uint32_t));
 if(!fail)sys_error("bots: out of memory");
 bg_search_alloc(&s);
 for(i=0;i<bg.movers;++i) {
  const game_bot_mover_t *v=&bg.mover[i];
  log_printf("bots-mover: %s %ld sector %d kind %d trigger %d floorz %ld/%ld ceilingz %ld/%ld travel %ld return %ld switches",map,(long)i,
             v->sector,v->kind,v->trigger,(long)v->floorz[0],(long)v->floorz[1],(long)v->ceilingz[0],(long)v->ceilingz[1],
             (long)v->travel_ticks,(long)v->return_ticks);
  for(j=0;j<v->ntrig && j<GAME_BOT_MOVER_TRIGGERS;++j)
   log_printf(" %d:w%d/s%d/x%d",v->trig_kind[j],v->trig_wall[j],v->trig_sprite[j],v->trig_sector[j]);
  if(bg.mover_reach[i]>=0)
   log_printf(" switch_to_way %ld ticks%s",(long)bg.mover_reach[i],bg.mover_late[i] ? " (late: past travel and return)" : "");
  if(bg.mover_shut[i] && v->ntrig)log_printf(" shut (no switch a start gets to)");
  log_printf("\n"); log_flush();
 }
 for(i=0;i<bg.spawns;++i) {
  if(bg.spawn_node[i]<0)continue;
  bg_flood(&s,bg.spawn_node[i],0);
  {
   int32_t k,n=0;
   for(k=0;k<bg.nodes;++k)n+=bg_flood_cost(&s,k)>=0;
   log_printf("bots-start: %s start %ld at %ld,%ld node %ld sector %d reaches %ld of %ld nodes\n",map,(long)i,(long)bg.spawn[i].x,
              (long)bg.spawn[i].y,(long)bg.spawn_node[i],bg.node[bg.spawn_node[i]].sector,(long)n,(long)bg.nodes);
  }
  for(j=0;j<n_targets;++j) {
   int32_t n=j<bg.items ? bg.item_node[j] : bg.spawn_node[j-bg.items];
   if(n<0 || bg_flood_cost(&s,n)<0)++fail[j];
  }
 }
 for(j=0;j<n_targets;++j) {
  int32_t n=j<bg.items ? bg.item_node[j] : bg.spawn_node[j-bg.items];
  const char *what=j<bg.items ? "item" : "spawn"; int32_t idx=j<bg.items ? j : j-bg.items;
  int32_t x=j<bg.items ? bg.item[j].x : bg.spawn[idx].x,y=j<bg.items ? bg.item[j].y : bg.spawn[idx].y;
  int32_t z=j<bg.items ? bg.item[j].z : bg.spawn[idx].z;
  int16_t sec=j<bg.items ? bg.item[j].sector : bg.spawn[idx].sector;
  if(j<bg.items) {
   log_printf("bots-item: %s %ld cls %d id %d at %ld,%ld,%ld sector %d node %ld reached from %ld of %ld starts\n",map,(long)j,
              bg.item[j].cls,bg.item[j].id,(long)x,(long)y,(long)z,sec,(long)n,(long)(bg.spawns-(int32_t)fail[j]),(long)bg.spawns);
   log_flush();
  }
  if(!fail[j])continue;
  ++bad; log_flush();   /* a line per target: the log ring holds fewer */
  if(n<0) {
   int32_t bs=blocking_sprite_at(x,y,z);
   log_printf("bots-check: %s %s %ld (cls %d id %d) at %ld,%ld,%ld sector %d: no standing point (",map,what,(long)idx,
              j<bg.items ? bg.item[j].cls : -1,j<bg.items ? bg.item[j].id : -1,(long)x,(long)y,(long)z,sec);
   if(bs>=0)
    log_printf("inside blocking sprite %ld, picnum %d, cstat %d, clipdist %d, statnum %d, at %ld,%ld: a body in it walks out, none "
               "walks in)\n",(long)bs,sprite[bs].picnum,sprite[bs].cstat,sprite[bs].clipdist,sprite[bs].statnum,(long)sprite[bs].x,
               (long)sprite[bs].y);
   else log_printf("a body does not fit or stand unhurt there)\n");
   continue;
  }
  {
   /* the nearest point reached from the first start that fails */
   int32_t k,best=-1,bd=0x7fffffff,m=bg.sector_mover[bg.node[n].sector];
   for(i=0;i<bg.spawns;++i) {
    if(bg.spawn_node[i]<0)continue;
    bg_flood(&s,bg.spawn_node[i],0);
    if(bg_flood_cost(&s,n)<0)break;
   }
   for(k=0;k<bg.nodes;++k)if(bg_flood_cost(&s,k)>=0) {
    int32_t d=dist2d(bg.node[k].x-bg.node[n].x,bg.node[k].y-bg.node[n].y);
    if(d<bd) { bd=d; best=k; }
   }
   log_printf("bots-check: %s %s %ld (cls %d id %d) sector %d node %ld unreachable from %lu of %ld starts: ",map,what,(long)idx,
              j<bg.items ? bg.item[j].cls : -1,j<bg.items ? bg.item[j].id : -1,sec,(long)n,(unsigned long)fail[j],(long)bg.spawns);
   /* the part of the map the target is in: a moving (sliding, rotating,
    * path) sector at its edge is the only way left to try */
   int32_t mv=-1,shut=-1; int need=bg.node[n].mstate;   /* the state of mover m the target needs */
   if(!(m>=0 && !openable(m,need))) {
    bg_search_t r; int32_t w;
    bg_search_alloc(&r); bg_flood(&r,n,0);
    for(k=0;k<bg.nodes && mv<0;++k)if(bg_flood_cost(&r,k)>=0) {
     int16_t sc=bg.node[k].sector; int32_t e2=sector[sc].wallptr+sector[sc].wallnum;
     for(w=sector[sc].wallptr;w<e2 && mv<0;++w) {
      int16_t ns=wall[w].nextsector; int32_t mm=ns>=0 ? bg.sector_mover[ns] : -1;
      if(mm>=0 && is_door_lift(mm) && !openable(mm,1) && shut<0 && bg_flood_cost(&s,k)<0)shut=mm;   /* a door into it that no bot input opens */
      if(mm>=0 && (((bg.mover[mm].kind==GAME_BOT_MOVER_SLIDE || bg.mover[mm].kind==GAME_BOT_MOVER_ROTATE) && !bg.slide[mm].ok) ||
                   bg.mover[mm].kind==GAME_BOT_MOVER_PATH) && bg_flood_cost(&s,k)<0) {
       /* only a mover no start reaches the other side of */
       int32_t j2,e3=sector[ns].wallptr+sector[ns].wallnum,w2,out=0;
       for(w2=sector[ns].wallptr;w2<e3 && !out;++w2) {
        int16_t os=wall[w2].nextsector;
        if(os<0 || os==sc)continue;
        for(j2=0;j2<bg.nodes && !out;++j2)if(bg.node[j2].sector==os && bg_flood_cost(&s,j2)>=0)out=1;
       }
       if(out)mv=mm;
      }
     }
    }
    bg_search_free(&r);
   }
   if(mv<0 && shut>=0 && !(m>=0 && !openable(m,need))) { m=shut; need=1; }
   if(mv>=0)
    log_printf("behind moving sector %d (mover %ld, kind %d, trigger %d): its way across is not a walk, and game_bot_mover_set "
               "does not move it to an end state to ride\n",bg.mover[mv].sector,(long)mv,bg.mover[mv].kind,bg.mover[mv].trigger);
   else if(m>=0 && bg.mover_late[m])
    log_printf("behind mover %ld (kind %d) that only switches elsewhere move and that comes back by itself: its nearest switch is "
               "%ld ticks of path from the way in, longer than its travel and stay (%ld and %ld ticks)\n",(long)m,bg.mover[m].kind,
               (long)bg.mover_reach[m],(long)bg.mover[m].travel_ticks,(long)bg.mover[m].return_ticks);
   else if(m>=0 && !openable(m,need) && bg.mover_shut[m] && bg.mover[m].ntrig)
    log_printf("behind mover %ld (kind %d, trigger %d, %d switches of kinds %d...) whose switches no start gets to: past the mover "
               "itself, or out of a body's USE reach (shot)\n",(long)m,bg.mover[m].kind,bg.mover[m].trigger,bg.mover[m].ntrig,
               bg.mover[m].trig_kind[0]);
   else if(m>=0 && !openable(m,need))
    log_printf("behind mover %ld (kind %d, trigger %d, %d switches of kinds %d...) that no bot input operates\n",(long)m,bg.mover[m].kind,
               bg.mover[m].trigger,bg.mover[m].ntrig,bg.mover[m].ntrig ? bg.mover[m].trig_kind[0] : -1);
   else if(best>=0) {
    int32_t cz,fz;
    getzsofslope(bg.node[n].sector,bg.node[n].x,bg.node[n].y,&cz,&fz);
    if(bg.node[best].z-bg.node[n].z>bg.body.jump_up+bg.body.step_up)log_printf("needs a climb higher than a jump: ");
    else if(bg.node[n].flags&BGN_WATER)log_printf("under water, no way down the probe found: ");
    else if(bg.node[n].flags&BGN_CROUCH)
     log_printf("in a space lower than a standing body (%ld from floor to ceiling, height %ld) that no probed crouch, or jump "
                "and crouch in the air, gets into: ",(long)(fz-cz),(long)bg.body.height_stand);
   else {
    /* a way out of here past a mover, probed in its moved state, and
     * none in: the mover's swing (a rotating door) lets a body out only */
    uint32_t k3; int32_t om=-1;
    for(k3=0;k3<bg.node[n].nedge && om<0;++k3)if(bg.edge[bg.node[n].edge0+k3].mover>=0)om=bg.edge[bg.node[n].edge0+k3].mover;
    if(om>=0)
     log_printf("a body gets out of here past mover %ld (kind %d) in its moved state, and no probe in either of its states "
                "gets in: ",(long)om,bg.mover[om].kind);
   }
    log_printf("nearest reached point %ld units away, rise %ld (step_up %ld, jump_up %ld; z down positive)\n",(long)bd,
               (long)(bg.node[best].z-bg.node[n].z),(long)bg.body.step_up,(long)bg.body.jump_up);
   }
   else log_printf("nothing reached\n");
  }
 }
 log_printf("bots-check: %s nodes=%ld edges=%ld items=%ld spawns=%ld unreachable=%ld build_ms=%lu cached=%d reach_classes=%lx\n",map,
            (long)bg.nodes,(long)bg.edges,(long)bg.items,(long)bg.spawns,(long)bad,(unsigned long)bg.build_ms,bg.cached,
            (unsigned long)bg.reach_classes);
 log_flush();
 bg_search_free(&s);
 free(fail);
 return bad;
}
