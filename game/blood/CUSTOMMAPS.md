# Custom maps: what the game needs (answer to net-custommaps C1)

Question C1 of `docs/specs/net-custommaps.md` section 6, answered from the port
(`game/blood/` at m8-link-hw 374fa18), its reference and the data extract.
Tags as in `docs/PROVENANCE.md` section 6: `[static]` read from the port and the
reference; `[data]` measured over the 69 stock maps of the extract with the
cook's map reader (`tools/cook/blood_map.py`), with throwaway scripts that are
not kept.

## 1. What the game takes from its tables

The game finds a level by the map's name (`game_map_t.name`) in the level
tables of BLOOD.INI and CRYPTIC.INI. Both INIs are on both carts and on the PC.
Each row gives the game the following `[static]`:

| Per-level data | Stock source | What the game does with it |
|---|---|---|
| episode and level number | the `EpisodeN` / `MapN` keys | identify the level; go into the state hash and saves |
| CD music track | `Track` | single player only: track N plays, looped; with no track, no music |
| next levels | `EndingA`, `EndingB` | the map a normal exit or a secret exit loads; with none, the episode ends |
| title | `Title` (default: the map name) | drawn when the level starts |
| messages 1-32 | `Message1`..`Message32` | text that trigger commands 64-95 and lock messages show |
| ending cut scene | the episode's `CutSceneB` | only a flag; cut scenes are not ported |

Not in the tables, or never read:

- **Fog and weather.** The reference reads `Fog` and `Weather` keys and never
  uses them. No stock level sets either key; BLOOD.INI mentions `Fog` only in a
  comment `[data]`. Blood has no per-map fog.
- **The sector byte named `fogpal`** (offset 33, called "filler" in the
  source format) is not fog. The game uses it as a wall offset: slope
  alignment uses wall `wallptr + value` of its sector (section 3.5).
- **Sky.** Everything comes from the map file: `pskybits`, the sky tile
  offsets, `parallaxtype`, and the parallax ceiling's tile. The game itself
  uses the sky only for tile preload hints.
- **Visibility** comes from the map header.
- **Random seed.** The game seeds its random generator from the map file's
  stored CRC-32 (its last 4 bytes) `[static]`.

Nothing else in the game depends on the map's name or number. BloodBath-only
episodes are a menu flag.

## 2. What a custom map gets by default

**A custom map plays as a "user map" with no changes to the game** `[static]`.
When neither INI has the map's name, the game does what the reference does for
a map with no .DEF file:

- It adds the map as level index 8 of episode index 0 (Episode 1, slot 9) of
  BLOOD.INI. Every peer gets the same slot whichever INI was selected before.
- The title is the map name. All 32 messages are empty, so message triggers
  show nothing.
- There is no music track: silence, as in the reference.
- There are no exits. A level exit ends the episode, and the online server
  (`qws_main.c`) then reloads its first map, which is the custom map.

These defaults work in BloodBath, teams and co-op. The match's own settings
decide monsters, weapons, items, respawn and keys (`game_match_t`). The
`episode` and `level` of `game_match_t` are ignored for a custom map, because
the map's name decides.

**Required: the map name.**

- It must be 1-12 characters from `a-z 0-9 _ -`, lower case. That is the
  online server's rule. The game limit is 15.
- It must differ, in any letter case, from every stock map name:
  - e1m1-e1m8, e2m1-e2m9, e3m1-e3m8, e4m1-e4m9, bb1-bb8, dm1-dm3, e6m1-e6m9;
  - cp01-cp09, cpsl, cpbb01-cpbb04.
- If it matches one, the game uses that stock level's row instead: its music,
  title and messages. Its exits then load the next stock map, not the custom
  one.
- Every peer must give the game the same name.

**Optional: music.** If Main wants custom maps to have music, the server can
announce a CD track. The game would need one new input, an interface change
the game side would make on request. Tracks 2, 3, 5, 6, 7, 8 and 9 are on both
carts; track 4 is only on the Blood cart. Track 6 is the most common BloodBath
track `[data]`.

**Start positions.** The map supplies them; they are not table data `[static]`:

- **Co-op and single player:** player *i* starts at the start marker (sprite
  type 1) whose data1 = *i* (0-7).
- **BloodBath and teams:** each spawn picks one of 8 zones at random. Zone *k*
  is the multiplayer start marker (type 2) whose data1 = *k* (0-7).
- **No marker:** a zone without a marker is the map header's start position,
  so players spawn on top of each other.
- **Stock maps `[data]`:** every BloodBath map has all 8 type-2 markers. A few
  campaign maps lack one or two (for example E4M1, E6M3, CP03, CP08).
- **Recommendation:** the server warns when a map lacks the markers for its
  mode. The cart does not refuse, because a missing marker is memory-safe.

**Mode rules from the map** `[static]`:

- Each sprite's extension record has "absent in" flags: skill 1-5, single,
  BloodBath, co-op and teams. The game deletes the flagged sprites at level
  start. A version 6 map uses its BloodBath flag for teams.
- Teams mode uses the flag-base items 145 and 146.
- Monster setting 0 removes every enemy.

## 3. Checks the cart loader must enforce

**Why every check is needed.** The shipping cart compiles the game's own
asserts out. A value past a game table is therefore a silent out-of-bounds read
or write, not a fatal error. Several map errors call the fatal handler
(`sys_error`) during the map start instead; a join must be refused before that.

**What must stay identical.** The PC, the server and every cart must use the
same of each of these:

- every map record and extension record;
- the header (start position, `visibility`, `pskybits`, `parallaxtype`,
  `revision`, version and mark);
- the stored CRC-32.

The reduced N64 cook may change only texels. Tile sizes, offsets, animation
data and opacity masks must come from the full art, because the simulation
reads them (hit scans test tile opacity; sprite extents use sizes and offsets).
A tile outside the stock SURFACE.DAT has no surface type, which is safe.

### 3.1 Header and format (fatal in the game otherwise)

- **Version.** It must be 7.00 or 6.03. These are the only two the cook reads.
  The game itself rejects 6.00-6.02, fatally.
- **Mark word.** Version 7: 0, 0x7474614D or 0x4D617474. Version 6: 0.
- **Extension record counts.** The pack's x-sector, x-wall and x-sprite counts
  must equal the number of sectors, walls and sprites with `extra > 0`. A
  shortfall in the pack is fatal.
- **Start sector.** The header start sector must be 0..numsectors-1.
  `startsect` is used unchecked.
- **pskybits.** 0..8: the cook's bound; stock uses 0..4 `[data]`. The game
  loops 2^pskybits times.
- **Visibility.** Stock is 0..1040 `[data]`. The game clips the view value at
  0. The upper bound is the renderer's choice.

### 3.2 Sizes

| Limit | Value | Stock worst `[data]` |
|---|---|---|
| sprite pool P | at most 2048, fatal above | 2048 for every map |
| sprites in the file | < P; at most 1472 to leave the default x-sprite growth of 576 | 1200 (CP09) |
| x-sprites in the file | at most P-1; at most 1471 so the growth fits | 908 (E1M6) |
| sectors | at most 4096 (online server limit) | 986 (CP09) |
| walls | at most 16384 (online server limit) | 8002 (CP09) |
| x-sectors, x-walls | at most sectors, walls | 442, 429 |

The x-sprite table holds min(x-sprites + growth + 1, P) records; slot 0 is
reserved. Every sector, wall and sprite index must fit in a signed 16-bit
value, which the limits above guarantee.

### 3.3 Sprites: status and type pairs

A sprite outside this list indexes the game's per-type tables out of range
`[static]`. The list is the set of types the game defines for each status. The
stock maps use a subset, shown in brackets `[data]`.

| statnum | types allowed | stock | x record required |
|---|---|---|---|
| 0 decoration | 0-2, 6, 7, 9-14, 18-23, 30, 32, 700-709, 711 | 0-2, 6, 7, 9-12, 18-23, 30, 32, 700-703, 706-709, 711 | no |
| 3 item | 41-50, 60-79, 100-146 | 41-46, 50, 60-79 subset, 100-146 subset | yes |
| 4 thing | 400-435 | 400-427 subset | yes |
| 6 enemy | 201-230, 239-242, 244-253 | 201-251 subset | yes |
| 10 marker | 3, 4, 5, 8 | same | no |
| 11 trap | 452-459 | 452, 454-459 | yes |
| 12 ambient sound | 710 | 710 | no |
| 16 path marker | 15 | 15 | yes |

No other statnum occurs. The stock maps use exactly 0, 3, 4, 6, 10, 11, 12 and
16. Each excluded type is unsafe:

- **Player types 231-238:** the game treats such a sprite as player 0-7.
- **243:** an unused cultist type with no AI code unit.
- **254 and above:** extensions that are not ported.
- **Item 151 and ammo 80:** past the item and ammo name tables.
- **Items 147-150:** the carried flags (147, 148), which exist only at run
  time, and two unused entries.

**The `owner` field.**

- Every sprite other than a marker must have `owner` = -1. The stock maps have
  no exception `[data]`; the game reads owner as a sprite or player reference.
- A marker's (status 10) owner is a sector number. The game deletes a marker at
  load when its owner is not a sector with an x record.

**Extension fields that must hold the stock value.** The game reads these from
the file as run-time state.

- **Must be 0:** target, target x/y/z, burn time, burn source, respawn-pending,
  state timer, height, dodge direction, goal angle, health, medium and the
  32-bit runtime slot. All 27,147 stock x-sprites have 0 in every one of them
  `[data]`.
- **Multiplayer start marker (type 2):** data1 must be 0..7. The game checks
  only data1 >= 0, then writes start zone data1. The reference has the same
  bug.
- **Enemy spawn marker (type 18):** data1 must be one of the enemy types above,
  or outside 200-254, which the game ignores. Stock uses 0 and 201-250
  `[data]`.
- **Drop item:** 0, or an item type from the statnum 3 row. Stock uses 0 and
  42-144.
- **Messages:** the lock message must be 0..31. A command of 64 or more shows
  message (command - 64), so commands must be at most 95, for sprites, walls
  and sectors alike. Stock uses lock messages 0..4 and commands up to 81. A
  custom map has no messages, but a larger id reads past the 32-entry table.

### 3.4 Sector types and their markers

- **Sector types:** 0 or 600-619. Stock uses 0, 600, 602, 604, 607 and
  612-619.
- **Wall types:** 0, 20-23 or 500-511. Stock uses 0, 20, 21 and 511.
- These two lists are a recommendation. Values outside them were not audited
  for memory safety.

**Markers.** A sector of the types below that has an x record uses sprite
numbers from its marker fields without checking them `[static]`. Each such
sector must have exactly one claiming marker per slot.

A claiming marker is a status-10 sprite whose owner is that sector. Types 3, 5
and 8 claim slot 0; type 4 claims slot 1.

| Sector type | Needs |
|---|---|
| 604 teleport | slot 0: one type-8 marker (warp destination) |
| 613 step rotate, 615 and 617 rotate | slot 0: one type-5 marker (axis) |
| 614 and 616 slide | slot 0: one type-3 marker; slot 1: one type-4 marker |
| 612 path | its data must equal data1 of some type-15 path marker (status 16, with an x record) |

- **Stale marker values.** The file's own marker values are stale: 17,500 of
  them in the stock maps point past the sprite count `[data]`. Only a claiming
  marker replaces them. A sector whose type needs a marker must therefore have
  a claiming one.
- **Stock maps.** They satisfy every row with 0 violations `[data]`. Two
  claims for one slot depend on list order; the cook already refuses them.

### 3.5 Other indices

- **Slope-alignment byte.** For every sector with a non-zero slope-alignment
  byte (offset 33), `wallptr + value` must be less than numwalls.
  - Do not require `value < wallnum`: 3 stock sectors exceed their own wall
    count `[data]`. They read a wall of the next sector, as the original does
    (E2M6 sectors 178 and 179: 70 of 4; E4M3 sector 56: 128 of 4).
- **Tile numbers.** Every tile number must be 0..numtiles-1 for the stock plus
  custom tile set. That covers ceiling and floor tiles, wall tile and over
  tile, and sprite tiles. Tile animation ranges must stay inside the table,
  because the game adds frame counts to tile numbers.
  - **Sky:** the parallax tile plus every sky offset must be in the table.
    Stock offsets are 0..15.
- **Sector number.** Every sprite's sector must be 0..numsectors-1.
- **Sequence ids.** The map never names a sequence id. The game picks
  sequences by sprite type from its tables, so the type list of 3.3 bounds
  them, and both carts keep every SEQ resource.
- **Sound ids** in map data (generators, ambient sounds) are checked by the
  game; a missing sound is skipped.

### 3.6 Limits a map can reach only in play (not checkable from the file)

| Limit | Size | On overflow `[static]` |
|---|---|---|
| event queue | 1024 events | the event is dropped (section 4; was fatal) |
| active animation sequences | 1024 | the sequence is not started (section 4; a shipping build wrote past the table) |
| busy (moving) sectors | 128 | logged; the move is not started |
| ambient sound channels | 64 | extra generators are silent |
| sprite pool | P | the oldest gibs and effects are recycled |
| x-sprite table | see 3.2 | recycled; fatal only when nothing is recyclable |

**Enemy code units.** At map start the game loads the code units for every
enemy family the map can contain. That set is:

- its enemy sprites, the types its spawn markers name, and what those turn
  into (burning forms, cultist to beast, Cerberus to one-head);
- plus the multiplayer unit `mp` in a match.

The engine is fatal when that closure does not fit the code pool: 32 frames of
4 KiB, with 8 kept free while a map is loaded.

| Unit | Enemy types |
|---|---|
| ai_cult | cultists and their burning and prone forms, zombies, innocents |
| ai_garg | gargoyles |
| ai_ghost | phantasm |
| ai_beast | beast, tiny Caleb, pods and tentacles |
| ai_boss | Cerberus, Tchernobog |
| ai_water | bone eel, gill beast |
| ai_spid | spiders, hand, hell hound |
| ai_small | bat, rat |

- **Stock maps:** all 69 start.
- **Not measured:** a map with every enemy family, which loads all 8 units plus
  `mp`. Either measure that worst case once, with a synthetic map holding one
  enemy of each unit on ares, or make the bridge refuse a map whose units do
  not fit.

## 4. Game-side hardening (done)

The game now checks the records of section 3 itself. Each check is on a path
no stock map takes, so stock play and the oracle traces are unchanged.
`blood-trace --hostile` loads crafted bad maps, one record past a limit each.

**Refused at map start through the fatal path, with the check's own
message.** The pre-pass runs in code unit `gstart` (`db.c` `dbCheckMap`,
before any record is used, thin client included):

- the start sector, and pskybits 0..8;
- each sector's slope-alignment wall inside the wall table;
- trigger command 20 (the game's callback command) in any sector, wall or
  sprite extension record;
- for each map sprite:
  - its sector and its tile;
  - its status and type (section 3.3);
  - owner -1 except on markers;
  - an extension record on statuses 3, 4, 6, 11 and 16;
  - bytes 30-51 of its extension record zero;
  - its drop item;
  - an enemy spawn marker's type.

At level start, after the "absent in" deletions (`triggers.c`):

- the claiming marker of each slide, rotation and teleport sector
  (section 3.4);
- a path sector's path marker. The reference showed a message and went on
  with a stale sprite number; the map is now refused.

The loader's existing refusals stay: version, mark, extension-record counts,
and a sprite pool above 2048.

**Dropped, play goes on:**

- a multiplayer start marker with data1 of 8 or more names no zone;
- message numbers outside 0..31 show nothing;
- a full event queue drops the event;
- a full sequence table starts no new sequence, on the server and on a thin
  client;
- a gib wall with gib list 31 switches without gibs. The lists are 0..30, and
  the reference read past the table.

**Still for the cart loader (engine side).** The engine binds the sprite lists
from the stored sector and status before the game runs, and draws with the
tile numbers. Those two checks must happen in the loader too, before the bind.

## 5. Where this comes from (game side)

- **Level rows and user maps:** `levels.c`.
- **Map start:** `blood.c` (`StartLevelLoad`, `StartLevelPlay`, `PreloadCache`).
- **Record decoding and fatal checks:** `db.c`.
- **Table sizes and the pool check:** `gamemem.c`.
- **Start zones and links:** `warp.c`.
- **Markers, paths, slope alignment and messages:** `triggers.c`.
- **The crafted bad maps:** `test/hostile.c` (`blood-trace --hostile`).
- **Per-type tables:** `actor.c` and `player.c`.
- **Enemy code units:** `aiunit.c`.
- **Server map names:** `engine/net/qws_main.c`.
- **Carts and tracks:** `tools/cook/carts.py`.
