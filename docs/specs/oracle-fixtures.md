# Oracle fixtures

What the behaviour oracle writes to `$B64_WORK/fixtures/` and how to
read it. The clean and game sides parse the fixtures from this document
alone. The oracle itself, its patches and its scripts are dirty-side
(`test/oracle/`); nothing here requires opening them.

Tags (PROVENANCE section 6): `[oracle <capture>]` measured from the running
oracle (capture names are fixture paths without extension, or `all` for
every file of the first fixture set, section 10); `[static]` read from
source on the dirty side and not yet confirmed by a measurement; `[doc]`
public documentation. Layout statements with no tag describe files this
project's own exporter writes; they are checked by `test/oracle/check.py`
re-reading every file (`[oracle all]`: 175 files parsed to the last byte).

Names of functions, globals and table fields are the public Build API
names. Names of player fields (section 8.3) are this document's own.

## 1. The oracle and the settings a port must mirror

The oracle is NBlood at commit `497385d64b97f4fd13b6efb3929df0f2ab3adc87`
built for the host, plus the exporter patch, run without a window or a
sound device. A game port is comparable with the traces only if it runs
the way the oracle ran. Every manifest records these settings:

| Setting | Value | Meaning for the port |
|---|---|---|
| modern extensions | off (compiled out) | the map-extension code paths do not exist |
| vanilla switch | off | every "strict 1.21" branch of the game code takes its non-vanilla side |
| sprite pool | 2048 | the game's sprite lists are built over sprite indices 0..2047 only, whatever the vanilla switch says; `MAXSPRITES` in a snapshot is this number (decision D16: the cart runs 2048; the original game's 4096 is a capture option, `B64_SPRITE_POOL=4096`). Traces compare only at equal pool size (section 12) |
| engine compatibility | 19960925 | the engine functions run in their Blood 1.21 behaviour (the number is carried in the snapshot header) |
| game | single player, skill 2, auto-aim on, automatic weapon switch on | |
| clock | pinned | `totalclock` reads `4 * n` while tick `n + 1` is processed and whenever something is captured after `n` ticks; no wall clock is read `[static]` |
| random seed | as the game sets it | at map start the game seeds `wrand` from the map's CRC (manifest `state.map_crc`); E1M1: seed 3893680051 after start-up `[oracle snap/e1m1/walk-t0]` |
| sound | off | no sound device; sound calls return early |
| cut scenes | skipped | |
| tick | 30 per second | one input record per tick |

Random generators:

| Generator | Simulation state? | Exported |
|---|---|---|
| `wrand` (seeded with `wsrand`) | **yes**: every game-logic random decision draws from it | state in every trace record and snapshot |
| `krand` (`randomseed`) | yes by contract (engine generator, part of saved state), but the game code of this build never advances it: it stays 0 through every trace `[oracle trace/e1m1/walk, move, act]` | state in every trace record and snapshot |
| the game's view-only generator (screen shake, sound pitch, flicker shade) | **no**: it is advanced by drawing and by sound calls and never feeds the simulation `[static]` | not exported |

The oracle's own probe generator (section 7.1) is private to the exporter
and touches none of the above.

### 1.1 Compiler settings of the oracle build

Settings of the oracle's build that can change a simulation result. A
port compiled differently must reproduce the effect, not the flag.
`[oracle build log]` = read from the compile lines of the oracle's own
build (the same line for every engine and game file; the log is in the
vault).

| Setting | Value | What it means for a port |
|---|---|---|
| plain `char` | **unsigned** (`-funsigned-char`) `[oracle build log]` | every value held in a plain `char` is 0..255: a byte such as 128 widens to 128, not -128, and `char` comparisons and shifts are unsigned. Confirmed from the other side: the port reproduces all 68 campaign sessions (3,001 of 3,001 hashes each) only when its plain `char` is unsigned; with signed `char` E4M3 diverges (a sector `filler` byte of 128 used as an offset) `[oracle trace/*/camp, replayed by the game port]`. Fields typed `int8_t` (`shade`, `xoffset`, `yoffset`) stay signed |
| target | x86-64, 64-bit, little-endian; `int` 32 bits, `long` and pointers 64 bits `[oracle build log]` (the binary is a 64-bit ELF) | arithmetic the game does in `int` is 32-bit; nothing in the fixtures depends on pointer size |
| optimisation | `-O2` `[oracle build log]` | no effect on defined behaviour; listed because the two rows below depend on it |
| signed overflow | no `-fwrapv` and no `-ftrapv` `[oracle build log]` | signed overflow is not defined by the build. Where the fixtures show it, results are cut to their low 32 bits: the scale helpers compute in 64 bits and cut (section 7: 20,000 of 20,000 per helper), and the random generators wrap modulo 2^32. A port should compute those in unsigned or 64-bit arithmetic and cut; other overflowing expressions are unknown territory |
| aliasing | `-fno-strict-aliasing` `[oracle build log]` | code that reads one type through another behaves as written |
| shifts and division | right shift of a negative value is arithmetic; integer division truncates toward zero `[oracle api/mulscale, divscale, scale: every record]` | as section 7 states |
| floating point | SSE2 arithmetic (`-mfpmath=sse -msse2`), no `-ffast-math`, no fused multiply-add available (`-march=core2`) `[oracle build log]` | where the game computes in `float`/`double`, results are plain IEEE single/double operations in source order, with no extended precision and no contraction. The port replaces these by fixed point and lists the cases (architecture D14) |
| engine helpers | the C implementations, not assembly (`NOASM`) `[oracle build log]` | section 7 describes these |
| assertions | the game's own assertions are active (they end the process, section 12); the engine's are compiled out (`NDEBUG`) `[oracle build log]` `[oracle manifest/play-*]` | a run that the oracle ends is not a run the port should continue |
| compiler | GCC 16.2.1 (manifest `oracle.compiler`), `-std=gnu++14` `[oracle build log]`; the manifest's `oracle.flags` are the make options, not these compile flags | |

## 2. Tree and manifests

```
fixtures/
  manifest/<set>.json                 one per capture set (e1m1, e2m7, cp09)
  input/<name>.txt                    input scripts (section 4)
  snap/<map>/<run>-t<tick>.snap       world snapshots (section 5)
  api/<function>/<map>-<run>-t<tick>.probe   recorded API calls against that snapshot (section 7)
  trace/<map>/<run>.trace             per-tick state traces (section 8)
  pic/<map>/<pose>-<W>x<H>.png        posed pictures (section 6)
  pic/<map>/poses.txt                 pose records
  pic/<map>/palette-<id>.rgb          the 256-colour palette(s) used
  trace/<map>/play-s<n>.hashes        per-tick record hashes of a long session (section 13)
  trace/<map>/play-s<n>.k300          complete records every 300 ticks of that session (section 13)
  input/camp-<map>.txt, trace/<map>/camp.hashes, trace/<map>/camp.k300,
  pic/campaign/                       one session and one start picture per map (section 14)
  mp/<session>/input-p<n>.txt, mp.hashes, mp.k300, mp.mplog
                                      multiplayer sessions (section 17); <session> contains `-`
```

`<map>` is the set name in lower case and contains no `-`; `<run>`
contains no `-`; `<pose>` may (split picture names at the last `-`). A
probe file belongs to the snapshot with the same `<map>`, `<run>` and
`<tick>`. Other directories under `fixtures/` belong to other tools.

The `.snap`, `.probe` and `.trace` files are **little-endian**.
`i8/u8/i16/u16/i32/u32/u64` are two's-complement integers of that many
bits. No padding anywhere: every field follows the previous one directly.
Text files are ASCII with `\n` line ends; numbers in them are decimal.

A manifest is JSON (UTF-8, keys sorted). Every `path` in it is relative
to `fixtures/`:

| Key | Content |
|---|---|
| `format` | 1 |
| `set` | set name |
| `oracle.project`, `oracle.commit` | `NBlood`, the 40-digit commit |
| `oracle.patches` | patch file name -> SHA-256 |
| `oracle.flags`, `oracle.compiler`, `oracle.binary_sha256` | build line, compiler version, hash of the oracle binary (the binary embeds its build time: this hash changes on every rebuild; fixture bytes do not) |
| `settings` | section 1: numbers `vanilla`, `noone_extensions`, `skill`, `sprite_pool`, `cryptic_passage` (0/1), `probe_calls`; free-text notes `game`, `clock`, `sound` |
| `data` | data file path relative to the extract root -> SHA-256, for every `*.RFF`, `*.ART`, `*.DAT`, `*.INI` of the extract (and the add-on's maps, art and INI when `cryptic_passage` is 1) |
| `captures` | list, below |

A capture of `kind` `"sim"` (one scripted run): `name` (the `<run>`),
`map` (the game's map name, upper case), `ticks`, `input` (`null`, or
`{path, bytes, sha256}` of the input
script), `state` (numbers reported by the oracle after map start:
`numsectors`, `numwalls`, `numsprites` (live sprites at tick 0),
`map_crc`, `skill`, `vanilla`,
`autoaim`, `weaponswitch`, `compat`, `spritepool`), `peaks` (`null` when
the run has no trace; otherwise `live_sprites`: the largest number of
live sprites at any record of the trace, and `per_statnum`: an object
whose keys are the status list numbers that were ever non-empty, as
decimal strings, and whose values are the largest number of sprites on
that list at any record), and `files`: list of `{path, bytes, sha256}`.
A capture of `kind` `"pictures"`: `map`, `tick`, `files`. A set whose
pictures are taken at several ticks has one such capture per tick (each
tick in a run of its own: idle input up to the tick, then the pictures);
the pose table and the palette are listed in the first.

Every fixture file except the manifests is named exactly once, in one
manifest, with its size and SHA-256: in a capture's `files`, or (input
scripts) as a capture's `input`.

## 3. Units used in the fixtures

- Positions `x`, `y`, `z` are the map's own integers; z grows downward
  and one z step is 1/16 of an x/y step. `[doc BUILDINF.TXT]`
- Angles: 2048 units are a full turn; 0 points along +x, 512 along +y.
  `[doc BUILDINF.TXT]` `ang_q16`, `turn` are angles times 65536.
- `horiz`: the engine's view-shear value; **90 is a level view in this
  game** (not the engine's 100) `[static]`; `horiz_q16` is horiz times
  65536. Larger looks up `[oracle pic/e1m1/hedge (130), graves (60)]`.
- Sector, wall and sprite references are indices into the tables of the
  snapshot; -1 is "none".

## 4. Input scripts (`input/*.txt`)

Text. A line whose first non-blank character is `#` is a comment; blank
lines are ignored. Every other line is 12 decimal integers separated by
spaces:

```
count forward strafe turn look jump crouch fire altfire use weapon run
```

The line stands for `count` consecutive ticks with the same input
(`count` >= 1). A run that needs more ticks than the script holds
continues with all-zero input (the scripts of the first set hold
exactly the 600 ticks of their runs).

| Field | Range | Meaning |
|---|---|---|
| `forward` | -2048..2048 | forward (+) / backward (-) movement request; the keyboard gives 1024 walking and 2048 running `[static]` |
| `strafe` | -2048..2048 | sideways; **positive moves to the player's left** `[oracle trace/e1m1/move]` (at angle 0, strafe +2048 moves toward -y) |
| `turn` | i32 | angle change for this tick, 16.16 (65536 = one angle unit); positive turns toward larger angles. The player's angle after the tick is `(angle + turn) & 0x7FFFFFF` `[oracle trace/e1m1/walk: all 197 ticks with turn != 0]` |
| `look` | i32 | look up/down request for this tick, 16.16 |
| `jump`, `crouch`, `fire`, `altfire`, `use` | 0/1 | key held this tick (`use` = open/activate) |
| `weapon` | 0..12 | 0 = no request, else the weapon number to select |
| `run` | 0/1 | run modifier flag |

A line may carry a 13th integer, `keys` (default 0 when absent), a set
of one-tick key requests: 1 next weapon, 2 previous weapon, 4 look
centre, 8 previous item, 16 next item, 32 use item, 64 holster, 128
last weapon, 256 turn 180 degrees. Every fixture input script except
`pic/e1m1-pickup/route-input.txt` has 12 columns.

The oracle hands each record to the game as that tick's player input
record, exactly where the game would take it from its own input queue in
single player. `[static]` What the game then does with it (for example
that it ignores `run` in single player) is game behaviour and is in the
trace: `running` is 0 in every record `[oracle trace/e1m1/*]`.

## 5. World snapshot (`.snap`)

The engine's world tables at one tick. Header, 80 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64S` |
| 4 | i32 | version = 1 |
| 8 | i32 | tick: number of ticks simulated since map start |
| 12 | i32 | `numsectors` |
| 16 | i32 | `numwalls` |
| 20 | i32 | number of live sprites |
| 24 | i32 | `MAXSECTORS` of the oracle build (4096) |
| 28 | i32 | `MAXWALLS` of the oracle build (16384) |
| 32 | i32 | P: the sprite pool size (2048); the sprite arrays below have P entries |
| 36 | i32 | `MAXSTATUS` (1024) |
| 40 | i32 | T: number of tile records at the end |
| 44 | i32 | `randomseed` (state of `krand`) |
| 48 | u32 | state of `wrand` |
| 52 | i32 | `totalclock` (integer part) = 4 * tick |
| 56 | i32 | `hitscangoal.x` as the game left it (informative; probe records carry their own) |
| 60 | i32 | `hitscangoal.y`, likewise. The game leaves 536870911 or 33554431 in both `[oracle snap/e1m1/walk-t0, walk-t600]` |
| 64 | i32 | `clipmoveboxtracenum` as the game left it (3 in all five) |
| 68 | i32 | engine compatibility number (19960925) |
| 72 | i32 x 2 | reserved, 0 |

Then, in this order:

1. `numsectors` sector records, 40 bytes each.
2. `numwalls` wall records, 32 bytes each.
3. P sprite records, 44 bytes each, index 0..P-1 (free slots included).
4. `headspritesect`: `MAXSECTORS + 1` x i16.
5. `headspritestat`: `MAXSTATUS + 1` x i16.
6. `prevspritesect`, `nextspritesect`, `prevspritestat`, `nextspritestat`:
   P x i16 each, in that order.
7. T tile records, 8 bytes each, tile 0..T-1.

File size = 80 + 40 `numsectors` + 32 `numwalls` + 44 P + 2 (`MAXSECTORS` + 1)
+ 2 (`MAXSTATUS` + 1) + 8 P + 8 T. `[oracle all: 5 snapshots]`

Sector record (the version-7 map layout `[doc BUILDINF.TXT]`):

| Offset | Type | Field |
|---:|---|---|
| 0 | i16 | `wallptr` |
| 2 | i16 | `wallnum` |
| 4 | i32 | `ceilingz` |
| 8 | i32 | `floorz` |
| 12 | u16 | `ceilingstat` |
| 14 | u16 | `floorstat` |
| 16 | i16 | `ceilingpicnum` |
| 18 | i16 | `ceilingheinum` |
| 20 | i8 | `ceilingshade` |
| 21 | u8 | `ceilingpal` |
| 22 | u8 | `ceilingxpanning` |
| 23 | u8 | `ceilingypanning` |
| 24 | i16 | `floorpicnum` |
| 26 | i16 | `floorheinum` |
| 28 | i8 | `floorshade` |
| 29 | u8 | `floorpal` |
| 30 | u8 | `floorxpanning` |
| 31 | u8 | `floorypanning` |
| 32 | u8 | `visibility` |
| 33 | u8 | `filler` |
| 34 | i16 | `lotag` |
| 36 | i16 | `hitag` |
| 38 | i16 | `extra` |

Wall record:

| Offset | Type | Field |
|---:|---|---|
| 0 | i32 | `x` |
| 4 | i32 | `y` |
| 8 | i16 | `point2` |
| 10 | i16 | `nextwall` |
| 12 | i16 | `nextsector` |
| 14 | u16 | `cstat` |
| 16 | i16 | `picnum` |
| 18 | i16 | `overpicnum` |
| 20 | i8 | `shade` |
| 21 | u8 | `pal` |
| 22 | u8 | `xrepeat` |
| 23 | u8 | `yrepeat` |
| 24 | u8 | `xpanning` |
| 25 | u8 | `ypanning` |
| 26 | i16 | `lotag` |
| 28 | i16 | `hitag` |
| 30 | i16 | `extra` |

Sprite record:

| Offset | Type | Field |
|---:|---|---|
| 0 | i32 | `x` |
| 4 | i32 | `y` |
| 8 | i32 | `z` |
| 12 | u16 | `cstat` |
| 14 | i16 | `picnum` |
| 16 | i8 | `shade` |
| 17 | u8 | `pal` |
| 18 | u8 | `clipdist` |
| 19 | u8 | `filler` |
| 20 | u8 | `xrepeat` |
| 21 | u8 | `yrepeat` |
| 22 | i8 | `xoffset` |
| 23 | i8 | `yoffset` |
| 24 | i16 | `sectnum` |
| 26 | i16 | `statnum` |
| 28 | i16 | `ang` |
| 30 | i16 | `owner` |
| 32 | i16 | `xvel` |
| 34 | i16 | `yvel` |
| 36 | i16 | `zvel` |
| 38 | i16 | `lotag` |
| 40 | i16 | `hitag` |
| 42 | i16 | `extra` |

Tile record (the tile metadata the engine holds after start-up; T is one
more than the last tile with a non-zero size):

| Offset | Type | Field |
|---:|---|---|
| 0 | i16 | x size |
| 2 | i16 | y size |
| 4 | i8 | x offset |
| 5 | i8 | y offset |
| 6 | u8 | animation frame count (0..63) |
| 7 | u8 | bits 0-3 animation speed, bits 6-7 animation type, bits 4-5 engine flags |

Sizes, offsets, frame count, speed and type equal the per-tile fields of
the ART files `[oracle snap/e1m1/walk-t0 against tiles000.art: 256 of 256]`.
Bits 4-5 of byte 7 are 0 for every tile of all five snapshots: the
engine's own per-tile switches (one of them makes its `hitscan` test
texels) are never set, so replaying the engine functions needs tile
sizes and offsets but no texels. `[oracle all]` (The game's own vector
scan, in game code, is a different matter: `build-api.md`.)

Facts about the tables as the game keeps them:

- A sprite is **live** when its `statnum` is in 0..`MAXSTATUS`-1. A free
  slot has `statnum` = `MAXSTATUS` (1024) and `sectnum` = -1.
  `[oracle all: every free slot of 5 snapshots]`
- Sector list s (`headspritesect[s]`, `nextspritesect`) holds the live
  sprites whose `sectnum` is s; status list n (`headspritestat[n]`,
  `nextspritestat`) holds the sprites whose `statnum` is n. A list is
  followed through `next` until -1. `prev` of a list's **head is the list's tail**; `prev`
  of every other member is its predecessor. The sector lists hold exactly
  the live sprites; the status lists 0..`MAXSTATUS`-1 hold exactly the
  live sprites; list `MAXSTATUS` is the free list and holds every other
  slot. `[oracle all: 5 snapshots, every list walked]`
- `headspritesect[MAXSECTORS]` is unused (-1), as is every head at or
  above `numsectors`. `prevspritesect` and `nextspritesect` of a **free**
  slot are leftovers (mostly 0, sometimes old indices): undefined, do not
  compare them. `[oracle all]`
- A snapshot taken at tick t of a traced run equals the trace's rebuilt
  state at record t in everything both hold (sprite records, sector
  heights and slopes, wall positions, both generator states).
  `[oracle snap/e1m1/walk-t0, t300, t600 against trace/e1m1/walk]`
- At tick 0 of E1M1 the free list starts 560, 561, 562, ...
  `[oracle snap/e1m1/walk-t0]`
- `lotag` of sectors, walls and sprites carries the game's type number;
  `xvel` of a sprite carries the sprite's own index in this game.
  `[static]`
- The snapshot is taken between ticks. Pictures are never rendered in a
  run that writes snapshots, probes or traces: the game's drawing code
  writes light-effect shades into the sector and wall tables. `[static]`

## 6. Pictures

`pic/<map>/<pose>-<W>x<H>.png`: PNG, 8 bits, colour type 3 (indexed),
not interlaced, chunks `IHDR`, `PLTE`, one `IDAT`, `IEND` and no others,
every row with filter type 0 (so the inflated stream is, per row, one
zero byte and W index bytes).
The pixel indices are the oracle's 8-bit frame buffer unchanged; `PLTE`
is the 256-colour palette the frame was shown with (768 bytes, R G B,
8 bits each), also stored raw as `palette-<id>.rgb` (`<id>` = first 8 hex
digits of its SHA-256). Each pose is rendered at 320x200 and at 640x480
by the classic 8-bit software renderer.

What is drawn: the world from the posed camera: sectors, walls, masked
walls, sprites, sky, mirrors and stacked sectors. Not drawn: weapon,
status bar, cross-hair, messages, level title, palette tints; the
player's own sprite is hidden. The base palette is always the normal one
(index 0), also for cameras under water. Tile animation and light
effects are evaluated at `totalclock` = 4 * tick. `[static]`

Projection `[oracle pic/*/poses]`: both sizes show the same view, 90
degrees wide across a 4:3 screen. At 320x200 pixels are 1.2 times taller
than wide when shown at 4:3 (`viewingrange` 65536, `yxaspect` 65536); at
640x480 pixels are square (`viewingrange` 65536, `yxaspect` 78643).

`pic/<map>/poses.txt`: text; `#` comment lines (a set may state a render
setting there); the first other line names the columns; then one line
per picture, fields separated by single spaces. Fourteen columns in this
order; all but `file` and `palette` are decimal integers:

| Column | Meaning |
|---|---|
| `file` | PNG file name in the same directory |
| `tick` | ticks simulated before the picture (0 in the first set) |
| `width` | picture width |
| `height` | picture height |
| `x` | camera position as passed to the renderer |
| `y` | |
| `z` | |
| `ang_q16` | camera angle, 16.16 |
| `horiz_q16` | `horiz`, 16.16 (5898240 = 90 = level) |
| `sect` | sector the camera is in |
| `viewingrange` | the renderer's aspect settings for this picture |
| `yxaspect` | |
| `visibility` | the engine's global visibility value for this picture |
| `palette` | palette file name in the same directory (`<id>` in lower-case hex) |

## 7. Recorded API calls (`.probe`)

One file per function per snapshot. Header, 40 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64P` |
| 4 | i32 | version = 1 |
| 8 | i32 | function number (table below) |
| 12 | i32 | tick of the snapshot |
| 16 | i32 | `numsectors` of the snapshot |
| 20 | i32 | `numwalls` of the snapshot |
| 24 | i32 | NI: inputs per record |
| 28 | i32 | NO: outputs per record |
| 32 | i32 | number of records (20,000 in the first set) |
| 36 | i32 | reserved, 0 |

Then the records: NI inputs then NO outputs, **every value one i32**
(narrower arguments are sign-extended; unsigned 32-bit values keep their
bit pattern). File size = 40 + 4 (NI + NO) x records.

To replay a record: load the snapshot named in section 2 into the world
tables (sectors, walls, sprites, list heads and links, tile sizes and
offsets), set the globals a row names, call the function with the
inputs, compare every output (with the preset rule below). The functions are read-only on the world
tables: the exporter hashes the tables before and after each probe set
and stops on a difference. Records are independent of each other, except
that the first half of the `krand` and `wrand` files (records 0 to
N/2 - 1) is one chain: each record's input state is the previous
record's output state.

**Outputs a function does not write.** Before each call the exporter
presets every output the function receives through a pointer:
32-bit outputs to -2147483648, 16-bit outputs (`hitsect`, `hitwall`,
`hitsprite`, `neartagsector`, `neartagwall`, `neartagsprite`) to -32768.
An output that still holds its preset in a record was **not written** by
the function; a replay presets the same values, or skips those outputs.
In/out arguments (`sectnum` of `updatesector`/`updatesectorz`, `x`, `y`,
`z`, `sectnum` of `clipmove`/`pushmove`) start as the recorded inputs.
Measured over all 110 files `[oracle api/*]`:

- `hitscan` is the only function that leaves outputs unwritten. With
  `sectnum` < 0 it writes `hitsect`, `hitwall`, `hitsprite` (-1) and not
  `hitx`, `hity`, `hitz` (2,009 records). With `sectnum` >= 0 and nothing
  hit (`hitsect` -1) it writes `hitx`, `hity` = the `hitscangoal` pair and
  not `hitz` (10,996 records, no exception). Whenever `hitsect` >= 0 all
  three are written.
- `getzsofslope`, `getzrange`, `neartag` and `rotatepoint` write all
  their outputs in every record. In `getzrange` the value -2147483648 in
  `ceilz` is the function's own result for `sectnum` < 0 (outputs
  -2147483648, -1, 2147483647, -1 in all 2,008 such records), not a
  preset.
- No 16-bit output is ever left at -32768.

| # | Function | Inputs (in order) | Outputs (in order) |
|---:|---|---|---|
| 1 | `inside` | `x`, `y`, `sectnum` | return value |
| 2 | `updatesector` | `x`, `y`, `sectnum` before | `sectnum` after |
| 3 | `updatesectorz` | `x`, `y`, `z`, `sectnum` before | `sectnum` after |
| 4 | `getzsofslope` | `sectnum`, `x`, `y` | ceiling z, floor z |
| 5 | `getceilzofslope` | `sectnum`, `x`, `y` | return value |
| 6 | `getflorzofslope` | `sectnum`, `x`, `y` | return value |
| 7 | `nextsectorneighborz` | `sectnum`, `refz`, `topbottom`, `direction` | return value |
| 8 | `getzrange` | `x`, `y`, `z`, `sectnum`, `walldist`, `cliptype` | `ceilz`, `ceilhit`, `florz`, `florhit` |
| 9 | `clipmove` | `x`, `y`, `z`, `sectnum`, `xvect`, `yvect`, `walldist`, `ceildist`, `flordist`, `cliptype`, `clipmoveboxtracenum` | `x`, `y`, `z`, `sectnum` after, return value |
| 10 | `pushmove` | `x`, `y`, `z`, `sectnum`, `walldist`, `ceildist`, `flordist`, `cliptype` | `x`, `y`, `z`, `sectnum` after, return value |
| 11 | `hitscan` | `x`, `y`, `z`, `sectnum`, `vx`, `vy`, `vz`, `cliptype`, `hitscangoal.x`, `hitscangoal.y` | return value, `hitsect`, `hitwall`, `hitsprite`, `hitx`, `hity`, `hitz` |
| 12 | `cansee` | `x1`, `y1`, `z1`, `sect1`, `x2`, `y2`, `z2`, `sect2` | return value |
| 13 | `neartag` | `x`, `y`, `z`, `sectnum`, `ang`, `neartagrange`, `tagsearch` | `neartagsector`, `neartagwall`, `neartagsprite`, `neartaghitdist` |
| 14 | `ksqrt` | `num` (u32 bit pattern) | return value |
| 15 | `getangle` | `xvect`, `yvect` | return value |
| 16 | `rotatepoint` | pivot x, pivot y, point x, point y, `daang` | rotated x, rotated y |
| 17 | `krand` | `randomseed` before | return value, `randomseed` after |
| 18 | `wrand` | state before (u32 bit pattern) | return value, state after |
| 19 | `mulscale` | `a`, `b`, shift | return value |
| 20 | `divscale` | `a`, `b`, shift | return value |
| 21 | `scale` | `a`, `b`, `c` | return value |
| 22 | `dmulscale` | `a`, `b`, `c`, `d`, shift | return value |

Notes per function:

- `clipmove`: `clipmoveboxtracenum` is the engine global the game sets
  around its calls (3 normally, 1 for some moves) `[static]`; set it to
  the recorded value before the call. `xvect`/`yvect` are the engine's
  arguments (the game passes its velocity shifted: `(v >> 12) << 14`
  `[static]`).
- `hitscan`: set `hitscangoal` to the recorded pair before the call;
  536870911 in both is the "no goal" value the game uses. `[static]`
- `cansee` is called with its eight public arguments; the oracle engine's
  optional ninth argument has its default (one-way walls block).
  `[static]`
- `neartag` is called without a sprite filter. `[static]`
- `mulscale(a,b,s)`, `divscale(a,b,s)`, `dmulscale(a,b,c,d,s)` are the
  general forms of the numbered helpers (`mulscale16` = shift 16, ...);
  shifts 1..32 all occur. Every record satisfies, with the operands
  widened to signed 64 bits first and the result cut to its low 32 bits
  (read as i32): `mulscale` =
  `(a*b) >> s` (arithmetic shift); `dmulscale` = `(a*b + c*d) >> s`;
  `divscale` = `(a << s) / b` rounded toward zero; `scale` = `(a*b) / c`
  rounded toward zero. `[oracle api/*/e1m1-walk-t0: 20,000 of 20,000 each]`
  No record has a zero divisor. Operand widths are unconstrained in
  three records of ten, so some results (4 to 7% of a file) do not fit
  32 bits and are recorded as cut.
- `krand`: state' = state x 1664525 + 221297 (mod 2^32); result =
  state' >> 16 (unsigned, 0..65535). `wrand`: state' = state x 1103515245
  + 12345 (mod 2^32); result = (state' >> 16) & 32767.
  `[oracle api/krand, api/wrand /e1m1-walk-t0: 20,000 of 20,000 each]`
- `ksqrt` is **not** the exact integer square root: 16,127 of 20,000
  records equal it, the others differ by up to 9.
  `[oracle api/ksqrt/e1m1-walk-t0]`
- `getangle(0,0)` returns 0; results lie in 0..2047.
  `[oracle api/getangle/e1m1-walk-t0]`
- Return values and hit codes are recorded raw; their encoding is the
  subject of `build-api.md`.
- The game code of this build does not call `updatesectorz`,
  `nextsectorneighborz`, `neartag` or `rotatepoint`; they are recorded
  because the engine API includes them. `[static]`

### 7.1 Where the inputs come from

A private generator seeded per snapshot draws every call. Points are: a
live sprite's position and sector, exactly (20%) or moved by up to 512
units with the sector re-found (30%); a point 0..1024 units from a wall
on the side of the wall's sector (20%); the mean of three points of a
sector, half of them sloped sectors (20%); anywhere in the map's bounding
box with an arbitrary sector (10%). Collision and scan calls start inside
their sector in seven calls of eight. Motions are the sprites' own
velocities, or a random direction of length 1..2048; a quarter of the
`clipmove` calls start near a wall and head for it, a tenth head for a
sprite in the same or a neighbouring sector. `hitscan` aims at sprites
(40%), along the point's angle with a random slope (40%), or along a
short random vector; `cansee` pairs a point with a sprite in the same or
the next sector (30%), any sprite (20%), an independent point (30%) or a
nearby point (20%). One call in fifty passes sector -1. Clip masks: 65537
(65%), 16777280 (25%), 268435520 (5%), 0 (5%).

Outcome counts of the first set (20,000 calls each). "Changes the
sector" counts records whose output sector differs from the input
sector, results of -1 included; "changes the position" counts records
whose x, y or z differ; "sector only" is `hitsect` >= 0 with `hitwall`
and `hitsprite` both -1:

| Function | e1m1 t0 | e1m1 t300 | e1m1 t600 | e2m7 t0 | cp09 t0 |
|---|---|---|---|---|---|
| `inside` returns 1 / 0 / -1 | 10219 / 7268 / 2513 | 10256 / 7265 / 2479 | 10413 / 7144 / 2443 | 10452 / 7062 / 2486 | 9619 / 7871 / 2510 |
| `updatesector` changes the sector / returns -1 | 8699 / 2618 | 8574 / 2691 | 8559 / 2696 | 8301 / 2158 | 8994 / 2323 |
| `updatesectorz` changes the sector / returns -1 | 10227 / 5920 | 10205 / 5892 | 10242 / 5976 | 9682 / 5127 | 10160 / 5065 |
| `nextsectorneighborz` finds a sector | 10286 | 10332 | 10216 | 10528 | 10578 |
| `getzrange` `florhit` / `ceilhit` >= 49152 | 591 / 741 | 623 / 751 | 608 / 779 | 921 / 865 | 752 / 676 |
| `clipmove` returns 32768..49151 / >= 49152 / 0 | 2690 / 206 / 17104 | 2734 / 215 / 17051 | 2726 / 193 / 17081 | 2819 / 187 / 16994 | 2504 / 182 / 17314 |
| `pushmove` changes the position / returns -1 | 7482 / 628 | 7491 / 622 | 7600 / 574 | 5359 / 442 | 5784 / 514 |
| `hitscan` `hitwall` >= 0 / `hitsprite` >= 0 / sector only / `hitsect` -1 | 13769 / 2193 / 1436 / 2602 | 13760 / 2185 / 1426 / 2629 | 13628 / 2277 / 1520 / 2575 | 14190 / 1378 / 1848 / 2584 | 13688 / 1851 / 1846 / 2615 |
| `cansee` returns 1 | 6158 | 6269 | 6171 | 6344 | 5605 |
| `neartag` finds a sector / wall / sprite | 1893 / 1423 / 1503 | 1970 / 1370 / 1559 | 1869 / 1383 / 1541 | 1723 / 0 / 1863 | 658 / 1993 / 897 |

`[oracle api/*]` Weak spots: `clipmove` rarely ends on a sprite (about
1%), and E2M7 has no tagged wall, so its `neartag` file has no wall
result.

## 8. State trace (`.trace`)

The state after every tick of one scripted run. Header, 32 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64T` |
| 4 | i32 | version = 1 |
| 8 | i32 | `numsectors` |
| 12 | i32 | `numwalls` |
| 16 | i32 | NP: player fields per record = 48 x players (48 in every single-player file; section 17) |
| 20 | i32 | sprite block size = 64 |
| 24 | i32 | R: number of records = ticks + 1 |
| 28 | i32 | reserved, 0 |

Then R records. Record 0 is the state at tick 0 (after map start, before
any input); record k is the state after k ticks. The sprite, sector and
wall parts are **differences from the previous record**; record 0 lists
everything.

### 8.1 Record

| Part | Type | Content |
|---|---|---|
| tick | i32 | k |
| input | 11 x i32 | the input applied in the tick that produced this record: `forward`, `strafe`, `turn`, `look`, `jump`, `crouch`, `fire`, `altfire`, `use`, `weapon`, `run` (all 0 in record 0) |
| player | NP x i32 | section 8.3; with several players, the 48 fields of each player in player order 0, 1, ... |
| generators | u32, i32 | state of `wrand`, then `randomseed` |
| live | i32 | L: number of live sprites now |
| changed | i32 C, then C x 64 bytes | sprite blocks (8.2) of every live sprite that is new or whose block differs from the previous record, ascending sprite index |
| removed | i32 D, then D x i32 | indices of sprites that were live in the previous record and are not now, ascending |
| sectors | i32 S, then S x 16 bytes | for every sector whose four values changed (all sectors in record 0), ascending: i32 index, i32 `ceilingz`, i32 `floorz`, i16 `ceilingheinum`, i16 `floorheinum` |
| walls | i32 W, then W x 12 bytes | for every wall whose position changed (all walls in record 0), ascending: i32 index, i32 `x`, i32 `y` |
| hash | u64 | 8.4 |

To rebuild the full state at record k, apply records 0..k in order: a
changed block replaces or adds that sprite, a removed index deletes it,
sector and wall entries overwrite. No index is both changed and removed
in one record. After applying, the number of sprites held equals L.
`[oracle trace/e1m1/*: 1,803 records rebuilt, every hash equal]`

### 8.2 Sprite block (64 bytes)

| Offset | Type | Content |
|---:|---|---|
| 0 | i32 | sprite index |
| 4 | 44 bytes | the sprite record of section 5 |
| 48 | i32 x 3 | the game's velocity of this sprite: x, y, z |
| 60 | i32 | health of the sprite's game extension record, or -1 when it has none (`extra` <= 0) |

Velocity: the game keeps a 32-bit velocity per sprite outside the sprite
record. Units `[static]`: x and y in 1/4096 map unit per tick (the game
moves a sprite by `v >> 12` through `clipmove`); z in 1/256 z unit per
tick (`z += v >> 8`). Measured on the player: the per-tick x step equals
`vx >> 12` of the previous record in 345 of 600 ticks of the walk trace
and z step equals `vz >> 8` in 551 of 600 (the rest are ticks with
collisions, friction or steps), so treat the unit as given and the
integration order as the game's. `[oracle trace/e1m1/walk]`

Health is in 1/16 point: the player starts with 1600. `[oracle trace/e1m1/*]`

### 8.3 Player fields (48 x i32, in this order)

| # | Name | Content |
|---:|---|---|
| 0-2 | `x`, `y`, `z` | position of the player's sprite (equal to that sprite's block `[oracle trace/e1m1/*: all 1,803 records]`) |
| 3 | `ang_q16` | view/body angle, 16.16, as the game holds it (not reduced until the first turn: -134217728 at tick 0 of E1M1, 0 after the first tick) `[oracle trace/e1m1/walk]` |
| 4 | `sectnum` | sector of the player's sprite |
| 5-7 | `vx`, `vy`, `vz` | velocity of the player's sprite (8.2) |
| 8 | `view_z` | z of the eye |
| 9 | `view_zvel` | its velocity |
| 10 | `weapon_z` | z of the weapon origin |
| 11 | `weapon_zvel` | its velocity |
| 12 | `look_q16` | look angle up (+) / down (-), 16.16 |
| 13 | `horiz_q16` | view shear derived from the look angle, 16.16, relative to the level view (add 90 << 16 for the engine's `horiz`) |
| 14 | `slopehoriz_q16` | extra view shear from the slope stood on, 16.16 |
| 15 | `posture` | 0 standing, 2 crouching (every record with `crouch` = 1 has 2, every other 0 `[oracle trace/e1m1/move]`); 1 swimming `[static]` |
| 16 | `health` | 1/16 point; equals the player's sprite block health |
| 17 | `weapon` | current weapon number (0 at tick 0, 1 = the starting weapon from tick 1 `[oracle trace/e1m1/*]`) |
| 18 | `next_weapon` | weapon being switched to, 0 = none |
| 19 | `weapon_state` | the weapon's own state number |
| 20 | `weapon_timer` | time left in the current weapon animation, in the game's time unit |
| 21 | `weapon_anim` | id of the current weapon animation, -1 = none |
| 22 | `weapon_ammo_type` | ammunition slot the weapon draws from |
| 23-34 | `ammo0`..`ammo11` | ammunition counts by slot |
| 35 | `has_weapon_mask` | bit n set = weapon n owned |
| 36-38 | `armor0`..`armor2` | armour by type, 1/16 point |
| 39 | `underwater` | 0/1 |
| 40 | `cant_jump` | 0/1: jump key not yet released |
| 41 | `sprite` | index of the player's sprite |
| 42 | `throw_power` | charge of a thrown weapon |
| 43 | `fuse_time` | fuse of a held explosive |
| 44 | `weapon_callback` | id of the pending weapon animation callback, -1 = none |
| 45 | `bob_phase` | walk-bob phase |
| 46 | `sway_phase` | weapon-sway phase |
| 47 | `running` | run flag as the game holds it (always 0 in single player `[oracle trace/e1m1/*]`) |

Meanings without an oracle tag are `[static]`.

### 8.4 Hash

FNV-1a, 64 bits (offset basis 14695981039346656037, prime 1099511628211,
for each byte: xor, then multiply modulo 2^64) over these bytes of the
**full** state at that record, each value in the little-endian form used
in the file:

1. tick (i32);
2. the NP player fields (192 bytes per player);
3. state of `wrand` (u32), `randomseed` (i32);
4. L (i32);
5. the 64-byte block of every live sprite, ascending index;
6. for every sector 0..`numsectors`-1: `ceilingz` (i32), `floorz` (i32),
   `ceilingheinum` (i16), `floorheinum` (i16);
7. for every wall 0..`numwalls`-1: `x` (i32), `y` (i32).

The input is not hashed. A port that holds the same state produces the
same hash without reading the oracle's record body; on a mismatch the
record body shows which part differs. Negative control: one flipped byte
in a trace is detected by `test/oracle/check.py`. `[oracle all]`

Not in the trace: the game's extension records except sprite health;
sector, wall and sprite shades and texture panning (changed by
simulation-side texture motion and by drawing-side light effects); sound
and message events.

## 9. Determinism

Two fresh runs of every capture set are byte-identical, file by file,
manifests included (`test/oracle/run.sh verify`). A trace is byte-identical
whether or not snapshots, probes or pictures are taken during the run.
`[oracle trace/e1m1/walk: SHA-256 5c0cbcef77d8de82... in three run shapes]`

## 10. The first fixture set (M0)

Maps were picked from an oracle pass that loaded 68 maps: the 54 on the
base game's level list and the 14 of the add-on `[oracle]`:

| Set | Map | Why | Sectors / walls / live sprites at tick 0 |
|---|---|---|---|
| `e1m1` | E1M1 | first map | 155 / 1498 / 476 |
| `e2m7` | E2M7 | slopes: 158 of 449 sectors are sloped, the largest share among the base game's full-size maps (E3M8 has 163 of 631); caves, lava, and water (E1M1 has no water) | 449 / 3991 / 684 |
| `cp09` | CP09 (Cryptic Passage) | most sectors (986), most walls (8002) and most sloped sectors (300) of all maps; largest of the base game is E2M5 (788 / 6796) | 986 / 8002 / 1097 |

| Kind | Files |
|---|---|
| snapshots | `snap/e1m1/walk-t0`, `walk-t300`, `walk-t600` (ticks 0, 300, 600 of the walk run); `snap/e2m7/start-t0`; `snap/cp09/start-t0` |
| probes | 22 functions x 5 snapshots, 20,000 calls each (110 files, 2.2 million calls) |
| traces | `trace/e1m1/walk` (out of the start grave, across the cemetery, down the steps, through the gate that opens on `use`, around the graveyard; the player is hurt once), `move` (strafe, running jump, crouch walk, jump in place, circle strafe both ways, backwards, sideways jump, onto a raised stone, look up and down), `act` (attack and alternate attack, `use` on nothing and on the gate, weapon select of an unowned and an owned weapon, attacks while walking and turning); 600 ticks each |
| pictures | E1M1: 12 poses (`yard`, `graves`, `hedge`, `slope-path`, `slope-fence`, `hall`, `corridor`, `lobby`, `fire`, `gate`, `slope-cave`, `slope-seats`): sky, indoor rooms, sloped floors and ceilings, masked walls (fences, an animated fire wall), placed sprites (tombstones, bodies, enemies, floor and wall decals), two with the view sheared (`hedge` up, `graves` down). E2M7: 6 poses (sloped caves, lava, water from above, under water). CP09: 6 poses (courtyard with sky and trees, sloped ground, torches, a round window, under water). Each at 320x200 and 640x480 |

Peaks of the E1M1 traces (manifest `peaks`): live sprites 487 (walk), 479
(move), 482 (act), from 476 at tick 0. `[oracle]`

The set is captured at pool 2048. The E1M1 traces, the probe files and
the pictures are byte-identical to captures at pool 4096 (no run hands
out an index at or above 2048); only the snapshots differ, by the length
of their sprite arrays. `[oracle all, both pools]`

Hash of the last record, as the u64 value in hexadecimal: walk
`7b951089b0da024c`, move `69ea846bec68ed5e`, act `c902d5a38be66dd2`.
`[oracle]`

An independent reader written from this document alone (no access to
the exporter or its scripts) parsed all 175 files, rebuilt and hashed
all 1,803 trace records, recomputed the six arithmetic probe files and
reproduced the outcome table. `[oracle all]`

CP09 is drawn with the add-on's art: its two ART files are loaded over
the base game's files 007 and 015, which changes the size or offsets of
137 tiles and nothing outside those two files' tile ranges
(1792..2047, 3840..4095). `[oracle snap/cp09/start-t0 against snap/e1m1/walk-t0]`

## 11. Not exported, and unknowns

(See also section 12 for the long play sessions.)

- The game's extension records (sector, wall and sprite extensions)
  beyond sprite health; triggers, sequences and the event queue. A trace
  difference in those shows only through sprites, sectors, walls, the
  player and the generator state.
- The view-only generator, sound events, messages, HUD state.
- The palette a player would see under water or with a power-up: posed
  pictures always use the normal palette.
- Texture panning and shade changes per tick.
- No picture is taken from the player's eye along a trace in this set
  (the exporter can; ask the oracle operator).
- Unknown: whether `krand` is ever advanced by the game on other maps;
  it is not in these three traces.
- Sprite-pool exhaustion: no run of this set comes near 2048 live
  sprites; measured in section 12.

## 12. Long play sessions (`manifest/play-<map>.json`)

Sessions for sizing tables, on CP09, E2M5, E3M1 and E1M6. Each session:
skill 4 (hardest), single player, god mode, every weapon with full
ammunition and full armour (the game's own cheats) at map start and again
after every 1,800 ticks, level exits ignored (an exit is counted and the
map continues), then 9,000 ticks (5 minutes) of input from
`input/play-<map>-s<n>.txt` (section 4). The input was generated by an
autopilot in the oracle (run, turn away when stuck, random turns, strafes,
jumps, crouches; attack held, released 8 ticks in every 64; alternate
attack in every third 10-second block; `use` every 16 ticks; a random
weapon every 10 seconds) and is replayed from the file: a replay gives a
byte-identical trace to the generating run `[oracle play: 12 of 12]`.
Three sessions per map, each replayed at sprite pools 2048 and 4096, and
session 1 also at 1536. Traces are not kept (about 30 MB each); the
manifest gives their size, SHA-256 and last hash, and for the pool-2048
run of every session the per-tick hashes and the complete records of
section 13 are kept.

A capture of `kind` `"play"`: `map`, `session`, `sprite_pool`, `ticks`,
`input_file` (path of the session's input script), `input` (its
`{path, bytes, sha256}` in the pool-2048 capture, `null` in the others),
`files` (the two files of section 13 in the pool-2048 capture, else
empty), `aborted` (the game ended the process),
`aborted_at_tick`, `trace` (`kept` false, `bytes`, `sha256`, `last_hash`),
and `peaks`, sampled at map start and after every tick:

| Key | Meaning |
|---|---|
| `live_peak`, `live_peak_tick` | most live sprites at once, and the first tick it was reached |
| `xsprite_peak`, `xsprite_peak_tick` | most live sprites that have an extension record (`extra` > 0) |
| `event_peak`, `event_peak_tick` | most entries in the game's event queue at the end of a tick |
| `per_statnum` | status list number (decimal string) -> `{peak, tick}` |
| `pool_empty_calls` | sprite insertions that found the free list empty |
| `pool_empty_ticks`, `pool_empty_first_tick`, `purge_list_at_first_empty` | ticks with such a call that completed, the first of them (-1: none), sprites then on status list 9 |
| `level_exits_ignored` | level exits the session triggered (0 in every session) |
| `ticks`, `pool` | ticks covered, pool size |

`pool_comparison`: per session, the first tick (record number) at which
the 2048 and 4096 traces differ in the record hash, in the number of live
sprites, in the player block and in the `wrand` state (`null`: never).

Results `[oracle manifest/play-*]` (maxima over the sessions; pools 2048
and 4096 agree except where noted):

| Map | Live sprites at tick 0 (skill 4) | Peak live | Peak with extension record | Peak event-queue entries | Pool 2048 empty? |
|---|---:|---:|---:|---:|---|
| CP09 | 1143 | 1740 | 1108 | 303 | never |
| E2M5 | 1095 | 1694 (s1: 1673 at 2048, 1687 at 4096) | 1267 | 237 | never |
| E3M1 | 767 | 1374 | 1157 | 178 | never |
| E1M6 | 1024 | 1616 | 1284 | 195 | never |

Peaks per status list over all sessions of the four maps: list 0: 686,
list 1: 512 (every map; the game caps that list at 512 by removing its
oldest effect sprite `[static]`), list 2: 29, list 3: 164, list 4: 367,
list 5: 27, list 6: 288, list 10: 53, list 11: 235, list 12: 77, list 14:
1, list 15: 3. Status list 9 was never non-empty.

Pool exhaustion `[oracle manifest/play-*: session 1 at pool 1536]`: on
CP09, E2M5 and E1M6 the first insertion that found the pool empty ended
the process at that tick (5069, 1033, 1324): the game's spawn falls back
to taking the oldest sprite of status list 9 and asserts when that list is
empty `[static]`, which it was in every session. E3M1 (peak 1374) did not
run out at 1536. A port needs the same pool size to reproduce this, or
must treat it as the end of the run.

Pool size changes results without exhaustion. A new sprite takes the head
of the free list; once the indices above the pool are gone, a smaller
pool hands out recycled indices where a larger one hands out fresh ones
(section 5 and `build-sprites.md`), so sprite indices differ from the
first such insertion (record hash: ticks 418 to 2706). Index order is the
order of the sprite lists, and in 7 of 12 sessions the simulation itself
then diverged (live count, player or `wrand` differ from ticks 960 to
8140); in the other 5 it did not within 9,000 ticks. Traces are therefore
comparable only at equal pool size.

A failed game assertion also ended one generated session: a cultist's
chase code scans with a zero horizontal vector when the cultist stands
exactly on its target's x, y (E1M6, first seed, tick 7638); that seed was
replaced, as the input file's header says.

## 13. Per-tick hashes and key records of long runs

For a run too long to keep its trace, two files stand in for it. They
are made from the run's trace at sprite pool 2048 and let a port find
its first difference to within 300 ticks and then compare full state
there.

`trace/<map>/play-s<n>.hashes`: text, one line per trace record, record
0 (tick 0, before any input) first: the tick in decimal, one space, and
the record hash of section 8.4 as the u64 value in 16 lower-case
hexadecimal digits. No comment lines. A 9,000-tick session has 9,001
lines.

`trace/<map>/play-s<n>.k300`: complete records at ticks 0, 300, 600, ...
(31 records for 9,000 ticks). Little-endian. Header, 32 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64K` |
| 4 | i32 | version = 1 |
| 8 | i32 | `numsectors` |
| 12 | i32 | `numwalls` |
| 16 | i32 | NP: player fields per record = 48 x players |
| 20 | i32 | sprite block size = 64 |
| 24 | i32 | R: number of records |
| 28 | i32 | interval in ticks between records (300; the file suffix is `k` + this number) |

Each record has exactly the layout of a trace record (section 8.1) and
is **complete on its own**: its sprite part lists every live sprite
(C = L, ascending index), its removed part is empty (D = 0), its sector
part lists every sector (S = `numsectors`, ascending) and its wall part
every wall (W = `numwalls`, ascending). Record r is the state at tick
r x interval; its input field is the input of the tick that produced
it; its hash is the same value as the `.hashes` line of that tick and is
the section 8.4 hash of the record's own content. A reader starts from
an empty state for each record; a trace reader that carries state from
record to record must clear it first.

Use: run the port with the session's input and settings (section 12),
compare its state hash with the `.hashes` line after every tick; at the
first tick that differs, the last equal key record gives a full state
the port still agreed with, and the next one shows which sprites,
sectors, walls or player fields have gone apart.

Checked `[oracle trace/*/play-s*]`: all 12 `.k300` files parse to the
last byte, each of their 372 records hashes to its stored value and to
the `.hashes` line of its tick; a fresh replay reproduces all 24 files
byte for byte; one flipped byte in a key-record file is detected.

## 14. Campaign set (`manifest/campaign.json`)

One session and one start picture for each of the 68 maps the game can
start from its level lists: the 54 levels the base game's INI names
(E1M1-E1M8, E2M1-E2M9, E3M1-E3M8, E4M1-E4M9, BB1-BB8, DM1-DM3,
E6M1-E6M9) and the 14 the add-on's INI names (CP01-CP09, CPSL,
CPBB01-CPBB04) `[oracle: level lists asked from the running game]`. A
map that is in the archive but on neither list is not captured. `<map>`
in the paths is the map name in lower case.

Session: as section 12 (skill 4, god mode, every weapon with full
ammunition and armour at tick 0 and again after tick 1,800, level exits
ignored, sprite pool 2048, add-on maps with the add-on's INI and art),
3,000 ticks of autopilot input, one session per map.

| File | Content |
|---|---|
| `input/camp-<map>.txt` | the input script (section 4), 3,000 ticks |
| `trace/<map>/camp.hashes` | per-tick record hashes (section 13), 3,001 lines |
| `trace/<map>/camp.k300` | complete records at ticks 0, 300, ..., 3000 (section 13), 11 records |
| `pic/campaign/<map>-start-320x200.png` | picture from the player's eye at tick 0 (section 6: no HUD, no weapon, normal palette), 320x200, taken in a run of its own |
| `pic/campaign/poses.txt` | the pose table of section 6, one line per picture: the camera is the player's eye as the game would draw it at tick 0 (position of the player's sprite in x, y, the eye height in z, the player's angle reduced to 0..2047, `horiz` 90 plus the player's view shear) |
| `pic/campaign/palette-<id>.rgb` | the palette |

The manifest has one capture of `kind` `"play"` per map with the keys of
section 12 plus `key` (the `<map>` of the paths), `cryptic_passage`
(0/1 for this map), `autopilot_seed` and `seeds_tried_first` (a list of
`{seed, ended_at_tick}` for seeds whose session the game itself ended;
empty for all 68), and one capture of `kind` `"pictures"` with
`min_colours` (2) and `fewer_than_8_colours` (the maps whose start
picture is nearly black: `e1m1`, whose start is inside a closed grave).

Results `[oracle manifest/campaign]`: all 68 sessions ran 3,000 ticks
with the first seed; no session was ended by the game, no level exit
was triggered, the pool of 2048 never ran out. Largest peaks: live
sprites 1675 (E2M5), 1634 (CP09), 1616 (E1M6), 1560 (E1M4); sprites
with an extension record 1241 (E2M5), 1240 (E1M6); event-queue entries
444 (E2M7), 382 (E2M3), 359 (E4M5). Per-map values are in the manifest
(`peaks`). A second full capture is byte-identical in all 275 files
(manifest included).

## 15. Mirror sets (`manifest/e1m3.json`, `dm1.json`, `e2m6.json`)

Tick-0 snapshot (`snap/<map>/start-t0.snap`, no probe files) and posed
pictures at both sizes (`pic/<map>/mirror*.png`, `poses.txt`) of rooms
with wall mirrors, in the layouts of sections 5 and 6. In these
snapshots a mirror wall has `overpicnum` 504 and a `picnum` at or above
30461 (one number per mirror: E1M3 walls 2269 and 2273, DM1 walls 2322
and 2362, E2M6 wall 1781) `[oracle snap/e1m3, dm1, e2m6 /start-t0]`;
the game gives each mirror wall its own picture number at map start
`[static]`. The posed camera is not the player, and the player's own
sprite is hidden in posed pictures (section 6), so no player shows in
the reflections.

## 16. Voxel pickups (`manifest/e1m4.json`)

Posed pictures of pickups that the oracle draws as voxel models, on
E1M4, at both sizes, in the layout of section 6:
`pic/e1m4/vox-<item>-<dir>-<W>x<H>.png` and `pic/e1m4/poses.txt`. Items:
`tommygun` (a model that spins with the clock), `tntbox`, `medbag`; three
view directions each; the three `tommygun` poses again after 8 ticks of
idle input (`vox-tommygun-<dir>-t8-...`, `tick` 8 in the pose table,
`totalclock` 32). 24 pictures. No snapshot, no probes.

Voxel models are on in every oracle picture of every set: the oracle
runs with the game's detail level 4 and the engine's voxel switch on,
which are their defaults `[static]`. Measured here: the same poses
rendered with the voxel switch off (the game's own start-up script,
in a control run that is not a fixture) differ from the fixtures in
24,287 to 83,257 pixels of the 640x480 picture, the flat sprite standing
where the model stands; and the three `tommygun` poses differ between
tick 0 and tick 8 in 65,090 to 101,371 pixels, the model having turned.
`[oracle pic/e1m4/vox-*]`

## 17. Multiplayer sessions (`manifest/mp.json`)

Games of 2 to 4 players in one oracle process. No network code runs.
The oracle sets the player count and players 0..N-1, with player 0 the
local one. It fills the game's start-game record (map, game type,
skill, options), from which a network level takes its map and options,
and marks every other player ready. Each tick every player's input
record goes into the game's per-player input queue, which the game
reads at the start of the tick as in a network game `[static]`.
Every session also ran once from its generating run and twice as
replays of the recorded inputs. The three traces and event logs are
byte-identical `[oracle mp/*]`.

Sessions, 35. `<session>` is `<map>-coop<N>`, `<map>-dm<N>` or `<map>-teams<N>`,
with the map name in lower case:

| Game type | Maps | Players | Options (monsters weapons items respawn friendly-fire keys) |
|---|---|---|---|
| 1 co-op | E1M1, E2M1, E3M1 | 2, 3, 4 | 1 0 0 0 1 0: monsters on, weapons and items do not respawn |
| 2 BloodBath | BB1-BB8, CPBB01-CPBB04 (add-on INI and art) | 2, 4 | 0 2 1 0 1 0: no monsters, weapons and items respawn |
| 3 teams | BB1, BB4 | 4 | 0 2 1 0 1 0 |
| 2 BloodBath, built to fill the tables (`<map>-dm4-gibs`) | BB1, CPBB03 | 4 | 0 2 1 0 1 0 |

All sessions use skill 2, sprite pool 2048 and 3,000 ticks of autopilot
input for every player (seed 7, each player's generator seeded from the
seed and the player number). Level exits are ignored. The option values
are the game's own: monsters 0 none, 1 on, 2 respawn; weapons 0 do not
respawn, 1 permanent, 2 respawn, 3 respawn with markers; items 0 do not
respawn, 1 respawn, 2 respawn with markers; respawn 0 at random places;
keys 0 lost on death `[static]`.

The two `-gibs` sessions differ in three ways:
- They run 20,000 ticks.
- Every player gets every weapon with full ammunition and full armour (the
  game's own cheats) at tick 0 and again after every 300 ticks.
- The autopilot runs in mode 1. It turns toward the nearest living
  opponent and runs at them until within 1,536 units. It holds fire 40
  ticks in every 48 and releases it for 8, which throws. It uses every
  16th tick. At tick 75 of every 150 it asks for TNT (3 times in 4,
  which moves on to proximity and remote charges) or for napalm.

Start places `[static]`, checked in every session's tick-0 record
`[oracle mp/*]`:
- Co-op: player n starts at the map's co-op start n.
- BloodBath and teams: each player takes one of the map's 8 start spots,
  drawn with the game's random generator, so two players can share a
  spot (BB1, players 0 and 1).
- Teams: player n is on team n & 1.

The manifest's `start` lists each player's x, y, z, `ang_q16` and
`sectnum`.

| File | Content |
|---|---|
| `mp/<session>/input-p<n>.txt` | player n's input script (section 4, 12 columns), 3,000 ticks |
| `mp/<session>/mp.hashes` | per-tick record hashes (section 13), 3,001 lines |
| `mp/<session>/mp.k300` | complete records at ticks 0, 300, ..., 3000 (section 13), 11 records |
| `mp/<session>/mp.mplog` | the event log below |

The traces behind `.hashes` and `.k300` hold 48 player fields per player
(header NP = 48 x N, section 8). A record's player part is player 0's
fields, then player 1's, and so on. The hash of section 8.4 covers every
player. The record's input field is player 0's input.

`mp.mplog`: text, one item per line, fields separated by single spaces.
`<tick>` is the number of ticks done, as in the trace.

| Line | Meaning |
|---|---|
| `# players N type T` | header |
| `p <player> team <t> sprite <s>` | header, one per player: team number, index of the player's sprite at the start |
| `s <tick> <live> <xsprites> <emptypool>` | one per tick, 0 to the last: live sprites, extension records in use (the table holds 16,383), cumulative sprite-insertions that found the pool empty |
| `d <tick> <player>` | the player's health went from above 0 to 0 or below in that tick |
| `r <tick> <player>` | health went from 0 or below to above 0 (respawn) |
| `c <tick> <player> <frags>` | the player's frag count changed to `<frags>` (a suicide counts -1) |
| `f <tick> <killer> <victim> <n>` | the killer's frag count against that victim changed to `<n>` (killer = victim: suicides, negative) |
| `t <tick> <team> <score>` | a team score changed |
| `x <tick> pool statnum <s>` | the first sprite insertion that found the pool empty; `<s>` is the status list asked for; `<tick>` is the tick being processed (ticks done + 1) |
| `x <tick> xsprite sprite <i> type <t> statnum <s> picnum <p> owner <o> xsprites <n>` | the first request for an extension record that found the table full, for sprite `<i>` (its fields at that moment); the game then stops the process |

Events of one tick follow its `s` line. In co-op a player's frag count
is the number of monsters that player killed (bats, rats and innocents
not counted), and kills between players are not counted `[static]`
`[oracle mp/e1m1-coop3, e1m1-coop4: one count each]`.

Each manifest capture (`kind` `"multiplayer"`) lists `key`, `map`,
`cryptic_passage`, `players`, `game_type`, `netopts`, `ticks` and
`ended_by_game_at_tick` (null when the game did not end the process),
`files`, `start`, `teams`, `deaths`, `frags`, `team_scores`,
`sprite_pool_first_empty_tick`, `first_full` (the `x` lines as
`{tick, what}`), `built_to_fill_tables`, `ticks_planned`,
`xsprites_in_use_peak` (with its tick),
`peaks` (section 12) and `trace` (size and SHA-256 of the trace that is
not kept).

Results `[oracle manifest/mp]`:
- All 37 sessions ran to their end (3,000 ticks, or 20,000 for `-gibs`).
  The game ended none of them.
- No sprite insertion found the pool of 2048 empty.
- The extension-record table was never full, and no session has an `x`
  line. Records in use peaked at 813 (E3M1, 3 players, co-op). Over a
  3,000-tick session the count grew at most 224 above its tick-0 value
  (BB4, 4 players, at tick 2544).
- Live sprites peaked at 1,294 (E3M1 co-op).
- The `-gibs` sessions have 350 deaths on BB1 (150 kills between
  players, 177 suicides) and 331 on CPBB03 (122 and 196). Extension
  records in use peaked at 474 on BB1 (tick-0 value 195, peak at tick
  3736) and 450 on CPBB03 (tick-0 value 97, peak at tick 10654). After
  each peak the count falls again. Live sprites peaked at 879 and 899.
- Deaths per session: 0 to 21. Most BloodBath and teams frag counts end
  below 0, because the autopilot's players mostly kill themselves.

No session reaches a point where the original stops for lack of free
extension records or sprites. Records in use do not accumulate with
deaths: in the `-gibs` sessions they rise and fall around 300-450 over
330-350 deaths.
