# Shadow Warrior: sound, music, taunts and cutscenes

Status: revision 1 (SpecSwAudio, dirty side, 2026-12-05). Answers GameSW's
spec questions S9 (cutscenes), S10 (sound) and S11 (taunts), and adds the
music events to `sw-data.md` 7 (D28). Written from the game reference
(`ref/sw-game`), the data (`$B64_WORK/data/sw`) and the Shadow Warrior
oracle (`sw-oracle-fixtures.md`) with the sound probes of oracle patch 0020.
Tags as in `docs/PROVENANCE.md` 6.

The sound table, the 3D sound list and the ambient table are game code and
stay in `game/sw`. This document states what they mean (for the game side)
and what the engine must offer for them (for the clean side, section 8). The
engine plays sound; sound never decides anything in the simulation
(section 1).

## 0. Evidence

| Tag | What it is |
|---|---|
| `[data]` | Parsed from SW.GRP, WT.GRP, `dragon/` and SW.RTS by `test/oracle/sw/audio.py data` (`fixtures/sw/audio/audio-data.json`), and from the game's sound table by the same script. |
| `[oracle feedback]` | `audio.py feedback`: the four fixture sets (`sw-oracle-fixtures.md` 2) replayed from their packets with sound off (as captured), with sound and ambient sounds on and the mixer advanced by a tick clock (twice), and on with SDL's dummy output thread consuming the mix in real time (twice). `fixtures/sw/audio/audio-feedback.json`. |
| `[oracle girl]` | `audio.py girl`: Wanton Destruction level 6 (`$TANK`), player 0 moved 600 units in front of the wash girl, operate pressed for one tick in every 40, 2,400 ticks, in the same five modes. `fixtures/sw/audio/audio-girl.json`. |
| `[oracle voices]` | `audio.py voices`: every sound table entry played alone at the listener with the tick clock; ticks of output until the voice ends. `fixtures/sw/audio/voices.txt`, `audio-voices.json`. |
| `[static]` | Read from the game reference or the oracle's sound library; not yet confirmed by a fixture. |

Oracle settings for the probes: 44,100 Hz stereo 16-bit output, 32 voices
(the reference build's defaults), SDL's dummy audio driver. Binary SHA-256
`b794d433...` (patches 0001, 0002, 0003, 0010, 0020); every run's settings and the binary
hash are in the JSON files.

## 1. The deterministic rule

### 1.1 Rule

**R1. The simulation never reads playback.** Every question the simulation
asks about sound gets the answer the oracle gives with sound off:

- "is this voice still playing?" answers *no*;
- a play request returns *no voice* (-1) to the simulation;
- the player's talking state stays *not talking*, with voice number -1 and
  voice handle -1, after every request (it is set and cleared within the
  request); the nuke countdown's voice handle holds -1.

These are exactly the values behind every Shadow Warrior fixture: the oracle
runs with effects off, and with effects off the sound library answers *no*
to every query and the game's play function returns -1 before it plays
anything `[static]` `[oracle feedback: off mode equals every fixture byte
for byte]`.

**R2. Gates move to the sound side.** Where the original code asked
"still playing?" only to avoid repeating or overlapping a sound, the sound
layer (game side, outside the simulation) keeps the gate: the simulation
issues the request every time it reaches the gate, and the sound layer drops
it while the gate's previous voice still plays (section 1.4). The audible
result is the original's; the simulation does not depend on it.

**R3. Sound is output only.** Sound state is not part of the game state,
the state hash, saves or network messages. Requests made while the game
re-simulates a tick (its own prediction flag) are dropped, as the reference
drops them `[static]`. A taunt (section 5) is a message, not simulation
input.

### 1.2 Where the simulation asks about sound

`[static]`, from the reference; 21 places in the simulation plus the
player's talking state:

| Class | Places | Effect of the answer in the original |
|---|---|---|
| A. A gate around a draw of the game generator | the angry line of each "girl" actor after the player has used her and her wait has run out (toilet, wash, car, mechanic and sailor girls: 2 behaviours each; prune girl: her second behaviour), and the wash girl's song: 12 places | **simulation state**: inside the gate the game generator is drawn (the line's choice); for the sailor girl the gate also covers her item throw |
| B. A gate around draws of the C library generator only | Zilla's taunts, the prune girl's cackle, the prune girl's angry line in her first behaviour: 3 places | sound choice only (that generator is not simulation state, `sw-oracle-fixtures.md` 1) |
| C. A gate or a stop that only concerns the voice | the toilet girl's noise (her draw is made before the gate), the second ripper's heartbeat, the fall scream stopped on landing, the current voice stopped on leaving water (2 places), the current voice stopped at death: 6 places | none |
| D. The player-voice path | entries of priority 50 or 51 (235 entries) requested for a player: one voice at a time per player | none (the talking state gates only the request) |

The drawing code also gates the rail gun's lock-on tone on "still
playing"; that is not simulation. The sound list's own upkeep (section 3.6)
asks about its voices; it changes only sound state and the talking state
(R1 holds it).

### 1.3 Measurements

**Sound on changes nothing in the fixture sets, but makes the sets
non-repeatable** `[oracle feedback]`:

| Set | Requests (off / on) | Voices started, tick clock | Simulation queries reached, on (answer "playing") | Trace with sound on, tick and wall clock |
|---|---|---|---|---|
| `swbullet` | 110 / 163 | 68 | 0 | equal to the fixture |
| `tdwhirl` | 158 / 1,014 | 113 | 1 (1): the stop at death | equal |
| `wtwhirl` | 67 / 809 | 77 | 0 | equal |
| `dmtank` | 60 / 535 | 34 | 1 (1): the stop at death | equal |

With sound on, the requests include the ambient sounds and the upkeep's
restarts. Two tick-clock runs give the same log; two wall-clock runs give
different logs (voices started, queries' answers) in all four sets.

**A class A gate changes the simulation with real playback**
`[oracle girl]`. The wash girl's song gate was reached 7 times in 2,400
ticks (ticks 9, 425, 621, 873, 1159, 1653, 2317):

| Mode | Gate answers "playing" | Game generator draws at the end | Records whose state hash differs from sound off |
|---|---|---|---|
| sound off (fixture rule) | 0 of 7 | 19,285 | — |
| tick clock, twice | 0 of 7, both runs | 19,285 | 0 |
| wall clock, run 1 | 5 of 7 | 19,284 | 599, from tick 425 |
| wall clock, run 2 | 5 of 7 | 19,284 | 599, from tick 425 |

The wall-clock answers change from capture to capture: earlier captures of
the same job answered "playing" 3, 4 and 7 times of 7, and one ended with
19,285 draws.

The oracle runs ticks far faster than real time, so a song started at tick 9
was still "playing" 416 ticks later; on a real machine the answer depends on
the machine's speed, the listener's distance (a 3D sound out of range gets
no voice, so it is "not playing"), the voice limit and stealing. No rule can
reproduce the original's answers: they were never deterministic.

**Voice lengths** `[oracle voices]`. A voice of a sample of n samples at
rate r Hz, played at pitch p cents, lasts

  T = ceil(40 n / (r x 2^(q / 1200))) ticks, q = p rounded down to a multiple of 4,

in the sense that a voice started during tick s is reported playing in the
ticks s+1 .. s+T-1 and not from tick s+T. Of the 500 one-shot entries with
a sample, 454 match T exactly, 29 last one tick more and 17 one tick less
(the mixer's 256-frame blocks); the other 126 entries are 73 loops, 51
without a sample and 2 without a name (section 2).

### 1.4 What the sound layer keeps (R2)

| Gate | Requests | Sound-layer rule |
|---|---|---|
| player voice, one per player | priority 50/51 entries requested for player p | dropped while player p's voice plays; a dead player's requests are dropped; the death scream first stops p's voice; landing after a long fall stops p's fall scream; leaving water stops p's voice |
| one gate per site of classes A, B and C | the site's lines | dropped while the site's previous voice plays. The reference keeps **one** handle per site, shared by every actor using that behaviour, so the gate is per site, not per actor |
| nuke countdown | the three countdown lines | stopped when the player's weapon is not the armed nuke any more |
| rail gun lock-on (drawing) | the lock-on tone | played while the target is held, if not already playing; stopped when nothing is targeted |

The sound layer may answer "still playing" from the engine
(`eng_snd_playing`) or from T of section 1.3.

### 1.5 The alternative not taken

A game-side voice model (each voice "plays" for T ticks from its request,
section 1.3) is deterministic, but it differs from every fixture wherever a
class A gate is reached twice within a line's length, it is not what the
original did either (no listener distance, no voice limit), and it would
need fixtures re-captured with the model patched into the oracle. R1 needs
nothing new: the fixtures already embody it.

## 2. The sound table

626 entries, ids 0 to 625 in order `[static]`. Per entry:

| Field | Meaning | Values in the table |
|---|---|---|
| name | the VOC file (8.3) | 605 distinct names `[data]` |
| priority | voice priority, higher wins (section 3.5) | 0 (3 entries), 10 (78), 20 (31), 30 (43), 39 (41), 40 (15), 41 (4), 42 (52), 47 (10), 48 (58), 49 (51), 50 (217, player voices), 51 (18, player death), 100 (5) |
| pitch low, high | cents; a play picks low + k, k uniform in [0, high - low), from the C library generator; low = high plays at low | (0, 0) 421; (-100, 100) 118; (-200, 200) 75; (-300, 300) 7; (-200, 400) 3; (-75, 75) 1; (-200, 500) 1. Low never exceeds high |
| distance | the attenuation class (section 3.2) | 0: 565; 8,000: 17; 16,384: 4; 25,000: 2; 32,336: 1; 65,536: 7; 131,072: 2; -8,000: 6; -16,000: 22 |
| loop | the voice loops the whole sample | 73 entries |
| parent | a back reference to another entry; never used for playback | 4 entries non-zero |

`[static]` for the meanings, `[data]` for the counts (the table parsed by
`audio.py`).

Samples `[data]`:

- 64 names of the table are in neither SW.GRP nor WT.GRP (67 entries); with
  Twin Dragon's loose files 48 names are absent. A request for an absent
  file plays nothing and returns no voice `[static]`.
- Entries 245 and 268 have an empty name. The oracle ends the program when
  one is played (`Error reading file ''`) `[oracle voices]`; nothing in the
  game requests them in any fixture. Treat them as absent.
- Entry 0 and four more name `NULL.VOC` (3,000 samples at 6,000 Hz).
- With the parental lock on, 68 entries (a list in the sound code, one of
  them listed twice) are refused like absent ones `[static]`.
- The VOCs are 8-bit mono, block types 1 and 9, 6,000 to 22,222 Hz, with no
  repeat or marker blocks (`docs/formats/sizing-sw.md`). A looping entry
  therefore loops its whole sample.
- Twin Dragon's loose VOCs replace same-named ones (`sw-data.md` 5); 52
  table names have a Twin Dragon file, among them every cue of the Zilla
  cutscene (section 7).

## 3. Playing a sound

The rules below are the game's own sound code (game side). They are given
so the engine side knows what the game will ask of it (section 8). Sound
need not match the original sample for sample (D7, D17).

### 3.1 Listener and kinds of request

- The listener is the view player (in online play the local player): its
  position and angle `[static]`.
- A request names an entry, a source position (x, y, z) and flags: follow
  the source (the position is re-read on every upkeep), no pan, no doppler,
  ambient, intermittent, first pass `[static]`.
- A source at (0, 0, 0) is a **listener sound** (menus, cutscenes, the
  credits, end screens): full volume on both channels, centred, no 3D, at
  the entry's pitch; while the menus are up its priority is 100. A looping
  entry requested as a listener sound gets no voice (its loop volume is 0
  and only a first-pass ambient may start silent) `[static]`.

### 3.2 Distance

With dx, dy the source minus the listener and dz the same in z shifted
right by 4 (arithmetic), d = sqrt(dx^2 + dy^2 + dz^2) (real arithmetic).
With B the entry's distance class `[static]`:

- B >= 0: d' = max(0, d - B).
- B < 0: k = |B| div 4,000 (2 for -8,000, 4 for -16,000). Within |B| / 2^(k+1)
  of the listener (1,000 and 500 units) d' = 0, else d' = k d.

The distance index v = min(255, trunc(d' x 256 / 19,000)): 0 is full
volume, 255 silent. So class 0 falls silent at 18,926 units, class -8,000
at 9,463 and class -16,000 at 4,732.

- A one-shot 3D request with v = 255 gets no voice.
- A looping request gets a voice only if v < 255 or it is an ambient's first
  pass.
- A looping source whose owner sprite cannot see the listener (the game's
  stacked-sector line of sight) is quieter: v' = min(255, v + v div 2 + v
  div 4); ambient sound 76 is then silenced.

### 3.3 Direction and volume

The pan position a = ((bearing of the source from the listener - the
listener's angle) mod 2048) >> 6: 0..31, 0 ahead, 8 a quarter turn in the
direction of increasing Build angle (to the listener's right), 16 behind,
24 left. The no-pan flag, or v < 5, gives a = 0 `[static]`.

The oracle's mixer maps (a, v) to the two channels `[static]`:

- step s = v >> 2 (0..63), level L = floor(255 (63 - s) / 63);
- a in 0..8: right L, left L - floor(L a / 8); a in 8..16: right L, left
  L - floor(L (16 - a) / 8); a in 16..24: left L, right L - floor(L (a - 16)
  / 8); a in 24..31: left L, right L - floor(L (32 - a) / 8).

So the near channel is at L and the far one falls linearly to 0 at a quarter
turn. A loop starts at volume 255 - v on both channels and is panned by the
next upkeep. The user's stereo flip swaps the channels.

### 3.4 Pitch

Pitch p in cents multiplies the playback rate by 2^(p/1200); the oracle's
mixer uses 4-cent steps, rounded down `[static]`. Played pitches lie in
-300..+500 cents from the table and -400..+400 from doppler (section 3.6),
a rate factor of 0.79 to 1.34.

### 3.5 Voices and priority

- The request's priority is the entry's; an ambient sound's is the entry's
  minus v div 26 `[static]`.
- When every voice is busy, the oracle's library takes the voice of lowest
  priority (the oldest of equals) if its priority is not above the new
  one's, and otherwise refuses the request (no voice) `[static]`.
- The original's voice count was a setup option; the reference build
  defaults to 32. With 32 voices, up to 9 (`dmtank`), 10 (`swbullet`), 18
  (`tdwhirl`) and 29 (`wtwhirl`) voices were in use at once, many of them
  silent loops started at volume 0 `[oracle feedback: tick-clock logs]`.
- The 3D sound list itself has no limit: one record per request, freed when
  its voice ends or is stopped `[static]`.

### 3.6 Upkeep

Every 8th game tick (in the fixtures' clock: ticks 5, 13, 21, ...) the
game walks its list `[static]` `[oracle feedback: logs]`:

1. A record marked to die, or a loop whose owner sprite is gone (not
   ambient), stops its voice and is removed.
2. A one-shot whose voice ended is removed, unless it is intermittent
   (section 4.2).
3. A playing voice: v and a are recomputed (from the source's current
   position if it follows). With class 0 and v >= 255 the voice is stopped;
   otherwise it is panned (3.3), and unless the no-doppler flag is set its
   pitch becomes -(v - v_previous) cents, clamped to +-M, M = the larger of
   |low| and |high| if both are non-zero, else 400. (The reference adds the
   shifts of all voices updated in one pass together; a per-voice shift is
   the evident intent and is what the port should do.)
4. A loop whose voice was lost (stolen or never started) with v <= 255 is a
   restart candidate. Candidates fill min(32, voice count) slots by priority
   and then nearness; each is requested again (with the owner sprite's
   position and line-of-sight damping) and the old record removed.

When a sprite is deleted, its looping records and every record following
its position stop `[static]`. A level end stops every voice and empties the
list `[static]`.

## 4. Ambient sounds

Only with the ambient option on. At level start (and after loading a saved
game) every sprite of the ambient status list requests ambient number =
its lotag, with the flags ambient, first pass, no doppler and follow, and
becomes the record's owner `[static]`.

### 4.1 The ambient table

83 numbers, 0 to 82, each giving a sound entry, extra flags and a maximum
interval (in the game's units of 1/12 s nominal; section 4.2) `[static]`:

| Numbers | Kind |
|---|---|
| 1, 2, 5-10, 12-18, 20-22, 24-28, 40, 42-55, 73, 76-78 | a looping entry: plays while in range, restarted by the upkeep (crickets, drips, waterfalls, water, fire, lava, mud, earthquake, sewer, steam, swamp, underwater, voids, eruption, projectiles, wind, bomber, drill, gear, machines, engine room, helicopter, heart, sine, jet, drum chant, amoeba, whip (76), flag, crying) |
| 0, 23, 31, 41 | a one-shot entry without the intermittent flag: played once at level start if in range, then gone |
| 32-39 | entry 0 (`NULL.VOC`) |
| 4, 11, 19, 29, 30, 56-72, 74, 75, 80-82 | intermittent (4.2), maximum intervals 5 to 120 s |
| 3, 79 | the intermittent flag on a looping entry: they behave as loops |

Numbers 0, 1, 4, 19, 20 and 29 also carry the no-pan flag.

The game side holds the table as data. A number above 82 is refused with an
on-screen message.

### 4.2 Intermittent ambients

An intermittent ambient plays its entry once; when the voice has ended, a
counter grows by 3 on every upkeep pass (5 passes a second), and when it
reaches a value drawn uniformly from [0, 12 x seconds) with the C library
generator at the previous play, the sound is requested again if fewer
voices than the voice count are in use; the counter then restarts. A
nominal 10 s interval is thus at most 40 passes, 8 s `[static]`.
Ambient numbers 56 to 67 (siren, fire truck, traffic, helicopter, jet,
motorbikes) pick a new number among 56..66 at each replay `[static]`.

### 4.3 Engine view

To the engine an ambient sound is an ordinary voice: a looping or one-shot
sample with game-computed levels, priority and restarts. Blood's engine
ambient sources (`eng_snd_ambient`) are not used.

## 5. Taunts (SW.RTS, S11)

**File** `[data]`: a lump file with the header "IWAD", the lump count (12)
and the directory offset (267,434), all little-endian; 16-byte directory
entries: offset, size, 8-byte name. 267,626 bytes, SHA-256
`fcc363ff26a47fb0...`; `dragon/Sw.rts` is byte-identical; WT.GRP holds none.

| Entry | Name | Content |
|---|---|---|
| 0 | REMOSTRT | empty marker |
| 1-10 | BBURN04, JG6018, JG6021, JG6027, JG6043, JG6048, JG6046, JG1070, IHOPE01, ITTAI02 | VOC, 8-bit mono, 11,111 Hz, 18,803 to 37,714 samples (1.7 to 3.4 s) |
| 11 | REMOSTOP | empty marker |

**Use** `[static]`:

- Taunt n (1..10) plays entry n. Keys: Alt + F1..F10, only in a
  multiplayer game, not with the parental lock on, at most once per 17 of
  the game's input polls (on the cart: once per 17 ticks).
- The sender plays it at once and sends a taunt message with n to every
  other player; each receiver plays it on arrival, if its effects are on.
- Played as a listener sound: full volume, centred, pitch 0, priority 255
  (above every table entry).
- The cook must add entries 1-10 to the sample directory (they are not
  VOC files of the game tree: section 8, N8).

## 6. Music

Track per level slot: `sw-data.md` 7. Music is CD audio (the 13 OGG
tracks); the game's MIDI names are not in the data. Where a track cannot
be played the game falls back to the named song file: at the level end that
is `ENDLEV3.VOC` (entry 433), played as looping music; the shareware
edition, which never plays CD tracks, hears only that `[static]` `[data]`.
A request names a track, loop
or once, and **restart** (stop and start from the beginning even if that
track plays) or **keep** (no change if that track already plays) `[static]`:

| Event | Track | Loop | Restart |
|---|---|---|---|
| Program start, logo screen (up to 5 s, ends early on a key or button) | 2 | yes | restart |
| Intro cutscene (section 7) | 2 continues | | |
| Title menu | 2 | yes | keep |
| Level start (single player, co-op, deathmatch) | stop, then the slot's track; level slot 0 (a map outside the table) draws one of the tracks of slots 4 to 13 with the game generator before map start resets it, so the draw has no effect on the simulation | yes | restart |
| Saved game loaded | the level's track | yes | restart |
| The local player first sees a boss (line of sight from the boss's top to the player's eye less 40 units), on levels 4, 5, 11 and 20: serpent, sumo, Zilla, each once per map (the flags are reset at map start and saved with the game; drawing code sets them, the simulation never reads them) | 13 | yes | restart |
| A boss's death (serpent, sumo, Zilla) | the level slot's track | yes | restart; once per boss kind per program run in the reference (its flag is never reset), once per map in the port |
| Loaded game with a seen, living boss | 13 | yes | keep; once per program run |
| Game paused / unpaused | pause / resume | | |
| Level end: statistics and bonus screens, deathmatch scores | effects and music stop, then 3 | yes | restart |
| Credits (after the Zilla ending only) | Lo Wang's song (entry 614, JG95012.VOC) to its end as a listener sound, then 14 (if absent 2; if neither, entry 366 and back to the menu) | once | restart |
| Demo playback | no change | | |

The credits screen shows two pictures alternating every 8 s and ends when
the track ends or on Escape; the music then stops `[static]`. There are no
music fades. Effects volume is 0 while a level loads and is restored when it
starts `[static]`.

## 7. Cutscenes (S9)

### 7.1 When

| Animation | File | Plays | Then |
|---|---|---|---|
| 0, intro | SW.ANM | at program start after the logo screen; not when the program starts straight into a network game or a user map, not in demo playback | title menu |
| 1, serpent | SWEND.ANM | level 4 (`$WOODS`): the serpent boss (not its pal 16 variant) falls below half health: the level ends at once | bonus screen; then the menu (level slot 0) |
| 2, sumo | SUMOCINM.ANM | level 11: the sumo dies; the level ends 7 s (840 clock units) later | bonus screen; next level. Not played with the parental lock on |
| 3, Zilla | ZFCIN.ANM | level 20 (`$VOLCANO`): Zilla dies; the level ends 15 s (1,800 clock units) later | bonus screen, credits (section 6), menu |

All `[static]`. Before animations 1 to 3, effects and music stop and the
game picture fades to colour 0 of the palette in 32 steps of 5 clock units
(1.3 s). The level-end triggers are simulation state (the oracle counts and
ignores exits, `sw-oracle-fixtures.md` 1).

### 7.2 Files

`[data]`, 320 x 200 LPF ANM, every file with a loop record, so F = records
- 1 frames (the frames of the cook's B64V):

| Game | Animation 0 | 1 | 2 | 3 |
|---|---|---|---|---|
| Shadow Warrior | 43 frames | 70 | 84 | 142 |
| Twin Dragon | the same | the same | the same | its own ZFCIN.ANM: 136 frames |
| Wanton Destruction | the same | the same | the same | its own ZFCIN.ANM: 257 frames |

The rate stored in a file (10, 7, 15, 10; Twin Dragon 12, Wanton
Destruction 4 frames per second) is **not used**: the game paces frames
itself (7.3) `[static]`.

### 7.3 Timing and cues

Times are in clock units of 1/120 s from the animation's start. Frame k
(0-based, B64V order) is shown at t_k = h_0 + ... + h_(k-1), its cue (if
any) starts at t_k, and after the last frame the picture holds until
h_0 + ... + h_(F-1). `[static]`

| Animation | Hold h_k | Total |
|---|---|---|
| 0 | k = 0: 360; last frame: 120; otherwise 8 (15 frames per second) | 808 (6.7 s) |
| 1 | 16 (7.5 frames per second); last frame 136 | 1,240 (10.3 s) |
| 2 | k = 0: 40; last frame 130; otherwise 10 (12 frames per second) | 990 (8.3 s) |
| 3 | 16; last frame 136 | SW 2,392 (19.9 s), Twin Dragon 2,296, Wanton Destruction 4,232 (35.3 s) |

Cues: listener sounds (full volume, centred, the entry's priority, pitch 0),
by frame k:

| Animation | k: entry (file) |
|---|---|
| 0 | 0: 344 (LWANG05.VOC); 4: 485 (SLASH1.VOC); 14: 487 (WHIRL1.VOC) |
| 1 | 0: 497 (JGSB4.VOC); 15: 507 (TELEPT07.VOC); 34: 498 (JGB166.VOC); 50: 505 (UGLY1A.VOC); 63: 506 (UGLY1B.VOC) |
| 2 | 1: 516 (JG41012.VOC); 29: 508 (GOROSW1.VOC); 41: 508; 58: 518 (JG41028.VOC) |
| 3 | 0: 616 (ZC1.VOC); 4: 612 (JG94024.VOC); 13: 617 (ZC2.VOC); 29: 618 (ZC3.VOC); 31: 619 (ZC4.VOC); 36: 620 (ZC5.VOC); 62: 625 (Z16043.VOC) and 621 (ZC6.VOC); 72: 619; 76: 620; 86: 623 (ZC8.VOC); 107: 624 (ZC9.VOC); 119: 613 (JG94039.VOC) |

Entry 622 (ZC7.VOC) is also requested at frames 62, 71 and 102 of
animation 3, but it is a looping entry, and a looping listener sound gets no
voice (3.1): those three cues are silent in the reference `[static]`. The
Zilla cue frames are the same for all three games; Twin Dragon's own ZC*.VOC
and JG94*.VOC files replace the voices (section 2). Cue voices are not
stopped at the end of the animation or on a skip.

### 7.4 Picture, palette, skip

- Each frame is the full 320 x 200 picture, opaque (all 256 indices drawn),
  through the animation's own palette with the user's brightness applied as
  for the game palette. The screen is cleared to black before the first
  frame and after the end; then the game palette returns `[static]`.
- Frames are deltas: frame k is drawn over frame k-1. A late player must
  still decode every frame in order and may show only the latest
  `[static]`.
- Skip: animation 0 ends on any key, either mouse button or quit; animation
  1 on Escape, the right mouse button or quit; 2 and 3 cannot be skipped.
  Pending input is flushed before and after. A skip ends the animation at
  once, final hold included. On the cart: 0 on any button, 1 on Start or B
  `[static]` (the cart mapping is this spec's proposal).

## 8. What the engine must offer (clean side)

### 8.1 What exists (`include/b64/snd.h`, Blood)

Voices addressed by owner tags; effects by Blood's SFX id from the resident
SFXT table, with the engine's own 3D (its listener and Blood's distance
rule) or `ENG_SND_RAWVOL` (one centred 0..255 volume); the record's loop or
the whole sample (`ENG_SND_LOOPALL`); `eng_snd_move`, `set_volume`, `stop`,
`end_loop`, `stop_all`, `playing`; ambient sources; music tracks 2..9, loop
or not, the same track never restarted; global volumes. 8 voices; the voice
rule ranks by loudness plus 65,536 for non-ambient voices. Output 11,025 Hz.

### 8.2 What Shadow Warrior needs in addition

| # | Need | Why |
|---|---|---|
| N1 | Read SNDN (`n64-snd.md` 3.1) in place of SFXT, and look up a sample by its upper-case 8.3 name (the game resolves its 626 entries once at boot; absent names give none) | the table is game code (section 2) |
| N2 | Play a sample with: left and right levels 0..255 each, pitch as a 16.16 multiplier of the sample's source rate (2^(cents/1200)), the game's priority 0..255, loop the whole sample or not; returns a handle or -1 | the game computes distance, pan and pitch itself (3.2-3.4); `ENG_SND_RAWVOL` is centred only and `pitch_q16` multiplies an SFXT record's rate |
| N3 | Per playing voice: set left/right levels; set pitch; stop; "still playing" | upkeep re-pans and applies doppler every 8 ticks (3.6); the gates of 1.4 |
| N4 | Voice rule ranked by the game's priority: a free voice, else the lowest-priority voice (oldest of equals) if not above the new one, else refuse | 3.5 |
| N5 | Number of voices in use, and the voice count | intermittent ambients replay only below it (4.2) |
| N6 | Music tracks 2..14; loop or once; restart or keep; pause and resume; "still playing"; stop | section 6 (credits wait for the end of track 14) |
| N7 | A cutscene player for B64V (section 8.3) | section 7 |
| N8 | The 10 taunt lumps in the sample directory, under names that cannot collide with VOC file names (for example `RTS01`..`RTS10`; the cook chooses) | section 5 |

No sound state is returned to the game except handles, "still playing" and
the counts of N5, all used outside the simulation (R1). The engine's 3D and
ambient sources are not used by Shadow Warrior. The voice count stays an
engine choice (8 today); the game's priorities decide what is heard.

### 8.3 The cutscene player

- Addressed by the game's animation number 0..3 of the cart's game. The
  cook writes B64V rows sorted by file name today (SUMOCINM, SW, SWEND,
  ZFCIN): either rows in animation order or a name per row is needed.
- Timing from the game: the schedule of 7.3 in 1/120 s units (or the player
  takes per-frame hold times); frame k at the first video frame at or after
  t_k; all frames decoded in order.
- Palette: the B64V row's 256 colours, with the brightness setting; the
  game palette restored afterwards.
- Cues: the player reports each frame start (or calls back) so the game
  plays the cue of 7.3 at t_k.
- Input: the skip rule per animation (7.4); input flushed before and after.
- The stored rate field is not used.

## 9. Fixtures and reproduction

`$B64_WORK/fixtures/sw/audio/`: `audio-data.json`, `audio-feedback.json`,
`audio-girl.json`, `audio-voices.json`, `voices.txt` (per entry: name, rate,
samples, pitch used, measured ticks, T of 1.3). Reproduce with an oracle
built with patch 0020: `test/oracle/sw/audio.py all` (about 3 minutes;
`B64_SW_ORACLE` names the vault directory of the oracle). The
`sound`/`soundlog`/`teleport`/`voiceprobe` job commands are in
`test/oracle/sw/USAGE.txt`. Without a `sound` command the patched oracle
reproduces every fixture of `sw-oracle-fixtures.md` byte for byte `[oracle
feedback: off mode]`.

## 10. Not settled

- **Taunts in online play** depend on the online protocol (S15): a taunt is
  a message of the session, delivered to all players and never to the
  simulation. Whether bots send taunts is open.
- **Cart button for skipping the serpent cutscene** (7.4) is a proposal.
- **WT's animation 3 at the Zilla pacing** (35 s at 7.5 frames per second
  where the file says 4) is what the reference does with Wanton
  Destruction's data; whether Wanton Destruction's own executable paced it
  otherwise is not known from the material here.
