# Duke Nukem 3D: saved games (D30)

What a Duke Nukem 3D save must hold, how the cart stores it, how large it
is, and the fixtures that prove a port's save. Written by SpecDuke2.DukeSave
(dirty side) from the game reference, the reference engine the oracle is
built on, and the player's data. Tags as in `docs/PROVENANCE.md` 6. Modelled
on `docs/specs/sw-save.md` (SWS below).

"The oracle" is the headless Duke Nukem 3D oracle (patches
`test/oracle/patches/duke/0001`-`0004`, job commands in
`test/oracle/duke/USAGE.txt`), with the save layer `0040` of section 7.3.
"The reference" is the game reference the oracle is built from. "Blood's
save" is `docs/formats/n64-save.md` (NS below). "Game tick"
is one tick of Duke Nukem 3D's simulation: 30 per second, the engine timer
`totalclock` running at 120 per second and the game stepping its own tick
clock by 4 per tick `[static]`. The numbers tagged `[data]` are printed by
`test/oracle/duke/save.py` (`data`, `layout`, `port`) from
`$B64_WORK/data/duke`; the ones tagged `[oracle save/manifest]` are in
`$B64_WORK/fixtures/duke/manifest/save.json`, made by `save.py capture`.

Records are named by role:

- the **actor record**: the game's 72-byte record per sprite slot, kept in a
  table as long as the sprite table (4.1 gives the members a port needs by
  offset). It is the CON script's per-actor state: the six 32-bit actor
  words at offsets 48..71 hold an actor's counters and its script
  positions (section 3) `[static]`;
- the **player record** (952 B on a 64-bit build, 940 B on a 32-bit one:
  one pointer member) and the **player start record** (16 B: a start
  position, angle and sector) `[static]`;
- the **compiled script**: the CON files compiled at start-up into 32,768
  32-bit words; the **actor start table** (per tile: where its actor's code
  begins, or none) and the **actor kind table** (per tile: one byte of actor
  flags), both written by the compiler `[static]`;
- the **sector animations**: up to 64 values moved towards a goal at a speed
  (a sector's `floorz` or `ceilingz`, or a wall's `x` or `y`), each with its
  sector `[static]`;
- the **animated walls** (up to 512: force fields, fans, screens, tech walls
  and the parental-lock pictures, listed at map start), the **cyclers** (up
  to 256 sectors whose shade cycles), the **effector start table** (2,048 x
  and 2,048 y values the sector effectors keep their walls' start positions
  in), the **sprite queue** (recycled decal and debris sprites: its size is
  a start-up parameter of the CON script), the **mirror table** (up to 64
  walls and sectors), the **cloud list** (up to 128 sectors whose ceiling
  pans with the viewer) `[static]`.

**Fixtures** (`$B64_WORK/fixtures/duke/save/` and `manifest/save.json`,
made by `test/oracle/duke/save.py capture`, section 7):

| Path | Content |
|---|---|
| `save/input/<set>-p<n>.txt` | the long sets' recorded packets (the oracle's packet format): the replay input; the other sets replay the oracle's own `input/<set>-p<n>.txt` |
| `save/trace/<set>/cont.hashes` | the uninterrupted run, every tick: `tick statehash worldhash gamehash` (the oracle's hash lines) |
| `save/stream/<set>/t<tick>.dks`, `.dksx` | the oracle's measurement stream (section 7.3) at the save points and its sections; `t0` is the base (map start) |
| `manifest/save.json` | the oracle's build (commit, patch hashes, binary hash), the data's hash; per set: map, players, god switch, scripted player's seed, ticks, map start and end counts; per save point: the counters, the reference file's bytes, the measurement stream's bytes, changed bytes and coded payload with and without free records, changed bytes per section, every load's result; every file's bytes and SHA-256 |

## 1. What the reference saves

The reference writes one file per save slot (10 slots) through the
engine's compressing file writer, in this order `[static]`. Bytes before
that compression, at the array bounds of the reference engine the oracle
is built on (4,096 sectors, 16,384 walls, 16,384 sprites, 1,024 status
lists, 9,216 tiles, 16 players) `[static]`; `save.py layout` adds them up:

| # | Part | Bytes, 64-bit | 32-bit | Kind |
|---|---|---:|---:|---|
| 1 | version word, player count, description (19 characters), episode, level, skill | 39 | 39 | header |
| 2 | the user map's file name | 1,024 | 1,024 | header |
| 3 | a 320 x 200 picture of the view | 64,000 | 64,000 | menu |
| 4 | `numwalls` and the whole wall table | 524,290 | 524,290 | engine |
| 5 | `numsectors` and the whole sector table | 163,842 | 163,842 | engine |
| 6 | the whole sprite table | 720,896 | 720,896 | engine |
| 7 | the engine's per-sprite model animation record (12 B), whole | 196,608 | 196,608 | engine, 3D models only |
| 8 | `headspritesect`, `prevspritesect`, `nextspritesect`, `headspritestat`, `prevspritestat`, `nextspritestat`, whole | 141,316 | 141,316 | engine |
| 9 | the cycler count and the 256 cyclers (6 values each) | 3,074 | 3,074 | game |
| 10 | the 16 player records, whole (the palette pointer as an address) | 15,232 | 15,040 | game |
| 11 | the 16 player start records | 256 | 256 | game |
| 12 | the animated-wall count and the 512 entries (wall, value) | 4,098 | 4,098 | game |
| 13 | the effector start table | 16,384 | 16,384 | game |
| 14 | the sprite queue: position, size, the size's entries (64) | 132 | 132 | game |
| 15 | the mirror count, the 64 mirror walls and sectors | 258 | 258 | game, view |
| 16 | `show2dsector` | 512 | 512 | 2D map |
| 17 | the actor kind table | 9,216 | 9,216 | compiler |
| 18 | the cloud count, the 128 cloud sectors, their x and y pan accumulators | 770 | 770 | view (writes sectors, below) |
| 19 | the compiled script, all 32,768 words | 131,072 | 131,072 | compiler |
| 20 | the actor start table, each as a byte offset into the compiled script (0 none) | 36,864 | 36,864 | compiler |
| 21 | the whole actor record table | 1,179,648 | 1,179,648 | game |
| 22 | the game's tick clock, `pskybits`, `pskyoff` | 518 | 518 | game, sky |
| 23 | the sector animations: count, then per entry (all 64) its sector, its target as a byte distance from the sector table's start, its goal, its speed | 900 | 900 | game |
| 24 | the earthquake timer; the level settings (came from the bonus screen, the secret level, the last level, end of game); the match settings (respawn of monsters, items and inventory, monsters off, co-op, markers, friendly fire); the god switch, auto-run, crosshair | 45 | 45 | game, options |
| 25 | the viewing-camera sprite, the connection list (head and 16 links), the number of player start sprites, the 16 x 16 frag table | 586 | 586 | game |
| 26 | `randomseed`, the per-tick random value, `parallaxyscale` | 10 | 10 | game, sky |
| | total | **3,211,590** | **3,211,398** | |

Every save has the same length: no part depends on the map or on play
(the queue size is fixed by the CON script: 64 in the player's data
`[data]`) `[static]`.
The file the engine's writer makes of it is 104,301..181,599 B over the
save points of section 7 `[oracle save/manifest]`; every save the
oracle made returned success `[oracle save/manifest]`.

Not in the save `[static]`: the every-other-tick counter (section 2), the
two conveyor friction values (section 4), `totalclock`, the C library
generator (bot players, weapon sway, sound pitch and sprite drawing only),
the bot players' goals, sound voices and their owners, the view
interpolation lists, the drawn-tiles bits, the network and input queues,
the prediction state, `parallaxtype`, `show2dwall`, `show2dsprite`, the
cheat flags (walk through walls, invisible actors), the parental lock
setting.

## 2. What the reference's load does besides reading

The reference refuses a file whose version word is not its own (133 for
the Atomic data) and one saved with another player count `[static]`.
Before reading it stops every sound and the music `[static]`. After
reading it `[static]`:

- copies episode, level, skill and the match settings into the settings
  the next new game takes;
- with the over-the-shoulder view on, puts the camera distance and its
  clock to 0;
- views the local player, clears the drawn-tiles bits and reloads the
  tiles the map uses;
- restarts the level's song, and the jetpack's idle sound when the local
  player's jetpack is on;
- sets the local player's palette from its state (heat vision, slime or
  water sector), the mode to "in game", demo recording off, reverb off;
- **rewrites animated walls** (part 12): with the parental lock off, every
  listed wall whose `extra` is 0 or more gets `picnum` = `extra`; with it
  on, the parental-lock pictures get a blank or broken screen;
- rebuilds the view interpolation lists from the moving sector effectors
  and the sector animations' targets;
- **sets the every-other-tick counter to 0**;
- marks every player present, rebuilds the prediction state from the
  local player, empties the input queues;
- **resets its timing state**: `totalclock`, the cloud clock and the game's
  tick clock to 0.

It keeps `randomseed` and the per-tick random value as saved (unlike
Shadow Warrior's, SWS 2) `[static]`.

Three of these change the simulation (mechanisms `[static]`, effects
measured on the loads of section 7.1):

- **The every-other-tick counter.** The game counts ticks in one byte
  (reset at map start). On every second tick only it animates the
  animated walls (broken screens and force fields, which draw from
  `krand`), steps the cyclers and pans the positional sounds; the slimer
  enemy moves only on the other ticks. After the reference's load the
  phase is that of map start: it equals the uninterrupted run only when
  the save was made after an even number of ticks. Measured: the
  reference's own load after an odd point (301 on E1L1, 1,501 on E1L4 and
  E4L11) gives world tables that differ from the uninterrupted run one
  tick later (302, 1,502); after the even points of the same maps the
  world tables stay equal over every tick to the next point, 1,500 ticks
  on E1L4 and E4L11 `[oracle save/manifest]`.
- **The wall rewrite.** For force-field walls `extra` is the game's own
  "animate" flag (set to 1 when a shot hits the field, back to 0 after one
  step), and the map start leaves the map's value in it; for the
  breakable parental-lock pictures `extra` holds the picture. So the
  load gives every force-field wall whose flag is 0 or 1 the `picnum` 0
  or 1, and a broken parental-lock screen its whole picture back. In the
  player's data 107 force-field walls have `extra` 0 at map start, all on
  E2L8 (104 large force fields, 3 small) `[data]`: a load on E2L8 changes
  107 walls' `picnum` at once, before any shot. Measured: the world
  tables differ from the load on, at every point of E2L8 and E2L1
  `[oracle save/manifest]`; the walls that differ (a snapshot after the
  load against one of the uninterrupted run, `save.py explain`) are
  exactly those 107 walls on E2L8 at 1,500, now `picnum` 0, and on E2L1 at
  300 one force-field wall the player had shot (its flag back at 0), now
  `picnum` 0; no hashed global differs there `[oracle]`.
- **`totalclock`.** The simulation reads it only in the bot players'
  steering (a strafing wave over `totalclock`) `[static]`; a load with
  bots differs. No measured set has bot players.

**Rule (as D19 for Blood).** A port's load restores the saved state
exactly: the ticks after a load equal an uninterrupted run. It restores
the every-other-tick counter, `randomseed`, the per-tick random value and
`totalclock` (4 x the ticks since map start, as the oracle sets it) as
saved, rewrites no wall and resets no timing state. Sound and music
restart as the audio spec says (not simulation state). `game/duke/PORT.md`
records the difference. Loads made this way are equal to the
uninterrupted run at every tick after every point of section 7.1
`[oracle save/manifest]`.

## 3. Pointers and script positions

The reference holds four kinds of pointer in saved state `[static]`:

| Pointer | Where | The reference saves |
|---|---|---|
| a script position: an actor's current action, move and AI | actor words 2, 5 and 6 of an actor with a script (offsets 52, 64, 68) | the position's word offset in the compiled script, coded as -2^31 + offset; 0 is none. These are 32-bit values already, the same on every build |
| an actor's code start | the actor start table, per tile | byte offset from the compiled script's start; 0 none |
| a sector animation's target | per sector animation | the byte distance from the start of the sector table to the target member. A sliding door (sector type 9) moves wall corners, so the target is a wall's `x` or `y` and the distance spans from the sector table into the wall table: it is only valid for the same binary |
| the palette the player sees through | per player record | the address itself (one of the normal, water and slime palettes); the load re-derives the local player's only |

There are no function pointers in saved state and no pointers between game
records: sprites, sectors, walls and players are named by index everywhere
else `[static]`. Actor words of actors without a script hold counters and
indices (sprites, walls, sectors) `[static]`.

Rules for a port (the cart's pointers are 4 bytes against the PC's 8, and
ROM builds move data):

- Script positions stay as the reference codes them (word offsets in the
  compiled script), so the actor words are plain integers in the stream,
  equal to the oracle's. This holds only while the port's compiled script
  has the reference's word layout; a port that compiles the CON files
  otherwise maps its positions to the reference's offsets in the stream. A
  save holds a fingerprint of the compiled script (its CRC-32 over the
  words used), and a load whose fingerprint differs from the running ROM's
  is refused (`game_load` returns non-zero), as NS 3.1 refuses another
  cart's save.
- The compiled script, the actor start table and the actor kind table are
  cooked constants: no runtime code writes them `[static]`, so a port does
  not save them (the fingerprint stands for them). The player's data
  compiles to 16,207 words, CRC-32 1,738,266,956 (the measurement stream's
  globals; the same in every set) `[oracle save/manifest]`.
- A sector animation's target is a token: table (sector or wall), index,
  member (`floorz`, `ceilingz`, `x`, `y`).
- The palette is a token (which palette) or left out and re-derived for
  every player as the reference does for the local one.

## 4. What a save must hold

Everything the simulation reads after the load, which is (section 1, with
the PC, compiler and view parts left out, plus what the reference leaves
out) `[static]`; a load that restores these parts (the oracle's `port`
load, 7.1) equals the uninterrupted run at every tick after every
measured point `[oracle save/manifest]`:

| Part | Note |
|---|---|
| the world tables: sectors, walls, sprites (all `numsectors`, `numwalls` and the sprite pool), the six list arrays | as Blood's (D19); free slots as 4.1 |
| the actor records of the sprite pool | the CON script's per-actor state |
| `randomseed`, the per-tick random value | |
| the `krand` draw count | the oracle's state hash covers the number of `krand` draws (`docs/specs/duke-oracle-fixtures.md`, global 0); it counts from the map's first start and a restart does not reset it: the oracle's `long` set restarts twice and a port's replay equals all 10,001 records `[oracle trace/long]`. A save carries it like `randomseed` and the load puts it back; the oracle's loads take it from the save's side file and every `port` load is equal `[oracle save/manifest]` |
| the sprite free list, in its order | held by the list arrays (the free slots' status list); a new sprite takes the list's head `[static]`, and the oracle's world hash walks the list of its 4,096-slot pool `[oracle trace/e1l1]`. Every `port` load's world hash, free list included, equals the uninterrupted run's `[oracle save/manifest]`. A cart with a smaller pool (2,048) hashes its own free list followed by the slots from its pool's end to 4,095, which are never taken, and its save restores its list's order exactly (4.1) |
| the every-other-tick counter | left out by the reference (section 2) |
| `totalclock` | the bot players read it; a port may derive it as 4 x the ticks since map start if it keeps that count |
| the player records but the palette pointer, the player start records, the start count | |
| the connection list, the frag table | the player count is the save info's |
| the cyclers, the animated walls, the effector start table, the mirror table, the sprite queue | the animated-wall entries carry state (a screen's picture, a force field's step) |
| the sector animations, as 3 | count and entries |
| the cloud list and its two pan accumulators | the view pans the cloud sectors' ceilings from them (`[static]`: the sector table is hashed world state) |
| the earthquake timer, the viewing-camera sprite, the level and match settings, the god switch | |
| the conveyor friction values | two values the sector effectors set every tick and the local input packet adds to the player's movement on the next one; the reference keeps them in no save. A replay of recorded packets does not read them; live play after a load does (one tick of conveyor push) `[static]` |
| the sound settings the simulation reads | the ambient sound sprites copy the effects switch (sound on or off) into their second actor word every tick and clear the first word when it changes; those on the ambience switch set the first word when the player is near and a voice is available, those with a reverb tag by distance alone `[static]`. The actor words are saved; the switches are the running game's, so a port runs the simulation with the oracle's values (effects and music off, every voice available), whatever its mixer plays, for its hashes to compare: with them the ambient sprites set their first word to 1 at tick 1 `[oracle trace/e1l1]` |
| the episode, level and skill | in the save info (5.5) |
| `pskybits`, `pskyoff`, `parallaxyscale` | written at map start only `[static]`; may be left out and re-derived |
| `show2dsector` | for the 2D map; not simulation |

Not needed on the cart: the picture (part 3: NS's info has none, 5.5),
the user map name (the info names the map), the model animation records
(part 7: the cart draws no models), the compiled script, the actor start
and kind tables (parts 17, 19, 20: cooked, section 3), the game's tick
clock (the reference resets it and the simulation never reads it
`[static]`), the description (the slot list shows the map's title and
time), the auto-run and crosshair options (the front end's).

### 4.1 Free slots reach new sprites

The routine that creates every sprite during play sets every member of
the sprite but `filler` (and, through the engine's insert, `sectnum` and
`statnum`), and every member of the actor record but the hit angle
(offset 4) `[static]`. It also copies from the new sprite's **owner**,
which may be a sprite already deleted, the owner's `picnum` into the
actor record (offset 2) and the owner's actor-record `floorz` and
`ceilingz` (offsets 20 and 24) `[static]`; and the game reads a deleted
owner's sprite members in many places without checking that it lives
`[static]`. So, unlike Blood (`build-world.md` "Free slots and saved
games"), what a free slot holds does reach the simulation. The game never
reads `filler` `[static]`; the hit angle is read only after a hit has set
it `[static]`.

Measured (loads `free` and `keep` of 7.1): with every free slot's sprite
and actor record as at map start except `sectnum` and `statnum` (Blood's
rule), the state hash differs from the uninterrupted run after 8 of 25
points, first 1 to 167 ticks after the load (E2L1 at 301; E2L8 at 6,061,
7,512, 9,012; E4L11 at 1,668, 3,011, 4,504, 6,007), while the world tables
stay equal (the difference is in what the state hash adds: the actor
records, the players, the globals); keeping also the sprite's `picnum`
and `filler` and the actor record's hit angle, `floorz` and `ceilingz`,
every point is equal at every tick `[oracle save/manifest]`.

The free list's order is state as well: a new sprite takes its head
`[static]`. The reference saves the whole list arrays `[static]`; a port
saves its pool's list arrays (5.2) and so restores the order. The
oracle's pool is 4,096 slots; a cart pool of 2,048 keeps the order of its
2,048 slots, and its hash appends slots 2,048..4,095 as the oracle's free
list holds them. They are never taken while the pool suffices: the engine
hands out a never-used slot only when every slot used before is live, so
the highest slot taken stays below the peak of live sprites `[static]`, at
most 1,149 in the measured runs (6.1).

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

The base must be byte-identical whenever it is rebuilt, whatever was
played before (NS 3.1). For Duke Nukem 3D that includes everything the
reference carries over between maps: the player records keep weapons and
inventory across a level end in single player and co-op `[static]`, so a
base is built by `game_new` (a fresh game) and never from a level end's
carried state; the actor kind and start tables and the compiled script
are constants (section 3). The game writes `picanm` for one view-only
tile and no map tile `[static]`: copies are info version 1 (no `picanm`
records, NS 3.1).

### 5.2 The game's stream

The stream is the game's own layout (`game_save`, `game_save_sink`,
`game_load`; `include/b64/game.h`), by SWS 5.2's rules: every part at the
same byte position in S and B; fixed-size parts first, sized by the map
(`numsectors`, `numwalls`) or by constants, never by what is alive; the
sprite table and the actor record table as whole pool-sized arrays (the
sprite index is the slot); tokens of section 3 at 4 bytes. Duke Nukem 3D
has no variable-length part: no part's length changes with play
`[static]`.

### 5.3 Free records

`game_save_tables` and `game_save_free` (NS 3.1) list, for Duke Nukem
3D, the two pool tables with the keep ranges that 4.1 measured exact
(`keep`); Blood's keep ranges alone are not (`free`):

| Table | Record | Kept from S when free |
|---|---|---|
| the sprite table | 44 B | `picnum`, `filler`, `sectnum`, `statnum` |
| the actor record table | 72 B | the hit angle (offset 4), `floorz`, `ceilingz` (offsets 20..27) |

A slot is free when its sprite's `statnum` is the free list's
(`MAXSTATUS`); its actor record is free with it. Over the measured points
this F takes 303..2,104 B off the coded payload (6.3) `[oracle save/manifest]`.

### 5.4 Room in the arena

S lives in the tile cache's arena while it is XORed and coded (NS 3.3),
beside the codec's work area (32,768 B) and the payload (up to 49,024 B):
S may be at most the arena less 81,792 B (about 950 KB, SWS 6.4). The
bound of section 6.2 (757,728 B at a 4,096-sprite pool and 16 player
records on the largest map) is inside it.

### 5.5 The save info

The info block is NS 3.1's, version 1:

| Field | Duke Nukem 3D |
|---|---|
| map name | the pack's map name (`e1l1` .. `e4l11`) |
| episode | 0..3 |
| level | 0..10, the level's slot in the episode; 255 for a map outside the level table |
| skill | the game's skill less 1 (the game uses 1..4) `[static]` |
| time | game ticks since the new game, 30 per second (`game_decl_t.tick_hz` 30) |
| title | the level's name from the CON level table: 44 entries, every one of the 41 maps named, the longest title 19 characters (the field holds 31) `[data]`; three entries name maps the data does not have (E1L9-E1L11) `[data]` |
| cart id | the UI section's (one cart, D30) |

The reference stores a picture of the view with every save `[static]`. NS
has none and the one front end (AGENTS.md) shows the same slot list for
every game: a picture is a front-end feature for all games or none
(section 9).

### 5.6 Matches

The reference saves matches: a save request travels in the player's input
packet (a request bit, save or load, a slot), and every machine writes its
own file in the same tick; a load needs the same player count `[static]`.
The cart offers a save in single player only (`game_save` refuses in a
match, as Blood's and Shadow Warrior's, NS).

## 6. Sizes

### 6.1 The maps

Counts at map start from the map files (`save.py data`) `[data]`:

| Map | Sectors | Walls | Sprites | Effectors | Cyclers | Animated walls | Mirrors | Note |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| E1L1 | 325 | 1,975 | 644 | 181 | 0 | 21 | 2 | oracle set `e1l1` |
| E1L2 | 278 | 1,759 | 834 | 117 | 0 | 22 | 2 | oracle set `e1l2`; 4 sliding doors |
| E2L1 | 357 | 2,397 | 452 | 71 | 33 | 99 | 0 | oracle set `e2l1` |
| E1L4 | 557 | 3,437 | 1,179 | 364 | 9 | 37 | 0 | most effectors |
| E2L3 | 511 | 3,612 | 823 | 129 | 111 | 150 | 0 | most cyclers |
| E2L8 | 739 | 5,471 | 1,021 | 136 | 48 | 235 | 0 | most walls, most animated walls, the 107 force-field walls of section 2 |
| E4L10 | 845 | 5,292 | 1,115 | 200 | 18 | 18 | 0 | most sectors |
| E4L11 | 668 | 4,370 | 1,278 | 137 | 98 | 77 | 0 | most sprites |

Over all 41 maps `[data]`: at most 845 sectors, 5,471 walls, 1,278
sprites, 364 effectors, 111 cyclers, 235 animated walls, 2 mirrors, 35
cloud sectors (E4L1 only), 7 sliding-door sectors (E3L1), 14 or 15 player
start sprites per map (one is the single-player start). Every count is
within the reference's limits (256 cyclers, 512 animated walls, 64
mirrors, 128 clouds, 16 starts) `[data]`. The map files' sprites include
1,527 speed sprites and 813 cycler sprites that the map start turns into
sector data and deletes `[data]`. Live sprites after the map start, and
the peak over each set's run (the scripted player of 7.1, 600 or 10,500
ticks) `[oracle save/manifest]`:

| Map | Map file | After map start | Peak |
|---|---:|---:|---:|
| E1L1 | 644 | 632 | 638 |
| E1L2 | 834 | 810 | 818 |
| E2L1 | 452 | 382 | 382 |
| E1L4 | 1,179 | 1,012 | 1,012 |
| E2L8 | 1,021 | 919 | 943 |
| E4L11 | 1,278 | 1,126 | 1,149 |
| E2L11, 2 players (`dm`) | 209 | 154 | 192 |

At most 3 sector animations ran at once and at most 1,158 view
interpolations were listed (E2L8) `[oracle save/manifest]`.

### 6.2 Streams against Blood's budget

The reference's stream is 3,211,590 B on a 64-bit build and 3,211,398 B
on a 32-bit one, every save `[static]` (section 1); its file is that,
compressed by the engine's writer to 126,851..181,599 B `[oracle
save/manifest]`. It never fits a medium; the difference against the base
does (6.3).

A port's stream in the layout of 5.2 (32-bit widths, tokens as 3, the
parts of section 4) is, per map, 40 B per sector, 32 B per wall, 124 B per
sprite slot (sprite 44, actor record 72, lists 8), 992 B per player (the
record 940, the start record 16, its connection link and frag row) and
27,747 B of fixed parts (`save.py port`) `[data]`:

| Sprite pool | Players | Largest S | Map |
|---:|---:|---:|---|
| 4,096 | 16 | 757,728 B | E2L8 |
| 2,048 | 4 | 491,872 B | E2L8 |

Both are inside the room of 5.4 `[data]`. The sprite pool is the cart's
choice (section 9); the per-slot cost dominates S. The oracle's
measurement stream (4,096 slots, one player) is 604,665 B on E1L2 to
742,869 B on E2L8, 21 B over this formula's value for one player, and
576,353 B on E2L11 with 2 players `[oracle save/manifest]`.

### 6.3 Measured payloads

Bytes. "Stream" is the measurement stream (7.3); "changed" its bytes
differing from the base (`t0`) before F, and after F of 5.3 in brackets;
"coded" the payload the cart would write (the engine's codec on the
difference), before F and after it `[oracle save/manifest]`:

| Set | Points | Stream | Changed | Coded | Coded after F |
|---|---|---:|---:|---:|---:|
| `e1l1` | 300, 301 | 613,557 | 4,286..4,309 (2,691..2,753) | 5,289..5,347 | 3,667..3,769 |
| `e1l2` | 300 | 604,665 | 2,596 (2,346) | 4,019 | 3,716 |
| `e2l1` | 300 | 628,409 | 3,013 (2,130) | 3,652 | 2,853 |
| `e2l8` | 1,500, 1,501, 3,000 .. 9,000 | 742,869 | 4,240..6,632 (3,810..5,333) | 5,544..7,502, mean 6,755 | 5,053..6,546, mean 6,028 |
| `e4l11` | likewise | 704,646 | 3,319..6,796 (2,874..5,484) | 4,301..7,602, mean 6,575 | 3,747..6,336, mean 5,464 |
| `e1l4` | likewise | 670,114 | 5,980..6,064 (3,716..4,048) | 6,851..6,963, mean 6,914 | 4,808..5,124, mean 5,000 |
| `dm` (E2L11, 2 players) | 300 | 576,353 | 3,641 (2,538) | 3,985 | 3,066 |

Blood's budget (NS 2.1, 3.1): a slot holds at most 49,024 B (16,256 in
one FlashRAM sector); Blood's largest measured save is 34,445 B, its
heavy-map mean 28.2 KB. Every Duke Nukem 3D save measured fits one
sector: the largest, 6,546 B after F (7,602 B before), is 13% of the
slot. The scripted player plays where it walks; no run moves it to every
part of a map (SWS 6.3's roaming runs), so heavier play is not measured
(section 9).

Where the changes are (E4L11 at 7,500, 6,796 bytes before F): sprites
2,588, actor records 2,124, sprite lists 880, walls 668, sectors 191,
the sprite queue 128, cyclers 100, players 75, the rest under 30
`[oracle save/manifest]`.

## 7. Fixtures and how a port proves its save

### 7.1 Sets

All sets: the oracle's settings (USAGE.txt: skill 2 alone, sprite pool
4,096, sound off), single player but `dm`; save and load points are game
ticks done since map start. The short sets and `dm` replay the packets of
the oracle's own capture sets of the same names
(`$B64_WORK/fixtures/duke/input/`, `docs/specs/duke-oracle-fixtures.md`),
and their uninterrupted run with the saves has the hash lines of those
sets' `trace/<set>/play.hashes` at every tick `[oracle save/manifest]`;
the long sets play the oracle's scripted player (`autopilot`, the set's
seed), recorded as packets (`save/input/`), and turn the god switch on
after the base (`t0`) is taken. Every
load is made in a fresh process that starts the map (the base) and loads
the save over it, then runs on with the recorded packets to the next
point (the last: to the run's end).

| Set | Map | Input | Points | Ticks | Why |
|---|---|---|---|---:|---|
| `e1l1` | E1L1 | the oracle's `e1l1` | 300, 301 | 600 | an even and an odd point (the every-other-tick counter) |
| `e1l2` | E1L2 | the oracle's `e1l2` | 300 | 600 | sliding doors (animations on walls) |
| `e2l1` | E2L1 | the oracle's `e2l1` | 300 | 600 | 99 animated walls, 33 cyclers |
| `e2l8` | E2L8 | scripted, seed 4 | 1,500, 1,501, 3,000, 4,500, 6,000, 7,500, 9,000 | 10,500 | the god switch on; most walls, the force fields of section 2 |
| `e4l11` | E4L11 | scripted, seed 5 | likewise | 10,500 | the god switch on; most sprites |
| `e1l4` | E1L4 | scripted, seed 6 | likewise | 10,500 | the god switch on; most effectors |
| `dm` | E2L11, 2 players, dukematch | the oracle's `dm` | 300 | 600 | stream size only: the game loads no 2-player save in a one-machine session, and the cart offers none (5.6) |

Per point, the loads compared with the uninterrupted run (every tick's
state, world and game hash, `cont.hashes`), with their results over the
25 single-player points `[oracle save/manifest]`:

| Load | Over the reference's load | Result |
|---|---|---|
| `port` | `exact`, plus the conveyor friction, the viewing camera, the view interpolation list and the animated walls' pictures put back (what a port's load restores) | equal at every tick after every point (27,925 ticks) |
| `keep` | `port`, then every free sprite slot and actor record as the base's but the keep ranges of 5.3 | equal at every tick after every point |
| `free` | `port`, then every free sprite slot and actor record as the base's but `sectnum` and `statnum` | state hash differs after 8 points, 1 to 167 ticks after the load (4.1); world hash equal |
| `exact` | the every-other-tick counter, the game's tick clock and `totalclock` put back (0004's `exact`) | E1L1, E1L2, E1L4, E4L11: equal; E2L1, E2L8: world differs at the load (the wall rewrite) |
| `game` | nothing (the reference's own load) | state differs at the load at every point (the timing state is hashed); world: as `exact` on E2L1 and E2L8, and on the other maps differs one tick after each odd point (302, 1,502) and equals over every tick after each even point |

The manifest also records, per set, the live sprites after map start and
at the end and their peak, the level exits ignored, and per point the
every-other-tick counter, the reference file's bytes, the live sprites,
sector animations and interpolations and their peaks, the compiled
script's used words and CRC-32, and the measurement stream's changed
bytes per section and coded payload with and without F (Blood's keep
ranges as well).

### 7.2 The port's proof

1. Replay a set's packets (the long sets with the god switch on after map
   start). Without saves every tick's hashes equal
   `save/trace/<set>/cont.hashes`.
2. At each point: `game_save`; rebuild the base (`game_new`, the map load,
   `game_map_start`, as the cart does); put the save back through the
   engine's path (S XOR B, free records as 5.3, `game_load`); run on with
   the packets from that tick. Every tick's state and world hash equals
   the file's, to the next point (the short sets: to tick 600).
3. Negative controls the comparison must catch: a load that sets the
   every-other-tick counter to 0 (world differs one tick after the odd
   points: 302 on `e1l1`, 1,502 on `e1l4` and `e4l11`), a load that
   rewrites the animated walls as the reference does (world differs at
   the load on `e2l8` and `e2l1`), a load that gives free slots Blood's
   keep ranges only (state differs at 301 on `e2l1`, 1,668 on `e4l11`)
   `[oracle save/manifest]`.
4. The payload of each save is at most 49,024 B; the port reports its
   sizes beside section 6.
5. The base rebuilt after any earlier game (another map played first, a
   load, a restart) is byte-identical to the base after a fresh boot (NS
   3.1).

The measurement streams are the oracle's layout, not the port's: they show
which parts change at each point, not bytes the port must equal.

### 7.3 Patch 0040

`test/oracle/patches/duke/0040-duke-oracle-save.patch` (GPL-2.0, on
0001-0004; it only adds `src/oracle_save2.c`, which 0004's extension slot
includes) adds three job commands to 0004's `savegame` and `loadgame`:

- `savegame2 <name>`: `savegame <name>`, then `<name>.sv2` (the conveyor
  friction, the viewing camera, the view interpolation list, every
  animated wall's picture), `<name>.dks` and `.dksx` (the measurement
  stream and its sections) and `<name>.sinfo` (counts, peaks, the compiled
  script's words and CRC-32);
- `loadgame2 <name> port|free|keep`: `loadgame <name> exact`, then the
  load kinds of 7.1;
- `runpeak <n>`: `run <n>`, sampling the sector animations and
  interpolations after each tick.

The measurement stream is the port's layout of 5.2 at fixed positions,
integers little-endian at their 32-bit widths, in sections: header (magic
`DKS1`, tick, pool, `numsectors`, `numwalls`, players); globals (26 words:
the generators, the counter, `totalclock`, the friction, the level and
match settings, the queue position and size, the script's words and
CRC-32); per player the 940-byte record (the 32-bit build's layout, the
palette as a token), its start record, connection link and frag row;
sectors; the 2D map bits; walls; the sprite pool; the lists (the map's
sector heads and the free head, the status heads, the four link arrays of
the pool); the actor records at their own offsets; cyclers, animated
walls, effector starts, sprite queue, mirrors and clouds with their
counts and full tables; the 64 sector animations (entries past the count
as zeros, targets as 4-byte tokens: table, member offset, index).

**Reproducible.** `save.py verify` repeats every set's capture in
scratch and compares every file and every result with the tree.

## 8. What is new

| Item | Who | Section |
|---|---|---|
| `game_save`, `game_save_sink`, `game_load`, `game_save_tables`, `game_save_free` for Duke Nukem 3D: the stream of 5.2 with every part of section 4 | game | 4, 5.2 |
| script positions as the reference's word offsets; animation targets as tokens; a fingerprint of the compiled script, refused on mismatch | game | 3 |
| the every-other-tick counter, `totalclock` and the conveyor friction in the stream | game | 2, 4 |
| exact load: no timing reset, no wall rewrite | game | 2 |
| free records: the sprite and actor record tables with the keep ranges of 5.3 | game (`game_save_tables`) | 4.1, 5.3 |
| the save info's level table and titles from the pack | engine/ui, cook | 5.5 |
| S at most the arena less 81,792 B | game layout, checked by the engine | 5.4, 6.2 |

No new engine call; the store, codec and FlashRAM slots are Blood's.

## 9. Not settled

- The cart's sprite pool for Duke Nukem 3D and its player count: S scales
  with both (6.2). The measured peaks (6.1, at most 1,149 live sprites)
  come from the scripted player; roaming runs (SWS 6.3) and the other 34
  maps are not measured here, nor are their saves' sizes.
- **Settled:** sound state. A save holds no voices and the reference
  stops them all at a load `[static]`. The game reads the voices in four
  checks that only decide whether to start a sound `[static]`, and in the
  CON script's "no sound playing" test, which GAME.CON uses 4 times, each
  time only before a "sound once" command `[data]`. The ambient sound
  sprites, however, put the effects switch and a voice's availability
  into their actor words (section 4): the switches are simulation input,
  fixed at the oracle's values for comparison, and the words are saved
  with the actor records.
- Bot players (deathmatch with computer players) keep goals the save
  does not hold and draw from the C library generator `[static]`; saves in
  matches are not offered (5.6), so this matters only if the cart lets a
  single player play against bots.
- A picture in the save info: a front-end decision for every game (NS
  3.1's info block has no room; a small picture would go in the payload).

**Main's rulings (2026-12-06):** the sprite pool is 2,048 (`duke-sim.md`
5.2). Saving is single player, as Blood and SW: a save holds one player,
and matches (split screen or online, with or without bots) are not saved.
No save picture, as the other games.
