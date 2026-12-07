# Native format: the cart pack

Status: file table version 2 (CartFit, 2026-11-18: compressed sections;
version 1, M1Lead, had 16-byte entries and no compression). Writer
`tools/cook/n64_pack.py` and `tools/restab/restab.py` (encoder
`tools/restab/lz.py`); reader `engine/res/pack.c`, `engine/res/filetable.c`
and `engine/res/lz.c`. Rules: `docs/architecture.md` 4.3, 4.4.

## 1. Placement

The pack is one file table followed by every native section
(`include/b64/res.h` gives the table layout, section 3 below). The ROM
build binds it at ROM offset `B64_PACK_OFFSET` = 2 MiB
(`engine/res/module.mk`, generated `pack_bind.h` with its size, checked by
`tools/restab/packbind.py` with the builder's own reader, which also
refuses a pack that would end past the 64 MiB cart). The host reads the
same ROM file through `--cart`. At boot of a map scene the engine reads the
table (one DMA chain) into the `io` row and keeps it resident; a section is
found by one binary search and read by one chain of DMA pieces of at most
4 KiB to a 16-byte aligned address, where it is used in place, after a
decode in place when it is stored compressed (section 4).

## 2. Section ids

| Id | Section | Read | Stored | Format |
|---:|---|---|---|---|
| 1 | TPAL lookup palettes | boot, resident (`tiles` row) | compressed | `n64-tiles.md` 3 |
| 2 | TABL math tables | boot, resident (`io` row) | as used (fixed buffer; does not compress) | sine (2048 x i16) then arctangent (640 x i16), big endian, from the player's `tables.dat` |
| 3 | TEXL tile texel store | by piece, on demand (tile cache) | as used | `n64-tiles.md` 2 |
| 4 | MAPS map directory | map load | compressed | below |
| 5..8 | sound: SFXT, SFXB, MUSD, MUSB (`n64_pack.py --sound`) | streamed by engine/snd (`audio` row) | as used | engine/snd, `tools/cook/n64_snd.py`, `n64_music.py` |
| 12 + 2t | TDIR of tile set t's half-resolution set (Shadow Warrior carts, `tools/cook/shadow/cart.py`; `--no-half` leaves it out) | map load, resident, in place of 16 + 2t on a console without an Expansion Pak | compressed | `n64-tiles.md` 6 |
| 16 + 2t | TDIR tile directory of tile set t (0 Blood, 1 Cryptic Passage) | map load, resident; with a half-resolution set bound, 8-byte entries by byte range for the 2D layer | compressed; as used in a pack with section 12 + 2t | `n64-tiles.md` 1 |
| 17 + 2t | TMET tile sizes and animation words of tile set t | map load, resident | compressed | `n64-tiles.md` 4 |
| 20 + 2t | MDIR texel mask directory of tile set t (always, both sets) | map load, `map` row | compressed | `n64-masks.md` |
| 21 | MBIT texel mask bitmaps of both tile sets | 64-byte blocks on a texel query miss | as used | `n64-masks.md` |
| 24 | B64M voxel model impostors and `voxel.dat`'s tile-to-model table (always; `n64_pack.py --no-models` leaves it out) | boot, resident (`tiles` row) | compressed | `n64-models.md` |
| 25 | B64M of the half-resolution set (with section 12) | boot, resident, in place of 24 on a console without an Expansion Pak | compressed | `n64-tiles.md` 6 |
| 26 | MIDD MIDI songs: directory, song records, Standard MIDI Files (D31; carts whose data has MIDI songs and no CD music: the Blood and Shadow Warrior shareware, Duke) | directory and records checked at boot; a song's record by byte range at its start, into the song row | as used | `n64-midi.md` |
| 27 | MIDB MIDI instrument bank: the songs' samples, B64A (with 26) | by byte range at a song's start, into the song row | as used | `n64-midi.md` |
| 32..35 | B64G game resources: SEQ, QAVSIM, COSINE, SURFACE (`n64_pack.py --game`) | boot, before `game_init`, resident (`gameres` row) | compressed | `n64-game.md` |
| 36 | B64G game resource QAV (`--game`) | directory at boot (`gameres` row); bodies by byte range on request | as used | `n64-game.md` |
| 37 | B64G game resource INI (`--game`) | boot, resident (`gameres` row) | compressed | `n64-game.md` |
| 38 | B64U UI section: front-end look and message lines (`n64_pack.py --ui`) | game scene boot, resident (engine/ui's own 8 KiB buffer; 1,104 B for Blood) | as used (fixed buffer) | `n64-ui.md` |
| 39 | B64V cutscenes, version 2 (each row's frame period in 1/120 s, `eng_cut_period`): one row per animation in the game's animation order, at most 16 (Shadow Warrior, `tools/cook/shadow/cart.py`: 0..3 SW.ANM, SWEND.ANM, SUMOCINM.ANM, ZFCIN.ANM; Duke Nukem 3D: the 11 ANM files, `docs/specs/duke-cook.md` 7) | rows at boot; frames by byte range while playing | as used | `tools/cook/n64_cuts.py` |
| 40..42 | B64G game resources PALETTE, PLOCK, EDITION (Shadow Warrior) | boot, resident (`gameres` row) | as used | `n64-game.md` |
| 43 | B64G game resource CON (Duke Nukem 3D: the compiled scripts, `docs/specs/duke-cook.md` 4) | boot, resident (`gameres` row), read-only | compressed | `n64-game.md` |
| 256 + 2m | map m core | map load, `map` row | compressed | `n64-map.md` |
| 257 + 2m | map m game records | map load, `map` row, handed to `game_map_start` | compressed | `n64-map.md` 5 |
| 0x4000 + m | map m static lists (`n64_pack.py --lists`; `B64_BAKE=1`, the default, architecture D25) | header and directory at map load (`map` row); a sector's stream by byte range when the flood reaches it, into the lists cache (`lists` row) | as used (each sector's stream compressed) | section 7 |

"Compressed" means: stored compressed when the stream, rounded up to 16,
is smaller than the section rounded up to 16 (`n64_pack.compressible`
names the ids; every one of them is read whole by `b64_pack_load`). A
section read by piece or byte range is never compressed; `b64_pack_rom`
and `b64_pack_load_part` refuse a compressed one.

Map directory (MAPS): header 16 bytes (`B64D`, version, count, 0), then one
16-byte entry per map: name (12 bytes, lower case, NUL padded), section id
of its core (BE16), tile set (1 byte), 0.

## 3. File table

Big endian. Header, 32 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64F` |
| 4 | u32 | version = 2 |
| 8 | u32 | entry count (at most 1024) |
| 12 | u32 | table bytes: 32 + 24 x count |
| 16 | u32 | pack bytes (a multiple of 16, at most 64 MiB) |
| 20 | u32 | CRC-32 of bytes 0..19 followed by the entries |
| 24 | u32 x 2 | 0 |

Entry, 24 bytes, ids strictly increasing:

| Offset | Type | Field |
|---:|---|---|
| 0 | u32 | id (not 0) |
| 4 | u32 | offset from the first byte of the table, a multiple of 16 |
| 8 | u32 | size: the section's bytes as used (what `b64_pack_find` reports) |
| 12 | u32 | CRC-32 of the stored bytes |
| 16 | u32 | stored bytes: the size, or fewer when compressed (then more than the 16-byte stream header) |
| 20 | u32 | room: the bytes a whole-section load needs at its destination, the size rounded up to 16 (as used) or that plus the stream's margin (compressed) |

The first section starts at the table's size rounded up to 16; each stored
section is padded with zeros to 16 and the next follows; stored sections do
not overlap and end within the pack. Every caller of `b64_pack_find` sizes
its buffer from `room` and reads the section's bytes as `size`.

## 4. Compressed sections

A byte-oriented LZ in the LZ4 family, the project's own (encoder
`tools/restab/lz.py`, decoder `engine/res/lz.c`, shared by host and cart).

Stream: a 16-byte header, big endian: `B64Z`, raw bytes (the entry's
size), margin (room minus the size rounded up to 16, a multiple of 16),
CRC-32 of the raw bytes; then sequences. A sequence is a token byte (high
nibble: literal count; low nibble: match length - 4; a nibble of 15
continues in the following bytes, each added, until one below 255), the
literals, then, unless the stream ends right after the literals, a
big-endian 16-bit distance (1..65535) back from the next raw byte and the
match length's continuation bytes. The last sequence has literals only and
a low nibble of 0.

Loading (`b64_pack_load`): one DMA chain reads the stored bytes, rounded up
to 16, to `dst + room - pad16(stored)`; their CRC-32 is tested against the
entry (fatal "check word"); the stream is decoded forward to `dst`; the
bytes from the size to the next multiple of 16 are zeroed and the decoded
bytes are written back from the data cache (the RDP reads TPAL from RDRAM).
No memory beyond the destination's room is used. The in-place rule: a
sequence is parsed whole before it writes, and its last raw byte must lie
before the first stored byte not yet read; the decoder checks it for every
sequence (and every bound of the stream), so no stream, however damaged,
makes it write past unread input, outside the room or beyond the size
(fatal "compressed stream refused (code)", codes in `engine/res/lz.h`).
The cook's margin is the smallest multiple of 16 for which its stream
passes. A fast path takes the common short sequence (counts below 15,
distance of 8 or more) with 8-byte word copies while the unread input is
at least 64 bytes ahead of the output.

Check words: the stored bytes' CRC-32 is always tested. The decoded bytes
are tested against the stream's own CRC-32 on the host and in test builds
(`B64_TEST=1`) on the cart (fatal "decoded check word"); a shipping cart
does not test them: on ares that second check costs more than the cart read
the compression saves (section 6). The cook decodes every stream again with
the engine's rules (`lz.decode`) before it writes the pack.

The map core's margin borrows the free `map` row after the core's own
bytes (`engine/res/map.c`), where the sprite table, side tables and
scratch are allocated next; every other caller allocates `room`.

The renderer's static lists (section 7) decode a sector's stream in parts,
one per frame within the frame end's time budget (`b64_lz_begin`,
`b64_lz_run`: whole sequences until a stated number of raw bytes is out;
the checks and results are those of `b64_lz_decode`, which is the same
decode run to the end).

Tests: `make lz-unit` (`tools/restab/lz_tests.py` against
`engine/res/test/lz-test.c`): round trips over every coding path, every
byte of each stream flipped three ways (refused, or the same bytes; never a
write outside the buffer, checked by guard bytes), a margin stated 16 bytes
too small (refused by the in-place rule), 300 random streams behind a valid
header, and the Python decoder refusing exactly what the engine refuses.
Negative controls through the production path (`test/run/m1-controls.py`,
`n64_pack.py --break`): `lz-stored` (a stored byte flipped: check word),
`lz-stream` (the first match's distance before the first byte, table
check words recomputed: stream refused), `lz-raw` (a literal flipped,
check words recomputed: decoded check word; on the host, and on the cart
in a test build with `--ares`).

## 5. Cook and the whole-campaign cart

`python3 -m tools.cook.n64_pack --maps NAMES -o PACK [--tiles used|all]
[--snapshot MAP=SNAP] [--game] [--sound] [--ui] [--xsprite-growth MAP=N]
[--lz-cache DIR] [--report JSON]`.
`--sound` adds the sound sections 5..8;
`--game` adds the game resource sections 32..37 (`n64-game.md`);
`--ui` adds the UI section 38 (`n64-ui.md`);
`--xsprite-growth` sets a map's growth in its records header (default
512, `n64-map.md` 5). `--tiles used` stores only the
tiles the named maps draw (scene packs); `all` stores both tile sets whole
(the cart's real store). `--snapshot` takes a map's sector, wall and sprite
tables from an oracle world snapshot (`docs/specs/oracle-fixtures.md` 5)
for posed pictures; the game records are then left out. `--break` writes a
pack that is wrong in one stated way (negative controls of
`test/run/m1-controls.py` and `test/run/rom-size-controls.py`). Cooked
tiles are cached per tile content under
`$B64_WORK/content/tiles-v<version>/` (`n64-tiles.md`), compressed
streams per section content under `$B64_WORK/content/lz-v1/`. The
report gives raw, stored and room bytes per section and totals per kind.

The campaign pack: the 69 maps of the data extract less BB9 (68 maps, left
out by Main's decision), both tile sets whole, game resources, sound and
UI:

```
python3 -m tools.cook.n64_pack --maps e1m1,e1m2,e1m3,e1m4,e1m5,e1m6,e1m7,e1m8,\
e2m1,e2m2,e2m3,e2m4,e2m5,e2m6,e2m7,e2m8,e2m9,e3m1,e3m2,e3m4,e3m5,e3m7,e3m3,e3m6,\
e3m8,e4m1,e4m2,e4m3,e4m5,e4m6,e4m8,e4m7,e4m9,e4m4,bb2,bb3,bb4,bb1,bb5,bb6,bb7,bb8,\
e6m1,e6m3,e6m8,e6m2,e6m4,e6m9,e6m5,e6m6,e6m7,dm1,dm2,dm3,cp01,cp02,cp03,cp04,\
cp05,cp06,cp07,cp08,cp09,cpbb01,cpbb02,cpbb03,cpbb04,cpsl \
 --tiles all --game --sound --ui -o PACK
```

(one comma-separated argument; about 85 s with warm caches). The ROM:
`make rom B64_PACK=PACK B64_GAME=blood B64_TEST=0 ROUTE_PAD=4096 SCENE=test/scenes/cart-blood.route`
(ROUTE_PAD as `test/scenes/cart-blood.route` says),
which boots into the front end's title; `test/run/rom-size-gate.py` stops
the ROM rule when n64tool's output exceeds 67,108,864 bytes (negative
control: `test/run/rom-size-controls.py`, a pack ending 16 bytes past the
cart, refused by `packbind.py`).

The shareware pack (`--data-set shareware`): Blood shareware v1.11 alone,
from `$B64_WORK/data/blood-sw/` or the directory `--data` names (the
public installer unpacks to one: `tools/cook/blood/shareware.py`,
`src-sw-installer.md`), its eight maps:

```
python3 -m tools.cook.n64_pack --data-set shareware \
 --maps e1m1,e1m2,e1m3,e1m4,e1m5,e1m6,e1m7,e1m8 --tiles all --game --sound --ui -o PACK
```

One tile set (0): `SHARE000.ART` (tiles 0..4095) and the font tiles
4096 + 96 n + glyph the game builds from the colour QFN fonts (ids 0..4)
of its `BLOOD.RFF` (`tools/cook/blood/gui.py`); no section of tile set 1
(the engine binds the masks and tiles of the map's set only). No music
sections 7, 8 (no CD tracks; the engine counts a track it lacks and stays
silent). UI with the shareware look (title picture 2046, `n64-ui.md` 3). The cook
fails on any file it reads outside the data directory, the repository,
the Python installation and its own caches (`$B64_WORK/content/sw`,
so no cached byte comes from another data set): a Python audit hook on
every open of the process; `--snapshot` and `--art`, which would read
elsewhere, are refused. Every file of the data directory named like a
shareware data file must be that file (its SHA-256 from
`src-sw-installer.md` 3) before the cook starts, and every data file read
must be one of them before the pack is written. The report's `inputs`
(also printed) lists every data file read with its SHA-256. ROM: as above
with the shareware pack; `test/run/campaign.sh --data-set shareware` runs
its smoke. `tools/build.py` runs the cook and the ROM build for either data
set (`docs/BUILDING.md`).

**The two-cart set** (user, 2026-12-02; `tools/cook/carts.py`): Blood ships
as two carts, `--cart blood` (blood.ini episodes 1-5: E1-E4, BloodBath
bb1-bb8 and dm1-dm3; 45 maps) and `--cart pp-cp` (blood.ini episode 6 Post
Mortem, CRYPTIC.INI episodes 1-2: cp01-cp09, cpsl, cpbb01-cpbb04; 23 maps):

```
python3 -m tools.cook.n64_pack --cart blood|pp-cp --tiles all --game --sound --ui --art effect=rows:1 -o PACK
```

Each pack holds its maps (`--maps` defaults to them and may name no
other), and with `--tiles all` the cart's closure instead of the whole
game: the tile sets its maps use, each whole (Blood's cart: set 0 only; its
TDIR, TMET and MDIR of set 1 are absent, as in the shareware; leaving out
tiles of a used set that only the other cart's maps name failed: the game
draws tile 2635 at the end of E4M8, `tools/cook/carts.py`). The masks of its sets, the CD tracks its
maps name (Plasma Pak & Cryptic Passage: 2, 3, 5-9; track 4 is E1-E4's
only), the UI section with its look and cart id (`n64-ui.md` 2, 3).
Kept whole on both: every sound effect (the game names most effect ids in
its code and map records, which the cook cannot see; SEQ and QAV frames
name 76,128 of the 10,931,296 sample bytes), the voxel models, the game
resources and both INI files (the level table is the same on both carts;
the front end hides the episodes whose maps are not in the pack). A
resource the game asks for and the pack lacks is logged (`res-miss: tile
T of set S` and `play-res: absent_tiles=N`, engine/res/tilecache.c;
`res-miss: music track T`, engine/snd), and the campaign scenes fail on
it (`test/run/campaign.py --cart`; its control: `--break
absent-weapons`). The ROMs: `test/run/ship.sh OUTDIR` (cart 1
`build64-blood-<sha>.z64`, cart 2 `build64-blood-pp-cp-<sha>.z64`, the
shareware). Measured at m8-cartsplit (cart bytes; the whole campaign as
merge set 14 cooked it):

| Class | Whole campaign | Blood | Plasma Pak & Cryptic Passage |
|---|---:|---:|---:|
| art (TEXL, TDIR, TMET, TPAL, B64M) | 21,469,904 | 18,217,168 | 21,164,192 |
| masks (MBIT, MDIR) | 2,454,400 | 2,351,152 | 2,454,400 |
| sound effects | 10,963,024 | 10,963,024 | 10,963,024 |
| music | 12,069,440 | 12,069,440 | 11,050,848 |
| maps (cores, records, MAPS) | 3,875,792 | 2,313,264 | 1,562,576 |
| game resources, UI, TABL | 282,288 | 282,320 | 282,336 |
| pack | 51,118,704 | 46,199,040 | 47,479,072 |
| cart end (2 MiB + pack) | 53,215,856 | 48,296,192 | 49,576,224 |
| free of 64 MiB | 13,893,008 | 18,812,672 | 17,532,640 |

**The Duke Nukem 3D cart** (D30, `docs/specs/duke-cook.md`;
`tools/cook/duke/cart.py`): `python3 -m tools.cook.duke.cart --lists --ui
[--con-dir DIR] -o PACK` cooks `DUKE3D.GRP` (checked by SHA-256) into one
tile set (0..5,124 and the UI's 5,125..5,421, no
half-resolution set), TPAL with 26 lookups and three base palette variants
(view ids 0, 1, 5),
41 maps with their rule-D static lists (`docs/specs/duke-static.md`,
`n64_lists --sw duke`), the VOCs the scripts name (no taunts), the 11
cutscenes (B64V), PALETTE (40), the compiled CON image (43, from the game
side's `make duke-con`) and the UI section; the MIDI songs and bank (26,
27) come from `n64_midi` (D31). `tools/cook/duke/check.py` validates every
section of the pack against the data before the cook writes it. Measured
at m10-duke-cook3 (cart bytes; sprite pool 4,096, cutscene rows of R - 1
frames, the DCON version 2 image of 80,372 bytes, no taunts; the 42 songs
with their extended controllers resolved in the stripped SMF,
`n64_midi.sections(..., extended=True)`, the largest song set 65,504 of the
65,536-byte song row; `tools/build.py --input`, `--complete`; the ROM
37,027,840 bytes):

| Class | Duke Nukem 3D |
|---|---:|
| art (TEXL, TDIR, TMET, TPAL) | 13,111,456 |
| masks (MBIT, MDIR) | 1,254,992 |
| sound effects | 3,638,128 |
| music (songs 26: 1,026,928; bank 27: 754,016, 587 samples) | 1,780,944 |
| maps (cores, records, MAPS) | 2,038,976 |
| static lists | 4,690,672 |
| cutscenes | 8,356,256 |
| game resources (PALETTE, CON), UI, TABL | 45,872 |
| file table | 3,376 |
| pack | 34,920,672 |
| cart end (2 MiB + pack) | 37,017,824 |
| free of 64 MiB | 30,091,040 |

## 6. Measured (Blood 1.21 data, 2026-11-18)

Whole campaign, bytes as used and stored (cart bytes are the stored bytes
rounded up to 16):

| Kind | Sections | As used | Stored | Ratio |
|---|---:|---:|---:|---:|
| map cores | 68 | 8,706,176 | 3,616,732 | 0.415 |
| map records | 68 | 2,153,648 | 321,343 | 0.149 |
| TEXL | 1 | 20,728,208 | 20,728,208 | as used |
| MBIT (both sets, `n64-masks.md` 4) | 1 | 2,427,040 | 2,427,040 | as used |
| MDIR | 2 | 36,640 | 27,342 | 0.746 |
| TDIR | 2 | 75,504 | 51,472 | 0.682 |
| TMET | 2 | 82,400 | 37,105 | 0.450 |
| TPAL (version 6, three base palette variants; ViewFx, `--tiles all` pack of e1m1, e1m2) | 1 | 28,832 | 9,532 | 0.331 |
| TABL | 1 | 5,376 | 5,376 | as used |
| MAPS | 1 | 1,104 | 554 | 0.502 |
| game resources 32..35, 37 | 5 | 90,992 | 24,290 | 0.267 |
| game QAV | 1 | 243,880 | 243,880 | as used |
| UI (ViewFx: message style and layout) | 1 | 1,104 | 1,104 | as used |
| sound effects (5, 6) | 2 | 15,561,312 | 15,561,312 | as used |
| music (7, 8) | 2 | 14,231,488 | 14,231,488 | as used |

Pack 57,287,808 bytes (158 sections, file table 3,824); at ROM offset 2 MiB the cart ends
at 59,384,960 of 67,108,864 (7,723,904 free). Before compression and the
shared mask bitmaps: 66,649,216 bytes, ending at 68,746,368 (1,637,504 past
the cart).

## 7. Static lists (architecture D25)

Section 0x4000 + m holds the static lists of map m (its index in the map
directory: the core's id is 256 + 2m), written by `n64_pack.py --lists`
(`tools/cook/n64_lists.py`) and read by builds with `B64_BAKE=1`, the
default since merge set 15 (`engine/render/bake.c`, `bake_unit.c`; the
cache is the `lists` row, 128 KiB). A map without the section draws
every sector today's way.

Which sectors: rule B of the static split, from the map data (no motion
field of `src-map.md` 8.4, 9.3, 9.5, no point carried or moved by a
marker). Their lists are the engine's own bake: the cook builds the engine
for the host with `BAKE_COOK=1` (`make host B64_BAKE=1 BAKE_COOK=1
BAKE_MAPS=...`, the rule-B table generated by `n64_lists.py
--ruleb-header`) against the pack without the lists sections, loads each
map in it (`B64_GAME=blood`, so the world is the one the game starts) and
bakes every rule-B sector (`B64_BAKE_DUMP`): floors and ceilings (not
parallaxed, not linked), one-sided walls and the upper and lower parts of
two-sided walls whose neighbour's heights never move, opaque and filtered,
cut as today's path cuts them in texture space, relative to the sector's
origin, grouped by key (the fields read live: picture, shade, palette,
panning, uv flags) and piece into chunks of at most 32 vertices and 32
triangles for `plat/n64/rsp_bakedraw.S`. A sector the bake refuses (over
48 keys or 96 sub-lists, a polygon of more than 32 triangles, coordinates
out of range) has no lists.

A floor or ceiling is baked with the u, v terms the draw takes
(`flats.c` `flat_setup`, shared by `r_flat_draw` and `r_flat_bake`). Until
M8 M64Render the bake left the divisions of relative alignment (stat bit
6) and of non-power-of-two sizes unset, and such flats were baked with
the last drawn flat's: E1M1's coffin lid 9 (tile 346, stat 64) drew as one
colour until the camera stood on it (`test/scenes/m8-bakedflat-e1m1.route`).
Packs cooked before that commit carry those lists and must be cooked again.

Layout, big endian:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64L` |
| 4 | u32 | version = 1 |
| 8 | u32 | sectors of the map (the reader refuses another count) |
| 12 | u32 | walls of the map (likewise) |
| 16 | u32 x 2 x sectors | per sector: the offset of its stream from the section's first byte (a multiple of 16; 0: no lists), then its stored bytes << 16 \| room / 16 |

The streams follow, each padded with zeros to 16, in the map's flood
order: breadth first through two-sided walls from the start sector, then
from each sector not reached. A stream is the pack's LZ (section 4) of the
sector's raw bytes: a 16-byte prefix (chunk bytes / 16, sector, 8 zero
bytes) and the sector's allocation as the cart's cache holds it: the chunks,
then the record (`rec_t`: origin, bounds, counts and the two hashes the
cart checks, of the sector's geometry and of the texture fields the lists
hold), its keys, sub-lists, per wall its key and parts, per chunk its
bytes (`engine/render/bakeint.h`). A sector's read is one request of its
stored bytes rounded up to 16 to the end of `room` bytes of the cache, then
decoded in place in parts at frame ends (section 4); lists whose record
does not match the sector, or whose hashes or key pictures do not match
the world, are dropped and the sector is drawn today's way.

Measured (BakeFix3, 2026-12-02, Blood 1.21 data, the 68-map campaign
pack with `--lists`, 98 s with warm caches; the cook's output is the same
on every run): 18,005 sectors listed, raw 27,706,096 bytes, streams
11,740,239 bytes, sections 12,054,768 bytes (cp09 558,304 largest, dm3
13,776 smallest; cp03 290,064, cp05 263,680, e4m5 178,544, e6m9 80,400,
e1m1 70,432). Per cart of the two-cart set: E1-E4, BloodBath and DM1-3
(45 maps) 6,765,200 bytes; Post Mortem and Cryptic Passage (23 maps)
5,289,568 bytes. The whole campaign pack with every map's lists is
63,221,120 bytes and ends at 65,318,272 of the 67,108,864-byte cart.

**Shadow Warrior** (D28; `tools/cook/shadow/cart.py --lists`): the same
sections, bake and layout. Which sectors: rule S (`specs/sw-static.md` 2,
`tools/cook/shadow/static.py`) on the cooked map (after the group shift
of `sw-cook.md` 2), written in rule B's two bits as `sw-data.md` 8 rules:
bit 0 = listed, bit 1 = heights-still (`n64_lists.py --ruleb-header OUT
--sw CART`, `BAKE_SW=CART` in place of `BAKE_MAPS`). Its output equals the
fixtures' (`$B64_WORK/fixtures/sw/static/*/*.rule`) on all 76 map files,
every bit and clause (`python3 -m tools.cook.shadow.static check`; with
`--drop` any one clause the check fails). The bake links no game
(`B64_GAME=`): the engine loads the cooked map itself, as a map scene
does, from the cart's pack before its audio sections are added. The
world is then the cooked map, not the one the game starts; the game's map
start changes the pictures of a few listed sectors (openings, mirrors),
whose lists the key check drops (`sizing-sw.md` 2). Measured (SwCook5,
2026-12-06): Shadow Warrior, Twin Dragon and Wanton Destruction lists
6,315, 10,949 and 9,398 sectors (rule S lists 6,374, 11,010 and 9,475;
the bake refuses 59, 61 and 77), sections 4,504,768, 7,116,944 and
6,055,136 bytes.
