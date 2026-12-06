/* SPDX-License-Identifier: MIT */
/* Shadow Warrior cutscene scene (test/scenes/sw-cut.route,
 * test/run/sw-snd.sh), on a cooked SW pack, through the sound scene hook
 * (engine/snd/snd_sys.h b64_snd_scene: once per engine tick, outside the
 * mixer's lock). The holds and cues are docs/specs/sw-audio.md 7.3's:
 *   animation 0 (intro): played whole, cues 0 LWANG05, 4 SLASH1, 14 WHIRL1;
 *   animation 1 (serpent, skip START or B): B pressed during it ends it;
 *   animation 2 (sumo, no skip): START pressed during it changes nothing;
 *     cues 1 JG41012, 29 GOROSW1, 41 GOROSW1, 58 JG41028.
 * Every frame must be decoded in the first tick whose clock (4 units of
 * 1/120 s a tick) reaches its time t_k; each tick's picture is logged by
 * its CRC (host and cart must agree); the host writes a few as pictures.
 * A cue plays its sample centred at full level. Any deviation is fatal. */
#include "b64/snd.h"
#include "b64/engine.h"
#include "b64/in.h"
#include "engine/cut/cut.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#define FRAMES 160
typedef struct { int32_t frame; const char *name; } cue_t;
static const cue_t cues0[]={{0,"LWANG05.VOC"},{4,"SLASH1.VOC"},{14,"WHIRL1.VOC"},{-1,0}};
static const cue_t cues2[]={{1,"JG41012.VOC"},{29,"GOROSW1.VOC"},{41,"GOROSW1.VOC"},{58,"JG41028.VOC"},{-1,0}};
static uint16_t hold[FRAMES];
static uint32_t due[FRAMES+1];
static int32_t anim=-1,frames,decoded,cued;
#ifdef B64_HOST
static int32_t shots;
#endif
static uint32_t started,held,shown;
static const cue_t *cues;
static void want(int ok,const char *what) { if(!ok)sys_error("sw-cut: anim %ld: %s",(long)anim,what); }
static void cue(int32_t k,void *ctx)
{
 const cue_t *c;
 (void)ctx;
 want(k==decoded,"frames in order");
 /* Decoded in the first tick whose clock reaches t_k. */
 want(b64_cut_test_clock()==(due[k]+3u)/4u*4u,"frame time");
 ++decoded;
 for(c=cues;c && c->name;++c)if(c->frame==k) {
  int32_t s=eng_snd_sample(c->name),h;
  want(s>=0,"cue sample");
  h=eng_snd_voice_play(s,255,255,0,100,0);
  want(h>=0,"cue voice");
  ++cued;
  log_printf("cut-cue: anim=%ld frame=%ld clock=%lu sample=%ld name=%s handle=%ld\n",(long)anim,(long)k,
             (unsigned long)b64_cut_test_clock(),(long)s,c->name,(long)h);
  log_flush();
 }
}
/* The spec's schedule of 7.3: first, middle and last holds. */
static void start(uint32_t tick,int32_t a,uint32_t first,uint32_t mid,uint32_t last,uint32_t skip,const cue_t *c)
{
 int32_t k;
 anim=a; frames=eng_cut_frames(a);
 want(frames>0 && frames<=FRAMES,"frames");
 due[0]=0;
 for(k=0;k<frames;++k) { hold[k]=(uint16_t)(k==frames-1 ? last : k==0 ? first : mid); due[k+1]=due[k]+hold[k]; }
 decoded=cued=0; shown=0; cues=c; started=tick;
 want(eng_cut_start(a,hold,skip,NULL,cue,NULL)==0,"start");
 want(decoded==1,"frame 0 at the start");
 log_printf("cut-scene: start anim=%ld frames=%ld total=%lu tick=%lu\n",(long)a,(long)frames,(unsigned long)due[frames],
            (unsigned long)started);
}
static void picture(uint32_t tick)
{
 eng_cut_present();
 /* A tick that decoded a frame presented it: its picture by CRC. */
 if((uint32_t)decoded==shown)return;
 shown=(uint32_t)decoded;
 log_printf("cut-pic: anim=%ld tick=%lu decoded=%ld crc=%08lx\n",(long)anim,(unsigned long)tick,(long)decoded,
            (unsigned long)b64_cut_test_crc());
 log_flush();
#ifdef B64_HOST
 /* Pictures: intro frames 0, 4, 14 and its last; the sumo's frame 41. */
 if((anim==0 && (decoded==1 || decoded==5 || decoded==15 || decoded==frames)) || (anim==2 && decoded==42))
  (void)sys_shot_index((unsigned)shots++);
#endif
}
void b64_snd_scene(uint32_t tick)
{
 uint32_t buttons=b64_eng_state()->input.buttons,pressed=buttons&~held,more;
 held=buttons;
 if(tick==0) {
  want(eng_cut_frames(4)==-1 && eng_cut_frames(-1)==-1,"absent rows");
  /* B64V version 2's periods, 120 / the files' rates 10, 7, 15, 10 (none
   * whole for 7). */
  want(eng_cut_period(0)==12 && eng_cut_period(1)==0 && eng_cut_period(2)==8 && eng_cut_period(3)==12 &&
       eng_cut_period(4)==-1,"row periods");
  log_printf("snd-scene: driver=swcut frames=%ld,%ld,%ld,%ld\n",(long)eng_cut_frames(0),(long)eng_cut_frames(1),
             (long)eng_cut_frames(2),(long)eng_cut_frames(3));
  start(tick,0,360,8,120,0,cues0);
  picture(tick);
  return;
 }
 if(anim<0)return;
 more=(uint32_t)eng_cut_tick(pressed);
 if(more) { picture(tick); return; }
 log_printf("cut-scene: end anim=%ld tick=%lu decoded=%ld cued=%ld crc=%08lx\n",(long)anim,(unsigned long)tick,
            (long)decoded,(long)cued,(unsigned long)b64_cut_test_crc());
 log_flush();
 if(anim==0) {
  want(decoded==frames && cued==3,"intro played whole");
  want((tick-started)*4u>=due[frames] && (tick-started-1u)*4u<due[frames],"intro ends at its total");
  start(tick,1,16,16,136,B64_PAD_START|B64_PAD_B,NULL);
  picture(tick);
 } else if(anim==1) {
  /* The route presses B 40 ticks into it. */
  want(decoded<frames && tick-started==40u,"serpent skipped by B");
  start(tick,2,40,10,130,0,cues2);
  picture(tick);
 } else {
  want(decoded==frames && cued==4,"sumo played whole, START ignored");
  want((tick-started)*4u>=due[frames] && (tick-started-1u)*4u<due[frames],"sumo ends at its total");
  log_printf("snd-scene: swcut done=ok\n");
  anim=-1;
 }
}
void b64_snd_scene_report(void)
{
 log_printf("snd-scene: swcut expect underruns=0\n");
}
