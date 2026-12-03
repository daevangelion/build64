# Source format: sound effects, music and speech

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec, read by the
clean cook (`tools/cook/src_snd`) and the audio lead. Rules:
[../PROVENANCE.md](../PROVENANCE.md).

Little-endian. Tags per PROVENANCE section 6; `[data]` = proved by a
dirty-side parser over sounds.rff and the Ogg files (parser not
distributed); `[doc ...]` = public format documents. Resource framing
(directory, flags, encryption) is in `src-rff.md`; all resources named here
are in **sounds.rff** unless said otherwise.

## 1. Resources

| type | n | bytes | ids | flags | what |
|---|---:|---:|---|---|---|
| SFX | 941 | 25,265 | 1-11,001 (ID flag) | 0x01 | sound-effect record: parameters and the name of a sample |
| RAW | 790 | 27,741,401 | none (name only) | 0x10 | sample data: 8-bit unsigned mono PCM |
| MID | 12 | 136,894 | 1-12 | 0x01 | General-MIDI-style songs |
| TMB | 1 (`GMTIMBRE`) | 3,328 | none | 0x10 | FM timbre bank for the AdLib/OPL music path |
| WAV | 2 (`LOGO` 300, `GT` 301) | 561,871 | 300, 301 | 0x11 | RIFF WAV speech/intro sounds |

Outside the archive: eight Ogg Vorbis files `blood02.ogg`...`blood09.ogg`
(CD-audio rips, section 6) and `cryptic/CRYPTIC.ogv` (a video, section 7).

## 2. How a sound id resolves to sample data

A game "sound id" (the integer in sequences, actors, ambient generators, ...)
is the **id of an SFX resource**. `[static]` Resolution is:

1. find the SFX resource with that id (sounds.rff, type SFX, ID flag); not
   found -> no sound;
2. read its record (section 3); take `rawName`;
3. find the RAW resource whose name equals `rawName` (case-insensitive;
   RAW names are unique in the file `[data]`); not found -> no sound;
4. play the RAW bytes at the rate given by the record's `format` field
   (section 4), speed scaled by `pitch`, volume from `relVol`, looping from
   `loopStart`.

`[data]` The id-to-name link is not 1:1: 941 SFX records point at 800
distinct raw names (including the empty name of ids 800 and 801); 108 RAW
samples are shared by two to four SFX ids (85 by two, 14 by three, 9 by
four). The SFX **resource name** (e.g. `AMB1`) is the author's label
and equals the raw name only for 567 of the 941 records (case-insensitive);
do not resolve through it.

`[data]` Dangling links: **14 SFX records** name no existing RAW: ids 23
(`amb23`), 108 (`qbasesec`), 109 (`qddoor1`), 154 (`qairdor2`), 204
(`qmedtry`), 205 (`qmeduse`), 264 (`qfl_hum1`), 800 and 801 (empty name),
1301 (`cerspot`), 2202 (`podsquish`), 4023 (`2008`), 4024 (`2002`), 7009
(`iscream3`). The game plays nothing for them; the cook must tolerate and
report them (not fail). Three RAWs are referenced by no SFX: `SHTSHL2`
(14,421 bytes), `CERBSPOT` (10,732) and `ALIVE` (122,276).

`[data]` Repeated SFX resource names (10 names, 21 records; e.g. `CERBSPOT`
has ids 1300 and 2300 pointing at different samples): resolve by **id**.

SFX ids occupy 85 contiguous runs between 1 and 11,001: 1-44, 46-50, 52, 54,
56-67, 100-124, 150-160, 162-174, 200-214, 218-272, 274-320, 350-385,
400-402, 410-413, 420-423, 430-431, 440-441, 450-455, 460-463, 470-481,
489-496, 499-507, 510-522, 530, 600-605, 607-612, 700-747, 775-782, 800-829,
1000-1024, 1031-1033, 1100-1109, 1200-1207, 1300-1309, 1400-1408,
1450-1458, 1500-1505, 1600-1605, 1700-1705, 1800-1805, 1850-1854,
1900-1905, 2000-2006, 2100-2105, 2200-2206, 2300-2306, 2350-2357,
2360-2375, 2377, 2380-2381, 2400-2401, 2450-2454, 2470-2475, 2500-2503,
3000-3056, 3058-3084, 3100-3111, 3200-3214, 3216, 3300-3314, 3317-3345,
4000-4024, 4031-4033, 4100-4130, 4132-4136, 4141, 4200, 4202-4204,
4206-4208, 4210-4213, 4300, 4400-4409, 4500, 4502-4507, 4509, 4511-4521,
4523, 4525-4528, 4530-4531, 4533-4548, 7000-7009, 8000-8007, 9000-9017,
10000-10006, 11000-11001.

## 3. SFX record

Size 21-30 bytes `[data]` (21: 2 records, 22: 15, 23: 55, 24: 3, 25: 247, 26:
96, 27: 77, 28: 129, 29: 316, 30: 1).

| offset | size | field | meaning |
|---:|---:|---|---|
| 0 | 4 | relVol (i32) | relative volume |
| 4 | 4 | pitch (i32) | playback-rate multiplier, 16.16 fixed point (65,536 = 1.0) |
| 8 | 4 | pitchRange (i32) | random pitch spread (below) |
| 12 | 4 | format (i32) | sample-rate class (section 4) |
| 16 | 4 | loopStart (i32) | loop start in bytes (= samples) from the start of the RAW; -1 = no loop |
| 20 | n+1 | rawName | ASCII, lower case, NUL-terminated; n = 0..9 characters |

`[data]` Every record's name is NUL-terminated inside the record and no byte
follows the NUL (the record size is exactly `21 + n`); names contain only
lower-case letters, digits, `_` and `~` (11 contain `~`, as in `beastd~1`;
two records have an empty name; one name has 9 characters).

Value statistics `[data]` over the 941 records:

* `format`: 1 for 629 records, 5 for 312. No other value occurs.
* `relVol`: 80 (260 records), 100 (179), 350 (84), 150 (85), 90 (68), 250
  (56), 120 (54), 30 (29), 160 (24), 110 (21), 170 (20), 40 (18), 130 (12),
  60 (9), 140 (6), 20 (4), 50 (4), 200 (4), 70 (2), 10 (1), 190 (1). Range
  10-350.
* `pitch`: 65,536 for 883 records (1.0); others 57,344 (26; 0.875), 98,304
  (12; 1.5), 32,768 (6; 0.5), 73,728 (3), 86,016 (3), 16,384 (2), 40,960 (2),
  131,072 (2), 61,440 (1), 69,632 (1).
* `pitchRange`: 0 (825), 4,096 (109), 8,192 (7).
* `loopStart`: -1 for 910 records; >= 0 for 31 records, of which 23 are 0
  (loop the whole sample) and 8 are positive (e.g. `gearstrt` 7,400,
  `slabmove` 8,069, `qplat1` 17,067); no `loopStart` reaches the end of its RAW
  (checked against the RAW sizes of the 29 resolvable looped records; two
  looped records, ids 108 and 109, are among the dangling links).

`[static]` Semantics. The playback rate in Hz is `(pitch * rate(format)) >> 16`
(`rate` from section 4). `pitchRange` is applied only by a modern game
extension (a random amount up to `pitchRange` is subtracted from the pitch
when a caller supplies its own pitch); the original game ignores it, so the
cook may keep it but the base game does not need it. A looped sound plays
the RAW from byte 0 once and then repeats the bytes `loopStart .. size-1`
forever; sounds started without a channel/owner ignore loopStart. Volume:
for positional sounds the game computes the left/right volume from
`relVol` as `relVol * 80 / d` where `d = max(64, (r>>2) + (r>>3))` and `r`
is the distance from the listener (map units, with x and y shifted right by
4 and z by 8 before the square root), then applies left/right weighting;
for non-positional playback the volume is `relVol * 80` clamped to 255
(i.e. effectively full scale for every record in the extract). The audio
lead decides the N64 mix; these are the original unit definitions.

## 4. RAW sample data and rates

`[data]` Each RAW body is a plain run of **unsigned 8-bit, mono PCM**,
silence = 128, no header, no padding. Evidence: the mean byte value of 789
of 790 RAW bodies lies in [120,136] (overall min 119.0, max 130.3); sample
extremes span 0-255 (105 RAWs reach both 0 and 255). Sizes 682..319,408
bytes (median 22,912); 49 RAWs are <= 4,096 bytes; 98 RAWs are > 65,536
bytes and hold 11,539,125 of the 27,741,401 bytes.

Rate by `format` `[static]`: formats 0-4 -> 11,025 Hz, 5-8 -> 22,050 Hz,
9-12 -> 44,100 Hz, anything else -> 11,025 Hz. `[data]` Only 1 (11,025 Hz)
and 5 (22,050 Hz) occur.

The rate belongs to the **SFX record, not the RAW**. `[data]` Two RAWs are
referenced by SFX records with different formats: `3014` (91,968 bytes) and
`44` (14,442 bytes), each by one record at 11,025 and one at 22,050; for
those the cook must emit one entry per (RAW, rate) pair or per SFX id.

Totals `[data]` (each RAW counted once, at the lower rate when two SFX
records disagree (the two RAWs above count as 11,025 Hz); the 3
unreferenced RAWs are listed separately; duration = bytes / rate):

| class | RAWs | bytes | seconds |
|---|---:|---:|---:|
| 11,025 Hz | 520 | 11,244,180 | 1,019.9 |
| 22,050 Hz | 267 | 16,349,792 | 741.5 |
| referenced total | 787 | 27,593,972 | 1,761.4 (29.4 min) |
| unreferenced (3) | 3 | 147,429 | 13.4 (at 11,025) |
| **all RAW** | **790** | **27,741,401** | |

Longest samples: `WHISPERS` 319,408 bytes at 22,050 Hz (14.5 s), `CHANT`
285,227 (12.9 s), `MUZAK22` 276,777 (12.6 s), `3035` 137,118 at 11,025 Hz
(12.4 s), `SIREN1` 267,426 (12.1 s), `FLYBY2` 255,615 (11.6 s).

## 5. MIDI music (MID) and the timbre bank (TMB)

12 MID resources, ids 1-12 `[data]`; each is a standard MIDI file: starts
`MThd`, header length 6, **format 1**, division **480** ticks per quarter
note, 8-11 tracks:

| id | name | bytes | tracks | | id | name | bytes | tracks |
|---:|---|---:|---:|---|---:|---|---:|---:|
| 1 | CBLOOD2 | 19,699 | 8 | | 7 | CBLOOD8 | 11,826 | 10 |
| 2 | CBLOOD4 | 9,960 | 9 | | 8 | PESTIS | 12,394 | 9 |
| 3 | CBLOOD5 | 5,677 | 8 | | 9 | UNHOLY | 17,350 | 10 |
| 4 | CBLOOD6 | 10,033 | 9 | | 10 | CBLOOD1 | 7,407 | 11 |
| 5 | CBLOOD3 | 8,250 | 8 | | 11 | CBLOOD9 | 16,208 | 8 |
| 6 | CBLOOD7 | 7,667 | 8 | | 12 | CBLOOD10 | 10,423 | 10 |

Total 136,894 bytes. Songs are looked up **by name** from the INI `Song`
key (`src-ini.md`); every `Song` named in either INI has a MID resource and
every MID is used `[data]`. `[static]` MIDI is played only when CD audio is
off or unavailable; with CD audio the level's `Track` plays instead.
Architecture decision D5: the N64 port streams the CD tracks (section 6) and
does not synthesise MIDI; the MIDI files are therefore not cooked, except
possibly for note-based cues (none are known).

`GMTIMBRE` (TMB, 3,328 bytes) `[data]` = 256 records of 13 bytes (128
melodic, 128 percussion by General-MIDI program number); 253 of the 256 are
non-zero. `[static]` They are two-operator FM (OPL2) patches registered
with the game's AdLib driver. Not needed on the N64.

## 6. CD audio tracks

The original game plays Red Book CD audio tracks 2-9 (track 1 is the data
track). The extract holds them as `blood02.ogg`...`blood09.ogg` `[data]`
(file number = track number; `[static]` the game builds the file name
`blood%02i.ogg` from the level's `Track` number when CD audio is enabled
and the number is > 0):

| track | file | bytes | seconds | codec |
|---:|---|---:|---:|---|
| 2 | blood02.ogg | 5,063,285 | 308.55 | Vorbis, 44,100 Hz, stereo, 160 kb/s |
| 3 | blood03.ogg | 6,723,012 | 426.48 | same |
| 4 | blood04.ogg | 2,821,642 | 164.24 | same |
| 5 | blood05.ogg | 4,399,795 | 274.11 | same |
| 6 | blood06.ogg | 4,718,462 | 289.64 | same |
| 7 | blood07.ogg | 3,170,175 | 186.95 | same |
| 8 | blood08.ogg | 2,743,486 | 171.81 | same |
| 9 | blood09.ogg | 2,040,006 | 124.37 | same |
| total | | 31,679,863 | 1,946.15 (32.4 min) | |

(Codec, rate, channels and duration read with a media probe, not by this
spec's parser: `[data]` by tool.)

Which maps use which track (from the two INI files, `src-ini.md`; Cryptic
Passage maps marked CP:) `[data]`:

| track | maps |
|---:|---|
| 2 | E4M8, CP:CP02 |
| 3 | E1M1, E3M7, BB1, CP:CP07, CP:CPBB01 |
| 4 | E1M4 |
| 5 | E1M6, E2M3, E3M8, E4M3, BB2, E6M3, CP:CP08, CP:CP09, CP:CPSL, CP:CPBB02 |
| 6 | E2M5, E2M8, E3M1, BB3, BB7, BB8, DM1, DM2, DM3, E6M5, E6M8, CP:CP01, CP:CPBB03, CP:CPBB04 |
| 7 | E2M1, E2M7, E3M4, E3M6, E4M4, BB4, E6M7, CP:CP04, CP:CP06 |
| 8 | E1M2, E1M7, E1M8, E2M6, E3M3, E4M2, BB5, E6M6, CP:CP03 |
| 9 | E1M3, E2M2, E2M4, E2M9, E3M5, E4M1, BB6, E6M1, E6M2, E6M4, E6M9, CP:CP05 |

Counts of maps per track for tracks 2-9: 2, 5, 1, 10, 14, 9, 9, 12 (62 maps
with a track out of the 68 maps of the two INI files). The `Song` (MIDI) and
`Track` (CD) of a map are independent keys and are not in one-to-one
correspondence (for example song `CBLOOD4` goes with tracks 4, 8, 9 and 9).
Six maps have neither key (E1M5, E3M2, E4M5, E4M6, E4M7, E4M9). No map has a
song without a track; one map has a track without a song (E1M3, track 9). 61
maps name a song. See `src-ini.md` for the full table.

## 7. WAV resources and video

`LOGO` (id 300) and `GT` (id 301) are complete RIFF/WAVE files `[data]`:
PCM (format 1), mono, **8-bit**, 44-byte header (the `data` chunk starts at
offset 36 after a `fmt ` chunk of 16 bytes):

| name | id | bytes | rate | data bytes | seconds |
|---|---:|---:|---:|---:|---:|
| LOGO | 300 | 265,507 | 11,025 Hz | 265,463 | 24.08 |
| GT | 301 | 296,364 | 22,050 Hz | 296,320 | 13.44 |

`[static]` They are played by id for the start-up logo/credits sequence.
The WAV resources are encrypted in the first 256 bytes like any CRYPT
resource (`src-rff.md`).

`cryptic/CRYPTIC.ogv` `[data by tool]`: Ogg container with Theora video
320 x 200, about 15 frames/s, and stereo Vorbis audio at 44,100 Hz, 47.73 s,
2,922,915 bytes; it replaces the original Cryptic Passage ending movie
(`CutSceneB=cryptic.smk`, `CutWavB=cryptic.wav` in CRYPTIC.INI). The other
episode movies named in blood.ini (`movie\cs1.smk` ... `cs6.smk` and their
`*.wav`) are **not** in the extract.

## 8. Acceptance checks for a reader

1. 941 SFX records parse; every record has a NUL-terminated name filling the
   record; `format` is 1 or 5 only.
2. 790 RAW parse; resolving SFX id -> RAW name finds 927 of the 941 records
   and reports exactly the 14 dangling ids of section 2.
3. Totals: RAW bytes 27,741,401; 11,025 Hz class 11,244,180 bytes / 520
   RAWs, 22,050 Hz class 16,349,792 bytes / 267 RAWs, 3 unreferenced.
4. 12 MID parse (`MThd`, format 1, division 480).
5. LOGO/GT: RIFF, mono, 8-bit, 11,025 and 22,050 Hz.
