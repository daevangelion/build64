/* SPDX-License-Identifier: MIT */
/* The MIDI sequencer and its sample voices (architecture D31,
 * docs/formats/n64-midi.md, docs/design/midi.md). Written from the public
 * MIDI 1.0 Detailed Specification (Standard MIDI Files 1.0), General MIDI
 * System Level 1 and the SoundFont 2.01 Technical Specification. Songs are
 * read from the pack into the song row; the voices are streams on resident
 * samples (the row) mixed by the engine's mixer (engine/snd/snd.c), on the
 * RSP on the cart. */
#include <string.h>
#ifdef B64_HOST
#include <stdio.h>
#include <stdlib.h>
#endif
#include "b64/snd.h"
#include "b64/pack.h"
#include "engine/snd/midi.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
midi_t *b64_midi;
#define M b64_midi
/* The song record's words (big endian, each at its own alignment: the
 * record is 16-aligned in the row and its tables 8-aligned): loaded as they
 * are on the cart, byte-swapped on the host. */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__==__ORDER_BIG_ENDIAN__
typedef uint16_t __attribute__((may_alias)) u16a_t;
typedef uint32_t __attribute__((may_alias)) u32a_t;
#define R16(p) ((uint32_t)*(const u16a_t *)(const void *)(p))
#define R32(p) (*(const u32a_t *)(const void *)(p))
#else
#define R16(p) be16(p)
#define R32(p) be32(p)
#endif
/* Host builds with B64_SND_NOTES naming a file: the sequencer's events
 * (song start, every note-on, loop, end), each with its output frame, for
 * test/run/midi-check.py; a file, not the log ring, which a song's burst
 * of notes would overrun. */
#ifdef B64_HOST
static FILE *notes_file(void)
{
 static FILE *f; static int tried;
 if(!tried) {
  const char *e=getenv("B64_SND_NOTES");
  tried=1;
  if(e && *e && !(f=fopen(e,"w")))sys_error("snd: cannot open %s",e);
 }
 return f;
}
#define VLOG(...) do { FILE *f_=notes_file(); if(f_) { fprintf(f_,__VA_ARGS__); fflush(f_); } } while(0)
#else
#define VLOG(...) do { } while(0)
#endif
#define SILENT 1440
/* 100 log10(127/v), v = 1..127 (v 0: silent): the General MIDI curve
 * 40 log10(v/127) dB of velocity, channel volume and expression, in units
 * of 4 cB. */
static const uint8_t curve[128]={255,210,180,163,150,140,133,126,120,115,110,106,102,99,96,93,90,87,85,83,80,78,76,
 74,72,71,69,67,66,64,63,61,60,59,57,56,55,54,52,51,50,49,48,47,46,45,44,43,42,41,40,40,39,38,37,36,36,35,34,33,33,
 32,31,30,30,29,28,28,27,26,26,25,25,24,23,23,22,22,21,21,20,20,19,18,18,17,17,16,16,15,15,14,14,14,13,13,12,12,11,
 11,10,10,10,9,9,8,8,7,7,7,6,6,5,5,5,4,4,4,3,3,2,2,2,1,1,1,0,0};
static int32_t curve_cb(uint32_t v) { return v ? 4*(int32_t)curve[v] : SILENT; }
/* Amplitude Q15 of an attenuation in cB: 2^(-cB/602.06), 16 steps per
 * octave interpolated. */
static const uint16_t octave[17]={32768,31379,30048,28774,27554,26386,25268,24196,23170,22188,21247,20347,19484,18658,
 17867,17109,16384};
static uint32_t cb_amp(int32_t cb)
{
 uint32_t x,i,f;
 if(cb<=0)return 32768u;
 if(cb>=SILENT)return 0;
 x=(uint32_t)cb*109u; i=(x>>12)&15u; f=x&4095u;
 return ((octave[i]*(4096u-f)+octave[i+1u]*f)>>12)>>(x>>16);
}
/* 2^(cents/1200) in Q16: semitones from a table, the cents left by
 * 1 + a + a^2/2 (a = cents ln2 / 1200; under 0.1 cent off). */
static const uint32_t semi[12]={65536,69433,73562,77936,82570,87480,92682,98193,104032,110218,116772,123715};
static uint32_t pow2c(int32_t cents)
{
 int32_t oct=cents>=0 ? cents/1200 : -((1199-cents)/1200);
 uint32_t rem=(uint32_t)(cents-oct*1200),a=(rem%100u)*606u;
 uint64_t v=(uint64_t)semi[rem/100u]*((1u<<20)+a+(uint32_t)(((uint64_t)a*a)>>21))>>20;
 if(oct>=0)return oct>12 ? 0xffffffffu : (uint32_t)(v<<oct);
 return oct<-24 ? 0u : (uint32_t)(v>>-oct);
}
/* ms <= 65,535 and rate <= 44,100: the product fits 32 bits. */
static uint32_t ms_frames(uint32_t ms) { return ms*snd_state()->rate/1000u; }

/* ---- voices ---- */
static void voice_off(midi_voice_t *v) { v->s.on=0; }
static void release(midi_voice_t *v);
/* The envelope at tm frames from the note's start: attenuation in cB and,
 * during the attack, the linear amplitude (Q15). SoundFont 2.01 8.1.2: a
 * linear attack, then hold, a decay of 96 dB per decay time down to the
 * sustain level, a release of 96 dB per release time. */
static int32_t envelope(const midi_voice_t *v,uint32_t tm,uint32_t *amp)
{
 uint32_t x,len;
 *amp=32768u;
 /* Stage lengths are at most 65,535 ms (722,500 frames at 11,025 Hz):
  * x < len keeps x x 960 inside 32 bits. */
 if(v->released) { x=tm-v->rel_at; return x>=v->rel_frames ? 960 : v->rel_cb+(int32_t)(x*960u/v->rel_frames); }
 if(tm<v->d_end)return SILENT;
 if(tm<v->a_end) {
  x=tm-v->d_end; len=v->a_end-v->d_end;
  *amp=len<65536u ? (x<<15)/len : x/((len+32767u)>>15);
  return 0;
 }
 if(tm<v->h_end)return 0;
 x=tm-v->h_end;
 if(x>=v->dc_frames || (int32_t)(x*960u/v->dc_frames)>=v->sus_cb)return v->sus_cb;
 return (int32_t)(x*960u/v->dc_frames);
}
static void release(midi_voice_t *v)
{
 uint32_t amp;
 if(v->released)return;
 v->rel_cb=envelope(v,v->t,&amp); if(amp<16384u)v->rel_cb+=60;
 v->rel_at=v->t; v->released=1; v->held=0; v->sustained=0;
}
/* The voice to take: a free one (when `free_ok`), else the oldest
 * released, else the oldest. */
static midi_voice_t *victim(int free_ok)
{
 midi_voice_t *best=NULL; uint32_t i;
 for(i=0;i<MIDI_VOICES;++i) {
  midi_voice_t *v=M->voice+i;
  if(!v->s.on) { if(free_ok)return v; continue; }
  if(!best || (v->released && !best->released) || (v->released==best->released && v->age<best->age))best=v;
 }
 return best;
}
static void note_off(uint32_t ch,uint32_t key)
{
 uint32_t i;
 for(i=0;i<MIDI_VOICES;++i) {
  midi_voice_t *v=M->voice+i;
  if(!v->s.on || !v->held || v->chan!=ch || v->key!=key)continue;
  if(M->chan[ch].sustain) { v->held=0; v->sustained=1; } else release(v);
 }
}
static void note_on(uint32_t ch,uint32_t key,uint32_t vel,uint32_t off)
{
 const uint8_t *p=NULL,*r=NULL,*s; midi_voice_t *v; uint32_t i,kind=ch==9u,prog=M->chan[ch].program,loop;
 int32_t cents;
 VLOG("snd-note: ch=%lu key=%lu vel=%lu frame=%llu\n",(unsigned long)ch,(unsigned long)key,(unsigned long)vel,
      (unsigned long long)(snd_state()->mix_frames+off));
 for(i=0;i<M->nprog && !p;++i)if(M->programs[8u*i]==kind && M->programs[8u*i+1u]==prog)p=M->programs+8u*i;
 if(p)for(i=0;i<R16(p+4) && !r;++i) {
  const uint8_t *q=M->regions+24u*(R16(p+2)+i);
  if(key>=q[0] && key<=q[1])r=q;
 }
 if(!r) { ++M->missing; return; }
 for(i=0;i<MIDI_VOICES;++i) {
  v=M->voice+i;
  if(!v->s.on || v->chan!=ch)continue;
  if(v->key==key && !v->released)release(v);
  if(r[10] && v->excl==r[10]) { voice_off(v); ++M->excl_cuts; }
 }
 v=victim(1);
 if(v->s.on)++M->stolen;
 s=M->samples+24u*r[2];
 v->s.resident=M->row+R32(s+4); v->s.samples=R32(s+8); loop=R32(s+12);
 v->s.loop=loop; v->s.loop_h1=(int16_t)R16(s+16); v->s.loop_h2=(int16_t)R16(s+18);
 v->s.fb=9; v->s.bits=4; v->s.spos=0; v->s.frac=0; v->s.npend=0; v->s.dec_frame=NONE; v->s.sethist=1;
 v->s.set_h1=v->s.set_h2=0; v->s.started=0; v->s.mark=NONE; v->s.plan=0; v->s.on=1;
 cents=((int32_t)key-r[3])*r[6]+(int16_t)R16(r+4);
 v->base_step=(uint32_t)((uint64_t)R32(s+20)*pow2c(cents)/(256u*(uint64_t)snd_state()->rate));
 v->region=r; v->chan=(uint8_t)ch; v->key=(uint8_t)key; v->excl=r[10];
 v->static_cb=(int32_t)R16(r+8)+curve_cb(vel);
 v->d_end=ms_frames(R16(r+12)); v->a_end=v->d_end+ms_frames(R16(r+14)); v->h_end=v->a_end+ms_frames(R16(r+16));
 v->dc_frames=ms_frames(R16(r+18)); v->sus_cb=R16(r+20); v->rel_frames=ms_frames(R16(r+22));
 if(!v->rel_frames)v->rel_frames=1;
 v->t=0; v->start_at=(uint16_t)off; v->held=1; v->sustained=0; v->released=0; v->age=++M->age;
 ++M->notes;
}
static void controller(uint32_t ch,uint32_t c,uint32_t d)
{
 midi_chan_t *k=M->chan+ch; uint32_t i;
 switch(c) {
 case 6: if(!k->rpn_msb && !k->rpn_lsb)k->range=(uint8_t)(d>24u ? 24u : d); break;
 case 7: k->vol=(uint8_t)d; break;
 case 10: k->pan=(uint8_t)d; break;
 case 11: k->expr=(uint8_t)d; break;
 case 64:
  k->sustain=d>=64u;
  if(!k->sustain)for(i=0;i<MIDI_VOICES;++i)if(M->voice[i].s.on && M->voice[i].chan==ch && M->voice[i].sustained)
   release(M->voice+i);
  break;
 case 100: k->rpn_lsb=(uint8_t)d; break;
 case 101: k->rpn_msb=(uint8_t)d; break;
 case 120: case 123:
  for(i=0;i<MIDI_VOICES;++i)if(M->voice[i].s.on && M->voice[i].chan==ch) {
   if(c==120)voice_off(M->voice+i); else if(!k->sustain)release(M->voice+i); else M->voice[i].held=0,M->voice[i].sustained=1;
  }
  break;
 case 121: k->expr=127; k->sustain=0; k->bend=0; k->rpn_lsb=k->rpn_msb=127; break;
 default: break;
 }
}

/* ---- the sequencer ---- */
static uint32_t vlq(midi_track_t *t)
{
 uint32_t v=0,i;
 for(i=0;i<4u && t->p<t->end;++i) { uint32_t b=*t->p++; v=v<<7|(b&127u); if(!(b&128u))return v; }
 t->done=1;
 return 0;
}
static void chans_reset(void)
{
 uint32_t i;
 for(i=0;i<16u;++i) {
  midi_chan_t *k=M->chan+i;
  k->bend=0; k->program=0; k->vol=100; k->expr=127; k->pan=64; k->sustain=0; k->rpn_lsb=k->rpn_msb=127; k->range=2;
 }
}
/* Frames per tick, 16.16: microseconds per quarter over the division, or
 * an SMPTE division's frames per second times ticks per frame. */
static void tempo(uint32_t us)
{
 uint64_t rate=snd_state()->rate;
 if(M->division&0x8000u) {
  uint32_t fps=256u-(M->division>>8),per=(fps==29u ? 2997u : fps*100u)*(M->division&255u);
  M->fpt_q16=(rate<<16)*100u/(per ? per : 1u);
 } else M->fpt_q16=((uint64_t)us*rate<<16)/(1000000u*(uint64_t)M->division);
}
static uint32_t frame_of(uint32_t tick) { return (uint32_t)((M->base_q16+(uint64_t)(tick-M->base_tick)*M->fpt_q16)>>16); }
static void event(midi_track_t *t,uint32_t off)
{
 uint32_t b=*t->p,ch,d0,d1,n;
 if(b==0xffu) {
  uint32_t type;
  if(t->end-t->p<2) { t->done=1; return; }
  type=t->p[1]; t->p+=2; n=vlq(t);
  if(n>(uint32_t)(t->end-t->p)) { t->done=1; return; }
  if(type==0x51u && n==3u) {
   M->base_q16+=(uint64_t)(t->tick-M->base_tick)*M->fpt_q16; M->base_tick=t->tick;
   tempo((uint32_t)t->p[0]<<16|(uint32_t)t->p[1]<<8|t->p[2]);
  }
  t->p+=n;
  if(type==0x2fu)t->done=1;
 } else if(b==0xf0u || b==0xf7u) {
  ++t->p; n=vlq(t);
  if(n>(uint32_t)(t->end-t->p)) { t->done=1; return; }
  t->p+=n; t->status=0;
 } else {
  if(b&128u) { t->status=(uint8_t)b; ++t->p; }
  b=t->status; n=(b>>4)==0xcu || (b>>4)==0xdu ? 1u : 2u;
  if(!b || b>=0xf0u || n>(uint32_t)(t->end-t->p)) { t->done=1; return; }
  ch=b&15u; d0=t->p[0]&127u; d1=n>1u ? t->p[1]&127u : 0u; t->p+=n;
  switch(b>>4) {
  case 0x8: note_off(ch,d0); break;
  case 0x9: if(d1)note_on(ch,d0,d1,off); else note_off(ch,d0); break;
  case 0xb: controller(ch,d0,d1); break;
  case 0xc: M->chan[ch].program=(uint8_t)d0; break;
  case 0xe: M->chan[ch].bend=(int16_t)((int32_t)(d1<<7|d0)-8192); break;
  default: break;
  }
 }
 if(!t->done) {
  if(t->p>=t->end)t->done=1; else t->tick+=vlq(t);
 }
 if(t->done && t->tick>M->end_tick)M->end_tick=t->tick;
}
/* The song from its start at output frame `frame`: every track at its
 * first event (its delta read), the channels reset, 120 beats per minute;
 * voices still sounding are released. */
static void restart(uint32_t frame)
{
 uint32_t i;
 for(i=0;i<M->ntracks;++i) {
  midi_track_t *t=M->track+i;
  t->p=M->begin[i]; t->tick=0; t->status=0; t->done=t->p>=t->end;
  if(!t->done)t->tick=vlq(t);
 }
 chans_reset(); M->end_tick=0;
 M->base_q16=(uint64_t)frame<<16; M->base_tick=0; M->pass=frame; tempo(500000u);
 for(i=0;i<MIDI_VOICES;++i)if(M->voice[i].s.on)release(M->voice+i);
}
/* The events of output frames [frame, frame + n): each at its frame,
 * in tick order, tracks in file order at equal ticks. */
static void sequence(uint32_t n)
{
 while(!M->ended) {
  midi_track_t *t=NULL; uint32_t i,f;
  for(i=0;i<M->ntracks;++i)if(!M->track[i].done && (!t || M->track[i].tick<t->tick))t=M->track+i;
  if(!t) {
   f=frame_of(M->end_tick);
   if(f>=M->frame+n)return;
   /* A pass of no length never loops. */
   if(!M->loop || f<=M->pass) { M->ended=1; return; }
   ++M->loops;
   VLOG("snd-song-loop: frame=%llu song_frame=%lu\n",(unsigned long long)(snd_state()->mix_frames+(f>M->frame ? f-M->frame : 0u)),
        (unsigned long)f);
   restart(f);
   continue;
  }
  f=frame_of(t->tick);
  if(f>=M->frame+n)return;
  event(t,f>M->frame ? f-M->frame : 0u);
 }
}

/* ---- planning ---- */
static void mix_voice(midi_voice_t *v,uint32_t n,b64_snd_job_t *job)
{
 snd_state_t *g=snd_state(); midi_chan_t *k=M->chan+v->chan;
 uint32_t at=v->start_at,c0=at,step=v->base_step;
 if(k->bend) {
  step=(uint32_t)((uint64_t)step*pow2c((int32_t)k->bend*k->range*100/8192)>>16);
 }
 if(step>=(STEP_MAX<<16))step=(STEP_MAX<<16)-1u;
 if(!step)step=1;
 v->s.step=step;
 while(c0<n) {
  uint32_t amp,tm,c1=n,a; int32_t cb,p,gl,gr,gain; int result;
  tm=v->t+(c0-at);
  cb=envelope(v,tm,&amp);
  if(v->released || tm<v->a_end || (v->dc_frames && cb<v->sus_cb && tm>=v->h_end))
   c1=(c0/MIDI_CHUNK+1u)*MIDI_CHUNK<n ? (c0/MIDI_CHUNK+1u)*MIDI_CHUNK : n;
  cb=envelope(v,v->t+((c0+c1)>>1)-at,&amp);
  if(v->released && cb>=960) { voice_off(v); return; }
  if(!v->released && tm>=v->h_end && v->sus_cb>=960 && cb>=960) { voice_off(v); return; }
  a=cb_amp(v->static_cb+curve_cb(k->vol)+curve_cb(k->expr)+cb)*amp>>15;
  /* Full scale (a voice at 0 cB, music volume 255): gain 510, a full-scale
   * sample at -24 dB in the output (effects: -6 dB), so 16 loud voices
   * rarely clip (docs/design/midi.md 4). */
  gain=(int32_t)(a*(uint32_t)g->mus>>14);
  p=(int8_t)v->region[7]+(int32_t)k->pan-64; p=p<-64 ? -64 : p>63 ? 63 : p;
  gl=p>0 ? gain*(64-p)/64 : gain; gr=p<0 ? gain*(64+p)/64 : gain;
  if(job && b64_snd_job_bytes-job->bytes<3u*(sizeof(b64_snd_op_t)+B64_SND_SEG_MAX*sizeof(b64_snd_seg_t))) {
   voice_off(v); ++M->budget; return;
  }
  result=snd_mix_stream(&v->s,c0,c1,gl,gr,job);
  if(result!=1) { voice_off(v); return; }
  c0=c1;
 }
 v->t+=n-at; v->start_at=0;
}
void midi_plan(uint32_t n,uint32_t room,b64_snd_job_t *job)
{
 uint32_t i,on=0,limit=room<MIDI_VOICES ? room : MIDI_VOICES;
 if(!M || !M->on)return;
 sequence(n);
 for(i=0;i<MIDI_VOICES;++i)on+=M->voice[i].s.on;
 /* Effects first: the oldest voices (released ones first) give way. */
 while(on>limit) {
  voice_off(victim(0)); --on; ++M->budget;
 }
 if(on>M->peak)M->peak=on;
 for(i=0;i<MIDI_VOICES;++i)if(M->voice[i].s.on)mix_voice(M->voice+i,n,job);
 M->frame+=n;
 if(M->ended) {
  for(i=0;i<MIDI_VOICES && !M->voice[i].s.on;++i) { }
  if(i==MIDI_VOICES) { M->on=0; VLOG("snd-song-end: frame=%llu\n",(unsigned long long)(snd_state()->mix_frames+n)); }
 }
}
void midi_stop(void)
{
 uint32_t i;
 if(!M)return;
 for(i=0;i<MIDI_VOICES;++i)voice_off(M->voice+i);
 M->on=0;
}

/* ---- loading a song (frame loop, outside the lock). Every record was
 * checked at boot (init_snd.c), so the reads here need no checks. ---- */
int32_t midi_song(const char *name,int loop,int restart_song)
{
 char key[12]; uint32_t i,n; const uint8_t *e=NULL,*p;
 if(!M)return -1;
 memset(key,0,sizeof(key));
 for(n=0;name[n] && n<12u;++n)key[n]=(char)(name[n]>='a' && name[n]<='z' ? name[n]-32 : name[n]);
 if(name[n])return -1;
 if(n>4u && !memcmp(key+n-4u,".MID",4))memset(key+n-4u,0,4);
 sys_snd_lock();
 if(M->on && M->song && !memcmp(M->name,key,12) && !restart_song) {
  M->loop=(uint8_t)(loop!=0); ++M->keeps; sys_snd_unlock(); return 0;
 }
 midi_stop(); M->song=0;
 sys_snd_unlock();
#ifndef B64_HOST
 /* No queued mix job may still read the row (the RSP runs it within a
  * command; the host mixes every buffer at once). */
 while(sys_snd_planned!=*sys_snd_done) { }
#endif
 /* A synchronous read needs no read pending (the tile cache's, the effect
  * streams'): served now, as a frame would. */
 b64_io_drain();
 b64_pack_load_part(&M->midd,0,M->row,(32u+32u*M->songs+15u)&~15u);
 for(i=0;i<M->songs && !e;++i)if(!memcmp(M->row+32u+32u*i,key,12))e=M->row+32u+32u*i;
 if(!e) { ++M->missing; return -1; }
 n=(uint32_t)(e-M->row-32u)/32u;
 b64_pack_load_part(&M->midd,R32(e+12),M->row,R32(e+16));
 p=M->row;
 M->nprog=R16(p+6); M->nsamples=R16(p+10); M->ntracks=R16(p+20); M->division=R16(p+22);
 M->programs=p+32; M->regions=M->programs+8u*M->nprog; M->samples=M->regions+24u*R16(p+8);
 for(i=0;i<M->nsamples;++i) {
  const uint8_t *s=M->samples+24u*i;
  b64_pack_load_part(&M->midb,R32(s),M->row+R32(s+4),((((R32(s+8)+15u)>>4)*9u)+15u)&~15u);
 }
 for(i=0;i<M->ntracks;++i) {
  const uint8_t *t=M->samples+24u*M->nsamples+8u*i;
  M->begin[i]=p+R32(t); M->track[i].end=p+R32(t)+R32(t+4);
 }
 sys_snd_lock();
 restart(0); M->frame=0; M->loop=(uint8_t)(loop!=0); M->ended=0;
 memcpy(M->name,key,12); M->song=n+1u;
 M->on=1; ++M->starts;
 VLOG("snd-song: name=%.12s frame=%llu\n",key,(unsigned long long)snd_state()->mix_frames);
 sys_snd_unlock();
 return 0;
}
void midi_report(void)
{
 if(!M)return;
 log_printf("snd-midi: songs=%lu row=%lu starts=%lu keeps=%lu loops=%lu notes=%lu stolen=%lu budget=%lu excl=%lu "
  "peak=%lu missing=%lu playing=%u\n",(unsigned long)M->songs,(unsigned long)M->row_bytes,
  (unsigned long)M->starts,(unsigned long)M->keeps,(unsigned long)M->loops,(unsigned long)M->notes,
  (unsigned long)M->stolen,(unsigned long)M->budget,(unsigned long)M->excl_cuts,(unsigned long)M->peak,
  (unsigned long)M->missing,M->on);
}
