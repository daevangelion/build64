# Duke Nukem 3D: what the cook produces

Scope: what the cook must write into the Duke Nukem 3D cart (D30), section
by section of `docs/formats/n64-pack.md`, including the compiled CON scripts
and the MIDI songs with their instrument bank (D31). The data facts behind
each item are in `duke-data.md` (DD below), the simulation's needs in
`duke-sim.md` (DS below). Written by SpecDuke1 (dirty side, 2026-12-06).
Tags as in `docs/PROVENANCE.md` 6; sizes marked `[EST]` are estimates scaled
from the Shadow Warrior carts (`docs/formats/sizing-sw.md` revision 7), to
be replaced by the cook's measurement.

## 1. The cart

One cart, Duke Nukem 3D: Atomic Edition (D30): every file of `DUKE3D.GRP`
the game uses, and `DUKE.RTS` from the same directory. Inputs are checked
by SHA-256 before the cook starts (`DUKE3D.GRP`
`5eaee377b4d4bc3d541555f216032fbe22444a20d80108923fba97e5144c2fba`,
`DUKE.RTS` `3fbc1d9b221f2a6952825a511ed63756f8eac4f98001eb094a81f17cb0fd05e5`)
`[data]`; the cook reads nothing else from the data directory and reads
each GRP entry by the directory of DD 1. Single edition: no EDITION
resource (`eng_edition` gives 0).

| Section (id) | Content | Source | Size `[EST]` |
|---|---|---|---:|
| TPAL (1) | 26 lookups, 6 base palette variants | 2 | 87 KB raw |
| TABL (2) | sine and arctangent | `TABLES.DAT`, Blood's rule (DD 2.4) | 5,376 |
| TEXL (3), TDIR (16), TMET (17) | tile set 0: tiles 0..5,124 | 3 | 14.7 MB |
| MDIR (20), MBIT (21) | opacity masks of set 0 | as SW | 1.4 MB |
| B64M (24) | none: Duke has no voxel models | | 0 |
| MAPS (4), cores and records (256 + 2m, 257 + 2m) | 41 maps | 5 | 2.2 MB |
| static lists (0x4000 + m) | the Duke rule (SpecDuke2) | 5.4 | 6.6 MB |
| SFXT, SFXB (5, 6) | name-keyed samples, with the 10 taunts | 6 | 3.5 MB |
| MUSD, MUSB (7, 8) | none: no CD tracks | | 0 |
| music: songs and instrument bank (new, D31) | the 42 MIDI songs, the General MIDI bank | 8 | 1.3 MB + bank |
| B64G CON (new game resource) | the compiled scripts | 4 | 0.2 MB |
| B64G PALETTE (40) | the six base palettes | 2.3 | 4,608 |
| B64U UI (38) | Duke's front-end look | SpecDuke2's UI spec | small |
| B64V cutscenes (39) | the 11 ANM files | 7 | about 9 MB |

Estimated total with the 2 MiB image about 43 MB of 64 MiB, before the
instrument bank `[EST]`: the cart fits, as D30 expects.

## 2. Palettes (TPAL, PALETTE)

**Lookups.** L = 26 (`pal` 0..25). Lookup 0 is `PALETTE.DAT`'s shade table;
lookup p (1..25) is built by DD 2.2's rule from `LOOKUP.DAT` (row s, entry j
= T0[s][M_p[j]]). The cook builds them itself; no oracle export is needed
for the rule, but the tables are checked against an oracle export when DOF
has one (DD 2.2) `[static]`. `pal` 3 and 9 equal lookup 0 and may share it.

**Base palette variants** (Main, 2026-12-06, aligned with `duke-view.md`
9.2). V = 3, for the view's palette ids: id 0 draws `PALETTE.DAT`'s
palette, id 1 under water, id 5 slime / night vision; every other id draws
variant 0 with no rectangle. The title, 3D Realms logo and episode-1
ending palettes are not TPAL variants: no view draws with them (the title
is a cook-built still in the game palette, the logo screen and the ending
are front-end screens, `duke-ui.md` D1, D12). Colour 255 of the three is
black, as the game sets it; it is the transparent index in every case
(TPAL entry 255, alpha 0). The brightness rows follow `n64-tiles.md` 3
with SW's per-`pal` weighting. Size: 16 + 80 + 260 x 26 + 512 x 26 x 3 =
46,792 bytes before compression (5,984 on the cart, DukeCook measured).

**Translucency** comes from `PALETTE.DAT`'s 65,536-byte table as for SW; the
8,192 trailing bytes are ignored (DD 2.1).

**PALETTE resource (40).** Ids 0..5: the six base palettes, 768 bytes each,
6-bit components as stored (id 0 from `PALETTE.DAT`, ids 1..5 from
`LOOKUP.DAT`), for the game's fades and tints (SpecDuke2's view spec).

## 3. Tiles (TEXL, TDIR, TMET, masks)

- One tile set (0): `TILES000.ART`-`TILES019.ART`, tiles 0..5,119, every
  tile stored (the game names tiles in code and scripts, as Blood and SW).
- Five run-time tiles 5,120-5,124 as empty entries (DS 3.3's renumbering);
  the renderer fills them (camera screen, cutscene frame, the tilted view,
  the two save pictures; SpecDuke2).
- **Tile 560 (`MIRROR`) is stored empty** (`B64_TILE_EMPTY`): the game sets
  it to 0 x 0 at boot and every mirror wall's sector draws it (DD 5.2),
  like SW's 340.
- Every tile is judged under every `pal` the maps give it (DD 2.2: 0-8,
  10-18, 21-23, 25) and the player colours the game gives sprites at run
  time; a `pal` without a table draws as 0. The player colours are `pal`
  9-16: at map start each player sprite with `pal` 0 gets the next of
  9, 10, ... 16, wrapping after 16 (Main, 2026-12-06) `[static]`; they
  apply to the player tiles: 1400 (`APLAYERTOP`) to 1519, which holds
  `APLAYER` 1405, `PLAYERONWATER` 1420 and the dying frames up to
  `DUKELYINGDEAD` 1518 `[static]` (the tile names of the game's header).
- `picanm` words as in the ART files; the speed nibble is bits 24-27 and
  bits 28-31 are ignored (bit 31 is set in 674 tiles' words) (DD 1).
- Masks of set 0 (MDIR, MBIT) as for SW. Duke has no voxels: no B64M section
  (`--no-models`).

## 4. The compiled CON scripts (new game resource)

The game compiles `GAME.CON` (with `DEFS.CON`, `USER.CON`) into a script it
runs every tick (DD 7). Compiling on the cart needs about 0.5 MB at boot and
a slow keyword and label search `[static]`; the cart carries the compiled
result instead:

- **Who compiles.** A game-side host tool (GPL, `game/duke/tool/`, as
  `game/sw/tool/derived.c` for SW's tables) runs the game's own compiler on
  the three CON files read from the GRP and writes one image. The cook
  (MIT) stores that image as bytes, unchanged; `tools/build.py` runs the tool
  before the cook, as it runs `make sw-derived` for SW. The cook never
  parses or compiles CON itself. Beside the image the tool writes a plain
  list of the file names the compiled tables name (sound files, songs, map
  files), which the cook uses to choose the VOCs it stores (6); maps and
  songs it takes all of from the GRP.
- **Section.** A new B64G type `CON` (type 11, section id 43; Main,
  2026-12-06), id 0:
  the image, resident (`gameres` row), compressed in the pack. Read by
  `eng_res(ENG_RES_CON, 0, &bytes)`.
- **Contents** (the game side owns the layout; required parts):
  1. the script words, in the cart's byte order (big endian), position
     independent as compiled (DD 7: 16,207 words, 64,828 bytes; the
     encoded positions stay as they are);
  2. per tile 0..5,124: the actor entry as a script offset (none: -1) and
     the actor type byte (207 tiles have an entry);
  3. the tables the compiler fills: 44 level slots (file name, par time,
     designer time, title), 4 episode names, 4 skill names, the 192 message
     slots (125 filled), the sound table (450 ids: file name, pitch start,
     pitch end, priority, kind flags, volume), the music names (44 slots and
     the 2 extra songs), the `gamestartup` values and the Atomic flag;
  4. a header with a version and the SHA-256 of the three CON files it was
     made from; the game refuses an image whose version it does not know.
- **Size**: about 65 KB of script, 26 KB of tile entries and about 50 KB of
  tables (192 x 64 message bytes, 450 x 20 sound bytes, the names) before
  compression `[static]`. The labels (1,795 names) are not carried
  `[oracle con]`.
- **Read-only.** With the Atomic data nothing writes into the script after
  compiling (the only run-time write is for pre-1.4 scripts) `[static]`, so
  it is used in place on the cart and need not be saved (SpecDuke2's save
  spec).
- **Check.** The tool's script words equal `notes/SpecDuke1/script.bin` (SHA-256
  `c797e030…0c60`, little endian there) after byte-order conversion; a
  changed CON file changes the image's recorded hashes and the game logs
  the mismatch at boot.

## 5. Maps (MAPS, cores, records, lists)

### 5.1 Directory and cores

- All 41 map files of the GRP (`E1L1`-`E1L8`, `E2L1`-`E2L11`, `E3L1`-`E3L11`,
  `E4L1`-`E4L11`), directory names lower case (`e1l1` ...), tile set 0. `E1L8`
  is the user-map slot's map and is cooked like the others (DD 5.3).
- Cores as they are in the files: no transform of geometry or sprites (no
  group shift, no alignment-48 sprites, DD 5.1, 5.2). The start sector is the
  engine's `updatesector` result from the file's start (the loader's rule,
  DD 5.1).
- Core header fields `[static]`:
  - sprite pool P: DS 5.2's rule (the smallest power of two at least 1.5 x
    the oracle's peak live count; at least 2,048), the number filled in
    when DOF's peaks land;
  - `visibility` 512 (the scripts' default, DD 3); the game sets the frame's
    value itself;
  - `parallaxtype` 0, `pskybits` 3, `pskyoff[0..7]` by DD 4's table, the
    rest 0;
  - horizon scale (16.16): 17,408, 32,768 or 65,536 by DD 4's table, the
    value for a session that starts on that map. The game overrides it when
    a session carries 65,536 forward (DD 4); `E3L6` (no sky) gets 32,768.
- Irregular walls of `E2L4`, `E4L1`, `E4L2` (DD 5.1) are cooked unchanged
  and listed by map and wall in the cook's report, with a test that they
  survive the cook.

### 5.2 Mirror links

Each of the 12 mirror walls of DD 5.2 gets a plain mirror link entry
(`n64-map.md` 3, surface 2, `sector` = the wall's sector, `target` = the
wall, displacement 0), as SW's plain mirrors (`sw-cook.md` 6), at most 64 a
map (2 at most in the data). Duke has no window mirrors; its security
cameras are drawn by the game (SpecDuke2). Floor-over-floor rooms (a sector
effector pair the game draws) are SpecDuke2's view spec, not links.

### 5.3 Records

Duke's maps carry only the Build tables: each map's records section is the
empty records section SW writes (48 bytes, no records) `[data]` `[static]`.

### 5.4 Static lists

The cook lists sectors by Duke's static-sector rule when SpecDuke2's spec
gives it, in rule B's format (`n64-pack.md` 7), as for SW (`sw-data.md` 8).
The game's map start changes the pictures of the mirror sectors (DD 5.2);
their lists then fail the cart's key check, as SW's mirror sectors do.

## 6. Sounds (SFXT/SNDN, SFXB)

- Name-keyed directory (`n64-snd.md` 3.1, SNDN) as SW (`sw-data.md` 5): one
  record per distinct VOC of the GRP, by upper-case 8.3 name, with Blood's
  rate rule, B64A 4-bit. The cook stores the 325 VOCs the scripts name (the
  tool's list, 4) and drops the 6 named by no line (DD 6.2; Main,
  2026-12-06). The 14 names whose files are absent get no entry; the engine
  counts an absent name and stays silent.
- All encodings of DD 6.1: 8-bit unsigned (old and new block styles), the
  three 16-bit files, and `SNAKRM.VOC` with no samples (an entry of 0
  samples, or none: the game then plays nothing for that id either way).
- **Taunts**: `DUKE.RTS` lumps 1..10 under the names `RTS01`..`RTS10` (taunt
  n is lump n), as SW's `SW.RTS` (`n64-snd.md` 3.1). Lumps 0 and 11 are
  markers of 0 bytes and are not cooked (DD 6.3).
- Size: 6,831,154 samples at their own rates (DD 6.1) give about 3.5 MB at
  4 bits `[EST]`.

## 7. Cutscenes (B64V, 39)

All 11 ANM files (DD 8), rows in the GRP's directory order: 0 `LOGO`,
1 `CINEOV2`, 2 `CINEOV3`, 3 `RADLOGO`, 4 `DUKETEAM`, 5 `VOL41A`, 6 `VOL42A`,
7 `VOL43A`, 8 `VOL4E1`, 9 `VOL4E2`, 10 `VOL4E3` `[data]`; the original names
the file at each call site and the game port maps each to its row. Two
needs beyond SW's rows `[static]`:

- **Frame period, not rate.** Duke ignores the file's rate and shows frames
  at a period in 1/120 s chosen by the call site: 9, 10, 14 or 18 (DD 8's
  table), which are not whole frames per second, so the version 1 row's
  rate field cannot hold them. **Rule** (Main, 2026-12-06): a new B64V
  version whose row carries a frame period in 1/120 s, generic for every
  game (Blood's and SW's rows carry their own rates as periods, 120 / rate
  where that is whole); the engine's player times frames by it. The cook
  writes DD 8's periods for Duke: `LOGO` 9; `VOL41A`, `VOL4E2` 14;
  `CINEOV2`, `VOL42A` 18; every other 10. The layout of the field is the
  clean side's (`tools/cook/n64_cuts.py`'s format note).
- **Shown frames.** Frame 0 is the base picture only; frames 1..N-1 are
  shown, the first 10/120 s after the start (DD 8).
  The B64V row therefore holds F = N - 1 pictures: picture k is ANM frame
  k + 1 (the picture after decoding records 0..k+1); the base frame and the
  file's loop-back record are not stored (the game plays each once). LOGO:
  64 pictures, the last shown at 10 + 63 x 9 = 577 (Main, 2026-12-06, on
  `duke-audio.md` N9) `[static]`.

Size: 10,432,292 bytes of source at 320 x 200; SW's coding gave 0.9 x the
source size `[EST]`, about 9 MB.

## 8. Music: songs and the instrument bank (D31)

The engine's MIDI sequencer and sample synth are clean-side work (D31); the
cook must put into the pack:

- **Songs.** All 42 `.MID` files of the GRP, the bytes as stored (Standard
  MIDI File format 1, DD 9.2), 1,254,176 bytes, each found by its upper-case
  8.3 name; the game asks for a song by the name its compiled scripts hold
  (DD 9.1). One section with a name-sorted directory, read by byte range
  while a song plays or whole at song start (a song is 4,351 to 68,585
  bytes).
- **Sequencing rules the songs need** (DD 9.3, for the sequencer's spec):
  per-track selection by controllers 110/111 with General MIDI as device 0
  and 127 as every device; controller 112 replacing program changes and 113
  replacing volume on the tracks that hold them; track loops (116/117, count
  0 = for ever) and song loops (118/119); a song that ends restarts from its
  start. Running status, tempo meta events (up to 594 in one song), RPN
  pitch-bend range (controllers 100/101 with 6/38), bank select 0/32, and up
  to 2 system-exclusive messages per song occur `[data]`.
- **Instrument bank.** General MIDI programs and drums cooked from a
  permissively licensed SoundFont (D31). The Duke songs use 72 melodic
  programs and 45 percussion notes under the General MIDI track selection
  (DD 9.2); a bank holding only those is the smallest that plays every song
  (the shareware Blood and SW carts of D31 bring their own needs). Voices:
  at most 17 notes at once in the data, plus release tails (DD 9.2).
- **Section ids.** 26 (songs) and 27 (bank) (Main, 2026-12-06), free in
  `n64-pack.md` 2; format and names belong to the D31 format document
  (clean side).

## 9. Checks the cook adds for Duke

- Input hashes (1); the CON image's recorded CON hashes equal the GRP's (4).
- Every map file of the level table that exists is in MAPS; the three
  absent ones (`E1L9`-`E1L11`) are reported, not fatal (DD 5.3).
- Tile 560 empty; tiles 5,120-5,124 present as empty entries.
- Irregular walls listed and preserved (5.1).
- Every song and VOC name the CON image holds is either in the pack or in
  the report's list of absent files (the 14 VOCs of DD 6.2; no song is
  absent).
- Report per section raw, stored and room bytes, as `n64_pack.py --report`.

## 10. Rulings and what is open

Main's rulings of 2026-12-06:

- **Memory: stock 4 MiB first, as Blood.** Duke's game code is far smaller
  than SW's, so the cart is Pak-first (with a half-resolution tile set for
  consoles without one, as SW's `sizing-sw.md`) only if the measured image
  says so. The cook writes no half-resolution set (section 12 + 2t) until
  then.
- Ids: CON resource type 11, section 43 (4); music sections 26 and 27 (8).
- B64V: a new version with a frame period in 1/120 s (7).
- The 6 VOCs no script names are dropped (6).
- Run-time tiles 5,120-5,124 (3; DS 3.3).

Open: the sprite pool's number P in the cores (5.1, DS 5.2's rule), filled
in when DOF's peaks land.
