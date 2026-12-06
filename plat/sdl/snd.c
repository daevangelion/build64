/* SPDX-License-Identifier: MIT */
/* PC audio output (engine/snd/snd_sys.h): the host's mixer path
 * (plat/host/snd.c), paced by the tick (367.5 frames at 11,025 Hz per 30 Hz
 * tick), queued to an SDL audio device that converts to its own rate. The
 * audio pool holds what the cart's does: the output ring of three
 * 224-frame buffers and the engine arena. No device (pc_snd_disable, or
 * none opens): the mixer still runs, its output is dropped. */
#include <string.h>
#include <SDL.h>
#include "b64/mem.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "plat/sdl/pc.h"
#define RATE 11025u
#define BUFFER 224u
/* Queued audio past this many frames (about 0.2 s) is a backlog from a
 * stall: dropped, so that sound keeps up with the picture. */
#define BACKLOG (RATE/5u)
static SDL_AudioDeviceID device;
static int disabled;
static uint32_t due,written,owed,dropped;
static int16_t *ring;
void pc_snd_disable(void) { disabled=1; }
void *sys_snd_boot(uint32_t bytes)
{
 ring=b64_mem_alloc(B64_MEM_audio,3u*BUFFER*4u);
 if(!disabled) {
  SDL_AudioSpec want,have;
  if(SDL_InitSubSystem(SDL_INIT_AUDIO))log_printf("pc: no audio: %s\n",SDL_GetError());
  else {
   memset(&want,0,sizeof(want));
   want.freq=(int)RATE; want.format=AUDIO_S16SYS; want.channels=2; want.samples=512;
   device=SDL_OpenAudioDevice(NULL,0,&want,&have,0);
   if(!device)log_printf("pc: no audio device: %s\n",SDL_GetError());
   else log_printf("pc: audio %s\n",SDL_GetCurrentAudioDriver());
  }
 }
 return b64_mem_alloc(B64_MEM_audio,bytes);
}
uint32_t sys_snd_rate(void) { return RATE; }
void sys_snd_start(void) { if(device)SDL_PauseAudioDevice(device,0); }
/* The mixer runs in sys_snd_pump on the frame loop's thread. */
void sys_snd_lock(void) { }
void sys_snd_unlock(void) { }
void sys_snd_tick(void) { owed+=RATE; due+=owed/30u; owed%=30u; }
int sys_snd_pump(void)
{
 while(due) {
  uint32_t n=due>BUFFER ? BUFFER : due;
  b64_snd_mix(ring,n);
  if(device) {
   if(SDL_GetQueuedAudioSize(device)>BACKLOG*4u) { SDL_ClearQueuedAudio(device); ++dropped; }
   if(SDL_QueueAudio(device,ring,n*4u))log_printf("pc: audio queue: %s\n",SDL_GetError());
  }
  written+=n; due-=n;
 }
 return 1;
}
void sys_snd_counters(uint32_t out[4]) { out[0]=out[1]=out[2]=out[3]=0; }
uint32_t sys_snd_planned;
volatile uint32_t *sys_snd_done=&sys_snd_planned;
void sys_snd_report(void)
{
 log_printf("snd-out: pc rate=%u frames=%lu device=%d backlogs_dropped=%lu\n",RATE,(unsigned long)written,device ? 1 : 0,
            (unsigned long)dropped);
}
