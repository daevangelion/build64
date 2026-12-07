# Native format: MIDI songs (MIDD, MIDB) and the instrument bank

Status: revision 1 (MidiSynth, 2026-12-06). Clean side. Architecture D31.
Writer: `tools/cook/n64_midi.py` (SoundFont reader `tools/cook/sf2.py`,
Standard MIDI File reader `tools/cook/smf.py`); reader and sequencer:
`engine/snd/midi.c`, boot `engine/snd/init_snd.c`. Design:
`docs/design/midi.md`. Written from the public specifications only: MIDI
1.0 Detailed Specification with Standard MIDI Files 1.0 (MMA), General MIDI
System Level 1 (MMA), SoundFont 2.01 Technical Specification (E-mu/Creative).

## 1. The instrument source: FluidR3_GM

| | |
|---|---|
| SoundFont | `FluidR3_GM.sf2`, "Fluid (R3) General MIDI SoundFont", 148,398,306 B, SHA-256 `74594e8f4250680adf590507a306655a299935343583256f3b722c48a1bc1cb0` |
| Author, licence | Frank Wen (2000-2002, 2008), Toby Smithe (2008); **MIT licence** (text below) |
| Source URL | `http://deb.debian.org/debian/pool/main/f/fluid-soundfont/fluid-soundfont-gm_3.1-6_all.deb` (Debian package fluid-soundfont-gm 3.1-6, SHA-256 `9965fbcc6acee17d6f72b685d28c7f968ec64eba14645445b476d5c6cc2eee4c`; the file is `./usr/share/sounds/sf2/FluidR3_GM.sf2` of its `data.tar.xz`; the package's copyright file names the original download `http://www.musescore.org/download/fluid-soundfont.tar.gz`) |
| Fetch | `tools/cook/soundfont.py` (standard library only; `--fetch`): downloads the package once into `B64_SOUNDFONT_DIR` (default `$B64_CONTENT/soundfont/`, else `$B64_WORK/content/soundfont/`), checks both hashes, unpacks the file (ar, xz, tar), deletes the package. The CI workflows set `B64_SOUNDFONT_DIR=~/dl/soundfont` and cache it by the file's SHA-256 |
| Licence file | `python3 -m tools.cook.soundfont --license FluidR3_GM-LICENSE.txt`: copyright, the MIT text and the source; the shareware release zips carry it and list it in `SHA256SUMS` |

Nothing of the SoundFont is in the repository; the cart carries the cooked
samples (MIT: the licence text below travels with any distributed ROM's
notices, `NOTICE.md`).

> Permission is hereby granted, free of charge, to any person obtaining a
> copy of this software and associated documentation files (the
> "Software"), to deal in the Software without restriction, including
> without limitation the rights to use, copy, modify, merge, publish,
> distribute, sublicense, and/or sell copies of the Software, and to permit
> persons to whom the Software is furnished to do so, subject to the
> following conditions: The above copyright notice and this permission
> notice shall be included in all copies or substantial portions of the
> Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
> KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
> MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
> NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
> DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
> OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
> USE OR OTHER DEALINGS IN THE SOFTWARE.

## 2. What the cook keeps

Per song (General MIDI: melodic channels play bank 0; channel 10 the drum
kit of its program in bank 128, kit 0 when absent; bank select is not
read):

1. The zones its note-ons hit (SoundFont 9.4: preset generators added to
   the instrument's, key and velocity ranges intersected). Right samples of
   stereo pairs are dropped; left ones play centred.
2. One zone per key: the zone most of that key's notes hit (one velocity
   layer). Melodic presets keep at most K samples (the level, below); a
   dropped sample's keys go to the kept zone with the nearest root key.
   Melodic key ranges split 0..127 at the midpoints between used keys;
   drum kits map only their used keys.
3. Each kept sample resampled (Kaiser-windowed sinc, low-passed below the
   lower Nyquist rate) to the lowest rate at which the song's lowest note
   on it plays at step 1 on the 11,025 Hz output, at most the source rate
   and the level's cap, the highest note (plus 2 semitones on a channel
   that bends) below step 5.9, rounded down to a quarter-semitone grid
   (songs then share samples). A loop is resampled to whole 16-sample
   frames (unrolled to at least 128 samples) with its start on a frame;
   the stored rate is adjusted so the pitch stays exact. A loop starting
   after A seconds is replaced by a new loop of whole periods of the root
   pitch at A seconds (least seam error, 64-sample crossfade). Unlooped
   samples keep U seconds, faded over the last 10 ms.
4. Encoded B64A 4-bit (`n64-snd.md` 2); a looped sample keeps the decoder
   history before its loop frame.

Levels (rate cap Hz, A s, U s, K), tried in order until the song's RAM set
fits the song row (64 KiB, architecture 4.1): (11025, 0.30, 0.50, 6),
(11025, 0.20, 0.35, 4), (8000, 0.15, 0.30, 3), (6000, 0.10, 0.25, 2),
(5000, 0.07, 0.20, 2), (4000, 0.05, 0.15, 1), (3000, 0.04, 0.12, 1). A
sample is stored once per (zone span, loop mode, root, level, rate).

The SMF is stored stripped: system exclusive, aftertouch, meta events other
than tempo (0x51) and end of track, and controllers other than 6, 7, 10, 11,
38, 64, 100, 101, 120, 121, 123 are removed; delta times are kept, running
status is used. Format, division and track count are unchanged.

Duke Nukem 3D's songs are cooked with `extended=True`
(`n64_midi.sections`): the extended controllers of `docs/specs/duke-data.md`
9.3 are resolved for the General MIDI device. A track that 110/111 excludes
keeps only its tempo events (POB 68,585 B -> 46,436 B stripped); on a track
holding a 112 the 112s become its program changes and its own are dropped,
likewise 113 for controller 7. The loop controllers 116-119 are not rendered
(the song repeats from its start at its end). Blood's and Shadow Warrior's
songs are cooked without it (their bytes are unchanged). A song whose set
exceeds the row at the last level fails the cook naming it
(`tools/cook/tests/test_midi.py`).

## 3. Sections

All words big endian; sections 16-aligned. Read by byte range
(`b64_pack_load_part`), never compressed.

**26 MIDD (songs).** Header 32 B: `"MIDD"`, u32 version 1, u32 codec 2
(B64A), u32 bits 4, u32 song count N, u32 song row bytes R (the largest
song's RAM set, a multiple of 16, at most 65,536), u32 output rate 11,025,
u32 0. Then N song entries of 32 B sorted by name: 12 B name (upper case, a
trailing `.MID` removed, NUL padded), u32 record offset in MIDD (16-aligned),
u32 record bytes (16-aligned), u32 load bytes (the record and its samples
in the row, at most R), u16 sample count, u16 0, u32 0. Then the song
records, each 16-aligned.

A song record, loaded to the row's start:

| part | bytes | fields |
|---|---:|---|
| header | 32 | `"MIDS"`, u16 version 1, u16 programs P, u16 regions G, u16 samples S, u32 SMF offset (from the record's start), u32 SMF bytes, 12 B 0 |
| programs | 8 x P | u8 kind (0 melodic, 1 drum kit), u8 program, u16 first region, u16 region count, u16 0 |
| regions | 24 x G | u8 key low, u8 key high, u8 sample, u8 root key, i16 tune (cents: coarse x 100 + fine + the sample's correction), u8 scale tuning (cents per key), i8 pan (-64..63), u16 attenuation (cB), u8 exclusive class, u8 flags (bit 0 looped), u16 delay, attack, hold, decay (ms), u16 sustain (cB), u16 release (ms) |
| samples | 24 x S | u32 offset in MIDB (16-aligned), u32 offset in the row (16-aligned, after the record), u32 stored samples (looped: to the loop's end), u32 loop start (a multiple of 16; 0xFFFFFFFF none), i16 h1, i16 h2 (decoder history before the loop frame), u32 stored rate in Hz x 256 |
| SMF | | the stripped Standard MIDI File, padded to 16 |

**27 MIDB (bank).** Every stored sample's B64A frames from its offset,
padded to 16, each once for the whole cart.

The engine checks the header at boot and every song record before it plays
it (offsets, spans inside the row, regions naming samples, programs inside
the regions, loop starts inside their samples, `MThd`, format 0 or 1, at
most 32 tracks, chunk lengths); a refused record logs `snd-midi: song NAME
refused (what)` and nothing plays.

## 4. Sizes (cook reports)

See `docs/design/midi.md` 6 for the measured carts.
