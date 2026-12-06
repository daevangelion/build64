/* SPDX-License-Identifier: MIT */
/* The PC build's main (docs/BUILDING.md 7): the engine and the game of the
 * host build in an SDL2 window drawn through OpenGL (plat/sdl/gl.c), the
 * cart's data read from the ROM file as the host does (--cart).
 *
 * Without --route it plays the route linked in (SCENE, by default the
 * shipping cart's front end, test/scenes/cart-blood.route) as the cart
 * does outside the test harness: real time at the 30 Hz tick
 * (engine/core/frame.h; up to B64_PACE_BATCH ticks back to back after a
 * slow frame), one render of the latest state after each loop's ticks
 * (the engine has no render interpolation), the pads read from the
 * keyboard, mouse and controller, sound through the audio device.
 *
 * With --route FILE it runs that scene as the host does (plat/host/main.c):
 * no clock, --batch ticks per render (default 1), pictures at the scene's
 * shots (--shot), the end after its ticks, and a `pc-frames:` line with the
 * render times (b64_scene_draw, including the GPU with --finish).
 *
 * Online play (docs/design/net-qw.md, D26): the front end's JOIN SERVER, or
 * --connect HOST:PORT [--name NAME] straight from the start (the route must
 * be a front-end scene). The link is direct UDP to the server
 * (B64_NET_UDP, plat/host/net.c); with B64_NET_SOCKET=PATH (and no
 * --connect) it is the SummerCart64's byte stream to tools/net/bridge.py
 * --listen PATH, the cart's own path (net.md 3.4): JOIN SERVER then joins
 * as the cart's does, through the bridge's SERVER BROWSER (--join: at once
 * from the start, the bridge's --server, for a hardware rehearsal). The
 * server screen's SERVER BROWSER (docs/specs/net-master.md 3) searches
 * itself (plat/host/browse.c): the master (--master URL, else the build's
 * B64_MASTER_URL) and the LAN. Online, every loop pass receives
 * (b64_front_pass) and draws, between ticks at the fraction of a tick
 * since the last one (b64_front_frac_q16; with --vsync once a refresh). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "b64/engine.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/code.h"
#include "b64/gpu.h"
#include "b64/snd.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/core/frame.h"
#include "plat/host/host.h"
#include "plat/sdl/pc.h"
#include "b64/ui.h"
#include "engine/ui/online.h"
#include "route_blob.h"
pc_options_t pc_options;
SDL_Window *pc_window;
static int fixed_res;
#define TIMED_MAX 20000u
static uint32_t timed[TIMED_MAX],timed_count;
static void usage(void)
{
 sys_error("usage: b64-pc --cart ROM [--route FILE [--shot PATH] [--batch 1..4] [--finish]] [--window WxH] [--res WxH] "
           "[--fullscreen] [--vsync] [--present-linear] [--nosound] [--mouse-sens UNITS] [--mouse-invert] "
           "[--connect HOST:PORT | --join] [--name NAME] [--master URL] [--input-route FILE [--input-slot K]]");
}
/* The PC's link: direct UDP to the address the front end gives, or the
 * bridge's socket the environment names (the cart's link: no address). */
int sys_net_link(void)
{
 const char *s=getenv("B64_NET_SOCKET"),*u=getenv("B64_NET_UDP");
 return s && *s && !(u && *u) ? 1 : 2;
}
void sys_net_address(const char *address) { log_printf("pc: server %s\n",address); SDL_setenv("B64_NET_UDP",address,1); }
static void size_arg(const char *s,int *w,int *h)
{
 char *end; long a=strtol(s,&end,10),b;
 if(*end!='x')usage();
 b=strtol(end+1,&end,10);
 if(*end || a<80 || b<60 || a>8192 || b>8192)usage();
 *w=(int)a; *h=(int)b;
}
/* The picture follows the window's drawable area (4:3 inside it) unless
 * --res fixed it. */
static void follow_window(void)
{
 int dw,dh,w,h;
 if(fixed_res)return;
 SDL_GL_GetDrawableSize(pc_window,&dw,&dh);
 if(dw*3>=dh*4) { h=dh; w=dh*4/3; } else { w=dw; h=dw*3/4; }
 if(w<B64_WIDTH/4 || h<B64_HEIGHT/4)return;
 pc_gl_size(w,h);
}
static void events(void)
{
 SDL_Event e;
 while(SDL_PollEvent(&e)) {
  if(e.type==SDL_QUIT) { log_printf("pc: quit\n"); log_flush(); sys_quit(0); }
  if(e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED && !b64_gpu_in_frame())follow_window();
  pc_input_event(&e);
 }
}
static void video_open(int ww,int wh,int fullscreen,int vsync)
{
 Uint32 flags=SDL_WINDOW_OPENGL|SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI|(fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0u);
 SDL_GLContext context=NULL; int es;
 if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS))sys_error("pc: SDL: %s",SDL_GetError());
 atexit(SDL_Quit);
 /* OpenGL 3.3 core, else OpenGL ES 3.0. */
 for(es=0;es<2 && !context;++es) {
  SDL_GL_ResetAttributes();
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,es ? 0 : 3);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,0);
  if(pc_window)SDL_DestroyWindow(pc_window);
  pc_window=SDL_CreateWindow("build64",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,ww,wh,flags);
  if(!pc_window)sys_error("pc: window: %s",SDL_GetError());
  context=SDL_GL_CreateContext(pc_window);
  if(context && pc_gl_boot(es)) { SDL_GL_DeleteContext(context); context=NULL; }
  if(!context)log_printf("pc: no %s context: %s\n",es ? "OpenGL ES 3.0" : "OpenGL 3.3",SDL_GetError());
  else log_printf("pc: video %s, %s\n",SDL_GetCurrentVideoDriver(),es ? "OpenGL ES 3.0" : "OpenGL 3.3 core");
 }
 if(!context)sys_error("pc: no OpenGL context");
 if(SDL_GL_SetSwapInterval(vsync ? 1 : 0))log_printf("pc: swap interval: %s\n",SDL_GetError());
}
/* The save medium in the user's data directory unless B64_SAVE_FILE names one. */
static void save_place(void)
{
 const char *env=getenv("B64_SAVE_FILE"); char *dir,path[1024];
 if(env && *env)return;
 dir=SDL_GetPrefPath("build64","build64");
 if(!dir)return;
 if(snprintf(path,sizeof(path),"%ssave.fla",dir)<(int)sizeof(path))SDL_setenv("B64_SAVE_FILE",path,1);
 SDL_free(dir);
}
static int cmp_u32(const void *a,const void *b)
{ uint32_t x=*(const uint32_t *)a,y=*(const uint32_t *)b; return x<y ? -1 : x>y; }
static void timed_report(void)
{
 uint64_t sum=0; uint32_t i,n=timed_count; int w,h;
 pc_gl_picture_size(&w,&h);
 if(!n)return;
 for(i=0;i<n;++i)sum+=timed[i];
 qsort(timed,n,sizeof(timed[0]),cmp_u32);
 log_printf("pc-frames: picture=%dx%d frames=%lu mean_us=%lu p50_us=%lu p95_us=%lu p99_us=%lu max_us=%lu finish=%d\n",w,h,
            (unsigned long)n,(unsigned long)(sum/n),(unsigned long)timed[n/2],(unsigned long)timed[n*95/100],
            (unsigned long)timed[n*99/100],(unsigned long)timed[n-1],pc_options.finish);
}
static void draw(b64_pace_t *pace,uint32_t tick,int timing)
{
 uint32_t drawn=sys_time_us(),done;
 b64_scene_draw();
 done=sys_time_us();
 if(timing && timed_count<TIMED_MAX)timed[timed_count++]=done-drawn;
 b64_pace_frame(pace,tick,drawn,done);
}
/* Online: the fraction of a tick since the last client tick's due time,
 * held at the next tick (no extrapolation). */
static void online_frac(void)
{
 uint32_t since=sys_time_us()-b64_tick_due_us;
 b64_front_frac_q16=since>=B64_FRAME_US ? 65535 : (int32_t)(((uint64_t)since<<16)/B64_FRAME_US);
}
int main(int argc,char **argv)
{
 static uint8_t route_data[B64_ROUTE_MAX],input_data[B64_ROUTE_MAX];
 const char *route_path=NULL,*shot=NULL,*cart=NULL,*connect=NULL,*name="PLAYER",*input_path=NULL; b64_route_t route; b64_pace_t pace;
 unsigned input_slot=0; int join=0;
 int ww=960,wh=720,fullscreen=0,vsync=0,i; uint32_t batch=1,tick=0;
 pc_options.mouse_turn_q16=49152; pc_options.mouse_look_q16=16384;
 for(i=1;i<argc;++i) {
  if(!strcmp(argv[i],"--cart") && i+1<argc)cart=argv[++i];
  else if(!strcmp(argv[i],"--route") && i+1<argc)route_path=argv[++i];
  else if(!strcmp(argv[i],"--shot") && i+1<argc)shot=argv[++i];
  else if(!strcmp(argv[i],"--window") && i+1<argc)size_arg(argv[++i],&ww,&wh);
  else if(!strcmp(argv[i],"--res") && i+1<argc) { size_arg(argv[++i],&pc_options.res_w,&pc_options.res_h); fixed_res=1; }
  else if(!strcmp(argv[i],"--batch") && i+1<argc) {
   batch=(uint32_t)strtoul(argv[++i],NULL,10);
   if(batch<1 || batch>B64_PACE_BATCH)usage();
  }
  else if(!strcmp(argv[i],"--mouse-sens") && i+1<argc) {
   double units=strtod(argv[++i],NULL);
   if(!(units>0.0 && units<=64.0))usage();
   pc_options.mouse_turn_q16=(int32_t)(units*65536.0); pc_options.mouse_look_q16=(int32_t)(units*65536.0/3.0);
  }
  else if(!strcmp(argv[i],"--fullscreen"))fullscreen=1;
  else if(!strcmp(argv[i],"--vsync"))vsync=1;
  else if(!strcmp(argv[i],"--present-linear"))pc_options.present_linear=1;
  else if(!strcmp(argv[i],"--nosound"))pc_snd_disable();
  else if(!strcmp(argv[i],"--finish"))pc_options.finish=1;
  else if(!strcmp(argv[i],"--mouse-invert"))pc_options.mouse_invert=1;
  else if(!strcmp(argv[i],"--connect") && i+1<argc)connect=argv[++i];
  else if(!strcmp(argv[i],"--join"))join=1;
  else if(!strcmp(argv[i],"--name") && i+1<argc)name=argv[++i];
  else if(!strcmp(argv[i],"--master") && i+1<argc)SDL_setenv("B64_NET_MASTER",argv[++i],1);
  else if(!strcmp(argv[i],"--input-route") && i+1<argc)input_path=argv[++i];
  else if(!strcmp(argv[i],"--input-slot") && i+1<argc)input_slot=(unsigned)strtoul(argv[++i],NULL,10);
  else usage();
 }
 if(!cart || (connect && join) || ((connect || join) && route_path) || (input_path && !connect && !join))usage();
 if(connect && (strlen(connect)>=sizeof(b64_ui.net_address) || !strchr(connect,':')))usage();
 /* --connect: direct UDP, whatever B64_NET_SOCKET names */
 if(connect)SDL_setenv("B64_NET_UDP",connect,1);
 video_open(fixed_res ? pc_options.res_w : ww,fixed_res ? pc_options.res_h : wh,fullscreen,vsync);
 if(fixed_res)pc_gl_size(pc_options.res_w,pc_options.res_h); else follow_window();
 pc_input_boot();
 save_place();
 if(sys_cart_open(cart)<0)sys_error("cart: cannot open %s",cart);
 sys_shot_base(shot);
 b64_eng_boot(); code_boot(); b64_snd_boot(); b64_gpu_init();
 if(route_path) {
  FILE *f=fopen(route_path,"rb"); size_t n;
  if(!f)sys_error("route: cannot open %s",route_path);
  n=fread(route_data,1,sizeof(route_data),f);
  if(ferror(f) || !feof(f))sys_error("route: read or size");
  fclose(f);
  if(b64_route_open(&route,route_data,(uint32_t)n))sys_error("route: invalid bytecode");
 } else if(b64_route_open(&route,b64_route_blob,b64_route_blob_size))sys_error("route: invalid embedded bytecode");
 b64_eng_start(route.seed);
 if(!route.map) {
  uint16_t *pixels=mem_borrow_boot_card(); b64_boot_card(pixels); sys_present(pixels);
 }
 b64_scene_begin(&route);
 /* The server screen's fields start from --connect (or B64_NET_UDP) and
  * --name. */
 if(route.front) {
  const char *env=getenv("B64_NET_UDP"),*address=connect ? connect : env;
  if(address && strlen(address)<sizeof(b64_ui.net_address))strcpy(b64_ui.net_address,address);
  snprintf(b64_ui_join.name,sizeof(b64_ui_join.name),"%s",name);
  b64_ui_join.rate=1; b64_ui_join.reach=b64_ui.net==1 ? B64_QW_REACH_N64 : B64_QW_REACH_PC;
 }
 if(connect || join) {
  if(!route.front)sys_error("pc: --connect and --join need a front-end scene (SCENE=test/scenes/cart-blood.route)");
  if(join && b64_ui.net!=1)sys_error("pc: --join needs B64_NET_SOCKET (tools/net/bridge.py --listen) and no B64_NET_UDP");
  if(input_path) {
   FILE *f=fopen(input_path,"rb"); size_t n;
   if(!f)sys_error("pc: cannot open %s",input_path);
   n=fread(input_data,1,sizeof(input_data),f); fclose(f);
   pc_input_route(input_data,(uint32_t)n,input_slot);
  }
  b64_front_join();
 }
 b64_pace_begin(&pace,sys_time_us());
 if(route_path) {
  /* The host's loop: a fixed number of ticks per render; a front-end
   * scene playing online (JOIN SERVER, the server browser) runs on the
   * clock, receiving every pass, as the host's does. */
  while(!b64_scene_ended()) {
   uint32_t due=batch<b64_scene_batch() ? batch : b64_scene_batch(),flags=0;
   events();
   if(b64_front_pass())while(!b64_pace_due(&pace,sys_time_us(),1)) { (void)b64_front_pass(); SDL_Delay(1); }
   while(due--) {
    (void)b64_pace_take(&pace,sys_time_us());
    code_frame(tick); b64_eng_tick(b64_route_tick(&route,tick++)); b64_snd_pump();
    flags=b64_scene_after();
    if(flags)break;
   }
   draw(&pace,tick,1);
   if(flags&B64_SCENE_RESTART)b64_pace_restart(&pace,sys_time_us());
  }
  b64_pace_report(&pace,sys_time_us());
  b64_scene_clock_report();
  log_printf("scene: ticks=%lu state=%08lx\n",(unsigned long)b64_eng_state()->tick,(unsigned long)b64_state_hash(b64_eng_state()));
  timed_report(); b64_snd_report(); sys_memory_report();
  log_flush(); sys_quit(0);
 }
 /* The cart's loop (plat/n64/main.c) on the real clock. */
 pc_input_capture(1);
 for(;;) {
  uint32_t due,flags=0,online;
  b64_io_pump(); b64_snd_pump(); events();
  online=b64_front_pass();
  if(online&B64_SCENE_RESTART)b64_pace_restart(&pace,sys_time_us());
  due=b64_pace_due(&pace,sys_time_us(),b64_scene_batch());
  if(!due && online) {
   /* between ticks: another picture, further into the tick */
   online_frac(); b64_scene_draw();
   if(!vsync)SDL_Delay(1);
   continue;
  }
  if(!due) { SDL_Delay(1); continue; }
  while(due--) {
   (void)b64_pace_take(&pace,sys_time_us());
   code_frame(tick);
   b64_eng_tick(b64_route_tick(&route,tick++));
   flags=b64_scene_after();
   if(flags || !due)break;
   b64_pace_serve();
   if(!b64_pace_more(&pace,sys_time_us()))break;
  }
  if(online)online_frac();
  draw(&pace,tick,0);
  if(flags&B64_SCENE_RESTART)b64_pace_restart(&pace,sys_time_us());
  if(b64_scene_ended() && !b64_route_endless(&route,0)) {
   b64_pace_report(&pace,sys_time_us());
   log_printf("scene: ticks=%lu state=%08lx\n",(unsigned long)tick,(unsigned long)b64_state_hash(b64_eng_state()));
   b64_snd_report(); log_flush(); sys_quit(0);
  }
 }
}
