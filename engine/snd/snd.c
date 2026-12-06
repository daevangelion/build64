/* SPDX-License-Identifier: MIT */
/* Sound service, streaming and the integer CPU mixer
 * (docs/formats/n64-snd.md, n64-music.md). The voice structure (piece slots
 * per stream, one boot arena, the mixer's centre and difference banks)
 * follows MIT tr64 fee7054 engine/snd/snd.c; the codec, decode runs, voice
 * rule, 3D rule, ambient sources and music transport are build64's. */
#include <string.h>
#ifdef B64_HOST
#include <stdlib.h>
#endif
#include "b64/snd.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/res.h"
#include "b64/limits.h"
#include "b64/net.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "b64/code.h"
#include "engine/code/boot.h"
#include "engine/snd/sndint.h"
#include "engine/snd/midi.h"
static snd_state_t G;
snd_state_t *snd_state(void) { return &G; }
uint32_t b64_snd_job_bytes=B64_SND_JOB_BYTES;
/* Host builds with B64_SND_VOICELOG set: the events of eng_snd_voice_* and
 * the music, each with its output frame (test/run/sw-snd-wav.py rebuilds
 * the output from them sample for sample). */
#ifdef B64_HOST
static int voicelog(void)
{
 static int on=-1;
 if(on<0) { const char *e=getenv("B64_SND_VOICELOG"); on=e && *e && *e!='0'; }
 return on;
}
#define VLOG(...) do { if(voicelog())log_printf(__VA_ARGS__); } while(0)
#else
#define VLOG(...) do { } while(0)
#endif
static const int16_t quarter[257]={
 0,101,201,302,402,503,603,704,804,904,1005,1105,1205,1306,1406,1506,1606,1706,1806,1906,2006,2105,2205,2305,
 2404,2503,2603,2702,2801,2900,2999,3098,3196,3295,3393,3492,3590,3688,3786,3883,3981,4078,4176,4273,4370,4467,
 4563,4660,4756,4852,4948,5044,5139,5235,5330,5425,5520,5614,5708,5803,5897,5990,6084,6177,6270,6363,6455,6547,
 6639,6731,6823,6914,7005,7096,7186,7276,7366,7456,7545,7635,7723,7812,7900,7988,8076,8163,8250,8337,8423,8509,
 8595,8680,8765,8850,8935,9019,9102,9186,9269,9352,9434,9516,9598,9679,9760,9841,9921,10001,10080,10159,10238,
 10316,10394,10471,10549,10625,10702,10778,10853,10928,11003,11077,11151,11224,11297,11370,11442,11514,11585,
 11656,11727,11797,11866,11935,12004,12072,12140,12207,12274,12340,12406,12472,12537,12601,12665,12729,12792,
 12854,12916,12978,13039,13100,13160,13219,13279,13337,13395,13453,13510,13567,13623,13678,13733,13788,13842,
 13896,13949,14001,14053,14104,14155,14206,14256,14305,14354,14402,14449,14497,14543,14589,14635,14680,14724,
 14768,14811,14854,14896,14937,14978,15019,15059,15098,15137,15175,15213,15250,15286,15322,15357,15392,15426,
 15460,15493,15525,15557,15588,15619,15649,15679,15707,15736,15763,15791,15817,15843,15868,15893,15917,15941,
 15964,15986,16008,16029,16049,16069,16088,16107,16125,16143,16160,16176,16192,16207,16221,16235,16248,16261,
 16273,16284,16295,16305,16315,16324,16332,16340,16347,16353,16359,16364,16369,16373,16376,16379,16381,16383,
 16384,16384};
/* sin(2*pi*a/2048) in Q14 (Build angle units). */
static int32_t sin14(int32_t a)
{
 uint32_t i=(uint32_t)a&511u,q=((uint32_t)a>>9)&3u;
 int32_t v=quarter[(q&1u) ? (512u-i)>>1 : i>>1];
 return q>=2 ? -v : v;
}
static uint32_t isqrt(uint64_t n)
{
 uint64_t r=0,bit=(uint64_t)1<<62;
 while(bit>n)bit>>=2;
 while(bit) {
  if(n>=r+bit) { n-=r+bit; r=(r>>1)+bit; } else r>>=1;
  bit>>=2;
 }
 return (uint32_t)r;
}

/* ---- codec 2 (B64A): docs/formats/n64-snd.md section 2 ---- */
/* One loop per filter, so the predictor coefficients are constants. A 4-bit
 * residual r * 4096 >> shift (shift <= 12, exact) is the nibble moved to the
 * top of a word and shifted back down arithmetically by 16 + shift. The
 * clamp is one unsigned compare on the common path. */
#define CLAMP16(x) ((x)>32767 ? 32767 : (x)< -32768 ? -32768 : (x))
#define STEP(I,R,K0,K1) do { int32_t x=(R)+((h1*(K0)+h2*(K1)+32)>>6); \
  if((uint32_t)(x+32768)>65535u)x=x<0 ? -32768 : 32767; \
  h2=h1; h1=x; raw[I]=(int16_t)x; } while(0)
#define LOOP4(K0,K1) for(i=0;i<8u;++i) { uint32_t b=f[1u+i]; \
  STEP(2u*i,(int32_t)((b&0xf0u)<<24)>>down,K0,K1); STEP(2u*i+1u,(int32_t)(b<<28)>>down,K0,K1); }
#define LOOP3(K0,K1) for(i=0;i<16u;++i) { uint32_t w=i<8u ? w0 : w1; \
  STEP(i,(((int32_t)((w>>(21u-3u*(i&7u)))&7u)^4)-4)*8192>>shift,K0,K1); }
/* `frames` consecutive frames of `bits` from f (inside one piece) into raw. */
static void decode(b64_snd_dec_t *d,uint32_t bits,const uint8_t *f,uint32_t frames,int16_t *raw)
{
 int32_t h1=d->h1,h2=d->h2;
 uint32_t fb=1u+2u*bits,most=bits==4 ? 12u : 13u;
 for(;frames;--frames,f+=fb,raw+=16) {
  uint32_t i,filter=f[0]>>4,shift=f[0]&15u,down=16u+shift;
  if(filter>4 || shift>most)sys_error("snd: invalid frame header %02x",f[0]);
  if(fb==9u) {
   switch(filter) {
    case 0: LOOP4(0,0); break;
    case 1: LOOP4(60,0); break;
    case 2: LOOP4(115,-52); break;
    case 3: LOOP4(98,-55); break;
    default: LOOP4(122,-60); break;
   }
  } else {
   uint32_t w0=(uint32_t)f[1]<<16|(uint32_t)f[2]<<8|f[3],w1=(uint32_t)f[4]<<16|(uint32_t)f[5]<<8|f[6];
   switch(filter) {
    case 0: LOOP3(0,0); break;
    case 1: LOOP3(60,0); break;
    case 2: LOOP3(115,-52); break;
    case 3: LOOP3(98,-55); break;
    default: LOOP3(122,-60); break;
   }
  }
 }
 d->h1=(int16_t)h1; d->h2=(int16_t)h2;
}

/* ---- streaming through engine/io ---- */
/* Frame f and the number of frames after it in the same memory (to the end
 * of its piece, or of a resident sample); NULL while its piece is not in. A
 * read engine/io has finished counts before the pump's poll has seen it. */
static const uint8_t *frame_span(const stream_t *s,uint32_t f,uint32_t *run)
{
 uint32_t p,i;
 if(s->resident) { *run=((s->samples+15u)>>4)-f; return s->resident+f*s->fb; }
 p=f/s->fpp;
 for(i=0;i<SLOTS;++i) {
  const slot_t *t=s->slot+i;
  if((t->valid || (t->pending && t->req.state==B64_IO_DONE)) && t->gen==s->gen && t->piece==p) {
   *run=(p+1u)*s->fpp-f;
   return t->data+(f-p*s->fpp)*s->fb;
  }
 }
 return NULL;
}
/* Reads in flight: see which are done (each raises `need`). */
static void poll_all(void)
{
 uint32_t i=0;
 while(i<G.inflight) {
  slot_t *t=G.fly[i];
  if(t->req.state==B64_IO_FAILED)sys_error("snd: cart read failed rom=%lu",(unsigned long)t->req.offset);
  if(t->req.state!=B64_IO_DONE) { ++i; continue; }
  {
   /* Submit to seen done: queueing, the DMA and the polling delay. */
   uint32_t ticks=sys_profile_ticks()-t->submitted;
   t->pending=0; t->valid=1; G.fly[i]=G.fly[--G.inflight];
   G.read_ticks+=ticks; ++G.reads_done; if(ticks>G.read_ticks_max)G.read_ticks_max=ticks;
   /* A slot and a place in the queue are free again. */
   G.need=1;
  }
 }
}
static int request(stream_t *s,slot_t *t,uint32_t piece)
{
 uint32_t off=piece*s->piece_bytes,n=s->bytes-off; int result;
 /* A slot holding data while a mix job waits to run (prefetch_to). */
 if(t->valid && sys_snd_planned!=*sys_snd_done) {
#ifdef B64_RCPPROF
  ++G.pinned;
#endif
  G.need=1; return 0;
 }
 if(n>s->piece_bytes)n=s->piece_bytes;
 n=ALIGN16(n);
 /* Reads spend a credit (b64_snd_tick). */
 if(n>G.credit || G.inflight>=INFLIGHT) { ++G.deferred; return 0; }
 memset(&t->req,0,sizeof(t->req));
 t->req.dst=t->data; t->req.offset=s->rom+off; t->req.size=n;
 result=b64_io_submit_first(&t->req);
 if(result==B64_IO_SUBMIT_BUSY) { ++G.busy; G.need=1; return 0; }
 if(result)sys_error("snd: read rejected rom=%lu bytes=%lu",(unsigned long)t->req.offset,(unsigned long)n);
 t->piece=piece; t->gen=s->gen; t->valid=0; t->pending=1;
 G.fly[G.inflight++]=t;
 t->submitted=sys_profile_ticks();
 G.credit-=n; G.tick_bytes+=n; if(G.tick_bytes>G.tick_peak)G.tick_peak=G.tick_bytes;
 ++G.reads; G.read_bytes+=n;
 return 1;
}
static int holds(const stream_t *s,const slot_t *t,uint32_t piece)
{ return (t->valid || t->pending) && t->gen==s->gen && t->piece==piece; }
/* Keep the piece being played and the three after it (after the last
 * piece: the loop's) in the four slots, nearest first, every missing one
 * requested at once. The mixer keeps consuming from the AI interrupt while
 * the frame loop is busy, so the lookahead (at least 3 x 1,008 B, 488 ms of
 * an effect stored at 11,025 Hz, 244 ms of one kept at 22,050) must cover
 * the longest stretch between two calls: measured 130-170 ms in play scenes
 * with the per-tick state hash. A slot whose read is in flight is never
 * reused, whatever sound it was for, and no slot holding data while a mix
 * job is queued but not yet executed (request; snd_sys.h sys_snd_done):
 * the cart's RSP runs a job after it is planned, behind the graphics
 * command it is in, and the piece the job ends with is no longer wanted
 * once the plan has moved the stream past it, so the next piece's read
 * could land in it first (a stretch of a later piece decoded in its
 * place). That read waits for a later pump. Only a stream whose `plan` is
 * raised is looked at; it is lowered once all its wanted pieces are in or
 * asked for. */
static void prefetch_to(stream_t *s,uint32_t depth)
{
 uint32_t pieces=s->pieces,want[SLOTS],count=0,i,j,k,frames=(s->samples+15u)>>4,f;
 if(!s->plan)return;
 if(!s->on || s->resident) { s->plan=0; return; }
 f=s->spos>>4;
 if(f>=frames) { if(s->loop==NONE) { s->mark=NONE; s->plan=0; return; } f=s->loop>>4; }
 want[count++]=f/s->fpp;
 s->mark=(want[0]+1u)*s->fpp;
 while(count<SLOTS) {
  uint32_t p=want[count-1u],next=p+1u<pieces ? p+1u : s->loop!=NONE ? (s->loop>>4)/s->fpp : NONE;
  for(i=0;i<count && next!=NONE;++i)if(want[i]==next)next=NONE;
  if(next==NONE)break;
  want[count++]=next;
 }
 for(i=0;i<count && i<depth;++i) {
  for(j=0;j<SLOTS && !holds(s,s->slot+j,want[i]);++j) { }
  if(j<SLOTS)continue;
  /* A slot with no read in flight holding none of the wanted pieces. */
  for(j=0;j<SLOTS;++j) {
   if(s->slot[j].pending)continue;
   for(k=0;k<count && !holds(s,s->slot+j,want[k]);++k) { }
   if(k==count)break;
  }
  /* Nearest first: a refused read (allowance, queue, a slot still to be
   * decoded from) stops the rest. */
  if(j==SLOTS || !request(s,s->slot+j,want[i]))return;
 }
 if(depth>=count)s->plan=0;
}
static void prefetch(stream_t *s) { prefetch_to(s,SLOTS); }
/* The step (source samples per output frame, 16.16) of a playback rate in
 * Hz, below STEP_MAX (the gather run's bound). */
static void set_rate(stream_t *s,uint32_t rate)
{
 if(rate>=STEP_MAX*G.rate)rate=STEP_MAX*G.rate-1u;
 s->step=(uint32_t)(((uint64_t)rate<<16)/G.rate);
}
static void stream_start(stream_t *s,const uint8_t *resident,uint32_t rom,uint32_t samples,
                         uint32_t bits,uint32_t piece_bytes,uint32_t rate)
{
 uint32_t fb=1u+2u*bits;
 s->resident=resident; s->rom=rom; s->samples=samples; s->fb=(uint8_t)fb; s->bits=(uint8_t)bits;
 s->bytes=((samples+15u)>>4)*fb; s->piece_bytes=piece_bytes; s->fpp=piece_bytes/fb;
 s->pieces=(s->bytes+piece_bytes-1u)/piece_bytes; s->mark=resident ? NONE : 0u;
 ++s->gen; s->spos=0; s->dec_frame=NONE; s->frac=0; s->loop=NONE; s->npend=0;
 s->sethist=1; s->set_h1=s->set_h2=0;
 s->started=0; s->on=1; s->plan=1;
 set_rate(s,rate);
 G.need=1;
}
/* Add count output frames of src, sampled at frac + c*step (16.16), times g
 * into the centre bank and, for a panned voice (dif != NULL), times d into
 * the right-minus-left bank in the same pass. The data's rates on the
 * 11,025 Hz output are step 1 (every stored effect and the music) and step 2
 * (a 22,050 Hz sample kept at its rate): loops without the position
 * arithmetic; pitched sounds take the general loop (nearest sample). */
/* Step 1 unrolled: the loads of the next samples fill the multiplier's
 * latency. */
#define SPAN(ADD) do { \
  if(step==65536u) { src+=frac>>16; _Pragma("GCC unroll 4") for(c=0;c<count;++c)ADD(c,src[c]); } \
  else if(step==131072u) { src+=frac>>16; for(c=0;c<count;++c)ADD(c,src[2u*c]); } \
  else for(c=0;c<count;++c,frac+=step)ADD(c,src[frac>>16]); } while(0)
#define ADD_C(C,V) (acc[C]+=(V)*g)
#define ADD_CD(C,V) do { int32_t v_=(V); acc[C]+=v_*g; dif[C]+=v_*d; } while(0)
static void add_span(int32_t *acc,int32_t *dif,const int16_t *src,uint32_t count,uint32_t frac,uint32_t step,
                     int32_t g,int32_t d)
{
 uint32_t c;
 if(dif)SPAN(ADD_CD); else SPAN(ADD_C);
}
/* Execute one op (snd_sys.h) into the accumulators of an n-frame buffer:
 * decode its segments after the held samples into one run, whole frames at
 * a time, then resample the run in one loop and hold what is left. */
static void exec_op(const b64_snd_op_t *o,const b64_snd_seg_t *seg,uint32_t n)
{
 b64_snd_dec_t *d=(b64_snd_dec_t *)(uintptr_t)o->dec;
 int16_t *g=G.gather;
 uint32_t have=o->npend,i;
 memcpy(g,d->pend,have*2u);
 for(i=0;i<o->nseg;++i) {
  const b64_snd_seg_t *e=seg+i; const uint8_t *f=(const uint8_t *)(uintptr_t)e->addr;
  if(e->sethist) { d->h1=e->h1; d->h2=e->h2; }
  if(e->skip) {
   /* A loop start inside a frame: that frame alone, from its offset. */
   int16_t t[16];
   decode(d,o->bits,f,1u,t);
   memcpy(g+have,t+e->skip,e->take*2u);
  } else decode(d,o->bits,f,e->frames,g+have);
  have+=e->take;
 }
 if(o->gl || o->gr) {
  if(o->gl==o->gr)add_span(G.accm+o->out,NULL,g,o->count,o->frac,o->step,o->gl,0);
  else {
   if(!G.dpan) { memset(G.accd,0,n*4u); G.dpan=1; }
   add_span(G.accm+o->out,G.accd+o->out,g,o->count,o->frac,o->step,o->gl,(int32_t)o->gr-(int32_t)o->gl);
  }
 }
 memcpy(d->pend,g+o->used,(uint32_t)(o->have-o->used)*2u);
}
/* Plan up to m output frames of the stream from frame `at` of the buffer
 * as one op: the source samples the m frames need, whole frames at a time
 * as far as their piece goes (samples decoded but not yet played are held
 * for the next op), at most B64_SND_SEG_MAX runs. A silent voice (both
 * gains 0) is decoded and advanced but not added. 0: the stream ended; 1:
 * it plays on; 2: starved (data not yet read); 3: the op's runs are full
 * (fewer than m frames planned, the rest follow in another op). */
static int plan_op(stream_t *s,uint32_t m,uint32_t at,int32_t gl,int32_t gr,b64_snd_op_t *o,b64_snd_seg_t *seg)
{
 uint32_t frac=s->frac,step=s->step,have=s->npend,need,count,total,used,nseg=0;
 uint32_t frames=(s->samples+15u)>>4;
 int ended=0,full=0;
 need=((frac+(m-1u)*step)>>16)+1u;
 if(need+16u>B64_SND_OP_SAMPLES)sys_error("snd: run of %lu samples",(unsigned long)need);
 while(have<need) {
  uint32_t fi,off,k,run; const uint8_t *f; b64_snd_seg_t *e;
  if(nseg==B64_SND_SEG_MAX) { full=1; break; }
  if(s->spos>=s->samples) {
   if(s->loop==NONE) { ended=1; break; }
   s->spos=s->loop; s->sethist=1; s->set_h1=(int16_t)s->loop_h1; s->set_h2=(int16_t)s->loop_h2; s->dec_frame=NONE;
   s->plan=1; G.need=1;
   if(s==&G.music)++G.music_loops; else ++G.loops_taken;
  }
  fi=s->spos>>4;
  if(!(f=frame_span(s,fi,&run)))break;
  if(s->dec_frame!=NONE && s->dec_frame+1u!=fi)sys_error("snd: decode out of order");
  off=s->spos&15u;
  if(off) {
   run=1u; k=16u-off;
   if(k>s->samples-s->spos)k=s->samples-s->spos;
  } else {
   /* Whole frames: as many as the run needs, its piece holds and the
    * sample has (the decode run has room for one frame past need). */
   uint32_t want=(need-have+15u)>>4;
   if(run>want)run=want;
   if(run>frames-fi)run=frames-fi;
   k=run<<4;
   if(k>s->samples-s->spos)k=s->samples-s->spos;
  }
  e=seg+nseg++;
  e->addr=(uint32_t)(uintptr_t)f; e->frames=(uint16_t)run; e->take=(uint16_t)k; e->skip=(uint16_t)off;
  e->sethist=s->sethist; e->h1=s->set_h1; e->h2=s->set_h2; s->sethist=0;
  s->dec_frame=fi+run-1u;
  have+=k; s->spos+=k; s->started=1;
 }
 /* The next piece is being played from: plan the reads. */
 if((s->spos>>4)>=s->mark) { s->plan=1; G.need=1; }
 G.p_decoded+=have-s->npend;
 /* Output frames whose source position falls in the run. */
 count=(frac>>16)<have ? ((have<<16)-frac+step-1u)/step : 0u;
 if(count>m)count=m;
 if(full && !count)sys_error("snd: op of no frames");
 o->dec=(uint32_t)(uintptr_t)s->dec; o->count=(uint16_t)count; o->out=(uint16_t)at; o->frac=frac; o->step=step;
 o->gl=o->gr=0; o->npend=(uint16_t)s->npend; o->nseg=(uint16_t)nseg; o->have=(uint16_t)have; o->flags=0; o->bits=s->bits;
 if(count && (gl || gr)) {
  ++G.p_vmix;
  if(s->resident)++G.p_resident;
  if(step==65536u)++G.p_step1; else if(step==131072u)++G.p_step2; else ++G.p_other;
  if(gl!=gr)++G.p_panned;
  o->gl=(uint16_t)gl; o->gr=(uint16_t)gr;
 }
 total=frac+count*step; used=total>>16;
 if(used>have)used=have;
 o->used=(uint16_t)used;
 s->frac=total-(used<<16); s->npend=have-used;
 if(s->npend>PEND)sys_error("snd: %lu samples pending",(unsigned long)s->npend);
 if(count<m)return ended ? 0 : full ? 3 : 2;
 return 1;
}
/* Mix output frames at..n-1 of the stream: ops of at most
 * B64_SND_OP_SAMPLES source samples each, executed at once (job NULL) or
 * appended to the job. The ops reproduce one run over the frames exactly:
 * positions are frac + c x step throughout and the decoded samples are the
 * same sequence. 0: the stream ended; 1: it plays on; 2: starved. */
int snd_mix_stream(stream_t *s,uint32_t at,uint32_t n,int32_t gl,int32_t gr,b64_snd_job_t *job)
{
 int result=1; b64_snd_op_t *first=NULL,*last=NULL;
 while(at<n) {
  uint32_t m=n-at,cap=((((B64_SND_OP_SAMPLES-17u)<<16)-s->frac)/s->step)+1u;
  b64_snd_op_t *o; b64_snd_seg_t *seg;
  if(m>cap)m=cap;
  if(job) {
   uint32_t room=b64_snd_job_bytes-job->bytes;
   /* rsp_snd.S decodes 4-bit frames only. */
   if(room<sizeof(b64_snd_op_t)+B64_SND_SEG_MAX*sizeof(b64_snd_seg_t) || s->bits!=4u)
    sys_error("snd: mix job (%lu bytes, %u-bit)",(unsigned long)job->bytes,s->bits);
   o=(b64_snd_op_t *)(void *)((uint8_t *)job+job->bytes); seg=(b64_snd_seg_t *)(void *)(o+1);
  } else { o=&G.op.op; seg=G.op.seg; }
  result=plan_op(s,m,at,gl,gr,o,seg);
  if(o->nseg || o->count) {
   if(!job)exec_op(o,seg,n);
   else {
    job->bytes+=sizeof(b64_snd_op_t)+o->nseg*sizeof(b64_snd_seg_t); ++job->ops;
    if(!first)first=o;
    last=o;
   }
  }
  if(result==1)at+=m;
  else if(result==3) { at+=o->count; result=1; }
  else break;
 }
 if(first) { first->flags|=B64_SND_OP_FIRST; last->flags|=B64_SND_OP_LAST; }
 return result;
}

/* ---- tables ---- */
static const uint8_t *effect(int32_t id)
{
 uint32_t lo=0,hi=G.effect_count;
 if(id<1 || id>65535)return NULL;
 while(lo<hi) {
  uint32_t mid=lo+(hi-lo)/2u; const uint8_t *e=G.effects+16u*mid; uint32_t key=be16(e);
  if(key<(uint32_t)id)lo=mid+1u; else if(key>(uint32_t)id)hi=mid; else return e;
 }
 return NULL;
}
static const uint8_t *resident_of(uint32_t sample)
{
 uint32_t lo=0,hi=G.resident_count;
 while(lo<hi) {
  uint32_t mid=lo+(hi-lo)/2u;
  if(G.resident_sample[mid]<sample)lo=mid+1u; else if(G.resident_sample[mid]>sample)hi=mid; else return G.resident_data[mid];
 }
 return NULL;
}

/* ---- gains: the 3D rule of src-sound.md section 3, pan by direction ---- */
static int32_t pan14(int32_t dx,int32_t dy,int32_t lang)
{
 int64_t dot; uint32_t h=isqrt((uint64_t)((int64_t)dx*dx+(int64_t)dy*dy));
 if(!h)return 0;
 /* The listener's right is Build angle ang+512. */
 dot=(int64_t)dx*sin14(lang+1024)+(int64_t)dy*sin14(lang+512);
 dot/=h;
 return dot>16384 ? 16384 : dot< -16384 ? -16384 : (int32_t)dot;
}
/* The listener nearest (x, y, z): heights count a sixteenth, as in the
 * gains below. The first of equals. */
static const int32_t *nearest(int32_t x,int32_t y,int32_t z)
{
 int32_t k,best=0; uint64_t d=0;
 if(G.listeners<=1)return G.lis[0];   /* single player: no distances */
 for(k=0;k<G.listeners;++k) {
  int64_t dx=(int64_t)x-G.lis[k][0],dy=(int64_t)y-G.lis[k][1],dz=((int64_t)z-G.lis[k][2])/16;
  uint64_t e=(uint64_t)(dx*dx)+(uint64_t)(dy*dy)+(uint64_t)(dz*dz);
  if(!k || e<d) { d=e; best=k; }
 }
 return G.lis[best];
}
static void set_gains(int32_t *gl,int32_t *gr,int32_t vol,int32_t pan,int32_t master)
{
 int32_t g;
 vol=vol>255 ? 255 : vol<0 ? 0 : vol;
 g=vol*16*master/255;
 *gl=(int32_t)((int64_t)g*(16384-(pan>0 ? pan*7/10 : 0))/16384);
 *gr=(int32_t)((int64_t)g*(16384-(pan<0 ? -pan*7/10 : 0))/16384);
}
static void voice_gains(voice_t *v)
{
 int32_t vol,pan=0;
 if(v->flags&F_AMBIENT)return;
 if(v->flags&F_NAMED) { v->gl=v->lvl_l*16*G.fx/255; v->gr=v->lvl_r*16*G.fx/255; return; }
 if(v->flags&F_RAW)vol=v->relvol;
 else if(v->flags&F_3D) {
  const int32_t *l=nearest(v->x,v->y,v->z);
  int32_t dx=(v->x-l[0])>>4,dy=(v->y-l[1])>>4,dz=(v->z-l[2])>>8;
  uint32_t r=isqrt((uint64_t)((int64_t)dx*dx+(int64_t)dy*dy+(int64_t)dz*dz)),d=(r>>2)+(r>>3);
  if(d<64u)d=64u;
  vol=(int32_t)((int64_t)v->relvol*80/(int64_t)d);
  pan=pan14(dx,dy,l[3]);
 } else vol=v->relvol*80;
 set_gains(&v->gl,&v->gr,vol,pan,G.fx);
}
static uint32_t loudness(const voice_t *v) { return (uint32_t)(v->gl>v->gr ? v->gl : v->gr); }
#ifdef B64_HOST
void (*b64_snd_observe)(int32_t kind,int32_t sfx,uint32_t owner,uint32_t flags,int32_t again,int32_t looping);
static void observe(int32_t kind,int32_t id,uint32_t owner,uint32_t flags)
{
 uint32_t i; int32_t n=0,l=0;
 if(owner)for(i=0;i<VOICES;++i)if(G.voice[i].s.on && G.voice[i].owner==owner && G.voice[i].sfx==(uint16_t)id) {
  ++n; l+=G.voice[i].s.loop!=NONE;
 }
 b64_snd_observe(kind,id,owner,flags,n,l);
}
#define OBSERVE(kind,id,owner,flags) do { if(b64_snd_observe)observe(kind,id,owner,flags); } while(0)
#else
#define OBSERVE(kind,id,owner,flags) do { } while(0)
#endif
static void voice_free(voice_t *v)
{
 if(v->flags&F_AMBIENT && v->ambient>=0)G.ambient[v->ambient].voice=-1;
 v->s.on=0; v->flags=0; v->owner=0; v->ambient=-1;
}

/* ---- the voice rule ----
 * A free voice if there is one. Otherwise the voice with the lowest priority
 * is taken when its priority is not above the new sound's (ties: the oldest);
 * else the new sound is refused. Priority: ambient voices 0 + loudness,
 * every other voice 65536 + loudness (loudness = the larger channel gain). */
static voice_t *take_voice(uint32_t prio)
{
 uint32_t i; voice_t *best=NULL;
 for(i=0;i<VOICES;++i)if(!G.voice[i].s.on)return G.voice+i;
 for(i=0;i<VOICES;++i) {
  voice_t *v=G.voice+i;
  if(!best || v->prio<best->prio || (v->prio==best->prio && v->age<best->age))best=v;
 }
 if(best->prio>prio) { ++G.refused; return NULL; }
 if(best->flags&F_NAMED)VLOG("snd-vend: handle=%ld frame=%llu\n",(long)best->handle,(unsigned long long)G.mix_frames);
 ++G.stolen; voice_free(best);
 return best;
}
static int start(int32_t id,uint32_t owner,int32_t x,int32_t y,int32_t z,int32_t volume,
                 int32_t pitch,uint32_t flags,int32_t ambient,int32_t gl,int32_t gr)
{
 const uint8_t *e,*smp; voice_t *v,probe; uint32_t sample,rate,loop,prio;
 if(!G.on)return -1;
 e=effect(id);
 if(!e) { ++G.unknown; return -1; }
 sample=be16(e+2);
 if(sample==0xffffu) { ++G.dangling; return -1; }
 if(sample>=G.sample_count)sys_error("snd: effect %ld sample %lu",(long)id,(unsigned long)sample);
 memset(&probe,0,sizeof(probe));
 /* A raw volume is the final 0..255 gain, 0 included. */
 probe.relvol=(flags&F_RAW) ? (volume>0 ? volume : 0) : volume>0 ? volume : (int32_t)be16(e+6);
 probe.flags=(uint8_t)flags;
 probe.x=x; probe.y=y; probe.z=z; probe.ambient=ambient;
 if(ambient>=0) { probe.gl=gl; probe.gr=gr; } else voice_gains(&probe);
 prio=(ambient>=0 ? 0u : 65536u)+loudness(&probe);
 v=take_voice(prio);
 if(!v)return -1;
 smp=G.samples+16u*sample;
 /* The entry's rate times the pitch, over the sample's storage shift (a
  * 22,050 Hz sample stored at 11,025 Hz: shift 1). */
 rate=(uint32_t)(((uint64_t)(pitch>0 ? (uint32_t)pitch : be32(e+8))*be16(e+4))>>(16u+smp[12]));
 stream_start(&v->s,resident_of(sample),G.sfxb_rom+be32(smp),be32(smp+8),G.bits,PIECE,rate ? rate : 1u);
 loop=be16(e+12);
 if((owner || ambient>=0) && (flags&F_LOOPALL)) { v->s.loop=0; v->s.loop_h1=v->s.loop_h2=0; }
 else if((owner || ambient>=0) && (flags&F_LOOP)) {
  if(loop!=0xffffu) {
   const uint8_t *l=G.loops+32u*loop;
   v->s.loop=be32(l); v->s.loop_h1=(int16_t)be16(l+16); v->s.loop_h2=(int16_t)be16(l+18);
  } else if(ambient>=0) { v->s.loop=0; v->s.loop_h1=v->s.loop_h2=0; }
 }
 v->owner=owner; v->relvol=probe.relvol; v->x=x; v->y=y; v->z=z; v->flags=(uint8_t)flags;
 v->ambient=ambient; v->gl=probe.gl; v->gr=probe.gr; v->prio=prio; v->age=++G.age;
 v->sfx=(uint16_t)id; v->played_at=(uint32_t)G.mix_frames;
 ++G.plays;
 prefetch(&v->s);
 return (int)(v-G.voice);
}

/* ---- Shadow Warrior's voices: SNDN samples, the game's levels, pitch and
 * priority (docs/specs/sw-audio.md 8.2). An SNDN sample entry: u32 offset
 * in SFXB, u32 stored samples, u16 source rate, u8 shift, u8 0, u32 source
 * samples. ---- */
static int32_t level(int32_t l) { return l<0 ? 0 : l>255 ? 255 : l; }
/* The playback rate: the source rate times the 16.16 pitch, over the
 * sample's storage shift. */
static uint32_t named_rate(uint32_t sample,int32_t pitch)
{
 const uint8_t *s=G.samples+16u*sample;
 uint32_t rate=(uint32_t)(((uint64_t)be16(s+8)*(uint32_t)(pitch>0 ? pitch : 65536))>>(16u+s[10]));
 return rate ? rate : 1u;
}
/* The voice of a live handle, else NULL. */
static voice_t *voice_of(int32_t handle)
{
 voice_t *v;
 if(handle<0)return NULL;
 v=G.voice+(uint32_t)handle%VOICES;
 return v->s.on && (v->flags&F_NAMED) && v->handle==handle ? v : NULL;
}
static int32_t start_named(int32_t sample,int32_t left,int32_t right,int32_t pitch,int32_t prio,uint32_t flags)
{
 const uint8_t *s; voice_t *v; uint32_t i;
 if(!G.on || !G.names)return -1;
 if(sample<0 || (uint32_t)sample>=G.sample_count) { ++G.unknown; return -1; }
 v=take_voice((uint32_t)(prio<0 ? 0 : prio>255 ? 255 : prio));
 if(!v)return -1;
 s=G.samples+16u*(uint32_t)sample;
 stream_start(&v->s,NULL,G.sfxb_rom+be32(s),be32(s+4),G.bits,PIECE,named_rate((uint32_t)sample,pitch));
 if(flags&ENG_SND_VOICE_LOOP) { v->s.loop=0; v->s.loop_h1=v->s.loop_h2=0; }
 i=(uint32_t)(v-G.voice);
 if(++G.serial>=0x7fffffffu/VOICES)G.serial=1;
 v->handle=(int32_t)(G.serial*VOICES+i);
 v->owner=0; v->relvol=0; v->x=v->y=v->z=0; v->flags=F_NAMED; v->ambient=-1;
 v->lvl_l=(uint8_t)level(left); v->lvl_r=(uint8_t)level(right); voice_gains(v);
 v->prio=(uint32_t)(prio<0 ? 0 : prio>255 ? 255 : prio); v->age=++G.age;
 v->sfx=(uint16_t)sample; v->played_at=(uint32_t)G.mix_frames;
 ++G.plays;
 prefetch(&v->s);
 return v->handle;
}
static int32_t voices_used(void)
{
 uint32_t i; int32_t n=0;
 for(i=0;i<VOICES;++i)n+=G.voice[i].s.on!=0;
 return n;
}

/* ---- the game's interface (include/b64/snd.h); the public wrappers at the
 * end take the lock (the cart mixes from the AI interrupt) ---- */
static void listeners(const int32_t (*xyza)[4],int32_t count)
{
 int32_t k;
 if(count<1 || count>4)sys_error("snd: %ld listeners",(long)count);
 for(k=0;k<count;++k) { G.lis[k][0]=xyza[k][0]; G.lis[k][1]=xyza[k][1]; G.lis[k][2]=xyza[k][2]; G.lis[k][3]=xyza[k][3]&2047; }
 G.listeners=count;
}
static void move(uint32_t owner,int32_t x,int32_t y,int32_t z)
{
 uint32_t i;
 if(!owner)return;
 for(i=0;i<VOICES;++i) {
  voice_t *v=G.voice+i;
  if(v->s.on && v->owner==owner) { v->x=x; v->y=y; v->z=z; voice_gains(v); }
 }
}
static void set_volume(uint32_t owner,int32_t volume)
{
 uint32_t i;
 if(!owner)return;
 for(i=0;i<VOICES;++i) {
  voice_t *v=G.voice+i;
  if(v->s.on && v->owner==owner) { v->relvol=volume>0 ? volume : 0; voice_gains(v); }
 }
}
static void stop(uint32_t owner)
{
 uint32_t i;
 if(!owner)return;
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on && G.voice[i].owner==owner) { voice_free(G.voice+i); ++G.stopped; }
}
static void end_loop(uint32_t owner)
{
 uint32_t i;
 if(!owner)return;
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on && G.voice[i].owner==owner)G.voice[i].s.loop=NONE;
}
static void stop_all(void)
{
 uint32_t i;
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on) {
  if(G.voice[i].flags&F_NAMED)VLOG("snd-vend: handle=%ld frame=%llu\n",(long)G.voice[i].handle,(unsigned long long)G.mix_frames);
  voice_free(G.voice+i); ++G.stopped;
 }
}
static int playing(uint32_t owner)
{
 uint32_t i;
 if(!owner)return 0;
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on && G.voice[i].owner==owner)return 1;
 return 0;
}
static int looping(uint32_t owner,int32_t sfx)
{
 uint32_t i;
 if(!owner)return 0;
 for(i=0;i<VOICES;++i) {
  const voice_t *v=G.voice+i;
  if(v->s.on && v->owner==owner && v->sfx==(uint16_t)sfx && v->s.loop!=NONE)return 1;
 }
 return 0;
}
/* The table is read-only after boot: no lock. */
int32_t eng_snd_sample_bytes(int32_t id)
{
 const uint8_t *e; uint32_t sample;
 if(!G.on || !(e=effect(id)))return -1;
 sample=be16(e+2);
 return sample==0xffffu ? -1 : (int32_t)be32(G.srcbytes+4u*sample);
}
static int ambient(int32_t id,int32_t x,int32_t y,int32_t z,int32_t near,int32_t far,int32_t volume)
{
 uint32_t i; const uint8_t *e;
 if(!G.on || !(e=effect(id)) || be16(e+2)==0xffffu || far<=near || near<0)return -1;
 for(i=0;i<AMBIENTS;++i)if(!G.ambient[i].used) {
  ambient_t *a=G.ambient+i;
  a->x=x; a->y=y; a->z=z; a->near=near; a->far=far; a->volume=volume; a->voice=-1; a->sfx=(uint16_t)id; a->used=1;
  return (int)i;
 }
 return -1;
}
static void ambient_clear(void)
{
 uint32_t i;
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on && (G.voice[i].flags&F_AMBIENT))voice_free(G.voice+i);
 memset(G.ambient,0,sizeof(G.ambient));
}
static const uint8_t *track_of(int32_t track)
{
 uint32_t i;
 for(i=0;i<G.track_count;++i)if((int32_t)be32(G.musd+32u+16u*i)==track)return G.musd+32u+16u*i;
 return NULL;
}
static void music(int32_t track,int32_t loop,int restart)
{
 const uint8_t *t;
 if(!G.on)return;
 if(track>0 && track==G.music_track && G.music.on && !restart) { G.music.loop=loop ? 0u : NONE; return; }
 /* A CD track or a stop ends a MIDI song. */
 midi_stop();
 if(G.music.on)VLOG("snd-mstop: frame=%llu\n",(unsigned long long)G.mix_frames);
 G.music.on=0; G.music_track=0; G.music_paused=0;
 if(track<=0)return;
 if(!(t=track_of(track))) {
  /* A pack with music that lacks the track: the cook left it off this cart
   * (tools/cook/carts.py). The shareware has no music at all. */
  if(G.track_count && G.music_missing<8u)log_printf("res-miss: music track %ld is not on this cart\n",(long)track);
  ++G.music_missing; return;
 }
 if(G.music_starts)++G.music_changes;
 ++G.music_starts;
 stream_start(&G.music,NULL,G.musb_rom+be32(t+4),be32(t+8),G.mbits,G.mpiece,G.mrate);
 G.music.loop=loop ? 0u : NONE; G.music.loop_h1=G.music.loop_h2=0;
 G.music_track=track; G.music_latency=0;
 prefetch(&G.music);
}
static void volume(int32_t fx,int32_t music)
{
 uint32_t i;
 G.fx=fx<0 ? 0 : fx>255 ? 255 : fx; G.mus=music<0 ? 0 : music>255 ? 255 : music;
 G.music_gain=G.mus*16;
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on)voice_gains(G.voice+i);
}

/* ---- ambient sources: audibility decides the voice ---- */
static void ambient_tick(void)
{
 uint32_t i;
 for(i=0;i<AMBIENTS;++i) {
  ambient_t *a=G.ambient+i; int32_t dx,dy,dz,vol,pan,gl,gr; uint32_t r;
  const int32_t *l;
  if(!a->used)continue;
  l=nearest(a->x,a->y,a->z);
  dx=a->x-l[0]; dy=a->y-l[1]; dz=(a->z-l[2])>>4;
  r=isqrt((uint64_t)((int64_t)dx*dx+(int64_t)dy*dy+(int64_t)dz*dz));
  vol=r<=(uint32_t)a->near ? a->volume : r>=(uint32_t)a->far ? 0 :
      (int32_t)((int64_t)a->volume*(a->far-(int32_t)r)/(a->far-a->near));
  pan=pan14(dx>>4,dy>>4,l[3]);
  set_gains(&gl,&gr,vol*80,pan,G.fx);
  if(a->voice>=0) {
   voice_t *v=G.voice+a->voice;
   if(!gl && !gr) { voice_free(v); ++G.ambient_stops; continue; }
   v->gl=gl; v->gr=gr; v->prio=(uint32_t)(gl>gr ? gl : gr);
  } else if(gl || gr) {
   int handle;
   OBSERVE(B64_SND_OBS_AMBIENT_VOICE,a->sfx,0,F_LOOP|F_AMBIENT);
   handle=start(a->sfx,0,a->x,a->y,a->z,a->volume,0,F_LOOP|F_AMBIENT,(int32_t)i,gl,gr);
   if(handle>=0) { a->voice=handle; ++G.ambient_starts; }
  }
 }
}

/* ---- boot, tick, pump, mix, report ---- */
void b64_snd_test_read_cap(uint32_t bytes) { sys_snd_lock(); G.read_cap=bytes; G.credit=0; sys_snd_unlock(); }
int b64_snd_test_effect(int32_t id,uint32_t *samples,uint32_t *rate,int *looped)
{
 const uint8_t *e;
 if(!G.on || !(e=effect(id)) || be16(e+2)==0xffffu)return -1;
 /* Samples at the entry's rate (a sample stored at half rate counts twice). */
 *samples=be32(G.samples+16u*be16(e+2)+8u)<<G.samples[16u*be16(e+2)+12u]; *rate=be16(e+4);
 *looped=be16(e+12)!=0xffffu;
 return 0;
}
void b64_snd_test_music_seek(uint32_t sample)
{
 sys_snd_lock();
 if(!G.music.on || sample>=G.music.samples)sys_error("snd: music seek %lu",(unsigned long)sample);
 G.music.spos=sample&~15u; G.music.dec_frame=NONE; G.music.sethist=1; G.music.set_h1=G.music.set_h2=0;
 G.music.frac=0; G.music.npend=0;
 G.music.plan=1;
 VLOG("snd-mseek: sample=%lu frame=%llu\n",(unsigned long)G.music.spos,(unsigned long long)G.mix_frames);
 prefetch(&G.music);
 sys_snd_unlock();
}
uint32_t b64_snd_test_music_samples(void) { return G.music.on ? G.music.samples : 0u; }
uint64_t b64_snd_test_frames(void) { return G.mix_frames; }
/* The boot runs in code unit `init` (engine/snd/init_snd.c). */
void b64_snd_boot(void)
{ (void)code_run("init",INIT_OP_SND_BOOT); }
static void prefetch_all(void)
{
 uint32_t i,depth;
 G.need=0;
 /* Every stream's nearest missing piece before anyone's next one: the reads
  * in flight are capped (INFLIGHT). */
 for(depth=1;depth<=SLOTS;++depth) {
  for(i=0;i<VOICES;++i)prefetch_to(&G.voice[i].s,depth);
  prefetch_to(&G.music,depth);
 }
}
void b64_snd_tick(uint32_t tick)
{
 uint32_t i;
 if(!G.on)return;
 sys_snd_lock();
 G.last_tick_us=sys_time_us(); if(!G.ticks)G.first_tick_us=G.last_tick_us;
 if(G.ticks) {
  uint32_t us=sys_profile_us(G.window_ticks+G.window_pump);
  G.total_us+=us;
  if(us>G.worst_us) { G.worst_us=us; G.worst_tick=tick; }
 }
 G.window_ticks=G.window_pump=0; G.tick_bytes=0;
 /* The read credit grows by the allowance for every 1/30 s of output (rate
  * / 30 frames), not per tick: the streams consume by output time, and a
  * tick can last several (the play scenes' state hash: 130-170 ms). It
  * holds at most three allowances (24 KiB; engine/io still bounds a frame to
  * 32), or one piece for an allowance cut below a piece (the starved
  * controls). */
 {
  uint32_t most=3u*G.read_cap>PIECE ? 3u*G.read_cap : PIECE;
  uint64_t grow=(G.mix_frames-G.credit_frames)*G.read_cap*30u/G.rate;
  G.credit_frames+=grow*G.rate/(30u*(G.read_cap ? G.read_cap : 1u));
  G.credit=grow>=most-G.credit ? most : G.credit+(uint32_t)grow;
 }
 /* The scene driver outside the lock: its calls take the lock themselves,
  * and a cutscene driver's reads and pictures (engine/cut) must not hold
  * the mixer off. */
 if(b64_snd_scene) { sys_snd_unlock(); b64_snd_scene(tick); sys_snd_lock(); }
 {
  /* The tick's own work (gains, ambient sources, planning) counts too. */
  uint32_t t=sys_profile_ticks();
  for(i=0;i<VOICES;++i)if(G.voice[i].s.on && (G.voice[i].flags&F_3D))voice_gains(G.voice+i);
  ambient_tick();
  prefetch_all();
  G.window_pump+=sys_profile_ticks()-t;
 }
 sys_snd_tick();
 ++G.ticks;
 sys_snd_unlock();
}
/* The pump's polling and planning, out of line: the fast path below keeps
 * no stack frame of its own. */
static void __attribute__((noinline)) pump_reads(void)
{
 uint32_t t0=sys_profile_ticks(),work;
 sys_snd_lock();
 ++G.p_prefetches;
 if(G.inflight)poll_all();
 if(G.need)prefetch_all();
 work=sys_profile_ticks()-t0;
 G.p_prefetch+=work; G.window_pump+=work;
 sys_snd_unlock();
}
void b64_snd_pump(void)
{
 /* Called from the frame loop's idle wait and from the renderer's loops
  * (hundreds of times a frame): the output decides when to look (the cart:
  * once a millisecond, before the engine's state is touched); reads are
  * then polled and planned, only while one is in flight or something
  * raised `need`. Without the sound sections the output never runs. */
 if(!sys_snd_pump() || !G.on)return;
 ++G.p_pumps;
 if(G.need || G.inflight)pump_reads();
}
/* The voices' share of an n-frame buffer: executed at once into the
 * accumulators (job NULL) or planned into the job. */
static void voices(uint32_t n,b64_snd_job_t *job)
{
 uint32_t i,active=0;
 ++G.p_mixes;
 for(i=0;G.on && i<VOICES;++i) {
  voice_t *v=G.voice+i; int result;
#ifdef B64_HOST
  int was=v->s.started;
#endif
  if(!v->s.on)continue;
  ++active;
  result=snd_mix_stream(&v->s,0,n,v->gl,v->gr,job);
#ifdef B64_HOST
  if(!was && v->s.started && (v->flags&F_NAMED))
   VLOG("snd-vstart: handle=%ld sample=%u frame=%llu gl=%ld gr=%ld step=%lu loop=%d\n",(long)v->handle,v->sfx,
        (unsigned long long)G.mix_frames,(long)v->gl,(long)v->gr,(unsigned long)v->s.step,v->s.loop!=NONE);
#endif
  if(result==0) { voice_free(v); ++G.ended; }
  else if(result==2) {
   if(v->s.started)++G.underruns; else ++G.waits;
  }
  if(v->s.started && v->played_at!=NONE) {
   uint32_t lat=(uint32_t)G.mix_frames-v->played_at;
   if(lat>G.latency_max)G.latency_max=lat;
   v->played_at=NONE;
  }
 }
 /* A paused track holds its place (eng_snd_music_pause). */
 if(G.on && G.music.on && !G.music_paused) {
  int result;
#ifdef B64_HOST
  int was=G.music.started;
#endif
  ++G.p_music;
  result=snd_mix_stream(&G.music,0,n,G.music_gain,G.music_gain,job);
#ifdef B64_HOST
  if(!was && G.music.started)
   VLOG("snd-mstart: track=%ld frame=%llu gain=%ld\n",(long)G.music_track,(unsigned long long)G.mix_frames,(long)G.music_gain);
#endif
  if(result==0)G.music.on=0;
  else if(result==2 && G.music.started)++G.music_underruns;
  else if(result==2)G.music_latency+=n;
  if(G.music.started && G.music_latency>G.music_latency_max)G.music_latency_max=G.music_latency;
 }
 /* MIDI: the streams the effects and the CD track leave (midi.h). */
 if(G.on && !G.music_paused)midi_plan(n,MIDI_STREAMS-active-(G.music.on ? 1u : 0u),job);
 if(active>G.peak)G.peak=active;
 G.mix_frames+=n;
}
/* The accumulators to the output: right = centre + difference, >> 13,
 * clamped. */
static void output(int16_t *out,uint32_t n)
{
 uint32_t i;
 if(G.dpan)for(i=0;i<n;++i) {
  int32_t m=G.accm[i],l=m>>13,r=(m+G.accd[i])>>13;
  if((uint32_t)(l+32768)>65535u || (uint32_t)(r+32768)>65535u) { ++G.clipped; l=CLAMP16(l); r=CLAMP16(r); }
  out[2*i]=(int16_t)l; out[2*i+1]=(int16_t)r;
 } else {
  /* Both channels equal: one word per frame (either byte order). */
  uint32_t *pair=(uint32_t *)(void *)out;
  for(i=0;i<n;++i) {
   int32_t l=G.accm[i]>>13;
   if((uint32_t)(l+32768)>65535u) { ++G.clipped; l=CLAMP16(l); }
   pair[i]=(uint32_t)l<<16 | ((uint32_t)l&0xffffu);
  }
 }
}
void b64_snd_mix(int16_t *out,uint32_t n)
{
 uint32_t t=sys_profile_ticks();
 if(n>B64_SND_MIX_MAX)sys_error("snd: mix of %lu frames",(unsigned long)n);
 if(!G.on) { memset(out,0,n*4u); return; }
 /* Centre bank always; the right-minus-left bank once a panned voice mixes. */
 memset(G.accm,0,n*4u); G.dpan=0;
 voices(n,NULL);
 output(out,n);
 t=sys_profile_ticks()-t;
 G.window_ticks+=t; if(t>G.buffer_peak)G.buffer_peak=t;
}
uint32_t b64_snd_plan(b64_snd_job_t *job,uint32_t n)
{
 uint32_t t=sys_profile_ticks();
 if(n>B64_SND_MIX_MAX)sys_error("snd: mix of %lu frames",(unsigned long)n);
 job->ops=0; job->frames=n; job->bytes=sizeof(*job);
 if(G.on)voices(n,job);
 t=sys_profile_ticks()-t;
 G.window_ticks+=t; if(t>G.buffer_peak)G.buffer_peak=t;
 return job->ops;
}
void b64_snd_exec(const b64_snd_job_t *job,int16_t *out)
{
 const uint8_t *p=(const uint8_t *)(job+1); uint32_t i,n=job->frames;
 memset(G.accm,0,n*4u); G.dpan=0;
 for(i=0;i<job->ops;++i) {
  const b64_snd_op_t *o=(const b64_snd_op_t *)(const void *)p;
  exec_op(o,(const b64_snd_seg_t *)(const void *)(o+1),n);
  p+=sizeof(*o)+o->nseg*sizeof(b64_snd_seg_t);
 }
 output(out,n);
}
/* The effects' decoders, the music's, then the MIDI voices' (init_snd.c). */
b64_snd_dec_t *b64_snd_decoders(uint32_t *count) { *count=G.dec ? VOICES+1u+(b64_midi ? MIDI_VOICES : 0u) : 0u; return G.dec; }
int b64_snd_decoders_equal(const b64_snd_dec_t *a,const b64_snd_dec_t *b)
{
 uint32_t i,count;
 (void)b64_snd_decoders(&count);
 for(i=0;i<count;++i) {
  const stream_t *s=i<VOICES ? &G.voice[i].s : i==VOICES ? &G.music : &b64_midi->voice[i-VOICES-1u].s;
  if(a[i].h1!=b[i].h1 || a[i].h2!=b[i].h2 || memcmp(a[i].pend,b[i].pend,s->npend*2u))return 0;
 }
 return 1;
}
void b64_snd_report(void)
{
 if(!G.on) { log_printf("snd: off\n"); return; }
 if(b64_snd_scene_report)b64_snd_scene_report();
 log_printf("snd-voices: plays=%lu unknown=%lu dangling=%lu stolen=%lu refused=%lu ended=%lu stopped=%lu peak=%lu "
  "underruns=%lu waits=%lu latency_max_frames=%lu loops=%lu ambient_starts=%lu ambient_stops=%lu\n",(unsigned long)G.plays,(unsigned long)G.unknown,
  (unsigned long)G.dangling,(unsigned long)G.stolen,(unsigned long)G.refused,(unsigned long)G.ended,
  (unsigned long)G.stopped,(unsigned long)G.peak,(unsigned long)G.underruns,(unsigned long)G.waits,
  (unsigned long)G.latency_max,(unsigned long)G.loops_taken,(unsigned long)G.ambient_starts,(unsigned long)G.ambient_stops);
 log_printf("snd-music: starts=%lu changes=%lu loops=%lu underruns=%lu missing=%lu latency_max_frames=%lu track=%ld playing=%u paused=%ld\n",
  (unsigned long)G.music_starts,(unsigned long)G.music_changes,(unsigned long)G.music_loops,(unsigned long)G.music_underruns,
  (unsigned long)G.music_missing,(unsigned long)G.music_latency_max,(long)G.music_track,G.music.on,(long)G.music_paused);
 midi_report();
 log_printf("snd-io: reads=%lu bytes=%llu tick_peak=%lu cap=%lu deferred=%lu busy=%lu read_us_mean=%lu read_us_max=%lu\n",
  (unsigned long)G.reads,
  (unsigned long long)G.read_bytes,(unsigned long)G.tick_peak,(unsigned long)G.read_cap,(unsigned long)G.deferred,
  (unsigned long)G.busy,G.reads_done ? (unsigned long)sys_profile_us((uint32_t)(G.read_ticks/G.reads_done)) : 0ul,
  (unsigned long)sys_profile_us(G.read_ticks_max));
 /* Audio CPU (mixes and the pump's own time) per 1/30 s of output (rate / 30
  * frames), whatever the tick rate was; worst per tick and per mix. */
 log_printf("snd-cost: ticks=%lu frames=%llu cpu_us_total=%lu mean_us_per_30hz=%lu worst_us_per_tick=%lu at_tick=%lu "
  "worst_us_per_buffer=%lu clipped=%lu tick_period_us=%lu\n",
  (unsigned long)G.ticks,(unsigned long long)G.mix_frames,(unsigned long)G.total_us,
  (unsigned long)(G.mix_frames ? G.total_us*G.rate/(30u*G.mix_frames) : 0u),(unsigned long)G.worst_us,(unsigned long)G.worst_tick,
  (unsigned long)sys_profile_us(G.buffer_peak),(unsigned long)G.clipped,
  G.ticks>1u ? (unsigned long)((G.last_tick_us-G.first_tick_us)/(G.ticks-1u)) : 0ul);
 {
  /* prefetch: the pump's polling and planning per 1/30 s of output (us,
   * part of snd-cost); pumps: the times the output let the pump look. */
  uint64_t f=G.mix_frames ? G.mix_frames : 1u,us=G.p_prefetch*sys_profile_us(1u<<20)>>20;
  log_printf("snd-prof: mixes=%lu prefetch=%lu pumps=%lu prefetches=%lu "
   "voice_mixes=%llu step1=%llu step2=%llu other=%llu panned=%llu resident=%llu music_mixes=%llu decoded=%llu\n",
   (unsigned long)G.p_mixes,(unsigned long)(us*G.rate/(30u*f)),(unsigned long)G.p_pumps,(unsigned long)G.p_prefetches,
   (unsigned long long)G.p_vmix,
   (unsigned long long)G.p_step1,(unsigned long long)G.p_step2,(unsigned long long)G.p_other,
   (unsigned long long)G.p_panned,(unsigned long long)G.p_resident,(unsigned long long)G.p_music,
   (unsigned long long)G.p_decoded);
 }
 sys_snd_report();
 log_flush();
}

/* ---- the public wrappers: the mixer runs in the AI interrupt on the cart,
 * so every change of the voices happens with it held off. On the online
 * server (b64_qw_capture set) each call is also reported as an event
 * (docs/design/net-qw.md 4.6); the voice table still runs, so
 * eng_snd_playing answers as in local play. ---- */
#ifdef B64_HOST
#define CAPTURE(call) do { if(b64_qw_capture)b64_qw_capture->call; } while(0)
#else
#define CAPTURE(call) do { } while(0)   /* the cart is never the server */
#endif
void eng_snd_listener(int32_t x,int32_t y,int32_t z,int32_t ang)
{ int32_t l[1][4]; l[0][0]=x; l[0][1]=y; l[0][2]=z; l[0][3]=ang; sys_snd_lock(); listeners(l,1); sys_snd_unlock(); }
void eng_snd_listeners(const int32_t (*xyza)[4],int32_t count)
{
 /* The online server has 0..8 players and no audio output: its voice
  * model (eng_snd_playing) keeps the first 4 listeners, or the last ones
  * while no player is in the match. */
#ifdef B64_HOST
 if(b64_qw_capture) { if(count<1)return; if(count>4)count=4; }
#endif
 sys_snd_lock(); listeners(xyza,count); sys_snd_unlock();
}
int eng_snd_play(int32_t id,uint32_t owner,int32_t x,int32_t y,int32_t z,int32_t vol,int32_t pitch,uint32_t flags)
{
 int handle;
 OBSERVE(B64_SND_OBS_PLAY,id,owner,flags);
 CAPTURE(snd_play(id,owner,x,y,z,vol,pitch,flags));
 sys_snd_lock(); handle=start(id,owner,x,y,z,vol,pitch,flags&(F_3D|F_LOOP|F_RAW|F_LOOPALL),-1,0,0); sys_snd_unlock();
#ifdef B64_HOST
 {
  static int gainlog=-1;
  if(gainlog<0) { const char *e=getenv("B64_SND_GAINLOG"); gainlog=e && *e && *e!='0'; }
  if(gainlog && handle>=0) {
   const voice_t *v=G.voice+handle; const int32_t *l=nearest(x,y,z);
   log_printf("snd-gain: sfx=%ld owner=%lx flags=%lx vol=%ld relvol=%ld gl=%ld gr=%ld fx=%ld lis=%ld l=%ld,%ld,%ld s=%ld,%ld,%ld\n",
              (long)id,(unsigned long)owner,(unsigned long)flags,(long)vol,(long)v->relvol,(long)v->gl,(long)v->gr,(long)G.fx,
              (long)G.listeners,(long)l[0],(long)l[1],(long)l[2],(long)x,(long)y,(long)z);
   log_flush();
  }
 }
#endif
 return handle;
}
void eng_snd_move(uint32_t owner,int32_t x,int32_t y,int32_t z)
{
 CAPTURE(snd_move(owner,x,y,z));
 sys_snd_lock(); move(owner,x,y,z); sys_snd_unlock();
}
void eng_snd_set_volume(uint32_t owner,int32_t vol)
{
 CAPTURE(snd_ctl(B64_QW_SNDCTL_VOLUME,owner,vol));
 sys_snd_lock(); set_volume(owner,vol); sys_snd_unlock();
}
void eng_snd_stop(uint32_t owner)
{
 OBSERVE(B64_SND_OBS_STOP,0,owner,0);
 CAPTURE(snd_ctl(B64_QW_SNDCTL_STOP,owner,0));
 sys_snd_lock(); stop(owner); sys_snd_unlock();
}
void eng_snd_end_loop(uint32_t owner)
{
 OBSERVE(B64_SND_OBS_END_LOOP,0,owner,0);
 CAPTURE(snd_ctl(B64_QW_SNDCTL_END_LOOP,owner,0));
 sys_snd_lock(); end_loop(owner); sys_snd_unlock();
}
void eng_snd_stop_all(void)
{
 OBSERVE(B64_SND_OBS_STOP_ALL,0,0,0);
 CAPTURE(snd_ctl(B64_QW_SNDCTL_STOP_ALL,0,0));
 sys_snd_lock(); stop_all(); sys_snd_unlock();
}
int eng_snd_playing(uint32_t owner)
{
 int on;
 sys_snd_lock(); on=playing(owner); sys_snd_unlock();
 return on;
}
int b64_snd_looping(uint32_t owner,int32_t sfx)
{
 int on;
 sys_snd_lock(); on=looping(owner,sfx); sys_snd_unlock();
 return on;
}
int eng_snd_ambient(int32_t id,int32_t x,int32_t y,int32_t z,int32_t near,int32_t far,int32_t vol)
{
 int handle;
 OBSERVE(B64_SND_OBS_AMBIENT,id,0,0);
 CAPTURE(snd_ambient(id,x,y,z,near,far,vol));
 sys_snd_lock(); handle=ambient(id,x,y,z,near,far,vol); sys_snd_unlock();
 return handle;
}
void eng_snd_ambient_clear(void)
{
 OBSERVE(B64_SND_OBS_AMBIENT_CLEAR,0,0,0);
 CAPTURE(snd_ambient_clear());
 sys_snd_lock(); ambient_clear(); sys_snd_unlock();
}
void eng_snd_music(int32_t track,int32_t loop)
{
 CAPTURE(snd_music(track,loop));
 sys_snd_lock(); music(track,loop,0); sys_snd_unlock();
}
/* The online server's audibility rule needs an effect's relVol
 * (engine/net/qws_event.c, host only); -1 for an unknown id. */
#ifdef B64_HOST
int32_t b64_snd_relvol(int32_t id);
int32_t b64_snd_relvol(int32_t id)
{
 const uint8_t *e=G.on ? effect(id) : NULL;
 return e ? (int32_t)be16(e+6) : -1;
}
#endif
void eng_snd_volume(int32_t fx,int32_t mus) { sys_snd_lock(); volume(fx,mus); sys_snd_unlock(); }

/* ---- Shadow Warrior (include/b64/snd.h). The directory is read-only after
 * boot: the lookups take no lock. ---- */
int32_t eng_snd_sample(const char *name)
{
 uint8_t key[12]; uint32_t i,lo=0,hi;
 if(!G.on || !G.names || !name)return -1;
 for(i=0;i<12u && name[i];++i)key[i]=(uint8_t)(name[i]>='a' && name[i]<='z' ? name[i]-32 : name[i]);
 if(!i || name[i])return -1;
 for(;i<12u;++i)key[i]=0;
 hi=G.name_count;
 while(lo<hi) {
  uint32_t mid=lo+(hi-lo)/2u; const uint8_t *n=G.names+16u*mid; int c=memcmp(n,key,12);
  if(c<0)lo=mid+1u; else if(c>0)hi=mid; else return (int32_t)be16(n+12);
 }
 return -1;
}
int32_t eng_snd_sample_length(int32_t sample,int32_t *rate)
{
 const uint8_t *s;
 if(!G.on || !G.names || sample<0 || (uint32_t)sample>=G.sample_count)return -1;
 s=G.samples+16u*(uint32_t)sample;
 if(rate)*rate=(int32_t)be16(s+8);
 return (int32_t)be32(s+12);
}
int32_t eng_snd_voice_play(int32_t sample,int32_t left,int32_t right,int32_t pitch,int32_t prio,uint32_t flags)
{
 int32_t handle;
 sys_snd_lock(); handle=start_named(sample,left,right,pitch,prio,flags); sys_snd_unlock();
 return handle;
}
void eng_snd_voice_levels(int32_t handle,int32_t left,int32_t right)
{
 voice_t *v;
 sys_snd_lock();
 if((v=voice_of(handle))) {
  v->lvl_l=(uint8_t)level(left); v->lvl_r=(uint8_t)level(right); voice_gains(v);
  VLOG("snd-vset: handle=%ld frame=%llu gl=%ld gr=%ld step=%lu\n",(long)handle,(unsigned long long)G.mix_frames,
       (long)v->gl,(long)v->gr,(unsigned long)v->s.step);
 }
 sys_snd_unlock();
}
void eng_snd_voice_pitch(int32_t handle,int32_t pitch)
{
 voice_t *v;
 sys_snd_lock();
 if((v=voice_of(handle))) {
  set_rate(&v->s,named_rate(v->sfx,pitch));
  VLOG("snd-vset: handle=%ld frame=%llu gl=%ld gr=%ld step=%lu\n",(long)handle,(unsigned long long)G.mix_frames,
       (long)v->gl,(long)v->gr,(unsigned long)v->s.step);
 }
 sys_snd_unlock();
}
void eng_snd_voice_stop(int32_t handle)
{
 voice_t *v;
 sys_snd_lock();
 if((v=voice_of(handle))) {
  VLOG("snd-vend: handle=%ld frame=%llu\n",(long)handle,(unsigned long long)G.mix_frames);
  voice_free(v); ++G.stopped;
 }
 sys_snd_unlock();
}
int32_t eng_snd_voice_playing(int32_t handle)
{
 int32_t on;
 sys_snd_lock(); on=voice_of(handle)!=NULL; sys_snd_unlock();
 return on;
}
int32_t eng_snd_voices_used(void)
{
 int32_t n;
 sys_snd_lock(); n=G.on ? voices_used() : 0; sys_snd_unlock();
 return n;
}
int32_t eng_snd_voice_count(void) { return G.on ? (int32_t)VOICES : 0; }
void eng_snd_music_play(int32_t track,uint32_t flags)
{
 sys_snd_lock(); music(track,(flags&ENG_SND_MUSIC_LOOP)!=0,(flags&ENG_SND_MUSIC_RESTART)!=0); sys_snd_unlock();
}
void eng_snd_music_pause(int32_t paused)
{
 sys_snd_lock();
 if((G.music.on || (b64_midi && b64_midi->on)) && G.music_paused!=(paused!=0)) {
  G.music_paused=paused!=0;
  VLOG("snd-mpause: paused=%ld frame=%llu\n",(long)G.music_paused,(unsigned long long)G.mix_frames);
 }
 sys_snd_unlock();
}
int32_t eng_snd_music_playing(void)
{
 int32_t track;
 sys_snd_lock();
 track=G.on && G.music.on ? G.music_track : G.on && b64_midi && b64_midi->on ? 256+(int32_t)b64_midi->song-1 : 0;
 sys_snd_unlock();
 return track;
}
int32_t eng_snd_music_tracks(void) { return G.on ? (int32_t)G.track_count : 0; }
int32_t eng_snd_song(const char *name,uint32_t flags)
{
 int32_t r;
 if(!G.on)return -1;
 /* The CD track stops; a pause ends. */
 sys_snd_lock();
 if(G.music.on) { VLOG("snd-mstop: frame=%llu\n",(unsigned long long)G.mix_frames); G.music.on=0; G.music_track=0; }
 G.music_paused=0;
 sys_snd_unlock();
 r=name ? midi_song(name,(flags&ENG_SND_MUSIC_LOOP)!=0,(flags&ENG_SND_MUSIC_RESTART)!=0) : -1;
 if(r<0)++G.music_missing;
 return r;
}
