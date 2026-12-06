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
/* A CD track of the cart's music directory (Blood 2..9, the INI Track key;
 * Shadow Warrior 2..14); <= 0 stops. The same track while it plays is not
 * restarted (eng_snd_music_play's keep). loop: restart at the end. */
void eng_snd_music(int32_t track, int32_t loop);
/* Global volumes, 0..255 each. */
void eng_snd_volume(int32_t fx, int32_t music);

/* ---- Shadow Warrior (docs/specs/sw-audio.md 8.2) ----
 * The game computes distance, pan, pitch and priority itself and plays
 * samples of the pack's name-keyed directory (SNDN, n64-snd.md 3.1); with
 * SNDN the effect-id calls above find no effect (eng_snd_play -1). Nothing
 * here enters the simulation (sw-audio.md R1): handles, "still playing" and
 * the voice counts are for the sound layer only. */
/* The sample stored under `name` (8.3 as stored, e.g. "40MMBNCE.VOC", or a
 * taunt "RTS01"; any letter case): >= 0, or -1 when absent or the pack has
 * no SNDN. Resolve names once at boot. */
int32_t eng_snd_sample(const char *name);
/* The sample's length in source samples and its source rate in Hz (*rate,
 * may be NULL); -1 for a sample that is not in the directory. */
int32_t eng_snd_sample_length(int32_t sample, int32_t *rate);
enum { ENG_SND_VOICE_LOOP = 1 };
/* Play a sample: left and right levels 0..255 each (times the effects
 * volume; 255 is a full-scale sample at -6 dB in the output), pitch_q16 a
 * 16.16 multiplier of the source rate (65536 = as recorded, 0 = 65536;
 * 2^(cents/1200) for a pitch in cents; the step is capped below 6 output
 * samples), priority 0..255 (higher wins), ENG_SND_VOICE_LOOP: the whole
 * sample repeats until stopped. Voice rule: a free voice; else the voice
 * of lowest priority (the oldest of equals) when its priority is not above
 * `priority`, which is taken; else refused. Returns a handle >= 0, or -1
 * (refused, no such sample, no SNDN). A handle names this one play: once
 * its voice ended, was stopped or was taken, the calls below ignore it and
 * eng_snd_voice_playing answers 0. */
int32_t eng_snd_voice_play(int32_t sample, int32_t left, int32_t right, int32_t pitch_q16, int32_t priority,
                           uint32_t flags);
void eng_snd_voice_levels(int32_t handle, int32_t left, int32_t right);
void eng_snd_voice_pitch(int32_t handle, int32_t pitch_q16);
void eng_snd_voice_stop(int32_t handle);
/* 1 while the play `handle` names has its voice (also before its first
 * sample is read), else 0. */
int32_t eng_snd_voice_playing(int32_t handle);
/* Voices in use now, and the voice count (both 0 without sound). */
int32_t eng_snd_voices_used(void);
int32_t eng_snd_voice_count(void);
/* Music: a CD track as eng_snd_music; flags ENG_SND_MUSIC_LOOP (restart at
 * the end, else play once) and ENG_SND_MUSIC_RESTART (start from the
 * beginning even if that track plays; without it the same track while it
 * plays only takes the new loop flag). A start or a stop ends a pause. */
enum { ENG_SND_MUSIC_LOOP = 1, ENG_SND_MUSIC_RESTART = 2 };
void eng_snd_music_play(int32_t track, uint32_t flags);
/* paused 1: the music holds its place, silent; 0: it goes on from there. */
void eng_snd_music_pause(int32_t paused);
/* The track playing (paused included), 0 when none: stopped, ended (a
 * track played once), missing from the cart, never started; a MIDI song
 * (eng_snd_song) answers 256 + its index in the cart's song directory. */
int32_t eng_snd_music_playing(void);
/* The CD tracks on this cart (0: a cart without CD music). */
int32_t eng_snd_music_tracks(void);
/* MIDI music (architecture D31, docs/formats/n64-midi.md): the Standard
 * MIDI File `name` of the cart's song directory (any letter case; a
 * trailing ".MID" is ignored on both sides: Blood's INI `Song` key such as
 * "Cblood2", Shadow Warrior's "E1L01.MID"), played through the engine's
 * General MIDI synthesiser. Flags as eng_snd_music_play: ENG_SND_MUSIC_LOOP
 * (from its start again at its end), ENG_SND_MUSIC_RESTART (start over
 * even if this song plays; without it the same song while it plays only
 * takes the new loop flag). A song stops a CD track and a CD track or a
 * stop (eng_snd_music(0, 0)) stops a song; eng_snd_music_pause, _playing
 * and the music volume of eng_snd_volume act on whichever plays. Reads the
 * song from the cart at once (a few milliseconds): call it outside a frame
 * draw (a level start, a game tick). Returns 0, or -1 when the cart has no
 * such song (nothing plays then; the CD track has stopped). */
int32_t eng_snd_song(const char *name, uint32_t flags);

/* ---- Cutscenes (engine/cut/cut.c, docs/specs/sw-audio.md 7 and 8.3) ----
 * The pack's B64V section (id 39, tools/cook/n64_cuts.py): the cooked
 * frame sequences, rows in the game's animation order. One plays at a time,
 * outside play: it holds the tile cache's arena (b64/tiles.h
 * b64_tiles_borrow) from its start to its end, so nothing else draws tiles
 * meanwhile. The caller (the front end) ticks it once per 30 Hz engine
 * tick and, in place of its own frame, presents it. */
/* Frames of animation `anim`, -1 when the pack has no such row. */
int32_t eng_cut_frames(int32_t anim);
/* The row's frame period in 1/120 s (B64V version 2, tools/cook/n64_cuts.py:
 * the game's own period of the animation, docs/specs/duke-cook.md 7, or
 * 120 / the file's rate), 0 when the row has none, -1 when the pack has
 * no such row. The game builds hold[] for eng_cut_start from it. */
int32_t eng_cut_period(int32_t anim);
/* Start `anim` (between frames, not inside a GPU frame). hold[k], k <
 * frames: frame k's hold in 1/120 s units; frame k is shown from t_k =
 * hold[0] + ... + hold[k-1] and the animation ends at the sum (the table is
 * copied). skip: B64_PAD_* buttons any of which, pressed, ends it at once
 * (0: it cannot be skipped). ramp: NULL, or 32 entries mapping each 5-bit
 * channel of the animation's palette (the brightness). cue(k, ctx), when
 * not NULL, is called once per frame k, in order, when frame k is decoded
 * at its time (frame 0 inside this call): the game plays frame k's sound
 * there. Reads the palette and the first frame now (a short load). Returns
 * 0, or -1 when there is no such animation. */
int32_t eng_cut_start(int32_t anim, const uint16_t *hold, uint32_t skip, const uint8_t *ramp,
                      void (*cue)(int32_t frame, void *ctx), void *ctx);
/* Once per 30 Hz engine tick while it plays, with the B64_PAD_* buttons
 * that went down this tick: 4 clock units pass, every frame whose time has
 * come is decoded (in order, each cued), the next frames are read ahead.
 * Returns 1 while it plays; 0 once it has ended (its time is up, or skip):
 * the screen is then black and the arena given back. 0 when none plays. */
int32_t eng_cut_tick(uint32_t pressed);
/* Between frames, in place of the caller's frame: show the latest decoded
 * frame, centred on the 320x240 screen (black around it, a frame of half
 * size or less drawn at twice its size). Nothing when none plays. */
void eng_cut_present(void);
/* End the playing animation now (as a skip); nothing when none plays. */
void eng_cut_stop(void);

/* Engine side: the frame loop's hooks (plat/n64/main.c, plat/host/main.c,
 * engine/core/eng.c). boot before sys_heap_freeze; tick once per 30 Hz tick
 * after the game; pump beside every b64_io_pump of the idle wait (cheap when
 * there is nothing to do); report at scene end. */
void b64_snd_boot(void);
void b64_snd_tick(uint32_t tick);
void b64_snd_pump(void);
void b64_snd_report(void);
#endif
