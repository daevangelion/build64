# MIDI music: sequencer and sample synth (D31)

Status: revision 1 (MidiSynth, 2026-12-06). Clean side. Format:
`docs/formats/n64-midi.md`. Code: `engine/snd/midi.c` (sequencer, voices),
`engine/snd/snd.c` (planner hook, API), `engine/snd/init_snd.c` (boot),
`engine/mem/budget.c` (`mem_carve_tail`), cook `tools/cook/n64_midi.py`.
Sources: MIDI 1.0 / Standard MIDI Files 1.0, General MIDI 1, SoundFont 2.01
(public specifications), this repository's engine.

## 1. Shape

The synth is the engine's existing mixer (`n64-snd.md` 6, the RSP executor
on the cart): a MIDI voice is a mixer stream on a resident sample, so its
decode and mix cost what an effect's does and run on the RSP. The CPU side
is small: the sequencer walks the song's Standard MIDI File and turns events
into voice starts, releases and gain and pitch changes, inside the planner
(`b64_snd_plan`, which the frame loop's pump or the AI interrupt calls per
224-frame buffer, 20.3 ms).

- **Timing.** The sequencer runs in output frames: every event's frame is
  `base + (tick - base_tick) x frames_per_tick` in 16.16 (64-bit), rebased
  at each tempo event (meta 0x51; SMPTE divisions too). A buffer applies
  every event whose frame falls inside it, in tick order (tracks in file
  order at equal ticks), and a note-on starts its voice at its own frame in
  the buffer (the mixer's ops start at any frame). Note-offs and controller
  changes take effect from the next buffer or envelope chunk.
- **Formats 0 and 1**, up to 32 tracks, running status, system exclusive
  skipped, end of track. A looping song restarts at the frame of its last
  track's end (the file's length): tracks rewound, channels reset (program
  0, volume 100, expression 127, pan 64, bend 0, bend range 2 semitones),
  tempo 120 bpm until the file sets it, sounding notes released.
- **Channel messages.** Note on/off (velocity 0 = off), program change,
  pitch bend (RPN 0 range via controllers 101/100 and 6), controllers 7
  volume, 10 pan, 11 expression, 64 sustain, 120 all sound off, 121 reset,
  123 all notes off. Channel 10 is the drum kit of its program. Others
  ignored (the cook strips them).
- **Voices.** A note finds its program (kind, number) and the first region
  holding its key; same key on the channel releases the old note; a region
  with an exclusive class stops that class's voices on the channel (hi-hats).
  Pitch: step = stored rate x 2^(cents/1200) / 11,025 with cents = (key -
  root) x scale + tune + bend; steps below 6 (the mixer's bound).
- **Envelope** (SoundFont 8.1.2/8.1.3): delay, linear attack, hold, decay at
  96 dB per decay time to the sustain level, release at 96 dB per release
  time; the voice ends at 96 dB down or at its sample's end. Gains are set
  per buffer, or every 56 frames while the envelope moves (attack, decay,
  release), each chunk its own op.
- **Gain.** Attenuation in cB: region + 40 log10 curves of velocity, channel
  volume and expression (General MIDI) + envelope, to amplitude by a
  16-step-per-octave table; times the music volume (`eng_snd_volume`); a
  full-scale voice at 0 cB is -24 dB in the output (effects -6 dB), chosen
  on CBLOOD2 so 16 loud voices rarely clip (section 6). Pan: region + CC10,
  linear, the near channel at full gain.

## 2. Budgets and priority against effects

| bound | value | where |
|---|---|---|
| MIDI voices | 16 (`MIDI_VOICES`) | a 17th note takes the oldest released voice, else the oldest (`stolen`) |
| streams per buffer | 20 (`MIDI_STREAMS`): effects (8) + CD music (1) + MIDI | each buffer MIDI may hold at most 20 - effects on - CD music; the oldest MIDI voices (released first) stop (`budget`) |
| mix job | 8,192 B on carts with songs (4,096 without) | a MIDI chunk is planned only with room for three full ops left; else the voice stops (`budget`) |
| song row | 64 KiB, carved at boot off the tile row's end | architecture 4.1 (Main, 2026-12-06) |
| per song | SMF + record + samples <= the row | the cook's levels (format 2) |

Effects never wait for music: the effect voice rule (`n64-snd.md` 5) is
unchanged and runs first; MIDI takes what is left.

## 3. Memory

- Audio row: the sequencer state (`midi_t`) and 16 voices plus 16 decoder
  states (80 B each) in the audio arena; the 36 piece-slot records of the
  effect and music streams moved from the image's bss to the arena (1,440
  B). Blood shareware cart (ares): audio pool peak 92,848 of 131,072 B;
  registered Blood (no songs) 93,024 on the host (91,584 before: the slot
  records).
- Song row: the largest song's RAM set (at most 64 KiB) off the tile row's
  end (the tile cache's arena shrinks by it), only on carts whose pack has
  songs (`mem_carve_tail`, once, at the sound boot while the row is empty;
  the boot card borrows from the rest; the scene harness's pool check
  accounts for the carve). Shadow Warrior's stock 4 MiB table (no Pak)
  carves none: there `eng_snd_song` answers -1 and the boot logs `snd: MIDI
  songs off` (Main, architecture 4.1: its 504 KiB tile row cannot spare it).
- Resident image: the sequencer is resident (the planner calls it from the
  AI interrupt), compiled `-Os`; song records are checked by the boot unit
  `init`, so the song start reads without checks. Image row 704 -> 712 KiB
  (Main, 4.1).
- Mix jobs: 2 x 8,192 B (cart, RSP mixer) instead of 2 x 4,096 on carts with
  songs.

## 4. Song start

`eng_snd_song(name, flags)` (`include/b64/snd.h`): the CD track stops, a
pause ends; the same song while it plays is kept (its loop flag updated)
unless RESTART; otherwise the playing song stops, the cart waits for any
queued RSP mix job (it may still read the row), then reads the song
directory, the record and the samples into the row synchronously (one
`b64_pack_load_part` each) and starts it at the next buffer. Call it outside
a frame draw.

## 5. Not done in revision 1

- Duke Nukem 3D's song rules (`docs/specs/duke-cook.md` 8: track selection
  by controllers 110/111, program and volume by 112/113, track and song
  loops 116-119) are not sequenced: Duke songs play as plain General MIDI.
- Modulation, vibrato, filters, chorus, reverb and the modulation envelope
  of SoundFont zones are not rendered; velocity layers collapse to one.
- No M64 measurement (D31 asks for one before shipping).

## 6. Measurements (MidiSynth, 2026-12-06)

Evidence: `$B64_WORK/evidence/m10/MidiSynth/`.

**Host, `test/run/midi.sh`** (sound-only pack: shareware effects, its 12
songs, the synthetic TEMPO song; `test/run/midi-check.py`):

| run | notes | worst | tempo (span ratio) | length | onsets |
|---|---:|---:|---:|---|---|
| CBLOOD2, 20 s | 103 of 103 | 1 frame | 0.999995 | (song 148.1 s) | lag -5 ms, 1.37 x |
| TEMPO looped, 20 s | 117 of 117 | 1 frame | 1.000000 | 13.2000 s vs 13.2000 s | lag -5 ms, 3.33 x |
| control: CBLOOD2's run against CBLOOD4's file | | | | | 2 checks FAIL, as required |

Clipped output frames: 0 in both (3,207 of 220,500 at a -18 dB voice, hence
-24 dB).

**ares at 4 MiB, RSP mixer** (test builds):

| scene | audio CPU per 1/30 s (mean / worst tick / worst buffer) | underruns (voices, AI) | late buffers | MIDI | job bytes max |
|---|---|---|---|---|---:|
| m10-midi (CBLOOD2 alone, 600 ticks) | 0.78 / 1.73 / 1.00 ms | 0, 0 | 2 | 103 notes, peak 16 voices, 17 stolen | 2,784 |
| m10-blood-song (Blood shareware e1m1, the game's own song call, effects, 600 ticks) | 1.04 / 2.64 / 2.97 ms | 0, 0 | 49 (4 ticking) | 105 notes, peak 16, 20 given way to effects | 2,784 |

The RSP's time per buffer is not measured: the build that measures it
(`B64_SND_RSP=2`) exceeds the image row with the check's buffers. Not one
buffer waited for the RSP (`snd-rsp waited=0`). Estimate from the RSP mixer's
measured 655 us per buffer for nine streams (`n64-snd.md` 6.1): about 73 us
per stream per 20.3 ms buffer, so 16 MIDI voices cost about 1.2 ms of RSP
per buffer, about 6 % [EST].

**Sizes.** Blood shareware: MIDD 136,240 B (12 songs, records and SMFs) +
MIDB 322,576 B (177 samples) = 458,816 B of cart; songs at levels 0 and 1;
the largest RAM set 62,320 B (CBLOOD7). Shadow Warrior shareware: MIDD
166,016 B (5 songs) + MIDB 115,728 B; row 64,976 B.

**Tile row cost.** Blood shareware e1m1 (host, m4-play, 450 ticks): stand-ins
22 -> 22, the same state hash; map start preloads 436,368 B of hints
instead of 473,584 (arena 850,192 B instead of 912,512), none refused.
Shadow Warrior shareware `$bullet` (host, cart-sw-bullet, 450 ticks), Pak
table: stand-ins 136 -> 143, tile requests 488 -> 500, evictions 66 -> 115,
pictures unchanged, and the game's song (E1L01, its own call: m10-swsong)
plays (203 notes, peak 16 voices, 24 given way to effects); stock table
with the rule of 3 (no row, `snd: MIDI songs off`) and its tile row 512
KiB (504 before, the reserve's 8 KiB, Main): stand-ins 208 -> 206, requests
1,714 -> 1,587, evictions 1,627 -> 1,492, the picture CRC equal main's (a
64 KiB row there gave 1,060 stand-ins and 195 vanished sprites).

**Images** (resident row 712 KiB = 729,088 B; Blood shareware and
registered share one build): shipping 717,880 (main 719,192 of 720,896),
test 726,072 (main 719,192); Shadow Warrior shareware (row 1,007,616)
shipping and test 994,440 (main shipping 987,560).

**Unchanged CD music.** Registered Blood's `m4-music` host WAV is byte for
byte main's (SHA-256 615f4a4a...).
