/* SPDX-License-Identifier: MIT */
/* Host audio output (engine/snd/snd_sys.h): the same mixer, paced by the
 * tick (367.5 frames at 11,025 Hz per 30 Hz tick: 367 and 368 in turn),
 * written to a WAV file when B64_SND_WAV names one. The audio pool holds what
 * the cart's does: an output ring of three 224-frame buffers and the engine
 * arena. WAV writing after tr64 fee7054 plat/host/audio.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/mem.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define RATE 11025u
#define BUFFER 224u
static FILE *wav;
static uint32_t due,written,owed;
static int16_t *ring;
static void le16(uint8_t *p,uint32_t n) { p[0]=(uint8_t)n; p[1]=(uint8_t)(n>>8); }
static void le32(uint8_t *p,uint32_t n) { le16(p,n); le16(p+2,n>>16); }
static void header(void)
{
 uint8_t h[44]={0};
 if(!wav)return;
 memcpy(h,"RIFF",4); le32(h+4,36u+written*4u); memcpy(h+8,"WAVEfmt ",8);
 le32(h+16,16); le16(h+20,1); le16(h+22,2); le32(h+24,RATE); le32(h+28,RATE*4u);
 le16(h+32,4); le16(h+34,16); memcpy(h+36,"data",4); le32(h+40,written*4u);
 if(fseek(wav,0,SEEK_SET) || fwrite(h,1,sizeof(h),wav)!=sizeof(h) || fseek(wav,0,SEEK_END))
  sys_error("snd: host WAV header write");
}
static void close_wav(void)
{
 if(wav) { header(); if(fclose(wav))sys_error("snd: host WAV close"); wav=NULL; }
}
void *sys_snd_boot(uint32_t bytes)
{
 const char *path=getenv("B64_SND_WAV");
 ring=b64_mem_alloc(B64_MEM_audio,3u*BUFFER*4u);
 if(path && *path) {
  wav=fopen(path,"wb+");
  if(!wav)sys_error("snd: cannot open %s",path);
  header();
  if(atexit(close_wav))sys_error("snd: exit registration");
 }
 return b64_mem_alloc(B64_MEM_audio,bytes);
}
uint32_t sys_snd_rate(void) { return RATE; }
/* The host mixes in sys_snd_pump, on the frame loop's own thread. */
void sys_snd_start(void) { }
void sys_snd_lock(void) { }
void sys_snd_unlock(void) { }
void sys_snd_tick(void) { owed+=RATE; due+=owed/30u; owed%=30u; }
int sys_snd_pump(void)
{
 while(due) {
  uint32_t n=due>BUFFER ? BUFFER : due,i;
  uint8_t bytes[BUFFER*4u];
  b64_snd_mix(ring,n);
  if(wav) {
   for(i=0;i<n*2u;++i)le16(bytes+i*2u,(uint16_t)ring[i]);
   if(fwrite(bytes,4,n,wav)!=n)sys_error("snd: host WAV write");
  }
  written+=n; due-=n;
 }
 return 1;
}
void sys_snd_counters(uint32_t out[4]) { out[0]=out[1]=out[2]=out[3]=0; }
void sys_snd_report(void)
{
 header();
 if(wav && fflush(wav))sys_error("snd: host WAV flush");
 log_printf("snd-out: host rate=%u frames=%lu ai_underruns=0\n",RATE,(unsigned long)written);
}
