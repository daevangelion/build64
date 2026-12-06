/* SPDX-License-Identifier: MIT */
/* eng_msg and the message lines it feeds (docs/specs/blood-view.md 5.7,
 * default behaviour): a ring of 32 messages; each drawn frame shows, of
 * the live ones, the MSG_LINES of highest priority (newest first within a
 * priority), oldest at the top, in the UI section's message font
 * (docs/formats/n64-ui.md). A message's add time is the presentation clock
 * of the first frame drawn after it was added (the game adds messages in
 * its ticks, the clock comes with the frame's view). Resident: messages
 * are drawn during play, when code unit `front` is not loaded. */
#include <string.h>
#include "b64/eng.h"
#include "b64/game.h"
#include "b64/ui.h"
#include "b64/mem.h"
#include "b64/tiles.h"
#include "b64/render.h"
#include "b64/net.h"
#include "engine/ui/front.h"
#include "engine/ui/msg.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "b64/code.h"
#include "engine/code/boot.h"
#define STORE 32u
#define TEXT 81u        /* 80 characters (5.7) and the NUL */
#define HEADER 32u
#define TEXT_STAT 26    /* 16 + 8 + 2: corner origin (blood-view.md 5.1, 6) */
enum { EMPTY, WAITING, LIVE };   /* WAITING: added, no frame drawn since */
/* to: the player whose view shows it, ALL for every view (eng_msg_to). */
#define ALL 0xffu
typedef struct { int32_t priority, added; uint32_t seq; uint8_t pal, state, to; char text[TEXT]; } msg_t;
static msg_t *store;
static msg_queue_t mq;
msg_queue_t *msg_queue(void) { return &mq; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
void b64_msg_boot(void)
{
 store=b64_mem_alloc(B64_MEM_render,STORE*sizeof(*store));
 memset(store,0,STORE*sizeof(*store));
}
/* Boot only (b64_play_boot, the server's): code unit init. */
void b64_msg_begin(void) { (void)code_run("init",INIT_OP_MSG_BEGIN); }
void b64_msg_clear(void)
{
 uint32_t i;
 for(i=0;i<STORE;++i)store[i].state=EMPTY;
}
void b64_msg_preload(void)
{
 unsigned g;
 if(!mq.font)return;
 /* Kept for the map: the game's own preloads after this may fill the arena. */
 for(g=0;g<mq.font[2];++g)if(mq.font[8+g])(void)b64_tile_keep((int32_t)be16(mq.font)+(int32_t)g);
}
void eng_msg_to(int32_t player,const char *text,int32_t pal,int32_t priority)
{
 msg_t *m; uint32_t n=0;
 if(!store)sys_error("eng_msg before the engine's boot");
 /* Online matches have up to 8 players; split screen keeps 4. */
 if(player<-1 || player>=(b64_qw_online ? GAME_NET_PLAYERS_MAX : GAME_PLAYERS_MAX))
  sys_error("eng_msg_to: player %ld",(long)player);
#ifdef B64_HOST
 /* the online server (host only) sends it to that player's client (net-qw.md 4.6) */
 if(b64_qw_capture)b64_qw_capture->msg(player,text,pal,priority);
#endif
 m=&store[mq.next];
 mq.next=(mq.next+1u)%STORE;
 if(text)while(n<TEXT-1u && text[n]) { m->text[n]=text[n]; ++n; }
 m->text[n]=0;
 m->pal=(uint8_t)(pal<0 || pal>255 ? 0 : pal); m->priority=priority; m->seq=++mq.seq; m->state=WAITING;
 m->to=player<0 ? ALL : (uint8_t)player;
 if(player<0)log_printf("msg: pal=%ld priority=%ld \"%s\"\n",(long)pal,(long)priority,m->text);
 else log_printf("msg: to=%ld pal=%ld priority=%ld \"%s\"\n",(long)player,(long)pal,(long)priority,m->text);
}
void eng_msg(const char *text,int32_t pal,int32_t priority) { eng_msg_to(-1,text,pal,priority); }
/* a shown before b: higher priority, then added later (5.7). */
static int above(const msg_t *a,const msg_t *b)
{
 if(a->priority!=b->priority)return a->priority>b->priority;
 if(a->added!=b->added)return a->added>b->added;
 return a->seq>b->seq;
}
int32_t b64_msg_left=-1;
void b64_msg_draw(int32_t clock,int32_t player,int32_t layout)
{
 const msg_t *pick[MSG_LINES_MAX]; int32_t n=0,k,shade,first,lines=mq.lines,e[4]; uint32_t i;
 /* A split view shows fewer lines (D23's compact and small HUDs): 2 in a
  * half, 1 in a quarter. Each glyph is a picture of the view's 2D layer,
  * every view draws its own: bb1 4 views spent 2.6 ms a frame on 2
  * lines a quarter. */
 if(layout==GAME_LAYOUT_HALF && lines>2)lines=2;
 else if(layout==GAME_LAYOUT_QUARTER && lines>1)lines=1;
 for(i=0;i<STORE;++i) {
  msg_t *m=&store[i]; int32_t age;
  if(m->state==WAITING) { m->added=clock; m->state=LIVE; }
  if(m->state!=LIVE)continue;
  age=clock-m->added;
  if(age<0 || age>=mq.time) { m->state=EMPTY; continue; }
  if(m->to!=ALL && m->to!=(uint32_t)player)continue;
  /* Keep the best `lines`, best first. */
  for(k=n<lines ? n++ : n;k>0 && above(m,pick[k-1]);--k)if(k<lines)pick[k]=pick[k-1];
  if(k<lines)pick[k]=m;
 }
 if(!mq.font || !n)return;
 /* SCREEN EDGE: the lines' corner moves in by the view's inset (across at
  * least the VI's hidden columns); a centred line stays inside it */
 b64_draw2d_inset(e);
 /* Shown oldest at the top: the picks by add time. */
 for(i=1;i<(uint32_t)n;++i) {
  const msg_t *m=pick[i];
  for(k=(int32_t)i;k>0 && (pick[k-1]->added>m->added || (pick[k-1]->added==m->added && pick[k-1]->seq>m->seq));--k)pick[k]=pick[k-1];
  pick[k]=m;
 }
 first=(int32_t)be16(mq.font);
 shade=mq.step*n<mq.top ? mq.step*n : mq.top;
 for(k=0;k<n;++k,shade-=mq.spread/n) {
  /* one glyph height apart (b64_draw2d_rows: on the 640x400 screen too) */
  const unsigned char *c=(const unsigned char *)pick[k]->text; int32_t x=mq.x+e[0],y=mq.y+e[1]+k*b64_draw2d_rows(mq.font[4]);
#if B64_UI_EXT
  if(mq.align) {   /* centred on x (n64-ui.md 6.1, MSG_ALIGN) */
   int32_t w=0,r=(layout==GAME_LAYOUT_QUARTER ? B64_WIDTH/2 : B64_WIDTH)-e[2]; const unsigned char *t;   /* r: the view's inset right edge (a quarter view is 160 wide) */
   for(t=c;*t;++t) { unsigned g=((unsigned)*t-32u)&127u; if(g<mq.font[2] && mq.font[8+g])w+=mq.font[8+g]+mq.font[3]; }
   w=w>0 ? w-mq.font[3] : 0;
   x=mq.x-w/2;
   if(x+w>r)x=r-w;
   if(x<e[0])x=e[0];
  }
#endif
  if(b64_msg_left<0 || x+b64_draw2d_left()<b64_msg_left)b64_msg_left=x+b64_draw2d_left();
  for(;*c;++c) {
   unsigned g=((unsigned)*c-32u)&127u;
   if(g>=mq.font[2] || !mq.font[8+g])continue;
   eng_rotatesprite(ENG_2D_HUD_TOP|B64_DRAW2D_PLACED,x<<16,y<<16,65536,0,first+(int32_t)g,shade<-128 ? -128 : shade,
                    pick[k]->pal,TEXT_STAT,0,0,319,239);
   x+=mq.font[8+g]+mq.font[3];
  }
 }
}
