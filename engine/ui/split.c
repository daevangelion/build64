/* SPDX-License-Identifier: MIT */
/* Code unit `split` (engine/render/split.h): the front end's game tick in a
 * match (engine/ui/ui.c): player k reads pad k, any player's START pauses
 * (that player's pad then runs the pause menu), buttons held when play
 * started reach the game once let go, the options (layout, turn and look
 * speed) apply to every player. */
#include "b64/ui.h"
#include "b64/in.h"
#include "engine/core/log.h"
#include "engine/render/split.h"
#if B64_PC
#include "engine/core/sys.h"
#endif
static b64_input_t pad_of(const b64_route_t *route,unsigned port)
{
 if(route->pads)return route->inputs[port];
 return b64_input_read(port);
}
void split_pads(split_pads_t *a)
{
 split_pad_state_t *s=a->state; const b64_ui_options_t *o=&b64_ui.options;
 b64_input_t pads[GAME_PLAYERS_MAX]; int32_t k,n=a->players;
 for(k=0;k<n;++k)pads[k]=k ? pad_of(a->route,(unsigned)k) : a->pad0;
 if(s->fresh) {
  for(k=0;k<GAME_PLAYERS_MAX;++k) { s->held[k]=k<n ? pads[k].buttons : 0; s->latched[k]=s->held[k]; s->game[k]=0; }
  s->fresh=0;
 }
 a->paused=-1;
 for(k=0;k<n;++k) {
  uint16_t down=(uint16_t)(pads[k].buttons&~s->held[k]);
  s->held[k]=pads[k].buttons; s->latched[k]&=pads[k].buttons;
  if(a->paused<0 && (down&B64_PAD_START)) { a->paused=k; a->pad=pads[k]; }
 }
 if(a->paused>=0) {
  log_printf("ui: player %ld paused at game tick %lu\n",(long)a->paused+1,(unsigned long)a->game_tick);
  return;
 }
 for(k=0;k<n;++k) {
  b64_input_t pad=pads[k];
  uint16_t b=pad.buttons&(uint16_t)~s->latched[k]&(uint16_t)~B64_PAD_START;
  if(o->layout==1) {
   uint16_t z=b&B64_PAD_Z,r=b&B64_PAD_R;
   b=(uint16_t)((b&~(B64_PAD_Z|B64_PAD_R))|(z ? B64_PAD_R : 0)|(r ? B64_PAD_Z : 0));
  }
  pad.buttons=b;
  b64_input_game(pad,s->game[k],&a->in[k]); s->game[k]=b;
  a->in[k].turn=a->in[k].turn*(int32_t)o->turn/5;
  a->in[k].look=a->in[k].look*(int32_t)o->look/5;
#if B64_PC
  if(!a->route->pads)sys_pad_game((unsigned)k,&a->in[k]);
#endif
 }
}
