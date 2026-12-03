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
#include "engine/ui/front.h"
#include "engine/ui/msg.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define STORE 32u
#define TEXT 81u        /* 80 characters (5.7) and the NUL */
#define LINES_MAX 16u   /* the message-count option's range (5.7) */
#define HEADER 32u
#define FONT 104u
#define GLYPHS 96u
#define STYLE 8u
#define TEXT_STAT 26    /* 16 + 8 + 2: corner origin (blood-view.md 5.1, 6) */
enum { EMPTY, WAITING, LIVE };   /* WAITING: added, no frame drawn since */
/* to: the player whose view shows it, ALL for every view (eng_msg_to). */
#define ALL 0xffu
typedef struct { int32_t priority, added; uint32_t seq; uint8_t pal, state, to; char text[TEXT]; } msg_t;
static msg_t *store;
static struct { uint32_t next, seq; const uint8_t *font; int32_t x, y, lines, time, top, step, spread; } mq;
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
void b64_msg_boot(void)
{
 store=b64_mem_alloc(B64_MEM_render,STORE*sizeof(*store));
 memset(store,0,STORE*sizeof(*store));
}
void b64_msg_begin(void)
{
 const uint8_t *s=b64_ui.section; uint32_t bytes,fonts,styles,layout; const uint8_t *st,*lay;
 mq.font=NULL;
 if(!s) { log_printf("msg: the pack has no UI section: messages are logged, not drawn\n"); return; }
 bytes=be16(s+6); fonts=be16(s+10); styles=be16(s+18); layout=be16(s+22);
 if(memcmp(s,"B64U",4) || be16(s+4)!=1u || bytes>b64_ui.section_bytes || styles<=ST_MESSAGE || layout<=L_MSG_SHADE_SPREAD ||
    be16(s+16)+STYLE*styles>bytes || be16(s+20)+2u*layout>bytes || be16(s+8)+FONT*fonts>bytes)
  sys_error("msg: bad UI section for messages");
 st=s+be16(s+16)+STYLE*ST_MESSAGE; lay=s+be16(s+20);
 if(st[0]>=fonts)sys_error("msg: bad UI section for messages");
 mq.font=s+be16(s+8)+FONT*st[0];
 if(mq.font[2]>GLYPHS)sys_error("msg: bad UI section for messages");
#define L(id) ((int32_t)(int16_t)be16(lay+2u*(id)))
 mq.x=L(L_MSG_X); mq.y=L(L_MSG_Y); mq.lines=L(L_MSG_LINES); mq.time=L(L_MSG_TIME);
 mq.top=L(L_MSG_SHADE_TOP); mq.step=L(L_MSG_SHADE_STEP); mq.spread=L(L_MSG_SHADE_SPREAD);
#undef L
 if(mq.lines<1 || mq.lines>(int32_t)LINES_MAX || mq.time<1 || mq.spread<0)sys_error("msg: bad UI section for messages");
 log_printf("msg: font first=%lu lines=%ld time=%ld at %ld,%ld\n",(unsigned long)be16(mq.font),(long)mq.lines,(long)mq.time,
            (long)mq.x,(long)mq.y);
}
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
 if(player<-1 || player>=GAME_PLAYERS_MAX)sys_error("eng_msg_to: player %ld",(long)player);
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
void b64_msg_draw(int32_t clock,int32_t player,int32_t layout)
{
 const msg_t *pick[LINES_MAX]; int32_t n=0,k,shade,first,lines=mq.lines; uint32_t i;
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
 /* Shown oldest at the top: the picks by add time. */
 for(i=1;i<(uint32_t)n;++i) {
  const msg_t *m=pick[i];
  for(k=(int32_t)i;k>0 && (pick[k-1]->added>m->added || (pick[k-1]->added==m->added && pick[k-1]->seq>m->seq));--k)pick[k]=pick[k-1];
  pick[k]=m;
 }
 first=(int32_t)be16(mq.font);
 shade=mq.step*n<mq.top ? mq.step*n : mq.top;
 for(k=0;k<n;++k,shade-=mq.spread/n) {
  const unsigned char *c=(const unsigned char *)pick[k]->text; int32_t x=mq.x,y=mq.y+k*mq.font[4];
  for(;*c;++c) {
   unsigned g=((unsigned)*c-32u)&127u;
   if(g>=mq.font[2] || !mq.font[8+g])continue;
   eng_rotatesprite(ENG_2D_HUD_TOP,x<<16,y<<16,65536,0,first+(int32_t)g,shade<-128 ? -128 : shade,pick[k]->pal,TEXT_STAT,
                    0,0,319,239);
   x+=mq.font[8+g]+mq.font[3];
  }
 }
}
