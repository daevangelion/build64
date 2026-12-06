# Shadow Warrior: what the engine gives the simulation

Scope: what the engine must provide for Shadow Warrior's simulation (D28),
in answer to GameSW's questions S1 (tick rate), S2 (engine calls), S12
(input), S13 (editions, level flow, palette fades), S14 (tile table writes,
drawn-tile bits) and S16 (game state memory). Written by SpecSwSim (dirty
side) from the game reference, the reference engine the oracle is built on,
and new oracle measurements. Tags as in `docs/PROVENANCE.md` 6. Every section
says what the engine already does and what is new; section 7 collects the
new items.

"The oracle" is the Shadow Warrior oracle of
`docs/specs/sw-oracle-fixtures.md` (SOF below). "OF" is
`docs/specs/oracle-fixtures.md`. "Game tick" is one tick of Shadow Warrior's
simulation; "engine tick" is one 30 Hz period of the engine's frame loop
(`B64_TICK_HZ`, the pacer's `B64_FRAME_US`).

**Fixtures** (`$B64_WORK/fixtures/sw/sim/`, made by
`test/oracle/sw/sim.py` with oracle patch `test/oracle/patches/sw/0003`):

| Path | Content |
|---|---|
| `snap/<set>/<run>-t<tick>.snap` | world snapshots, SOF 6 layout; byte-equal to the capture sets' own where both exist |
| `api/<function>/<set>-<run>-t<tick>.probe` | recorded engine calls, OF 7 layout, 10,000 records per function and snapshot; functions 23-26 in section 3.1 |
| `manifest/probes.json` | oracle binary and patch hashes, data hashes, per set map, ticks, seed, every file's SHA-256 |
| `manifest/heap.json` | the game's allocations on all 76 maps (section 6) |

Probe sets: `swbullet` (ticks 0, 300, 600 of the `swbullet` run), `tdwhirl`,
`wtwhirl`, `dmtank` (tick 0 of their runs) and `swyamato` (`$YAMATO.MAP`,
level 18, at its start: 768 sectors, 5,876 walls and 1,742 live sprites, the
most live sprites of any map at map start). Two fresh captures give the same
files byte for byte, and the three single-player traces of SOF replay byte
for byte on the patched oracle `[oracle]`.

## 1. Tick rate (S1)

### 1.1 The game declares its rate

New in `include/b64/game.h`: one declaration the engine reads once at boot,
before `game_init`, and never again.

```c
typedef struct {
 uint32_t tick_hz;      /* game ticks per second: 30 Blood, 40 Shadow Warrior */
 uint32_t pad_layout;   /* GAME_PAD_* (section 2.4) */
 uint32_t packet_bytes; /* bytes of the game's own per-tick input packet, 0 none (section 2.2) */
} game_decl_t;
void game_declare(game_decl_t *out);
```

`tick_hz` is 30 or 40; any other value is a fatal error at boot. Blood
declares 30, `GAME_PAD_BLOOD`, 0 and behaves exactly as today (1.5).

Shadow Warrior's simulation runs at 40 ticks per second: each game tick
advances the game's clocks by 3 units of the 120 Hz clock `[static]`
`[oracle: SOF 1]`. The rate is part of the simulation (timers, speeds,
animation counts are per tick), so the game keeps it; the engine adapts.

### 1.2 Schedule against engine ticks

Engine ticks stay at 30 Hz: pad sampling, `engine/io` service, the sound
tick and the pacer (D22) keep their period. Number the engine ticks of a
scene 1, 2, 3, ... from the scene's start, and again from 1 after every
restart of the frame loop's clock (a map load, `B64_SCENE_RESTART`). With R =
`tick_hz`:

- G(n) = floor(n x R / 30) game ticks are done after engine tick n.
- Engine tick n runs G(n) - G(n - 1) game ticks.
- Game tick g (0, 1, 2, ... from the same origin) runs in engine tick
  ceil(30 x (g + 1) / R).

For R = 40 the counts per engine tick repeat 1, 1, 2: engine ticks 1, 2, 3,
4, 5, 6 run 1, 1, 2, 1, 1, 2 game ticks (game ticks 0; 1; 2 and 3; 4; 5; 6
and 7). After engine tick n the game time G(n)/40 s is never ahead of the
engine time n/30 s and less than one game tick behind it. For R = 30, G(n)
= n: one game tick per engine tick.

Order inside one engine tick:

1. the engine tick's pad sample (as today: every sample since the previous
   engine tick, `docs/controls.md`);
2. its game ticks, oldest first, each one `game_tick` with that tick's
   inputs (section 2.3 says which actions go to which of two game ticks),
   followed by `game_stop_info`; a stop other than NONE ends the engine
   tick (the second game tick of a pair does not run; the map load
   restarts the clock);
3. the engine tick's sound tick (`b64_snd_tick`), once.

The real-time loop (D22) is unchanged in engine ticks: a loop runs at most
`B64_PACE_BATCH` (4) due engine ticks, so at most 6 game ticks at R = 40,
then renders once. Engine ticks it drops are dropped with their game ticks;
n counts the engine ticks run, so the 1, 1, 2 pattern continues and the game
slows down instead of skipping.

Scenes and traces are deterministic: the schedule depends on n only, never
on the clock. A route's times, its `ticks` and the logged `tick N HASH`
lines count game ticks. A route whose input is a recorded packet stream
(section 2.2) supplies one packet per game tick in game-tick order,
whatever the engine tick that runs it.

### 1.3 Clocks the game reads

| Clock | Owner | Shadow Warrior's rule |
|---|---|---|
| `totalclock` | the game writes it; the engine never does (as for Blood, `build-world.md` Clocks) | before game tick k of the map (k from 0) it is 3k; after the tick 3(k + 1); after loading a saved game, 3 x the map's ticks at the save `[static]` `[oracle: SOF 1, pinned the same way]` |
| the game's second copy of the clock (the "last tick" value used for the view fraction) | game | equal to `totalclock` after every tick `[oracle]` |
| tile animation clock (`game_view_t.clock`) | game fills it | `totalclock`, 120 Hz units (3 per game tick) `[static]` |
| the game's own counters (play time, tick count, the every-2nd/4th/8th tick phases) | game | game state, reset at map start, saved `[static]` |

Inside the simulation `totalclock` is read in two places only `[static]`:
the repeat of the machine-gun firing sound (sound only) and the strafe
phase of computer-controlled players (online bots, S15). Its other readers
are view code (2D map player frames, the camera cycling of a co-op view).
The game's generator is its own (a 16-bit generator on the engine's
`randomseed`, SOF 1); the engine's `krand` is never called by the
simulation `[static]`, and the oracle engine's `krand` differs from
`build-math.md#krand` (0 of 70,000 probe records equal `[oracle api/krand]`)
without consequence.

### 1.4 The view fraction

The original draws the view between the state before the last game tick
and the state after it, interpolating the camera (position, angle, pitch)
and moving sectors by a fraction f (16.16, 0..65536) `[static]`. f is
65536 / 3 (integer, 21,845) times the 120 Hz clock units elapsed since the
last game tick ran, clamped to 0..65536 `[static]`.

New in `eng.h`:

```c
/* Inside game_view, game_view_sprites and game_draw_2d: the drawn frame's
 * fraction of a game tick past the last game tick run, 16.16, 0..65535. */
int32_t eng_view_frac(void);
```

Value on the cart and in play scenes, after engine tick n:
f = floor(65536 x (R x n mod 30) / 30). For R = 40 it repeats 21,845;
43,690; 0 for n = 1, 2, 3 (n mod 3 = 1, 2, 0), which is the original's own
value for a 120 Hz clock at 4n and the game clock at 3 G(n). The drawn
state then lags real time by exactly one game tick (25 ms) and moves
evenly at 30 frames per second; without the fraction the shown game time
would jitter between 0 and 25 ms behind. On the PC build f comes from the
real clock the same way (120 Hz units since the clock origin minus 3 x game
ticks, times 21,845, clamped). In a scene that renders after every game
tick (measurement scenes, picture comparisons) f is 0. The oracle draws
every picture with f = 0, because its clocks are pinned `[static]`; picture
fixtures (SpecSwView) compare with f = 0.

### 1.5 Blood

Blood declares 30: one game tick per engine tick, route and trace ticks as
today, `eng_view_frac` always 0 (Blood does not call it). Nothing in
Blood's behaviour, fixtures or gates changes.

## 2. Input (S12)

### 2.1 The packet

Shadow Warrior's per-tick input is its own packet, SOF 3: `vel`, `svel`
(i16, world x and y momentum), `angvel` (i8, turn), `aimvel` (i8, pitch
change), `bits` (i32). Portable byte form, 10 bytes, little-endian, in that
order. Bits used by the simulation `[static]` (SOF 3 names the ones the
fixtures use):

| Bits | Meaning | How the game reads it |
|---|---|---|
| 0-3 | weapon: 0 none, else weapon index + 1 (indices 0-9 keys 1-10; the game also sends its own index values above 9 for its next/previous rule) | acts on the first tick the field is non-zero |
| 4-6 | inventory hot key: 0 none, else item + 1 (medkit, smoke bomb, night vision, gas bomb, flash bomb, caltrops) | first tick non-zero |
| 8 | centre view | held |
| 10 | run lock (toggle) | first tick set |
| 12, 13 | look up, look down (view returns when released) | held |
| 14 | crawl lock (toggle) | first tick set |
| 16 | run | held |
| 17 | fire | held; several weapons act only on the first tick set |
| 18 | operate | first tick set |
| 19 | jump | first tick set (a new jump needs a release) |
| 20 | crouch | held |
| 21, 22 | aim up, aim down (pitch stays) | held |
| 25 | turn 180 | first tick set |
| 26, 27 | inventory previous, next | first tick set |
| 29 | inventory use | first tick set |
| 30 | hide weapon | first tick set |
| 31 | the original sets it with operate | first tick set |

Bit 15 ("fly") is never read by the game `[static]`; bits 7 (auto-aim
toggle), 9 (pause), 11, 23, 24 (co-op view) are front-end or network
matters and stay 0 in the packets the engine causes. "First tick set": the
game keeps, per player, which of these it has already acted on and acts
again only after a tick with the bit clear `[static]`, so a button held
over several game ticks acts once.

### 2.2 Interface

New in `game_input_t`:

```c
 uint8_t item;          /* inventory hot key request: 0 none, else 1 + the game's item number */
 uint8_t packet_bytes;  /* 0, or game_decl_t.packet_bytes: packet[] is the game's own packet */
 uint8_t packet[16];    /* used when packet_bytes != 0 */
```

and five buttons:

```c
#define GAME_IN_AIMUP      (1u << 23)
#define GAME_IN_AIMDOWN    (1u << 24)
#define GAME_IN_CRAWLLOCK  (1u << 25)
#define GAME_IN_RUNLOCK    (1u << 26)
#define GAME_IN_WEAPONMODE (1u << 27)  /* the current weapon's number again */
```

- **Pad play.** `packet_bytes` is 0. The engine fills the device-neutral
  fields from the pad (2.4); the game turns them into its packet at the
  start of `game_tick` with its own state, as the original does between
  ticks: the world-axis momentum needs the player's angle and the
  next/previous weapon number needs the weapons held `[static]`.
- **Recorded packets.** A route or test that replays fixture packets sets
  `packet_bytes` = 10 and `packet` to the 2.1 bytes; the game uses them
  unchanged and ignores the other fields. This is how the engine replays
  SOF's input files tick for tick.
- Blood declares 0 and never sees a non-zero `packet_bytes`.

Contract between the fields and Shadow Warrior's packet (game side; the
units are what the pad table must produce):

| Field | Packet |
|---|---|
| `forward` | v = trunc(forward x 70 / 2048): full deflection 70 (the original's running key speed), half 35 (walking) |
| `strafe` | s = trunc(strafe x 70 / 2048), positive to the left |
| v, s | clamped to -80..80, then turned to world axes with the player's angle a before the tick: `vel` = mulscale9(v, sin(a + 512)) + mulscale9(s, sin(a)), `svel` = mulscale9(v, sin(a)) + mulscale9(s, sin(a + 1536)) `[static]` (SOF's controller scripts are turned the same way `[oracle]`) |
| `turn` | `angvel` = trunc(turn / 65536), clamped to -100..100 |
| `look` | not used: `aimvel` = 0 |
| `weapon` | bits 0-3 = weapon (routes; the pad leaves it 0) |
| `item` | bits 4-6 |
| `GAME_IN_NEXTWEAPON`, `PREVWEAPON` | bits 0-3 = the next or previous weapon held with ammunition, by the original's rule `[static]` |
| `GAME_IN_WEAPONMODE` | bits 0-3 = current weapon + 1 (the original's way to switch a weapon's mode is to select it again) |
| `FIRE`, `JUMP`, `CROUCH`, `RUN` | bits 17, 19, 20, 16 |
| `USE` | bits 18 and 31 |
| `LOOKUP`, `LOOKDOWN`, `LOOKCENTER` | bits 12, 13, 8 |
| `AIMUP`, `AIMDOWN` | bits 21, 22 |
| `SPIN180`, `HOLSTER` | bits 25, 30 |
| `PREVITEM`, `NEXTITEM`, `USEITEM` | bits 26, 27, 29 |
| `CRAWLLOCK`, `RUNLOCK` | bits 14, 10 |

### 2.3 Inputs of two game ticks in one engine tick

Both game ticks of a pair get the engine tick's held buttons and analog
values (the same `forward`, `strafe`, `turn`). Press actions (the "press"
rows of 2.4) go to the first game tick of the engine tick in which the
press is seen, and not to the second. Since the game itself acts once per
press (2.1), giving a held button to both ticks is safe. Turn and movement
are per game tick, so the pad's rates are per 1/40 s (2.4).

### 2.4 N64 pad layout `GAME_PAD_SW`

`b64_input_game` selects the table by `pad_layout`. `GAME_PAD_BLOOD` is
today's table (`docs/controls.md`), unchanged. Shadow Warrior has no
alternate fire, so R is a shift for the second functions. Stick values
-80..80 with the -7..7 dead zone, as for Blood.

| Pad | `game_input_t` | |
|---|---|---|
| stick up / down | `forward` = y x 2048 / 80 | |
| stick left / right | `turn` = x x 22,938: full deflection angvel 28, the original's running keyboard turn, 39 angle units per game tick, 1,560 per second `[static]` | |
| C-left / C-right | `strafe` = +2048 / -2048 | held |
| C-up / C-down | `GAME_IN_AIMUP` / `AIMDOWN`; both: `LOOKCENTER` | held |
| R + C-up / R + C-down | `GAME_IN_LOOKUP` / `LOOKDOWN` | held |
| R + C-left / R + C-right | `item` = medkit / night vision | press |
| Z | `FIRE` | held |
| A | `JUMP` | held |
| B | `USE` | held |
| L | `CROUCH` | held |
| D-pad left / right | `PREVWEAPON` / `NEXTWEAPON` | press |
| D-pad up | `WEAPONMODE` | press |
| D-pad down | `USEITEM` | press |
| R + D-pad left / right | `PREVITEM` / `NEXTITEM` | press |
| R + D-pad down | `HOLSTER` | press |
| R + D-pad up | `SPIN180` | press |
| R + L | `CRAWLLOCK` | press |
| R + A | `RUNLOCK` | press |
| START | the engine's pause menu (no packet bit) | press |
| R alone | nothing | |

While R is held its own combinations replace the plain functions of those
buttons (R + Z still fires: Z has no second function). The other hot-key
items (smoke bomb, gas bomb, flash bomb, caltrops) are reached by selecting
them with R + D-pad and using them with D-pad down, which the original
treats like their hot keys `[static]`. Direct weapon numbers are not on the
pad. `RUN` is never set by the pad: full stick already gives running speed;
the run lock toggles the game's own running mode, which also changes swim
speed `[static]`. The options menu's SWAPPED layout exchanges Z and R as
for Blood.

## 3. Engine calls (S2)

### 3.1 What was measured

Probes (section 0 fixtures) record the oracle engine's results for 10,000
generated calls per function and snapshot, 7 snapshots, by OF 7.1's
generator with two additions: one generated point in six lies where two
sectors overlap (found by sampling the map: a point inside one sector and
inside another), and the clip masks include the game's player and missile
masks. Calls the oracle engine cannot take are left out: a negative guess
for `updatesector`/`updatesectorz` and a negative sector for `cansee` (the
oracle engine reads outside its tables), and square roots of 2^31 and more
(the oracle engine's root fails; moves are limited to keep `clipmove`'s
below it) `[static]`. The probe changes nothing: tables, lists and
generator are checked equal afterwards.

Functions 1-17 and 19-22 have OF 7's numbers and layouts (18, `wrand`, does
not exist in the oracle engine). New numbers:

| # | Function | Inputs | Outputs |
|---:|---|---|---|
| 23 | `setspritez` | sprite, x, y, z | return value, the sprite's `sectnum` after, its rank in that sector's list after (0 = head) |
| 24 | `setsprite` (three-integer form) | sprite, x, y, z | as 23 |
| 25 | `dragpoint` (three arguments) | wall, x, y | count of walls whose point changed, then the first 16 of them ascending (-1 pad) |
| 26 | sprite lists | op, a, b: 1 `insertsprite(a, b)`, 2 `deletesprite(a)`, 3 `changespritesect(a, b)`, 4 `changespritestat(a, b)` | return value; for the sprite concerned (an insert's result, else a): `sectnum`, `statnum`, `prevspritesect`, `nextspritesect`, `prevspritestat`, `nextspritestat`; the free list's head (`headspritestat[MAXSTATUS]`); the head of the sprite's sector list and of its status list (-1 when its number is out of 0..numsectors-1 / 0..MAXSTATUS-1); -1 in every sprite field when there is no sprite |

23-25 start every record from the snapshot (the oracle puts the lists and
records back after each call). 26's records are one chain: each starts from
the lists the previous record left, the first from the snapshot. A free
sprite's `sectnum` is 4096 in the oracle (its sector-table size); a free
sprite's sector-family chain is `headspritesect[4096]` of the snapshot
(index MAXSECTORS of SOF 6's `headspritesect` array), the chain the engine
calls "sector numsectors" (`build-sprites.md` 5). A replay reads it from
there and compares 4096 with the engine's `numsectors`.

Results against the engine as it is (`world-replay` for 1-22 with the
probe sets copied into its tree; a host program on `engine/world` for
23-26), 70,000 records per function `[oracle sim/*]`:

| Function | Exact | Difference |
|---|---:|---|
| `inside`, `updatesector`, `updatesectorz`, `getzsofslope`, `getceilzofslope`, `getflorzofslope`, `nextsectorneighborz`, `getzrange`, `pushmove`, `hitscan`, `cansee`, `ksqrt`, `getangle`, `rotatepoint`, `mulscale`, `divscale`, `scale`, `dmulscale` | 70,000 each | none |
| `setspritez` (rule 3.2), `setsprite`, `dragpoint`, sprite lists (head discipline, 3.3) | 70,000 each | none |
| `clipmove` | 47,484 | return code on every hit (3.4 a); `*sectnum` on 1,648 (3.4 b); with both rules 70,000 |
| `neartag` | 69,381 | 619: the variant of 3.5; with it 70,000 |
| `krand` | 0 | not used by the simulation (1.3) |

Controls: replaying the `setspritez` files with a sector search that
ignores z gives 54-59% equal records (`swyamato`, `swbullet` t0); replaying
the sprite-list chains with the tail discipline gives under 1% equal.

Outcome counts per probe set (10,000 records each; sets in the order
`dmtank`, `swbullet` t0, t300, t600, `swyamato`, `tdwhirl`, `wtwhirl`)
`[oracle sim/*]`:

| Function | Counts |
|---|---|
| `inside` 1 / 0 / -1 | 4585/4123/1292, 4812/3945/1243, 4647/4118/1235, 4617/4135/1248, 4747/4025/1228, 4434/4294/1272, 4727/4037/1236 |
| `updatesectorz` changes the sector / gives -1 | 5171/2246, 5793/2344, 5789/2689, 5926/2745, 5773/2806, 5862/2691, 5935/3168 |
| `setspritez` returns -1 | 2842, 3050, 3236, 3062, 3307, 3386, 3617 |
| `clipmove` hits a wall / a sprite | 2667/142, 3043/163, 3011/168, 2943/158, 3201/98, 3164/150, 3392/216 |
| `dragpoint` moves 1 / 2 / 3 / 4 or more walls | 2430/6054/1278/238, 1420/5215/2727/638, 1405/5236/2749/610, 1436/5295/2707/562, 1687/6133/1554/626, 1347/5217/2249/1187, 1424/5799/2379/398 (at most 6) |
| sprite lists: records returning -1 | 612, 480, 448, 441, 453, 535, 498 |
| `neartag` finds a sector / wall / sprite | 110/1161/129, 927/1166/275, 909/1148/278, 846/1156/313, 1517/806/353, 284/1177/193, 792/1057/322 |
| `hitscan` hits a wall / a sprite | 6875/914, 7158/532, 7278/559, 7292/540, 7477/383, 7224/618, 7194/613 |

### 3.2 `setspritez`: new

`int32_t setspritez(int16_t spritenum, int32_t x, int32_t y, int32_t z);`

Exactly `setsprite` (`build-sprites.md` 6) with step 2 replaced: the sector
is searched with `updatesectorz(x, y, z, ...)` from the sprite's current
sector instead of `updatesector`. The position is written first and stays
when no sector is found (return -1, lists unchanged); a different sector
found moves the sprite with `changespritesect` (head discipline: to the
head of the new list); the same sector moves nothing. Returns 0 otherwise.
`[static]` `[oracle sim/api/setspritez: 70,000 of 70,000]`. The game calls it
20 times `[static]`; GameSW's stand-in (PORT.md 3.8) is this rule.

`setsprite` with three integers is the engine's `setsprite` with a
position record `[oracle sim/api/setsprite: 70,000]`; a wrapper is enough.

### 3.3 Calls the engine already makes as the game needs them

- **Three-argument `dragpoint`** = `build-collision.md` 10 with flags 0
  `[oracle sim/api/dragpoint: 70,000]`. The game writes a wall point and
  then calls it in some places (PORT.md 4); the moved-wall announcement
  rule (`build_wall_moved`) is unchanged.
- **`inside`, `updatesector`, `updatesectorz` on overlapping sectors.** The
  rules of `build-collision.md` 5 and 6 hold unchanged where sectors overlap
  after the game's map start moves sector groups onto each other: no
  special case, the guess first, then its neighbours in wall order, then
  every sector from the highest index down; `updatesectorz`'s height test
  is inclusive at both ends `[oracle sim/api: 70,000 each, a sixth of the
  points in overlaps]`. With a negative guess the oracle's `updatesectorz`
  reads outside its tables; the engine keeps its rule (negative guess: step
  3) and the game must pass a valid sector (its calls pass the player's,
  a sprite's or an object's current sector `[static]`).
- **Sprite lists: insert at the head.** Discipline B of `build-sprites.md`
  5 with the free list reused last-freed first (the compatibility-mode
  variant), which `BUILD_LISTS_HEAD` implements `[oracle sim/api/
  spritelists: 70,000 chained records]`. Map load builds the lists as
  `build-sprites.md` 5's insertion in index order does; the game's own map
  start then frees and reuses slots (SOF 6). The game reads `statnum` to
  tell a free sprite, never `sectnum` `[static]`.
- **Object codes** of `getzrange` (`ceilhit`, `florhit`): 16384 + sector,
  49152 + sprite, as `build-collision.md` 2.5 `[oracle sim/api/getzrange]`.
  `hitscan` returns 0, or -1 when `sectnum` < 0, and reports through its
  outputs `[oracle sim/api/hitscan: 68,610 / 1,390 records]`; the game calls
  it in the older form with seven pointers, which a wrapper maps onto
  `hitdata_t`. `neartag` is called without a sprite filter and its return
  value is not used `[static]`. `rotatepoint` is called in the older
  pointer form `[oracle: equal]`.
- `clipmoveboxtracenum`: the game sets 1 around its sprite moves and puts
  back 3 `[static]`; the probes use both `[oracle]`.
- Alignment 48 sprites (voxel models in the map table, for example
  `TANK.MAP`): `hitscan`, `clipmove` and `getzrange` never consider them;
  `pushmove` considers no sprite `[static]` `[oracle sim/api: dmtank equal]`.
  The engine already gives these results but counts each as a domain fault
  (fatal in test builds). In the Shadow Warrior variant (3.6) they are
  ordinary input, not faults.

### 3.4 `clipmove`: two differences

**a. Return code.** The oracle engine keeps the code of a clip line in a
signed 16-bit value: the result is the object code of
`build-collision-clipmove.md` 1 read as a signed 16-bit number, that is
the code minus 65536: a wall w gives w - 32768 (-32768..-16385), a sprite i
gives i - 16384 (-16384..-1); 0 still means nothing was met `[oracle
sim/api/clipmove: 22,390 hit records, every one]`. The game classifies a
code by its bits 13-15 (sector 0x4000, wall 0x8000, sprite 0xC000; it makes
0x2000 + wall itself for a sky wall) and takes the index with its table-size
mask `[static]`, so both forms lead the game to the same actions. The
variant returns the signed form so that the codes the game stores (per
sprite, per player) equal the oracle's.

**b. Sector on the reversal exit.** `build-collision-clipmove.md` 3.3 ends
the slide loop early when a slide reverses against an earlier clip line and
then leaves `*sectnum` unchanged. The oracle engine instead searches the
sector at that moment with `updatesector(x, y, sectnum)` from the start
sector at the position reached, and returns; the final-sector search of
section 4 is still skipped `[static]`. On 1,648 of the 70,000 records the
engine's result kept the start sector where the oracle's did not; in every
one of them `updatesector` from the start sector at the recorded position
gives the oracle's sector `[oracle sim/api/clipmove]`.

**c. Clip line list.** The oracle engine's list holds 1,024 lines (further
lines are ignored), not 4,096 `[static]`. No probe record depends on it:
the engine's own peak was 1,766 lines in one call and every position
agreed `[oracle]`. The variant uses 1,024. Sector work lists: the oracle
engine's hold 1,024 sectors without a check, more than any Shadow Warrior
map has (951 at most `[data]`), so the 512 limit of `build-collision.md` 2.6
must not apply in the variant: a list never fills.

### 3.5 `neartag`: the Shadow Warrior variant

Differences from `build-collision-hitscan.md` 3, all needed together
`[static]` `[oracle sim/api/neartag: 70,000 of 70,000 with all of them,
69,381 with none]`:

1. `tagsearch` must be 1, 2 or 3; any other value (including 0 and every
   value with bit 2) ends the call with the outputs at their start values.
   There is no "no sprites" bit.
2. The wall facing test compares the two products
   (P1.x - xs)(P2.y - ys) and (P2.x - xs)(P1.y - ys) each wrapped to 32 bits
   (`build-collision.md` 2.2), not exact.
3. The segment intersection is half-open on both segments. With `den`,
   `nt`, `nu` of `build-collision.md` 4.3 (32-bit wrapping products): no
   point when `den` = 0; when `den` > 0 a point only if 0 <= `nt` < `den`
   and 0 <= `nu` < `den`; when `den` < 0 only if `den` < `nt` <= 0 and `den`
   < `nu` <= 0. The point is then 4.3's. So the search segment's end and the
   wall's end point P2 never intersect, and a zero numerator intersects
   whatever the sign of `den`.
4. Sprites: every tagged sprite of S, in chain order, of any alignment and
   any `cstat`, is tested as follows (not with the face test of section 4).
   All products and sums wrap at 32 bits; `scale` is `build-math.md`'s.
   - t = vx(x - xs) + vy(y - ys); the sprite is skipped unless t > 0.
     b = vx^2 + vy^2; skipped if b = 0.
   - Height: h = `tilesiz[picnum].y` x `yrepeat`; zb = z, plus 2h when
     `cstat` bit 7 is set, minus `picanm[picnum].yofs` x `yrepeat` x 4. The
     sprite is skipped unless zb - 4h <= zs <= zb.
   - Width: u = vx(y - ys) - vy(x - xs); ox = scale(vx, u, b), oy =
     scale(vy, u, b); the sprite is skipped unless ox^2 + oy^2 <=
     (wd^2) >> 7 with wd = `tilesiz[picnum].x` x `xrepeat`.
   - Point N = (xs + scale(vx, t, b), ys + scale(vy, t, b)); the sprite is
     taken only when |N.x - xs| + |N.y - ys| < |E.x - xs| + |E.y - ys|
     (strictly nearer than the current end E).
   - Taken: `neartagsprite` = the sprite, `neartaghitdist` =
     dmulscale(N.x - xs, c, N.y - ys, s, 14), E = N.

Everything else (start values, direction, flood order, the wall branch's
outputs, accumulation) is section 3's.

### 3.6 Selecting the variant

New in `build.h`, next to `build_set_spritelists` and with the same rules
(once at start-up, before the first map is bound; fatal when changed with
a map bound):

```c
enum { BUILD_VARIANT_BLOOD = 0, BUILD_VARIANT_SW = 1 };
void build_set_variant(int variant);
```

`BUILD_VARIANT_SW` changes exactly 3.3's alignment-48 counting, 3.4 a-c and
3.5; Blood selects `BUILD_VARIANT_BLOOD` (today's behaviour). Shadow
Warrior also selects `BUILD_LISTS_HEAD`.

### 3.7 Other engine names the game uses

From the inventory of the Build names the ported files call (game/sw on
`m9-gamesw`, comments removed) `[static]`, besides those above:

| Names | State |
|---|---|
| `getangle` (103 calls), `ksqrt` (28), `mulscale`, `mulscaleN` (N = 4, 6, 12, 13, 14, 15, 16, 17, 28), `dmulscale14`, `dmulscale16`, `tmulscale11`, `divscale16`, `divscale17`, `scale`, `klabs`, `ksgn` | in `build.h`; `ksqrt` equal below 2^31 (3.1) |
| `changespritesect` (36), `changespritestat` (4), `deletesprite` (3), `insertsprite` (1, the game checks the result is not -1) | 3.3 |
| `getzsofslope` (30), `getflorzofslope`, `getceilzofslope`, `alignflorslope`, `alignceilslope`, `nextsectorneighborz`, `clipinsideboxline`, `cansee`, `pushmove`, `getzrange`, `updatesector` | in `build.h`, measured equal (3.1) where probed |
| `sintable`, `randomseed`, `totalclock`, the six list arrays, `connecthead`, `connectpoint2`, `myconnectindex`, `numplayers` | in `build.h` |
| `gotpic`, `gotsector`, `show2dsector`, `picanm`, `tilesiz` (read under the older names `tilesizx`/`tilesizy`, PORT.md 3.12) | section 5 |
| `swapchar`, `swapchar2`, `copybuf`, `clearbufbyte` | byte helpers of the view code (tile rotation, buffers): plain C on the game side, no engine function |
| drawing, palette, `makepalookup`, `setpalettefade`, `setbrightness`, timer and video calls | view, front end (SpecSwView); fades 4.3 |

`makepalookup` runs only at boot `[static]`: its tables are data
(`docs/specs/sw-data.md` 2), nothing is built at run time.

## 4. Editions, level flow, palette fades (S13)

### 4.1 Editions

One game build serves three carts (D28). The game needs the cart's edition
at `game_init`; new in `eng.h`:

```c
/* The edition the pack was cooked for: 0 for a single-edition game; Shadow
 * Warrior 0 Shadow Warrior, 1 Twin Dragon, 2 Wanton Destruction, 3 Shadow
 * Warrior shareware. */
int32_t eng_edition(void);
```

The cook writes it into the pack. What the edition changes in the game
`[static]`: the level table (Wanton Destruction has its own titles, music
names and episode names over the same file names; Twin Dragon uses Shadow
Warrior's table with its own maps), the episode list, and messages. The
simulation itself has no edition test other than the shareware checks,
which apply only on the shareware cart (edition 3, `src-sw-shareware.md`;
Main, 2026-12-06: a run-time choice, not a separate build). Twin Dragon's level names come from
its data: `dragon/README.TXT` lists the 16 maps by slot `[data]`:

| Slot | File | Twin Dragon name |
|---:|---|---|
| 5 | `$WHIRL` | Home Sweet Home |
| 6 | `$TANK` | City of Dispair |
| 7 | `$BOAT` | Emergency Room |
| 8 | `$GARDEN` | Hide and Seek |
| 9 | `$OUTPOST` | Warehouse Madness |
| 10 | `$HIDTEMP` | Weapons Research Center |
| 11 | `$PLAX1` | Toxic Waste Facility |
| 12 | `$BATH` | Silver Bullet |
| 13 | `$AIRPORT` | Fishing Village |
| 14 | `$REFINER` | Secret Garden |
| 15 | `$NEWMINE` | Hung Lo's Fortress |
| 20 | `$VOLCANO` | Hung Lo's Palace |
| 21 | `$SHORE` | Prison Camp (secret level) |
| 23 | `TANK` | Ninja Training Camp (deathmatch) |
| 24 | `$DMWOODS` | The Morgue (deathmatch) |
| 25 | `$DMSHRIN` | Island Caves (deathmatch) |

Its episode starts at slot 5. The game's front-end functions
(`game_episode_count`, `game_level_map`, `game_level_title`, ...) answer
from these tables per edition. The cook also needs, as a resident resource
for the game, the 768-byte base palette of `PALETTE.DAT` (6-bit RGB): 4.3.

### 4.2 Level flow

The engine's model is Blood's: the game reports a stop after a game tick
(`game_stop_info`: next map by name) and the engine loads it
(`b64_play_carry`). Shadow Warrior's exits name the next level by slot
number from the map's own data or go to the next slot; the game turns the
slot into its file name through its table `[static]`. The four Wanton
Destruction maps outside the table (`WDCTF`, `WDDM01`-`WDDM03`,
`docs/specs/sw-data.md` 6) are entered only by name. Nothing new in the
engine.

### 4.3 Palette fades

The game's flashes (damage red, pickup, flash bomb white, gas green,
night vision and diving tints) are simulation state per player: a start
colour (an index into the base palette) and an amount that the game lowers
over time `[static]`. The original changes the 8-bit palette; its own
true-colour path draws the same state as a fade towards the start colour,
which is what the N64 can draw: the full-screen tint of `game_view_t`
(`tint_r`, `tint_g`, `tint_b`, `tint_a`, `blood-view.md` 4.4), with
`[static]`:

- colour = 4 x the base palette's 6-bit (R, G, B) of the start colour;
- amount a (game state): no tint when a <= 0;
- k = clamp(32 - |a|, 0, 31); `tint_a` = 4 x ramp[k], with ramp =
  64, 60, 56, 52, 48, 44, 40, 39, 38, 38, 37, 36, 35, 34, 34, 33, 32, 31,
  30, 30, 29, 28, 27, 26, 26, 25, 24, 20, 16, 12, 8, 4 (out of 256: the
  original blends by ramp[k] / 64);
- the long tints (under water, night vision) hold the amount at 1000 after
  the first frame; the original's true-colour path keeps the tint set at
  their start (k = 31, alpha 16) for as long as they last.

`setpalettefade` is called by the game only to remove the fade (all
arguments 0) `[static]`: no tint. No new engine function.

## 5. Tile table writes and drawn-tile bits (S14)

### 5.1 `picanm` written during play

The game clears the animation type (`picanm[t].sf` bits 6-7) of the tiles of
keys, key statues and some items when it spawns them, and of the first
frame of sprites it starts animating itself, so that the engine does not
animate them as well `[static]`. Measured against the ART files: in the
`swbullet` snapshots the types of 7 tiles are cleared at tick 0 (1400, 1441,
4096, 4768, 4792, 4816, 4840), 9 at tick 300 (+2102, 4116) and 13 at tick
600 (+3100, 3888, 3896, 3904); `$YAMATO` has 3 at its start (1400, 1580,
4096). No other field changes `[oracle sim/snap, fixtures/sw/snap]`. (Tiles
340 and 3831 have size 0 x 0 in every snapshot against 128 x 128 in the ART
files: the mirror and camera tiles, view state, SpecSwView's.)

Requirements:

- The renderer reads `picanm` live for every drawn surface and sprite at
  draw time (`build-tiles.md#animateoffs` with the live record). A cooked
  or cached choice of animation frame must not outlive a write. The engine
  already reads it live for sprites and the animation rule; cooked static
  lists that bake "animated" at load must re-check the live type.
- Saves carry the difference: every `picanm` record that differs from the
  cooked table (tile number and record), written back by a load before the
  first draw. The original saves the whole table `[static]`.
- `picanm` is not part of the state hash (OF 8.4 does not hash it); the
  game's hash may include the changed records.

### 5.2 `gotpic` and `gotsector`

View state only: every reader is view code `[static]`:

| Reader | Bits | When |
|---|---|---|
| mirrors and TV cameras | the mirror label tiles (6000 + mirror number) and each camera's tile | at the start of the frame's view: bits set by earlier frames; the game clears what it handles |
| floor-over-floor views | tile 2356 (the openings' tile) | while choosing the view, start of frame; tested and cleared |
| the lava and slime animation | tile 2305 | after the frame's 3D view; tested, cleared, then the tile's pixels are regenerated (view only) |
| the 2D map | `gotsector` | drawing the map |

Requirements: the renderer sets the `gotpic` bit of every tile it draws
(walls, floors, ceilings, masked walls, sprites, sky, 2D) during the frame,
before `game_draw_2d` of that frame; bits stay until the game clears them.
`game_view` sees the bits of earlier frames, `game_draw_2d` those of the
current 3D view as well. Tile numbers reach 6143 (the game's tile table
size): the run-time mirror labels 6000-6063 lie above the ART files' last
tile (5631 `[data]`), so `gotpic`, `picanm` and `tilesiz` must cover
0..6143 for Shadow Warrior. Whether a surface drawn with tile 2356, whose
ART entry is 0 x 0, marks its bit is S4/S5's (SpecSwView). `gotsector` is
set for every sector drawn, as today. Neither enters the state hash.

## 6. Game state memory (S16)

### 6.1 Measurement

The oracle counts what the game holds through its four allocation
functions (allocate, allocate zeroed, resize, free), with the sizes kept in
a table on the side (the allocations themselves unchanged). Every map of
the three games, 3,000 game ticks of zero packets from the map start
(`manifest/heap.json`) `[oracle]`. Host x86-64: pointers are 8 bytes there,
so the per-sprite game record is 384 bytes against 288 on the cart (GameSW,
`-m32`), and the per-sector record 28 on both.

| Game | Worst map | Sprite records, start -> peak | Blocks at peak | Bytes at peak, host | Cart estimate |
|---|---|---|---:|---:|---:|
| Shadow Warrior | `$DOZER` | 858 -> 897 | 1,526 | 382,287 | 296,175 |
| Shadow Warrior | `$YAMATO` | 775 -> 867 | 1,541 | 371,251 | 288,019 |
| Twin Dragon (its 16 maps) | `$TANK` | 238 -> 400 | 622 | 187,121 | 148,721 |
| Wanton Destruction | `$DOZER` (the same file) | 858 -> 897 | 1,526 | 382,287 | 296,175 |

Cart estimate = host peak - sprite records x (384 - 288); the remaining
blocks are counted at their host size, an upper bound. The most blocks at
once: 1,546 (`$YAMATO`, Wanton Destruction's table). Scripted play changes
little: `$BULLET`, 600 ticks of the `swbullet` packets (firing, 2 kills)
against 600 ticks of zero packets: 203,730 against 196,890 bytes, 429
against 413 sprite records `[oracle]`.

**Unresolved:** GameSW measured 445,055 bytes with 834 sprite records on
`$YAMATO` in the port (PORT.md 5). The oracle's game allocations there are
about 288 KB on the cart's sizes. The 157 KB difference is in what the
port counts (for example memory its stand-ins allocate where the original
used the engine's or the C library's own) and must be identified by the
game side before the row is fixed; if it is game state, the numbers below
grow by it.

### 6.2 The pool

- The game's records are freed and reused all through play (projectiles,
  effects, items), so the game runs its own allocator inside its row; the
  engine's `eng_game_state_alloc` stays a bump allocator that the game calls
  once at `game_init` for the whole region. Allocator overhead (block
  headers) counts in the row: 1,546 blocks x 8 bytes = 12.4 KB at most;
  fixed slots for the 288-byte sprite records have none.
- **Dynamic budget per cart: 320 KiB** (327,680 bytes) for the Shadow
  Warrior and Wanton Destruction carts: 10.6% over the worst estimate,
  which covers headers and the play margin above. **Twin Dragon: 192 KiB**
  if its cart carries only its own 16 maps; 320 KiB if it also carries
  Shadow Warrior's maps for the other slots (`$DOZER` among them).
- **Static tables** the game moves out of its image into the same row
  (player records without the PC sync and packet queues, about 23 KB;
  sector objects 121 KB; others as GameSW measures, PORT.md 5) are added
  to the row at their built size; the build checks them as it checks the
  image row.
- **Failure:** an allocation the row cannot satisfy is a fatal error naming
  the pool (`sys_error`, the QR crash record), with the size asked, the
  bytes live and the row's peak, in every build, as for every engine pool.
  No record is dropped silently. The original ends the game on the same
  condition `[static]`.
- Thin mode (D26) resets the row (`game_set_mode`): the allocator is set
  up again there.

## 7. What is new for the engine

| Item | Where | Section |
|---|---|---|
| `game_decl_t`, `game_declare` | `game.h` | 1.1 |
| game ticks at the declared rate, 1, 1, 2 per engine tick at 40 Hz; routes and traces in game ticks | play loop, scenes | 1.2 |
| `eng_view_frac` | `eng.h` | 1.4 |
| `game_input_t.item`, `packet_bytes`, `packet`; `GAME_IN_AIMUP`, `AIMDOWN`, `CRAWLLOCK`, `RUNLOCK`, `WEAPONMODE` | `game.h` | 2.2 |
| press actions on the first game tick of an engine tick | input | 2.3 |
| `GAME_PAD_SW` table | `b64_input_game`, `docs/controls.md` | 2.4 |
| `setspritez` | `build.h` | 3.2 |
| `build_set_variant`: clipmove signed codes, reversal-exit sector, 1,024 clip lines, no 512-sector cap, neartag variant, alignment 48 without faults | `build.h`, `engine/world` | 3.4-3.6 |
| `eng_edition`; base palette as a resident resource | `eng.h`, cook | 4.1 |
| live `picanm` for every draw; `picanm` differences in saves | renderer, save | 5.1 |
| `gotpic` for every drawn tile; tile tables to 6143 | renderer, tile tables | 5.2 |
| per-cart game state row (dynamic 320 / 192 KiB plus statics), fatal on overflow | memory table | 6.2 |

Already as needed: three-argument `setsprite` and `dragpoint` (wrappers),
`inside`, `updatesector`, `updatesectorz` with overlapping sectors, the head
list discipline, `getzrange`, `hitscan`, `pushmove`, `cansee`, the math,
`totalclock` owned by the game, the screen tint.

## 8. Not settled

- The 157 KB difference between the port's and the oracle's allocation
  counts (6.1): the game side to identify; the row waits for it.
- Whether the Twin Dragon cart carries Shadow Warrior's maps for the slots
  Twin Dragon does not replace (6.2 budget, 4.1 episode list): Main and the
  cook.
- The pad table (2.4) is a proposal on the original's key functions, not a
  measurement; it wants a play check on the cart as Blood's had.
- Online timing at 40 Hz (server tick, usercmd rate) belongs to S15.
