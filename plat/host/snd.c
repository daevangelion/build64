/* SPDX-License-Identifier: MIT */
/* Host audio output (engine/snd/snd_sys.h): the same mixer, paced by the
 * tick (367.5 frames at 11,025 Hz per 30 Hz tick: 367 and 368 in turn),
 * written to a WAV file when B64_SND_WAV names one. The audio pool holds what
 * the cart's does: an output ring of three 224-frame buffers and the engine
 * arena. WAV writing after tr64 fee7054 plat/host/audio.c.
 *
 * B64_SND_HOLD=N[,now|,blind] (test/run/m4.sh, N >= 1) models the cart's
 * RSP executor: every N+1-th pump plans the buffers due as jobs
 * (b64_snd_plan) and the N-th pump after it executes them (b64_snd_exec),
 * with sys_snd_planned and *sys_snd_done tracking them as the cart's do.
 * `now` executes each job as it is planned (the same buffers, unhindered);
 * `blind` holds them but keeps *sys_snd_done equal to sys_snd_planned (an
 * engine that cannot see the queued jobs). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/mem.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define RATE 11025u
#define BUFFER 224u
#define HOLD_JOBS 16u
static FILE *wav;
static uint32_t due,written,owed;
static int16_t *ring;
enum { HOLD_RUN, HOLD_NOW, HOLD_BLIND };
static uint32_t hold,hold_mode,pumps,queued,executed;
static uint32_t job_mem[HOLD_JOBS][B64_SND_JOB_BYTES/4u];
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
uint32_t sys_snd_planned;
volatile uint32_t *sys_snd_done=&sys_snd_planned;
void *sys_snd_boot(uint32_t bytes)
{
 const char *path=getenv("B64_SND_WAV"),*h=getenv("B64_SND_HOLD");
 ring=b64_mem_alloc(B64_MEM_audio,3u*BUFFER*4u);
 if(path && *path) {
  wav=fopen(path,"wb+");
  if(!wav)sys_error("snd: cannot open %s",path);
  header();
  if(atexit(close_wav))sys_error("snd: exit registration");
 }
 if(h && *h) {
  char *end;
  hold=(uint32_t)strtoul(h,&end,10);
  hold_mode=!strcmp(end,",now") ? HOLD_NOW : !strcmp(end,",blind") ? HOLD_BLIND : HOLD_RUN;
  if(!hold || hold>64u || (*end && hold_mode==HOLD_RUN))sys_error("snd: B64_SND_HOLD=%s (N[,now|,blind], N 1-64)",h);
  if(hold_mode!=HOLD_BLIND)sys_snd_done=&executed;
  log_printf("snd-out: host hold=%lu mode=%s\n",(unsigned long)hold,
   hold_mode==HOLD_NOW ? "now" : hold_mode==HOLD_BLIND ? "blind" : "run");
 }
 return b64_mem_alloc(B64_MEM_audio,bytes);
}
uint32_t sys_snd_rate(void) { return RATE; }
/* The host mixes in sys_snd_pump, on the frame loop's own thread. */
void sys_snd_start(void) { }
void sys_snd_lock(void) { }
void sys_snd_unlock(void) { }
void sys_snd_tick(void) { owed+=RATE; due+=owed/30u; owed%=30u; }
static void emit(uint32_t n)
{
 uint8_t bytes[BUFFER*4u]; uint32_t i;
 if(wav) {
  for(i=0;i<n*2u;++i)le16(bytes+i*2u,(uint16_t)ring[i]);
  if(fwrite(bytes,4,n,wav)!=n)sys_error("snd: host WAV write");
 }
 written+=n;
}
/* The held jobs, in the order planned. */
static void execute(void)
{
 uint32_t i;
 for(i=0;i<queued;++i) {
  const b64_snd_job_t *j=(const b64_snd_job_t *)(const void *)job_mem[i];
  b64_snd_exec(j,ring); emit(j->frames); executed=j->seq;
 }
 queued=0;
}
int sys_snd_pump(void)
{
 uint32_t at;
 if(!hold) {
  while(due) {
   uint32_t n=due>BUFFER ? BUFFER : due;
   b64_snd_mix(ring,n); emit(n); due-=n;
  }
  return 1;
 }
 at=pumps++%(hold+1u);
 if(at==hold)execute();
 if(!at) {
  while(due && queued<HOLD_JOBS) {
   uint32_t n=due>BUFFER ? BUFFER : due;
   b64_snd_job_t *j=(b64_snd_job_t *)(void *)job_mem[queued++];
   j->seq=++sys_snd_planned;
   (void)b64_snd_plan(j,n); due-=n;
  }
  if(hold_mode==HOLD_NOW)execute();
 }
 return 1;
}
void sys_snd_counters(uint32_t out[4]) { out[0]=out[1]=out[2]=out[3]=0; }
void sys_snd_report(void)
{
 execute();
 header();
 if(wav && fflush(wav))sys_error("snd: host WAV flush");
 log_printf("snd-out: host rate=%u frames=%lu ai_underruns=0\n",RATE,(unsigned long)written);
}
