# Shadow Warrior: saved games (S17)

What a Shadow Warrior save must hold, how the cart stores it, how large it
is, and the fixtures that prove a port's save (D28). Written by SpecSwSave
(dirty side) from the game reference, the reference engine the oracle is
built on, and new oracle measurements. Tags as in `docs/PROVENANCE.md` 6.

"The oracle" is the Shadow Warrior oracle of
`docs/specs/sw-oracle-fixtures.md` (SOF below), with patch
`test/oracle/patches/sw/0040` (job commands in `test/oracle/sw/USAGE.txt`).
"The reference" is the game reference the oracle is built from. "Blood's
save" is `docs/formats/n64-save.md` (NS below). "Game tick" is one 40 Hz tick
of Shadow Warrior's simulation (`docs/specs/sw-sim.md` 1). Records are named
by role: the **sprite record** (the game's record attached to a sprite), the
**sector record** (the game's record attached to a sector), the **player
record**, **sector objects** (groups of sectors moved as one: vehicles,
platforms), **tracks** (the paths they follow), the **weapon pictures** (the
game's list per player of 2D pictures: weapon, hands, status bar parts),
the **sector animations** (values the game moves towards a goal: floors,
ceilings, heights).

**Fixtures** (`$B64_WORK/fixtures/sw/save/`, made by `test/oracle/sw/save.py`):

| Path | Content |
|---|---|
| `input/<set>-<run>-p0.txt` | the packets played (SOF 3 format): the replay input |
| `trace/<set>/<run>.trace`, `.hashes` | the uninterrupted run, every tick (SOF 4 layout; `.hashes`: `tick statehash worldhash`) |
| `stream/<set>/<run>-t<tick>.sws` | the oracle's measurement stream (section 6.1) at the save points; `t0` is the base (map start) |
| `manifest/save.json` | per set: map, game, ticks, god switch, data hashes, the oracle's patches and binary hash; per save point: the reference's stream bytes, the measurement stream's bytes, changed bytes and coded payload, its sections, and every load check's result |

## 1. What the reference saves

The reference writes one file per save through the engine's compressing
file writer `[static]`. Its content, in order `[static]`:

| # | Part | Kind |
|---|---|---|
| 1 | game version, description, level number, skill | header |
| 2 | a 160 x 100 picture of the view | menu |
| 3 | player count, local player, the connection list | game |
| 4 | per player: the player record, whole, except that the pointers to weapon pictures are replaced by their positions in the player's list, then 14 pointer members as registry symbols (section 3) | game |
| 5 | per player: the weapon pictures in list order, each the whole record with its sibling pointer as a list position and 7 pointer members (plus one per overlay) as registry symbols, then -1 | game |
| 6 | `numsectors` and the sector table | engine |
| 7 | per sector: its index and its sector record, or -1 when it has none | game |
| 8 | `numwalls` and the wall table | engine |
| 9 | every sprite whose `statnum` is not `MAXSTATUS`: its index and its record; then -1 | engine |
| 10 | `headspritesect`, `prevspritesect`, `nextspritesect`, `headspritestat`, `prevspritestat`, `nextspritestat`, whole | engine |
| 11 | per sprite with a sprite record: its index, the record, its per-wall shade array, its rotation record with the two original-position arrays, 18 pointer members as registry symbols; then -1 | game |
| 12 | the sector object table (20 entries) and per entry 3 functions and 2 pointers as registry symbols | game |
| 13 | the floor-wave, wall-wave and spring-board tables; the map's x/y bounds | game |
| 14 | the track table and every track's points | game |
| 15 | the local player's last input (the PC input packet and three of its fields kept apart) | PC input |
| 16 | the map file name, the viewed player, the game's tick counter (3 per tick) | game |
| 17 | the sector animations: count, then each record, its target as an owner (sprite or sector record and byte offset) or a registry symbol, its callback and callback data as registry symbols | game |
| 18 | `totalclock`, `numframes`, `randomseed`, `numpalookups`, the normal and current `visibility`, `parallaxtype`, `parallaxyoffs`, `pskyoff`, `pskybits` | engine |
| 19 | the screen border state | view |
| 20 | the every-2nd/4th/8th tick phases | game |
| 21 | the view interpolation tables (positions before the last tick and their targets as registry symbols), long and short | view |
| 22 | the four parental-lock lists of original tiles | game (parental lock) |
| 23 | the mirror and camera table, its count, whether a mirror is in view | view (set at map start; the view code changes the camera states while drawing) |
| 24 | six queues of recycled sprites (thrown stars, bullet holes, wall blood, floor blood, generic, Lo Wang heads) with their heads | game |
| 25 | play time, the number of killable actors | game |
| 26 | the multiplayer settings | game |
| 27 | the level's song name | music |
| 28 | the 768-byte palette and the brightness-adjusted palette | view |
| 29 | the game settings record (options) | options |
| 30 | `picanm`, the whole table | engine (the game writes it, `sw-sim.md` 5.1) |
| 31 | the secrets found; `show2dwall`, `show2dsprite`, `show2dsector` (the 2D map's seen bits) | game, 2D map |
| 32 | the bunny count | game |
| 33 | the user map's name, the god switch | game |
| 34 | the three boss-seen flags and the three boss sprite numbers | music (`sw-audio.md` 6) |

Not in the save `[static]`: the C library generator (draw and sound code
only, SOF 1), sound voices and their handles, the network and input queues
of the player record, the prediction state, the view's camera
interpolation fraction.

## 2. What the reference's load does besides reading

After reading, the reference `[static]`:

- rebuilds every sector object's list of sector pointers from its sector
  numbers, and the weapon-picture pointers from their list positions;
- **resets its timing state**: `randomseed` to 17, the game's tick counter
  (part 16) and `totalclock` to 0, the every-2nd/4th/8th tick phases to
  0, 1 and 2, its loop counter to 0; it keeps the play time;
- empties the network and input queues;
- per player: the talking state off, no talk sound, the flash start
  colour 0 (`sw-sim.md` 4.3); re-applies the diving and night-vision
  palettes;
- keeps the current sound options (effects, music, ambient, volumes) over
  the saved ones;
- restarts the level's song and, with the ambient option on, the ambient
  sounds (`sw-audio.md` 4 and 6).

The timing reset changes the simulation. The tick counter drives the
bobbing of sector objects `[static]`, the phases decide which actors and
effects run on a given tick `[static]`, and `randomseed` is the
simulation's generator (SOF 1). Measured: loaded over a fresh map start in
a new process, the reference's own load gives a state hash that differs
from the uninterrupted run from the first tick after the load in every set
(6 of 6 sets); putting back `randomseed` alone gives equal hashes for 300
ticks on `swbullet` and `wtwhirl` but differs one tick after the load on
`tdwhirl`; putting back `randomseed`, the tick counter, the three phases
and the loop counter gives equal state and world hashes for every tick
after every save point of section 7 `[oracle save/manifest]`.

**Rule (as D19 for Blood).** A port's load restores the saved state
exactly: the ticks after a load equal an uninterrupted run. It restores
`randomseed`, the game's tick counter, the phases, the play time and
`totalclock` (3 x the ticks at the save, `sw-sim.md` 1.3) as saved and does
none of the reference's timing reset. Sound and music restart as
`sw-audio.md` says (not simulation state). The flash start colour is a
player-record member and is restored as saved: the reference's reset of it
changes only the tint drawn after the load and whether ending night vision
clears the tint amount `[static]`; neither reaches the state hash
`[oracle save/manifest]`. `game/sw/PORT.md` records the difference.

## 3. Pointers and the state registry

The player record, the sprite record, the weapon pictures, the sector
objects and the sector animations hold pointers: to the game's constant
tables (actor states, state groups, action sets, personalities, attributes,
weapon-picture states), to functions (an actor's action, a player's
movement mode, a weapon picture's function, a sector object's animators,
an animation's callback), to engine records (sprites, sectors, walls), and
to other game records `[static]`.

The reference turns them into symbols through its **state registry**
`[static]`: every game source file that owns saveable things has two
tables, the functions and the data objects (each a base address and a
size) a save may point at; a fixed list of 35 such files orders them (670
functions and 982 data objects in all). A function is saved as (file number
in the list + 1, entry number), a data pointer as (file number + 1, entry
number, byte offset inside the entry), a null pointer as file 0. One file's
data entries are the engine tables `sector`, `sprite` and `wall`, so
pointers to engine records are data symbols too `[static]`.

**The reference's registry is incomplete.** Four functions a weapon
picture may run are in no table: the sword's and the fist's motion blur,
the suicide animation and a special retract of the twin Uzis `[static]`. A
save made while one runs writes nothing usable and reports "There was a
problem saving" `[static]`; measured: `$YAMATO` long play at game tick 3,000
(a sword blur on screen) `[oracle]`. Patch 0040 adds the four to the
oracle's table (no simulation change); after that no measured save of
section 7 has a pointer outside the registry (`unresolved 0`) `[oracle]`.
A port's registry (or whatever replaces it) must cover every function and
data object a saved pointer can hold, these four included.

Rules for a port (pointer values are not portable: ROM builds move code
and data, the cart's pointers are 4 bytes against the PC's 8):

- Every pointer member is saved as a token naming its target, never as an
  address. Engine records by index; sprite records by their sprite's
  index; sector records by sector index; player records, sector objects and
  tracks by index; a weapon picture by (player, position in that player's
  list); functions and constant data by registry symbol.
- A data symbol's offset counts whole elements of the entry (a state, a
  pointer of a state group), not bytes, so that it does not depend on the
  machine's record sizes; a pointer to a member of a record (a sector
  animation's target: a sector's `floorz` or `ceilingz`, a sprite's `z`, a
  height member of a sector object, a sprite record or a sector record
  `[static]`) names the record and the member (its number in declaration
  order).
- A save holds a fingerprint of the registry (the number of entries per
  file in list order, or a hash of the symbol names); a load whose
  fingerprint differs from the running ROM's is refused by the game
  (`game_load` returns non-zero), as NS 3.1 refuses another cart's save.

## 4. What a save must hold

Everything the simulation reads after the load, which is (section 1, with
the PC and view parts left out) `[static]` `[oracle save/manifest]`:

| Part | Note |
|---|---|
| the world tables: sectors, walls, sprites (all `numsectors`, `numwalls` and the sprite pool), the six list arrays | as Blood's (D19); free sprite slots are free records (section 5.3) |
| `randomseed` | the simulation's generator |
| the game's tick counter, the every-2nd/4th/8th phases, the loop counter, play time | section 2; `totalclock` follows from the tick count |
| the player records, all members but the PC network and input queues and the prediction state | incl. the last input packet and the per-player "acted on" bits (`sw-sim.md` 2.1) |
| the weapon pictures of every player, in list order | the list order is state: the pictures run in that order |
| the sprite records with their per-wall shade arrays and rotation records | |
| the sector records | |
| the sector objects (the ones the map set up) | their sector pointer lists are rebuilt from the sector numbers |
| the floor-wave, wall-wave and spring-board tables, the map bounds | |
| the tracks and their points | |
| the sector animations | count and records |
| the six sprite queues and their heads | |
| the mirror and camera table and count | cameras turn during play `[static]` |
| killable count, secrets found, bunny count, god switch, the multiplayer settings, the options the simulation reads (auto-aim) | |
| the three boss-seen flags and boss sprite numbers | music after a load (`sw-audio.md` 6) |
| the actor-check phase counter and the footprint side | two level globals the reference's save leaves out (section 9): each new enemy takes the next phase of its 360-tick check for seeing a player; each new footprint takes the next side and is mirrored on the left one `[static]` `[oracle]` |
| the level (slot) and its song | the cart plays the slot's track (`sw-data.md` 7); a name is not needed |
| the `picanm` records that differ from the cooked table (tile number and record) | `sw-sim.md` 5.1; written back by a load before the first draw |
| `visibility` and the normal visibility | the flash bomb and night vision change them `[static]` |
| the 2D map's seen bits | for the 2D map; not simulation |

Not needed on the cart: the view picture (part 2), the PC input parts (15),
the connection list beyond the player count, the screen border (19), the
view interpolation tables (21: a port rebuilds them at the first tick after
the load; the view then shows no movement for one frame), the parental-lock
lists (22: the cart has no parental lock), the palettes (28: cooked), the
sound options (29: the engine's), `numframes`, `numpalookups` and the sky
values (cooked, `sw-view.md` sky), the map and user map names (the save
info names the map).

### 4.1 A new sprite keeps its slot's `filler` byte

Every sprite the game creates goes through one routine that sets every
field of the engine's record except `filler` `[static]`. A new sprite
therefore keeps the `filler` byte the slot's last occupant left; unlike
Blood (`build-world.md` "Free slots and saved games"), what a free slot
holds does reach a new sprite. The game reads `filler` only on
capture-the-flag map sprites (a score counter) `[static]`, so the
simulation does not depend on it, but the state hash covers the sprite
record (SOF 4), so a port must keep it to stay equal to the oracle.
Measured: loaded with every free slot's `filler` as at map start,
`swyamato` after 9,000 differs at tick 9,017 in the `filler` of sprite
1,977 (a new sprite in a slot used before) and in nothing else, for 54
ticks; with the free slots' `filler` put back it is equal at every tick
`[oracle save/manifest]`. So a save keeps, of every free sprite slot,
`filler`, `sectnum` and `statnum` (5.3).

## 5. The cart design

### 5.1 Blood's scheme, unchanged

The engine's save path is Blood's (NS 3), with no new engine call:

    payload = encode(F(S XOR B))

S is the game's stream at the save (`game_save`), B the stream the cart
rebuilds from the pack after `game_new(episode, skill)`, the map load and
`game_map_start` (the base), F clears the free records (5.3), and the
encoder is the engine's LZ and range coder. The copy goes to one of the 2
FlashRAM slots of at most 3 sectors (payload at most 49,024 B; up to
16,256 B one sector, up to 32,640 B two). Load decodes, rebuilds B, XORs
and calls `game_load`.

The base must be byte-identical whenever it is rebuilt, whatever was played
before (NS 3.1, Blood's `--reset` gate). For Shadow Warrior that includes
the `picanm` table: the reference keeps its tile-type clears for the whole
program run across maps `[static]`, so a port resets `picanm` to the cooked
table before a map starts (or saves the whole difference against the
cooked table, which a load writes over every tile, and resets the rest).

### 5.2 The game's stream

The stream is the game's own layout (`game_save`, `game_save_sink`,
`game_load`; `include/b64/game.h`). For the XOR against the base to be
mostly zeros, every part must sit at the same byte position in S and B:

- fixed-size parts first, sized by the map (`numsectors`, `numwalls`, the
  sprite pool) or by constants, never by what is alive;
- the sprite records in a **pool of fixed slots**: the stream holds the
  slot array and, per sprite, its slot number (-1 none). A record keeps
  its slot while it lives. Saving the records of live sprites one after
  another moves every later byte when one is created or deleted, and the
  difference then runs to the stream's end. The slot count is the pool's,
  fixed per cart (section 6 measures the peak);
- parts whose length changes with play last: the per-wall shade and
  rotation arrays (their lengths are set at map start), the track points,
  the weapon pictures (the list grows and shrinks with weapon changes),
  the `picanm` differences;
- pointers as tokens (section 3), 4 bytes each on the cart.

### 5.3 Free records

`game_save_tables` and `game_save_free` (NS 3.1) list, for Shadow Warrior:

| Table | Record | Kept from S when free |
|---|---|---|
| the sprite table | 44 B | `sectnum`, `statnum` (as Blood's) |
| the sprite-record slots | the record | nothing |

A free sprite slot or sprite-record slot then costs nothing when it was in
use at the save and not at map start, or the reverse. Not hashed: a free
record's content (`game_state_hash` covers live records only).

### 5.4 Room in the arena

S lives in the tile cache's arena while it is XORed and coded (NS 3.3),
with the codec's work area (32,768 B, `B64_SAVE_CODEC_WORK`) and the
payload (up to 49,024 B) beside it: S may be at most the arena less
81,792 B. Section 6.2 measures S in the oracle's layout and the parts a
port's layout changes.

### 5.5 The save info

The info block is NS 3.1's. Its time field (offset 20) counts the game's
ticks, which are 40 Hz for Shadow Warrior (`game_decl_t.tick_hz`); the slot
list converts with the declared rate. The level field is the level's slot
in the edition's table (`sw-sim.md` 4.1) or 255 for a map outside it. The
cart id keeps a save on its own cart (SW, TD, WT).

A save is offered in single player only (NS: `game_save` refuses in a
match, as Blood's).

## 6. Measured sizes

### 6.1 The measurement stream

The oracle writes its own stream at fixed positions by the rules of 5.2
(`savebase`, `savestream`; patch 0040): header and globals (generator,
timing state, level globals, queues, mirror table); players; sectors;
sector records (a present byte and the record per sector); walls; the
sprite pool (4,096); the lists; per sprite its record slot; 1,280 record
slots; the 20 sector objects; the wave and spring-board tables; tracks;
the 256 sector animations; the 2D map bits; then the variable parts
(per-wall shade and rotation arrays, track points, weapon pictures,
`picanm` differences). Every member of the game's records in declaration
order at its 32-bit width (sprite record 353 B, player record 1,719 B,
sector object 6,206 B, weapon picture 324 B, sector record 25 B);
pointers as 8-byte tokens. Free records as 5.3 (sprite slots keep
`filler`, `sectnum`, `statnum`; free record slots take the base's bytes).
The difference against the `t0` stream is coded with the engine's codec
(`engine/save/save_codec.c`, built as `codec-test`): "coded" is the payload
the cart would write `[oracle save/manifest]`.

### 6.2 Sizes against Blood's budget

Bytes. "Reference" is the reference's own stream before its compression,
on the oracle's 64-bit build (its pointers are 8 bytes); "stream" the
measurement stream; "changed" its bytes differing from the base after F
(before F in brackets); "coded" the payload `[oracle save/manifest]`:

| Set | Points | Reference | Stream | Changed | Coded |
|---|---|---:|---:|---:|---:|
| `swbullet` | 300 | 813,798 | 998,383 | 4,095 (4,879) | 3,962 |
| `tdwhirl` | 450 | 801,815 | 1,104,207 | 7,678 (10,294) | 5,634 |
| `wtwhirl` | 300 | 769,290 | 1,043,279 | 1,859 (2,609) | 2,551 |
| `swyamato` | 1,500 .. 9,000 | 1,260,223..1,283,571 | 1,099,157..1,101,101 | 16,507..24,244 | 10,331..14,588, mean 11,697 |
| `swdozer` | likewise | 1,201,021..1,202,313 | 1,073,929..1,074,253 | 4,777..5,086 | 4,037..4,366 |
| `swseabase` | likewise | 830,184..860,006 | 986,990..988,616 | 7,639..13,110 | 7,082..9,762 |

Blood's budget (NS 2.1, 3.1): a slot holds at most 49,024 B (16,256 in one
FlashRAM sector, 32,640 in two); Blood's largest measured save is 34,445 B
(E2M2), its heavy-map mean 28.2 KB. Every Shadow Warrior save measured is
under one sector: the largest, 14,588 B, is 30% of the slot. The reference
stream (hundreds of KB, its own file compresses it to about 0.6 MB) never
fits a medium; the difference does. In the scripted `$DOZER` run the player
stays in 9 sectors near the start, so 6.3 adds roaming runs.

Where the changes are (`swyamato` 9,000, 24,244 bytes): sprites 9,238,
sprite records 9,321, sprite lists 1,932, walls 1,444, players 852,
sectors 339, record slots 272, the rest under 200 `[oracle save/manifest]`.

### 6.3 Roaming runs and peaks

The `*-roam` runs play the same scripts with player 0 moved in front of the
next live enemy every 300 ticks, so that every part of the map fights;
results are in `manifest/save.json` (set `swyamato-roam`, no files; the
`$DOZER` roam run ended in a game assertion at tick 10,218 after a
teleport, so `swdozer-roam` and `swseabase-roam` are not in it). On
`$YAMATO` its saves are larger than the scripted run's: changed
20,874..26,701 bytes, coded 14,663..21,245 B (mean 17,603), within two
FlashRAM sectors and 43% of the slot `[oracle save/manifest]`. Peaks from
the same schedule run to 10,200 ticks `[oracle]`:

| Map | Live sprites | Sprite records | Game allocations, host bytes | Kills |
|---|---:|---:|---:|---:|
| `$YAMATO` | 2,079 | 1,047 | 442,603 | 36 |
| `$DOZER` | 1,782 | 1,106 | 471,303 | 42 |
| `$SEABASE` | 1,157 | 515 | 234,808 | 16 |

Two consequences outside this spec: a sprite pool of 2,048 overflows on
`$YAMATO` in such play (2,079 live), and the game's allocations exceed
`sw-sim.md` 6.1's worst (382,287 B host, zero input): on the cart's sizes
`$DOZER`'s peak is about 471,303 - 1,106 x 96 = 365,127 B, over the 320 KiB
row of `sw-sim.md` 6.2 (reported to Main).

**All maps** (`save.py peaks`, `save/manifest/peaks.json`, `complete`
true): the same schedule (the `swyamato` script, god switch, `roam` every
300 ticks, 10,200 ticks) on all 76 maps of the three games; cart bytes =
host peak - sprite records x 96. 50 runs finished; 21 ended in a game
assertion after a teleport and two in a crash (segmentation fault: SW
`$SEABASE`, WT `$BATH`), the run's doing, not the game's (a teleported
player can stand where the game never puts one); three never ended (below).
The table gives each game's worst finished map `[oracle]`:

| Game | Live sprites | Sprite records | Game allocations, cart bytes |
|---|---|---|---|
| Shadow Warrior | 2,079 `$YAMATO` | 1,102 `$DOZER` | 361,795 `$DOZER` |
| Twin Dragon | 899 `$SHORE` | 522 `$VOLCANO` | 183,117 `$VOLCANO` |
| Wanton Destruction | 1,681 `$DOZER` | 1,068 `$DOZER` | 352,411 `$DOZER` |

None exceeds the provisional pool of 3,072 sprites or the 384 KiB row; of
the Wanton Destruction maps first measured here the largest is `$REFINER`
(1,351 live sprites, 850 sprite records, 280,562 cart bytes), below
`$DOZER`. Assertion ends: SW `$GARDEN`, `$HIDTEMP`, `$NEWMINE`, `$OUTPOST`,
`$SHORE`, `$SHRINE`, `$TANK`; TD `$AIRPORT`, `$BATH`, `$GARDEN`, `$HIDTEMP`,
`$OUTPOST`, `$PLAX1`, `$WHIRL`; WT `$AUTO`, `$NEWMINE`, `$OUTPOST`,
`$PLAX1`, `$SHORE`, `$WHIRL`, `$YAMATO`. **Runs that never end:** WT
`$BOAT` (slot 7, the map that stopped the first, unchunked run at its
40-minute limit), `$GARDEN` (8) and `$AIRPORT` (13) were still running
when `save.py peaks` ended them at its per-map limit of 900 s, where every
finished run takes 1-3 s; their rows say so and hold no peaks. The maps
were run in four chunks at once on the oracle built from every patch
(`peaks.json` records its binary); the 50 rows of the first run are
reproduced exactly.

### 6.4 Room in the arena

The measurement stream is 0.99-1.10 MB, over the room of 5.4 (the arena,
1,008 KiB in the memory table, less 81,792 B: about 950 KB). With 4-byte
tokens the sprite records are 273 B and the sector objects 6,026 B, which
takes about 115 KB off `$YAMATO`'s 1,100,783 B (1,280 x 80 for the record
slots, the rest for sector objects, weapon pictures and animations),
still about 36 KB over. A port fits S by holding only the sector objects
the map sets up (each unused entry is 6 KB), by sizing the record slots to
its pool, and by leaving out what section 4 does not need; the engine
already refuses a stream larger than the room (SAVE FAILED).

## 7. Fixtures and how a port proves its save

### 7.1 Sets

All sets: the oracle's settings (SOF 1), single player, skill 2; the save
and load points are game ticks done since map start. Every load is made in
a fresh process that starts the map (the base) and loads the save over it
(as the cart does), then runs on with the same packets.

| Set | Game, map | Packets | Points | Run on after each | Note |
|---|---|---|---|---|---|
| `swbullet` | SW, level 1 `$BULLET` | SOF `swbullet` `walk` | 300 | 300 | alive, shuriken drawn |
| `tdwhirl` | TD, level 5 `$WHIRL` | SOF `tdwhirl` `walk` | 450 | 150 | inside the player's death sequence |
| `wtwhirl` | WT, level 5 `$WHIRL` | SOF `wtwhirl` `walk` | 300 | 300 | |
| `swyamato` | SW, level 18 `$YAMATO` | `save/input/swyamato-long-p0.txt` | 1,500, 3,000 .. 9,000 | 1,500 | the god switch on |
| `swdozer` | SW, level 2 `$DOZER` | `save/input/swdozer-long-p0.txt` | likewise | 1,500 | the god switch on |
| `swseabase` | SW, level 19 `$SEABASE` | `save/input/swseabase-long-p0.txt` | likewise | 1,500 | the god switch on |
| `*-roam` | the three long maps | as above plus `roam` | likewise | 1,500 | measurement only (6.3); no files |

The long sets' packets come from fixed pseudo-random controller scripts
(`test/oracle/sw/inputs/save-*.txt`: running, turning, strafing, firing,
opening, jumping, weapon keys, crouching) recorded as packets; 10,500 game
ticks. The god switch is the game's own (damage to the player is ignored);
the oracle turns it on after the map start and before tick 0 (after the
base, so the base has it off); it is saved with the game. A port's harness
sets the same game variable at the same moment.

For each set the manifest records, per point and per load kind, the ticks
compared and how many state and world hashes equal the uninterrupted run
`[oracle save/manifest]`:

| Load | What is put back over the reference's load | Result |
|---|---|---|
| `exact` | `randomseed`, the tick counter, the phases, the loop counter, every free sprite slot's `filler` | equal at every tick after all 21 points of the six sets; in the `swyamato-roam` measurement run equal after 3 of 6 points, differing 400, 912 and 612 ticks after the others: two level globals the save lacks (section 9) |
| `timing` | the same without `filler` | equal except `swyamato` after 9,000: differs at 9,017 for 54 ticks (section 4.1) |
| `seed` | `randomseed` only | `swbullet`, `wtwhirl`, `swdozer`, `swseabase` equal over 300 ticks; `tdwhirl` differs at 451, `swyamato` at 4,503 |
| `game` | nothing (the reference's own load) | differs at the load (`randomseed` is 17) |

**Reproducible (OracleSave3, 2026-12-06).** Two things made the
measurement streams differ between processes; neither reaches the
simulation (the traces and every load result were always reproduced):

- the game's settings: the oracle's run directory gave no mouse speed,
  music volume or effects volume, and the game then took them from
  uninitialised locals (the effects volume through the sound driver's
  clamp to 0..255). `run-job.sh` now gives the game's defaults (32,768,
  128, 192);
- the record slots of 6.1: the oracle told a new sprite record from an old
  one by its address, and a record created in the tick another is freed
  may get the freed one's address in one process and not in another (on
  `swyamato-roam` at 7,500, 9 slots differed). Patch 0040 now numbers
  every block the game allocates and tells records apart by that number.

The fixtures were recaptured on the oracle built from patches 0001-0051
with both changes (`save/manifest/save.json` records the binary); `save.py
verify` of the seven sets reproduces every file and every point byte for
byte, in two separate processes `[oracle save/manifest]`. Against the
earlier fixtures only the streams changed (the coded sizes of 6.2 and 6.3
by at most 177 B); the packets, traces, hashes and every load result are
the same.

### 7.2 The port's proof

1. Replay a set's packets as SOF 3 says (the long sets with the god switch
   on after map start). Without saves every tick's hashes equal
   `save/trace/<set>/<run>.hashes` (the long sets are also 10,501-record
   simulation fixtures in their own right).
2. At each point: `game_save`; rebuild the base (`game_new`, the map load,
   `game_map_start`, as the cart does); put the save back through the
   engine's path (S XOR B, free records as 5.3, `game_load`); run on with the
   packets from that tick. Every tick's state and world hash equals the
   file's, to the next point (the short sets: to tick 600).
3. Negative controls that the comparison must catch: a load that resets
   `randomseed` to 17 (differs at the load), a load that resets the
   timing state but keeps `randomseed` (differs at 4,503 on `swyamato`,
   451 on `tdwhirl`), a load that gives free sprite slots their map-start
   `filler` (differs at 9,017 on `swyamato`).
4. The payload of each save (the coded F(S XOR B)) is at most 49,024 B;
   the port reports its sizes beside section 6's.
5. The base rebuilt after any earlier game (another map played first, a
   load, a restart) is byte-identical to the base after a fresh boot (NS
   3.1, Blood's `--reset`).

The measurement streams (`save/stream/`) are the oracle's layout (6.1), not
the port's: they show which parts of the state change at each point
(`manifest/save.json`: per section, bytes differing from the base), not
bytes the port must equal.

## 8. What is new

| Item | Who | Section |
|---|---|---|
| `game_save`, `game_save_sink`, `game_load`, `game_save_tables`, `game_save_free` for Shadow Warrior: the stream of 5.2 with every part of section 4 | game | 4, 5.2 |
| registry symbols for every saved pointer, the four missing functions added; a registry fingerprint, refused on mismatch | game | 3 |
| the sprite records in fixed slots; the slot table in the stream | game (its allocator, `sw-sim.md` 6.2) | 5.2 |
| the actor-check phase counter and the footprint side in the stream, restored by the load | game | 4, 9 |
| exact load: no timing reset; `randomseed`, tick counter, phases, play time as saved | game | 2 |
| free sprite slots keep `filler`, `sectnum`, `statnum`; sprite-record slots free | game (`game_save_tables`) | 4.1, 5.3 |
| `picanm` differences in the stream; `picanm` back to the cooked table before a map starts | game and engine (`sw-sim.md` 5.1) | 4, 5.1 |
| the save info's time field in the game's declared ticks; the slot list converts with `tick_hz` | engine/ui | 5.5 |
| S at most the arena less 81,792 B | game layout, checked by the engine (SAVE FAILED, `ui: save too large` style log) | 5.4, 6.2 |

No new engine call; the store, codec and FlashRAM slots are Blood's.

## 9. Not settled

- The cart's sprite pool for Shadow Warrior (provisionally 3,072, Main 2026-12-06): the stream's
  sprite table, lists and slot table scale with it (6.2), and the roam runs
  measure live sprites against it (6.3). Main and the cook (`sizing-sw.md`).
- The sprite-record slot count is the game's allocator's (`sw-sim.md` 6.2);
  the measured peak is in 6.3.
- Twin Dragon's and Wanton Destruction's own maps are measured on their
  first map only (`tdwhirl`, `wtwhirl`); `$DOZER` and `$YAMATO` are also
  Wanton Destruction maps (same files).
- Saves in a match are not offered (as Blood's); the reference saves
  matches too.
- **Explained (OracleSeries2, 2026-12-06):** the `swyamato-roam` exact loads
  that differ from the uninterrupted run (at 1,900, 6,912 and 9,612, after
  the saves at 1,500, 6,000 and 9,000 `[oracle save/manifest]`) read two
  level globals that the reference resets at every map start and its save
  leaves out `[static]`:
  - the **actor-check phase counter**: every enemy the game creates takes
    the counter's next value as the phase of its check for seeing a player
    (the counter steps by 18 of the game's 120 Hz time units and wraps past
    360, the period of that check: 3 seconds). After
    the 1,500 load the counter is 126 where the uninterrupted run has 162,
    so enemies created after the load check on other ticks; at 1,900 a ninja
    (sprite 65) is still unaware and does not turn to attack, and another
    enemy's shots land elsewhere: the first difference is in those sprites
    `[oracle]`;
  - the **footprint side**: each footprint the game lays takes the other
    side and is mirrored on the left one. After the 6,000 and 9,000 loads
    it starts from the map-start side, so the first footprint laid after
    the load (sprites 2,002 at 6,912 and 756 at 9,612) is mirrored the
    other way `[oracle]`.

  Put back at the load (with the debugger, on the exact load), they make
  all three loads equal to the uninterrupted run at every tick to the next
  point (1,500 ticks each); the counter alone fixes the 1,500 load
  `[oracle]`. Section 4 lists both. The earlier reading (a sector floor at
  1,900; at 1,503 with the C library generator also put back) was wrong:
  sector 187 is a bobbing sector object whose floor follows the tick
  counter, and the oracle's `exactrand` load puts back the generator and
  the free slots' `filler` but not the timing state, so its floor moved at
  once; with the timing state also put back the floor equals the
  uninterrupted run at every move, and the first difference is the 1,900
  one above `[oracle]`. Patch 0040's `exactrand` load now also puts back
  the timing state (OracleSave3, 2026-12-06): it is `exact` plus the C
  library generator. Measured on `swyamato-roam`, it continues the run
  exactly as `exact` does: first difference at 1,900, 6,912 and 9,612
  after the 1,500, 6,000 and 9,000 saves (400, 912 and 612 equal ticks):
  putting back the C library generator (draw and sound code only) changes
  none of the three `[oracle]`. `save.py` does not use it.
- The reference also leaves out the idle timer (`ChopTics`, reset at map
  start: after 30 s without input the player's idle picture comes up; any
  input resets it) `[static]`; no measured load differs through it
  `[oracle]`.
