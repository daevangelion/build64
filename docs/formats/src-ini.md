# Source format: blood.ini and CRYPTIC.INI (episode and map definitions)

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec, read by the
clean cook (`tools/cook/src_ini`) and by the game-flow code. Rules:
[../PROVENANCE.md](../PROVENANCE.md).

Tags per PROVENANCE section 6; `[data]` = proved by a dirty-side parser
that applied the rules of section 2 to both files and cross-checked every
reference against BLOOD.RFF, sounds.rff, the loose map files and the Ogg
tracks (parser not distributed); `[static]` = how the game reads the keys.

## 1. Files

| file | bytes | role |
|---|---:|---|
| `blood.ini` | 13,092 | episodes and maps of Blood (6 episodes, 54 maps) |
| `cryptic/CRYPTIC.INI` | 4,035 | episodes and maps of Cryptic Passage (2 episodes, 14 maps) |

`[data]` Both are plain ASCII text with CR LF line ends (592 and 180 lines;
no lone LF, no byte above 127; blood.ini has 250 tab characters, used as
indentation). `blood.ini` has 76 comment lines, 61 sections, 389 key lines
and 66 empty lines (592 = 76 + 61 + 389 + 66); CRYPTIC.INI has 51 comments,
17 sections, 94 key lines and 18 empty lines (180 = 51 + 17 + 94 + 18). No
section name occurs twice in either file.

`[static]` The game reads **one** INI as the whole game definition. Blood
reads `BLOOD.INI`; Cryptic Passage is run with `CRYPTIC.INI` **instead**
(it does not inherit from or add to `blood.ini`). The cook therefore builds
one episode/map table per INI (per "game": Blood, Cryptic Passage).
Episodes are numbered from 1 in each file. The file names in the extract
are `blood.ini` (lower case) and `CRYPTIC.INI`; readers open them
case-insensitively.

## 2. Syntax as the game reads it

`[static]` The text is split into lines at CR, LF or CR LF. Each line is
trimmed of leading and trailing white space (space, tab, ...). Then:

| first character of the trimmed line | kind |
|---|---|
| (empty line) | ignored |
| `;` or `#` | comment, ignored |
| `[` and a `]` appears after position 0 | **section** header: the name is the text between `[` and the first `]`, trimmed |
| anything else, containing `=` after position 0 | **key line**: key = text before the first `=`, value = text after it, both trimmed |
| anything else | a "bare key" with no `=`: it matches a lookup of its own name and its value is that same text (no such line occurs in either file `[data]`) |

A line starting with `[` that has no `]` is treated as a key line (or bare
key). There are no quotes, no escapes, no continuation lines, and no
comments after a value: everything after the first `=` up to the end of the
line (trimmed) is the value, including `;` and further `=`.

Lookups:

* Section names and key names are compared **case-insensitively**.
* If a section name occurs more than once the **last** one wins
  (`[data]` this never occurs in the extract).
* A key is found only inside its section: from the line after the header up
  to the next header. The first matching key line wins.
* A missing key gives the default of section 3. A present key with an empty
  value (`Message1 =`) is the empty string.
* Integer values are parsed with C `strtol(value, 0, 0)`: leading white space
  skipped, optional sign, decimal, `0x...` hexadecimal or leading-`0` octal,
  parsing stops at the first non-digit; an empty or non-numeric string gives
  0 (not the default).

## 3. Keys

### 3.1 `[Install]`

`SourceDir` (`:.` in both files) is not read by the game logic `[static]`.

### 3.2 `[Episode1]` ... `[Episode7]`

Episodes are read for N = 1, 2, 3, ... and reading **stops at the first N
for which no `[EpisodeN]` section exists** (at most 7 episodes).
`[data]` Blood: 6 episodes; Cryptic Passage: 2.

| key | type | default | meaning |
|---|---|---|---|
| `Title` | string (first 31 characters kept) | the section name | episode name for menus |
| `BloodBathOnly` | int | 0 | non-zero: episode is deathmatch-only (not offered in single player) |
| `CutSceneALevel` | int | 0 | 1-based level number at whose start CutSceneA plays; 0 or absent: the first level. (The game stores `value - 1` when the value is > 0.) |
| `CutSceneA` | string path | empty | video played at entry to that level |
| `CutWavA` | string path or int | -1 | audio for CutSceneA: if the text parses as a **non-zero integer** it is taken as a resource id and no path; otherwise it is the path |
| `CutSceneB` | string path | empty | video played at episode end |
| `CutWavB` | string path or int | -1 | audio for CutSceneB, same rule |
| `Map1` ... `Map16` | string | -- | map section names in play order; reading **stops at the first missing `MapN`** (at most 16 maps per episode) |

Every `MapN` value must name an existing section; the original aborts with
"Section [x] expected" otherwise. `[data]` All 68 references resolve.

### 3.3 `[mapname]` sections

The section name (the `MapN` value) is also the **map resource name**: the
game opens the map named by it (case-insensitive), found first as a loose
`NAME.MAP` file and then as a MAP resource in BLOOD.RFF (`src-rff.md`).

| key | type | default | meaning |
|---|---|---|---|
| `Title` | string (31 chars kept) | the map name | level title; if it contains `/` or `\` only the text after the last one is shown |
| `Author` | string (31 chars kept) | empty | author |
| `Song` | string | empty | MIDI song **name** (a MID resource of sounds.rff, `src-sound.md`) |
| `Track` | int | -1 | CD (Red Book) track number; 2-9 in the extract; `blood%02i.ogg` |
| `EndingA` | int | -1 | 1-based number of the next map in this episode after a normal exit; -1 (or absent) = end of episode |
| `EndingB` | int | -1 | same for the secret exit |
| `Fog` | int | 0 | parsed and stored; no game code reads it `[static]` |
| `Weather` | int | 0 | parsed and stored; not read elsewhere `[static]` |
| `Message1` ... `Message32` | string (63 chars kept) | empty | level messages shown by number from map scripts; empty = none |

`Track` rule `[static]`: with CD audio on and `Track > 0` the game plays
the file `blood%02i.ogg` for the track; otherwise it plays the `Song`
(MIDI). Neither key = no music for the level. `[data]` Section keys used in
the extract: `Title`, `Author`, `Song`, `Track`, `EndingA`, `EndingB`,
`Message1`..`Message13`. A key `Authors` (e2m3) is a misspelling the game does
not read (that map's author is empty); `Lockmessage` (e6m7) is also not read.
`Fog` and `Weather` and the extension keys `CutScene`, `CutWav` and
`ShowEndingScreen` do not occur in either file.

Level order and exits `[static]`: the next map after a normal exit is the
map whose position in the episode equals `EndingA`; the secret exit goes to
`EndingB`; -1 means the episode ends (credits, the episode's `CutSceneB`).

## 4. Episode table `[data]`

| game | n | episode | title | maps | flags |
|---|---:|---|---|---:|---|
| Blood | 1 | Episode1 | The Way of All Flesh | 8 | CutSceneA/WavA = `movie\cs1.smk` / `movie\cs1822m.wav`; CutSceneB = `movie\cs2.smk` / `cs2822m.wav` |
| Blood | 2 | Episode2 | Even Death May Die | 9 | CutSceneB = `movie\cs3.smk` / `cs3822m.wav` |
| Blood | 3 | Episode3 | Farewell to Arms | 8 | CutSceneB = `movie\cs4.smk` / `cs4822m.wav` |
| Blood | 4 | Episode4 | Dead Reckoning | 9 | CutSceneALevel = 8; CutSceneA = `movie\cs5.smk` / `cs5822m.wav`; CutSceneB = `movie\cs6.smk` / `cs6822m.wav` |
| Blood | 5 | Episode5 | BloodBath | 11 | BloodBathOnly = 1 |
| Blood | 6 | Episode6 | Post Mortem | 9 | none |
| Cryptic | 1 | Episode1 | Cryptic Passage | 10 | CutSceneB = `cryptic.smk` / `cryptic.wav` |
| Cryptic | 2 | Episode2 | Cryptic BloodBath | 4 | BloodBathOnly = 1 |

(54 Blood maps + 14 Cryptic Passage maps = 68.) The `.smk` / `.wav` files
named for Blood's cutscenes are **not in the extract**; the only video is
`cryptic/CRYPTIC.ogv` (`src-sound.md`, section 7). Episode 4's cutscene A
plays at the start of its 8th map (`e4m8`, `CutSceneALevel = 8`); episode 1,
the only other episode with a CutSceneA, plays it at its first map.

## 5. Map table `[data]`

Columns: position in the episode, section/map name as written (the map
resource name is case-insensitive), `Title`, `Song`, `Track`, `EndingA`,
`EndingB`, the message numbers present (a present `MessageN` with an empty
value counts as present; `e1m1` Message1 and `e1m8` Message1 are empty).
`-` = key absent. `CP:` rows are in CRYPTIC.INI; each map exists as a MAP
resource (Blood: in BLOOD.RFF; Cryptic Passage: as loose `*.MAP` in `cryptic/`).

### Blood, Episode 1 - The Way of All Flesh

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | e1m1 | Cradle to Grave | UNHOLY | 3 | 2 | 2 | 1,2,3,5,6,7,8,9,11 |
| 2 | e1m2 | Wrong Side of the Tracks | cblood10 | 8 | 3 | 3 | 11,12,13 |
| 3 | e1m3 | Phantom Express | - | 9 | 4 | 4 | 1-5 |
| 4 | e1m4 | Dark Carnival | cblood4 | 4 | 5 | 8 | 1-4 |
| 5 | e1m5 | Hallowed Grounds | - | - | 6 | 6 | - |
| 6 | e1m6 | The Great Temple | cblood5 | 5 | 7 | 7 | 3,4 |
| 7 | e1m7 | Altar of Stone | cblood7 | 8 | - | - | - |
| 8 | e1m8 | House of Horrors | cblood4 | 8 | 5 | 5 | 1 |

### Blood, Episode 2 - Even Death May Die

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | e2m1 | Shipwrecked | CBLOOD2 | 7 | 2 | 2 | 2 |
| 2 | e2m2 | The Lumber Mill | cblood3 | 9 | 3 | 3 | - |
| 3 | e2m3 | Rest for the Wicked | cblood5 | 5 | 4 | 4 | 1 |
| 4 | e2m4 | The Overlooked Hotel | cblood1 | 9 | 5 | 9 | 2 |
| 5 | e2m5 | The Haunting | cblood7 | 6 | 6 | 6 | - |
| 6 | e2m6 | The Cold Rush | cblood10 | 8 | 7 | 7 | - |
| 7 | e2m7 | Bowels of the Earth | cblood2 | 7 | 8 | 8 | - |
| 8 | e2m8 | The Lair of Shial | cblood6 | 6 | - | - | - |
| 9 | e2m9 | Thin Ice | cblood3 | 9 | 5 | 5 | - |

### Blood, Episode 3 - Farewell to Arms

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | e3m1 | Ghost Town | cblood8 | 6 | 2 | 2 | - |
| 2 | e3m2 | The Siege | - | - | 3 | 3 | - |
| 3 | e3m3 | Raw Sewage | cblood10 | 8 | 4 | 4 | - |
| 4 | e3m4 | The Sick Ward | cblood9 | 7 | 5 | 8 | 1 |
| 5 | e3m5 | Spare Parts | cblood1 | 9 | 6 | 6 | 1,2 |
| 6 | e3m6 | Monster Bait | cblood3 | 7 | 7 | 7 | - |
| 7 | e3m7 | The Pit of Cerberus | unholy | 3 | - | - | - |
| 8 | e3m8 | Catacombs | cblood7 | 5 | 5 | 5 | - |

### Blood, Episode 4 - Dead Reckoning

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | e4m1 | Butchery Loves Company | cblood4 | 9 | 2 | 2 | - |
| 2 | e4m2 | Breeding Grounds | cblood10 | 8 | 3 | 3 | - |
| 3 | e4m3 | Charnel House | cblood7 | 5 | 4 | 4 | - |
| 4 | e4m4 | Crystal Lake | cblood2 | 7 | 5 | 9 | - |
| 5 | e4m5 | Fire and Brimstone | - | - | 6 | 6 | - |
| 6 | e4m6 | The Ganglion Depths | - | - | 7 | 7 | - |
| 7 | e4m7 | In the Flesh | - | - | 8 | 8 | - |
| 8 | e4m8 | The Hall of the Epiphany | unholy | 2 | - | - | - |
| 9 | e4m9 | Mall of the Dead | - | - | 5 | 5 | - |

### Blood, Episode 5 - BloodBath (deathmatch only)

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | bb1 | The Stronghold | unholy | 3 | - | - | - |
| 2 | bb2 | Winter Wonderland | cblood2 | 5 | - | - | - |
| 3 | bb3 | Bodies | cblood7 | 6 | - | - | - |
| 4 | bb4 | The Tower | cblood9 | 7 | - | - | - |
| 5 | bb5 | Click! | cblood10 | 8 | - | - | - |
| 6 | bb6 | Twin Fortress | cblood3 | 9 | - | - | - |
| 7 | bb7 | Midgard | cblood6 | 6 | - | - | - |
| 8 | bb8 | Fun With Heads | cblood8 | 6 | - | - | - |
| 9 | DM1 | Monolith Building 11 | cblood8 | 6 | - | - | - |
| 10 | DM2 | Power! | cblood8 | 6 | - | - | - |
| 11 | DM3 | Area 15 | cblood8 | 6 | - | - | - |

### Blood, Episode 6 - Post Mortem

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | e6m1 | Welcome to Your Life | cblood4 | 9 | 2 | 2 | - |
| 2 | e6m2 | They Are Here | cblood3 | 9 | 3 | 3 | - |
| 3 | e6m3 | Public Storage | cblood5 | 5 | 4 | 4 | - |
| 4 | e6m4 | Aqueducts | cblood1 | 9 | 5 | 5 | 1 |
| 5 | e6m5 | The Ruined Temple | cblood7 | 6 | 6 | 6 | - |
| 6 | e6m6 | Forbidden Rituals | cblood10 | 8 | 7 | 9 | - |
| 7 | e6m7 | The Dungeon | cblood2 | 7 | 8 | 8 | 1,2,3 |
| 8 | e6m8 | Beauty and the Beast | cblood6 | 6 | - | - | - |
| 9 | e6m9 | Forgotten Catacombs | cblood3 | 9 | 7 | 7 | - |

### Cryptic Passage (CRYPTIC.INI), Episode 1 - Cryptic Passage

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | cp01 | Boat Docks | cblood8 | 6 | 2 | 2 | - |
| 2 | cp02 | Old Opera House | PESTIS | 2 | 3 | 3 | - |
| 3 | cp03 | Gothic Library | cblood10 | 8 | 4 | 4 | - |
| 4 | cp04 | Lost Monastery | cblood9 | 7 | 5 | 5 | - |
| 5 | cp05 | Steamboat | cblood1 | 9 | 6 | 6 | - |
| 6 | cp06 | Graveyard | cblood3 | 7 | 7 | 10 | - |
| 7 | cp07 | Mountain Pass | unholy | 3 | 8 | 8 | - |
| 8 | cp08 | Abysmal Mine | cblood7 | 5 | 9 | 9 | - |
| 9 | cp09 | Castle | cblood7 | 5 | - | - | - |
| 10 | cpsl | Boggy Creek | cblood7 | 5 | 7 | 7 | - |

### Cryptic Passage, Episode 2 - Cryptic BloodBath (deathmatch only)

| # | map | title | song | track | A | B | messages |
|---:|---|---|---|---:|---:|---:|---|
| 1 | cpbb01 | Crypt of Despair | unholy | 3 | - | - | - |
| 2 | cpbb02 | Pits of Blood | cblood2 | 5 | - | - | - |
| 3 | cpbb03 | Unholy Cathedral | cblood7 | 6 | - | - | - |
| 4 | cpbb04 | Deadly Inspirations | cblood7 | 6 | - | - | - |

`Author` is "Sunstorm Interactive" for all 14 Cryptic Passage maps; in blood.ini
it names the Monolith level designers. Message texts are not reproduced
here: the cook copies them from the INI (maximum 63 characters each).
blood.ini has 34 `MessageN` keys on 13 maps, 32 of them non-empty
(non-empty counts: e1m1 8, e1m2 3, e1m3 5, e1m4 4, e1m6 2, e2m1 1, e2m3 1,
e2m4 1, e3m4 1, e3m5 2, e6m4 1, e6m7 3; `e1m8` has one empty `Message1`);
CRYPTIC.INI has none. (`Message` numbers are the indices that scripted
map objects ask for; see the map/trigger spec.) e6m7 also has a
`Lockmessage` line that the game does not read.

## 6. Cross-checks `[data]`

* Every one of the 68 map names resolves to a map: Blood's 54 in
  BLOOD.RFF (type MAP), Cryptic Passage's 14 as loose `*.MAP` files
  (`CP01`...`CP09`, `CPSL`, `CPBB01`...`CPBB04`). BLOOD.RFF also holds
  one MAP that no INI references: `BB9`.
* Every `Song` named in the two files exists as a MID resource of
  sounds.rff and every MID resource is named by at least one map.
* Every `Track` (2-9) has a file `blood0N.ogg`.
* 61 maps have a `Song`; 62 have a `Track`; 6 have neither (E1M5, E3M2,
  E4M5, E4M6, E4M7, E4M9); E1M3 has a track but no song (its `Song` line is
  commented out). Commented-out `;Song` / `;Track` lines exist for E1M3,
  E3M2, E4M5-E4M7 and E4M9 and have no effect.
* Maps with neither `EndingA` nor `EndingB` (21): e1m7, e2m8, e3m7, e4m8,
  e6m8, all 11 BloodBath maps, all 4 Cryptic BloodBath maps and cp09. Normal exit
  from one of these ends the episode (`[static]`: -1).
