# Source format: ART tile files (TILES000.ART ...)

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec, read by the
clean cook (`tools/cook/src_art`). Rules: [../PROVENANCE.md](../PROVENANCE.md).

Little-endian throughout. Tags per PROVENANCE section 6. `[data]` = proved
by a dirty-side parser that decoded every byte of all 20 ART files in the
extract (parser not distributed). `[doc BUILDINF.TXT]` = the author's own
ART format note shipped with the engine's public release (section "Ken's
.ART file format").

## 1. File names and which files exist

An ART file is named `TILES` + three decimal digits + `.ART`
(`TILES000.ART`, `TILES001.ART`, ...). Case on disk is irrelevant: the
extract has `tiles000.art`...`tiles015.art` (lower case),
`TILES016.ART`, `TILES017.ART` (upper case) and, in `cryptic/`,
`tiles007.ART` and `tiles015.ART`.

`[static]` The game loads every file `TILES000.ART` ... `TILES199.ART`
that exists (missing numbers are skipped; the author's note says "keep
trying new numbers until a file is not found"). Each file defines its own
tile range; later files overwrite earlier ones where ranges overlap.
`[data]` In the extract no two files of one set overlap (section 4).

## 2. File layout

```
offset  size            field
0       4  i32          version: must be 1
4       4  i32          numtiles: unused, do not trust
8       4  i32          tilestart: tile number of the first tile in this file
12      4  i32          tileend: tile number of the last tile (inclusive)
16      2*N  i16[N]     tilesizx[]: width of each tile, N = tileend - tilestart + 1
16+2N   2*N  i16[N]     tilesizy[]: height of each tile
16+4N   4*N  u32[N]     picanm[]: animation / offset / flag word (section 3)
16+8N   ...             pixel data, section 5
```

`[doc BUILDINF.TXT]` + `[data]`: all 20 files have `version == 1`;
`N == 256` in all 20 files (`tileend - tilestart + 1 == 256`), so the
header is 16 + 2048 = 2,064 bytes in every file. The `numtiles` field holds
junk that differs between files (256, 512, 768, 1792, 2304, 2560, 2816,
3328, 3584, 3840, 3996, 4033, 4080, ...) and must be ignored.

A slot whose `tilesizx * tilesizy == 0` is an **absent tile**: it has no
pixel data and its picanm word is ignored. `[data]` In the extract an
absent tile always has both dimensions 0 (never exactly one dimension 0), and
no dimension is negative.

`[data]` Size check: for every one of the 20 files,
`2064 + sum over slots(tilesizx * tilesizy) == file size` exactly. There are
no padding bytes, no trailer, and no unexplained byte.

## 3. The picanm word

`picanm[i]` as a u32, bit 0 = least significant:

| bits | width | field | meaning |
|---:|---:|---|---|
| 0-5 | 6 | `num` | number of animation frames **after** the first: an animation uses tiles `t .. t+num` (0 = no animation) |
| 6-7 | 2 | animtype | 0 none, 1 oscillate (ping-pong), 2 forward, 3 backward |
| 8-15 | 8 | xofs | signed (two's complement) x centre offset, pixels |
| 16-23 | 8 | yofs | signed y centre offset, pixels |
| 24-27 | 4 | speed | animation speed shift (section 3.2) |
| 28-30 | 3 | view | Blood sprite view type (section 3.3) |
| 31 | 1 | reg | Blood: "registered-version tile" flag; no runtime effect in the game |

`[doc BUILDINF.TXT]` for bits 0-27 (the note shows num, type, signed x and y
centre offsets, speed). Bits 28-31 are not in the note: the note's later
changelog says the top bit marks shareware/registered artwork (`[doc
BUILD.TXT]`, entry 6/5/95), and the game reads bits 28-30 as a view type
(`[static]`).

`[data]` Over the 4,417 tiles of the full extract set (section 4):

* animtype is 0 for 4,304 tiles, 1 (oscillate) for 12, 2 (forward) for 101,
  and 3 (backward) for none. `num == 0` exactly when animtype == 0 (no tile
  has one without the other). Frame counts `num` seen: 1 (12 tiles),
  2 (17), 3 (40), 4 (14), 5 (2), 6 (5), 7 (18), 9 (2), 13 (2), 15 (1).
  Every animated tile's frames `t..t+num` are all defined tiles.
* speed: 0 for 4,097 tiles; 3 (86), 4 (205), 5 (17), 6 (8), 7 (1), 9 (2),
  10 (1). Of the 113 animated tiles, speeds are 3 (40), 4 (56), 5 (9), 6 (5),
  7 (1), 9 (2); 207 further tiles have a nonzero speed but no animation
  (the field is simply ignored for them).
* xofs ranges over -69..55 (1,563 tiles nonzero) and yofs over -114..100
  (1,840 nonzero); 2,122 tiles have both zero. -128 never occurs.
* view (bits 28-30): 0 for 4,078 tiles, 1 for 256, 2 for 11, 3 for 12,
  6 for 36, 7 for 24 (no 4 or 5).
* reg (bit 31): set on 1,028 tiles (880 with view 0, 135 with view 1, 11
  with view 2, 1 with view 3, 1 with view 6).

### 3.1 Offsets

`[static]` When a tile is drawn as a sprite, the offset used is
`picanm offset + the sprite's own xoffset / yoffset` (a sum, in pixels); what
that sum does to the drawn picture is defined by the render spec, not here.
The cook must carry xofs and yofs as signed bytes.

### 3.2 Animation `[static]`

With `clock` the game's free-running 120 Hz frame clock and
`v = clock >> speed` (for a sprite the clock is first offset by a
per-sprite phase, the CRC-32 of the 16-bit value 32768 + sprite index; any
per-sprite phase is acceptable on the N64), the frame offset added to the
tile number is

| animtype | offset |
|---|---|
| forward (2) | `v mod (num + 1)` |
| backward (3) | `-(v mod (num + 1))` (frames are `t-num .. t`) |
| oscillate (1) | `w = v mod (2*num)`; offset = `w` if `w < num` else `2*num - w` |

The animated tile's own `num`/type/speed are those of the base tile `t`
(for backward animation the base tile is the last frame; its frames lie at
lower tile numbers).

### 3.3 Blood view type (bits 28-30) `[static]`

For a **sprite** (tile drawn as a thing in the world) the view type selects
which tile of a family to draw from the camera's direction; the n-th view
tile is at `t + n * (num + 1)` (the stride is the frame count of one view,
so animated multi-view tiles interleave frames per view):

| view | meaning |
|---:|---|
| 0 | single view (no rotation); for switch sprites frame +1 when the switch is on |
| 1 | five views: octant 0..4 of the view direction picks view 0..4; octants 5..7 use view 8-octant with the sprite mirrored |
| 2 | eight views, octant 0..7 picks view 0..7 |
| 3 | two views (used for pre-load only; no rotation code reads it) |
| 6 | the tile may be replaced by a voxel model (see `src-voxel.md`) |
| 7 | as 6, and the voxel spins continuously |

`[data]` Every multi-view tile (279 tiles with view 1, 2 or 3) has all its
view tiles (5, 8 or 2 of them at the stride above) defined. Views 6 and 7
occur on 60 tiles, 58 of which are named in `voxel.dat`; the other two
(tiles 605 and 606) are not and so fall back to the plain tile (`src-voxel.md`).

## 4. Tile ranges of the extract

All 20 files, `[data]` (tilestart..tileend; defined = nonzero size):

| file | range | defined | absent | pixels | bytes |
|---|---|---:|---:|---:|---:|
| tiles000.art | 0-255 | 256 | 0 | 1,878,943 | 1,881,007 |
| tiles001.art | 256-511 | 256 | 0 | 1,670,549 | 1,672,613 |
| tiles002.art | 512-767 | 256 | 0 | 999,061 | 1,001,125 |
| tiles003.art | 768-1023 | 255 | 1 | 958,565 | 960,629 |
| tiles004.art | 1024-1279 | 256 | 0 | 1,645,847 | 1,647,911 |
| tiles005.art | 1280-1535 | 256 | 0 | 1,782,531 | 1,784,595 |
| tiles006.art | 1536-1791 | 256 | 0 | 1,369,965 | 1,372,029 |
| tiles007.art | 1792-2047 | 250 | 6 | 1,327,962 | 1,330,026 |
| tiles008.art | 2048-2303 | 256 | 0 | 708,442 | 710,506 |
| tiles009.art | 2304-2559 | 251 | 5 | 1,642,824 | 1,644,888 |
| tiles010.art | 2560-2815 | 254 | 2 | 2,760,850 | 2,762,914 |
| tiles011.art | 2816-3071 | 255 | 1 | 2,060,364 | 2,062,428 |
| tiles012.art | 3072-3327 | 249 | 7 | 1,885,505 | 1,887,569 |
| tiles013.art | 3328-3583 | 254 | 2 | 1,472,782 | 1,474,846 |
| tiles014.art | 3584-3839 | 256 | 0 | 2,007,531 | 2,009,595 |
| tiles015.art | 3840-4095 | 191 | 65 | 1,809,046 | 1,811,110 |
| TILES016.ART | 4096-4351 | 210 | 46 | 22,510 | 24,574 |
| TILES017.ART | 4352-4607 | 200 | 56 | 8,583 | 10,647 |
| cryptic/tiles007.ART | 1792-2047 | 208 | 48 | 1,168,665 | 1,170,729 |
| cryptic/tiles015.ART | 3840-4095 | 233 | 23 | 3,333,380 | 3,335,444 |

The 18 files of the main directory tile the tile numbers 0-4607
contiguously with no overlap. Highest defined tile number: 4573.
Tiles 4096-4573 (TILES016/017) hold small tiles only (every tile is at most
16 x 17 pixels).

### 4.1 Two tile sets and how overrides apply

The extract is two games' data:

* **Blood set** = the 18 files of the main directory (tiles000-017). Defined
  tiles: 4,417. Pixels: 26,011,860. (Without TILES016/017 it is 4,007 tiles
  and 25,980,767 pixels.)
* **Cryptic Passage set** = the Blood set with `tiles007` and `tiles015`
  replaced by the two files in `cryptic/`. Defined tiles: 4,417. Pixels:
  27,376,897.

`[static]` Replacement is by **file name**, case-insensitively, and total:
the game's file search looks in the add-on directory first and uses the
first file of that name, so a replaced file contributes none of its base
tiles. It is not a tile-level patch. `[data]` consequences:

* tiles007: of the base file's 250 defined tiles, 198 are byte-identical in
  the add-on's file, 8 differ in size only (the image is a different size),
  2 differ in pixels at equal size, and 42 are absent from the add-on file;
  the add-on defines no tile the base lacks.
* tiles015: 151 identical, 35 differ in size, 0 differ in pixels at equal
  size, 5 absent from the add-on file, and 47 defined only in the add-on
  file. The add-on file also holds eight 256 x 256 tiles
  (3998, 4003, 4016, 4063, 4065, 4074, 4075, 4076), the only tiles larger than
  64,000 pixels in either set.
* In every case with equal size and equal pixels the picanm words are also
  identical (0 differences among the 349 identical tiles).

The cook must therefore build one tile table per game (Blood, Cryptic
Passage) by applying the file-name replacement before reading tiles.
`[data]` The effective Cryptic Passage set differs from the Blood set at
tile numbers 1792-2047 and 3840-4095 only.

## 5. Pixel data

`[doc BUILDINF.TXT]` + `[data]`: after the picanm array come the pixels of
every defined tile in slot order (tile `tilestart` first), each
`tilesizx * tilesizy` bytes, with nothing between tiles. A pixel is one byte,
an index into a 256-colour palette (`src-palette.md`).

**Column-major order**: the tile is stored as `tilesizx` columns of
`tilesizy` bytes each. The pixel at column `x` (0 = left) and row `y`
(0 = top) is at byte `x * tilesizy + y` of the tile. (`[doc BUILDINF.TXT]`
shows the 4 x 4 offset grid; `[data]` confirmed visually by rendering a
320 x 200 full-screen tile (tile 2570) with this order: the picture is
upright and unsheared.)

Index **255** is the transparent colour: a pixel equal to 255 is not drawn
when the tile is used as a masked wall or a sprite. `[data]` 3,558-3,615 of
the tiles contain at least one 255 pixel (3,615 in the Blood set, 3,558 in the
Cryptic set); 255 pixels are 39.37 % (10,240,811 of 26,011,860) of all Blood
set pixels. `[static]` Where a tile is drawn opaque (a plain wall, a floor)
a 255 pixel is shown as palette entry 255, which the game forces to black
(`src-palette.md`).

## 6. Statistics

`[data]` for both sets. "pow2" = the dimension is a power of two (1, 2, 4,
...).

| | Blood set | Cryptic set |
|---|---:|---:|
| defined tiles | 4,417 | 4,417 |
| total pixels | 26,011,860 | 27,376,897 |
| distinct (w, h) pairs | 2,306 | 2,261 |
| width and height both pow2 | 740 | 809 |
| width pow2 | 1,140 | 1,208 |
| height pow2 | 950 | 1,022 |
| width or height pow2 | 1,350 | 1,421 |
| neither dimension pow2 | 3,067 | 2,996 |
| max width / max height | 320 / 400 | 320 / 400 |
| tiles with w > 256 | 23 | 23 |
| tiles with h > 256 | 50 | 50 |
| median w, h, area | 64, 64, 4,096 | 64, 64, 4,096 |
| mean area (pixels) | 5,889 | 6,198 |
| tiles with 1 x n or n x 1 | 9 | 9 |
| tiles with w, h both <= 8 | 152 | 152 |
| tiles <= 1,024 / 2,048 / 4,096 pixels | 1,272 / 1,647 / 2,331 | 1,255 / 1,628 / 2,297 |
| sum of next-pow2 padded areas | 44,704,840 (x1.719) | 45,663,304 (x1.668) |

Width buckets (Blood set; a tile counts in the smallest bucket B with
width <= B; not cumulative): 8: 472, 16: 314, 32: 591, 64: 1,290,
128: 1,463, 256: 264, 512: 23. Height buckets: 8: 210, 16: 562, 32: 657,
64: 929, 128: 1,697, 256: 312, 512: 50. Area buckets (Blood set, tiles / pixels):
< 256: 720 / 65,725; 256-1,023: 492 / 296,600; 1,024-4,095: 833 / 1,849,102;
4,096-16,383: 1,987 / 15,725,666; 16,384-65,535: 385 / 8,074,767; >= 65,536:
none (the Cryptic set has 8, all 256 x 256).

Most common sizes (Blood set): 64 x 64 (232 tiles), 64 x 128 (187),
128 x 128 (131), 4 x 9 (65), 3 x 7 (65), 8 x 11 (63), 32 x 32 (54),
64 x 400 (48), 32 x 128 (46), 9 x 11 (36). Cryptic set: 64 x 64 (228),
64 x 128 (191), 128 x 128 (158), 4 x 9 (65), 3 x 7 (65), 8 x 11 (63).

Largest tiles (Blood set, by area): ten tiles of 320 x 200 = 64,000 pixels
(tiles 2044, 2046, 2049, 2050, 2051, 2052, 2518, 2570, 2571, 2574), then
2592 (316 x 193), 2593 (315 x 183), 2572 (299 x 174), 2575 (133 x 390),
2576 (111 x 363), 480 (128 x 256). The tallest tiles are 400 pixels high
(tiles of 64 x 400: 48 of them, e.g. tiles 3491-3506).

Duplicate pixel data: in the Blood set 95 groups of identical (size and
pixels) tiles hold 96 redundant copies (58,114 redundant pixels); the
tile number tables must still keep every tile number.

## 7. Tiles that are not in an ART file (or whose pixels are replaced)

`[static]` plus `[data]` where stated. The renderer and cook must know these:

* Tiles **4077** (80 x 80), **4078** (640 x 640) and **4079** (128 x 128)
  are render-target / scratch tiles: a lens-effect buffer, a screen-tilt
  buffer and the crystal-ball view buffer. The game allocates them at run
  time with those sizes. `[data]` In the Blood set all three are absent
  (size 0). In the Cryptic set's `tiles015` 4077 is absent but 4078 (256 x
  128) and 4079 (128 x 256) are defined (32,768 pixels each); the run-time
  allocation replaces them, so they are placeholders.
* Tile **2342** (128 x 128, speed 4, no animation) is the fire tile. It
  exists in ART `[data]` but the game overwrites its pixels every few
  ticks from a procedural fire simulation that maps intensity through the
  `RFIRE` colour lookup (`src-palette.md`).
* Mirror tiles: at level start the game creates copies of tiles at spare
  tile numbers to implement mirrors (`[static]`); those tiles are not in ART.
* Tile numbers 4093-4095 are absent in both sets (spare numbers).

## 8. Acceptance checks for a reader

For the extract a reader passes when it:

1. parses all 20 files and finds version 1, `N == 256`, and
   `2064 + sum(w*h) == file size` for each;
2. produces the defined-tile counts and pixel totals of section 4 (4,417
   tiles / 26,011,860 pixels for the Blood set; 4,417 / 27,376,897 for the
   Cryptic set after the two-file replacement);
3. decodes picanm into the fields of section 3 and finds the animtype and
   view histograms there;
4. renders tile 2570 upright from the column-major order.
