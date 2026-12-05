/* SPDX-License-Identifier: MIT */
/* PC input (engine/core/sys.h): the keyboard, the mouse and an SDL game
 * controller as pad 0 (the menus and the game read it through the pad's
 * mapping, docs/controls.md), plus what a pad cannot carry (sys_pad_game):
 * the mouse's turn and look, the controller's strafe stick, the number
 * keys' weapons. A key or button pressed and let go between two reads
 * still reaches the next tick, as on the cart (sys_pad_read).
 *
 *   W/S, Up/Down        stick up/down (forward, back; menus up/down)
 *   Left/Right          stick left/right (turn; menus left/right)
 *   A/D                 C-left/C-right (strafe)
 *   PageUp/PageDown     C-up/C-down (look; Home or End both: centre)
 *   mouse left, RCtrl   Z (fire)         mouse right, F   R (alt fire)
 *   Space, Enter        A (jump; menus select)
 *   E                   B (use)          Backspace        B (menus back)
 *   LCtrl, C            L (crouch)
 *   Q, wheel down       D-left (previous weapon)
 *   Tab, wheel up       D-right (next weapon)
 *   [ / ]               D-up / D-down (previous item / use item)
 *   Esc                 START (pause, menus)
 *   1..9, 0             weapon 1..10
 * Controller: left stick forward and strafe, right stick turn and look,
 * right trigger Z, left trigger R, A jump (menus select), X or B use (menus
 * back), right stick press crouch, shoulders previous/next weapon, D-pad,
 * Start or Back.
 * Text (the front end's server screen, engine/ui/online.h sys_text_read):
 * the keyboard's printable characters, Backspace '\b', Enter '\r', Esc 27.
 * Test tooling (b64-pc --input-route): online, every usercmd is player K's
 * input of a compiled route at the usercmd's stamp (the server tick it is
 * for: route tick stamp + 1; b64_qw_call.cmd_input, as b64-host --client),
 * its input runs or else port K's pad events, in place of the keyboard,
 * mouse and controller; so a scripted session replays alike whatever the
 * join timing. */
#include <string.h>
#include <SDL.h>
#include "b64/in.h"
#include "b64/route.h"
#include "engine/net/qw_client.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/ui/online.h"
#include "plat/sdl/pc.h"
typedef struct { SDL_Scancode key; uint16_t button; } key_map_t;
static const key_map_t keys[]={
 {SDL_SCANCODE_A,B64_PAD_C_LEFT},{SDL_SCANCODE_D,B64_PAD_C_RIGHT},
 {SDL_SCANCODE_PAGEUP,B64_PAD_C_UP},{SDL_SCANCODE_PAGEDOWN,B64_PAD_C_DOWN},
 {SDL_SCANCODE_HOME,B64_PAD_C_UP|B64_PAD_C_DOWN},{SDL_SCANCODE_END,B64_PAD_C_UP|B64_PAD_C_DOWN},
 {SDL_SCANCODE_RCTRL,B64_PAD_Z},{SDL_SCANCODE_F,B64_PAD_R},
 {SDL_SCANCODE_SPACE,B64_PAD_A},{SDL_SCANCODE_RETURN,B64_PAD_A},{SDL_SCANCODE_KP_ENTER,B64_PAD_A},
 {SDL_SCANCODE_E,B64_PAD_B},{SDL_SCANCODE_BACKSPACE,B64_PAD_B},
 {SDL_SCANCODE_LCTRL,B64_PAD_L},{SDL_SCANCODE_C,B64_PAD_L},
 {SDL_SCANCODE_Q,B64_PAD_LEFT},{SDL_SCANCODE_TAB,B64_PAD_RIGHT},
 {SDL_SCANCODE_LEFTBRACKET,B64_PAD_UP},{SDL_SCANCODE_RIGHTBRACKET,B64_PAD_DOWN},
 {SDL_SCANCODE_ESCAPE,B64_PAD_START}
};
typedef struct { SDL_GameControllerButton b; uint16_t button; } pad_map_t;
static const pad_map_t pads[]={
 {SDL_CONTROLLER_BUTTON_A,B64_PAD_A},{SDL_CONTROLLER_BUTTON_X,B64_PAD_B},{SDL_CONTROLLER_BUTTON_B,B64_PAD_B},
 {SDL_CONTROLLER_BUTTON_RIGHTSTICK,B64_PAD_L},
 {SDL_CONTROLLER_BUTTON_LEFTSHOULDER,B64_PAD_LEFT},{SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,B64_PAD_RIGHT},
 {SDL_CONTROLLER_BUTTON_DPAD_UP,B64_PAD_UP},{SDL_CONTROLLER_BUTTON_DPAD_DOWN,B64_PAD_DOWN},
 {SDL_CONTROLLER_BUTTON_DPAD_LEFT,B64_PAD_LEFT},{SDL_CONTROLLER_BUTTON_DPAD_RIGHT,B64_PAD_RIGHT},
 {SDL_CONTROLLER_BUTTON_START,B64_PAD_START},{SDL_CONTROLLER_BUTTON_BACK,B64_PAD_START}
};
static SDL_GameController *controller;
/* Buttons that went down since the last read; mouse motion and wheel since
 * the last read, then of the tick read last. */
static uint16_t latched;
static int32_t mouse_dx,mouse_dy,tick_dx,tick_dy,tick_strafe,tick_look;
static uint8_t weapon,tick_weapon;
static int captured;
/* Typed since the last sys_text_read (the rest of a burst is dropped). */
static char text[16];
static uint32_t text_count;
static b64_route_t input_route;
static unsigned input_slot;
static uint32_t input_next;
static uint16_t input_held;
static int input_on;
static b64_input_t input_p0;
static void stamp_input(uint32_t tick,game_input_t *in)
{
 b64_route_t *r=&input_route; uint32_t t=tick+1u;
 if(r->runs) { b64_route_game_input(r,r->run_count[input_slot] ? input_slot : 0u,t,in); return; }
 while(input_next<t)input_p0=b64_route_tick(r,input_next++);
 { b64_input_t pad=input_slot ? r->inputs[input_slot] : input_p0; b64_input_game(pad,input_held,in); input_held=pad.buttons; }
}
void pc_input_route(const uint8_t *data,uint32_t bytes,unsigned slot)
{
 if(b64_route_open(&input_route,data,bytes) || slot>=B64_ROUTE_PORTS)sys_error("pc: --input-route: invalid route or slot");
 input_slot=slot; input_on=1; b64_qw_call.cmd_input=stamp_input;
}
static void text_put(char c) { if(text_count<sizeof(text))text[text_count++]=c; }
uint32_t sys_text_read(char *out,uint32_t capacity)
{
 uint32_t n=text_count<capacity ? text_count : capacity;
 memcpy(out,text,n); text_count=0;
 return n;
}
void pc_input_boot(void)
{
 int i;
 SDL_StartTextInput();
 for(i=0;i<SDL_NumJoysticks() && !controller;++i)
  if(SDL_IsGameController(i) && (controller=SDL_GameControllerOpen(i)))
   log_printf("pc: controller %s\n",SDL_GameControllerName(controller));
}
void pc_input_capture(int on)
{
 captured=on && SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE)==0;
 if(!on)SDL_SetRelativeMouseMode(SDL_FALSE);
 mouse_dx=mouse_dy=0;
}
static uint16_t key_buttons(SDL_Scancode k)
{
 unsigned i; uint16_t b=0;
 for(i=0;i<sizeof(keys)/sizeof(keys[0]);++i)if(keys[i].key==k)b|=keys[i].button;
 return b;
}
static uint16_t pad_button(int b)
{
 unsigned i; uint16_t out=0;
 for(i=0;i<sizeof(pads)/sizeof(pads[0]);++i)if((int)pads[i].b==b)out|=pads[i].button;
 return out;
}
void pc_input_event(const SDL_Event *e)
{
 switch(e->type) {
 case SDL_KEYDOWN:
  if(e->key.keysym.scancode==SDL_SCANCODE_BACKSPACE)text_put('\b');
  else if(e->key.keysym.scancode==SDL_SCANCODE_RETURN || e->key.keysym.scancode==SDL_SCANCODE_KP_ENTER)text_put('\r');
  else if(e->key.keysym.scancode==SDL_SCANCODE_ESCAPE)text_put(27);
  if(e->key.repeat)break;
  if(e->key.keysym.scancode==SDL_SCANCODE_F10) { pc_input_capture(!captured); break; }
  latched|=key_buttons(e->key.keysym.scancode);
  if(e->key.keysym.scancode>=SDL_SCANCODE_1 && e->key.keysym.scancode<=SDL_SCANCODE_0)
   weapon=(uint8_t)(e->key.keysym.scancode-SDL_SCANCODE_1+1);
  break;
 case SDL_TEXTINPUT: {
  const char *s=e->text.text;
  for(;*s;++s)if(*s>=32 && *s<127)text_put(*s);
  break;
 }
 case SDL_MOUSEBUTTONDOWN:
  if(!captured) { pc_input_capture(1); break; }
  if(e->button.button==SDL_BUTTON_LEFT)latched|=B64_PAD_Z;
  if(e->button.button==SDL_BUTTON_RIGHT)latched|=B64_PAD_R;
  break;
 case SDL_MOUSEMOTION:
  if(captured) { mouse_dx+=e->motion.xrel; mouse_dy+=e->motion.yrel; }
  break;
 case SDL_MOUSEWHEEL:
  if(e->wheel.y>0)latched|=B64_PAD_RIGHT;
  if(e->wheel.y<0)latched|=B64_PAD_LEFT;
  break;
 case SDL_CONTROLLERBUTTONDOWN:
  latched|=pad_button(e->cbutton.button);
  break;
 case SDL_CONTROLLERDEVICEADDED:
  if(!controller && (controller=SDL_GameControllerOpen(e->cdevice.which)))
   log_printf("pc: controller %s\n",SDL_GameControllerName(controller));
  break;
 case SDL_CONTROLLERDEVICEREMOVED:
  if(controller && SDL_GameControllerGetAttached(controller)==SDL_FALSE) { SDL_GameControllerClose(controller); controller=NULL; }
  break;
 case SDL_WINDOWEVENT:
  if(e->window.event==SDL_WINDOWEVENT_FOCUS_LOST)pc_input_capture(0);
  break;
 default: break;
 }
}
/* A controller axis as -80..80 (up and right positive for `up`). */
static int axis(SDL_GameControllerAxis a,int up)
{
 int v=SDL_GameControllerGetAxis(controller,a);
 v=v*80/32767;
 if(up)v=-v;
 return v<-80 ? -80 : v>80 ? 80 : v;
}
void sys_pad_boot(void) { }
uint32_t sys_pad_connected(void) { return 1u; }
void sys_pad_read(unsigned port,b64_pad_t *p)
{
 const Uint8 *k=SDL_GetKeyboardState(NULL); Uint32 mouse=SDL_GetMouseState(NULL,NULL);
 unsigned i; int x=0,y=0;
 memset(p,0,sizeof(*p));
 if(port)return;
 tick_dx=tick_dy=tick_strafe=tick_look=0; tick_weapon=0;
 for(i=0;i<sizeof(keys)/sizeof(keys[0]);++i)if(k[keys[i].key])p->buttons|=keys[i].button;
 if(captured && (mouse&SDL_BUTTON(SDL_BUTTON_LEFT)))p->buttons|=B64_PAD_Z;
 if(captured && (mouse&SDL_BUTTON(SDL_BUTTON_RIGHT)))p->buttons|=B64_PAD_R;
 if(k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP])y+=80;
 if(k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN])y-=80;
 if(k[SDL_SCANCODE_LEFT])x-=80;
 if(k[SDL_SCANCODE_RIGHT])x+=80;
 if(controller) {
  int b;
  for(b=0;b<SDL_CONTROLLER_BUTTON_MAX;++b)if(SDL_GameControllerGetButton(controller,(SDL_GameControllerButton)b))p->buttons|=pad_button(b);
  if(SDL_GameControllerGetAxis(controller,SDL_CONTROLLER_AXIS_TRIGGERRIGHT)>16384)p->buttons|=B64_PAD_Z;
  if(SDL_GameControllerGetAxis(controller,SDL_CONTROLLER_AXIS_TRIGGERLEFT)>16384)p->buttons|=B64_PAD_R;
  if(!y)y=axis(SDL_CONTROLLER_AXIS_LEFTY,1);
  if(!x)x=axis(SDL_CONTROLLER_AXIS_RIGHTX,0);
  /* strafe: positive moves left; look: up positive */
  tick_strafe=-axis(SDL_CONTROLLER_AXIS_LEFTX,0)*2048/80;
  tick_look=axis(SDL_CONTROLLER_AXIS_RIGHTY,1);
  if(tick_strafe>-180 && tick_strafe<180)tick_strafe=0;
  if(tick_look>-8 && tick_look<8)tick_look=0;
 }
 p->buttons|=latched; latched=0;
 p->x=(int8_t)x; p->y=(int8_t)y;
 tick_dx=mouse_dx; tick_dy=mouse_dy; mouse_dx=mouse_dy=0;
 tick_weapon=weapon; weapon=0;
}
void sys_pad_game(unsigned port,game_input_t *in)
{
 int32_t strafe,look=pc_options.mouse_invert ? tick_dy : -tick_dy;
 if(port)return;
 /* the usercmds come from the route (stamp_input) */
 if(input_on) { memset(in,0,sizeof(*in)); return; }
 in->turn+=tick_dx*pc_options.mouse_turn_q16;
 in->look+=look*pc_options.mouse_look_q16+tick_look*(4<<16)/80;
 strafe=in->strafe+tick_strafe;
 in->strafe=(int16_t)(strafe>2048 ? 2048 : strafe<-2048 ? -2048 : strafe);
 if(tick_weapon)in->weapon=tick_weapon;
}
