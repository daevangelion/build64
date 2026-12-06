# Duke Nukem 3D oracle fixtures

The fixtures the Duke Nukem 3D oracle (D30) produces, for the game side
(`game/duke`) and the clean side. Written by the dirty side's oracle owner
from the oracle's own documentation and measurements. Layouts shared with
Blood and Shadow Warrior are given by reference to
`docs/specs/oracle-fixtures.md` (OF below) and
`docs/specs/sw-oracle-fixtures.md` (SWF below). Names of player fields,
globals and game tables (sections 5 to 7) are this document's own; Build
API names are used as OF uses them. Every fact here is [oracle] unless
tagged otherwise; `[oracle <set>]` names the set it was measured in.

## 1. Settings a port mirrors

| Setting | Value |
|---|---|
| tick rate | 30 ticks per second |
| simulation step | one game tick per tick, fed one input packet per player (section 3); the host clock is never read |
| `totalclock` | 4 x ticks done since the last map start, restart (section 1.1) or load in `game` mode (section 9), set before and after every tick. The game's own tick clock (global 3, section 6) adds 4 in every tick and is set to 0 by map start and by a load |
| skill | 2 (Let's Rock) alone; 0 in multiplayer (the game's fake-multiplayer start) |
| player options | auto-aim on, mouse aiming off, weapon switching mode 3 (switch to a new weapon and away from an empty one), auto-run off, for every player |
| sound and messages | effects and music off (no devices); on-screen messages off. With messages off, the game's save leaves the player records alone |
| sprite pool | 4,096 slots (the original game's limit). Free slots are handed out lowest index first and reused last freed first (SWF 1) |
| `char` | plain `char` is unsigned, as in the Blood and Shadow Warrior oracles |
| multiplayer | one process, the players inserted as the game's own fake multiplayer does: game mode 0 (dukematch), monsters off, monsters, items and inventory respawn, spawn markers on, friendly fire on. No network code runs |
| level exits | counted and undone: the game mode and the level numbers are put back, the run stays on its map |
| single-player death | `restart 1` (set `long`): pressing open while dead restarts the map as the game's main loop does (the map is entered again; the clock starts again). Otherwise counted, and the player stays dead |
| episode 4 start | its three cut scenes are not played (they wait on the clock and change no game state) `[static]` |
| C library generator | seeded with 1 just before the map loads. Feeds only sound choices, the drawn weapon's jitter and the computer players `[static]`; no set uses them, so it is not simulation state and is not exported |
| game generator | `krand` (`randomseed`, the engine's: state' = state x 27584621 + 1 mod 2^32, result = state' >> 16) is the simulation's generator `[oracle api/*/krand]`. Map start sets it to 17 `[static]` and then draws from it while it spawns the map; the value at tick 0 and the number of draws after 17 are in every manifest (section 2) |
| renderer | the classic 8-bit software renderer; the OpenGL renderers and map hacks are compiled out |

The map-start values a port must reach are measured per map in the sweep
(section 10): sector, wall and live-sprite counts, the highest live index,
the head of the free list and the generator at tick 0. A port that spawns
in a different order or draws the generator a different number of times
fails at record 0.

### 1.1 Things the oracle never does

- **No frame is drawn between ticks.** The game's drawing code changes game
  state: the viewscreen camera counts drawn frames in its sprite's first
  game counter and may change that sprite's owner, the view brightness in the
  player record is moved towards the map's, and drawn sprites update a
  shadow counter in their game record `[static]`. The traces hold none of
  that (the counter the drawing changes is left out of the sprite block,
  section 7; the view brightness is not a player field). The one frame the
  game draws inside its own map start is drawn, as the game does.
- Pictures (section 8) are therefore drawn in jobs of their own.

## 2. Tree

`$B64_WORK/fixtures/duke/`:

| Kind | Path | Content |
|---|---|---|
| manifests | `manifest/<set>.json` | oracle build (commit, submodules, patch hashes, flags, compiler, binary SHA-256), data hashes, settings, map, and per capture: input files, map-start state (section 10 values plus the generator at tick 0 and its draws after 17), end state, peaks, files with sizes and SHA-256 |
| map starts | `manifest/mapstart.json` | the sweep of section 10 |
| packets | `input/<set>-p<n>.txt` | player n's input packets, tick by tick: **the replay input** (section 3) |
| snapshots | `snap/<set>/play-t<tick>.snap` | sections 7.2; ticks 0, 300, 600 (`long`: every 1,000 ticks, 0 to 10,000) |
| trace | `trace/<set>/play.trace` | every tick (section 4); not for `long` |
| hashes | `trace/<set>/play.hashes` | text, one line per record: `tick statehash worldhash gamehash`, 16 lower-case hex digits each (section 4.2) |
| probes | `api/<set>/t0.<function>.probe` | 20,000 recorded engine calls per function at tick 0 (section 11) |
| pictures | `pose/<set>/<name>.png`, `.pose` | section 8 |
| saves | `saveload/<set>/...` | section 9 |

Sets:

| Set | Map | Players | Ticks (records) | Sectors / walls / live sprites at tick 0 | Generator at tick 0 (draws after 17) | Free-list head / highest live index at tick 0 | Peak live / highest live index | End | Last state hash |
|---|---|---:|---:|---|---|---|---|---|---|
| `e1l1` | E1L1 (`E1L1.map`) | 1 | 601 (602) | 325 / 1975 / 632 | -351041543 (24) | 34 / 643 | 638 / 643 | p0 health 87 | `7dc5a71f7d2d0fd6` |
| `e1l2` | E1L2 (`E1L2.map`) | 1 | 601 (602) | 278 / 1759 / 810 | -456977207 (72) | 29 / 833 | 818 / 842 | p0 health 34 | `05dde6ba4ca48149` |
| `e2l1` | E2L1 (`E2L1.map`) | 1 | 601 (602) | 357 / 2397 / 382 | 468938558 (1) | 7 / 451 | 382 / 451 | p0 health 56 | `89b2e25d4664adb0` |
| `dm` | E2L11 (`E2L11.map`) | 2 | 601 (602) | 196 / 952 / 154 | 17 (0) | 116 / 208 | 192 / 208 | p0 health 100; p1 health 100. p1 killed itself with weapon 7 at tick 247 (suicides 1 from tick 248) and respawned at tick 273 | `62ca7e7886a028f5` |
| `long` | E1L1 (`E1L1.map`) | 1 | 10000 (10001) | 325 / 1975 / 632 | -351041543 (24) | 34 / 643 | 665 / 676 | p0 health 60; died and restarted twice (first restart at tick 5752) | `a41bf69dab669871` |

The packets were made by the oracle's scripted player (section 3.1) and
frozen. Checks made by every capture: a second run fed only the packets,
without snapshots, gives a byte-identical trace (`long`: hash lines); the
packets the game consumed equal the input files; every 50th record's state
hash (and the last) is recomputed from the trace's own contents; the hash
lines equal the trace's; the snapshots agree with trace records 0, 300 and
600 (tick, live count, generator, every sector, wall and live sprite
block), and all their sprite lists walk. `capture.py verify` makes two
fresh captures of every set and compares them, and the fixture tree, file
by file; `capture.py check` re-reads every file the manifests name,
recomputes every record's state hash and must reject a trace with one byte
flipped.

## 3. Input packets (`input/*.txt`)

Text; `#` starts a comment. Each line is `count fvel svel avel horz bits`
and applies for `count` ticks. This is the game's own per-tick input
packet, put into the player's input queue once per tick, before the tick:

| Field | Type | Meaning |
|---|---|---|
| `fvel`, `svel` | i16 | momentum along world x and world y (not forward and strafe: the game turns the controls into world axes with the player's angle before the packet is made, plus the push of a conveyor the player stood on) |
| `avel` | i8 | turn |
| `horz` | i8 | pitch change |
| `bits` | u32, written unsigned decimal | buttons: 0 jump, 1 crouch, 2 fire, 3 aim up, 4 aim down, 5 run, 6 look left, 7 look right, 8-11 weapon key (1-10; 11 previous, 12 next), 12 steroids, 13 look up, 14 look down, 15 night vision, 16 medkit, 18 centre view, 19 holster, 20 inventory left, 22 quick kick, 23 aim mode, 24 holoduke, 25 jetpack, 27 inventory right, 28 turn around, 29 open, 30 use inventory `[static]`. Bits 17 (multiplayer save/load), 21 (pause), 26 (quit) and 31 (escape) never occur |

A port replays a set by queueing these packets, one per player per tick,
with the settings of section 1. Ticks past the end of a file get all-zero
packets (none of the sets runs past its files).

### 3.1 How the packets were made

The oracle's scripted player reads the game state each tick: it runs
forward (run bit with full speed), turns away for a few ticks when it has
moved less than 384 units in 12 ticks, fires in bursts, presses open about
one tick in 14, changes weapons, jumps, crouches, strafes, quick-kicks and
looks up or down now and then, presses open while dead and, in
multiplayer, turns towards and fires at a visible opponent or heads for the
nearest one. Its own generator never touches the game's. It is a way of
making input only: a port replays the packet files.

## 4. State trace (`.trace`)

Little-endian, no padding. Version 3: SWF 4 with a globals block, a
120-byte sprite block, whole sector and wall records in the change lists
and a third hash.

Header, 36 bytes: `B64T`, i32 version **3**, i32 `numsectors`, i32
`numwalls`, i32 NP = 72 x players, i32 sprite block size 120, i32 R =
records (ticks + 1), i32 NI = 5 x players, i32 NG = 16.

Record k (record 0 is the state at map start; the sprite, sector and wall
parts list only what changed since the previous record, and record 0 lists
everything):

| Part | Type | Content |
|---|---|---|
| tick | i32 | k |
| input | NI x i32 | per player the packet consumed in tick k: `fvel`, `svel`, `avel`, `horz`, `bits` (bits as the i32 bit pattern; zero in record 0) |
| players | NP x i32 | 72 fields per player (section 5) |
| globals | NG x i32 | section 6 |
| live | i32 | L = live sprites (`statnum` < 1024) |
| changed | i32 C, then C x 120 bytes | new or changed sprite blocks (section 7) in ascending index |
| removed | i32 D, then D x i32 | indices no longer live, ascending |
| sectors | i32 S, then S x 44 bytes | i32 index, the 40-byte sector record (OF 5) |
| walls | i32 W, then W x 36 bytes | i32 index, the 32-byte wall record (OF 5) |
| hashes | 3 x u64 | state, world, game (section 4.2) |

Sector (40 bytes), wall (32 bytes) and sprite (44 bytes) records are OF 5's,
with `filler` where Blood has its fog and blend bytes.

### 4.1 When a record is taken

Record 0: after the map start (the game's own start, then its one drawn
frame), before the first tick. Record k > 0: after tick k, after the
oracle has undone a level exit or carried out a restart (section 1), with
`totalclock` pinned. The packets of tick k are queued before the tick and
appear in record k.

### 4.2 The three hashes

All three are FNV-1a 64 (offset basis 14695981039346656037, prime
1099511628211) over a byte string built little-endian:

- **state hash**: i32 tick, the NP player fields, the NG globals, i32 L,
  every live sprite's 120-byte block in ascending index, every sector
  record (40 bytes) in index order, every wall record (32 bytes) in index
  order. The input is not hashed.
- **world hash**: the engine tables in full (SWF 4): every sector record,
  every wall record, every live sprite as i32 index + 44-byte record
  (ascending), `headspritesect[0..numsectors-1]` and
  `headspritestat[0..1024]` (i16 each), then for every live sprite in
  ascending index its `prevspritesect`, `nextspritesect`, `prevspritestat`,
  `nextspritestat` (i16), then the free list walked from its head (i16 per
  slot).
- **game hash**: the game tables of section 7.1, in that layout.

`trace/<set>/play.hashes` holds the three per record as text.

## 5. Player fields (72 x i32, in this order)

| # | Field | # | Field |
|---|---|---|---|
| 0-2 | x, y, z (Build units; z of the eye) | 36 | holoduke sprite (-1 none) |
| 3 | angle (0-2047) | 37 | jetpack on |
| 4 | sector | 38 | scuba gear on |
| 5 | view pitch (100 = level) | 39 | night vision on |
| 6 | view pitch offset | 40 | dead flag |
| 7-9 | velocity x, y, z | 41 | frags |
| 10 | jump counter | 42 | suicides |
| 11 | jump key held | 43 | monsters killed |
| 12 | on the ground | 44 | secret places found |
| 13 | hard landing count | 45 | look-aside angle |
| 14 | falling counter | 46 | screen tilt angle |
| 15 | floor height under the player | 47 | sprite viewed through (camera, -1 none) |
| 16 | ceiling height over the player | 48 | crane held (-1 none) |
| 17 | health (the player sprite's `extra`) | 49 | standing on a sprite |
| 18 | health last counted (the damage of a tick is the difference) | 50 | air left |
| 19 | player sprite index | 51 | damage delay |
| 20 | current weapon (0-11) | 52 | turn-around progress |
| 21 | last weapon | 53 | sprite that hit the player last |
| 22 | weapon animation counter | 54 | quick-kick counter |
| 23 | weapon raise position | 55 | pitch returning to centre |
| 24 | weapons held (bit mask, bit w = weapon w) | 56 | kick animation counter |
| 25 | weapon holstered | 57 | access-card animation counter |
| 26 | selected inventory item | 58 | fist (end-of-level button) counter |
| 27 | keys held (bit mask) | 59 | transporter hold |
| 28-35 | amounts: first aid, steroids, holoduke, jetpack, night vision, scuba, boots, armour | 60-71 | ammunition of weapons 0 to 11 |

## 6. Globals (16 x i32)

| # | Field |
|---|---|
| 0 | `krand` draws since map start (u32 bit pattern) |
| 1 | `randomseed` |
| 2 | the game's per-tick random value (a `krand` result taken at the start of every unpaused tick, i16) |
| 3 | the game's tick clock (adds 4 per tick; 0 at map start and after a load) |
| 4 | the every-other-tick counter (u8; wall animations and light cyclers run when it is even) |
| 5 | earthquake time left |
| 6 | moving sector surfaces in use (section 7.1) |
| 7 | light and texture cyclers in use |
| 8 | next slot of the sprite queue (spent shells, gibs) |
| 9 | the viewscreen camera sprite (`-1`/`0` none) |
| 10 | player starts in the map |
| 11 | end-of-game flag |
| 12, 13 | conveyor push x, y left by the last tick (added to the next packet by the game's input code) |
| 14 | camera sprite the view is switched to this tick (-1 none) |
| 15 | players in the game |

## 7. Sprite block (120 bytes)

| Offset | Type | Content |
|---:|---|---|
| 0 | i32 | sprite index |
| 4 | 44 bytes | the sprite record (OF 5) |
| 48 | i16 | the game record's first byte (unsigned), widened |
| 50 | 8 x i16 | the game record's picture, angle, damage taken, owner (the sprite that hurt it), movement flags, saved angle, stay-put sector, sleep timer |
| 66 | 7 x i32 | the game record's floor z, ceiling z, last x and y velocity, position at the start of the tick (x, y, z) |
| 94 | 6 x i32 | the game record's six counters (actor script state) |
| 118 | i16 | 0 |

The game record's shadow counter (written by the drawing code, section
1.1) is not in the block.

### 7.1 Game tables (game hash; snapshot tail)

Little-endian, in this order:

| Part | Content |
|---|---|
| moving surfaces | i32 N, then N x 20 bytes: i16 sector the move belongs to; i16 kind of the moved field (0 sector, 1 wall); i32 index of that sector or wall; i32 byte offset of the field in the exported record (sector: 4 `ceilingz`, 8 `floorz`; wall: 0 `x`, 4 `y`); i32 goal; i32 speed. Sliding doors move wall points `[static]`; `capture.py check` accepts no other targets |
| cyclers | i32 N, then N x 6 i16 |
| animated walls | i32 N, then N x (i16 wall, i32 tag) |
| sprite queue | i32 size, i32 next slot, then size x i16 (at most 1,024) |
| frags | i32 P, then P x P i16 (row = killer) |
| effector points | 2,048 x (i32 x, i32 y): the points the sector effectors move walls and sprites around |

### 7.2 Snapshots (`.snap`)

SWF 6's layout (OF 5's `B64S` version 1 with `MAXSECTORS` 4096,
`MAXWALLS` 16384, P = the sprite pool (4096); offset 48 holds `krand` draws
since map start; offset 52 holds `totalclock`; offset 68 is 0), followed by
the game's part:

| Part | Content |
|---|---|
| magic | `DKG1` |
| header | i32 players, i32 72, i32 16, i32 120 |
| players | players x 72 i32 (section 5) |
| globals | 16 i32 (section 6) |
| live sprites | i32 L, then L sprite blocks (section 7), ascending index |
| game tables | section 7.1, to the end of the file |

Tile records come from the ART files' animation fields (SWF 6).

**The free list at tick 0 does not start after the map's sprites.** Map
start frees and reuses slots: in `e1l1` 632 sprites are live, the highest
live index is 643 and the free list starts at 34. The sweep (section 10)
gives these three numbers for every map.

## 8. Pictures (`pose/<set>/`)

Indexed 8-bit PNG (the frame buffer and the palette shown, 6-bit palette
values times 4) and a `.pose` text file (`tick`, `width`, `height`, `kind`,
the camera, the view globals `viewingrange`, `yxaspect`, `visibility`,
`parallaxyscale`, `parallaxtype`, `pskybits`). The 3D view only, as the
game draws it (mirrors, the floor-over-floor effect, sprites as the game
shows them); no status bar, weapon, messages or crosshair. Each picture is
drawn 16 times over a frame cleared to colour 0 and the last kept (a mirror
is drawn when its tile was seen in the previous frame).

| Name | Content |
|---|---|
| `player-t<tick>-<W>x<H>` | player 0's own view at ticks 0, 300 and 600 of the play run, 320x200 and 640x480 |
| `pose<k>-t0-320x200` | at tick 0, the view put at player 0's start x, y, 40 x 256 above the floor there, angle = start angle + 512 k, pitch 100, in the start sector; no view bob, look offset, tilt or shake. The game keeps the eye 4 x 256 inside the sector's floor and ceiling |

## 9. Saved games (`saveload/<set>/`)

The game's own save at tick 300 of the play run, made in a separate job
whose run continues to the end: its hash lines equal the play run's (the
save changes nothing). Then the game's own load of that file over a fresh
map start of the same map, followed by the play packets from tick 300 on,
in two modes:

- **game**: what the load leaves: the tick clock and the every-other-tick
  counter start again from 0, as after a load from the menu; `totalclock`
  is 0 after the load.
- **exact**: the tick clock, the every-other-tick counter and `totalclock`
  put back to the save's.

| File | Content |
|---|---|
| `s300.sav` | the game's save file (compressed by the engine; its screen picture is blank; it holds one raw memory address, so it repeats only for one binary with address randomisation off) |
| `s300.savx` | text: `tick`, `clock_ticks`, `result`, `bytes`, `krand_calls`, `randomseed`, the per-tick random value, the tick clock, the every-other-tick counter, `players` |
| `save-t300.snap` | snapshot just after the save |
| `load-<mode>-t300.snap` | snapshot just after the load |
| `load-<mode>.hashes` | hash lines of records 300 to 601 after the load |

Measured (the manifests' `saveload` entries):

| Set | Save bytes | `exact`: state / world / game hash lines equal to the play run (of 302) | `game`: the same |
|---|---:|---|---|
| `e1l1` | 133782 | 302 / 302 / 302 | 0 (from 300) / 302 / 302 |
| `e1l2` | 130705 | 302 / 302 / 302 | 0 (from 300) / 302 / 302 |
| `e2l1` | 126851 | 0 (from 300) / 0 (from 300) / 302 | 0 (from 300) / 0 (from 300) / 302 |
| `dm` | 104301 | load refused | load refused |

- After a load in `game` mode the state hash differs from tick 300 on in
  every set, through globals 3 and 4 only; world and game hashes agree
  with the play run wherever `exact` does. The every-other-tick counter
  was 44 at the save: even, like the load's 0, so wall animations and
  cyclers run on the same ticks. A save on an odd value would shift them
  by one tick after a `game` load `[static]`.
- The load gives every animated wall whose `extra` is 0 or more the
  picture in its `extra` `[static]` (the parental-lock fix-up runs with the
  lock off). In `e2l1` this changes one wall picture (wall 641, 258 to 0)
  and the world hash differs from tick 300 on, in both modes.
- The load gives the tile table one more tile (the save's screen picture is
  loaded into a tile), so the snapshot's tile count differs; the port need
  not mirror it.
- **Multiplayer saves are refused.** The game's save writes the number of
  players in the game; its load compares it with the number of network
  players (1 in a one-machine session) and refuses (`[oracle dm]`,
  `[static]`). `dm` therefore has a save and no load.

## 10. Map-start sweep (`manifest/mapstart.json`)

Every map of the GRP (E1L1-E1L8, E2L1-E4L11: 41), started alone and as a
two-player dukematch, then 300 ticks of all-zero packets: per start the
sector, wall and live-sprite counts, the highest live index and the free
list's head at tick 0, the generator at tick 0 and its draws after 17, the
player starts, the map file's CRC-32 and size, the peaks over the 300 ticks
and the last hash line.

| Map | Sectors | Walls | Live t0 (top index, free head) | Draws after 17 | Dukematch: live t0 (top, free head), draws | Peak live / top index, 300 idle ticks (alone; dukematch) |
|---|---:|---:|---|---:|---|---|
| E1L1 | 325 | 1975 | 632 (643, 34) | 24 | 626 (643, 35), 9 | 636 / 643; 626 / 643 |
| E1L2 | 278 | 1759 | 810 (833, 29) | 72 | 804 (833, 112), 11 | 810 / 833; 804 / 833 |
| E1L3 | 478 | 3050 | 850 (907, 6) | 13 | 844 (907, 13), 2 | 850 / 907; 844 / 907 |
| E1L4 | 557 | 3437 | 1012 (1172, 15) | 43 | 1006 (1172, 128), 25 | 1012 / 1172; 1006 / 1172 |
| E1L5 | 479 | 3198 | 930 (1065, 30) | 0 | 924 (1065, 0), 0 | 930 / 1065; 924 / 1065 |
| E1L6 | 341 | 1924 | 680 (726, 133) | 3 | 674 (726, 119), 3 | 680 / 726; 674 / 726 |
| E1L7 | 205 | 1478 | 265 (306, 33) | 0 | 259 (306, 114), 0 | 265 / 306; 259 / 306 |
| E1L8 | 8 | 100 | 38 (37, 38) | 0 | 32 (37, 29), 0 | 38 / 37; 32 / 37 |
| E2L1 | 357 | 2397 | 382 (451, 7) | 1 | 376 (451, 154), 1 | 387 / 451; 376 / 451 |
| E2L2 | 278 | 1989 | 502 (586, 12) | 32 | 496 (586, 48), 0 | 502 / 586; 496 / 586 |
| E2L3 | 511 | 3612 | 574 (822, 16) | 0 | 568 (822, 124), 0 | 574 / 822; 568 / 822 |
| E2L4 | 422 | 2875 | 749 (890, 6) | 25 | 743 (890, 763), 0 | 749 / 890; 743 / 890 |
| E2L5 | 255 | 1452 | 401 (444, 2) | 16 | 395 (444, 301), 0 | 401 / 444; 395 / 444 |
| E2L6 | 344 | 2445 | 571 (610, 5) | 9 | 565 (610, 560), 1 | 571 / 610; 565 / 610 |
| E2L7 | 445 | 2865 | 945 (1042, 7) | 8 | 939 (1042, 89), 8 | 945 / 1042; 939 / 1042 |
| E2L8 | 739 | 5471 | 919 (1020, 78) | 32 | 913 (1020, 925), 9 | 919 / 1020; 913 / 1020 |
| E2L9 | 252 | 1487 | 449 (471, 6) | 55 | 443 (471, 388), 0 | 449 / 471; 443 / 471 |
| E2L10 | 105 | 1198 | 219 (260, 1) | 0 | 213 (260, 115), 0 | 219 / 260; 213 / 260 |
| E2L11 | 196 | 952 | 160 (208, 8) | 0 | 154 (208, 116), 0 | 160 / 208; 154 / 208 |
| E3L1 | 345 | 2334 | 661 (680, 76) | 43 | 655 (680, 272), 0 | 661 / 680; 655 / 680 |
| E3L2 | 245 | 2375 | 518 (555, 1) | 17 | 512 (555, 67), 3 | 518 / 555; 512 / 555 |
| E3L3 | 262 | 1804 | 512 (536, 49) | 57 | 506 (536, 436), 4 | 512 / 536; 506 / 536 |
| E3L4 | 238 | 1594 | 565 (575, 85) | 54 | 559 (575, 278), 8 | 565 / 575; 559 / 575 |
| E3L5 | 209 | 1399 | 464 (496, 21) | 9 | 458 (496, 381), 0 | 502 / 501; 464 / 496 |
| E3L6 | 186 | 1794 | 487 (508, 61) | 54 | 481 (508, 0), 10 | 487 / 508; 481 / 508 |
| E3L7 | 234 | 1449 | 434 (443, 92) | 38 | 428 (443, 194), 5 | 434 / 443; 428 / 443 |
| E3L8 | 359 | 2454 | 856 (897, 104) | 160 | 850 (897, 0), 15 | 856 / 897; 850 / 897 |
| E3L9 | 15 | 114 | 109 (108, 109) | 0 | 103 (108, 26), 0 | 112 / 124; 103 / 108 |
| E3L10 | 179 | 1885 | 293 (322, 69) | 5 | 286 (322, 64), 0 | 293 / 322; 286 / 322 |
| E3L11 | 253 | 1600 | 499 (511, 101) | 13 | 493 (511, 74), 9 | 499 / 511; 493 / 511 |
| E4L1 | 546 | 3488 | 1037 (1062, 25) | 102 | 1031 (1062, 16), 81 | 1037 / 1062; 1031 / 1062 |
| E4L2 | 385 | 2468 | 767 (794, 192) | 49 | 761 (794, 97), 15 | 767 / 794; 761 / 794 |
| E4L3 | 370 | 2490 | 532 (553, 169) | 5 | 526 (553, 418), 5 | 532 / 553; 526 / 553 |
| E4L4 | 389 | 2585 | 706 (760, 7) | 30 | 700 (760, 193), 0 | 706 / 760; 700 / 760 |
| E4L5 | 564 | 3769 | 834 (867, 107) | 14 | 828 (867, 760), 1 | 834 / 867; 828 / 867 |
| E4L6 | 339 | 2060 | 739 (752, 55) | 35 | 733 (752, 413), 21 | 739 / 752; 733 / 752 |
| E4L7 | 284 | 1922 | 590 (602, 31) | 37 | 584 (602, 12), 25 | 590 / 602; 584 / 602 |
| E4L8 | 378 | 2523 | 918 (1033, 20) | 21 | 912 (1033, 25), 13 | 918 / 1033; 939 / 1033 |
| E4L9 | 812 | 5070 | 1171 (1234, 142) | 172 | 1165 (1234, 667), 126 | 1171 / 1234; 1165 / 1234 |
| E4L10 | 845 | 5292 | 1019 (1114, 70) | 80 | 1013 (1114, 301), 0 | 1019 / 1114; 1013 / 1114 |
| E4L11 | 668 | 4370 | 1126 (1277, 5) | 4 | 1120 (1277, 268), 4 | 1126 / 1277; 1120 / 1277 |

## 11. Engine probes (`api/<set>/t0.<function>.probe`)

OF 7's layout and rules (20,000 records per function, seed 1, at tick 0 of
each set; outputs a function does not write are preset as OF 7 says). The
world tables, lists, generator and `krand` count are the same after the
probes as before (checked). Functions: the engine functions the game
calls.

| # | Function | Inputs | Outputs |
|---:|---|---|---|
| 1-17, 19-22 | as OF 7 | as OF 7 | as OF 7 |
| 24 | `setsprite` | sprite, x, y, z | return value, sector after, rank in that sector's list (0 = head) |
| 25 | `dragpoint` | wall, x, y | number of walls whose point changed, then the first 16 of them ascending (-1 pad) |
| 26 | sprite lists | op (1 `insertsprite`(sector, status), 2 `deletesprite`, 3 `changespritesect`, 4 `changespritestat`), a, b | as SWF's probe 26: return value; the sprite's sector, status, four links; free-list head; head of its sector list and of its status list |
| 27 | `clipinsidebox` | x, y, wall, walldist | return value |
| 28 | `alignflorslope` | sector, x, y, z | the sector's `floorheinum` and `floorstat` after (put back after each record) |

Records 1-26 are generated as the Shadow Warrior oracle's, with the clip
masks the game passes (`CLIPMASK0` 0x00010001, `CLIPMASK1` 0x01000040,
then 0x10000040 and 0). 18 (`wrand`) and 23 (`setspritez`) are not this
game's. `alignflorslope` records leave out sectors whose first wall is
46,341 units or longer: the engine's square root fails for its squared
length (2^31 or more) and the process stops (`[oracle e2l1]`: sector 189).
`ksqrt` and `clipmove` inputs keep under the same limit (OF 7).

## 12. Build and reproducibility

The oracle is the source port pinned in `test/oracle/duke/duke.env`
(commit `55c5f9592d2a78e427a2bbdb13ce3c4c9ccf6f04` and its three
submodules) with `test/oracle/patches/duke/0001`-`0004`, built by
`test/oracle/duke/build.sh` with the flags in `duke.env` (classic renderer
only, no assembly, release build), `-fomit-frame-pointer -O2
-funsigned-char`, GCC 16.2.1. Every manifest records the commit, the patch hashes and the
binary's SHA-256; the fixtures of this document were made by binary
`20370d1a6d064022da41d8b06953a4442939e789275120e8c1eb49ce9299bf2e` from
`DUKE3D.GRP` SHA-256 `5eaee377b4d4bc3d541555f216032fbe22444a20d80108923fba97e5144c2fba`
(44,356,548 bytes; the GRP's own CON scripts) `[data]`. Later layers
(0010 and up) add job commands only; a rebuild with them must reproduce
these files, and `capture.py verify` says so.
The binary's hash depends on the directory it is built in (debug
information): `build.sh` always builds the shared oracle in the same vault
directory; a private build elsewhere has another hash for the same code.

Earlier capture: binary `b1bc5e23…` (`m10-oracle-duke` `20fe56b`) wrote the
moving-surface table (7.1) with 16-byte entries naming the moved field only
relative to the sector table, which garbles the wall points of sliding
doors. Its traces, snapshots and hash lines differ from these in the game
hash and the snapshot tail wherever a moving surface exists; state and
world hashes are unchanged.

`capture.py verify`: two fresh captures of all five sets and the fixture
tree are identical, 250 files (traces, hash lines, snapshots, probes,
pictures, saves, inputs, manifests).
