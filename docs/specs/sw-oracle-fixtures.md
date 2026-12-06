# Shadow Warrior oracle fixtures

The fixtures the Shadow Warrior oracle (D28) produces, for the game side
(`game/sw`) and the clean side. Written by Main from the dirty side's
oracle documentation. Layouts shared with Blood are given by reference to
`docs/specs/oracle-fixtures.md` (OF below). Names of player fields (section
5) are this document's own; Build API names are used as OF uses them.
Every fact here is [oracle] unless tagged otherwise.

## 1. Settings a port mirrors

| Setting | Value |
|---|---|
| tick rate | 40 ticks per second; `totalclock` is 3 x ticks done before and after every tick |
| simulation step | one game tick per tick, fed one input packet per player (section 3); the clock is never read from the host |
| skill | 2; auto-aim on, auto-run off, mouse aiming off |
| sound | music and effects silenced; no sound state reaches the trace |
| sprite pool | 4,096 slots (the original game's limit for map version 7). Free slots are handed out lowest index first and reused last freed first, so a smaller pool changes nothing until it runs out |
| `char` | plain `char` is unsigned, as in the Blood oracle; the packet's turn and pitch fields are explicitly signed (section 3) |
| level exits | ignored and counted, so a run stays on its map; no set exits |
| multiplayer | one process, local players inserted as the game's own multiplayer menu does; no network code runs. Deathmatch has no monsters |
| C library generator | seeded with 1 just before the map loads; it feeds only sound choice, view shake, lava animation and menus (and AI bot players, which no set uses), so it is not simulation state and not exported |
| game generator | `krand` (`randomseed`, 16 bits) is the simulation's generator. It is 17 at tick 0 of every set (the game resets it at the end of map start) |

The renderer is the classic 8-bit software renderer. Data files are the
user's (`$B64_WORK/data/sw`); each manifest records the SHA-256 of every
data file read, and each capture checks the loaded map's CRC-32 and size.

## 2. Tree

`$B64_WORK/fixtures/sw/`:

| Kind | Path | Content |
|---|---|---|
| manifests | `manifest/<set>.json` | oracle revision, build flags, data hashes, settings, per capture its input files, map-start state (counts, settings, map CRC and size, start positions), end state (health, deaths, kills, `krand` draws, last hashes) |
| packets | `input/<set>-<run>-p<n>.txt` | player n's input packets, tick by tick: **the replay input** |
| snapshots | `snap/<set>/<run>-t0.snap`, `-t300`, `-t600` | world tables at ticks 0, 300, 600 |
| trace | `trace/<set>/<run>.trace` | every tick (section 4) |
| hashes | `trace/<set>/<run>.hashes` | text, one line per record: `tick statehash worldhash`, 16 lower-case hex digits each |
| shade rows | `shade/bullet.shaderow`, `manifest/shade.json` | `docs/specs/sw-data.md` 3 |

Sets (600 ticks each):

| Set | Game | Map | Players | Sectors / walls / live sprites at tick 0 | End | Last state hash |
|---|---|---|---|---|---|---|
| `swbullet` | Shadow Warrior | level 1, `$BULLET.MAP` | 1 | 486 / 3314 / 788 | alive, health 35, 2 kills; peak 865 live sprites | `3ef39af0e4152cb1` |
| `tdwhirl` | Twin Dragon | level 5, `$WHIRL.MAP` from `dragon/` | 1 | 748 / 6161 / 418 | killed between ticks 400 and 500; the run continues through the death sequence | `b29eefe49fd7dc64` |
| `wtwhirl` | Wanton Destruction | level 5, `$WHIRL.MAP` from `WT.GRP` | 1 | 622 / 4536 / 678 | alive, health 100 | `53e3058fcd7397e9` |
| `dmtank` | Shadow Warrior deathmatch | level 23, `TANK.MAP`, respawn on, no monsters, no limits | 2 | 151 / 1622 / 238 | player 0 dead by its own hand (kills -1), player 1 health 94; peak 439 live sprites | `620b1de64b4c3250` |

Twin Dragon and Wanton Destruction start at level 5 because their levels 1
to 4 are Shadow Warrior's own maps (`$BULLET.MAP` is byte-identical in both
GRPs). Twin Dragon runs as Shadow Warrior with its loose files from
`dragon/` found before the GRP's entries.

The packets were produced from scripted play: idle, walking, running,
strafing, weapon key 2, firing, running jumps, crouch-walking, looking up,
down and centring, walking while pressing operate, turning 180, running
while firing and turning. In `dmtank` the players turn to face each other
before firing.

Checks made by every capture: a second run fed only the recorded packets
gives a byte-identical trace; every record's state hash is recomputed; the
packet files equal the trace's inputs; the snapshots agree with trace
records 0, 300 and 600 and all their sprite lists walk. Two fresh captures
of every set equal the fixture tree file by file.

## 3. Input packets (`input/*.txt`)

Text; `#` starts a comment. Each line is `count vel svel angvel aimvel
bits` and applies for `count` ticks. This is the game's own per-tick input
packet, put into the player's input queue once per tick:

| Field | Type | Meaning |
|---|---|---|
| `vel`, `svel` | i16 | momentum along world x and world y (not forward and strafe; the game turns the player's forward and strafe input into world axes with the player's angle before the packet is made) |
| `angvel` | i8 | turn |
| `aimvel` | i8 | pitch change |
| `bits` | i32 | buttons: bits 0-3 weapon key + 1 (0 none); 4-6 inventory hot key + 1; 8 centre view; 12 look up; 13 look down; 16 run; 17 fire; 18 operate; 19 jump; 20 crouch; 25 turn 180; 31 space bar (set with operate) |

A port replays a set by queueing these packets, one per player per tick,
with the settings of section 1.

## 4. State trace (`.trace`)

Little-endian, no padding. The record structure is OF 8 with the
differences below.

Header, 32 bytes: `B64T`, i32 version **2**, i32 `numsectors`, i32
`numwalls`, i32 NP = 48 x players, i32 sprite block size 64, i32 R = records
(ticks + 1), i32 NI = 5 x players.

Record k (record 0 is the state at map start; the sprite, sector and wall
parts list only what changed since the previous record, and record 0 lists
everything):

| Part | Type | Content |
|---|---|---|
| tick | i32 | k |
| input | NI x i32 | per player the packet consumed in tick k: `vel`, `svel`, `angvel`, `aimvel`, `bits` (zero in record 0) |
| players | NP x i32 | 48 fields per player (section 5) |
| generators | u32, i32 | `krand` draws since map start, `randomseed` |
| live | i32 | L = live sprites (`statnum` < 1024) |
| changed | i32 C, then C x 64 bytes | new or changed sprite blocks in ascending index: i32 index, the 44-byte sprite record (OF 5), i32 x, y and z movement of the sprite's game record, i32 health of its game record (-1 when it has none) |
| removed | i32 D, then D x i32 | indices no longer live, ascending |
| sectors | i32 S, then S x 16 bytes | i32 index, i32 `ceilingz`, i32 `floorz`, i16 `ceilingheinum`, i16 `floorheinum` |
| walls | i32 W, then W x 12 bytes | i32 index, i32 `x`, i32 `y` |
| state hash | u64 | FNV-1a 64 over: tick, the player fields, the two generator words, L, every live sprite block in ascending index, every sector's four values, every wall's x and y (the rule of OF 8.4). The input is not hashed |
| world hash | u64 | FNV-1a 64 over the engine tables in full: every sector record, every wall record, every live sprite as i32 index + 44-byte record (ascending), `headspritesect[0..numsectors-1]` and `headspritestat[0..1024]` (i16 each), then for every live sprite in ascending index its `prevspritesect`, `nextspritesect`, `prevspritestat`, `nextspritestat` (i16), then the free list walked from its head |

Sector (40 bytes), wall (32 bytes) and sprite (44 bytes) records are OF 5's,
with `filler` where Blood has its fog and blend bytes.

## 5. Player fields (48 x i32, in this order)

| # | Field | # | Field |
|---|---|---|---|
| 0-2 | x, y, z (Build units) | 20 | flags 2 |
| 3 | angle (0-2047) | 21 | health (the player sprite's game record) |
| 4 | sector | 22 | maximum health |
| 5 | view pitch (100 = level) | 23 | armour |
| 6 | view pitch base | 24 | weapons held (bit mask) |
| 7 | view pitch offset | 25 | current weapon (the player sprite's game record) |
| 8, 9 | velocity x, y | 26 | weapon type |
| 10 | jump speed | 27 | first weapon type |
| 11 | jump count | 28 | selected inventory item |
| 12 | vertical speed | 29 | keys held (bit k = key k) |
| 13 | ceiling height found over the player | 30 | kills |
| 14 | floor height found under the player | 31 | time left under water |
| 15 | sector of that floor (-1 none) | 32 | player sprite index |
| 16 | sector of that ceiling (-1 none) | 33 | view bob height |
| 17 | sprite under the player (-1 none) | 34-47 | ammunition of weapons 0 to 13 |
| 18 | sprite over the player (-1 none) | | |
| 19 | flags | | |

## 6. Snapshots (`.snap`)

OF 5's `B64S` version 1 layout, with these header differences:
`MAXSECTORS` 4096, `MAXWALLS` 16384, P = the sprite pool (4096); offset 48
holds `krand` draws since map start (Blood: its own generator's state);
offset 52 holds `totalclock` (3 x tick); offset 68 (engine compatibility
number) is 0. Tile records come from the ART files' animation fields (byte
7: speed in bits 0-3, type in bits 6-7).

**The free list at tick 0 does not start after the map's sprites.** Map
start frees and reuses slots: in `swbullet` 788 sprites are live, the
highest live index is 1057, and the free list starts at 904. A port must
build its sprite lists exactly as the game does, or every later sprite index
differs.
