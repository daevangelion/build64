/* SPDX-License-Identifier: MIT */
/* Shadow Warrior sound scene (test/scenes/sw-voices.route, test/run/sw-snd.sh):
 * the name-keyed samples (SNDN) through eng_snd_voice_*, with a cooked SW
 * pack. Names: lookups in any letter case, an absent name, the ten taunts
 * RTS01..RTS10. Then, one voice at a time (each output frame is rebuilt
 * from the B64_SND_VOICELOG events by test/run/sw-snd-wav.py): a sample of
 * 1-2 s on the left only; the same at pitch x2, panned; a short sample
 * looped, its levels and then its pitch changed while it plays, stopped; a
 * taunt centred. Then the voice rule on 8 voices (by priority, the oldest
 * of equals taken, refusals), stale handles, the counts. Any deviation is
 * fatal (the scene fails). */
#include <string.h>
#include "b64/snd.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
static int32_t a,b,taunt,h[8],hb;
static void want(int ok,const char *what) { if(!ok)sys_error("sw-voices: %s",what); }
/* The first sample from `from` lasting lo..hi tenths of a second. */
static int32_t pick(int32_t from,uint32_t lo,uint32_t hi)
{
 int32_t s,n,rate;
 for(s=from;(n=eng_snd_sample_length(s,&rate))>=0;++s)
  if((uint32_t)n*10u>=lo*(uint32_t)rate && (uint32_t)n*10u<=hi*(uint32_t)rate)return s;
 sys_error("sw-voices: no sample of %lu-%lu tenths",(unsigned long)lo,(unsigned long)hi);
}
static void mark(const char *what,int32_t handle)
{
 log_printf("snd-scene: event=%s handle=%ld frame=%llu\n",what,(long)handle,(unsigned long long)b64_snd_test_frames());
}
void b64_snd_scene(uint32_t tick)
{
 int32_t i,x;
 char name[8];
 switch(tick) {
 case 0:
  want(eng_snd_voice_count()==8,"voice count");
  want(eng_snd_sample("NOSUCH.VOC")<0 && eng_snd_sample("")<0 && eng_snd_sample("TOOLONGNAME.VOC")<0,"absent names");
  want(eng_snd_sample_length(-1,NULL)<0 && eng_snd_voice_play(-1,255,255,0,50,0)<0,"absent sample");
  x=eng_snd_sample("LWANG05.VOC");
  want(x>=0 && eng_snd_sample("lwang05.voc")==x && eng_snd_sample("LWang05.Voc")==x,"name lookup");
  for(i=1;i<=10;++i) {
   memcpy(name,"RTS",3); name[3]=(char)('0'+i/10); name[4]=(char)('0'+i%10); name[5]=0;
   want(eng_snd_sample(name)>=0,"taunt names");
  }
  taunt=eng_snd_sample("RTS01");
  a=pick(0,10,20); b=pick(0,2,5);
  log_printf("snd-scene: driver=swvoices lwang05=%ld a=%ld b=%ld taunt=%ld\n",(long)x,(long)a,(long)b,(long)taunt);
  break;
 case 5: mark("a-left",eng_snd_voice_play(a,255,0,0,50,0)); break;
 case 80: mark("a-pitch2",eng_snd_voice_play(a,64,200,0x20000,50,0)); break;
 case 130:
  hb=eng_snd_voice_play(b,128,128,0,50,ENG_SND_VOICE_LOOP); mark("b-loop",hb);
  want(eng_snd_voice_playing(hb)==1,"loop playing");
  break;
 case 200: eng_snd_voice_levels(hb,255,32); mark("b-levels",hb); break;
 case 240: eng_snd_voice_pitch(hb,0x18000); mark("b-pitch",hb); break;
 case 280:
  want(eng_snd_voice_playing(hb)==1,"loop still playing");
  eng_snd_voice_stop(hb); mark("b-stop",hb);
  want(!eng_snd_voice_playing(hb) && eng_snd_voices_used()==0,"stopped");
  eng_snd_voice_levels(hb,255,255); eng_snd_voice_pitch(hb,0x10000); eng_snd_voice_stop(hb);
  break;
 case 300: mark("taunt",eng_snd_voice_play(taunt,255,255,0,255,0)); break;
 case 450:
  /* The voice rule: 8 silent loops of priority 40, oldest first. */
  want(eng_snd_voices_used()==0,"idle before the rule");
  for(i=0;i<8;++i) { h[i]=eng_snd_voice_play(b,0,0,0,40,ENG_SND_VOICE_LOOP); want(h[i]>=0,"free voice"); }
  want(eng_snd_voices_used()==8,"8 used");
  want(eng_snd_voice_play(b,0,0,0,39,0)<0,"lower priority refused");
  x=eng_snd_voice_play(b,0,0,0,40,ENG_SND_VOICE_LOOP);
  want(x>=0 && !eng_snd_voice_playing(h[0]) && eng_snd_voice_playing(h[1]),"equal priority takes the oldest");
  want(x!=h[0],"a new handle for a reused voice");
  x=eng_snd_voice_play(b,0,0,0,60,ENG_SND_VOICE_LOOP);
  want(x>=0 && !eng_snd_voice_playing(h[1]) && eng_snd_voice_playing(h[2]),"higher priority takes the lowest, oldest");
  want(eng_snd_voice_play(b,0,0,0,39,0)<0,"refused again");
  eng_snd_voice_stop(h[2]);
  want(eng_snd_voices_used()==7 && !eng_snd_voice_playing(h[2]),"stop one");
  /* A stale handle changes nothing. */
  eng_snd_voice_levels(h[0],255,255); eng_snd_voice_stop(h[0]);
  want(eng_snd_voices_used()==7,"stale handle");
  eng_snd_stop_all();
  want(eng_snd_voices_used()==0 && !eng_snd_voice_playing(h[3]),"stop all");
  log_printf("snd-scene: swvoices rule=ok\n");
  break;
 default: break;
 }
}
void b64_snd_scene_report(void)
{
 /* plays: 4 single voices + 10 of the rule; stolen 2; refused 2 (the
  * absent sample counts unknown); stopped: b + h[2] + 7 by stop_all; ended:
  * the three one-shots. */
 log_printf("snd-scene: swvoices expect plays=14 stolen=2 refused=2 unknown=1 stopped=9 ended=3\n");
}
