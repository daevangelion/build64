/* SPDX-License-Identifier: MIT */
#ifndef B64_SND_SNDINT_H
#define B64_SND_SNDINT_H
/* engine/snd/snd.c's state, shared with its boot in code unit `init`
 * (engine/snd/init_snd.c, engine/code/boot.h). */
#include <stdint.h>
#include "b64/io.h"
#include "b64/res.h"
#include "engine/snd/snd_sys.h"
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
#define GATHER B64_SND_OP_SAMPLES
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
/* F_NAMED: a voice of eng_snd_voice_play (SNDN; left and right levels). */
enum { F_3D=1, F_LOOP=2, F_RAW=4, F_LOOPALL=8, F_AMBIENT=16, F_NAMED=32 };
typedef struct {
 b64_io_req_t req;
 uint8_t *data;
 uint32_t piece,gen;
 uint32_t submitted;
 uint8_t valid,pending;
} slot_t;
typedef struct {
 /* The stream's SLOTS piece slots (in the arena; a stream on resident
  * samples only, a MIDI voice, has none). */
 slot_t *slot;
 const uint8_t *resident;
 uint32_t rom,bytes,samples,loop,piece_bytes,fpp,pieces,gen;
 /* The frame where the next piece begins: the mixer asks for a prefetch
  * when it gets there (NONE: nothing more to read). */
 uint32_t mark;
 uint32_t spos,dec_frame,frac,step;
 int32_t loop_h1,loop_h2;
 /* The decoder's history and the decoded samples the output has not
  * reached yet (b64_snd_dec_t, touched only by the executors); npend
  * counts those samples. A start, seek or loop sets the history the next
  * segment starts from (sethist). */
 b64_snd_dec_t *dec;
 uint32_t npend;
 int16_t set_h1,set_h2;
 uint8_t sethist;
 /* plan: the stream's reads need planning (started, reached its next
  * piece, looped, or a read of it was refused). */
 uint8_t fb,bits,started,on,plan;
} stream_t;
typedef struct {
 stream_t s;
 uint32_t owner,prio,age,played_at;
 /* F_NAMED: the play's handle (eng_snd_voice_play). */
 int32_t handle;
 int32_t x,y,z,relvol;
 int32_t gl,gr;
 int32_t ambient;
 uint16_t sfx;
 uint8_t flags,lvl_l,lvl_r;
} voice_t;
typedef struct {
 int32_t x,y,z,near,far,volume,voice;
 uint16_t sfx;
 uint8_t used;
} ambient_t;
typedef struct {
 int on;
 const uint8_t *table,*effects,*samples,*srcbytes,*loops,*musd;
 uint32_t effect_count,sample_count,loop_count,track_count,bits,mbits,mrate,mpiece;
 /* SNDN (n64-snd.md 3.1): the name entries and their count; `samples` is
  * then its 16-byte sample entries and effect_count 0. */
 const uint8_t *names;
 uint32_t name_count;
 /* The next F_NAMED play's serial (its handle: serial x VOICES + voice). */
 uint32_t serial;
 uint32_t sfxb_rom,musb_rom,rate,arena_bytes,resident_bytes;
 uint32_t resident_count;
 uint16_t resident_sample[RESIDENTS];
 const uint8_t *resident_data[RESIDENTS];
 voice_t voice[VOICES];
 ambient_t ambient[AMBIENTS];
 stream_t music;
 int32_t music_track,music_gain,music_paused;
 /* The listeners (eng_snd_listeners): x, y, z, Build angle; 1..4 of them. */
 int32_t lis[4][4],listeners,fx,mus;
 int32_t *accm,*accd;
 int16_t *gather;
 /* The decoder states (VOICES, then the music) and the op b64_snd_mix
  * plans and executes at once. */
 b64_snd_dec_t *dec;
 struct { b64_snd_op_t op; b64_snd_seg_t seg[B64_SND_SEG_MAX]; } op;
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
 /* Measurement builds: reads put off while a mix job not yet executed
  * might decode from their slot (prefetch_to). */
 uint32_t pinned;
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
} snd_state_t;
static inline uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8 | p[1]; }
static inline uint32_t be32(const uint8_t *p) { return b64_be32(p); }
/* The state (resident, engine/snd/snd.c). */
snd_state_t *snd_state(void);
/* Mix output frames at..n-1 of an n-frame buffer from the stream (snd.c
 * mix_stream): 0 the stream ended, 1 it plays on, 2 starved. */
int snd_mix_stream(stream_t *s,uint32_t at,uint32_t n,int32_t gl,int32_t gr,b64_snd_job_t *job);
#endif
