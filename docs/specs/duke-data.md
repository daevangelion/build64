# Duke Nukem 3D: data facts for the cook

Scope: what the cook and the game need to know about Duke Nukem 3D's data
(D30, D31) beyond the file formats: the group file, the palettes and the
`pal` tables the game builds, shade rows, sky and visibility, maps, sounds
and taunts, the CON scripts, the cutscenes, the 42 MIDI songs and which
level plays which, and the data's irregularities. Written by SpecDuke1
(dirty side, 2026-12-06) from the player's data, the game reference and the
engine the reference is built with. Tags as in `docs/PROVENANCE.md` 6.

Evidence:

- `[data]` claims are printed by `notes/SpecDuke1/dukedata.py` in the vault
  (`dukedata.py DATA_DIR [grp art pal maps voc rts anm mid con misc]`), run on
  `$B64_WORK/data/duke/`.
- `[oracle con]`: the reference game's own CON compiler, linked alone with
  stand-ins for everything it does not reach and run on the player's
  `GAME.CON` (`notes/SpecDuke1/conharness.c`, `conbuild.sh`; output
  `con.json`, the compiled script `script.bin`). Not the full oracle.
- `[static]`: read in the game reference (`$B64_WORK/ref/duke-game`) or in
  the engine and libraries the reference is built with (vault). The engine
  directory of the Duke reference is byte-identical to the one the Shadow
  Warrior oracle is built on (same commit; `diff -r` of the two vault trees
  is empty) `[static]`, so every engine rule `sw-data.md`, `sw-sim.md` and
  `sw-view.md` measured on that oracle holds for Duke's engine too.
- No Duke oracle fixture existed when this was written. Claims to confirm
  against `docs/specs/duke-oracle-fixtures.md` (OracleDuke) are marked
  "to confirm".

Names in capitals with a tile number (`LA` 89) are the names `DEFS.CON`, a
data file, gives those tiles.

## 1. Files and the group file

The extract (`$B64_WORK/data/duke/`, GOG Atomic Edition 1.5) holds
`DUKE3D.GRP` and loose copies of `GAME.CON`, `USER.CON`, `DEFS.CON`,
`PALETTE.DAT`, `TABLES.DAT` and the three `DEMO*.DMO`, each byte-equal to its
GRP entry; `DUKE.RTS` exists only loose `[data]`. The cook reads every game
file from the GRP and `DUKE.RTS` from the directory.

**GRP layout** `[data]` (all integers little endian):

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 12 | `KenSilverman` |
| 12 | 4 | entry count N (456) |
| 16 | 16 x N | per entry: name (12 bytes, upper-case 8.3, NUL padded), size (u32) |
| 16 + 16 N | | the bodies, in directory order, with no gaps or padding |

`DUKE3D.GRP`: 44,356,548 bytes, SHA-256 `5eaee377b4d4bc3d541555f216032fbe22444a20d80108923fba97e5144c2fba`;
directory 7,312 bytes; the bodies end exactly at the file's end; names
unique `[data]`.

| Class | Entries | Bytes |
|---|---:|---:|
| `TILES000.ART`-`TILES019.ART` | 20 | 20,349,623 |
| maps `E1L1`-`E1L8`, `E2L1`-`E4L11` (.MAP) | 41 | 4,982,218 |
| sounds (.VOC) | 331 | 6,952,749 |
| songs (.MID) | 42 | 1,254,176 |
| cutscenes (.ANM) | 11 | 10,432,292 |
| CON scripts | 3 | 232,664 |
| `PALETTE.DAT`, `LOOKUP.DAT`, `TABLES.DAT` | 3 | 101,404 |
| demos (.DMO) | 3 | 36,782 |
| `D3DTIMBR.TMB` (FM timbre bank, 256 x 13 bytes) | 1 | 3,328 |
| `DUKE3D.BIN` (4,000 bytes: an 80 x 25 text-mode screen, character and attribute bytes) | 1 | 4,000 |

`D3DTIMBR.TMB` only serves an FM synthesizer (the game registers it with
its music driver at boot) `[static]`; the General MIDI path of D31 does not
use it. `DUKE3D.BIN` is not opened by the game reference `[static]`.

**ART** `[data]`: 20 files, tiles 0..5,119 in contiguous slots, 3,546 of
them non-empty (the last, 5,119, is non-empty); 20,308,343 texels; largest
320 x 200 (3,280, 3,281, 3,290-3,293); 2,410 non-empty tiles have a side
that is not a power of two. Animation types of non-empty tiles: none 3,427,
oscillating 35, forward 79, backward 5. The animation speed nibble (bits
24-27) is the only use of bits 24-31: bit 31 is set in 674 non-empty tiles'
words (bits 28-31 = 8) and in no other `[data]`; the engine reads bits 24-27
as the speed `[static]` and ignores bits 28-31.

Run-time tiles above the ART range: the game uses the top five numbers of
its tile table, which has 9,216 entries in the reference: 9,211 (a camera
screen's picture), 9,212 (the cutscene frame), 9,213 (the loaded save's
picture), 9,214 (the tilted view when the player dies), 9,215 (the save
picture) `[static]`. All five are view or front-end tiles (SpecDuke2's
specs). The port renumbers them to 5,120-5,124 in the same order (Main,
2026-12-06; `duke-sim.md` 3.3): no data names them `[static]`, and no data
names 5,120-5,124 either: the maps' highest tile is 5,119, no CON line holds
a literal 5,120-5,124, and the scripts' reserved names 6,132-6,143 are never
used `[data]` (`dukedata.py ... rttiles`).

## 2. Palettes and lookups (`pal`)

### 2.1 `PALETTE.DAT`

82,690 bytes `[data]`:

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 768 | base palette: 256 x (R, G, B), each 0..63 |
| 768 | 2 | shade row count (u16): 32 |
| 770 | 8,192 | shade table: 32 rows x 256 entries, row 0 first |
| 8,962 | 65,536 | translucency table, 256 x 256 |
| 74,498 | 8,192 | trailing bytes the engine never reads |

The engine takes the file as the "format 7" palette because (size - 65,536 -
770) is a multiple of 256, reads the count from offset 768 and stops after
the translucency table `[static]`; the last 8,192 bytes are neither a copy
of the shade table nor of the translucency table `[data]`. Colour 255 is
(63, 0, 63) in the file `[data]`. Row 0 of the shade table is the identity
except one entry: index 239 gives 143 `[data]`. The translucency table's
diagonal holds i at 246 of 256 entries; the table is not symmetric (63,210
of 65,536 entries differ from their transpose) `[data]`.

### 2.2 How the game builds its `pal` tables

The game builds every `pal` table once at boot from `LOOKUP.DAT` (10,266
bytes) `[static]`:

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 1 | remap count K (25) |
| 1 | 257 x K | per remap: `pal` number (1 byte, read as signed), then 256 palette indices M |
| 6,426 | 5 x 768 | five more base palettes (2.3) |

`[data]`: K = 25, the file ends exactly after the five palettes. `pal`
numbers in file order: 1, 2, 6, 7, 8, 3, 4, 5, 9, 10, 12, 13, 15, 16, 18, 19,
11, 14, 17, 20, 21, 22, 23, 24, 25: every number 1..25 once, none negative.

Rule `[static]`: the table of `pal` p has 32 rows; row s, entry j is
T0[s][M_p[j]], where T0 is `PALETTE.DAT`'s shade table (2.1). That is the
"fog (0,0,0)" case of `sw-data.md` 2.1: the game passes no fog colour for
any remap, so no closest-colour search is involved and the cook can build
all tables itself from the two files. `pal` 0 is T0 itself.

- `pal` numbers built: 0..25, 26 tables, 212,992 bytes `[static]` `[data]`.
  None above 25 exists; a `pal` with no table draws as `pal` 0, as in
  `sw-data.md` 4 `[static]`.
- Remaps 3 and 9 are the identity, so `pal` 3 and 9 equal `pal` 0 `[data]`.
- Remap 4 maps index 255 to 0; every other remap keeps 255 `[data]`. 255 is
  the transparent index and is tested on the texel before the lookup
  `[static]`, so this changes nothing drawn.
- `pal` values the maps use (sector floors and ceilings, walls, sprites):
  0-8, 10-18, 21-23, 25 `[data]`; the game gives other values to sprites it
  spawns (for example player colours) `[static]`.
- Fixture wanted: an oracle export of the 26 finished tables, as
  OracleSW's `palookup.bin` for SW, to check the rule byte for byte (to
  confirm).

### 2.3 Base palettes

Six full 256-colour palettes, 6-bit `[data]` `[static]`:

| Id (proposed) | Source | When the game shows it |
|---:|---|---|
| 0 | `PALETTE.DAT` 0..767 | normal play |
| 1 | `LOOKUP.DAT` first extra palette | the viewing player's sector has `lotag` 2 (under water) |
| 2 | second | the viewing player's sector ceiling is tile 200-202 (`FLOORSLIME`), or night vision is on |
| 3 | third | title screen |
| 4 | fourth | the 3D Realms logo screen |
| 5 | fifth | episode 1's ending picture |

The game sets colour 255 to (0, 0, 0) in palettes 0, 1 and 2 when it loads
them (not in 3, 4, 5) `[static]`; in the files colour 255 of 1 and 2 is
(63, 0, 63) and of 3, 4, 5 is (63, 63, 63), (28, 0, 50), (61, 61, 61)
`[data]`. None of the five extra palettes equals the base palette `[data]`.
The choice is made when the player's sector or night vision changes and is
part of the player's state in the original (a pointer to one of the
palettes); the port keeps it as the id above `[static]`. Each cutscene
carries its own palette (section 8). Drawing (one base palette per frame,
TPAL variants as Blood's three) is SpecDuke2's view spec; the cook carries
all six (`duke-cook.md` 2).

### 2.4 `TABLES.DAT`

8,448 bytes. Its first 4,096 bytes (2,048 x i16 sine) and next 1,280 bytes
(640 x i16 arctangent) equal both the values the engine computes for itself
at start-up (truncated 16,384 sin(i pi / 1024) and 64 x 1,024 atan((i - 639.5)
/ 160) / pi; 0 differences each) and Blood's `tables.dat` (first 5,376
bytes byte-equal) `[data]`. The other 3,072 bytes are fonts the engine does
not take from the file `[static]`. The cart's TABL section is Blood's,
unchanged.

## 3. Shade rows

The engine's row rule is the one `sw-data.md` 3 measured on the same
engine: row = clamp((distance term >> 8) + shade, 0, 31) `[static]`. The
distance term starts from the global `visibility`, which Duke sets from the
viewing player before every frame `[static]`:

- the player's visibility starts at the CON value `DEFAULTVISIBILITY` (512
  in `USER.CON`, passed by `gamestartup`) `[data]` `[static]`;
- firing most weapons sets it to 0 for a muzzle flash; each later frame
  moves it a quarter of the way back to 512 while it differs by more than 8,
  then sets 512 `[static]` (view state, not simulation: SpecDuke2);
- the sector's own `visibility` byte scales the term as in every Build map
  `[static]`: 7,902 sectors have 0, the other 7,331 sectors (of 15,233) a
  non-zero value, most often 16, 32, 64, 48 and 8 `[data]`. (Main,
  2026-12-06: the 41 maps of `DUKE3D.GRP` hold 14,680 sectors, as
  `duke-static.md` 3 counts; the 15,233 here counts more map files than
  the GRP's 41, so its split is approximate until recounted on the 41.)

## 4. Sky

The map files carry no sky fields. At every map start the game sets, for
each sector in index order whose ceiling is parallaxed (`ceilingstat` bit 0),
the sky from that sector's ceiling tile `[static]`:

1. every sky tile offset (`pskyoff`, 256 entries) to 0;
2. if the horizon scale (`parallaxyscale`) is not 65,536, it becomes 32,768;
3. by tile: `CLOUDYOCEAN` 78: scale 65,536. `MOONSKY1` 80: offsets 6 = 1,
   1 = 2, 4 = 2, 2 = 3. `BIGORBIT1` 84: 5 = 1, 6 = 2, 7 = 3, 2 = 4. `LA` 89:
   scale 17,408 (16,384 + 1,024); offsets 0..7 = 1, 2, 1, 3, 4, 0, 2, 3.
   Any other tile: nothing more;
4. tiles per panorama `pskybits` = 3 (8 tiles).

Consequences `[static]`:

- The last parallaxed ceiling in sector order decides the offsets; floors
  are never looked at.
- Once 78 has set 65,536, step 2 never lowers it again: the scale stays
  65,536 for every later map of the session until a new game starts (a new
  game sets the scale to 0, so its first map gets 32,768 or 17,408). Saved
  games keep `pskyoff`, `pskybits` and the scale. The horizon scale is
  therefore session state, not a per-map constant: the cook writes the map's
  own value (the session has just started), and the game overrides it.
- A map with no parallaxed ceiling changes none of the three; `E3L6` is the
  only one and draws no sky `[data]`.
- `parallaxtype` is set to 0 at every map start; `parallaxyoffs` stays at
  the engine's 0 `[static]`.

Per map, for a session that starts on that map `[data]` (sky tiles = the
distinct tiles of parallaxed ceilings; "last" decides the offsets):

| Maps | Sky tiles (last) | Offsets | Scale |
|---|---|---|---:|
| `E1L1 E1L2 E3L1-E3L5 E3L7-E3L9 E3L11 E4L2-E4L7` | 89 (89) | `LA` | 17,408 |
| `E1L3-E1L6 E3L10 E4L10` | 95 (95) | all 0 | 32,768 |
| `E1L7 E2L1-E2L5 E2L9 E2L10` | 84 (84) | `BIGORBIT1` | 32,768 |
| `E1L8 E2L6-E2L8` | 80 (80) | `MOONSKY1` | 32,768 |
| `E2L11` | 1082 (1082) | all 0 | 32,768 |
| `E4L1` | 79, 98, 99, 815 (99) | all 0 | 32,768 |
| `E4L8` | 99 (99) | all 0 | 32,768 |
| `E4L9` | 78, 94 (94) | all 0 | **65,536**, and 65,536 for `E4L10`, `E4L11` when reached from `E4L9` in one session |
| `E4L11` | 84, 99 (99) | all 0 | 32,768 |
| `E3L6` | none | unchanged | unchanged |

`CLOUDYSKIES` 79 ceilings (in `E4L1`) are also panned by the game's view
code (up to 127 sectors) `[static]`: view state, SpecDuke2.

## 5. Maps

### 5.1 The files

41 maps, all version 7, no bytes after the sprite table `[data]`. Largest:
845 sectors (`E4L10`), 5,471 walls (`E2L8`), 1,278 sprites (`E4L11`); all
within the engine's version-7 limits (1,024 / 8,192 / 4,096) `[data]`
`[static]`. Every map sprite has `statnum` 0, every sprite's `sectnum` is a
valid sector, every sector's wall range lies inside the wall table, and no
sprite has alignment 48 `[data]`.

What the engine's map loader does `[static]` (the same engine as
`sw-cook.md` 3): it clears alignment 48 (none in Duke), inserts the sprites
in index order into the head-discipline lists, and recomputes the start
sector with `updatesector` from the file's start position and start
sector. The game takes the start sector from that result.

**Irregular walls** `[data]` (cook unchanged, as `sw-data.md` 4): a wall
whose `nextwall` w' does not point back (`nextwall` of w' is not the wall):

| Map | Walls |
|---|---|
| `E2L4` | 1643, 1644, 1645, 1646 |
| `E4L1` | 207, 211 |
| `E4L2` | 579, 580, 581, 585, 586, 587 |

No wall is unreachable through `point2` in any map `[data]`.

### 5.2 What the game changes at map start

The game, not the cook, does these at map start, before tick 0 `[static]`;
they are listed so that the cook does not do them twice and so that the
cook's derived data (static lists, polygons) stays valid:

- every sector's `extra` becomes 256; sectors with `lotag` 20 or 22 whose
  floor is below the ceiling get `lotag` bit 15;
- the sky (section 4);
- sprites of tile 10 (`GPSPEED`) set their sector's `extra` to their
  `lotag` and are deleted; sprites of tile 7 (`CYCLER`) enter the game's
  cycler table (at most 256) and are deleted;
- every remaining sprite is started by the game's spawn code, which may
  insert further sprites and change pictures, sizes and `cstat`; sector
  effector sprites (tile 1) with `lotag` 14 are started after all others;
- **mirrors**: each wall whose `overpicnum` is 560 (`MIRROR`), with `cstat`
  bit 5 and a `nextsector`, whose `nextsector`'s ceiling is not already 560:
  that sector's ceiling and floor tiles become 560 (at most 64 mirrors).
  [data] 12 such walls in 8 maps: `E1L1` 2, `E1L2` 2, `E2L6` 2, `E2L7` 2,
  `E3L11` 1, `E4L1` 1, `E4L2` 1, `E4L6` 1;
- the size of tile 560 is set to 0 x 0 once at boot (the ART files give it a
  size) `[static]`;
- animated walls (fan tiles 407 and 412, force fields 663-665, the
  screen-break and poster tiles) are listed by the game (at most 512);
  force-field walls get `cstat` 0 (shade above 31) or `cstat` bits 0, 2, 4,
  6, 8 set; every wall but mirror and force-field walls gets `extra` -1
  (poster walls then keep their tile number there);
- a wall whose `overpicnum` is a fan tile (407, 412) sets `cstat` bits 0
  and 6 on **wall 0**, not on itself (the original writes the table's first
  record) `[static]`. Only `E4L1` has such walls (2); its wall 0 has `cstat`
  0 in the file `[data]`, so wall 0 becomes blocking at map start. The game
  port keeps this.

Nothing moves sector groups at load (unlike `sw-cook.md` 2) `[static]`.

### 5.3 The level table

`USER.CON` names 4 episodes ("volumes") of 11 level slots each (44 slots)
with file, par time, designer time and title `[data]`:

| Episode | Slots with a map file |
|---|---|
| 0 "L.A. MELTDOWN" | 0-7: `E1L1`-`E1L8`; slots 8-10 name `E1L9`-`E1L11`, which the GRP does not hold |
| 1 "LUNAR APOCALYPSE" | 0-10: `E2L1`-`E2L11` |
| 2 "SHRAPNEL CITY" | 0-10: `E3L1`-`E3L11` |
| 3 "THE BIRTH" | 0-10: `E4L1`-`E4L11` |

Slot (0, 7) is titled "USER MAP" with par time "99:99" and is the slot the
game gives a user map; `E1L8.MAP` is an 8-sector, 37-sprite map `[data]`
`[static]`. Par and designer times are 5-character text, not all numbers
(`E1L10` "0T:HX", `E1L11` "08:67") `[data]`. A level exit goes to the next
slot of the same episode, or to the secret slot a secret exit's sprite
`lotag` names; the end of an episode comes from the scripts' end-of-game
command (the bosses), not from the slot count
`[static]`. Episodes 1-3 have 11 maps, episode 0 has 7 story maps plus the
user-map slot. Skill names (4) and episode names come from `USER.CON`
`[data]`.

## 6. Sounds

### 6.1 The files

331 VOC files, 6,831,154 samples, about 709 seconds, all mono `[data]`:

| Rate (Hz) | Files |
|---:|---:|
| 8,000 | 165 |
| 11,025 | 100 |
| 10,989 | 27 |
| 5,988 | 31 |
| 22,050 | 6 |
| 6,000 | 1 |
| 10,869 | 1 |

Encodings: 8-bit unsigned PCM in 327 files (142 with old-style blocks, 185
with new-style blocks); 16-bit signed PCM in `HEADRIP3.VOC`,
`SHOTGUN7.VOC`, `WHISTLE.VOC` (11,025 Hz); `SNAKRM.VOC` (43 bytes) holds one
new-style block of 16 bytes stating 8,000 Hz and 0 bits per sample: no
samples `[data]`. Block types present: 1 (sound), 2 (continuation), 5
(text), 9 (new-style sound) `[data]`.

### 6.2 The sound table

The sound table (id to file, pitch range, priority, kind flags, volume) is
data in `USER.CON` (`definesound`), compiled by the game (section 7)
`[data]` `[static]`:

- 376 `definesound` lines, ids 0..397 (374 distinct: ids 261 and 323 are
  defined twice, with the same file); the table holds 450 ids `[data]`
  `[static]`.
- 339 distinct files are named. 14 are not in the GRP: `B3ATK01 FAN
  HLMEXHAL HLMINHAL HOVER JACUZZI2 JOKE TURRAT TURRDY TURRPN TURRRG TURRRM
  VPISS2 YES` (.VOC). A missing file makes the sound silent; the game goes on
  `[static]`. 6 VOCs are named by no line: `BLANK DSCREM38 PAIN13 PAIN28
  PIGWRN PISSIN01` `[data]`.
- The game asks for sounds by id only; no game code names a VOC file
  `[static]`.

As for Shadow Warrior (`sw-data.md` 5), the cook writes a name-keyed sample
directory (`n64-snd.md` 3.1, SNDN), one record per distinct VOC, keyed by
its upper-case 8.3 name, with Blood's rate rule; the game looks samples up
through the compiled table's file names. Which sounds the simulation waits
on, and their playing rules, are SpecDuke2's (audio).

### 6.3 Taunts: `DUKE.RTS`

188,954 bytes, SHA-256 `3fbc1d9b221f2a6952825a511ed63756f8eac4f98001eb094a81f17cb0fd05e5`
`[data]`. Layout `[data]`: a 12-byte header (`IWAD`, u32 lump count 12, u32
directory offset), lumps, and a directory of 12 x 16 bytes (u32 offset, u32
size, 8-byte NUL-padded name):

| Lump | Name | Bytes |
|---:|---|---:|
| 0 | `REMOSTRT` | 0 (marker) |
| 1-10 | `BCNTRL01 DIEFO002 HURTS000 LUCKY02 PAYBK003 SCUM01 UGLY01 WASTE003 YOUSUK01 DSCREM04` | 23,909; 14,197; 14,150; 15,637; 17,315; 32,964; 15,823; 12,154; 12,038; 30,563 |
| 11 | `REMOSTOP` | 0 (marker) |

Lumps 1-10 are VOC files `[data]`. Taunt n (1..10, Alt + F1..F10 in the
original) plays lump n; lumps 0 and 11 are never played; a taunt plays
locally and is sent to the other players, and only one plays at a time (a
7-tick lock) `[static]`. Taunts are not simulation state.

## 7. The CON scripts

`GAME.CON` (151,190 bytes) includes `DEFS.CON` (35,992) and `USER.CON`
(45,482) `[data]`; the game compiles the three at boot into a word-coded
script that the simulation runs every tick `[static]`. The compiler's
result on the player's data `[oracle con]`:

| Item | Value |
|---|---|
| edition the scripts declare | Atomic (the compiler's "1.4 / 1.5" flag set by the scripts; it switches the Atomic-only weapon, item and `gamestartup` values on) |
| compiled script | 16,207 32-bit words, 64,828 bytes (the reference's buffer: 32,784 words) |
| labels | 1,795 (names of 64 bytes and values); used only while compiling `[static]` |
| tiles with an actor script | 207 (the highest tile 4,887); 7 of them marked as user actors |
| level slots filled | 44; titles and file names as 5.3 |
| quotes | 125 of the 192 message slots |
| sounds | 374 ids (6.2) |
| music | 44 level slots and 2 extra songs (section 9) |
| script SHA-256 | `c797e030b29d52a205e38fbac87a6f9d4d4b39e872e7b9a58f51f3f7d8850c60` |

- **Position independent.** Script addresses inside the script (jumps,
  action, move and AI references, the per-tile entry points' targets) are
  stored as the offset from the script's start plus -2^31: 4,015 such words,
  and no word that looks like a host address `[oracle con]`. Running
  actors keep script positions in their game record in the same encoded form
  `[static]`. The per-tile entry table is the one place holding real
  pointers in the reference (one per tile); the port keeps offsets.
- **Compiled result as cart data.** Compiling on the cart would need the
  232,664 bytes of text and the label tables (up to 4,096 x 68 bytes) at
  once, and a linear keyword and label search per token `[static]`; the
  recommendation is to compile at cook time with the game's own compiler
  (a game-side tool, as `game/sw/tool/derived.c` runs Shadow Warrior's
  palette code) and carry the result: `duke-cook.md` 4.
- The compiled script is deterministic: the same text gives the same words
  `[oracle con]` (two runs, same SHA-256).
- `gamestartup` values the game reads from the scripts (default visibility
  512, impact damage, health, armour, respawn times 768 for actors, running
  speed, gravity, blast radii, maximum ammunition, `QSIZE` 64 debris
  sprites, freeze bounces 3, trip bomb laser mode 0) are part of that
  result `[data]` `[static]`.

## 8. Cutscenes (ANM)

11 files, all 320 x 200 "Large Page File" animations with an `ANIM`
content type `[data]`. The header's frame rate is not used: the game shows
frame 1 ten 120-Hz units after the start, then frames 2..N-1 at a fixed
period per call site (frame 0 is the base picture and is never shown on its
own) `[static]`. Each file's palette (8-bit components) is used divided by 4
`[static]`. Key presses skip a cutscene `[static]`.

| File | Frames | Bytes | Period (1/120 s) | When `[static]` |
|---|---:|---:|---:|---|
| `LOGO.ANM` | 65 | 1,507,336 | 9 | at start-up, before the title |
| `VOL41A.ANM` | 47 | 1,810,645 | 14 | starting episode 3 at its first slot, single player, parental lock off; with `BRIEFING.MID` |
| `VOL42A.ANM` | 42 | 1,113,050 | 18 | after `VOL41A` |
| `VOL43A.ANM` | 42 | 1,831,249 | 10 | after `VOL42A` |
| `CINEOV2.ANM` | 158 | 655,497 | 18 | end of episode 1 (Lunar Apocalypse), lock off |
| `CINEOV3.ANM` | 181 | 395,044 | 10 | end of episode 2 (Shrapnel City), lock off |
| `RADLOGO.ANM` | 2 | 66,162 | 10 | after `CINEOV3` |
| `VOL4E1.ANM` | 47 | 517,262 | 10 | end of episode 3 (The Birth), lock off |
| `VOL4E2.ANM` | 51 | 1,103,718 | 14 | after `VOL4E1` |
| `VOL4E3.ANM` | 81 | 1,365,862 | 10 | after `VOL4E2` |
| `DUKETEAM.ANM` | 2 | 66,467 | 10 | after episode 3's end screens (the Atomic Edition shows it there only) |

Episode 0 ends with still pictures (tiles from 3,240 and the boss frames)
under base palette 5, no ANM `[static]`. The sounds cued on given frames
of each cutscene are SpecDuke2's (audio). [data] frame counts are the
header's record counts, equal to its frame counts.

## 9. Music

### 9.1 Which song plays when

The `music` lines of `USER.CON` give two lists `[data]` `[static]`:

- `music 0`: the extra songs: `GRABBAG.MID` (the title screen, and when
  music is switched on in the options outside a level) and `BRIEFING.MID`
  (the episode 3 introduction, 8).
- `music 1`-`music 4`: 11 songs per episode, slot by slot. At every map
  start the game plays the song of slot 11 x episode + level `[static]`.

| Episode | Slots 0-10 |
|---|---|
| 0 | `STALKER DETHTOLL STREETS WATRWLD1 SNAKE1 THECALL AHGEEZ DETHTOLL STREETS WATRWLD1 SNAKE1` |
| 1 | `FUTURMIL STORM GUTWRNCH ROBOCREP STALAG PIZZED ALIENZ XPLASMA ALFREDH GLOOMY INTENTS` |
| 2 | `INHIDING FATCMDR NAMES SUBWAY INVADER GOTHAM 233C LORDOFLA URBAN SPOOK WHOMP` |
| 3 | `MISSIMP PREPD BAKEDGDS CF LEMCHILL POB WAREHAUS LAYERS FLOGHORN DEPART RESTRICT` |

(`.MID` omitted.) Episode 0's slots 7-10 repeat slots 1-4 (`E1L8`, the user
map, plays `DETHTOLL`); slots 8-10 have no map. All 42 songs are used
`[data]`: 40 for levels (44 slots, 4 repeats) and the 2 extra.

Rules `[static]`: a song repeats from its start when it ends (and loops
inside itself by its own controllers, 9.3); a new map stops the current song
and starts its own; pausing pauses it; the end-of-level score screen stops
it and plays a sound (not a song); a cheat steps through the 44 slots in
order. A demo being played back does not change the song.

### 9.2 The files

All 42 are Standard MIDI Files of format 1; division 144 (26 songs) or 120
(16) ticks per quarter note; 6 to 23 tracks; 1,254,176 bytes; 158.7 minutes
end to end without repeats; longest `233C` 400 s, shortest `BRIEFING` 48.5 s
`[data]`. 16 songs carry 1 or 2 system-exclusive messages (the rest none).
Controllers used (songs): 0 bank select (27), 1 modulation (28), 6 and 38
data entry (42, 26), 7 volume (42), 10 pan (42), 11 expression (14), 32
bank select LSB (4), 91 reverb (42), 93 chorus (41), 98/99 NRPN (16),
100/101 RPN (42), and the extended controllers of 9.3 `[data]`.

Under the General MIDI selection of 9.3 `[data]`:

- 72 melodic programs: 0, 1, 4, 7, 9-14, 16, 18, 28-31, 33-39, 43-52, 58,
  60-63, 70, 71, 73, 76, 79-82, 84, 87-98, 101, 102, 108, 112, 114-122;
- 45 percussion notes on channel 10: 31, 33, 35-38, 40-66, 69, 70, 73-77,
  80-82, 84, 85;
- at most 17 notes sounding at once in one song (`MISSIMP`), then 16
  (`STALKER`), 15 (`GRABBAG`), 14 or fewer in the other 39 (counted from
  note-on to note-off on the played tracks; release tails not counted).
  The voice budget of D31 needs this plus the release tails.
- tempo changes: one or two in most songs, 4 in `ALIENZ`, 594 in
  `INTENTS`, 567 in `WHOMP`.

### 9.3 Extended controllers (for the D31 sequencer)

The songs use the game's music library's extended-MIDI controllers 110-119
(songs using each: 110 in 26, 111 in 25, 112 in 5, 113 in 11, 116 and 117
in 25, 118 and 119 in 16; 114 and 115 in none) `[data]`. Their meaning, as
the library plays them `[static]` (General MIDI is "device" 0; 127 means
every device):

- **Track selection (110, 111)**, decided per track before playing, from
  the track's events in order: a 110 whose value is 0 or 127 includes the
  track; the first 110 of the track, if it names another device, excludes
  it unless a later 110 with 0 or 127 includes it again; a 111 with 0 or
  127 excludes it. A track with neither is played. Under this rule the
  songs play 6 to 17 of their tracks (`233C` 12 of 18, `GLOOMY` 11 of 23)
  `[data]`.
- **Program (112)**: a track that contains any 112 ignores its ordinary
  program changes and takes 112's value as the program instead. **Volume
  (113)**: likewise for controller 7, with 113 as the channel volume.
- **Track loop (116, 117)**: 116 marks a loop start in its track with a
  count (0 = for ever, else the number of repeats); 117 with value 127 jumps
  the track back to its start mark while the count lasts. **Song loop
  (118, 119)**: the same, for every track at once (the position of each
  track and the tempo state at the 118 are restored at the 119). 116 values
  seen: 0 and, in `233C`, 3 `[data]`.
- 114/115 (contexts) are unused.

From the data: 26 songs select tracks (110/111); 25 of them loop per track
(116/117), and `BRIEFING`, the 26th, has no loop controller and repeats as
a whole when it ends; the other 16 select no tracks and loop as a whole
(118/119) `[data]` `[static]`. No song uses both kinds of loop.

## 10. Demos

`DEMO1.DMO`-`DEMO3.DMO` are recordings of the DOS game 1.5 (version byte
117): episode 2 slot 10, episode 3 slot 10, episode 3 slot 1; one player;
2,706, 3,936 and 3,237 input records `[data]`. The game reference plays only
recordings made by itself (version 133 for the Atomic data) and refuses these
three, so its title loop shows no demo `[static]`. They are not cart data.

## 11. Irregularities (summary)

| Item | Section | Handling |
|---|---|---|
| 8,192 unread bytes after the translucency table | 2.1 | not cooked |
| shade row 0 not the identity at index 239 | 2.1 | cooked as is |
| remap 4 sends 255 to 0 | 2.2 | harmless (255 tested before the lookup) |
| `pal` 3 and 9 identity remaps | 2.2 | cooked as tables (equal to 0) |
| horizon scale sticky across maps | 4 | game state; the game overrides the cooked value |
| `E3L6` has no sky | 4 | none |
| irregular `nextwall` in `E2L4`, `E4L1`, `E4L2` | 5.1 | cooked unchanged; listed in the cook report |
| tile 560 sized in ART, 0 x 0 at run time | 5.2 | cooked as empty (`duke-cook.md` 3) |
| level slots naming absent maps (`E1L9`-`E1L11`) | 5.3 | the front end hides them |
| 14 sound files named but absent; 6 present but unnamed | 6.2 | silent ids; unnamed files not cooked |
| `SNAKRM.VOC` has no samples; three 16-bit VOCs | 6.1 | cook: empty sample; 16-bit converted like the rest |
| sound ids 261, 323 defined twice | 6.2 | the later line wins in the compiled table, same file |
| DOS demos the reference refuses | 10 | not cooked |
