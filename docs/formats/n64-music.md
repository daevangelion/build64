# Native format: music (MUSD, MUSB) and its transport

Status: revision 2 (SndPerf, 2026-11-19; revision 1 Audio, 2026-11-18). Clean side. Decision D5's codec and
rate. Reader: `engine/snd/snd.c`; writer: `tools/cook/n64_music.py`.
Source: the eight CD tracks `blood02.ogg`..`blood09.ogg` (src-sound.md
section 6, 1,946.15 s), decoded by ffmpeg in the cook to mono at the target
rate; nothing from them is committed. Codec B64A and streaming as
`n64-snd.md` sections 2 and 4.

## 1. Choice: B64A 4-bit, 11,025 Hz, mono

Revision 2 (SndPerf, 2026-11-19): the mixer's output is 11,025 Hz
(`n64-snd.md` section 1), so the music is cooked at that rate: step 1 in
the mixer (no resampling), nothing kept that the output cannot carry.
MUSD+MUSB 12,069,440 B (82.2 % of the row). Its quality numbers against
the references below were not re-measured (`n64_music --quality` lists the
candidate). The table is revision 1's choice at a 22,050 Hz output:

The 14 MiB row (14,680,064 B) over 1,946 s allows about 7,540 B/s, so 22,050
Hz 4-bit mono (about 21 MB) does not fit: rate or bits come down. Candidates
(totals exact from the cook; SNR / segmental SNR in dB over 30 s excerpts of
tracks 3, 5, 7 from 60 s, "same" against the mono reference at the
candidate's rate, "32k" against a 32 kHz mono reference with the decoded
output resampled to 32 kHz, so the lost treble counts; cart cost = the
`m4-music` scene on ares, music alone, per tick):

| candidate | MUSD+MUSB | of row | same | 32k | cart mean / worst |
|---|---:|---:|---:|---:|---:|
| **B64A 4-bit 13,000 Hz** | 14,231,488 | 96.9 % | 38.9 / 40.3 | 31.5 / 37.2 | **0.65 / 0.96 ms** |
| B64A 3-bit 16,000 Hz | 13,623,312 | 92.8 % | 34.5 / 36.3 | 31.4 / 35.2 | 0.75 / 1.08 ms |
| B64A 3-bit 17,000 Hz | 14,474,752 | 98.6 % | 34.9 / 36.9 | 32.0 / 35.9 | not run |
| VADPCM 4-bit 13,000 Hz | 14,232,512 | 97.0 % | 35.5 / 37.0 | 30.5 / 35.0 | on the SDK's RSP mixer: part of `n64-snd.md` 1 (a) |
| VADPCM 3-bit 16,000 Hz | 13,624,336 | 92.8 % | 31.3 / 33.1 | 29.4 / 32.4 | |

Uncoded PCM at 13 kHz scores 29.4 / 34.9 / 33.5 dB (tracks 3/5/7) against
the 32 kHz reference: at 13 kHz the bandwidth, not the codec, limits it.
4-bit at 13 kHz has the best segmental SNR against the 32 kHz reference and
the lowest decode cost. Reference and decoded excerpts for every candidate
are WAVs under `evidence/m4/Audio/quality/music/` (listening is Main's).

## 2. MUSD (resident) and MUSB

MUSD, 32 B header: `"MUSD"`, version 1, codec 2, bits (4), rate (11,025),
track count T, piece bytes (4,032 = 4 x 1,008), 0. Then T entries of 16 B,
ascending track: u32 CD track (2-9, the INI `Track`), u32 offset in MUSB
(multiple of 16), u32 samples, u32 0. MUSB: each track's frames, 16-aligned,
padded to 16. 160 B + 12,069,280 B.

## 3. Transport (`eng_snd_music(track, loop)`, `eng_snd_music_play`)

- Streamed like an effect (three 4,032-byte slots, reads at the head of the
  `engine/io` queue within audio's 8 KiB per tick; the music needs about
  208 B per tick), at step 1 on the 11,025 Hz output, mixed centred.
- A different track stops the current one and starts the new one at its
  first sample (a change); it plays once its first piece is in (0 output
  frames of start latency measured on ares, two ticks on the host's I/O
  model).
- The same track while it plays is not restarted (its loop flag is
  updated); `eng_snd_music_play` with `ENG_SND_MUSIC_RESTART` starts it
  again from its first sample (a change). Shadow Warrior's tracks are 2-14
  (`docs/specs/sw-audio.md` 6).
- `eng_snd_music_pause(1)`: the track holds its place and is not mixed (its
  read pieces stay); `eng_snd_music_pause(0)` goes on from that sample. A
  start or a stop ends a pause.
- `eng_snd_music_playing()`: the track playing, paused included; 0 once a
  track played once has ended, after a stop or a missing track.
- At the end a looping track continues at sample 0 with the decoder history
  reset, exactly as the cook encoded it: the seam is the source's own.
- `track <= 0` stops; a track without data counts `missing` and plays
  nothing.
- `eng_snd_volume` sets the music gain (0-255).
