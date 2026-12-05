# Build API: the world model

Status: revision 1 (ApiWorld, dirty side, 2026-11-18). Part of the Build API
specification: `build-api.md` (inventory), `build-sprites.md`,
`build-math.md`, `build-tiles.md`, `build-collision.md`,
`build-render.md`. The byte layout of map files (Blood's container, its
encryption and extension records) is a source format and belongs to
`docs/formats/`; this file specifies the in-memory world the engine core
and the game share.

## 0. Evidence

| Tag | What it is |
|---|---|
| `[oracle maps]` | Harness `notes/ApiWorld/hspr.cpp` (mode `maps`) in the vault, linked against the oracle's engine and game objects (NBlood 497385d): loads each of the 55 maps of `BLOOD.RFF` through the game's own loader and dumps every sector, wall, sprite, list, `sectorofwall` and `lastwall` result. `chkworld.py` checks the rules of this file on the dump: 15,381 sectors, 124,494 walls, 27,391 sprites. Counts below are from it. |
| `[oracle synth]` | Harness `hslope.cpp`: the real `getzsofslope`, `getceilzofslope`, `getflorzofslope`, `sectorofwall`, `lastwall` on synthetic geometry; `chkslope.py` re-implements section Slopes and finds 0 mismatches in 16,200 calls. |
| `[doc BUILD.H]`, `[doc BUILDINF.TXT]`, `[doc BUILD.TXT]`, `[doc BUILD2.TXT]` | Ken Silverman's header for game programmers, his format and API notes, and his dated release notes. |
| `[static]` | Read from source; `[static: inventory script]` is a count from `build-api.md`. |

The Cryptic Passage maps (loose files in the extract) were not included
in `[oracle maps]`.

## 1. Coordinates and units

- `x`, `y`: `int32` map units. On the 2D map +x is right and +y is
  **down**. The editor's largest grid square is 1024 units. `[doc BUILD.H]`
- `z`: `int32`, **smaller is higher** (a ceiling has a smaller z than its
  floor). One map unit of height is 16 z units ("z coordinates are all
  shifted up 4"). `[doc BUILDINF.TXT]` `[doc BUILD.H]`
- Angles: 2048 units to the full turn. 0 points along +x, 512 along +y;
  angles grow clockwise on the map as drawn. `[doc BUILDINF.TXT]`
  `[oracle math: getangle(0,1) = 512]` Stored angles are `int16` and are
  **not** kept in 0..2047: 1,407 map sprites have `ang` outside that range
  (-8192..28672). Every consumer masks with 2047. `[oracle maps]`
- Slope values: 4096 is 45 degrees (section Slopes). `[doc BUILDINF.TXT]`
- Sprite size in the world: a pixel of a sprite's tile is `xrepeat` / 4
  map units wide and `yrepeat` * 4 z units (`yrepeat` / 4 map units)
  high. `[static]`
- Ranges in the 55 maps: wall x -113,920..111,616, wall y
  -116,690..130,496; sector z -567,296..2,899,968; sprite z
  -461,824..912,851. Coordinates need the full `int32`; products of
  coordinate differences need 64 bits or the wrapping arithmetic of
  `build-math.md`. `[oracle maps]`

## Types

| Type | Definition |
|---|---|
| `vec2_t` | `{ int32_t x, y; }` |
| `vec3_t` | `{ int32_t x, y, z; }` |
| `vec2_16_t` | `{ int16_t x, y; }` (tile sizes) |
| `sectortype`, `walltype`, `spritetype` | sections sector, wall, sprite |
| `hitdata_t` | `build-collision.md` |

In the port the game code is written against, `spritetype` and `walltype`
overlay their coordinates with a vector member (`sprite[i].xyz`, a
`vec3_t` at the position of `x`, `y`, `z`; `wall[i].xy`): four simulation
files use `sprite[i].xyz`. A C99 header needs the
same overlay (an anonymous union is not C99; the header owner chooses
between a named union and an accessor macro, and the game port follows).
`[static: inventory script]`

The three tables are global arrays (`sector[]`, `wall[]`, `sprite[]`).
The game takes element addresses, keeps them across engine calls, copies
and clears whole records and whole tables with `memcpy`/`memset`, and
saves them as raw bytes. Records must therefore be plain structs without
hidden state. `[static]`

The offsets below are those of the version 7 map format (little endian,
no padding), which is what the field order and sizes mean in every
document of the author. `[doc BUILDINF.TXT]` The in-memory layout of
build64 is its own (big endian, natural alignment happens to give the
same offsets); only names, types and value ranges are interface.

## sector

`sectortype`, 40 bytes. `[doc BUILDINF.TXT]`

| Off | Field | Type | Meaning |
|---:|---|---|---|
| 0 | `wallptr` | `int16` | index of the sector's first wall |
| 2 | `wallnum` | `int16` | number of walls of the sector; they are `wallptr`..`wallptr+wallnum-1` |
| 4 | `ceilingz` | `int32` | ceiling height; for a sloped ceiling, the height along the first wall |
| 8 | `floorz` | `int32` | floor height, likewise |
| 12 | `ceilingstat` | `uint16` | bits below |
| 14 | `floorstat` | `uint16` | bits below |
| 16 | `ceilingpicnum` | `int16` | ceiling tile |
| 18 | `ceilingheinum` | `int16` | ceiling slope, signed; used only when bit 1 of `ceilingstat` is set |
| 20 | `ceilingshade` | `int8` | shade offset, signed |
| 21 | `ceilingpal` | `uint8` | palette lookup number, 0 = normal colours |
| 22 | `ceilingxpanning` | `uint8` | texture pan |
| 23 | `ceilingypanning` | `uint8` | texture pan |
| 24 | `floorpicnum` | `int16` | floor tile |
| 26 | `floorheinum` | `int16` | floor slope |
| 28 | `floorshade` | `int8` | |
| 29 | `floorpal` | `uint8` | |
| 30 | `floorxpanning` | `uint8` | |
| 31 | `floorypanning` | `uint8` | |
| 32 | `visibility` | `uint8` | how fast the sector darkens with distance, an offset to the global visibility (`build-render.md`) |
| 33 | `filler` | `uint8` | unused by the engine. The port names it `fogpal`. Blood's loader moves the stored byte into a game array and stores 0 here (non-zero in 30 sectors of the maps) |
| 34 | `lotag` | `int16` | game only. Blood's name for it is `type` (same storage) |
| 36 | `hitag` | `int16` | game only |
| 38 | `extra` | `int16` | game only. Blood: index of the sector's extension record, -1 or 0 for none |

`ceilingstat` / `floorstat` bits: `[doc BUILD.H]`

| Bit | Meaning |
|---:|---|
| 0 | parallaxed (sky) |
| 1 | sloped |
| 2 | texture x and y swapped |
| 3 | texture drawn at double density |
| 4 | texture x-flipped |
| 5 | texture y-flipped |
| 6 | texture aligned to the sector's first wall instead of the map axes |
| 7-8 | floors and ceilings with masking: 0 normal, 1 masked, 2 translucent masked, 3 reverse translucent masked |
| 9-15 | reserved for the engine; Blood's view code tests bit 15 of `floorstat` |

Bits set in the maps: `ceilingstat` 0-7 only; `floorstat` 0-7 and 15 (13
sectors); bit 8 never. `[oracle maps]` Which bits the collision
functions read is stated in `build-collision.md`; the texture bits are
the renderer's.

Facts from the maps: `[oracle maps]`

- `ceilingz` <= `floorz` in every sector. Sloped: 2,484 ceilings and
  1,680 floors; slope values -10,240..24,576 (ceilings) and
  -13,312..7,680 (floors).
- 120 ceilings and 205 floors have a non-zero slope value **without** the
  slope bit; the value is then ignored.
- `visibility` 0..252; `ceilingshade`/`floorshade` -128..63; tile numbers
  0..3678.
- The game reads or writes these fields (simulation files / other files):
  `floorz` 6/4, `ceilingz` 5/4, `extra` 12/2, `type` 4/1, `wallptr` 4/3,
  `wallnum` 3/2, both `stat` words 4/4 and 4/2, both tile numbers 3/5 and
  3/4, shades, palettes and pannings 1-2 files each, `floorheinum` 1/1.
  It never touches `ceilingheinum`, `visibility`, `hitag`. `[static: inventory script]`

## wall

`walltype`, 32 bytes. `[doc BUILDINF.TXT]`

| Off | Field | Type | Meaning |
|---:|---|---|---|
| 0 | `x` | `int32` | the wall's **start** point; its end point is the start point of wall `point2` |
| 4 | `y` | `int32` | |
| 8 | `point2` | `int16` | index of the next wall of the same loop (section Wall loops) |
| 10 | `nextwall` | `int16` | index of the matching wall in the neighbouring sector, -1 for a solid (one-sided) wall |
| 12 | `nextsector` | `int16` | index of the neighbouring sector, -1 for a solid wall |
| 14 | `cstat` | `uint16` | bits below |
| 16 | `picnum` | `int16` | wall tile |
| 18 | `overpicnum` | `int16` | tile of the masked or one-way middle part |
| 20 | `shade` | `int8` | shade offset |
| 21 | `pal` | `uint8` | palette lookup number |
| 22 | `xrepeat` | `uint8` | horizontal texture repeat |
| 23 | `yrepeat` | `uint8` | vertical texture scale |
| 24 | `xpanning` | `uint8` | texture pan |
| 25 | `ypanning` | `uint8` | texture pan |
| 26 | `lotag` | `int16` | game only; Blood's name `type` |
| 28 | `hitag` | `int16` | game only |
| 30 | `extra` | `int16` | game only; Blood: index of the wall's extension record |

`cstat` bits: `[doc BUILD.H]`

| Bit | Value | Meaning |
|---:|---:|---|
| 0 | 1 | blocks movement (`clipmove`, `getzrange`) |
| 1 | 2 | bottom texture taken from the wall on the other side |
| 2 | 4 | texture aligned to the bottom instead of the top |
| 3 | 8 | x-flipped |
| 4 | 16 | masked wall |
| 5 | 32 | one-way wall |
| 6 | 64 | blocks `hitscan` |
| 7 | 128 | translucent |
| 8 | 256 | y-flipped |
| 9 | 512 | reverse translucency |
| 10-15 | | reserved; Blood's game code uses bits 14 and 15 as its own flags |

Bits set in the maps: 0-9, 14 (1,283 walls) and 15 (299). `[oracle maps]`
The engine must preserve bits it does not know.

Facts from the maps: `xrepeat` 0..255, `yrepeat` 0..64; `overpicnum`
-1..2499. The game touches `x`, `y`, `point2`, `nextwall`, `nextsector`,
`cstat`, `picnum`, `overpicnum`, `pal`, `shade`, the repeats and pannings,
`type`, `hitag` and `extra`. It **moves wall points** during play (doors,
rotating and sliding sectors) by writing `wall[].x`/`.y` directly; four
simulation files access the coordinates. `[oracle maps]` `[static: inventory script]`

## sprite

`spritetype`, 44 bytes. `[doc BUILDINF.TXT]`

| Off | Field | Type | Meaning |
|---:|---|---|---|
| 0 | `x` | `int32` | position |
| 4 | `y` | `int32` | |
| 8 | `z` | `int32` | position: the sprite's bottom, or its centre when bit 7 of `cstat` is set (details below) |
| 12 | `cstat` | `uint16` | bits below |
| 14 | `picnum` | `int16` | tile |
| 16 | `shade` | `int8` | shade offset |
| 17 | `pal` | `uint8` | palette lookup number |
| 18 | `clipdist` | `uint8` | collision radius of a face sprite in units of 4 map units (`build-collision.md`) |
| 19 | `filler` | `uint8` | unused by the original engine; the port names it `blend`. Blood's loader moves the stored byte to a game array and stores 0 |
| 20 | `xrepeat` | `uint8` | horizontal size: tile width * `xrepeat` / 4 map units |
| 21 | `yrepeat` | `uint8` | vertical size: tile height * `yrepeat` * 4 z units |
| 22 | `xoffset` | `int8` | extra picture offset, added to the tile's own (`build-tiles.md#picanm`) |
| 23 | `yoffset` | `int8` | |
| 24 | `sectnum` | `int16` | the sprite's sector; maintained only by the list functions (`build-sprites.md`) |
| 26 | `statnum` | `int16` | the sprite's status list; likewise |
| 28 | `ang` | `int16` | facing angle; not normalised |
| 30 | `owner` | `int16` | game only |
| 32 | `xvel` | `int16` | game only. Blood's name `index`: the sprite's own index |
| 34 | `yvel` | `int16` | game only |
| 36 | `zvel` | `int16` | game only. Blood's name `inittype` |
| 38 | `lotag` | `int16` | game only. Blood's name `type` |
| 40 | `hitag` | `int16` | game only. Blood's name `flags` |
| 42 | `extra` | `int16` | game only. Blood: index of the sprite's extension record, -1 for none |

Blood keeps sprite velocities in 32-bit game arrays indexed by sprite
number, also called `xvel`, `yvel`, `zvel`; they are not the record fields
of the same name. `[static]`

`cstat` bits: `[doc BUILD.H]`

| Bit | Value | Meaning |
|---:|---:|---|
| 0 | 1 | blocks movement (`clipmove`, `getzrange`) |
| 1 | 2 | translucent |
| 2 | 4 | x-flipped |
| 3 | 8 | y-flipped |
| 4-5 | 16, 32 | alignment: 0 face sprite (always turned to the viewer), 1 (value 16) wall sprite, 2 (value 32) floor sprite. The port adds 3 (value 48) for a sloped floor sprite; no map sprite has it |
| 6 | 64 | one-sided |
| 7 | 128 | `z` is the centre of the picture instead of its bottom |
| 8 | 256 | blocks `hitscan` |
| 9 | 512 | reverse translucency |
| 10-14 | | reserved; Blood's game code uses bits 12, 13 and 14 as its own flags |
| 15 | 32768 | invisible |

In the maps: face 21,846, wall 4,191, floor 1,354 sprites; bit 7 is set
on all but one sprite; bits 13 (674), 14 (66) and 15 (6,368) occur.
`xrepeat` and `yrepeat` 0..255 (0 occurs), `clipdist` 0..32. `[oracle maps]`

**Vertical extent** of a face or wall sprite, as the game and the engine
compute it, with h = tile height, c = trunc(h / 2) + the tile's `yofs`:
`[static]`

- top z = `z` - (`yrepeat` * 4) * c
- bottom z = `z` + (`yrepeat` * 4) * (h - c)

This is Blood's own helper and assumes the centred convention (bit 7)
that its sprites use. The engine's own extent rule for all alignments and
for bit 7 clear, which the collision functions use, is in
`build-collision.md`. Floor sprites have no vertical extent.

The game uses every field except `yvel`; it uses `xvel`, `zvel`, `lotag`
and `hitag` under Blood's names (`[static: inventory script]`). The most
used are
`sectnum` (30 simulation files), `x`, `y`, `z`, `type`, `extra` (29 each),
`ang` and `yrepeat` (28), `index` (21), `flags` (19), `statnum` (14),
`cstat` (12).

### Free slots and saved games

A sprite slot is free when its `statnum` is `MAXSTATUS` (1024). When the
game takes a free slot for a new sprite, it first clears the whole record,
then sets the fields it needs. Blood does the same for its per-sprite
extension records (taken from its own free list) and for the per-sprite
velocity and hit tables of the new record [static]. So the bytes a deleted
sprite leaves in its slot never reach a new sprite.

No read of a free slot before its reuse affects the game either
[oracle zapfree]. On 8 maps (E1M1, E1M6, E1M7, E2M2, E4M7, E6M9, DM2,
BB8, campaign sessions, skill 4), at ticks 600, 1200, 1800 and 2400, the
following were set to their map-start bytes, and separately to zero:
every free sprite slot except its `statnum` and `sectnum`, its three
velocity entries, and every extension record on the game's free list with
its hit record. That was up to 1,356 free sprites and 15,900 free
extension records at one point. The trace of the next 600 ticks (players,
live sprites, sectors, walls, both generators) was byte-identical to the
untouched run at all 32 points, in both variants. The positive control,
reseeding the game's generator at the same point, differed from the first
record on.

Consequence for a saved game: it need not keep what free slots contain.
A loader may give them the map-start bytes or zeros, as long as `statnum`,
`sectnum` and the free lists themselves are kept.

## Wall loops

A sector's outline is one or more closed loops of walls. `[doc BUILDINF.TXT]`

- A sector's walls are the contiguous index range `wallptr` ..
  `wallptr + wallnum - 1`. Sector 0 starts at wall 0, each sector starts
  where the previous one ends, and the ranges cover 0..`numwalls`-1 with
  no gap and no overlap. `[oracle maps: 15,381 sectors, no exception]`
- `point2` of every wall stays inside its sector's range, and following
  `point2` from any wall returns to it: each wall is in exactly one loop.
  `[oracle maps: 124,494 walls]`
- Within a loop the walls are normally stored consecutively, each with
  `point2` = own index + 1 and the last pointing back to the loop's first
  wall. **This is not guaranteed**: 22 loops (in 9 maps) are not stored
  in index order. Code must follow `point2`, never assume i + 1.
  `[oracle maps]`
- Orientation: with A = the sum over a loop of (x1 * y2 - x2 * y1), taken
  over each wall (x1, y1) and its end point (x2, y2), the **outer loop
  has A > 0** (clockwise on the map as drawn, +y down) and **holes have
  A < 0**. The sector is on the right-hand side of every wall when
  walking from start point to end point. `[oracle maps: of 15,381 sectors, 15,358 have exactly one loop with A > 0 and 23 have none (degenerate, total area <= 0); none has two]`
- **The first loop is not always the outer loop.** The first wall of a
  sector can be any wall the map author chose (it is the slope hinge and
  the texture alignment reference), including a wall of a hole: in 565
  sectors the loop containing the first wall has A < 0, and in 680 cases
  a later loop is larger than the first. `[oracle maps]` `[doc BUILD2.TXT, 9/4/95: any wall can be made the first wall]`
- Loops per sector: 1 (14,437 sectors), 2 (635), 3 (148), 4 (70), 5 (52),
  more (39), at most 13. Walls per sector: 2..169. `[oracle maps]`
- Degenerate data exists and must not crash anything: one sector that is
  a single loop of two walls, and 22 sectors whose first loop has zero
  area. Zero-length walls do not occur. `[oracle maps]`

**Neighbours.** `nextwall` and `nextsector` are either both -1 (57,095
walls) or both >= 0 (67,399 walls). For a wall w with partner p =
`nextwall`: p's start point is w's end point and p's end point is w's
start point; `nextsector` of w is the sector containing p; `nextwall` of p
is w and `nextsector` of p is w's sector. `[oracle maps]` One wall in one
map (of 67,399) violates the last rule (its partner points elsewhere), so
the pair relation must not be assumed symmetric where a wrong answer
would corrupt memory. A wall never has its own sector as `nextsector`.
`[oracle maps]`

Blood does not call `dragpoint`; when it moves a sector it writes the
coordinates of every affected wall itself, partners included. `[static: inventory script]`

## sectorofwall

`int32_t sectorofwall(int16_t wallnum);`

Returns the sector whose wall range contains `wallnum`; -1 when `wallnum`
is negative or >= `numwalls`. `[oracle maps: equal to the containing range for all 124,494 walls]`
`[oracle synth: -1 for -1, numwalls and numwalls+1]`

The oracle answers from a table filled when the map is loaded, so the
answer does not follow later changes of `wallptr`/`wallnum`; the game
never changes them during play. `[static]` Used by two game files.

## lastwall

`int32_t lastwall(int16_t point);`

The inverse of `point2`: returns the wall w with `wall[w].point2` =
`point`, that is, the previous wall of the same loop. `[doc BUILDINF.TXT]`
`[oracle maps: for all 124,494 walls]` If no wall points to `point` the
argument itself is returned. `[static]` Used by one simulation file.

## 9. Sector membership

- A sprite belongs to the sector in its `sectnum`, and to no other. The
  field is authoritative for the lists, for the starting sector of every
  collision call the game makes for that sprite, and for the game's own
  per-sector logic. It is not derived from the position: 1,166 of 27,391
  map sprites lie outside their sector's outline by an even-odd test.
  `[oracle maps]`
- Which sector contains a point, and how a moving object changes sector
  (`inside`, `updatesector`, `clipmove`), is specified in
  `build-collision.md`. In terms of this file a point is inside a sector
  when it is inside an odd number of the sector's loops; the exact
  treatment of points on walls and of the degenerate loops above is that
  file's subject.
- Sectors can overlap in the plane (rooms over rooms are separate
  sectors at different heights that are never both entered from one
  place). Nothing in the tables says so; functions that search for "the
  sector at (x, y)" start from a hint sector for that reason.
  `[doc BUILD.TXT]`
- The player start sector stored in a map is in range in all 55 maps.
  `[oracle maps]`

## Slopes

A ceiling or floor is sloped when bit 1 (value 2) of its `stat` word is
set. The plane contains the sector's **first wall** (wall `wallptr` and
its `point2`), at height `ceilingz` / `floorz` along that wall, and
tilts about it: the hinge is always the first wall of the sector,
whichever loop it belongs to. `[doc BUILD2.TXT, slope notes]` `[oracle synth]`

Height of a sloped surface at (x, y). Let (wx, wy) be the start point of
the first wall, (px, py) the start point of its `point2`, dx = px - wx,
dy = py - wy (as `int32`), h the slope value (`ceilingheinum` or
`floorheinum`) and z0 the stored height. `[static]`
`[oracle synth: 16,200 calls, 0 mismatches]`

1. L = `ksqrt`((dx * dx + dy * dy) mod 2^32) * 32. The sum of squares is
   taken as an unsigned 32-bit value (it wraps for a first wall longer
   than 65,535 units); `ksqrt` is the table function of
   `build-math.md#ksqrt`, not an exact root.
2. If L = 0 the surface is flat: z = z0.
3. j = wrap32((dx * (y - wy) - dy * (x - wx)) >> 3): the differences are
   `int32`, the two products and their difference are exact (64-bit), the
   shift is arithmetic, and the low 32 bits are kept.
4. z = z0 + wrap32(trunc((h * j) / L)): exact 64-bit product, division
   rounding toward zero, low 32 bits.

In `build-math.md` terms: j = `dmulscale3`(dx, y - wy, -dy, x - wx) and z =
z0 + `scale`(h, j, L).

- This is the rule of the compatibility mode Blood selects. The port's
  default mode halves j before the division and doubles the quotient,
  which gives different values (4,909 of the 16,241 harness lines
  differ); build64 does not implement that variant. `[oracle synth]`
- Sign: j is positive on the right-hand side of the first wall (the
  sector's side when the first wall is on the outer loop). A positive
  slope value therefore makes z grow, the surface descend, with distance
  from the hinge into the sector. At a perpendicular distance d from the
  hinge the offset is about h * d / 256 z units, so h = 4096 gives 16 z
  units, one map unit, per map unit: 45 degrees. `[oracle synth]`
  `[doc BUILDINF.TXT]`
- The three public functions (`getceilzofslope`, `getflorzofslope`,
  `getzsofslope`; signatures and edge cases in `build-collision.md`)
  return z0 unchanged for a surface whose slope bit is clear, whatever
  its slope value, and each surface uses its own bit and value.
  `[oracle synth]`
- Points far from the hinge produce heights far outside the sector's
  nominal range, and step 3 can wrap; callers pass any point.

Test vectors on a synthetic four-wall sector whose first wall runs from
(wx, wy) to (px, py): `[oracle synth]`

| wx | wy | px | py | ceilingz | floorz | ceilingheinum | floorheinum | ceilingstat | floorstat | x | y | getceilzofslope | getflorzofslope | getzsofslope ceilz | getzsofslope florz |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 0 | 1024 | 0 | -16384 | 8192 | 0 | 1 | 0 | 0 | 0 | 0 | -16384 | 8192 | -16384 | 8192 |
| 0 | 0 | 1024 | 0 | -17920 | 8192 | -4096 | 9999 | 0 | 0 | 100 | 200 | -17920 | 8192 | -17920 | 8192 |
| 0 | 0 | 0 | 1024 | -16640 | 9192 | 1 | 512 | 0 | 0 | 3 | -4 | -16640 | 9192 | -16640 | 9192 |
| 0 | 0 | 0 | 1024 | -18176 | 9192 | 9999 | 32767 | 2 | 0 | 512 | 512 | -38174 | 9192 | -38174 | 9192 |
| 0 | 0 | -1024 | 0 | -16896 | 10192 | -1 | 4096 | 2 | 0 | 612 | 712 | -16894 | 10192 | -16894 | 10192 |
| 0 | 0 | -1024 | 0 | -18432 | 10192 | -32768 | 0 | 2 | 0 | 65536 | 65536 | 8370176 | 10192 | 8370176 | 10192 |
| 0 | 0 | 0 | -1024 | -17152 | 11192 | 512 | 9999 | 0 | 2 | 512 | -512 | -17152 | 31190 | -17152 | 31190 |
| 0 | 0 | 0 | -1024 | -18688 | 11192 | 32767 | -1 | 0 | 2 | -2500 | 4500 | -18688 | 11201 | -18688 | 11201 |
| 100 | 200 | 612 | 712 | -17408 | 12192 | -512 | 32767 | 0 | 2 | -70000 | 61000 | -17408 | 11860811 | -17408 | 11860811 |
| 100 | 200 | 612 | 712 | -18944 | 12192 | 300 | -512 | 2 | 2 | -512 | 512 | -18179 | 10886 | -18179 | 10886 |
| -3000 | 5000 | -2000 | 4000 | -17664 | 13192 | 4096 | 0 | 2 | 2 | 7 | 9 | -40113 | 13192 | -40113 | 13192 |
| 0 | 0 | 1 | 0 | -16384 | 14192 | 0 | 9999 | 2 | 2 | 5 | 6 | -16384 | 14192 | -16384 | 14192 |
| 0 | 0 | 1 | 0 | -18176 | 14192 | 9999 | 512 | 0 | 0 | -512 | -512 | -18176 | 14192 | -18176 | 14192 |
| 0 | 0 | 3 | 4 | -16896 | 15192 | -1 | 300 | 0 | 0 | 100000 | -100000 | -16896 | 15192 | -16896 | 15192 |
| 0 | 0 | 3 | 4 | -18432 | 15192 | -32768 | 4096 | 0 | 0 | 1000 | 1100 | -18432 | 15192 | -18432 | 15192 |
| 5 | 5 | 5 | 5 | -17152 | 16192 | 512 | 1 | 2 | 0 | 1024 | 0 | -17152 | 16192 | -17152 | 16192 |
| 5 | 5 | 5 | 5 | -18688 | 16192 | 32767 | 9999 | 2 | 0 | -131072 | 131072 | -18688 | 16192 | -18688 | 16192 |
| -70000 | 60000 | -69000 | 60000 | -17408 | 17192 | -512 | 512 | 2 | 0 | 250000 | 250000 | -397408 | 17192 | -397408 | 17192 |
| -70000 | 60000 | -69000 | 60000 | -18944 | 17192 | 300 | 32767 | 0 | 2 | 0 | 1024 | -18944 | -7531505 | -18944 | -7531505 |
| 0 | 0 | 30000 | 40000 | -17664 | 18192 | 4096 | 4096 | 0 | 2 | 1 | 1 | -17664 | 18189 | -17664 | 18189 |
| 0 | 0 | 46340 | 46340 | -16384 | 19192 | 0 | 1 | 2 | 2 | 0 | 0 | -16384 | 19192 | -16384 | 19192 |
| 0 | 0 | 46340 | 46340 | -17920 | 19192 | -4096 | 9999 | 2 | 2 | 100 | 200 | -19051 | 21954 | -19051 | 21954 |
| 0 | 0 | 65536 | 0 | -16640 | 20192 | 1 | 512 | 2 | 2 | 3 | -4 | -16640 | 20192 | -16640 | 20192 |
| 0 | 0 | 65536 | 0 | -18432 | 20192 | -32768 | 300 | 0 | 0 | 512 | 512 | -18432 | 20192 | -18432 | 20192 |
| 0 | 0 | 65535 | 1 | -17152 | 21192 | 512 | -4096 | 0 | 0 | 612 | 712 | -17152 | 21192 | -17152 | 21192 |
| 0 | 0 | 65535 | 1 | -18688 | 21192 | 32767 | 1 | 0 | 0 | 65536 | 65536 | -18688 | 21192 | -18688 | 21192 |
| 180449 | 309230 | 83977 | 369341 | -682855 | -1708666 | -446 | 428 | 2 | 2 | 256881 | 531884 | -3113368 | 623755 | -3113368 | 623755 |
| -26904 | -126887 | -26590 | -139438 | -1844285 | 1731132 | 24113 | -958 | 2 | 2 | -26731 | -64668 | -1681425 | 1724662 | -1681425 | 1724662 |
| -7820 | 11128 | 22461 | -17099 | -227496 | 1788048 | 4701 | -4197 | 2 | 2 | -13120 | -27331 | -810438 | 2308492 | -810438 | 2308492 |
| 207867 | 2817 | 208086 | -9007 | -822175 | 133428 | -22889 | -14352 | 2 | 2 | 237400 | 5713 | -3466849 | -1524852 | -3466849 | -1524852 |
| 2146 | 84332 | 2491 | 79631 | 1318311 | 662199 | 1679 | -23106 | 2 | 2 | 36170 | 68808 | 1533393 | -2297718 | 1533393 | -2297718 |
| -1926 | 59712 | -1917 | 63516 | -1241816 | -257536 | -814 | -11784 | 2 | 2 | -1802 | 57147 | -1241403 | -251548 | -1241403 | -251548 |
| -42508 | 4252 | -43483 | 4435 | 1250296 | -373045 | 21543 | -14103 | 2 | 2 | -42609 | 7611 | 974041 | -192196 | 974041 | -192196 |
| 261 | 121464 | 34101 | 122169 | 2023128 | -884453 | 14133 | -18241 | 2 | 2 | -15065 | 120965 | 2013209 | -871651 | 2013209 | -871651 |

## Limits

Compile-time maxima. "Original" is the author's 1996 header `[doc BUILD.H]`;
"port" is what the game code is compiled against in the oracle `[static]`;
"maps" is the largest value in the 55 maps `[oracle maps]`.

| Constant | Original | Port | Maps |
|---|---:|---:|---:|
| `MAXSECTORS` | 1024 | 4096 | 788 sectors |
| `MAXWALLS` | 8192 | 16384 | 6,796 walls |
| `MAXSPRITES` | 4096 | 16384 (pool 4096 in the original-compatible mode) | 1,187 sprites at load |
| `MAXSTATUS` | 1024 | 1024 | status numbers 0..12 at load |
| `MAXTILES` | 9216 | 30720 | tile slots 0..4607 |
| `MAXPSKYTILES` | 256 | 16 | 16 sky tiles |
| `MAXSPRITESONSCREEN` | 1024 | 4096 | |
| `MAXPLAYERS` | 16 | 16 (Blood uses 8) | |

Blood's own pools, sized by game constants in the oracle: 16,384
sprite, 16,384 wall and 4,096 sector extension records. `[static]`

Where the game depends on the maxima: `[static]`

- **14-bit object indices.** The collision functions return an object as
  class + index: 16384 + sector, 32768 + wall, 49152 + sprite
  (`build-collision.md`); the game decodes with `& 0xC000` and `& 0x3FFF`.
  The game's event records hold an object index in 14 bits and the map
  format stores extension back-references in 14 bits. No table may exceed
  16,384 entries.
- Game arrays are dimensioned with the three table maxima (through its
  own names `kMaxSprites`, `kMaxSectors`, `kMaxWalls`): per-sprite
  velocities and previous positions, per-wall and per-sector base
  positions, the bit arrays of section Globals. 31 simulation files name
  the sprite maximum. In build64 these come from the map pack
  (`architecture.md` 4.1); the game-side constants become run-time
  limits or pool sizes, and every static array dimensioned by them moves
  to the `game state` pool.
- `MAXSTATUS` (1024) is also the status number of the free list and the
  size minus one of `headspritestat` (`build-sprites.md`). The game
  uses status numbers 0..16 and 1024. `[static]`
- `MAXSECTORS` is used as "no sector" by stock Build (`build-sprites.md`
  section 5); Blood uses -1.
- In the port's non-original mode, sound channel numbers are derived as
  sprite maximum + sprite index.
- The sprite pool size decides which index a new sprite gets once freed
  indices start to be reused, and when inserts begin to fail
  (`build-sprites.md` 4.2).

## Globals

State the game reads or writes. S/N = number of simulation / other game
files that reference it (`[static: inventory script]`). "Saved" = written
by the game's save code, so part of the persistent state. `[static]`

| Name | Type | S/N | Saved | Meaning |
|---|---|---|---|---|
| `sector`, `wall`, `sprite` | tables | 16/7, 10/6, 33/8 | yes | sections sector, wall, sprite |
| `numsectors`, `numwalls` | `int16_t` | 7/5, 4/3 | yes | number of sectors and walls of the loaded map; set by the map loader, constant during play `[doc BUILD.H]` |
| `Numsprites` | `int32_t` | 1/0 | yes | number of existing sprites (`build-sprites.md`) |
| `headspritesect`, `headspritestat`, `prevspritesect`, `prevspritestat`, `nextspritesect`, `nextspritestat` | `int16_t[]` | see `build-sprites.md` | yes | sprite lists |
| `randomseed` | `int32_t` | 0/1 | yes | `build-math.md#krand` |
| (state of `wrand`) | `uint32_t` | 4/2 through `wrand` | **no** | `build-math.md#wrand`; simulation state |
| `totalclock` | clock, `int32_t` value | 2/10 | written; reset on load | section Clocks |
| `g_visibility` | `int32_t` | 1/2 | yes | global visibility (distance darkening) used by the renderer. Engine start-up value 512. Blood sets it from the map (0..1040 in the maps, 800 in 28 of them) and recomputes it every frame in its view code |
| `parallaxvisibility` | `int32_t` | 0/2 | yes | visibility used for parallaxed skies; start-up value 512; Blood sets 3072 |
| `parallaxtype` | `char` | 1/1 | yes | how parallaxed skies are projected: 0, 1 or 2 (`build-render.md`). From the map: 0 in 24 maps, 2 in 31 |
| sky record, `psky_t *tileSetupSky(int32_t tilenum)` | struct | 1/1 | yes | the game asks for the default sky record (`tilenum` 0) and fills it: `horizfrac` (`int32_t`; 65536 = the sky follows the view pitch one to one; Blood sets 65536), `lognumtiles` (`int8_t`; the sky is 2^`lognumtiles` tiles side by side: 16 tiles in 49 maps, 8 in one, 1 in five), `tileofs[16]` (tile number offsets from the ceiling tile, one per sky tile), `yoffs`, `yscale` (`int32_t`). The author's interface has `pskyoff[]` and `pskybits` instead `[doc BUILD.H]` |
| `show2dsector`, `show2dwall`, `show2dsprite` | bit arrays, bit i at `[i >> 3] & (1 << (i & 7))` | 1/2, 1/1, 3/1 | yes | what the overhead map shows. Cleared by the map loader. The game sets sprite bits itself (three simulation files). With `automapping` = 1 the renderer sets the bits of the sectors and walls it draws `[doc BUILD.H]` |
| `automapping` | `int` | 0/2 | yes | Blood sets 1 at level start |
| `gotsector` | bit array per sector | 1/2 | yes | sectors considered by the last 3D draw; cleared at the start of every draw `[doc BUILD.TXT, 11/9/94]`. Read by the game's interpolation and view code. View state |
| `gotpic` | bit array per tile | 1/6 | yes | `build-tiles.md#gotpic` |
| `tilesiz`, `picanm`, `picsiz` | tile tables | 5/5, 3/5, 2/1 | no | `build-tiles.md` |
| `hitscangoal` | `vec2_t` | 1/1 | no | `build-collision.md` |
| `clipmoveboxtracenum` | `int32_t` | 1/0 | no | `build-collision.md` |
| `connecthead`, `connectpoint2[16]` | `int` | 11/4 | no | chain of active players: first index, then next index per player, -1 ends. Single player: `connecthead` = 0, `connectpoint2[0]` = -1 |
| `myconnectindex`, `numplayers` | `int` | 1/5, 1/3 | no | the local player's index (0) and the player count (1) |
| `showinvisibility` | `char` | 0/1 | yes | always 0 in the game |
| `editstatus` | `int16_t` | 1/1 | no | 1 only in a map editor; the game reads it as 0 |
| `windowxy1`, `windowxy2`, `xdim`, `ydim`, `yxaspect`, `viewingrange` | view rectangle and screen size | 1/3 .. 0/9 | no | drawing; one simulation-side file (the weapon animation player) passes the view rectangle to a tile blit |

Everything marked "Saved" plus the `wrand` state is what
`game_state_hash` and the save buffer have to cover on the engine side,
except `gotsector` and `gotpic`, which are view state.

What the map loader leaves in the globals, as Blood's own loader does it
(the cook and the map pack loader must produce the same state): `[static]`
`[oracle maps]`

- `numsectors`, `numwalls`; all sector and wall records; `Numsprites` and
  the sprite lists as in `build-sprites.md` 4.6;
- `g_visibility` from the map; `parallaxtype` from the map; the sky
  record's tile count and offsets from the map, `horizfrac` = 65536;
- the three `show2d` arrays cleared;
- the start position, angle and sector returned to the caller;
- the 32-bit map checksum returned to the caller (it seeds `wrand`).

## Clocks

- `totalclock` counts timer ticks at **120 per second**
  (`CLOCKTICKSPERSECOND`). The engine sets it to 0 at start-up; in the
  original it is incremented by a timer interrupt. `[doc BUILD.H]` In the
  port it is an object wrapping an `int32_t` with arithmetic operators;
  in C99 it is a plain `int32_t`. `[static]`
- `totalclocklock` is the value of `totalclock` latched when the 3D view
  starts drawing (`build-tiles.md#animateoffs`). `[static]`
- Blood runs one simulation tick per 4 clock ticks (30 Hz) and keeps its
  own tick clock (`gFrameClock`, game code: +4 per tick, 0 at level
  start, saved). It sets `totalclock` = 0 at level start and after
  loading a game. `[static]`
- **The simulation reads `totalclock` directly** in two files: the phase
  of sector light waves and the frame of looping weapon animations.
  `[static: inventory script]` In the oracle `totalclock` is real time,
  so at the moment a tick runs it is >= the tick clock by an amount that
  depends on host timing. build64 defines `totalclock` during
  `game_tick` as exactly 4 * (ticks since level start), equal to the
  game's tick clock; oracle traces of state derived from it (sector and
  wall shades of light-wave sectors) can differ unless the oracle is
  patched to the same definition. Listed as a risk in `build-api.md`.

## 12. Synthetic test map

Used by `[oracle synth]` here and in `build-sprites.md` section 6. Three
sectors, 15 walls; all coordinates in map units.

| Wall | x | y | point2 | nextwall | nextsector | Sector | `sectorofwall` | `lastwall` |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 0 | 0 | 1 | -1 | -1 | 0 | 0 | 3 |
| 1 | 4096 | 0 | 2 | -1 | -1 | 0 | 0 | 0 |
| 2 | 4096 | 4096 | 3 | -1 | -1 | 0 | 0 | 1 |
| 3 | 0 | 4096 | 0 | -1 | -1 | 0 | 0 | 2 |
| 4 | 1024 | 1024 | 5 | 11 | 1 | 0 | 0 | 7 |
| 5 | 1024 | 3072 | 6 | 10 | 1 | 0 | 0 | 4 |
| 6 | 3072 | 3072 | 7 | 9 | 1 | 0 | 0 | 5 |
| 7 | 3072 | 1024 | 4 | 8 | 1 | 0 | 0 | 6 |
| 8 | 1024 | 1024 | 9 | 7 | 0 | 1 | 1 | 11 |
| 9 | 3072 | 1024 | 10 | 6 | 0 | 1 | 1 | 8 |
| 10 | 3072 | 3072 | 11 | 5 | 0 | 1 | 1 | 9 |
| 11 | 1024 | 3072 | 8 | 4 | 0 | 1 | 1 | 10 |
| 12 | 8192 | 0 | 13 | -1 | -1 | 2 | 2 | 14 |
| 13 | 9216 | 0 | 14 | -1 | -1 | 2 | 2 | 12 |
| 14 | 8192 | 1024 | 12 | -1 | -1 | 2 | 2 | 13 |

Sector 0 = walls 0..7 (outer loop 0..3 with A > 0, hole 4..7 with A < 0),
sector 1 = walls 8..11, sector 2 = walls 12..14. `sectorofwall` returns -1
for wall numbers -1, 15 and 16. `[oracle synth]`

## 13. Not verified

- The original 1997 executable was not run; the oracle is the open
  implementation in the compatibility mode Blood selects.
- The Cryptic Passage maps and user maps were not checked against the
  loop and neighbour rules.
- The meaning given for `stat` and `cstat` bits is the author's
  documentation; how each bit changes a picture is `build-render.md`'s
  subject and was not measured here.
- `lastwall` for a wall index that nothing points to was read from
  source only.
- Whether any map relies on `sectorofwall` after wall ranges change was
  not tested (the game does not change them).
