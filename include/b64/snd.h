/* SPDX-License-Identifier: MIT */
#ifndef B64_SND_H
#define B64_SND_H
#include <stdint.h>
/* Sound service (docs/formats/n64-snd.md, n64-music.md). Integer only, Build
 * units. Requests act at once on the engine's voice table; the audio output
 * hears them at the next mix. No sound state enters game state or the state
 * hash; nothing is fed back to the game except eng_snd_playing and
 * eng_snd_sample_bytes. Agreed with the game lead (M4). */

/* The listener, once per tick: position and Build angle (0..2047). The
 * engine's own sound scenes; a game calls eng_snd_listeners. */
void eng_snd_listener(int32_t x, int32_t y, int32_t z, int32_t ang);
/* The listeners, once per tick (one per local player, 1..4): x, y, z and
 * Build angle each. A 3D voice takes its volume and pan from the listener
 * nearest its source (with one listener: as eng_snd_listener). */
void eng_snd_listeners(const int32_t (*xyza)[4], int32_t count);

enum { ENG_SND_3D = 1, ENG_SND_LOOP = 2, ENG_SND_RAWVOL = 4, ENG_SND_LOOPALL = 8 };
/* Play the SFX resource sfx_id. owner 0 = none, else any nonzero tag.
 * volume 0 = the record's relVol, else a relVol-scale override; pitch_q16 0 =
 * the record's pitch, else a 16.16 multiplier of the record's base rate.
 * ENG_SND_3D: volume and pan from the listener distance
 * (relVol*80/max(64,(r>>2)+(r>>3)), src-sound.md section 3); otherwise full
 * volume, centred. ENG_SND_LOOP: the record's loop (ignored when the record
 * has none or owner is 0). ENG_SND_RAWVOL: volume is the final 0..255 gain
 * (0 = silent), with no relVol scaling and no 3D attenuation (3D ignored);
 * eng_snd_set_volume on that voice takes the same scale.
 * ENG_SND_LOOPALL: loop the whole sample from its first sample, whatever the
 * record's loopStart (owner required, as for ENG_SND_LOOP). Returns a handle
 * >= 0, or -1 when nothing plays (unknown or dangling id, or the voice rule
 * refused it). */
int eng_snd_play(int32_t sfx_id, uint32_t owner, int32_t x, int32_t y, int32_t z,
                 int32_t volume, int32_t pitch_q16, uint32_t flags);
/* Every voice of owner: reposition, set the relVol-scale volume (0 = silent,
 * kept), stop now, finish the current pass then stop, test. */
void eng_snd_move(uint32_t owner, int32_t x, int32_t y, int32_t z);
void eng_snd_set_volume(uint32_t owner, int32_t volume);
void eng_snd_stop(uint32_t owner);
void eng_snd_end_loop(uint32_t owner);
void eng_snd_stop_all(void);
int eng_snd_playing(uint32_t owner);
/* Bytes (= samples) of the RAW the effect plays; -1 for an unknown or
 * dangling id. From the resident table: the same on host and cart and
 * independent of what is loaded. */
int32_t eng_snd_sample_bytes(int32_t sfx_id);
/* A persistent looped source: full volume inside near, linear to 0 at far;
 * the engine starts and stops its voice by audibility. Returns a handle >= 0
 * or -1 when the table is full or the id plays nothing. */
int eng_snd_ambient(int32_t sfx_id, int32_t x, int32_t y, int32_t z,
                    int32_t near, int32_t far, int32_t volume);
void eng_snd_ambient_clear(void);
/* CD track 2..9 (the INI Track key); <= 0 stops. The same track while it
 * plays is not restarted. loop: restart at the end. */
void eng_snd_music(int32_t track, int32_t loop);
/* Global volumes, 0..255 each. */
void eng_snd_volume(int32_t fx, int32_t music);

/* Engine side: the frame loop's hooks (plat/n64/main.c, plat/host/main.c,
 * engine/core/eng.c). boot before sys_heap_freeze; tick once per 30 Hz tick
 * after the game; pump beside every b64_io_pump of the idle wait (cheap when
 * there is nothing to do); report at scene end. */
void b64_snd_boot(void);
void b64_snd_tick(uint32_t tick);
void b64_snd_pump(void);
void b64_snd_report(void);
#endif
