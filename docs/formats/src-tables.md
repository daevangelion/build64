# Source format: fixed tables (tables.dat, surface.dat, COSINE, LENS)

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec, read by the
clean cook (`tools/cook/src_tables`) and by the engine/world and view leads.
Rules: [../PROVENANCE.md](../PROVENANCE.md).

Little-endian. Tags per PROVENANCE section 6; `[data]` = proved by a
dirty-side parser over the files (not distributed); `[doc BUILD.TXT]` = the
author's public engine notes. `voxel.dat` is in `src-voxel.md`; `GAMMA` is
in `src-palette.md`; the two RFF table resources (`COSINE`, `LENS`) are
specified here.

## 1. Inventory

| file / resource | bytes | contents |
|---|---:|---|
| `tables.dat` (loose file) | 8,448 | sine table, arctangent table, two bitmap fonts, brightness table |
| `surface.dat` (loose file) | 4,096 | surface type of each tile 0..4095 |
| BLOOD.RFF DAT `COSINE` | 2,048 | quarter-wave cosine table |
| BLOOD.RFF DAT `LENS` | 25,600 | 80 x 80 lens-effect remap table |
| `voxel.dat` (loose file) | 8,192 | tile -> voxel index (`src-voxel.md`) |
| BLOOD.RFF DAT `GAMMA` | 4,096 | gamma curves (`src-palette.md`) |

No `shade.dat` is present in the extract; the game reads an optional
`SHADE.DAT` (a signed byte per tile, default 0 for every tile) when it
exists `[static]`. It does not exist in the extract, so every tile's tile
shade is 0.

## 2. tables.dat (8,448 bytes)

`[doc BUILD.TXT]` (contents: sine tables, fonts, gamma), `[static]` (the order
the engine reads the sections in) and `[data]` (sizes, CRC and formula
checks below). Sections in order, no padding:

| offset | size | content |
|---:|---:|---|
| 0 | 4,096 | `sintable`: 2,048 x i16 |
| 4,096 | 1,280 | arctangent table: 640 x i16 (first half of a 1,280-entry table) |
| 5,376 | 1,024 | text font: 128 glyphs x 8 bytes |
| 6,400 | 1,024 | small text font: 128 glyphs x 8 bytes |
| 7,424 | 1,024 | brightness table: 16 rows x 64 bytes |

Total 8,448 = 4,096 + 1,280 + 1,024 + 1,024 + 1,024 `[data]`.

### 2.1 Sine table

2,048 entries cover one turn: angle units are 1/2048 of a turn (Build
angle units, 0..2047; one quarter turn = 512). The value is 16,384 * sin.
`[data]` For all 2,048 entries `sintable[i]` equals
`trunc( 16384 * sin(2*pi*i/2048) )` (truncation toward zero, computed in
IEEE double) - 0 mismatches. Properties: `sintable[0] = 0`,
`sintable[512] = 16384`, `sintable[1024] = 0`, `sintable[1536] = -16384`,
`sintable[i] = sintable[1024 - i]`, `sintable[2048 - i] = -sintable[i]`.
First values 0, 50, 100, 150, 201, 251, 301, 351; `sintable[510..514] =
16383, 16383, 16384, 16383, 16383`. Cosine is `sintable[(i + 512) & 2047]`.
`[data]` The CRC-32 of the 4,096 sine bytes is `EE1E7ABA` and of the 1,280
arctangent bytes `EE893D92`. `[static]` These are the two values the
original engine compares against when it computes the tables itself, so
the cook may use them as an identity check of the extract.

### 2.2 Arctangent table

640 x i16, strictly increasing from -27,653 to -65. The full table has 1,280
entries: entry `1279 - i = -entry[i]` (so entries 640..1279 run +65 ..
+27,653) `[static]`. `[data]` Each stored value is within 1.0 of
`atan((i - 639.5) / 160) * 64 * 2048 / (2*pi)`: the unit is 1/64 of a Build
angle unit (2,048 per turn), the argument is a slope sampled in 1/160 steps
offset by half a step (it converts a screen-slope into an angle for the
renderer's column-to-angle step). `[static]` Consumers divide by 64 and
interpolate between entries.

### 2.3 Fonts

Two bitmap fonts, glyph `g` (ASCII code 0..127) at `8*g`, 8 bytes = 8 rows,
top row first; within a byte **bit 7 is the leftmost pixel** `[data]` (the
letters L and J render correctly only in this order).

* Text font: 8 x 8 cells, up to 8 pixels per row; 784 nonzero bytes, 2,889
  bits set; glyph 0 and glyph 32 (space) are empty; glyph 127 is a
  house-shaped marker. `[static]` Used by the engine's built-in text
  routine (debug and editor text).
* Small text font: glyph pixels occupy bits 5, 4, 3 (and bit 2 in two
  bytes), i.e. 3-4 columns; 399 nonzero bytes, 708 bits set. `[static]`
  4 pixels per character advance.

Blood draws its own fonts from tiles 4096-4573 and from the QFN resources in
`GUI.RFF` (`src-inventory.md`); these two fonts are only needed for engine
debug text. The cook may drop them.

### 2.4 Brightness table

16 rows x 64 bytes, `brightness[k][v]` maps a 6-bit colour channel value
`v` (0..63) to a brighter 6-bit value for user brightness level `k`
(0..15). `[data]` Row 0 is the identity; every row is monotone
non-decreasing and ends at `v = 63 -> 63`; row `k` at `v = 1` and `v = 32`:
(1,32) (1,34) (2,36) (3,38) (3,40) (4,41) (5,42) (6,43) (7,44) (8,45) (9,46)
(11,47) (12,48) (12,48) (13,49) (14,49) for k = 0..15 (pairs are
`(brightness[k][1], brightness[k][32])`; row 0 is the identity). It is
**not** the `GAMMA` table: comparing `GAMMA[k][4*v]` with
`4*brightness[k][v]` the curves differ by up to 12 (8-bit units). `[static]` The game
applies it to the palette when the user changes brightness; it is only
needed if the port offers a brightness option, and it has no effect at
level 0.

## 3. surface.dat

4,096 bytes `[data]`: byte `t` is the **surface type** of tile `t` for
`t` in 0..4095 (tile numbers 4096+ have no entry; ARTs go to 4573, but the
Blood game files never need a surface for them). Values `[data]`
(count over the 4,096 entries):

| value | name `[static]` | count | | value | name `[static]` | count |
|---:|---|---:|---|---:|---|---:|
| 0 | none | 1,166 | | 8 | snow | 3 |
| 1 | stone | 210 | | 9 | ice | 2 |
| 2 | metal | 417 | | 10 | leaves | 13 |
| 3 | wood | 253 | | 11 | cloth | 56 |
| 4 | flesh | 1,688 | | 12 | plant | 74 |
| 5 | water | 25 | | 13 | goo | 48 |
| 6 | dirt | 7 | | 14 | lava | 14 |
| 7 | clay | 120 | | | | |

(Sums to 4,096; values above 14 do not occur.) The highest tile with a
nonzero value is 3995; three tile numbers that have no pixels in the Blood
set carry nonzero values (2947 -> 4, 3549 -> 3, 3550 -> 3).

`[static]` The surface type of a hit is looked up from the picture number
of the wall, floor, ceiling or sprite that was hit and is used by the game
for bullet impacts, footsteps and similar effects. The table is indexed by
the picture number stored in the map object (no animation offset is added).

## 4. COSINE (RFF resource DAT `COSINE`)

2,048 bytes = 512 x i32 `[data]`. Entry `i` (0..511) is the cosine of
angle `i` (units 1/2048 turn) scaled by 2^30: `entry[0] = 1,073,741,824`,
strictly decreasing to `entry[511] = 3,294,193`. `[data]` Each entry equals
`trunc(2^30 * cos(2*pi*i/2048))` for 471 of the 512 entries and is one
smaller for the other 41 (no entry differs by more than 1).

`[static]` The game completes the table to 2,048 entries `cos[0..2047]`:
`cos[i] = entry[i]` for i < 512; `cos[512] = 0`; `cos[i] = -entry[1024 - i]`
for i = 513..1024 (so `cos[1024] = -2^30`); `cos[i] = cos[2048 - i]` for
i = 1025..2047. Sine is then `cos[(a - 512) & 2047]`. The scale (2^30) is the
one the game's fixed-point helpers expect (a product shifted right by 30).

## 5. LENS (RFF resource DAT `LENS`)

25,600 bytes = 6,400 x i32 `[data]`, an 80 x 80 destination image of
indices. The destination is stored in **tile order, column-major**: entry
`80 * x + y` for destination column `x` and row `y`. A value `>= 0` is a
**source pixel index into a 128 x 128 tile, also column-major** (source
column `v / 128`, row `v mod 128`); `-1` means "leave this destination pixel
unchanged" `[static]`. `[data]` Of the 6,400 entries 5,013 are valid
(0..16,204, all `< 16,384`), 1,387 are -1. The valid region is a disc of
radius about 40 pixels around (39.5, 39.5), centroid (40, 40); entries with
radius below 39.30 are valid and above are -1 (disc edge). Examples:
(x,y) = (40,40) maps to source (64,64); (10,40) -> (29,64); (40,10) ->
(64,29); (70,40) -> (98,64); (40,70) -> (64,98); (20,20) -> (41,41); (60,60)
-> (86,86); (0,0) -> -1.

`[static]` Use: the game renders the crystal-ball view into a 128 x 128
scratch tile (tile 4079) and each frame fills the 80 x 80 lens tile (tile
4077) with `dst[i] = src[LENS[i]]` for entries `>= 0`, after initialising the
lens tile to 255 (transparent). It is the "crystal ball" power-up display.
This is a pure remap table; an N64 renderer may replace it with a textured
disc and skip the table.

## 6. Acceptance checks for a reader

1. `tables.dat` is 8,448 bytes and its first 4,096 bytes have CRC-32
   `EE1E7ABA`.
2. `sintable[512] = 16384`, `sintable[2048-i] = -sintable[i]`.
3. `surface.dat` is 4,096 bytes with the value counts of section 3.
4. `COSINE` is 512 i32 with `entry[0] = 2^30`.
5. `LENS` has 5,013 entries `>= 0`, maximum 16,204, and no value above
   16,383.
