# Duke Nukem 3D: what the engine gives the simulation

Scope: what the engine must provide for Duke Nukem 3D's simulation (D30):
the tick rate and schedule through `game_declare`, input and an N64 pad
layout, the engine-call variant and tile tables, sprite and record pools,
every engine call the game makes and which of them exist, and the random
and timing state. Written by SpecDuke1 (dirty side, 2026-12-06) from the
game reference (`$B64_WORK/ref/duke-game`), the engine and libraries the
reference is built with (vault) and the player's data. Tags as in
`docs/PROVENANCE.md` 6. It follows `docs/specs/sw-sim.md` (SSS below), whose
contracts (`game_decl_t`, `game_input_t.item`/`packet`, `build_set_variant`)
Duke reuses.

Main's rulings of 2026-12-06 are written in (view 1.4, pad 2.4, variant name
3.1, run-time tiles 3.3, bots 4.3, sprite pool 5.2).

Evidence:

- The reference's engine directory is byte-identical to the one the Shadow
  Warrior oracle is built on (same commit; `diff -r` of the two vault trees
  is empty) `[static]`. SSS 3's 70,000-record probe results are therefore
  results for Duke's engine; they are cited as `[oracle SW sim/*]` and stay
  to be confirmed on the Duke oracle's own probes.
- The engine-name inventory: `notes/SpecDuke1/inv.py` (vault): every name
  the engine, input, script and audio library headers declare that a file
  of the game reference names, with use counts per file (`inv.json`)
  `[static]`.
- Sizes of the game's static data: the reference's game files compiled for
  32-bit x86 (`gcc -m32`, the reference's own limits) and measured with
  `nm`/`size` (`notes/SpecDuke1/*.32.o`) `[static]`.
- No Duke oracle fixture existed when this was written. OracleDuke's
  `docs/specs/duke-oracle-fixtures.md` (DOF below) will hold the replay
  input files (text, one line per tick: `count fvel svel avel horz bits`),
  per-run `live_peak` and `max_live_index`, and a tick-0 sweep of all maps
  (`manifest/mapstart.json`) (OracleDuke, 2026-12-06). Numbers marked "to
  confirm" wait for those.

## 1. Tick rate and schedule

### 1.1 Declaration

```c
game_decl_t d = { .tick_hz = 30, .pad_layout = GAME_PAD_DUKE, .packet_bytes = 10 };
```

Duke's simulation advances its tick clock by 4 units of the 120 Hz clock per
tick: 120 / 4 = 30 ticks per second `[static]` (the constant is written as
120 / 26 in integer arithmetic, which is 4; the design's "26 per second" is
visible in the scripts' and code's times, which count ticks, so they run at
30 per second in the original too). With R = 30, SSS 1.2 gives one game tick
per engine tick: nothing new in the play loop. `GAME_PAD_DUKE` and the
packet are section 2.

### 1.2 Inside a tick

The game's tick does, in this order `[static]`: the multiplayer save/load
request carried by packet bit 17; the tick clock (+4); the earthquake and
taunt counters; the tick parity counter (+1); the packets of all players
for this tick are taken; interpolation bookkeeping (view); players who quit
(packet bit 26) are removed; every 8th tick in a game of two or more players
a sync byte (2.5); demo recording (not ported); then, unless paused, the
per-tick random value (4.2) and the moves of all players and actors; then
every second tick wall animations, sector cyclers and 3D sound panning.
Pause (packet bit 21) is the engine's pause menu on build64 (2.4): the
game never sees bit 21 set and its own pause stays off.

### 1.3 Clocks the game reads

| Clock | Rule |
|---|---|
| the game's tick clock | 0 at map start; +4 at the start of each tick `[static]`; game state, saved |
| `totalclock` | written by the game, never by the engine (as Blood and SW). Proposed: equal to the tick clock, i.e. 4k before tick k of the map and 4(k + 1) after it; after loading a save, 4 x the map's ticks at the save. To confirm against DOF's pinning |
| the tick parity counter | 0 at map start, +1 per tick `[static]` |

At map start the game sets `totalclock`, its tick clock, its copy of the
clock used for frame pacing and the cloud clock to 0, the tick parity counter
to 0 and the per-tick random value to 0 `[static]`.

Inside the simulation `totalclock` is read in three places only
`[static]`:

1. computer-controlled players (bots): the strafe pattern's phase,
   `totalclock` + 13,468 x the player's index;
2. the player's knuckle-crack animation: which of two sounds plays, and only
   after `totalclock` 1,024 (sound only);
3. the muzzle-flash light: an end time `totalclock` + 32 read by the view.

Everything else that reads `totalclock` is view, front end or the PC's frame
pacing.

### 1.4 The view fraction

The view interpolates the camera and moving sectors between the state before
the last tick and after it by a 16.16 fraction (65,536 x 120 Hz units since
the last tick / 4, clamped to 0..65,536) `[static]`, as SW (SSS 1.4). At
R = 30 `eng_view_frac` is always 0, which would draw the state *before* the
last tick (one tick, 33 ms, behind). **Rule** (Main, 2026-12-06): Duke draws
the latest state, as Blood does: the game passes 65,536 as its view
fraction and does not call `eng_view_frac`. Picture fixtures are compared
with DOF's pictures drawn the same way (to confirm with DOF's pinning).

## 2. Input

### 2.1 The packet

Duke's per-tick input per player `[static]`: `fvel`, `svel` (i16, world x and
y momentum), `avel` (i8, turn), `horz` (i8, pitch change), `bits` (u32).
Portable byte form for `game_input_t.packet` (`packet_bytes` = 10),
little endian: `fvel`, `svel`, `avel`, `horz`, `bits` (SW's order). DOF's
replay files carry the same five values as text.

| Bits | Meaning | How the game reads it `[static]` |
|---|---|---|
| 0 | jump | held |
| 1 | crouch | held |
| 2 | fire | held (several weapons act on the first tick) |
| 3, 4 | aim up, aim down (pitch stays) | held; 6 units per tick, 12 with bit 5 |
| 5 | run | held: doubles the look and aim speeds, quadruples look left/right |
| 6, 7 | look left, look right | held |
| 8-11 | weapon: 0 none, 1-10 weapon keys, 11 previous, 12 next | first tick non-zero |
| 12 | steroids | first tick set |
| 13, 14 | look up, look down (view returns when released) | held; 12 units per tick, 24 with bit 5 |
| 15 | night vision on/off | first tick set |
| 16 | medkit | first tick set |
| 17 | multiplayer save/load request (then 18 = save, 19-22 = slot) | tick of arrival |
| 18 | centre view | held |
| 19 | holster weapon | first tick set |
| 20 | inventory previous | first tick set |
| 21 | pause | first tick set |
| 22 | quick kick | held: a kick starts on any tick the bit is set and no kick is running (a held button kicks again when the kick ends) |
| 23 | aim mode (1: the pitch stays where the player leaves it) | level; a 1 -> 0 change starts re-centring |
| 24 | holoduke | first tick set |
| 25 | jetpack | first tick set |
| 26 | the player quits the game | tick of arrival |
| 27 | inventory next | first tick set |
| 28 | turn around | first tick set |
| 29 | open / use | once per press (the game's own flag; with bit 31) |
| 30 | use the selected inventory item (acts as its hot-key bit: medkit 16, steroids 12, holoduke 24, jetpack 25, night vision 15) | first tick set |
| 31 | escape key | once per press: leaves a security-camera view (moving with \|`fvel`\| or \|`svel`\| above 768 does too) |

"First tick set": per player the game keeps which of bits 8-12, 15, 16,
19-21, 24, 25, 27, 28, 30 it has acted on and acts again only after a tick
with the bit (for 8-11, the field) clear `[static]`; bits 29 and 31 share a
second such flag. A held button sent on two ticks acts once.

Units `[static]`: `avel` turns the player by 2 x `avel` angle units per tick
(7/8 of that under water); `horz` adds `horz` / 2 to the pitch (pitch range
-99..299, 100 level); `fvel`, `svel` add (value x 4) << 6 to the player's
momentum per tick in normal movement (the game uses 0 instead of 4 while
the player cannot move).

### 2.2 From `game_input_t` to the packet

Pad play: `packet_bytes` 0; the game builds its packet at the start of
`game_tick` from the device-neutral fields and its own state, as the
original does between ticks `[static]`:

| Field | Packet |
|---|---|
| `forward` | v = trunc(forward x 80 / 2048): full deflection 80 (the original's running key speed), half 40 (walking) |
| `strafe` | s = trunc(strafe x 80 / 2048), positive to the left |
| v, s | clamped to -90..90; then with a = the player's angle (in a game of two or more players: the locally predicted angle) `fvel` = mulscale9(v, sin(a + 512)) + mulscale9(s, sin(a)) + px, `svel` = mulscale9(v, sin(a)) + mulscale9(s, sin(a + 1536)) + py, where (px, py) is the conveyor push the last tick's sector effectors left (game state) |
| `turn` | `avel` = trunc(turn / 65536), clamped to -127..127 |
| `look` | not used: `horz` = 0 |
| `weapon` | bits 8-11 = weapon (routes; the pad leaves it 0) |
| `GAME_IN_NEXTWEAPON`, `PREVWEAPON` | bits 8-11 = 12, 11 (the game picks the weapon) |
| `item` (SSS 2.2) | 1 medkit (bit 16), 2 steroids (12), 3 holoduke (24), 4 jetpack (25), 5 night vision (15): the inventory icon numbers the game uses |
| `FIRE`, `JUMP`, `CROUCH`, `RUN` | bits 2, 0, 1, 5 |
| `USE` | bit 29 |
| `AIMUP`, `AIMDOWN`, `LOOKUP`, `LOOKDOWN`, `LOOKCENTER` | bits 3, 4, 13, 14, 18 |
| new `GAME_IN_LOOKLEFT`, `LOOKRIGHT` | bits 6, 7 |
| new `GAME_IN_QUICKKICK` | bit 22 |
| `SPIN180`, `HOLSTER` | bits 28, 19 |
| `PREVITEM`, `NEXTITEM`, `USEITEM` | bits 20, 27, 30 |
| always 0 | 17, 21, 23 (aim mode 0, the original's default), 26, 31 (the pad leaves a camera view by moving) |

Recorded packets (`packet_bytes` 10) are used unchanged, as in SSS 2.2.
Bots: the original's computer players write a packet directly (section 4.3).

### 2.3 New in `game.h`

```c
enum { GAME_PAD_BLOOD, GAME_PAD_SW, GAME_PAD_DUKE };
#define GAME_IN_LOOKLEFT  (1u << 28)
#define GAME_IN_LOOKRIGHT (1u << 29)
#define GAME_IN_QUICKKICK (1u << 30)
```

(bit positions are a proposal: the next free `GAME_IN_*` bits.)

### 2.4 N64 pad layout `GAME_PAD_DUKE`

**Provisional** (Main, 2026-12-06): built on the original's key functions,
not on a measurement; it gets a play check when there is a cart. R is a
shift for second functions, as SW's. Stick -80..80 with the -7..7 dead zone.

| Pad | `game_input_t` | |
|---|---|---|
| stick up / down | `forward` = y x 2048 / 80 | |
| stick left / right | `turn` = x x 24,576: full deflection `avel` 30, the original's running keyboard turn: 60 angle units per tick, 1,800 per second `[static]` | |
| C-left / C-right | `strafe` = +2048 / -2048 | held |
| C-up / C-down | `GAME_IN_AIMUP` / `AIMDOWN`; both: `LOOKCENTER` | held |
| R + C-up / R + C-down | `GAME_IN_LOOKUP` / `LOOKDOWN` | held |
| R + C-left / R + C-right | `GAME_IN_LOOKLEFT` / `LOOKRIGHT` | held |
| Z (also with R) | `FIRE` | held |
| A | `JUMP` | held |
| B | `USE` | held |
| L | `CROUCH` | held |
| D-pad left / right | `PREVWEAPON` / `NEXTWEAPON` | press |
| D-pad up | `QUICKKICK` | press |
| D-pad down | `USEITEM` | press |
| R + D-pad left / right | `PREVITEM` / `NEXTITEM` | press |
| R + D-pad down | `HOLSTER` | press |
| R + D-pad up | `SPIN180` | press |
| R + L | `item` = jetpack (4) | press |
| R + B | `item` = medkit (1) | press |
| R + A | `item` = night vision (5) | press |
| START | the engine's pause menu (no packet bit) | press |
| R alone | nothing | |

Steroids and the holoduke are reached by selecting them (R + D-pad) and
using them (D-pad down), which the original treats as their hot keys
`[static]`. `RUN` is never set by the pad: full stick is already running
speed; aim and look then move at the walking rate (6 and 12 units per
tick). Direct weapon numbers are not on the pad. The options menu's
SWAPPED layout exchanges Z and R as for Blood. Jetpack flight uses jump and
crouch (up, down) `[static]`, which the pad has on A and L.

### 2.5 Multiplayer sync byte

Every 8th tick in a game of two or more players the original records a
check byte: the low byte of `randomseed` plus, per player, the low byte of
x + y + z + angle + pitch `[static]`. It detects desynchronisation; it is
the network layer's business (Duke's net spec), not the simulation's.

## 3. Engine variant, lists and tiles

### 3.1 Variant

Duke selects `BUILD_VARIANT_3DR` and `BUILD_LISTS_HEAD` `[static]`.
`BUILD_VARIANT_3DR` is today's `BUILD_VARIANT_SW` renamed for both 3D Realms
games (Main, 2026-12-06): one mechanical change by the engine owner before
Duke's engine work; SW's specs keep the old name until it lands. The same
engine, so every rule of SSS 3.3-3.6 holds: signed 16-bit `clipmove` codes,
the reversal-exit sector, 1,024 clip lines, no 512-sector cap, the `neartag`
variant, alignment 48 not a fault, insert at the head with last-freed-first
reuse `[oracle SW sim/*]`. Duke's maps have no alignment-48 sprite and no
voxel models `[data]`. The game reads collision codes by bits 14-15 (16,384
sector, 32,768 wall, 49,152 sprite) and takes the index with its table size
minus one as a mask `[static]`, so the signed codes reach the same actions
(SSS 3.4 a).

**One addition: `krand`.** The reference engine's generator is not
`build-math.md#krand`'s `[static]` (SSS 1.3 found 0 of 70,000 probe records
equal `[oracle SW api/krand]`); SW never calls it, Duke calls it in nearly
every actor and weapon routine. Under `BUILD_VARIANT_3DR`:

- `randomseed` = wrap32(`randomseed` x 27,584,621 + 1); the result is the
  new `randomseed` read as unsigned, shifted right by 16 (0..65,535)
  `[static]`.

Test vectors (computed from the rule; to confirm by DOF's `krand` probes),
`randomseed` 17 before the first call (the value the game sets at map
start):

| Call | Returns | `randomseed` after |
|---:|---:|---:|
| 1 | 7,155 | 468,938,558 |
| 2 | 1,326 | 86,936,935 |
| 3 | 25,075 | 1,643,351,260 |
| 4 | 34,122 | -2,058,724,947 |
| 5 | 16,832 | 1,103,165,098 |
| 6 | 36,251 | -1,919,216,029 |
| 7 | 37,310 | -1,849,802,712 |
| 8 | 47,557 | -1,178,234,615 |

`randomseed` 0: returns 0, 420, 31,314 (seed after: 1, 27,584,622,
2,052,237,015).

Shadow Warrior is unaffected (it never calls `krand`, SSS 1.3).

### 3.2 Calls whose form differs from `build.h`

| Call | Duke's form | `build.h` | Status |
|---|---|---|---|
| `setsprite` (51 uses) | sprite, x, y, z | `const vec3_t *` | wrapper (SSS 3.2: equal to the engine's `[oracle SW sim/api/setsprite]`) |
| `hitscan` (13) | seven output pointers | `hitdata_t` | wrapper (SSS 3.3) |
| `rotatepoint` (5) | pivot x, y, point x, y, angle, two output pointers | `vec2_t` form | wrapper |
| `clipinsidebox` (2) | x, y, wall, distance | `vec2_t` form | wrapper; rule `build-collision.md`. SW never called it: not probed on this engine yet (DOF to probe) |
| `dragpoint` (3) | wall, x, y | with flags | flags 0 (SSS 3.3) |
| `neartag` (6) | no sprite filter; `tagsearch` 1 or 3 only | with a filter | filter NULL; SSS 3.5 |

### 3.3 Tile tables

- The simulation reads `tilesizx`/`tilesizy` (heights and widths of
  sprites for aiming, shooting, landing) and never `picanm`; it writes
  neither `[static]`. The view writes the tilted-view tile's `picanm`
  offsets (bytes 1 and 2 cleared) and the run-time tiles' sizes (SpecDuke2).
- Tile 560's size is set to 0 x 0 at boot (`duke-data.md` 5.2) and the
  simulation may read it there.
- Tile numbers: 0..5,119 from ART, plus the five run-time tiles the
  reference keeps at 9,211-9,215 (`duke-data.md` 1). **Rule** (Main,
  2026-12-06): the game renumbers them to 5,120-5,124, keeping their order
  (5,120 camera screen, 5,121 cutscene frame, 5,122 loaded save's picture,
  5,123 tilted view, 5,124 save picture), so `tilesiz`, `picanm` and
  `gotpic` cover 0..5,124 (the engine's tables for SW cover 0..6,143,
  enough). The data names none of these numbers `[data]`: the highest tile
  any map uses (sector floors and ceilings, wall pictures and
  over-pictures, sprites) is 5,119; no CON line holds a literal 5,120-5,124;
  the scripts' only tile names above 5,119 are `RESERVEDSLOT1`-`17`
  (6,132-6,143), which no script line uses (`dukedata.py ... rttiles`).
- `gotpic` is read only by view code: the mirror tile 560, the floor-over-
  floor effect tile and the camera screen `[static]`. `show2dsector`,
  `show2dwall`, `show2dsprite` are written and read by the 2D map code and
  saved `[static]`. None enters the state hash.

## 4. Random and timing state

### 4.1 Generators

| Generator | State | Used by `[static]` |
|---|---|---|
| `krand` (3.1) | `randomseed`: set to 17 at every map start before the map's sprites are started; saved in saved games | the simulation, through one macro, in nearly every routine; map start itself (sprite start-up) already calls it |
| the per-tick random value | 0 at map start; set to one `krand` result per tick before the moves, unless paused | light flicker, respawn delays, frame choices, a weapon's spread |
| the C library's `rand` | the library's | sound pitch variation and the knuckle-crack sound choice (sound); weapon sway and a sprite flip in the view (view); the bots' weapon choice and target sector search (input, 4.3) |

### 4.2 Counters

Tick clock (+4 per tick), tick parity (+1 per tick; odd/even ticks run
some actors and the wall, cycler and 3D-sound updates), earthquake time,
taunt lock (7 ticks), per-player message timers: all 0 at map start or
counted from 0, all game state `[static]`.

### 4.3 Determinism hazards

1. **Sound state read by the simulation.** Actors, players and the CON
   scripts ask whether a sound is still playing on a sprite or anywhere
   (about 20 places, and the scripts' sound test) and act on the answer
   `[static]`. The answer depends on the audio layer, so it must follow a
   deterministic rule, as SW's (`sw-audio.md` 1). Duke's rule is SpecDuke2's
   audio spec; this spec only names the dependency.
2. **Bots** read `totalclock` (1.3) and the C library's `rand` (4.1), and
   build their packet outside the tick `[static]`. **Rule** (Main,
   2026-12-06): the port's bots use a generator owned by the game, whose
   state is part of the game state (hashed and saved), and the tick count
   in place of `totalclock`; never real time or the C library's `rand`.
   Their strafe phase is therefore 4 x the map's ticks + 13,468 x the
   player's index.
3. **A camera view rendered inside a tick.** Using a security camera (a
   sector effector's view screen) renders the camera's view into the
   run-time camera tile from inside the tick's sector checks `[static]`.
   It changes only `gotpic` and the camera tile, which are view state; on
   build64 the view draws the camera later (SpecDuke2) and the tick does
   not call the renderer.
4. `totalclock` in the view and front end is free to follow real time.

## 5. Pools and records

### 5.1 From the data

| Table | Largest map | Reference limit for version 7 maps |
|---|---:|---:|
| sectors | 845 (`E4L10`) | 1,024 |
| walls | 5,471 (`E2L8`) | 8,192 |
| map sprites | 1,278 (`E4L11`) | 4,096 |

`[data]` `[static]`. The reference's tables are larger (4,096 sectors,
16,384 walls, 16,384 sprites) `[static]`.

### 5.2 The sprite pool

- **Indices do not depend on the pool size.** The free list starts in
  ascending order; map load takes 0..n-1; a freed sprite goes to the head
  and is the next one taken `[static]` (SSS 3.3). So the set of indices ever
  used is always 0..m-1, and m grows only when every one of them is live: m
  = the peak live count. Any pool at least the peak live count gives the
  same indices as the reference's 16,384 `[static]`.
- The game's spawn function ends the game ("too many sprites") when the pool
  is full `[static]`; under `BUILD_VARIANT_3DR` the engine already makes that
  fatal, naming the pool.
- The game uses its table sizes as masks on collision codes (3.1): sprite
  pool, wall table and sector table sizes must be **powers of two**, each at
  least the data's need `[static]`.
- The game loops over the whole pool in a few places at sprite start-up
  (transporter and sector-effector partners) and in the view `[static]`:
  cost proportional to the pool.
- **Size rule** (Main, 2026-12-06): P is the smallest power of two at least
  1.5 x the highest live sprite count DOF measures over all its runs
  (`live_peak` of every run and the tick-0 sweep of every map). A full pool
  is a fatal error naming it, as SW. P is at least 2,048 whatever the
  peaks, since `E4L11` already starts with 1,278 map sprites (1.5 x 1,278 =
  1,917) `[data]`. **P = 4,096** (Main, 2026-12-06, revised the same day):
  GameDuke's fight runs (`make duke-fight`: god mode, every weapon, skill 4,
  6,000 ticks) peak at 1,382 live sprites, highest index 1,382, on `E4L11`
  and 674 on `E2L5` `[measured]`; 1.5 x 1,382 = 2,073 is above 2,048, so the
  rule gives 4,096, the original's own limit. The earlier P = 2,048 rested
  on these quieter runs: OracleDuke's runs peak
  at 1,171 live sprites and index 1,277 over the 41-map sweep (300 idle
  ticks, single and 2-player) and at 818 / 842 in the play sets
  `[oracle mapstart, e1l2]`; 1.5 x 1,278 rounds up to 2,048. These runs
  have little combat, so a full pool in a heavy fight on the largest maps
  is the open risk; GameDuke measures the play peak on `E4L11` and `E2L5`
  with combat before the cart ships. The debris
  queue (`QSIZE` 64 in `USER.CON`) makes the game recycle bodies and debris
  beyond 64 `[data]` `[static]`.

### 5.3 Game records

Sizes for a 32-bit target (`gcc -m32` of the reference with its own limits)
`[static]`:

| Record | Bytes | Count in the reference | Note |
|---|---:|---:|---|
| per-sprite actor record | 72 | 16,384 (1,179,648 B) | no pointers; script positions are offsets (`duke-data.md` 7). 72 x P on the cart: 147,456 B at 2,048, 294,912 B at 4,096 |
| player record | 940 | 16 (15,040 B) | holds one pointer, the active base palette (`duke-data.md` 2.3): the port keeps an id |
| compiled script | 64,828 used | 131,136 reserved | read-only after boot: cart data, not state (`duke-cook.md` 4) |
| per-tile actor entry and type | 4 + 1 per tile | 9,216 tiles | read-only after boot (cart data); 5,125 tiles suffice (3.3) |
| sector animation table | 64 entries | | entries point at a sector's floor or ceiling height: the port keeps (sector, field) |
| interpolation table | 2,048 entries x 3 words | 24,576 B | view smoothing; entries point at world fields |
| input queues | 256 x 16 players x 12 | 49,152 B | network and prediction (net spec) |
| demo record buffer | 2,520 x 12 | 30,240 B | not ported |
| message texts (192 x 64), sound table, level names | | about 40 KB | from the compiled scripts: cart data |
| bots' path search | 2 x 4,096 x 2 + bits | 16,896 B | |
| floor-over-floor view scratch | 2 x 4,096 x 4 | 32,768 B | view |

All game static data in the reference: 1,720,260 bytes of zeroed data in
the globals file alone, dominated by the actor records `[static]`. Game code
of the ten game files, x86-32: 601,672 bytes of text, of which the front-end
menus are 84,876 `[static]` (an indication only; the cart's MIPS code is
measured when the port exists).

State row: actor records 72 x P + player records
(as many as the cart's player count) + the sector animation, debris,
cycler, animated-wall and per-map tables (about 20 KB) + network queues +
the view's own tables (about 60 KB), to be measured by the game side and
fixed by Main as for SW (SSS 6.2). Overflow of any game pool is fatal,
naming the pool, as SSS 6.2.

## 6. Every engine call the game makes

From the inventory (evidence), the game files of the reference without the
excluded PC files. "Uses" counts named occurrences. Status: **exists** =
in `include/b64/build.h` (and in `build-api.md` or SSS); **SW** = specified
by SSS; **new** = needed for Duke.

### 6.1 Simulation (engine/world)

| Name (uses) | Status |
|---|---|
| `sector`, `wall`, `sprite`, `numsectors`, `numwalls` | exists |
| `headspritesect`, `headspritestat`, `nextspritesect`, `nextspritestat` (about 270 together); `prevspritesect`, `prevspritestat` (saves only) | exists |
| `insertsprite` (1), `deletesprite` (22), `changespritesect` (14), `changespritestat` (85) | exists, head discipline (SW) |
| `setsprite` (51, x/y/z form) | exists, wrapper (3.2) |
| `updatesector` (35) | exists |
| `updatesectorz` (2) | exists; Duke uses it only for camera positions (view) |
| `getflorzofslope` (17), `getceilzofslope` (8), `getzsofslope` (1, view) | exists |
| `nextsectorneighborz` (13), `alignflorslope` (1) | exists |
| `clipmove` (9), `pushmove` (4), `getzrange` (4) | exists; variant (SW) |
| `hitscan` (13), `cansee` (26), `neartag` (6) | exists; `hitscan` wrapper; `neartag` variant (SW) |
| `clipinsidebox` (2) | exists; wrapper; not yet probed on this engine |
| `dragpoint` (3), `rotatepoint` (5) | exists; wrappers |
| `krand` (via one macro, hundreds of uses), `randomseed` | exists; **new generator under the variant** (3.1) |
| `ksqrt` (8), `getangle` (72), `sintable` (212) | exists |
| `mulscale6/9/10/12/14/16/17/28`, `divscale14/16/17/22`, `dmulscale8/16`, `tmulscale11`, `scale`, `klabs`, `ksgn` | exist (`build.h` instantiates every N) |
| `clearbuf`, `clearbufbyte`, `copybufbyte` | not engine: fill and copy helpers, plain C on the game side |
| `totalclock`, `connecthead`, `connectpoint2`, `myconnectindex`, `numplayers` | exists; `totalclock` owned by the game (1.3) |
| `visibility`, `pskyoff`, `pskybits`, `parallaxyscale`, `parallaxtype` | engine view globals the game sets (`duke-data.md` 3, 4); `visibility` exists; the sky values reach the engine through the map header and the game's view (SpecDuke2) |
| `tilesizx`, `tilesizy` (81) | exists (`tilesiz`, read under the older names as SW, SSS 3.7) |
| `picanm` (8: the view and the tile cache) | exists |
| `CLIPMASK0`, `CLIPMASK1`, `MAXSPRITES`, `MAXSECTORS`, `MAXWALLS`, `MAXSTATUS`, `MAXTILES` | constants; the table sizes are the game's (5.2) |

Library maths the simulation uses, not engine: **the two distance
approximations** of the reference's utility library (9 and 3 uses, in
actors, players, sectors and sounds) `[static]`, which the game side must
implement exactly:

- 2D: x = |dx|, y = |dy|; swap so that x >= y; t = y + (y >> 1); result
  x - (x >> 5) - (x >> 7) + (t >> 2) + (t >> 6).
- 3D: x, y, z = |dx|, |dy|, |dz|; swap x and y if x < y; then swap x and z
  if x < z; t = y + z; result x - (x >> 4) + (t >> 2) + (t >> 3).

All shifts are of non-negative 32-bit values. Test values: 2D (1000, 0) 962,
(1000, 1000) 1,360, (-300, 400) 504; 3D (1000, 1000, 1000) 1,688,
(0, 0, 500) 469, (300, -400, 1200) 1,387.

### 6.2 View, front end and services (not engine/world)

| Names (uses) | Where it goes |
|---|---|
| `drawrooms`, `drawmasks`, `tsprite`, `spritesortcnt` (view sprite list), `preparemirror`, `completemirror`, `drawmapview`, `setview`, `setaspect`, `setrollangle`, `windowx1/x2/y1/y2`, `xdim`, `ydim`, `yxaspect`, `startumost`, `startdmost` | view (SpecDuke2), as Blood's `game_view` / `game_view_sprites` |
| `setviewtotile`, `setviewback`, `squarerotatetile`, `allocatepermanenttile` | render to a tile: the security-camera screen and the mirrored view (SpecDuke2; new for the engine) |
| `rotatesprite` (112), `printext256`, `drawline256`, `clearview`, `clearallviews`, `nextpage`, `flushperms` | 2D layer and front end |
| `palette`, `palookup`, `makepalookup` (boot only), `setbrightness`, `setpalettefade` | `pal` tables are cart data (`duke-cook.md` 2); base palette per frame and fades (SpecDuke2) |
| `gotpic`, `show2dsector`, `show2dwall`, `show2dsprite`, `automapping` | view state (3.3) |
| `waloff`, `walock`, `loadtile`, `allocache`, `invalidatetile` | the PC tile cache: `eng_tile_hint`, `eng_tile_keep` |
| `kopen4load`, `kread`, `kclose`, `kfilelength`, `klseek`, `kdfread`, `dfwrite` | resources (`eng_res`) and saves (SpecDuke2) |
| `getticks`, `sampletimer`, `inittimer`, `handleevents` | engine frame loop |
| `sendpacket`, `getpacket`, `flushpackets`, `networkmode`, `setpackettimeout` and the rest of the PC network layer | engine network (net spec) |
| input library (`CONTROL_*`, keyboard, `BUTTON`) | `game_input_t` (section 2) |
| audio library (`FX_*` 13 functions, `MUSIC_*` 9) | `snd.h` effects and the D31 music sequencer |
| cutscene library (5 functions) | B64V cutscenes (`duke-cook.md` 7) |
| `buildprintf`, window, console, model and hardware-renderer names | log or not needed |

## 7. What is new for the engine

| Item | Where | Section |
|---|---|---|
| `GAME_PAD_DUKE` table; `GAME_IN_LOOKLEFT`, `LOOKRIGHT`, `QUICKKICK` | `game.h`, `b64_input_game`, `docs/controls.md` | 2.3, 2.4 |
| `BUILD_VARIANT_SW` renamed `BUILD_VARIANT_3DR` (both games, one change), with the reference engine's `krand` generator under it | `build.h`, `engine/world` | 3.1 |
| `tilesiz`, `picanm`, `gotpic` over 0..5,124 (within SW's 0..6,143) | tile tables | 3.3 |
| per-cart game state row (actor records for the pool P of 5.2 plus statics); stock 4 MiB first (`duke-cook.md` 10) | memory table | 5 |
| render to a tile (camera screens) | renderer (SpecDuke2) | 6.2 |

Already as needed: one tick per engine tick at 30 Hz, the packet path of
SSS 2.2, `item`, the SW variant and head lists, the math, the queries, the
wrappers SW uses.

## 8. Fixtures wanted from DOF

- `krand` probe records and the tick-by-tick `randomseed` (3.1).
- `clipinsidebox` probes (not probed for SW).
- `live_peak`, `max_live_index`, the tick-0 sweep (5.2).
- The pinned `totalclock` rule and the view fraction of the pictures (1.3,
  1.4).

## 9. Open

1. The sprite pool's number P (5.2): the rule is fixed; the number waits
   for DOF's peaks.
2. The pad table (2.4) is provisional until the cart's play check.
