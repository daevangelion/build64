/* SPDX-License-Identifier: MIT */
/* Sound service, streaming and the integer CPU mixer
 * (docs/formats/n64-snd.md, n64-music.md). The voice structure (piece slots
 * per stream, one boot arena, the mixer's centre and difference banks)
 * follows MIT tr64 fee7054 engine/snd/snd.c; the codec, decode runs, voice
 * rule, 3D rule, ambient sources and music transport are build64's. */
#include <string.h>
#include "b64/snd.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/res.h"
#include "b64/limits.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define VOICES B64_SND_VOICES
#define AMBIENTS 32u
#define RESIDENTS 128u
#define PIECE 1008u
#define SLOTS 4u
/* Audio's reads in engine/io's queue at once (it holds B64_IO_REQUESTS; the
 * tile cache keeps up to 8). */
#define INFLIGHT 6u
/* Steps (source samples per output frame) stay below STEP_MAX; a mix gathers
 * at most that many source samples per output frame and the samples left
 * over. */
#define STEP_MAX 6u
#define GATHER (STEP_MAX*B64_SND_MIX_MAX+48u)
#define PEND 32u
#define NONE 0xffffffffu
/* Audio's share of the 32 KiB per-tick cart read budget (the tile cache
 * takes at most 24 KiB). */
#define READ_CAP 8192u
#define ID_SFXT 5u
#define ID_SFXB 6u
#define ID_MUSD 7u
#define ID_MUSB 8u
#define CODEC_B64A 2u
#define ALIGN16(n) (((n)+15u)&~15u)
enum { F_3D=1, F_LOOP=2, F_RAW=4, F_LOOPALL=8, F_AMBIENT=16 };
typedef struct {
 b64_io_req_t req;
 uint8_t *data;
 uint32_t piece,gen;
 uint32_t submitted;
 uint8_t valid,pending;
} slot_t;
typedef struct {
 slot_t slot[SLOTS];
 const uint8_t *resident;
 uint32_t rom,bytes,samples,loop,piece_bytes,fpp,pieces,gen;
 /* The frame where the next piece begins: the mixer asks for a prefetch
  * when it gets there (NONE: nothing more to read). */
 uint32_t mark;
 uint32_t spos,dec_frame,frac,step;
 int32_t h1,h2,loop_h1,loop_h2;
 /* Decoded source samples the output has not reached yet. */
 int16_t pend[PEND];
 uint32_t npend;
 /* plan: the stream's reads need planning (started, reached its next
  * piece, looped, or a read of it was refused). */
 uint8_t fb,bits,started,on,plan;
} stream_t;
typedef struct {
 stream_t s;
 uint32_t owner,prio,age,played_at;
 int32_t x,y,z,relvol;
 int32_t gl,gr;
 int32_t ambient;
 uint16_t sfx;
 uint8_t flags;
} voice_t;
typedef struct {
 int32_t x,y,z,near,far,volume,voice;
 uint16_t sfx;
 uint8_t used;
} ambient_t;
static struct {
 int on;
 const uint8_t *table,*effects,*samples,*srcbytes,*loops,*musd;
 uint32_t effect_count,sample_count,loop_count,track_count,bits,mbits,mrate,mpiece;
 uint32_t sfxb_rom,musb_rom,rate,arena_bytes,resident_bytes;
 uint32_t resident_count;
 uint16_t resident_sample[RESIDENTS];
 const uint8_t *resident_data[RESIDENTS];
 voice_t voice[VOICES];
 ambient_t ambient[AMBIENTS];
 stream_t music;
 int32_t music_track,music_gain;
 /* The listeners (eng_snd_listeners): x, y, z, Build angle; 1..4 of them. */
 int32_t lis[4][4],listeners,fx,mus;
 int32_t *accm,*accd;
 int16_t *gather;
 int dpan;
 uint32_t read_cap,credit,tick_bytes,ticks,age,inflight,first_tick_us,last_tick_us;
 /* The slots whose reads are in flight (inflight of them). */
 slot_t *fly[INFLIGHT];
 /* The pump's read planning: `need` is raised by whatever can change it (a
  * start, a read done, a stream reaching its next piece, a loop, the tick's
  * new credit, a busy queue); the pump plans and polls when the output
  * lets it run (the cart: once a millisecond) and only when there is
  * something to do. */
 volatile int need;
 uint64_t credit_frames;
 /* counters */
 uint32_t plays,unknown,dangling,stolen,refused,ended,stopped,peak,underruns,waits,latency_max;
 uint32_t music_starts,music_changes,music_loops,music_underruns,music_missing,music_latency,music_latency_max;
 uint32_t reads,deferred,busy,tick_peak,clipped,loops_taken,ambient_starts,ambient_stops;
 uint64_t read_bytes,mix_frames;
 /* Profile ticks since the last tick: mixes (wherever they ran) and the
  * frame loop's pump calls without their mixes. */
 uint32_t window_ticks,window_pump,worst_us,worst_tick,buffer_peak;
 uint64_t total_us;
 uint32_t read_ticks_max,reads_done; uint64_t read_ticks;
 /* What the mixer did (counts) and the pump's polling and planning time
  * (profile ticks). */
 uint64_t p_prefetch;
 uint32_t p_mixes,p_pumps,p_prefetches;
 uint64_t p_vmix,p_step1,p_step2,p_other,p_panned,p_resident,p_decoded,p_music;
} G;
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return b64_be32(p); }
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
/* `frames` consecutive frames from f (inside one piece) into raw. */
static void decode(stream_t *s,const uint8_t *f,uint32_t frames,int16_t *raw)
{
 int32_t h1=s->h1,h2=s->h2;
 uint32_t fb=s->fb,most=s->bits==4 ? 12u : 13u;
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
 s->h1=h1; s->h2=h2;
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
 * reused, whatever sound it was for. Only a stream whose `plan` is raised
 * is looked at; it is lowered once all its wanted pieces are in or asked
 * for. */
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
  /* Nearest first: a refused read (allowance, queue) stops the rest. */
  if(j==SLOTS || !request(s,s->slot+j,want[i]))return;
 }
 if(depth>=count)s->plan=0;
}
static void prefetch(stream_t *s) { prefetch_to(s,SLOTS); }
static void stream_start(stream_t *s,const uint8_t *resident,uint32_t rom,uint32_t samples,
                         uint32_t bits,uint32_t piece_bytes,uint32_t rate)
{
 uint32_t fb=1u+2u*bits;
 s->resident=resident; s->rom=rom; s->samples=samples; s->fb=(uint8_t)fb; s->bits=(uint8_t)bits;
 s->bytes=((samples+15u)>>4)*fb; s->piece_bytes=piece_bytes; s->fpp=piece_bytes/fb;
 s->pieces=(s->bytes+piece_bytes-1u)/piece_bytes; s->mark=resident ? NONE : 0u;
 ++s->gen; s->spos=0; s->dec_frame=NONE; s->frac=0; s->h1=s->h2=0; s->loop=NONE; s->npend=0;
 s->started=0; s->on=1; s->plan=1;
 /* Steps below STEP_MAX (the gather run's bound). */
 if(rate>=STEP_MAX*G.rate)rate=STEP_MAX*G.rate-1u;
 s->step=(uint32_t)(((uint64_t)rate<<16)/G.rate);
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
/* Mix n output frames of the stream into the accumulators: decode every
 * source sample the n frames need into one run, whole frames at a time as
 * far as their piece goes (the samples decoded but not yet played wait in
 * pend), then resample the run in one loop. A silent voice (both gains 0)
 * is decoded and advanced but not added. 0: the stream ended; 1: it plays
 * on; 2: starved (data not yet read). */
static int mix_stream(stream_t *s,uint32_t n,int32_t gl,int32_t gr)
{
 int16_t *g=G.gather;
 uint32_t frac=s->frac,step=s->step,have=s->npend,need,count,total,used;
 uint32_t frames=(s->samples+15u)>>4;
 int ended=0;
 need=((frac+(n-1u)*step)>>16)+1u;
 if(need+16u>GATHER)sys_error("snd: run of %lu samples",(unsigned long)need);
 memcpy(g,s->pend,have*2u);
 while(have<need) {
  uint32_t fi,off,k,run; const uint8_t *f;
  if(s->spos>=s->samples) {
   if(s->loop==NONE) { ended=1; break; }
   s->spos=s->loop; s->h1=s->loop_h1; s->h2=s->loop_h2; s->dec_frame=NONE;
   s->plan=1; G.need=1;
   if(s==&G.music)++G.music_loops; else ++G.loops_taken;
  }
  fi=s->spos>>4;
  if(!(f=frame_span(s,fi,&run)))break;
  if(s->dec_frame!=NONE && s->dec_frame+1u!=fi)sys_error("snd: decode out of order");
  off=s->spos&15u;
  if(off) {
   /* A loop start inside a frame: that frame alone, from its offset. */
   int16_t t[16];
   decode(s,f,1u,t); run=1u; k=16u-off;
   if(k>s->samples-s->spos)k=s->samples-s->spos;
   memcpy(g+have,t+off,k*2u);
  } else {
   /* Whole frames: as many as the run needs, its piece holds and the
    * sample has (the gather run has room for one frame past need). */
   uint32_t want=(need-have+15u)>>4;
   if(run>want)run=want;
   if(run>frames-fi)run=frames-fi;
   decode(s,f,run,g+have);
   k=run<<4;
   if(k>s->samples-s->spos)k=s->samples-s->spos;
  }
  s->dec_frame=fi+run-1u;
  have+=k; s->spos+=k; s->started=1;
 }
 /* The next piece is being played from: plan the reads. */
 if((s->spos>>4)>=s->mark) { s->plan=1; G.need=1; }
 G.p_decoded+=have-s->npend;
 /* Output frames whose source position falls in the run. */
 count=(frac>>16)<have ? ((have<<16)-frac+step-1u)/step : 0u;
 if(count>n)count=n;
 if(count && (gl || gr)) {
  ++G.p_vmix;
  if(s->resident)++G.p_resident;
  if(step==65536u)++G.p_step1; else if(step==131072u)++G.p_step2; else ++G.p_other;
  if(gl==gr)add_span(G.accm,NULL,g,count,frac,step,gl,0);
  else {
   ++G.p_panned;
   if(!G.dpan) { memset(G.accd,0,n*4u); G.dpan=1; }
   add_span(G.accm,G.accd,g,count,frac,step,gl,gr-gl);
  }
 }
 total=frac+count*step; used=total>>16;
 if(used>have)used=have;
 s->frac=total-(used<<16); s->npend=have-used;
 if(s->npend>PEND)sys_error("snd: %lu samples pending",(unsigned long)s->npend);
 memcpy(s->pend,g+used,s->npend*2u);
 if(count<n)return ended ? 0 : 2;
 return 1;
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
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on) { voice_free(G.voice+i); ++G.stopped; }
}
static int playing(uint32_t owner)
{
 uint32_t i;
 if(!owner)return 0;
 for(i=0;i<VOICES;++i)if(G.voice[i].s.on && G.voice[i].owner==owner)return 1;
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
static void music(int32_t track,int32_t loop)
{
 const uint8_t *t;
 if(!G.on)return;
 if(track>0 && track==G.music_track && G.music.on) { G.music.loop=loop ? 0u : NONE; return; }
 G.music.on=0; G.music_track=0;
 if(track<=0)return;
 if(!(t=track_of(track))) { ++G.music_missing; return; }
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
   int handle=start(a->sfx,0,a->x,a->y,a->z,a->volume,0,F_LOOP|F_AMBIENT,(int32_t)i,gl,gr);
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
 G.music.spos=sample&~15u; G.music.dec_frame=NONE; G.music.h1=G.music.h2=0; G.music.frac=0; G.music.npend=0;
 G.music.plan=1;
 prefetch(&G.music);
 sys_snd_unlock();
}
uint32_t b64_snd_test_music_samples(void) { return G.music.on ? G.music.samples : 0u; }
void b64_snd_boot(void)
{
 static uint8_t head[32] __attribute__((aligned(16))),mhead[32] __attribute__((aligned(16)));
 b64_file_t ft,fb,md={0,0,0,0,0,0},mb={0,0,0,0,0,0}; uint32_t table,arena,musd=0,i,j,count,streams; uint8_t *p,*base;
 if(G.on)sys_error("snd: duplicate boot");
 b64_pack_mount();
 if(!b64_pack_present() || !b64_pack_has(ID_SFXT)) { log_printf("snd: off (no sound sections)\n"); return; }
 b64_pack_find(ID_SFXT,&ft); b64_pack_find(ID_SFXB,&fb);
 b64_pack_load_part(&ft,0,head,32);
 if(memcmp(head,"SFXT",4) || be32(head+4)!=2u || be32(head+8)!=CODEC_B64A || (be32(head+12)!=4u && be32(head+12)!=3u))
  sys_error("snd: effect table header");
 G.bits=be32(head+12); G.effect_count=be32(head+16); G.sample_count=be32(head+20); G.loop_count=be32(head+24);
 G.resident_bytes=be32(head+28);
 table=32u+16u*G.effect_count+16u*G.sample_count+ALIGN16(4u*G.sample_count)+32u*G.loop_count;
 if(table!=ft.size || G.effect_count>65535u || G.sample_count>=65535u || G.loop_count>=65535u)
  sys_error("snd: effect table size %lu expected %lu",(unsigned long)ft.size,(unsigned long)table);
 if(b64_pack_has(ID_MUSD)) {
  b64_pack_find(ID_MUSD,&md); b64_pack_find(ID_MUSB,&mb);
  b64_pack_load_part(&md,0,mhead,32);
  if(memcmp(mhead,"MUSD",4) || be32(mhead+4)!=1u || be32(mhead+8)!=CODEC_B64A ||
     (be32(mhead+12)!=4u && be32(mhead+12)!=3u) || !be32(mhead+16) || be32(mhead+24)%PIECE ||
     be32(mhead+24)>B64_IO_PIECE || md.size!=32u+16u*be32(mhead+20))
   sys_error("snd: music directory header");
  G.mbits=be32(mhead+12); G.mrate=be32(mhead+16); G.track_count=be32(mhead+20); G.mpiece=be32(mhead+24);
  G.musb_rom=b64_pack_rom(&mb,0); musd=ALIGN16(md.size);
 }
 /* Piece slots, the mixer's two accumulator banks and its decode run. */
 streams=VOICES*SLOTS*PIECE+SLOTS*G.mpiece+2u*B64_SND_MIX_MAX*4u+ALIGN16(GATHER*2u);
 arena=ALIGN16(table)+musd+G.resident_bytes+streams;
 base=p=sys_snd_boot(arena);
 if(((uintptr_t)base&15u))sys_error("snd: arena alignment");
 G.rate=sys_snd_rate(); G.arena_bytes=arena;
 b64_pack_load(ID_SFXT,p,ALIGN16(table)); G.table=p; p+=ALIGN16(table);
 G.effects=G.table+32; G.samples=G.effects+16u*G.effect_count; G.srcbytes=G.samples+16u*G.sample_count;
 G.loops=G.srcbytes+ALIGN16(4u*G.sample_count);
 for(i=1;i<G.effect_count;++i)if(be16(G.effects+16u*i)<=be16(G.effects+16u*(i-1u)))sys_error("snd: effect ids unordered");
 for(i=0;i<G.effect_count;++i) {
  const uint8_t *e=G.effects+16u*i; uint32_t sample=be16(e+2),loop=be16(e+12);
  if(sample==0xffffu ? loop!=0xffffu : sample>=G.sample_count ||
     (loop!=0xffffu && (loop>=G.loop_count || be32(G.loops+32u*loop)>=be32(G.samples+16u*sample+8u))))
   sys_error("snd: effect %lu entry",(unsigned long)be16(e));
 }
 if(musd) { b64_pack_load(ID_MUSD,p,musd); G.musd=p; p+=musd; }
 G.sfxb_rom=b64_pack_rom(&fb,0);
 for(i=0,count=0;i<G.sample_count;++i) {
  const uint8_t *s=G.samples+16u*i; uint32_t bytes;
  bytes=ALIGN16(((be32(s+8)+15u)>>4)*(1u+2u*G.bits));
  /* n64-snd.md section 3: 16-aligned spans inside SFXB, storage shift 0 or
   * 1, reserved fields 0. */
  if((be32(s)&15u) || be32(s+4) || s[12]>1u || s[13] || (be16(s+14)&~1u) || be32(s)>fb.size || bytes>fb.size-be32(s))
   sys_error("snd: sample %lu entry",(unsigned long)i);
  if(!(be16(s+14)&1u))continue;
  if(count==RESIDENTS)sys_error("snd: more than %u resident samples",RESIDENTS);
  if((uint32_t)(p-base)+bytes>arena-streams)
   sys_error("snd: resident samples exceed %lu bytes",(unsigned long)G.resident_bytes);
  b64_pack_load_part(&fb,be32(s),p,bytes);
  G.resident_sample[count]=(uint16_t)i; G.resident_data[count++]=p; p+=bytes;
 }
 G.resident_count=count;
 for(i=0;i<G.track_count;++i) {
  const uint8_t *t=G.musd+32u+16u*i;
  if((be32(t+4)&15u) || be32(t+12) || be32(t+4)+((be32(t+8)+15u)>>4)*(1u+2u*G.mbits)>mb.size)
   sys_error("snd: music track %lu entry",(unsigned long)i);
 }
 for(i=0;i<VOICES;++i) {
  for(j=0;j<SLOTS;++j) { G.voice[i].s.slot[j].data=p; p+=PIECE; }
  G.voice[i].ambient=-1;
 }
 if(G.mpiece)for(j=0;j<SLOTS;++j) { G.music.slot[j].data=p; p+=G.mpiece; }
 G.accm=(int32_t *)(void *)p; p+=B64_SND_MIX_MAX*4u; G.accd=(int32_t *)(void *)p; p+=B64_SND_MIX_MAX*4u;
 G.gather=(int16_t *)(void *)p; p+=ALIGN16(GATHER*2u);
 if((uint32_t)(p-base)>arena)sys_error("snd: arena layout");
 G.read_cap=G.credit=READ_CAP; G.fx=255; G.mus=255; G.music_gain=255*16;
 sys_snd_lock(); G.on=1; sys_snd_unlock();
 sys_snd_start();
 log_printf("snd: voices=%u rate=%lu codec=%u bits=%lu effects=%lu samples=%lu loops=%lu resident=%lu/%lu "
  "music_tracks=%lu music_rate=%lu music_bits=%lu arena=%lu\n",VOICES,(unsigned long)G.rate,CODEC_B64A,
  (unsigned long)G.bits,(unsigned long)G.effect_count,(unsigned long)G.sample_count,(unsigned long)G.loop_count,
  (unsigned long)count,(unsigned long)G.resident_bytes,(unsigned long)G.track_count,(unsigned long)G.mrate,
  (unsigned long)G.mbits,(unsigned long)arena);
}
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
 if(b64_snd_scene)b64_snd_scene(tick);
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
void b64_snd_mix(int16_t *out,uint32_t n)
{
 uint32_t i,active=0,t=sys_profile_ticks();
 if(n>B64_SND_MIX_MAX)sys_error("snd: mix of %lu frames",(unsigned long)n);
 if(!G.on) { memset(out,0,n*4u); return; }
 /* Centre bank always; the right-minus-left bank once a panned voice mixes. */
 memset(G.accm,0,n*4u); G.dpan=0;
 ++G.p_mixes;
 for(i=0;G.on && i<VOICES;++i) {
  voice_t *v=G.voice+i; int result;
  if(!v->s.on)continue;
  ++active;
  result=mix_stream(&v->s,n,v->gl,v->gr);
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
 if(G.on && G.music.on) {
  int result;
  ++G.p_music;
  result=mix_stream(&G.music,n,G.music_gain,G.music_gain);
  if(result==0)G.music.on=0;
  else if(result==2 && G.music.started)++G.music_underruns;
  else if(result==2)G.music_latency+=n;
  if(G.music.started && G.music_latency>G.music_latency_max)G.music_latency_max=G.music_latency;
 }
 if(active>G.peak)G.peak=active;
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
 G.mix_frames+=n;
 t=sys_profile_ticks()-t;
 G.window_ticks+=t; if(t>G.buffer_peak)G.buffer_peak=t;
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
 log_printf("snd-music: starts=%lu changes=%lu loops=%lu underruns=%lu missing=%lu latency_max_frames=%lu track=%ld playing=%u\n",
  (unsigned long)G.music_starts,(unsigned long)G.music_changes,(unsigned long)G.music_loops,(unsigned long)G.music_underruns,
  (unsigned long)G.music_missing,(unsigned long)G.music_latency_max,(long)G.music_track,G.music.on);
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
 * so every change of the voices happens with it held off ---- */
void eng_snd_listener(int32_t x,int32_t y,int32_t z,int32_t ang)
{ int32_t l[1][4]; l[0][0]=x; l[0][1]=y; l[0][2]=z; l[0][3]=ang; sys_snd_lock(); listeners(l,1); sys_snd_unlock(); }
void eng_snd_listeners(const int32_t (*xyza)[4],int32_t count)
{ sys_snd_lock(); listeners(xyza,count); sys_snd_unlock(); }
int eng_snd_play(int32_t id,uint32_t owner,int32_t x,int32_t y,int32_t z,int32_t vol,int32_t pitch,uint32_t flags)
{
 int handle;
 sys_snd_lock(); handle=start(id,owner,x,y,z,vol,pitch,flags&(F_3D|F_LOOP|F_RAW|F_LOOPALL),-1,0,0); sys_snd_unlock();
 return handle;
}
void eng_snd_move(uint32_t owner,int32_t x,int32_t y,int32_t z) { sys_snd_lock(); move(owner,x,y,z); sys_snd_unlock(); }
void eng_snd_set_volume(uint32_t owner,int32_t vol) { sys_snd_lock(); set_volume(owner,vol); sys_snd_unlock(); }
void eng_snd_stop(uint32_t owner) { sys_snd_lock(); stop(owner); sys_snd_unlock(); }
void eng_snd_end_loop(uint32_t owner) { sys_snd_lock(); end_loop(owner); sys_snd_unlock(); }
void eng_snd_stop_all(void) { sys_snd_lock(); stop_all(); sys_snd_unlock(); }
int eng_snd_playing(uint32_t owner)
{
 int on;
 sys_snd_lock(); on=playing(owner); sys_snd_unlock();
 return on;
}
int eng_snd_ambient(int32_t id,int32_t x,int32_t y,int32_t z,int32_t near,int32_t far,int32_t vol)
{
 int handle;
 sys_snd_lock(); handle=ambient(id,x,y,z,near,far,vol); sys_snd_unlock();
 return handle;
}
void eng_snd_ambient_clear(void) { sys_snd_lock(); ambient_clear(); sys_snd_unlock(); }
void eng_snd_music(int32_t track,int32_t loop) { sys_snd_lock(); music(track,loop); sys_snd_unlock(); }
void eng_snd_volume(int32_t fx,int32_t mus) { sys_snd_lock(); volume(fx,mus); sys_snd_unlock(); }
