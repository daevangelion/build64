# Source format: KVX voxel models and voxel.dat

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec, read by the
clean cook (`tools/cook/src_vox`). Rules:
[../PROVENANCE.md](../PROVENANCE.md).

Little-endian. Tags per PROVENANCE section 6; `[data]` = proved by a
dirty-side parser that decoded every byte of all 64 resources and of
`voxel.dat` (not distributed).

The architecture currently replaces voxel models by their sprite tiles
(`../architecture.md` section 7); this spec exists so a later decision to
cook voxels to meshes needs no new research, and so the cook accounts for
every byte of these resources.

## 1. Inventory `[data]`

* BLOOD.RFF has **64 KVX resources**, ids 0-63 (ID flag set), flags `0x11`
  (ID, CRYPT: the first 256 bytes of each body are encrypted,
  `src-rff.md` section 2). Names are in section 6. Total 772,631 bytes;
  smallest 3,347 (`BOTTLE4`, `BOTTLE5`), largest 42,028 (`SLICER`).
* `voxel.dat` (loose file, 8,192 bytes) maps tile numbers to voxel ids.
* No `.KVX` loose files exist in the extract.

## 2. KVX resource layout

Every resource, after body decoding, is:

```
mip 0:  u32 nbytes0, then nbytes0 bytes of mip data
mip 1:  u32 nbytes1, then nbytes1 bytes
mip 2, mip 3, mip 4: likewise
palette: 768 bytes
```

`[data]` Every one of the 64 resources has **exactly 5 mips** followed by
exactly 768 trailing bytes; `4 * 5 + sum(nbytes) + 768 == resource size` for
all 64. Mip `n+1` has the dimensions of mip `n` halved with rounding up
(`(d + 1) / 2`): checked on all 256 consecutive mip pairs. Mip 0 is full
resolution. A loader may use only mip 0.

### 2.1 Mip data (nbytes bytes)

```
offset 0   i32 xsiz, ysiz, zsiz        voxel grid size (x columns, y rows, z height)
offset 12  i32 xpivot, ypivot, zpivot  model centre, in 1/256 voxel units
offset 24  i32 xoffset[xsiz + 1]
           u16 xyoffset[xsiz][ysiz + 1]
           slab data ...
```

The **origin for all stored offsets is the start of `xoffset[]`** (byte 24
of the mip data). `[data]` for all 64 x 5 mips:

* `xoffset[0] == 4*(xsiz+1) + 2*xsiz*(ysiz+1)` (the first slab starts
  right after the two offset arrays) and `xoffset[xsiz] == nbytes - 24`
  (end of data);
* the slabs of column (x, y) occupy the bytes from
  `xoffset[x] + xyoffset[x][y]` up to (not including)
  `xoffset[x] + xyoffset[x][y+1]`, walked slab by slab they end exactly on
  the boundary (an empty column has equal offsets);
* the pivot is **authored data**, not derived from the size: it equals
  `(size / 2) * 256` on every axis for 46 of the 64 models at mip 0 (e.g.
  `ARMOR0` 35 x 11 x 29 -> 4480, 1152, 3712) but not for 18 (e.g. `SLICER`
  size (53,53,128) has pivot (7936,5632,16384); `TOMMYGUN` size (28,117,35)
  has pivot (3456,14976,4480)). The invariant that holds for all 64 x 5 mips
  is `pivot(mip n+1) == pivot(mip n) // 2` per axis (integer division). The
  pivot is in 1/256 voxel units and need not be an integral voxel position.

### 2.2 Slab

A slab is a vertical run of voxels in one column:

| offset | size | field |
|---:|---:|---|
| 0 | 1 | ztop (u8): z of the first voxel (0 = top of the model) |
| 1 | 1 | zleng (u8): number of voxels |
| 2 | 1 | cullinfo (u8): visibility flags (below) |
| 3 | zleng | zleng palette indices, one per voxel, ztop first |

`[data]` For every slab `ztop + zleng <= zsiz`. Within a column slabs are
in increasing z, and **no two slabs of a column touch** (0 touching pairs in
72,077 slabs), so a slab is a maximal run.

Colours index the 768-byte palette at the end of the resource.
`[data]` The palette of all 64 resources is the same 768 bytes and equals
the base palette `BLOOD` of `src-palette.md` **shifted right by 2** (6-bit
VGA values); no resource has a different palette. So a voxel colour index is
an index into the normal game palette and goes through the normal shade
and `pal` lookups (`src-palette.md`).

**cullinfo** (only bits 0-5 occur; `[data]` max value 63): the flags say
which faces of the slab can be seen from outside the model.

| bit | face |
|---:|---|
| 0 | toward decreasing x |
| 1 | toward increasing x |
| 2 | toward decreasing y |
| 3 | toward increasing y |
| 4 | the face above the slab's top voxel (smaller z) |
| 5 | the face below the slab's bottom voxel (larger z) |

`[data]` Measured against a flood fill of the empty space from outside the
model's bounding box: each bit equals "the neighbouring empty voxel on that
side is reachable from outside", for at least one voxel of the slab (sides) or
for the voxel above/below the slab (top/bottom). Agreement over all 72,077
slabs of the 64 models (mip 0): bits 0, 1, 3: 100.00 % (3 misses each),
bits 2, 4, 5: 99.99 % (4 misses each). Of 72,077 slabs, bit 0 is set on
11,200, bit 1 on 11,144, bit 2 on 8,995, bit 3 on 10,253, bit 4 and bit 5 on
41,800 each (the two sets differ: 12,241 slabs have both set; the equal
counts follow from the columns' structure). These counts are for checking
only.
The renderer does not need cullinfo to draw correctly if it draws every face.
The sign convention of z (down is +z) is `[static]` and unverified by data.

`[data]` Mip 0 totals: 218,720 voxels in 72,077 slabs over the 64 models;
the largest model is `SLICER` (53 x 53 x 128, 15,274 voxels), the largest
grid `WOODBEAM` (128 x 8 x 128); grid sizes range 8-128 (x), 6-117 (y),
5-128 (z).

## 3. voxel.dat

8,192 bytes = 4,096 x i16 `[data]`: entry `t` is the voxel id for **tile
`t`**, or `-1` for none. `[data]` 58 entries are not -1; they take 58
distinct values in 0..63 (no voxel is used by two tiles), every value has a
KVX resource, and the 6 ids not used by any tile are 25 (`BOTTLE1`), 28
(`INVISIBL`), 40 (`JAR1`), 41 (`BOTTLE4`), 42 (`BOTTLE5`), 43 (`JAR2`). The
mapped tile numbers run 518..3490; entry 0 is -1.

`[static]` (game tile code) How the game uses it: a sprite whose tile has
view type 6 or 7 (`src-art.md` section 3.3) is drawn as voxel
`voxel.dat[tile]` when the detail setting is high and voxels are enabled;
the model replaces the tile, the sprite's pal and shade still apply, the
sprite's flip and wall/floor alignment bits are cleared for the draw, and a
sprite with view type 7 additionally spins around its vertical axis, driven
by the frame clock (angle = `clock << 3` mod 2048, units 1/2048 turn,
clock at 120 Hz).
If a tile with view 6 or 7 has no voxel (id -1 or out of range), the game
resets its view type to 0 and draws the tile as a normal sprite.
`[data]` Of 60 tiles with view type 6 or 7, 58 are in `voxel.dat` and two
(tiles 605 and 606) are not; view types 6 and 7 split 34 + 24 over the 58
mapped tiles (view 6: 34, view 7: 24).

## 4. Voxel ids by name

`[data]` id, name, mip-0 grid x y z, mip-0 voxel count, mapped tile (`-` =
none), the tile's view type (6 static model, 7 spinning model):

| id | name | grid | voxels | tile | view |
|---:|---|---|---:|---:|---:|
| 0 | ARMOR0 | 35 x 11 x 29 | 2136 | 2628 | 7 |
| 1 | ARMOR1 | 27 x 9 x 38 | 1990 | 2578 | 7 |
| 2 | ARMOR2 | 29 x 6 x 35 | 1792 | 2586 | 7 |
| 3 | ARMOR3 | 39 x 7 x 37 | 2362 | 2602 | 7 |
| 4 | ARMOR4 | 28 x 21 x 36 | 2296 | 2594 | 7 |
| 5 | SLICER | 53 x 53 x 128 | 15274 | 916 | 7 |
| 6 | SIDEBARL | 39 x 30 x 29 | 3728 | 3490 | 6 |
| 7 | KEY1 | 25 x 9 x 68 | 1462 | 2552 | 7 |
| 8 | KEY2 | 25 x 9 x 68 | 1462 | 2553 | 7 |
| 9 | KEY3 | 25 x 9 x 68 | 1462 | 2554 | 7 |
| 10 | KEY4 | 25 x 9 x 68 | 1498 | 2555 | 7 |
| 11 | KEY5 | 25 x 9 x 68 | 1498 | 2556 | 7 |
| 12 | KEY6 | 25 x 9 x 68 | 1498 | 2557 | 7 |
| 13 | CHAIR1 | 44 x 49 x 112 | 11108 | 758 | 6 |
| 14 | MEDBAG | 32 x 16 x 30 | 2868 | 519 | 6 |
| 15 | TNTBOX | 40 x 32 x 20 | 5080 | 809 | 6 |
| 16 | SHELLBOX | 37 x 17 x 30 | 3805 | 812 | 6 |
| 17 | FLARES | 39 x 25 x 16 | 3686 | 816 | 6 |
| 18 | FLARESB | 39 x 25 x 16 | 3686 | 819 | 6 |
| 19 | BULLETS | 37 x 17 x 30 | 3897 | 814 | 6 |
| 20 | BULLETAP | 37 x 17 x 30 | 3897 | 815 | 6 |
| 21 | INVULN | 49 x 11 x 60 | 4218 | 825 | 7 |
| 22 | CBALL | 23 x 23 x 26 | 1651 | 760 | 6 |
| 23 | TNTBUNDL | 12 x 12 x 31 | 994 | 589 | 6 |
| 24 | TOMYDRUM | 23 x 7 x 23 | 1162 | 817 | 6 |
| 25 | BOTTLE1 | 14 x 14 x 43 | 1344 | - | - |
| 26 | BARREL | 31 x 31 x 43 | 4178 | 925 | 6 |
| 27 | TNTBARL | 31 x 31 x 43 | 4178 | 907 | 6 |
| 28 | INVISIBL | 22 x 22 x 29 | 1908 | - | - |
| 29 | SHROOM1 | 24 x 24 x 19 | 1332 | 840 | 6 |
| 30 | SHROOM2 | 24 x 24 x 19 | 1332 | 841 | 6 |
| 31 | SHROOM3 | 24 x 24 x 19 | 1332 | 842 | 6 |
| 32 | SHROOM4 | 24 x 24 x 18 | 1268 | 843 | 6 |
| 33 | WOODBEAM | 128 x 8 x 128 | 12656 | 1142 | 6 |
| 34 | FLAREGUN | 8 x 45 x 20 | 930 | 524 | 7 |
| 35 | TNTPROX | 18 x 14 x 25 | 1043 | 811 | 7 |
| 36 | CATSEYE | 29 x 23 x 13 | 774 | 839 | 7 |
| 37 | SPRAYCAN | 12 x 12 x 36 | 1168 | 618 | 6 |
| 38 | BOOK1 | 43 x 21 x 6 | 2457 | 518 | 6 |
| 39 | BOOK2 | 24 x 30 x 5 | 1692 | 598 | 6 |
| 40 | JAR1 | 14 x 14 x 24 | 1104 | - | - |
| 41 | BOTTLE4 | 11 x 11 x 35 | 894 | - | - |
| 42 | BOTTLE5 | 11 x 11 x 35 | 894 | - | - |
| 43 | JAR2 | 20 x 20 x 22 | 1600 | - | - |
| 44 | TOMBSTN1 | 51 x 19 x 62 | 4528 | 678 | 6 |
| 45 | TOMBSTN2 | 44 x 25 x 55 | 5138 | 703 | 6 |
| 46 | TOMBSTN3 | 43 x 11 x 58 | 6150 | 701 | 6 |
| 47 | TOMMYGUN | 28 x 117 x 35 | 5100 | 558 | 7 |
| 48 | BOX1 | 67 x 49 x 35 | 5322 | 523 | 6 |
| 49 | BOX2 | 48 x 24 x 26 | 5664 | 522 | 6 |
| 50 | TOMBSTN4 | 55 x 23 x 88 | 10306 | 706 | 6 |
| 51 | TOMBSTN5 | 55 x 23 x 74 | 9689 | 705 | 6 |
| 52 | SHOTGUN | 9 x 61 x 14 | 1463 | 559 | 7 |
| 53 | SPEARGUN | 10 x 59 x 21 | 1712 | 539 | 7 |
| 54 | DARKGUN | 16 x 67 x 20 | 2672 | 526 | 7 |
| 55 | VOODOO | 29 x 10 x 35 | 1314 | 525 | 7 |
| 56 | HELLSTAF | 16 x 18 x 82 | 1746 | 800 | 7 |
| 57 | GASCAN | 32 x 18 x 36 | 3761 | 801 | 6 |
| 58 | TOMBSTN6 | 58 x 18 x 53 | 6923 | 704 | 6 |
| 59 | FIRESUIT | 29 x 12 x 52 | 2803 | 837 | 7 |
| 60 | TOMBSTN7 | 56 x 10 x 74 | 9298 | 1159 | 6 |
| 61 | TOMBSTN8 | 45 x 10 x 62 | 4268 | 700 | 6 |
| 62 | REMOTE | 18 x 14 x 25 | 1133 | 810 | 7 |
| 63 | AKIMBO | 61 x 17 x 30 | 3136 | 829 | 6 |

## 5. Acceptance checks for a reader

1. 64 KVX resources, ids 0-63, each with 5 mips and a 768-byte trailer
   (`20 + sum(nbytes) + 768 == size`).
2. For every mip: `xoffset[0] == 4*(xsiz+1) + 2*xsiz*(ysiz+1)` and
   `xoffset[xsiz] == nbytes - 24`, and every column's slab chain ends on
   its boundary; total mip-0 voxels 218,720 in 72,077 slabs.
3. Trailing palette equals `BLOOD >> 2` in all 64.
4. `voxel.dat`: 58 non -1 entries, mapping to 58 distinct ids; ids
   25, 28, 40, 41, 42, 43 unmapped.
