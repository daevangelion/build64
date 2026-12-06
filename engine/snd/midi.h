/* SPDX-License-Identifier: MIT */
#ifndef B64_SND_MIDI_H
#define B64_SND_MIDI_H
/* The MIDI sequencer and its voices (engine/snd/midi.c,
 * docs/formats/n64-midi.md, docs/design/midi.md), written from the public
 * MIDI 1.0 (Standard MIDI Files 1.0), General MIDI 1 and SoundFont 2.01
 * specifications. Its state lives in the audio arena (init_snd.c); the
 * song row (the song's record, SMF and samples) is carved from the tile row
 * at boot. */
#include <stdint.h>
#include "b64/pack.h"
#include "engine/snd/sndint.h"
/* Voices the sequencer may hold; all streams mixed in one buffer (effects,
 * CD music and MIDI) at most MIDI_STREAMS: MIDI gives way to effects. */
#define MIDI_VOICES 16u
#define MIDI_STREAMS 20u
#define MIDI_TRACKS 32u
/* A changing envelope is stepped every MIDI_CHUNK output frames. */
#define MIDI_CHUNK 56u
#define ID_MIDD 26u
#define ID_MIDB 27u
typedef struct {
 const uint8_t *p,*end;
 uint32_t tick;
 uint8_t status,done;
} midi_track_t;
typedef struct {
 int16_t bend;
 uint8_t program,vol,expr,pan,sustain,rpn_lsb,rpn_msb,range;
} midi_chan_t;
typedef struct {
 stream_t s;
 const uint8_t *region;
 uint32_t age,base_step;
 /* Envelope (frames from the note's start): stage ends, the release's
  * start and its attenuation then (cB). */
 uint32_t t,d_end,a_end,h_end,dc_frames,rel_frames,rel_at;
 int32_t rel_cb,sus_cb,static_cb;
 uint16_t start_at;
 uint8_t chan,key,held,sustained,released,excl;
} midi_voice_t;
typedef struct {
 /* Boot: the pack's directory (song count, song row) and MIDB. */
 b64_file_t midd,midb;
 uint32_t songs,row_bytes;
 uint8_t *row;
 /* The song loaded in the row (its index + 1, 0 none). */
 uint32_t song;
 const uint8_t *programs,*regions,*samples;
 uint32_t nprog,nsamples;
 midi_track_t track[MIDI_TRACKS];
 const uint8_t *begin[MIDI_TRACKS];
 midi_chan_t chan[16];
 midi_voice_t *voice;
 uint32_t ntracks,division,end_tick,base_tick,age;
 uint64_t base_q16,fpt_q16;
 /* Output frames of this song so far; the frame its current pass began. */
 uint32_t frame,pass;
 /* The song's directory name (upper case, NUL padded). */
 char name[12];
 uint8_t on,loop,ended;
 /* counters */
 uint32_t starts,loops,notes,stolen,budget,excl_cuts,peak,missing,keeps;
} midi_t;
/* In the audio arena (init_snd.c); NULL when the pack has no songs. */
extern midi_t *b64_midi;
/* Planner (inside the lock): the sequencer's events of the next n output
 * frames and its voices mixed (job NULL: executed at once). `room`: the
 * streams this buffer may still take. */
void midi_plan(uint32_t n,uint32_t room,b64_snd_job_t *job);
/* Frame loop: stop the song (inside the lock). */
void midi_stop(void);
/* Frame loop, outside the lock (a loading state: no frame being drawn):
 * the song `name` (any case, a trailing ".MID" ignored). The song playing
 * is kept unless `restart` (its loop flag updated); else it stops, the
 * named song is read into the row and starts (loop: from its start again at
 * its end). 0, or -1 when the pack has no such song; nothing plays then.
 * The records were checked at boot (init_snd.c). */
int32_t midi_song(const char *name,int loop,int restart);
/* Report lines. */
void midi_report(void);
#endif
