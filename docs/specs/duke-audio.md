# Duke Nukem 3D: sound, music, taunts and cutscene cues

Status: revision 1 (SpecDuke2.DukeAudio, dirty side, 2026-12-06). The Duke
Nukem 3D counterpart of `sw-audio.md` for decision D30, and the event and
song tables for D31 (on-cart MIDI music). Written from the game reference
(`ref/duke-game`), the data (`$B64_WORK/data/duke`) and the sound library
the reference links (read on the dirty side, never quoted), and measured
with the Duke oracle and its sound layer, patch 0020 (section 9). Tags as
in `docs/PROVENANCE.md` 6.

The sound table, the music table and the ambient rules are game data and
game code and stay in `game/duke`. This document states what they mean (for
the game side) and what the engine must offer for them (for the clean side,
section 8). The engine plays sound; sound never decides anything in the
simulation (section 1). Pictures, fades and screen flow of the cutscenes and
end screens belong to `duke-ui.md`; their sound cues, timing and frame rates
are here.

Names in capitals (`FLY_BY`, `DUKE_LONGTERM_PAIN`, ...) are the sound names
of the game's script (`DEFS.CON`, `USER.CON`), given with their numbers;
the script keywords (`definesound`, `music`, `sound`, `soundonce`,
`globalsound`, `stopsound`, `ifnosounds`, `mikesnd`) are the script
language's own. Tile 5 is called MUSICANDSFX as in `USER.CON`'s comments.

## 0. Evidence

| Tag | What it is |
|---|---|
| `[data]` | Parsed from `DUKE3D.GRP`, the loose CON files and `DUKE.RTS` by `test/oracle/duke/audio.py data` (`fixtures/duke/audio/audio-data.json`, manifest `fixtures/duke/manifest/audio.json`; two runs byte-identical). |
| `[oracle answers]` | `audio.py answers`: the oracle's sound settings and the answers of the game's sound queries with sound off (E1L1, E1L5; at map start and after 900 ticks of the scripted player), and the same 900-tick job on a build without patch 0020 (`audio-answers.json`). |
| `[oracle feedback]` | `audio.py feedback`: E1L1, E1L5, E2L1, E3L1, the oracle's scripted player recorded with sound off for 1,800 ticks and replayed in four modes: sound off (the oracle's setting), the sound option on without a device, and the device on with the tick clock, twice (`audio-feedback.json`). |
| `[oracle ambient]` | `audio.py ambient`: E1L1 idle for 2,400 ticks (the start is inside the range of a one-shot ambient, sprite 37, `WIND_AMBIENCE`) in the same modes (`audio-ambient.json`). |
| `[oracle mirror]` | `audio.py mirror`: E1L1 with god mode, player 0 200 units before the mirror wall of lotag 252, open pressed for one tick in every 20, 600 ticks (`audio-mirror.json`). |
| `[oracle voices]` | `audio.py voices`: every table entry played alone as a listener sound with the tick clock; ticks of output until its voice ends (`audio-voices.json`, `voices.txt`). |
| `[oracle wall]` | `audio.py wall`: the ambient and feedback jobs with the device on and SDL's real-time output thread, twice; not repeatable by nature, so kept out of the fixtures. |
| `[static]` | Read from the game reference or the reference build's sound library; not yet confirmed by a fixture. |

Oracle modes: "off" is the oracle's fixed setting (no effects device, sound
option 0); "option" turns the sound option on with no device; "tick" starts
the effects device (the reference's SDL driver: 16 voices, 44,100 Hz stereo
16-bit) and mixes exactly 1,470 output frames after every tick, so a voice
lasts as long in ticks as it would in real time at 30 ticks per second.
Every capture file was produced twice byte for byte (section 9).

Time units: the game tick is 4 units of the 120 Hz clock, 30 ticks per
second; the game's own constants count 26 ticks to a "second" (so "26 x 5"
is 130 ticks, 4.33 s) `[static]`. Clock units below are 1/120 s.

## 1. The deterministic rule

### 1.1 Rule

The rule is the one of `sw-audio.md` 1.1, restated for Duke.

**R1. The simulation never reads playback.** Every question the simulation
asks about sound gets the answer the oracle gives, which has no effects
device and the sound option off `[oracle answers]`:

- "is sprite s making sound n?" (and "making any sound?") answers *no*
  `[oracle answers]`;
- "how many voices of sound n are playing?" answers *0* `[oracle answers]`;
- "can a voice of priority p be had?" answers *yes* for every priority
  (0, 64, 128, 192, 255 probed) `[oracle answers]`;
- the count of ambient voices playing answers *0* `[oracle answers]`;
- a play request returns *-1* (no voice) `[oracle answers]`;
- a voice never ends, because none starts: nothing is called back into the
  game state `[static]`;
- the script's `ifnosounds` answers *no* for sprite 0 and *yes* for every
  other sprite: the owner table it reads holds sprite 0 in all its 1,800
  slots (450 numbers x 4) when nothing ever played `[oracle answers]`;
- the "sound on" option, which the ambient actor copies into its state,
  reads **0**, and the "ambience" option reads 1 (the voice count reads 16,
  "Duke talk" 1) `[oracle answers]`;
- the fall-scream handle in the player record holds 0 at map start
  `[oracle answers]`; after a request it would hold -1 `[static]`.

With the effects device absent the request functions return -1 before
playing anything, the voice counts stay 0, the library's "voice available"
test answers yes because the library was never started, and the owner
table is never written `[static]`. The sound option is part of the state:
each ambient actor keeps a copy of it, and the copy differs between the
oracle (0) and a player with sound on (1) in every tick of every capture
(the "option" mode differs from "off" in every record from the first on,
while the world tables' hash stays equal) `[oracle feedback]` `[oracle
ambient]`. The port's simulation reads the constant 0 there.

**The simulation's view of the sound system, as the traces require.**
Every tile-5 sprite compares, each tick, a word of its actor record with
the sound switch and, when they differ, copies the switch into it and
clears its on/off word; both words are part of the sprite's state
`[static]`. The oracle runs with the sound switch 0, the music switch 0
and no effects or music device, and its "voice available" test answers
yes, so the ambient sprites in range set their on/off word to 1 in the
first tick although nothing plays `[oracle answers]`. The game port
reproduces every state record of OracleDuke's five trace sets (`e1l1`,
`e1l2`, `e2l1`, `dm`, `long`; `duke-oracle-fixtures.md`) only with exactly
this view: device absent, sound and music switches 0, "voice available"
yes; with "voice available" no, the trace differs from tick 1 `[oracle
trace/e1l1, measured by the game port, GameDuke 918d7e8]`. The music
switch is read by no simulation code `[static]`. On the cart, sound and
music therefore play outside the simulation: the player's sound and music
options drive the sound layer and the engine's sequencer only, never these
words.

**R2. Gates move to the sound layer.** Where the original asked about
playback only to avoid repeating or overlapping a sound, the sound layer
(game side, outside the simulation) keeps the gate: the simulation issues
the request every time it reaches the gate, and the sound layer drops it
while the gate's previous voice plays (section 1.4). Where the original's
playback wrote back into actor state (the ambient restart of section 4.2),
the sound layer reproduces the audible result from its own voices.

**R3. Sound is output only.** Sound state is not part of the game state,
the state hash, saves or network messages. A taunt (section 5) is a
message, not simulation input.

### 1.2 Where the simulation asks about sound

`[static]`, from the reference.

| Class | Places | Effect of the answer in the original |
|---|---|---|
| A. Control flow or actor state | (1) the use key on a mirror wall with lotag > 0, by the view player: if the player's sprite is not making the wall's sound, the sound is requested and the use ends there; if it is, the use goes on to the walls, sprites and sectors behind it. (2) The ambient actor (tile 5, section 4): its on/off word is set when it requests its sound, cleared by a voice's end (section 4.2), it is not set when no voice is free or when all voices hold ambients, and its copy of the sound option resets the word when the option changes. (3) The fall scream: the player record keeps the request's return value as the scream's handle, saved with the game | **simulation state** (actor words, the player record, which sector or sprite a use operates) |
| B. Sound choice only | the four `ifnosounds` tests of the script's female-hostage speech (each behind its own `ifrnd`, drawn before the test) | none: only `soundonce` is gated |
| C. A gate that only concerns the voice | the script's `soundonce` (52 uses), `stopsound` (6) and `mikesnd` (1); in the C code 18 places: the pain voice `DUKE_LONGTERM_PAIN` (211) before requesting it (8 places: hurting floors and rails, slime, spit and electric hazards), `SHORT_CIRCUIT` (21) on a hurting rail, `DUKE_UNDERWATER` (48), `DUKE_JETPACK_IDLE` (50) when hovering, `DUKE_ONWATER` (40) when standing in shallow water, the recon car's `RECO_ROAM` (125), the toilet flush `FLUSH_TOILET` (79), the expander blast's `WIERDSHOT_FLY` (160, "any voice of the number playing"), `ITEM_SPLASH` (22, likewise), the subway effector's moving sound (effector kinds 6 and 14, likewise), the pool balls' `POOLBALLHIT` (8, fewer than 2 playing) | none |
| D. Voice and global rules inside the request | at most 4 voices per sound number; one looping voice per number; one Duke voice (flag 4) at a time in the whole game; a new request of a playing number stopping that number's latest voice (3.5); refusals while the menu is up and in the last 78 ticks before a level exit (3.1) | none (the request's return value only reaches the fall scream, class A) |

Script use counts are `[data]` (`sound` 232, `soundonce` 52, `globalsound`
35, `stopsound` 6, `ifnosounds` 4, `mikesnd` 1).

With R1:

- (A1) the mirror use always ends at the mirror for the view player;
- (A2) the ambient actor's on/off word follows only the listener's
  distance (section 4.1), never a voice's end, a voice shortage or a
  stop-all;
- (A3) the scream handle is -1 from the first long fall on (0 before it,
  the record's starting value); nothing stops a scream through it.

### 1.3 Measurements: why R1 and not playback

**With the tick clock, playback reaches the state rarely, and only for a
moment** `[oracle feedback]` (state-hash records of the 1,801 per run that
differ from the "option" mode, which has the same sound option but no
device):

| Map | Most voices at once | Ambient on/off changes, option / tick | Records differing | Two tick runs |
|---|---:|---|---:|---|
| E1L1 | 8 | 9+9 / 14+14 | 0 | equal |
| E1L5 | 15 | 27+24 / 55+52 | 1 (tick 364) | equal |
| E2L1 | 8 | 14+14 / 19+19 | 0 | equal |
| E3L1 | 10 | 2+1 / 10+9 | 0 | equal |

The extra on/off changes are ambient actors turned off by the end of their
one-shot voice in the mix after a tick and turned on again by the next tick
(4.2), so the words are back before the next state record. E1L5's one
differing record is the reference's owner mix-up of 4.2: leaving the range
of ambient sprite 787 stopped its voice, and the voice's end turned off
sprite 788 (the first owner listed for the same sound, 173), which turned
on again one tick later `[oracle feedback]` `[static]`. The world tables'
hash never differed `[oracle feedback]`.

**E1L1 idle** `[oracle ambient]`: the one-shot `WIND_AMBIENCE` (91, 3.96 s
`[data]`) of sprite 37 played 21 times in 2,400 ticks (off at the end of
the mix of ticks 119, 238, 357, ..., on again the next tick); every state
record equals the "option" mode.

**Mirror** `[oracle mirror]`: of 30 uses, the view player's mirror voice
(`DUKE_LOOKINTOMIRROR`, 252, 2.15 s) started at uses 1, 5, 9, ... (ticks 1,
81, 161, ..., 561: 8 voices); at the other 22 the gate answered "playing"
and the use went on past the mirror. Nothing behind this mirror reacts, so
the state records equal the "option" mode; where something does, the
simulation would differ.

**With a real-time output** the answers depend on the machine
`[oracle wall]`: the oracle runs ticks far faster than real time, so voices
outlive their ticks, all 16 voices fill and requests and ambient restarts
are refused. E1L1 and E1L5 then differed from the "option" mode from ticks
661 and 610 on (184 and 178 records in one run, 139 and 179 in the other;
runs on an earlier base build gave 151/265 and 147/158), and the two wall runs of
every map gave different logs. On a real machine
the answers depend on its speed, the listener's distance and the voice
count (a setup option, 16 by default in the reference build `[oracle
answers]`). They were never deterministic, so the port uses R1: the
fixtures already embody it, and the audible behaviour is kept by the sound
layer (1.4, 4.2).

### 1.4 What the sound layer keeps (R2)

| Gate | Requests | Sound-layer rule |
|---|---|---|
| per sprite and sound number | script `soundonce` and `mikesnd`, the class C places that ask about one sprite | dropped while that sprite has a voice of that number |
| per sound number | `WIERDSHOT_FLY`, `ITEM_SPLASH`, the subway sound (any voice of the number), `POOLBALLHIT` (2 voices) | dropped while the number has that many voices (3D requests only) |
| script `stopsound n` | stop | stops the latest playing voice of number n (whoever owns it), if the sprite owns any voice of n |
| `ifnosounds` gate | the female hostage's lines | dropped while the sprite has any voice |
| mirror | `DUKE_LOOKINTOMIRROR` | dropped while the player's previous one plays (the simulation's use ends at the mirror either way, R1) |
| fall scream | `DUKE_SCREAM` (on the 38th falling tick at fall speed above 2,400) | stopped on landing, on dying and when the jetpack is switched on; the sound layer keeps the handle |
| ambient restart | section 4.2 | the sound layer restarts an ambient's voice itself |
| class D | every request | applied by the sound layer (section 3.5) |

The sound layer may answer "still playing" from the engine
(`eng_snd_voice_playing`).

## 2. The sound table

### 2.1 Fields

The script's `definesound` lines (all in `USER.CON`; the four in
`GAME.CON` are inside a comment) give 374 entries, numbers 0 to 397, with
24 numbers unused (27, 31, 32, 44, 46, 47, 52-55, 57-60, 62, 63, 65, 66,
94, 191, 309-312) `[data]`. The table holds 450 numbers; a number at or
above 450 is refused `[static]`. Per entry:

| Field | Meaning | Values `[data]` |
|---|---|---|
| file | the sound file, up to 12 characters, looked up case-blind | 339 distinct names |
| pitch low, high | cents; see 3.4 | (0, 0) 287 entries; 87 others from -1,024 to +2,048, 3 of them with low above high (1024..0, 1200..100, 1400..0) |
| priority | voice priority 0..255, higher wins (3.5) | 0: 106, 1: 2, 2: 13, 3: 89, 4: 10, 5: 2, 128: 7, 129: 2, 249: 1, 250-253: 2 each, 254: 22, 255: 112 |
| flags | bits, below | 0: 220, 1: 5, 2: 28, 3: 4, 4: 71, 8: 3, 12: 32, 16: 6, 20: 1, 128: 4 |
| volume | added to the computed distance (3.2): positive is quieter | 0: 354; the others -200 (1), 512, 3,084, 4,096, 6,000, 6,100, 6,500, 10,240 (1 each), 6,144 (3), 7,680 (2), 8,192 (5), 9,000 (2) |

Flag bits (`USER.CON` comments name bits 0-4 `[data]`; meanings `[static]`):

| Bit | Entries `[data]` | Meaning |
|---|---|---|
| 1 | 9 | loop (3.6) |
| 2 | 32 | ambient: a MUSICANDSFX sprite plays it by distance (section 4); a MUSICANDSFX owner also gets the ambient distance rule of 3.2 |
| 4 | 104 | Duke voice: one at a time (3.5), off with the "Duke talk" option |
| 8 | 35 | refused with the parental lock |
| 16 | 7 | heard everywhere: distance 0 (full volume) wherever the source is; on a MUSICANDSFX sprite, the random-in-sector kind (4.3) |
| 128 | 4 | a 3D request plays it as a listener sound (3.1); the four Dukematch flag sounds 359-362 |

Bits 32 and 64 are not used `[data]`.

### 2.2 Files

`[data]`:

- 14 named files are not in the archive: B3ATK01, FAN, HLMEXHAL, HLMINHAL,
  HOVER, JACUZZI2, JOKE, TURRAT, TURRDY, TURRPN, TURRRG, TURRRM, VPISS2,
  YES (`.VOC`), 15 entries (23, 24, 45, 77, 80, 145-147, 152, 161, 162,
  176, 182, 322, 397). A request for an absent file plays nothing; the
  reference shows the message "Sound <file>(#<n>) not found." in the
  quote line `[static]`.
- The archive holds 331 VOC files, 6,952,749 bytes, 709.1 s; 6 are named by
  no entry (BLANK, DSCREM38, PAIN13, PAIN28, PIGWRN, PISSIN01).
- Of the 374 entries, 318 numbers are used by the script (149), the C code
  (137) or the maps (88: MUSICANDSFX lotags and hitags, mirror lotags, the
  exit sector's hitag); 56 are used by none of them.
- The loose `GAME.CON`, `DEFS.CON` and `USER.CON` are identical to the
  archive's copies; the sound numbers of `DEFS.CON` equal the reference's
  compiled-in names, except 3 names the C code does not know (GOAWAY,
  HORNSND, JOKE).

### 2.3 Sample formats

`[data]` unless marked:

| Property | Values |
|---|---|
| block types | 1 only: 115 files; 1 and 5 (text): 24; 1 and 2: 3; 9 only: 189. No repeat (6, 7), marker or silence blocks |
| rate (Hz) | 5,988: 31; 6,000: 1; 8,000: 164; 10,869: 1; 10,989: 27; 11,025: 100; 22,050: 6 |
| sample format | 8-bit unsigned mono: 328; 16-bit signed mono (block 9, codec 4): 3 (HEADRIP3, SHOTGUN7, WHISTLE) |
| data blocks | 53 files have more than one data block |
| empty | SNAKRM.VOC holds one block 9 with 0 bits per sample (4 bytes): a player skips it, so the file plays nothing `[static]` |
| longest | GRABBAG.VOC, 27.93 s |

SNAKRM's request does get a voice, which ends within the first tick of
output `[oracle voices]`.

A looping entry repeats its **first data block** from its first sample to
its end `[static]`. Of the 9 looping entries (170, 186, 187, 249, 279,
288, 322, 347, 382) only 347 (`TYPING.VOC`, 2 blocks) has more than one
block, and 347 is used nowhere; 322's file is absent `[data]`. So every
loop that can play repeats its whole sample.

## 3. Playing a sound

The rules below are the game's sound code (game side). They are given so
the engine side knows what the game asks of it (section 8). Sound need not
match the original sample for sample (D7, D17).

### 3.1 Kinds of request

`[static]`:

- **3D request** for sprite s (the script's `sound`, `soundonce`,
  `globalsound`, `mikesnd`; the C code's actor, player and sector sounds):
  the source is s's position, and s owns the voice (3.7). A few C places
  request at a position with a wall or sprite as owner (switches).
- **Listener request** (menus, cutscenes, end screens, level-exit sound,
  the random-in-sector ambients of 4.3): no source, centred, at the level
  of the loudest 3D voice (149 of 255 on both channels, 3.3), the entry's
  pitch, the entry's priority; a looping entry loops at that level.
- `globalsound n`: a 3D request owned by the view player's sprite, made
  only if the actor's player is the view player or the game is
  cooperative.
- `mikesnd`: the microphone actor's 3D request of the number in its
  sprite's yvel field, if not already making it.
- A 3D request of a flag-128 entry is a listener request.
- Refusals before anything is played (3D and listener): number >= 450,
  sound off, flag 8 with the parental lock, a Duke voice with "Duke talk"
  off, no voice free at the entry's priority (3.5). 3D only, in addition:
  4 voices of the number playing; the local player's menu up; the local
  player's level exit 1 to 78 ticks away; a Duke voice while another Duke
  voice plays (3D voices only), or a Duke voice of another player's sprite
  in a non-cooperative multiplayer game.

### 3.2 Distance

The listener is the view player: its position at the previous tick and
its angle plus look angle. While a security camera is viewed, the upkeep
of 3.7 (not the request) uses the camera sprite's position and angle
instead `[static]`.

With dx, dy, dz the listener minus the source, dz arithmetically shifted
right by 4, and a >= b >= c the absolute values sorted,
d = a - (a >> 4) + ((b + c) >> 2) + ((b + c) >> 3) (the game's integer
distance) `[static]`. Then, in order `[static]`:

1. MUSICANDSFX owner with lotag < 999, in a sector whose lotag's low byte
   is below 9, entry without flag 16: d = (d x 16,384) / (hitag + 1)
   (so the sprite's hitag is its "full range": d = 16,384 there).
2. d += the entry's volume field; then d = max(d, 0).
3. If d > 0, the owner is not a MUSICANDSFX sprite and the source cannot
   be seen from the listener (line of sight from 24 x 256 units above the
   listener's feet to 24 x 256 above the source): d += d >> 5.
4. Explosions (`RPG_EXPLODE` 9, `PIPEBOMB_EXPLODE` 14, `LASERTRIP_EXPLODE`
   17): d = min(d, 6,144). Every other request with d > 31,444 is refused
   unless the owner is a MUSICANDSFX sprite.
5. The view player's own sprite: d = 0, angle 0 (centred).
6. Flag 16: d = 0.
7. d = max(d, 6,720); the distance index is v = d >> 6 (105 at the
   loudest).

### 3.3 Direction and level

The pan position a = ((2048 + listener angle - bearing from the source to
the listener) mod 2048) >> 6, 0..31 `[static]`. The library maps (a, v) to
the two channels exactly as `sw-audio.md` 3.3 states (s = min(v, 255) >> 2,
L = floor(255 (63 - s) / 63); near channel L, far channel falling linearly
to 0 at a quarter turn) `[static]`. So the loudest 3D voice and every
listener voice are at L = 149 (s = 26), and a voice with v >= 252 (d >=
16,128) is silent although it plays: a non-ambient source is audible to
about 16,000 units and refused beyond 31,444 `[static]`.

A looping 3D voice starts with its left level at v and its right level at
0 (the library's level arguments receive the distance index) until the
upkeep (3.7) pans it at most 2 ticks later `[static]`. The port should
start it panned; the difference lasts at most 2 ticks.

The user's stereo flip swaps the channels `[static]`.

### 3.4 Pitch

`[static]`:

- A request's pitch p in cents: with low < high, low + r mod (high - low);
  with high < low, high + r mod (low - high); r from the C library
  generator (not simulation state). Equal: low.
- Underwater listener (the view player's sector lotag 2): explosions play
  1,024 cents lower; every other non-voice request plays at -768 cents.
- The library multiplies the rate by 2^(q/1200), q = p rounded down to a
  multiple of 4 (as `sw-audio.md` 3.4). Played pitches span -1,792 (an
  explosion underwater) to +2,048 cents.

A voice of n samples at r Hz started during a tick and played at pitch p
lasts T = ceil(30 n / (r x 2^(q/1200))) ticks of output: of the 277 table
entries with a fixed pitch and a playable file, 254 last exactly T, 15 one
tick more and 8 one tick less (the mixer works in 256-frame blocks)
`[oracle voices]`. The 14 entries whose file is absent get no voice
`[oracle voices]`.

### 3.5 Voices and priority

`[static]`:

- The voice count is a setup option; the reference build's default is 16,
  output 44,100 Hz stereo 16-bit `[oracle answers]`. With 16 voices and the
  tick clock, up to 8 (E1L1, E2L1), 10 (E3L1) and 15 (E1L5) voices played
  at once in the feedback runs `[oracle feedback]`.
- A request first asks whether a voice of the entry's priority can be had
  (a free voice, or a playing voice of lower or equal priority); if not it
  is refused. Playing then takes a free voice, or stops the playing voice
  of lowest priority (the oldest of equals) when its priority is not above
  the new one's.
- Per number: at most 4 voices of 3D requests at once; a looping entry at
  most 1. Listener requests are not counted against these.
- A 3D request of a number that already has a 3D voice, from a source that
  is not a MUSICANDSFX sprite, first stops that number's latest voice if
  the number's oldest voice belongs to the requesting sprite, or if 2 or
  more play, or if the requester is an enemy with no health left.
- One Duke voice (flag 4) at a time: a 3D Duke-voice request is refused
  while any 3D Duke voice plays.

### 3.6 Loops

A looping entry plays until stopped (first data block, 2.3). It is
stopped by a stop of its number (script `stopsound`, the C code's stops),
by the effector or sector that started it (4.2) and by a stop-all
`[static]`. A loop whose owner sprite is deleted keeps playing at its last
pan until stopped `[static]`; the sound layer should stop a sprite's loops
when the sprite is deleted (**Proposal**: the reference's dangling loops
are an artefact, and the upkeep reads the deleted sprite's stale slot).

### 3.7 Upkeep

Every second tick (the ticks the game's "every other time" counter makes
even), after the simulation, every 3D voice is re-panned from its owner
sprite's current position with the rules of 3.2 and 3.3; a non-explosion
voice whose distance exceeds 31,444 (and whose owner is not a MUSICANDSFX
sprite) is stopped (the number's latest voice) `[static]`. So every 3D
voice follows its owner; there is no doppler.

A stop-all stops every effect voice (not the music). The game stops all
effects `[static]`: on opening the menu (Escape) and on the function keys
that open a menu screen (save, load, help, quit and the like) or switch
sound off (F4); on pausing; at level start, on loading a saved game and
at the bonus screen; when a level-exit countdown reaches 130 ticks (4.6);
before and after the end-of-episode sequences (section 7).

## 4. MUSICANDSFX sprites and ambients

### 4.1 The sprite

A sprite of tile 5 becomes invisible and an effect actor at level start; in
a single-player game one with palette 1 is removed (none of the 41 maps has
one `[data]`) `[static]`. Its lotag and hitag select its kind `[static]`:

| Lotag | Kind | Sprites in the 41 maps `[data]` |
|---|---|---|
| 1..998, entry flag 2, sector lotag < 9, sector not closed (floor != ceiling) | ambient (4.2) | 526: 57 on looping entries, 469 on one-shot entries (468 in sectors with lotag < 3) |
| 1..998, entry flag 16 | random-in-sector (4.3) | 28 (entries 231, 232) |
| 1..998, other entries | operated (4.4) | 1,026 |
| 1,000..1,999 | reverb (4.5) | 68 |
| 0 | nothing | 3 |
| a number with no entry | nothing | 1 |

Ambient hitags (the range): up to 4,096: 261; 4,097-16,384: 257; above:
8 `[data]`. E1L5 has the most ambients, 104 (19 looping) `[data]`. 27
entries are used as ambients (84-89, 91, 95, 168, 171-173, 175, 178,
179, 184-187, 194, 220, 277, 279, 379, 382, 394, 395) `[data]`.

### 4.2 Ambient

Each tick, with the "ambience" option on, the actor compares its 3D
distance (3.2's integer distance, without the scaling) to the view player
with its hitag `[static]`:

- closer than hitag and off: it requests its lotag (a 3D request it owns)
  and turns on;
- at hitag or farther and on: it turns off and stops its own voice of its
  lotag.

In the reference, the request is skipped (the actor stays off and retries
next tick) when no voice of priority (entry priority - 1) can be had; when
the number of ambient voices playing equals the voice count, it first stops
the ambient of another on actor farther from the view player than itself,
or gives up for this tick. And when a one-shot voice owned by a
MUSICANDSFX sprite ends (or is stopped by a stop-all) and that sprite's
sector lotag is below 3, the actor is turned off, so it requests again on
its next tick while the listener is in range `[static]`. With R1 none of
this reaches the actor: it turns on once per approach and off once per
departure `[oracle feedback]` (the "option" mode).

The voice-end rule has a mix-up: the ending voice's sound number is looked
up, and the first owner in that number's list that is a MUSICANDSFX sprite
of lotag < 999 in a sector of lotag below 3 is turned off, which need not
be the sprite whose voice ended. Two ambients sharing a sound (E1L5 sprites
787 and 788, sound 173) therefore turn each other off when one leaves
range `[static]` `[oracle feedback]`.
The sound layer restarts the right voice (below) and has no mix-up.

Sound-layer rule (R2): an ambient that is on and whose voice ended or was
stopped (stop-all, stolen) is requested again by the sound layer at the
next tick if its sector's lotag is below 3; one-shot ambients therefore
repeat back to back while the listener is in range, as in the reference;
in sectors with lotag 3..8 (1 sprite `[data]`) a one-shot plays once per
approach. Looping ambients are restarted the same way after a stop-all
(the reference restarts them through the same path).

### 4.3 Random-in-sector

While the local player stands in the sprite's sector and the "ambience"
option is on, the actor plays, as a listener request, number lotag +
(g mod (hitag + 1)), where g is the game's per-tick copy of its generator,
then waits 1,040 + (g mod 1,040) ticks (35 to 69 s) `[static]`. The wait
counter counts down every tick while the option is on, wherever the
player is; it is actor state and depends on the ambience option and on
which player is local. With R1 the simulation counts with the option on
(as the oracle). **Proposal**: the port keeps the counter in the
simulation (it draws nothing; it reads the per-tick generator copy), tests
"a local player in the sector" against player 0 as the oracle's local
player, and the sound layer plays only for its own local players.

### 4.4 Operated (sector sounds)

When a sector is operated (doors, lifts, effector activations), the first
MUSICANDSFX sprite of lotag < 1,000 in it alternates `[static]`:

- off: requests its lotag (owner: the sprite that triggered the operation,
  or the MUSICANDSFX sprite), stops the hitag's sound if hitag differs, and
  turns on (except in sectors of lotag 22, which stay off);
- on: if hitag < 450, requests its hitag (if non-zero), stops its lotag's
  sound if the lotag entry loops or the hitag differs, and turns off.

An entry with flag 16 makes the sprite do nothing here. A split door
operating itself again when it stops skips its sector's sound once
`[static]`.

This on/off word does not depend on playback in the reference, except
through the one-shot reset of 4.2 when the sprite also qualifies as an
ambient's owner `[static]`; with R1 it follows the operations only.

### 4.5 Reverb

Within hitag (2D distance) of the view player the sprite sets the mixer's
reverb level to lotag - 1,000; leaving resets it to 0 `[static]`. The
actor's on/off word follows the distance only. Level start, loading and the
bonus screen reset the reverb to 0 `[static]`.

### 4.6 Level-exit and end-of-level sounds

A player entering a sector of lotag -2 starts a 208-tick exit countdown
with the sector's hitag as the exit sound; at 130 ticks left every effect
stops and the exit sound plays as a listener request `[static]`. One
sector in the 41 maps has lotag -2, with sound 198 (`PIG_CAPTURE_DUKE`)
`[data]`. The script's end-of-game countdowns (the bosses) set no exit
sound `[static]`.

### 4.7 Mirrors

12 mirror walls in 8 maps (E1L1, E1L2, E2L6, E2L7, E3L11, E4L1, E4L2,
E4L6) carry lotag 252 (`DUKE_LOOKINTOMIRROR`) `[data]`; class A (1) of
1.2.

## 5. Taunts (DUKE.RTS)

**File** `[data]`: "IWAD", 12 lumps, directory at offset 188,762, 16-byte
entries (offset, size, 8-byte name); 188,954 bytes, SHA-256
`3fbc1d9b221f2a69...`. Not in the archive (a loose file).

| Lump | Name | Content |
|---|---|---|
| 0 | REMOSTRT | empty marker |
| 1-10 | BCNTRL01, DIEFO002, HURTS000, LUCKY02, PAYBK003, SCUM01, UGLY01, WASTE003, YOUSUK01, DSCREM04 | VOC, 8-bit mono, 8,000 Hz, 12,005 to 32,919 samples (1.50 to 4.11 s) |
| 11 | REMOSTOP | empty marker |

**Use** `[static]`:

- Alt + F1..F10 plays lump 1..10, if sound and "Duke talk" are on, the
  parental lock is off, the file has lumps, and no taunt was started in
  the last 7 ticks (a counter set to 7, counted down once per tick).
- The sender plays it at once and, in a multiplayer game, sends a taunt
  message with the number to the other players; a receiver plays it unless
  its sound is off or its parental lock is on (the 7-tick counter is also
  set, but not tested on receipt).
- Played as a listener sound at level 255 (louder than every table voice,
  which tops out at 149: 3.3), centred, pitch 0, priority 255.
- Shift + F1..F10 sends the user's text macro instead (no sound).
- The cook must add lumps 1-10 to the sample directory (section 8, N8).

## 6. Music

### 6.1 The table

The script's `music` lines (`USER.CON`) give the songs `[data]`:

| Line | Songs |
|---|---|
| `music 0` | 0: GRABBAG.MID (title), 1: BRIEFING.MID (episode 4 intro) |
| `music 1` (episode 1, levels 1-11) | STALKER, DETHTOLL, STREETS, WATRWLD1, SNAKE1, THECALL, AHGEEZ, DETHTOLL, STREETS, WATRWLD1, SNAKE1 |
| `music 2` | FUTURMIL, STORM, GUTWRNCH, ROBOCREP, STALAG, PIZZED, ALIENZ, XPLASMA, ALFREDH, GLOOMY, INTENTS |
| `music 3` | INHIDING, FATCMDR, NAMES, SUBWAY, INVADER, GOTHAM, 233C, LORDOFLA, URBAN, SPOOK, WHOMP |
| `music 4` | MISSIMP, PREPD, BAKEDGDS, CF, LEMCHILL, POB, WAREHAUS, LAYERS, FLOGHORN, DEPART, RESTRICT |

46 slots name all 42 MIDI files of the archive, none missing `[data]`. The
level slot is 11 x episode + level (episode and level from 0) `[static]`;
`USER.CON` warns that a song over 72,000 bytes does not play (none is:
largest POB.MID, 68,585 B) `[data]`.

### 6.2 Events

A **start** stops the playing song and starts the named one from its
beginning, looping (6.3); there is no "keep" and no fade `[static]`:

| Event | Music |
|---|---|
| Program start | stop; LOGO.ANM (section 7) without music; then `music 0` song 0 (GRABBAG) starts and plays through the title, the menus and demo playback |
| New game, next level, restart after death, a level entered from the menu (single or multiplayer) | stop, then the level slot's song |
| Demo playback (title and menu demos) | no change |
| Episode 4 from its first level, single player, parental lock off | BRIEFING starts before the three intro cutscenes; effects stop after them; then the level slot's song |
| Saved game loaded | stop; the loaded level's song |
| Pause / unpause | the song pauses and resumes; effects stop at the pause |
| Menu opened in play | effects stop; music goes on |
| Music option off / on (fewer than 2 players) | pause / start of the slot's song (in play, not in a demo) or of GRABBAG (otherwise) |
| Level end (bonus screen) | effects stop; after the episode-end sequence if any (section 7), the song stops; the statistics screen plays `BONUSMUSIC` (249, `BONUS.VOC`, a looping effect, 12.47 s `[data]`) as a listener loop, only if music is on; the next level's start stops it with the other effects |
| Episode 1 end | the level's song keeps playing through the boss picture sequence; then it stops |
| Episodes 2-4 end | the song stops before the cutscenes (section 7) |
| F5 | shows the playing song's name; Shift + F5 while that message shows starts the next of the 44 level slots (wrapping) |

`[static]`. Volumes: music 0..255 (default 200), set in steps of 4 by the
menu; effects 0..255 (default 220) `[static]`. During a cutscene the
music goes on unless the sequence stopped it.

### 6.3 What a General MIDI player of the reference plays

The reference plays the songs through a sequencer that obeys Apogee's
EMIDI controllers with the General MIDI "personality" (device 0) and an
identity patch map `[static]`. Per track:

- **Track selection** (controllers 110, 111, scanned through the whole
  track in order before playing; the track starts included): 110 with
  value 0 (General MIDI) or 127 (all devices) includes it; 110 with
  another value excludes it if it is the track's first 110; 111 with value
  0 or 127 excludes it. The state after the scan decides.
- **Program and volume replacement**: a track that contains controller 112
  ignores its program changes and takes 112's value as the program; one
  that contains 113 ignores controller 7 and takes 113's value as the
  channel volume.
- **Loops**: controller 116 (track) or 118 (song, every track at once)
  marks a loop start with a count (0 = forever); 117 or 119 with value 127
  jumps back to it while the count lasts. A song whose tracks have all
  ended starts again from its beginning (every song is started looping).
  In the tracks a General MIDI player plays, the songs use controller 110
  282 times, 111 552, 112 once, 116 279, 117 280, 118 16 and 119 16; 113,
  114 and 115 (contexts) do not occur `[data]`.

`[data]` (`audio.py`, all 42 songs):

- Format 1; 120 ticks per quarter (16 songs) or 144 (26); 6 to 23 tracks.
- Every song uses EMIDI controllers. 24 songs carry tracks for other
  devices: 137 tracks are excluded for General MIDI.
- Loops: 16 songs loop the whole song from a point (118/119), 25 loop
  every playing track from a common point (116/117), BRIEFING has no loop
  (it restarts from its beginning); 41 songs loop forever from their loop
  point. 233C.MID first plays a counted loop (27.08-213.75 s, 3 repeats)
  and then loops 213.75-400.41 s forever. In GLOOMY and POB one note track
  has no loop and falls silent after the first pass.
- 16 songs send a Roland GS reset; bank selects (controller 0) use values
  0, 4, 8, 15, 27, 28.
- 72 distinct melodic programs; channel 10 (drums) in 40 songs, with kits
  (program changes on channel 10) 0, 1, 8, 16, 48 and 45 distinct drum
  notes, 31 to 85.
- Most notes sounding at once in a song: 5 to 17 (MISSIMP); 34 songs reach
  8 to 15.
- Files 1,254,176 bytes; timelines (to the last event, without repeats)
  158.7 minutes in total, 48.5 s (BRIEFING) to 400.41 s (233C).

| Song | Bytes | Timeline s | Loop | from s | Tracks played / excluded | Channels | Programs | Drum notes | Peak notes |
|---|---:|---:|---|---:|---|---:|---:|---:|---:|
| 233C | 53,029 | 400.41 | tracks | 213.75 | 12 / 6 | 9 | 8 | 8 | 11 |
| AHGEEZ | 41,665 | 101.66 | tracks | 11.00 | 14 / 7 | 10 | 9 | 9 | 13 |
| ALFREDH | 7,488 | 182.72 | tracks | 22.73 | 10 / 6 | 9 | 8 | 1 | 9 |
| ALIENZ | 61,838 | 194.00 | song | 0.24 | 9 / 0 | 7 | 4 | 9 | 8 |
| BAKEDGDS | 15,857 | 128.99 | tracks | 1.00 | 12 / 5 | 9 | 8 | 7 | 13 |
| BRIEFING | 8,902 | 48.50 | whole file | 0 | 12 / 5 | 10 | 8 | 2 | 12 |
| CF | 30,304 | 184.50 | tracks | 8.50 | 11 / 3 | 8 | 6 | 5 | 10 |
| DEPART | 39,640 | 198.67 | tracks | 0.31 | 13 / 6 | 9 | 7 | 10 | 14 |
| DETHTOLL | 7,185 | 240.59 | song | 0.60 | 12 / 0 | 11 | 6 | 8 | 6 |
| FATCMDR | 16,530 | 253.33 | song | 8.97 | 7 / 0 | 5 | 3 | 10 | 6 |
| FLOGHORN | 4,351 | 192.50 | tracks | 0.50 | 9 / 5 | 8 | 7 | 1 | 5 |
| FUTURMIL | 49,106 | 200.50 | tracks | 0.50 | 14 / 0 | 10 | 5 | 4 | 13 |
| GLOOMY | 12,341 | 152.50 | tracks | 0.50 | 11 / 12 | 10 | 7 | 1 | 11 |
| GOTHAM | 43,002 | 157.50 | tracks | 0.58 | 11 / 6 | 8 | 5 | 9 | 11 |
| GRABBAG | 14,287 | 62.09 | tracks | 0.70 | 13 / 0 | 9 | 5 | 11 | 15 |
| GUTWRNCH | 45,372 | 230.64 | song | 19.44 | 9 / 0 | 8 | 5 | 3 | 10 |
| INHIDING | 49,695 | 244.90 | song | 9.27 | 11 / 0 | 10 | 13 | 8 | 12 |
| INTENTS | 14,523 | 164.36 | tracks | 0.70 | 8 / 6 | 7 | 6 | 0 | 9 |
| INVADER | 17,106 | 288.24 | song | 29.04 | 17 / 0 | 6 | 4 | 10 | 11 |
| LAYERS | 12,412 | 211.80 | tracks | 10.20 | 9 / 6 | 8 | 8 | 0 | 8 |
| LEMCHILL | 34,541 | 211.36 | tracks | 7.73 | 13 / 6 | 9 | 8 | 8 | 11 |
| LORDOFLA | 39,852 | 377.99 | song | 7.71 | 9 / 0 | 7 | 8 | 15 | 12 |
| MISSIMP | 61,627 | 178.04 | tracks | 63.91 | 15 / 7 | 9 | 8 | 24 | 17 |
| NAMES | 34,022 | 333.24 | song | 9.24 | 11 / 0 | 8 | 6 | 11 | 10 |
| PIZZED | 16,759 | 309.74 | song | 3.74 | 7 / 0 | 5 | 3 | 14 | 6 |
| POB | 68,585 | 280.41 | tracks | 93.75 | 15 / 6 | 10 | 10 | 18 | 12 |
| PREPD | 17,969 | 216.50 | tracks | 8.50 | 9 / 4 | 6 | 5 | 4 | 8 |
| RESTRICT | 20,825 | 170.62 | tracks | 0.62 | 13 / 7 | 10 | 8 | 3 | 12 |
| ROBOCREP | 12,089 | 144.99 | tracks | 25.00 | 11 / 3 | 10 | 10 | 6 | 13 |
| SNAKE1 | 36,088 | 352.50 | song | 16.50 | 9 / 0 | 7 | 6 | 14 | 9 |
| SPOOK | 12,722 | 250.19 | song | 19.80 | 11 / 0 | 10 | 5 | 3 | 9 |
| STALAG | 34,931 | 184.50 | tracks | 8.50 | 11 / 4 | 7 | 5 | 6 | 12 |
| STALKER | 34,703 | 163.39 | tracks | 17.68 | 16 / 3 | 10 | 8 | 15 | 16 |
| STORM | 39,566 | 313.83 | song | 6.63 | 12 / 0 | 10 | 9 | 6 | 14 |
| STREETS | 52,051 | 358.00 | song | 0.50 | 9 / 0 | 7 | 11 | 13 | 11 |
| SUBWAY | 14,818 | 393.09 | song | 3.27 | 6 / 0 | 4 | 3 | 12 | 7 |
| THECALL | 16,764 | 375.00 | song | 10.20 | 9 / 0 | 7 | 5 | 6 | 9 |
| URBAN | 29,838 | 160.47 | tracks | 0.48 | 10 / 4 | 8 | 7 | 3 | 10 |
| WAREHAUS | 62,150 | 188.86 | tracks | 0.68 | 15 / 8 | 9 | 5 | 15 | 12 |
| WATRWLD1 | 25,371 | 352.40 | song | 6.80 | 9 / 0 | 7 | 3 | 8 | 11 |
| WHOMP | 15,369 | 219.45 | tracks | 9.62 | 9 / 7 | 8 | 6 | 1 | 6 |
| XPLASMA | 28,903 | 146.25 | tracks | 9.11 | 11 / 5 | 10 | 5 | 1 | 11 |

All `[data]`, for the General MIDI selection above. "Peak notes" counts
note-ons not yet ended (no release tails): a lower bound of the synth's
voices for the song. The archive also holds `D3DTIMBR.TMB` (3,328 bytes
`[data]`), the timbre bank of the reference's FM synthesiser path, which a
General MIDI player does not use `[static]`.

## 7. Cutscenes and end-screen cues

### 7.1 When

| ANM | Plays | `[static]` |
|---|---|---|
| LOGO | program start, unless a key is waiting | then the title song (6.2) |
| VOL41A, VOL42A, VOL43A | new game at episode 4 level 1, single player, parental lock off | in that order, with BRIEFING playing |
| CINEOV2 | end of episode 2, parental lock off | then `PIPEBOMB_EXPLODE` (14) and the episode picture |
| CINEOV3 | end of episode 3, parental lock off | then 200 clock units of hold, effects stop |
| RADLOGO | end of episode 3, always | then, parental lock off and no key waiting, the voice lines 289-293 (`ENDSEQVOL3SND5`..`9`) one after another, each started when the previous has ended, a key ending the chain; then up to 120 clock units or a key |
| VOL4E1, VOL4E2, VOL4E3 | end of episode 4, parental lock off | then effects stop and `ENDSEQVOL3SND4` (288, `GRABBAG.VOC`, a 27.93 s loop `[data]`) plays on the thanks screen |
| DUKETEAM | end of episode 4, after the thanks screen | effects stop after it |

### 7.2 Timing and cues

All `[static]` for the rules, `[data]` for the frame counts. Every file is
320 x 200; with R records (the file's record count, which includes the
loop delta), the player shows F = R - 1 frames. Frame k (0-based, B64V
order) is shown at t_k = 10 + k x h clock units from the start, where h is
the animation's hold; its cue (if any) starts at t_k, just after the frame
is drawn. The animation ends right after the last frame is drawn and cued,
at 10 + (F - 1) h: there is no final hold (what follows is the caller's).
The rate stored in a file is not used.

| ANM | R | F | h | Frames/s | Ends at | Cues, k: number (name) |
|---|---:|---:|---:|---:|---:|---|
| LOGO | 65 | 64 | 9 | 13.33 | 577 (4.81 s) | 0: 244 (`FLY_BY`); 18: 14 (`PIPEBOMB_EXPLODE`) |
| CINEOV2 | 158 | 157 | 18 | 6.67 | 2,818 (23.48 s) | 0: 91 (`WIND_AMBIENCE`); 25: 295; 35: 296; 53: 158 (`THUD`); 61: 297; 74: 298; 80: 299; 114: 300; 123: 301 (295-301 `ENDSEQVOL2SND1`..`7`) |
| CINEOV3 | 181 | 180 | 10 | 12 | 1,800 (15.00 s) | 0: 308 (`WIND_REPEAT`); 97: 38 (`DUKE_GRUNT`); 101: 158 (`THUD`) and 69 (`SQUISHED`); 123: 30 (`ENDSEQVOL3SND3`); 133: 29 (`ENDSEQVOL3SND2`); 157: 14 (`PIPEBOMB_EXPLODE`) |
| RADLOGO | 2 | 1 | 10 | 12 | 10 | 0: 308 (`WIND_REPEAT`; it uses episode 3's cue list) |
| DUKETEAM | 2 | 1 | 10 | 12 | 10 | none |
| VOL41A | 47 | 46 | 14 | 8.57 | 640 (5.33 s) | 0: 363 (`INTRO4_1`); 6: 365 (`INTRO4_3`); 11: 364 (`INTRO4_2`); 25: 366 (`INTRO4_4`) |
| VOL42A | 42 | 41 | 18 | 6.67 | 730 (6.08 s) | 0: 392 (`INTRO4_B`); 11: 21 (`SHORT_CIRCUIT`); 17: 367 (`INTRO4_5`); 33: 21 |
| VOL43A | 42 | 41 | 10 | 12 | 410 (3.42 s) | 9: 368 (`INTRO4_6`) |
| VOL4E1 | 47 | 46 | 10 | 12 | 460 (3.83 s) | 2: 48 (`DUKE_UNDERWATER`); 34: 384 (`VOL4ENDSND1`) |
| VOL4E2 | 51 | 50 | 14 | 8.57 | 696 (5.80 s) | 10: 48; 19: 384; 38: 385 (`VOL4ENDSND2`); 49: every effect stops |
| VOL4E3 | 81 | 80 | 10 | 12 | 800 (6.67 s) | 0: 370 (`BOSS4_DEADSPEECH`); 39: 384 and 48; 49: 393 (`BIGBANG`) |

Cues are listener requests (3.1). The cue tables are keyed by the
episode for CINEOV2, CINEOV3 and RADLOGO (they play with the
episode-end player, whose cues are chosen by the current episode)
`[static]`; the table above is what each actually plays. `WIND_AMBIENCE`
and `WIND_REPEAT` are one-shot entries (flag 2, `WIND54.VOC`, 3.96 s
`[data]`), so they do not loop here.

Skip: any key or mouse button ends an animation at once (the rest of its
frames and cues are not played); cue voices are not stopped by a skip or
the end. The keyboard queue is flushed before LOGO, CINEOV2, CINEOV3,
RADLOGO, DUKETEAM, VOL41A and VOL4E1, not before VOL42A, VOL43A, VOL4E2 and
VOL4E3 (so one key press can skip a chain) `[static]`. Picture, palette and
the cart's skip buttons: `duke-ui.md`.

### 7.3 End screens and title cues

`[static]`, times in clock units from the screen's start. These belong to
the shared front end's screens (`AGENTS.md`); they are listed so the pack's
UI section can carry the sounds:

| Screen | Cues |
|---|---|
| Title (after the 3D Realms picture) | > 120: 14 (`PIPEBOMB_EXPLODE`); > 220: 14; Atomic only: >= 280: 244 (`FLY_BY`), >= 395: 14 |
| Episode 1 end (boss picture) | the first frame with (t mod 120) in 31..60 while t < 450: 230 (`BOSSTALKTODUKE`); after it, the first frame with t in 391..779 and (t mod 390) in 261..290: 109 (`SHOTGUN_FIRE`) and 69 (`SQUISHED`); after that, the first frame with t >= 750: 56 (`DUKETALKTOBOSS`) |
| Statistics (single player) | start: 249 (`BONUSMUSIC`, music on only); t > 240: 14; t > 360: 244 (`FLY_BY`); t > 420: 14; t > 600: 14; then, at the next t with (t >> 4) mod 15 = 0: 169 (`SHOTGUN_COCK`) and one of 195, 196, 197, 199 (`BONUS_SPEECH1`..`4`) chosen with the C library generator |
| Multiplayer totals | start: 249 (music on only) |
| Skill chosen in the menu | 1: 227 (`JIBBED_ACTOR6`), 2: 195 (`BONUS_SPEECH1`), 3: 107 (`DUKE_GETWEAPON2`), 4: 226 (`JIBBED_ACTOR5`); the new game waits until that voice has ended |
| Menu | cursor up/down and slider steps: 0 (`KICK_HIT`); select: 2 (`PISTOL_BODYHIT`); back/close: 243 (`EXITMENUSOUND`); opening the menu in play plays the next of 17 effects in a fixed cycle |

## 8. What the engine must offer (clean side)

### 8.1 What exists (`include/b64/snd.h`)

The Shadow Warrior path (`sw-audio.md` 8): the name-keyed sample directory
SNDN, `eng_snd_voice_play` with left/right levels, a 16.16 pitch, a
0..255 priority and whole-sample loops, per-voice levels, pitch, stop and
"still playing", the voice counts, CD-track music with loop/restart/pause,
and the B64V cutscene player with per-frame holds and a per-frame cue
callback.

### 8.2 What Duke needs in addition

| # | Need | Why |
|---|---|---|
| N1 | SNDN for Duke's samples: the 325 VOC files the table names and the archive holds, looked up by name; the cook decodes 8-bit and 16-bit VOCs (3 files are 16-bit, block 9 codec 4), joins a file's data blocks, and gives `SNAKRM.VOC` (no playable data) no sample | 2.2, 2.3 |
| N2 | Nothing new for effects: the game computes distance, pan, pitch and priority itself (3.2-3.5) and plays with `eng_snd_voice_play`; level 149 is its loudest table voice and 255 the taunts' level | section 3 |
| N3 | The voice rule of `n64-snd.md` 5.1 is the reference's (3.5). The voice count stays an engine choice; the reference's default is 16 | 3.5 |
| N4 | MIDI music (D31): play a song of the pack by number from its beginning, looping; obey the EMIDI rules of 6.3 (or the cook resolves track selection and program/volume replacement and keeps only the loop markers); stop; pause and resume; music volume | section 6 |
| N5 | A General MIDI bank covering the 72 melodic programs and the 45 drum notes of 6.3, drum kits 0, 1, 8, 16, 48 (or a fallback to kit 0), and bank selects 0-28 falling back to bank 0 | 6.3 |
| N6 | A synth polyphony of at least 17 notes for the music (6.3's peak, before release tails), beside the effect voices; the budget is measured on ares (D31) | 6.3 |
| N7 | Mixer reverb (4.5): **Proposal**: not provided; the 68 reverb sprites set nothing on the cart | 4.5 |
| N8 | The 10 taunt lumps in the sample directory under names that cannot collide with file names (as Shadow Warrior's `RTS01`..`RTS10`) | section 5 |
| N9 | B64V rows for the 11 ANMs in the order of 7.2 (the game's animation numbers 0-10: LOGO, CINEOV2, CINEOV3, RADLOGO, DUKETEAM, VOL41A, VOL42A, VOL43A, VOL4E1, VOL4E2, VOL4E3 — **Proposal**), each with F = R - 1 frames. With `eng_cut_start` frame 0 shows at once, so the front end keeps the screen black for 10 clock units, then starts the row with hold[k] = h for k < F - 1 and hold[F - 1] = 0: frame k then shows 10 + k h after the request and the animation ends as frame F - 1 shows, as in the reference (a zero hold must be accepted for the last frame) | 7.2 |
| N10 | Looping listener effects that act as music (`BONUSMUSIC` 12.47 s, `ENDSEQVOL3SND4` 27.93 s) are ordinary looping voices | 6.2, 7.1 |

No sound state is returned to the simulation (R1). The engine's own 3D,
ambient sources and listener calls are not used by Duke.

## 9. Fixtures

`$B64_WORK/fixtures/duke/audio/`: `audio-data.json`, `audio-answers.json`,
`audio-feedback.json`, `audio-ambient.json`, `audio-mirror.json`,
`audio-voices.json`, `voices.txt` (per entry: file, rate, samples, pitch,
measured ticks, T of 3.4); manifest `fixtures/duke/manifest/audio.json`
(oracle builds and patch hashes, data hashes, every file's size and
SHA-256). Reproduce with `test/oracle/duke/audio.py all` (about 2 minutes)
on an oracle built with patches 0001-0004 and the layer
`test/oracle/patches/duke/0020-duke-oracle-audio.patch` (it adds only
`src/oracle_audio.c`; its job commands `sound`, `soundlog`, `soundwatch`,
`soundstate`, `teleport` and `voiceprobe` are described at the top of that
file); `B64_DUKE_AUDIO_ORACLE` and `B64_DUKE_AUDIO_BASE` name the builds in
the vault. The fixtures come from patches 0001-0004 as of the oracle branch
commit 3968d53 plus this layer (binary SHA-256 `06754a81...`, layer
`de132891...`; both in the manifest); the builds of 20fe56b gave the same
fixture bytes. Two complete runs gave the same bytes. The `[oracle wall]`
numbers of 1.3 come from the 20fe56b build and earlier. Without a `sound`
command
the layer changes nothing: a 900-tick E1L5 job gives the same state hashes
with and without it `[oracle answers]`. `audio.py wall` repeats the
feedback and ambient jobs with SDL's real-time output and keeps its results
in scratch only.

Not captured (the oracle cannot reach them; they stay `[static]`):

| What | Why |
|---|---|
| Levels and panning (3.2, 3.3) | the library's per-voice levels are internal to it; a later layer could read them from the mixed output |
| Music events (6.2) | the oracle has no music device and never passes through the menus, the bonus screens or the episode ends |
| Cutscene timing and cues (7.2, 7.3) | the animation player waits on the real-time clock, which the headless oracle freezes |
| Taunts (5) | keyboard and network paths outside the job interface |

## 10. Not settled

- **Mirror use for the view player only** (1.2 A (1)): the reference tests
  "the player is the view player", which differs per machine in online
  play; whether the port's simulation keeps that test (and so ends a
  remote player's use at the mirror only on that player's own machine) is
  for `duke-sim.md` / the online protocol.
- **The ambience option inside the simulation** (4.2, 4.3): the
  reference's ambient actors and random-in-sector counters depend on the
  local option; R1 fixes it at on. A user's "ambience off" then only mutes
  in the sound layer.
- **Front-end sounds** (7.3): the menu's cycled "open menu" effect and the
  skill voice wait are game behaviour of the reference; whether the shared
  front end offers them as generic, data-driven features (`AGENTS.md`) is
  `duke-ui.md`'s decision.
- **Reverb** (N7) is a proposal.
- **Song-change key** (Shift + F5) on the cart: no button is proposed.
