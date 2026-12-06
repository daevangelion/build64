/* SPDX-License-Identifier: MIT */
#ifndef B64_SND_SYS_H
#define B64_SND_SYS_H
#include <stdint.h>
/* engine/snd <-> the platform audio output (plat/n64/snd.c, plat/host/snd.c).
 * sys_snd_boot starts the output and returns one 16-byte aligned arena of
 * `bytes` from the audio pool (with the output's own buffers, everything the
 * audio row holds); it is called once, before sys_heap_freeze. sys_snd_pump
 * fills every free output buffer with b64_snd_mix and returns 1, or returns
 * 0 at once when it is not yet time to look (the cart: once a millisecond;
 * the engine plans its reads after a 1). */
void *sys_snd_boot(uint32_t bytes);
/* Online-play sound diagnostics (host builds only; engine/net sets it):
 * every start and stop request of the voice table, before it is done.
 * `again`: the voices of the same owner and effect already on, `looping`:
 * those of them still looping (owner 0: 0 and 0); a looped start with
 * `looping` restarts a loop that was never stopped. */
enum { B64_SND_OBS_PLAY, B64_SND_OBS_AMBIENT, B64_SND_OBS_AMBIENT_VOICE, B64_SND_OBS_STOP, B64_SND_OBS_END_LOOP,
       B64_SND_OBS_STOP_ALL, B64_SND_OBS_AMBIENT_CLEAR };
#ifdef B64_HOST
extern void (*b64_snd_observe)(int32_t kind, int32_t sfx, uint32_t owner, uint32_t flags, int32_t again, int32_t looping);
#endif
/* A voice of `owner` (nonzero) playing effect `sfx` is still looping (not
 * ended by eng_snd_end_loop); the online client's event path
 * (engine/net/qw_client_apply.c). */
int b64_snd_looping(uint32_t owner, int32_t sfx);
/* After the arena is laid out: the output may call b64_snd_mix from now on
 * (the cart: from the AI interrupt). sys_snd_lock/unlock hold the mixer off
 * (nesting); every change the frame loop makes to the voices is inside. */
void sys_snd_start(void);
void sys_snd_lock(void);
void sys_snd_unlock(void);
uint32_t sys_snd_rate(void);
void sys_snd_tick(void);
int sys_snd_pump(void);
void sys_snd_report(void);
/* The output's counters so far: AI underruns, buffers the interrupt mixed
 * itself (late), AI restarts, collisions (the cart's; 0 elsewhere). */
void sys_snd_counters(uint32_t out[4]);
/* Mix jobs (b64_snd_plan) handed to an executor: the sequence of the last
 * one queued and (*sys_snd_done) of the last one executed (the cart's RSP;
 * equal where every buffer is mixed at once). While they differ, no slot
 * a queued job may decode from is read over (engine/snd/snd.c request). */
extern uint32_t sys_snd_planned;
extern volatile uint32_t *sys_snd_done;
/* The mixer: `frames` stereo frames (interleaved int16) at sys_snd_rate(). */
void b64_snd_mix(int16_t *out, uint32_t frames);
/* The mixer in two halves (docs/formats/n64-snd.md section 6.1): b64_snd_plan
 * does b64_snd_mix's voice work without touching a sample and writes what
 * the buffer needs as a job: for each stream, ops of consecutive output
 * frames, each naming its decoder state and the runs of frames
 * (segments) to decode. An executor decodes the segments in order after
 * the op's held samples, mixes `count` frames at frac + c x step (16.16,
 * nearest sample) times gl and gr into frames out.. of the buffer, and
 * keeps samples used..have for the next op. b64_snd_exec is the C
 * executor (the same arithmetic as b64_snd_mix); plat/n64/rsp_snd.S is the
 * RSP's. Records are native-endian; pointers are 32-bit values (the host
 * is -m32). A job holds at most b64_snd_job_bytes: B64_SND_JOB_BYTES, or
 * B64_SND_JOB_MAX with MIDI songs in the pack (their voices; set at boot
 * before sys_snd_boot, which allocates the jobs). */
#define B64_SND_JOB_BYTES 4096u
#define B64_SND_JOB_MAX 8192u
extern uint32_t b64_snd_job_bytes;
#define B64_SND_SEG_MAX 8u
/* An op decodes at most this many samples (held ones included) plus the
 * frame past it: the RSP's decode run. */
#define B64_SND_OP_SAMPLES 384u
typedef struct { uint32_t seq, ops, frames, bytes; } b64_snd_job_t;
enum { B64_SND_OP_FIRST = 1, B64_SND_OP_LAST = 2 };
typedef struct {
 uint32_t dec;                  /* b64_snd_dec_t * */
 uint16_t count, out;
 uint32_t frac, step;
 uint16_t gl, gr;               /* both 0: decoded, not mixed */
 uint16_t npend, nseg, used, have;
 uint16_t flags, bits;          /* FIRST: load the state; LAST: store it */
} b64_snd_op_t;
typedef struct {
 uint32_t addr;                 /* the first frame */
 uint16_t frames, take, skip, sethist;
 int16_t h1, h2;                /* history before the run when sethist */
} b64_snd_seg_t;
/* A stream's decoder state: history and the samples held between ops. */
typedef struct { int16_t h1, h2, pad[6]; int16_t pend[32]; } b64_snd_dec_t;
uint32_t b64_snd_plan(b64_snd_job_t *job, uint32_t frames);
void b64_snd_exec(const b64_snd_job_t *job, int16_t *out);
/* The decoder states (one per voice and the music), 16-byte aligned. */
b64_snd_dec_t *b64_snd_decoders(uint32_t *count);
/* Two copies of the decoder states hold the same history and held samples
 * (the streams' counts as planned last; the rest of pend is scratch). */
int b64_snd_decoders_equal(const b64_snd_dec_t *a, const b64_snd_dec_t *b);
/* Largest `frames` a platform passes to b64_snd_mix. */
#define B64_SND_MIX_MAX 256u
/* Voices mixed at once (the cost scene measures 8 effects of the 22,050 Hz
 * class plus music). */
#define B64_SND_VOICES 8u
/* Scene drivers (engine/snd/scene-*.c, linked only through
 * B64_SCENE_TEST_SOURCES): called at the start of each audio tick and at the
 * report. b64_snd_test_read_cap cuts the per-tick read allowance (the starved
 * stream negative control). */
void b64_snd_scene(uint32_t tick) __attribute__((weak));
void b64_snd_scene_report(void) __attribute__((weak));
void b64_snd_test_read_cap(uint32_t bytes);
/* Scene drivers only: an effect's stored samples, base rate and loop (-1 for
 * an unknown or dangling id); move the music stream to a frame boundary
 * (decoder history restarts at zero there); the playing track's length. */
int b64_snd_test_effect(int32_t id, uint32_t *samples, uint32_t *rate, int *looped);
void b64_snd_test_music_seek(uint32_t sample);
uint32_t b64_snd_test_music_samples(void);
/* Output frames mixed so far: a change made now takes effect at this frame
 * (the host mixes a tick's frames after it). */
uint64_t b64_snd_test_frames(void);
#endif
