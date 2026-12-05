# Drawing a Build world

What appears where when a Build map is drawn: surfaces, vertex positions,
texture coordinates, shade, sprites, ordering. Written for a renderer that
draws triangles with a Z-buffer; it says what the picture contains, not how
the original column renderer produced it. Blood's own additions (view bob,
effect sprites, palettes, HUD) are in `blood-view.md`.

Tags (PROVENANCE.md section 6): `[data]` checked against the player's data
files (script named in section 12), `[doc X]` from the engine author's public
notes X, `[static]` read from the reference implementation and not yet
confirmed by data or oracle, `[oracle vr-e1m1]` measured on posed oracle
pictures of E1M1 (section 12.2), `[n64]` hardware rule. Section 12.3
lists what is still `[static]`.

Documents cited: `BUILDINF.TXT` (the author's format and function notes),
`BUILD.TXT` and `BUILD2.TXT` (the author's dated change notes).

## 0. Conventions

| Quantity | Convention | Tag |
|---|---|---|
| x, y | world units; on the map x grows right, y grows **down** | [doc BUILDINF.TXT] |
| z | grows **down**; 16 z units = 1 xy unit ("Z coordinates are all shifted up 4") | [doc BUILDINF.TXT] |
| angle | 0..2047, 2048 = full turn; 0 points to +x, 512 to +y (clockwise on the map) | [doc BUILDINF.TXT] |
| direction of angle a | `(cos, sin)` of `a*pi/1024` in (x, y) | [static] |
| wall | from its own point `(wall.x, wall.y)` = A to the point of `wall[point2]` = B | [doc BUILDINF.TXT] |
| tile texel | `(u, v)`: u = column from the left, v = row from the top, texel `(i, j)` covers `[i, i+1) x [j, j+1)` | [doc BUILDINF.TXT] |
| shade | signed; 0 = the tile's own brightness, larger = darker | [doc BUILDINF.TXT] |

Derived terms used below:

- `H(z) = -z/16`: height in xy units, growing up. A renderer that wants
  one isotropic space uses `(x, y, H)`.
- `right(a) = (-sin a, cos a)`: the screen-right direction of a viewer
  looking along angle `a`. [static]
- "Tile period" `P(n)`: the smallest power of two >= n.
- `L2(n)`: the largest k with `2^k <= n`, but never less than 1 (a size of
  1 gives 1). [static]
- Bit numbering of `cstat`/`stat` fields: bit k has value `2^k`. Bit tables
  are the author's ([doc BUILDINF.TXT]); bits beyond them are named where a
  drawing rule uses them.

All formulas are in real numbers. A renderer may round as it likes; the
collision side's exact integer versions are a separate spec.

## 1. Geometry

### 1.1 Sector outline

A sector's walls are `wall[wallptr .. wallptr+wallnum-1]`. Following
`point2` from a wall returns to it; each such cycle is a loop. One loop is
the outer boundary, the others are holes (inner sectors or solid columns).
[doc BUILDINF.TXT]

- The outer loop runs clockwise on the map (y down): walking A to B the
  sector's interior is on the **right**. Equivalently
  `sum(x_i*y_j - x_j*y_i)/2 > 0` over its walls (j = point2 of i). Holes
  run the other way (negative sum). [data] E1M1: 153 of 155 sectors have a
  positive outer sum, no hole has a positive sum; the other two sectors
  (35, 37) are degenerate three-wall sectors of area 0.
- Seen from inside the sector, A is on the left of a wall and B on the
  right. [static]

The floor and the ceiling are this polygon (outer loop minus holes) lifted
to the heights of 1.2.

The outline is the one in the world tables at the time of drawing, not the
one in the map file. The game moves wall points: Blood's swing doors rotate
their loops, and the loops are also holes of the sector around them. A floor
or ceiling built from the map file's points is wrong once they move.
[oracle e1m1-doors] E1M1 stores the funeral home's front doors (sectors 50
and 51, four walls each) open, lying along the walls of corridor 55 whose
holes they are. By tick 40 the game has swung them closed across the
doorway, at y 36608..36736. Pictures from inside 55 looking at the doors
(`doors-55-a/b/c`) show 55's floor whole up to the doors, with no gaps where
the open doors used to lie.

### 1.2 Floor and ceiling heights (slopes)

`ceilingz` and `floorz` are the heights along the sector's **first wall**
(`wall[wallptr]`). A surface is sloped only when bit 1 of its stat is set;
otherwise its height is the field everywhere and `heinum` is ignored.
[doc BUILDINF.TXT]

For a sloped surface, with first wall A0 -> B0, `d = B0 - A0`,
`len = |d|`:

```
dist(x, y) = ( d.x*(y - A0.y) - d.y*(x - A0.x) ) / len
z(x, y)    = z0 + heinum * dist(x, y) / 256
```

`z0` is `floorz` or `ceilingz`, `heinum` the matching `floorheinum` or
`ceilingheinum` (signed). `dist` is the perpendicular distance from the
first wall's line, positive on the interior side. `heinum = 4096` is 45
degrees: z changes by 16 per unit of `dist`. A first wall of length 0 gives
`z0`. [static] These are the values of the public `getzsofslope`,
`getflorzofslope`, `getceilzofslope`; the first wall is the hinge
([doc BUILD2.TXT] "to enable slope mode, you must also set bit 1";
`heinum`: "0-parallel to floor, 4096-45 degrees" [doc BUILDINF.TXT]).

Sign check [data]: over all 55 maps of the main archive, taking every
sloped floor that touches a flat neighbour floor at a point off the hinge,
the formula's height equals the neighbour's `floorz` (within 32) at 391
points; with the opposite sign it does at 39.

Worked example [data] E1M1 sector 1: `floorstat = 66` (sloped, aligned),
`floorz = -8192`, `floorheinum = -2048`, first wall 6 from (-9472, 29440)
to (-7168, 29440). `d = (2304, 0)`, so `dist = y - 29440`. At wall 8's
point (-7424, 29696): `dist = 256`, `z = -8192 - 2048*256/256 = -10240`.
Sectors 2 and 3 (same `floorz` and `floorheinum`, hinges on the other
sides of the same square) give -10240 at the points they share with
sector 1.

### 1.3 Faces

- A floor is visible only from above it (viewer z < floor z at the
  viewer's x, y), a ceiling only from below. [static]
- A wall is visible only from its own sector's side (from the right of
  A -> B). Each side of a two-sided wall is a separate wall record
  (`nextwall`) with its own textures. [static]

### 1.4 Wall parts

For wall W of sector S, with end points A and B, write for each end e:

```
C(e)  = ceiling z of S at e        F(e)  = floor z of S at e
NC(e) = ceiling z of N at e        NF(e) = floor z of N at e      (N = sector[nextsector])
```

All four are linear along the wall. Smaller z is higher.

**One-sided wall** (`nextsector < 0`): one quad from C to F at both ends.
[static]

**Two-sided wall** (`nextsector >= 0`): up to three parts.

| Part | Exists where | Spans (top .. bottom) | Not drawn when |
|---|---|---|---|
| upper | `NC > C` | `C .. min(NC, F)` | both S's and N's ceiling are parallaxed (stat bit 0) |
| lower | `NF < F` | `max(NF, C) .. F` | both S's and N's floor are parallaxed |
| opening | `max(C, NC) < min(F, NF)` | `max(C, NC) .. min(F, NF)` | - |

[static] "Exists where" is per point of the wall: when the comparison
holds at one end only (slopes cross), the part is the triangle up to the
crossing point `t* = g(A) / (g(A) - g(B))` with `g = NC - C` (upper) or
`g = F - NF` (lower), `t` running 0 at A to 1 at B. The `min`/`max`
clamps keep a part inside S's own height range when N's ceiling is below
S's floor or N's floor above S's ceiling.

What fills the opening depends on `cstat`:

| `cstat` bits 4, 5 | Opening |
|---|---|
| neither | empty: N is seen through it |
| bit 4 (masking wall), bit 5 clear | masked wall (section 7): `overpicnum` with holes, N seen through the holes |
| bit 5 (1-way wall), with or without bit 4 | opaque wall of `overpicnum`; N is **not** seen through this wall |

[static] The upper and lower parts of a 1-way or masked wall are drawn
like those of any two-sided wall.

Counts [data] E1M1 (1498 walls): 742 one-sided, 756 two-sided; of the
two-sided 91 have an upper part, 258 a lower part (6 with the swap bit of
2.3), 34 are masked (6 of them translucent), 3 are 1-way; 20 upper parts
are suppressed by the both-parallax rule. All 55 maps: 57,095 one-sided,
67,399 two-sided, 12,697 upper, 18,524 lower, 656 masked, 35 1-way, 330
suppressed upper parts.

Worked examples [data] E1M1 (z values; x, y are the wall ends):

| Wall | Sector S | N | Part | Top z | Bottom z | Why |
|---|---|---|---|---|---|---|
| 3: (-3840, 32256) -> (-4352, 32256) | 0: ceilingz -40960, floorz -9216 | none | whole | -40960 | -9216 | one-sided |
| 4: (-4352, 32256) -> (-5376, 32256) | 0 | 144: ceilingz -8192, floorz 0 | upper | -40960 | -9216 | `NC = -8192 > C`; clamped to `F = -9216` because N's ceiling is below S's floor; no opening, no lower part (`NF = 0 > F`) |
| 9: (-9344, 29696) -> (-9472, 29696) | 1: sloped floor, -10240 at both ends | 27: floorz -11264 | lower | -11264 | -10240 | `NF < F` |
| 563: (9728, 36864) -> (11776, 36864) | 65: ceilingz -8192, floorz 28672 | 55: ceilingz -6144, floorz 26624 | upper | -8192 | -6144 | |
| 563 | | | lower | 26624 | 28672 | |
| 69: (22016, 52160) -> (17984, 52160) | 11: ceilingz -45056, ceilingstat 3 | 10: ceilingz -12288, ceilingstat 3 | upper | - | - | not drawn: both ceilings parallaxed |

## 2. Wall texturing

### 2.1 The mapping

Every wall part is textured by the same two formulas. For a point of the
part at fraction `t` along the wall (0 at A, 1 at B) and height `z`:

```
u = xpan + 8*xrepeat * (xflip ? 1 - t : t)
v = ysign * ( (z - zref) * yrepeat / 2048  +  ypan * P(tilesizy) / 256 )
```

- `xrepeat`, `yrepeat`: always the fields of W itself (unsigned bytes).
- `xflip`: bit 3 of W's own `cstat`.
- `xpan`, `ypan`, `ysign` (-1 when bit 8, y-flip, is set, else +1), the
  tile, `shade` and `pal`: taken from the **source wall** of the part
  (table in 2.2), which is W except for a swapped lower part.
- `zref`: the reference height of the part (2.2). It is always a sector's
  `ceilingz` or `floorz` **field**, never a sloped height: the texture
  does not shear on sloped sectors.

[static]

Consequences:

- The texture is stretched to the wall: `8*xrepeat` texels cover the
  whole length whatever it is. One texel is `len/(8*xrepeat)` units wide
  and `2048/yrepeat` z units (`128/yrepeat` xy units) tall. `yrepeat = 8`
  with a wall length of `128*xrepeat` gives square texels of 16 units.
  [static]
- `xpan` is in texels (0..255). `ypan` is in 1/256 of the tile period
  `P(tilesizy)`, not of the tile height. [static]
- With x-flip the panning is added after the mirror: at A the column is
  `xpan + 8*xrepeat`, at B it is `xpan`. The original's integer column at
  A is `xpan + 8*xrepeat - 1`. [static]
- With y-flip the panning is negated together with the height term.
  [static]
- `u` and `v` are not limited to the tile; they wrap (2.4).
- `xrepeat = 0` gives one column for the whole wall, `yrepeat = 0` one
  row. [static]

### 2.2 Tile, source wall and reference height per part

| Part | Tile | Source wall (pans, y-flip, shade, pal) | `zref` when source `cstat` bit 2 clear | `zref` when bit 2 set |
|---|---|---|---|---|
| one-sided | `picnum` | W | S `ceilingz` | S `floorz` |
| upper | `picnum` | W | N `ceilingz` | S `ceilingz` |
| lower | source's `picnum` | W, or `wall[W.nextwall]` when W's `cstat` bit 1 is set | N `floorz` | S `ceilingz` |
| masked (opening) | `overpicnum` | W | `max(S ceilingz, N ceilingz)` (the lower ceiling) | `min(S floorz, N floorz)` (the higher floor) |
| 1-way (opening) | `overpicnum` | W | N `ceilingz` | S `ceilingz` |

[static] Bit 2 is "align picture on bottom (for doors)" and bit 1 "bottoms
of invisible walls swapped" in the author's table [doc BUILDINF.TXT]. Read
the table as: with bit 2 clear a one-sided wall and a lower part start the
tile's row 0 at their top edge, and an upper part ends at row 0 on its
bottom edge (it hangs from the neighbour's ceiling, so a door lintel keeps
its texture when the door moves). With bit 2 set, upper and lower part
both count rows from S's ceiling, so they form one continuous picture
across the opening, and a one-sided wall counts from its floor.

### 2.3 The swap bit

When bit 1 of W's `cstat` is set, the lower part takes from the wall on
the other side (`wall[W.nextwall]`): `picnum`, `shade`, `pal`, `xpanning`,
`ypanning`, and the `cstat` bits 2 (alignment) and 8 (y-flip). It keeps
from W: the geometry, `xrepeat`, `yrepeat` and bit 3 (x-flip). The upper
part is unaffected. [static] This lets one wall record carry two
different textures above and below an opening.

### 2.4 Repetition and tile sizes that are not powers of two

- Horizontally the tile repeats with its true width: column
  `floor(u) mod tilesizx`, for any width. [static]
- Vertically the tile repeats with period `P(tilesizy)`: row
  `floor(v) mod P`. For a power-of-two height that is the tile itself.
  For other heights rows `tilesizy .. P-1` of each period are not part of
  the picture; the original showed neighbouring memory there (the start
  of the next column). [static] They need not be reproduced; map authors
  kept them out of sight.
- How much it matters [data]: over all 55 maps 136 wall parts use a tile
  whose height is not a power of two; 20 of them reach rows beyond
  `tilesizy` (14 upper, 5 lower, 1 one-sided). E1M1 has 28 such parts,
  all masked walls of tile 330 (32x144, P = 256) showing rows 0..127 only.
  96 wall uses have a tile width that is not a power of two (11 tiles).
  No wall tile is taller than 512.
- [n64] RDP wrapping needs power-of-two sizes. Width: a cooked image of
  width W' for a tile of width W uses `u' = u*W'/W` and wraps at W'.
  Height: pad the image to P rows (the rows `tilesizy .. P-1` are free
  to choose) and use v unchanged. Stretching the tile's rows over P
  would change what a wall shows, because a period of P rows holds only
  `tilesizy` rows of picture.

### 2.5 Worked examples

All [data] E1M1; `u`, `v` from the formulas, then reduced modulo the tile
width and period.

One-sided, wall 3: `cstat 0`, `picnum 110` (128x128), `xrepeat 4`,
`yrepeat 8`, `xpanning 96`, `ypanning 0`; length 512; S = sector 0.
`zref = ceilingz = -40960`.

| Corner | x, y, z | u | v |
|---|---|---|---|
| A top | -3840, 32256, -40960 | 96 | 0 |
| B top | -4352, 32256, -40960 | 96 + 32 = 128 | 0 |
| B bottom | -4352, 32256, -9216 | 128 | (31744*8)/2048 = 124 |
| A bottom | -3840, 32256, -9216 | 96 | 124 |

32 texels over 512 units: 16 units per texel, as vertically
(2048/8 = 256 z units = 16 units).

Upper part, wall 4: `cstat 0`, `picnum 110`, `xrepeat 8`, `yrepeat 8`,
pans 0; N = sector 144 with `ceilingz -8192`. `zref = -8192`. Top
(z = -40960): `v = (-40960 + 8192)*8/2048 = -128`; bottom (z = -9216):
`v = -4`. Modulo 128 the part shows rows 0..123 from its top, and row 124
would lie at the neighbour's ceiling height. `u` runs 0 to 64.

Lower part, wall 9: `picnum 110`, `xrepeat 1`, `yrepeat 8`; N = sector 27
with `floorz -11264`. `zref = -11264`: `v = 0` at the top (z = -11264),
`v = 1024*8/2048 = 4` at the bottom (z = -10240); `u` 0 to 8.

Swapped lower part, wall 563: `cstat 6` (bits 1, 2), `picnum 90` (64x64),
`shade 24`, `xrepeat 16`, `yrepeat 8`, `xpanning 56`; `nextwall = 415`
with `cstat 0`, `picnum 421` (128x128), `shade 35`, pans 0.

- Upper part: W's own `picnum 90`, `shade 24`, bit 2 set so
  `zref = S ceilingz = -8192`: `v = 0` at z = -8192, `v = 8` at
  z = -6144; `u` from 56 to 56 + 128 = 184.
- Lower part: wall 415's `picnum 421`, `shade 35`, `xpan = 0`,
  `ypan = 0`, and wall 415's bit 2 (clear), so `zref = N floorz = 26624`:
  `v = 0` at z = 26624, `v = 2048*8/2048 = 8` at z = 28672 with W's
  `yrepeat`; `u` from 0 to `8*16 = 128` with W's `xrepeat`.

Bottom-aligned one-sided, wall 278: `cstat 4`, `picnum 109` (128x128),
`xrepeat 4`, `yrepeat 8`, `xpanning 48`, `ypanning 160`; sector 39 with
`ceilingz -43008`, `floorz 10240`. `zref = floorz = 10240`. At the floor
`v = 160*128/256 = 80`; at the ceiling
`v = (-43008 - 10240)*8/2048 + 80 = -128`, row 0 modulo 128.

X-flipped masked, wall 71: `cstat 25` (bits 0, 3, 4), `overpicnum 330`
(32x144, P = 256), `xrepeat 35`, `yrepeat 8`, pans 0; S = sector 11 and
N = sector 90 both have `ceilingz -45056`, `floorz -12288`.
`zref = max ceilingz = -45056`. `u = 280` at A (18944, 49664), `u = 0` at
B (20992, 45568); `v = 0` at z = -45056 and `32768*8/2048 = 128` at
z = -12288.

Bottom-aligned masked, wall 180: `cstat 733` (bits 0, 2, 3, 4, 6, 7, 9),
`overpicnum 263` (32x32), `xrepeat 8`, `yrepeat 8`, `xpanning 112`;
S = sector 22 (`ceilingz -40960`, `floorz -20480`), N = sector 90
(`floorz -12288`, ceiling above S's). Opening -40960 .. -20480;
`zref = min floorz = -20480`: `v = 0` at the bottom, `v = -80` at the top;
`u = 112 + 64 = 176` at A, 112 at B.

1-way, wall 664: `cstat 36` (bits 2, 5), `overpicnum 2342` (128x128),
`xrepeat 15`, `yrepeat 10`, `ypanning 120`; S = sector 81 (`ceilingz
-34816`, `floorz -20480`), N = sector 88 (`ceilingz -36864`, same floor).
No upper or lower part; the opening is S's whole height. Bit 2 set:
`zref = S ceilingz = -34816`. `v = 120*128/256 = 60` at the top,
`14336*10/2048 + 60 = 130` at the bottom; `u` 0 to 120.
(Wall 664's tile 2342 is rewritten by the game while it runs, section
8.4; the coordinates above are right, the ART pixels are not what is
seen.)

### 2.6 What the oracle confirmed

Method (section 12): for posed oracle pictures of E1M1 a predictor
written from this document names, per pixel, the surface, tile and
texel; a pixel agrees when some shade row of the surface's lookup table
maps that texel to the picture's colour. Counts below use only pixels
whose four neighbours predict the same texel, so texel-edge rounding
plays no part. [oracle vr-e1m1]

| Part | Pixels | Agree | Walls |
|---|---:|---:|---|
| one-sided, `cstat` 0 | 691,909 | 0.9507 | 38 walls with 2,000 pixels or more; every miss inspected is a sprite in front (below) |
| upper, bit 2 clear | 101,773 | 1.0000 | wall 4 |
| lower, bit 2 clear | 1,064,975 | 0.9999 | 18 walls with 2,000 pixels or more |
| lower, bit 2 set | 4,352 | 0.714 | wall 1070; the misses are one foreground object, the uncovered wall agrees |
| 1-way, bit 2 set | 1,552 | 1.0000 | wall 1021 |
| 1-way, bit 2 set, `ypanning` 120 and 168, `yrepeat` 10 and 12, fire tile | 89,916 | 1.0000 | walls 664 and 760, against the generated tile of 8.4 |

Misses inspected by eye: wall 88 (a gravestone drawn in front), wall
1438 (a wooden post), wall 1070 (a near object); walls 1422 and 1439
have a wall-aligned sprite 4 units in front of them in the tables.
Walls 86, 87, 89, 90, 1440, 79 and 5 also miss in part and were not
inspected. No miss has the form of a shifted or scaled texture.

Not confirmed by any picture, still `[static]`: x-flip, y-flip, the
swap bit, bottom alignment of one-sided and upper parts, the masked
rows of 2.2 on unambiguous texels (masked walls agree on 0.89 of 32,024
pixels at 320x200 without the neighbour filter), the 1-way row with
bit 2 clear (no such wall in E1M1), non-power-of-two repetition.

## 3. Floor and ceiling texturing

### 3.1 The mapping

The texture is laid on the map plane and projected straight down (or
up) onto the surface. For a point `(x, y)` of the sector:

1. Base coordinates `(a, b)`:
   - stat bit 6 clear: `a = x`, `b = -y` (world origin is texel (0, 0)).
   - stat bit 6 set ("align texture to first wall"): with the first
     wall A0 -> B0 and unit vector `e = (B0 - A0)/len`,
     `a = (x - A0.x)*e.x + (y - A0.y)*e.y` (distance along the wall),
     `b = (y - A0.y)*e.x - (x - A0.x)*e.y` (the `dist` of 1.2:
     distance from the wall's line, positive into the sector).
     If the surface is also sloped (bit 1), `b` is multiplied by
     `sqrt(1 + (heinum/4096)^2)`, which makes `b` the distance measured
     along the sloped surface, so texels stay square on the slope.
2. Scale: `u = a/16`, `v = b/16`; with stat bit 3 ("double
   smooshiness") `u = a/8`, `v = b/8`.
3. Bit 2 (swap x and y): exchange `u` and `v`.
4. Bit 4 (x-flip): `u = -u`. Bit 5 (y-flip): `v = -v`.
5. Panning, added last:
   `u += xpanning * 2^L2(tilesizx) / 256`,
   `v += ypanning * 2^L2(tilesizy) / 256`.

[static] for the form; bit names [doc BUILDINF.TXT]. The same formulas
serve floors and ceilings (a ceiling seen from below is therefore the
mirror image of the same texture on a floor).

Consequences:

- One texel is 16 world units (8 with bit 3), whatever the tile size.
- A sloped surface that is not aligned keeps the flat mapping: the
  texture is stretched along the slope by `sqrt(1 + (heinum/4096)^2)`.
- Texture motion in the game is done by changing the panning fields.

### 3.2 Repetition and tile sizes

The tile repeats with period `2^L2(tilesizx)` by `2^L2(tilesizy)`: both
sizes are taken as powers of two ("ceilings and floors - both
dimensions must be a power of 2" [doc BUILD.TXT]). For another size the
original's picture is corrupt (it addresses the column-major data with
a power-of-two column stride) and need not be reproduced. [static]
[data] Over all 55 maps 7 non-parallax floor or ceiling uses have such
a tile: tile 2500 (64x400) five times, 356 (52x80) and 403 (43x20) once
each.

Stat bits 7 and 8 (beyond the author's table) are used by the reference
implementation: bit 7 = texel 255 is transparent (masked floor), bit 8
= translucent, bits 7 and 8 together = the other translucency level.
[static] [data] 77 floors and 15 ceilings, all in one map, have bit 7;
none has bit 8. They belong to room-over-room (section 10).

### 3.3 Worked examples

All [data] E1M1, values of `u`, `v` before wrapping:

| Sector, surface | stat | Tile | Point (x, y) | z | u | v |
|---|---|---|---|---|---|---|
| 79 floor, `xpanning 143` | 0 | 376 (32x32) | (17152, 33280) | -20480 | 1072 + 143*32/256 = 1089.875 | -2080 |
| 4 floor (swap) | 4 | 273 (128x128) | (-2304, 39424) | -12288 | -39424/16 = -2464 | -2304/16 = -144 |
| 0 floor (aligned), first wall (-5888, 32256) -> (-5888, 31232) | 64 | 346 (64x128) | (-5888, 31232) | -9216 | 1024/16 = 64 | 0 |
| 0 floor | 64 | 346 | (-3840, 31232) | -9216 | 64 | 2048/16 = 128 |
| 1 floor (aligned, sloped), `heinum -2048`, first wall (-9472, 29440) -> (-7168, 29440) | 66 | 273 | (-7424, 29696) | -10240 | 2048/16 = 128 | 256*sqrt(1.25)/16 = 17.889 |
| 24 ceiling (sloped, not aligned), `heinum 1280` | 2 | 253 (128x128) | (9984, 37376) | -8704 | 624 | -2336 |
| 99 floor (aligned, y-flip), `xpanning 160`, first wall (9472, 22528) -> (9472, 21504) | 98 | 42 (128x128) | (12032, 21504) | 14336 | 64 + 80 = 144 | -(2560/16) = -160 |
| 127 floor (aligned, both flips), first wall (20608, 22272) -> (20608, 19712) | 112 | 620 (128x8) | (20736, 19712) | -4096 | -160 | -8 |

### 3.4 What the oracle confirmed

Same method as 2.6, pixels inside unambiguous texels, 13 pictures at
1280x800 with the camera low and looking down. [oracle vr-e1m1]

| Class | Sectors | Pixels | Agree |
|---|---|---:|---:|
| plain (stat 0), one with `xpanning` | 79, 150, 59, 8 | 1,482,055 | 1.0000 |
| sloped, not aligned (stat 2) | 7, 3, 119 | 543,900 | 0.9999 |
| aligned (stat 64) | 27, 0 | 1,168,277 | 1.0000 |
| aligned and sloped (stat 66) | 13, 1, 116 | 1,985,030 | 0.9977 |

Sector 116 alone is at 0.995; the cause of that residue is unknown.
Not confirmed, `[static]`: the swap bit on unambiguous texels (floors
with it agree on 0.84 to 0.92 of pixels at 320x200 without the
neighbour filter, like other floors there), both flip bits, bit 3,
`ypanning`, ceilings on unambiguous texels (flat ceilings agree on
0.99 of 90,254 pixels at 320x200), sloped ceilings.

[n64] `u`, `v` reach thousands of texels; subtract a multiple of the
period per polygon before converting to the RDP's range.

## 4. Parallax skies

### 4.1 Which surfaces

A ceiling or floor with stat bit 0 set is "parallaxed": it is not a
surface in the world. In the part of the picture where it would be,
the sky picture is shown; the sky does not move when the viewer moves,
only when it turns or looks up or down. [doc BUILDINF.TXT]

What that means for geometry:

- Walls of a sector with a parallaxed ceiling still end at the sector's
  `ceilingz`; above them is sky. [static]
- Between two sectors that both have a parallaxed ceiling no upper
  part is drawn (1.4) and the view is not narrowed there: whatever of
  the far sector lies in that direction is seen, and above it the far
  sector's sky. A far wall taller than the near sector's `ceilingz` is
  therefore seen at its full height. Likewise for floors. [static]
- Everywhere else a parallaxed ceiling hides what is behind it, like
  a solid ceiling: in the original the sky was painted over the screen
  area of the ceiling and nothing later could draw there, except
  through the walls of the previous rule. [static]
- [data] 10,784 two-sided walls of the 55 maps lie between two
  parallaxed ceilings; at 640 of them (23 maps) the two `ceilingz`
  differ, at 320 of those the far ceiling is the lower one. E1M1: 236,
  24 and 12.
- Recipe: draw the sky picture first as a background without depth,
  draw nothing for parallaxed surfaces and for the suppressed steps,
  and rely on the sector flood for what is reachable. The remaining
  difference from the original is that geometry reached through
  another opening can show above a sky sector's wall top, where the
  original showed sky; if a picture shows that, give the offending
  parallaxed ceiling a depth-only polygon at `ceilingz`. [n64]

### 4.2 The sky picture

Inputs: the surface's `picnum` (base tile T), `pal`, `shade`,
`xpanning`, `ypanning`; and four per-map values: `pskybits`,
`pskyoff[0 .. 2^pskybits - 1]`, `parallaxtype`, and the horizon scale
(`parallaxyscale`, 65536 = 1). [doc BUILD.TXT] "pskyoff is an array of
offsets of each tile from the picnum of the parallaxing sky; pskybits
is the log (base 2) of the number of tiles".

The sky is a strip of `2^pskybits` tiles side by side, each
`W = 2^L2(tilesizx)` texels wide, that wraps once per full turn:
`N = W * 2^pskybits` texels per 2048 angle units.

For a view direction with world angle `theta` (the view angle plus the
pixel's own angle from the view axis):

```
X    = theta * N / 2048            (taken modulo N)
k    = floor(X / W)                tile = T + pskyoff[k]
u    = X - k*W + xpanning          (xpanning in texels, wraps in the tile)
```

Turning right (angle growing) moves to higher `X`. [static]

Vertically, for a pixel `r` rows below the horizon row of the view
(section 9; negative above), on the original 320x200 screen:

```
v = tilesizy/2 (integer division) + yoffs + ypanning * P(tilesizy)/256 + r * c
```

- `c = 1` for `parallaxtype` 0 and 1; `c = cos(phi)` for type 2, `phi`
  being the pixel's horizontal angle from the view axis.
- The pixel's own angle used for `theta` is `atan` of its sideways
  offset over the focal length for types 1 and 2; for type 0 it is
  linear in the screen column (256 angle units at the screen edge).

[static] In world terms type 2 is a vertical cylinder around the
viewer: `v = v0 - 128*tan(elevation)`, 128 texels per unit of slope
(the same 128 as in section 9), and the picture shears with the view
when looking up or down, as the world does. Types 0 and 1 are the same
along the view axis and differ toward the screen edges.

Rows outside `0 .. tilesizy-1` are not part of the picture (the
original repeats with period `P(tilesizy)` and shows other memory in
the padding); clamp to the first and last row. [static]

The sky is drawn at its `shade` with a small constant added (2 levels
at the view axis with the default sky visibility of 512) and no
distance term. [static] The oracle cannot tell 0 from 2 here: rows
0..2 of the lookup are nearly the same for these tiles.

### 4.3 Blood's values

- `pskybits`, `pskyoff[]` and `parallaxtype` come from each map's
  header; the horizon scale is 65536 and `yoffs` 0. [static]
- [data] Of the 55 maps 49 have `pskybits = 4`, one (E2M7) has 3, five
  have 0 (BB4, DM3, E3M7, E4M7, E6M9); `pskyoff[k] = k` in all;
  `parallaxtype` is 2 in 31 maps and 0 in 24, never 1.
- [data] Three sky tile groups are used, each of 16 tiles of 64x400:
  base tiles 2500 (1,196 surfaces), 3491 (418), 3678 (364); 8 of the
  1,978 are floors. So
  `N = 1024` texels per turn (one tile per 128 angle units = 22.5
  degrees), `tilesizy/2 = 200`, `P = 512`.

Worked example [data] E1M1 sector 6 ceiling: `picnum 3678`, `shade 0`,
`pal 0`, `xpanning 0`, `ypanning 8`; `pskybits 4`, `parallaxtype 2`.
Horizon row of the sky: `200 + 8*512/256 = 216`. Looking along angle
577: `X = 577*1024/2048 = 288.5`, `k = 4`, tile `3678 + 4 = 3682`,
column 32.5. A direction 26.57 degrees above the horizon on the view
axis (`tan = 0.5`) shows row `216 - 64 = 152`.

Oracle [oracle vr-e1m1]: with these formulas sky pixels agree on 0.885
of 142,510 pixels (0.97 of 14,400 in the best picture) and the
suppressed steps between two skies on 0.80 of 51,698, at 320x200 without the
neighbour filter; type 2 only. Types 0 and 1 are untested.

## 5. Shade, visibility, lookups

### 5.1 Lookup tables

A drawn pixel is `lookup[pal][level][texel]`: `pal` selects one of the
game's lookup tables, `level` is a shade level `0 .. numshades-1`, the
result is an index into the 256-colour palette. [doc BUILDINF.TXT]
A `pal` with no table behaves as 0. [static]

Blood [data]: `numshades = 64`; 15 tables of 64x256 bytes, numbers 0 to
14, resources `NORMAL SATURATE BEAST TOMMY SPIDER3 GRAY GRAYISH SPIDER1
SPIDER2 FLAME COLD P1 P2 P3 P4` of type PLU; the palette is 256 RGB
triples with 8-bit components (`BLOOD.PAL`, maximum 255).

| Fact about the tables | Tag |
|---|---|
| Table 0 row 0 is the identity (256 of 256); row 63 is all black | [data] |
| Table 0 darkens linearly: mean luminance ratio of row s is `1 - s/64` within 0.025 for every s | [data] |
| Table 1 fades to **white** with the level (mean colour 232, 232, 232 at row 63): a fog-like table | [data] |
| Tables 5, 6, 12, 13 end in black; 2, 3, 4, 7, 8, 9, 10, 11, 14 end in a dark colour (mean colour of row 63 between 6.6 and 14.9 per component) | [data] |
| Tables other than 0 also recolour at row 0 (identity entries: 232, 12, 224, 208, 33, 65, 190, 196, 32, 9, 216, 224, 240, 216 for tables 1 to 14) | [data] |
| Use over the 55 maps: `pal` 0 on 94.9% of walls; sectors use 0, 2 to 12; sprites 0, 2 to 14; no map surface uses `pal` 1 | [data] |

### 5.2 The shade level of a pixel

```
level = clamp( shade + floor( depth * V / 524288 ), 0, numshades - 1 )
```

- `shade`: the surface's own field (wall or source wall, floor,
  ceiling, sprite), signed; values far below 0 occur and clamp.
- `depth`: the distance of the point from the viewer **along the view
  axis** (not the straight-line distance), in world units.
- `V`: the visibility. `V = G`, the global value the game sets for the
  frame, when the sector's `visibility` is 0; otherwise
  `V = (G * ((visibility + 16) mod 256)) / 16`. The sector is the one
  the surface belongs to, for a sprite its `sectnum`.

So the picture darkens by one level every `524288 / V` units of depth.
The sector field acts as a signed adjustment around 16: 240 gives
`V = 0` (no darkening with distance), 16 doubles it.

Status:

- The law with `visibility = 0`, G = 800: [oracle vr-e1m1]. On 426,350
  pixels inside unambiguous texels (four 1280x800 pictures, floors,
  a ceiling, one-sided, upper and lower wall parts) the level given by
  the formula agrees on 0.9945; scaling the depth term by 0.95 or 1.05
  gives 0.983, by 0.9 or 1.1 0.972. On seven surfaces the level was
  seen to step within 0.02 level (13 units) of the depths `2*655.36`
  and `3*655.36`, with `floor` rounding. One wall (567, 4,638 pixels)
  agrees on 0.69 only, for a reason not found.
- The sector `visibility` factor, the clamps, sprites, sloped surfaces
  and levels beyond 5: [static]. [data] No E1M1 sector has a non-zero
  `visibility`; over all maps 978 of 15,381 sectors do (values 1 to
  45 and 249, 251, 252).
- The clamp at level 0: [oracle vr-e1m1] walls 664 and 760 (`shade`
  -124, and -128 eight ticks later) show their tile at row 0 on all
  89,916 unambiguous pixels.
- Sprites: a face sprite takes one depth, that of its position, for
  the whole picture; wall and floor sprites vary with depth like
  walls and floors. [static]
- Shade fields are changed by the game from frame to frame (Blood's
  sector lighting is applied just before drawing and removed after:
  `blood-view.md`), so the renderer reads them every frame.

Worked example [data]: E1M1's header gives G = 800, so one level per
655.36 units. Wall 3 (`shade 28`) seen at depth 2048: `floor(2048 *
800 / 524288) = 3`, level 31, brightness `1 - 31/64 = 0.52`. At depth
16384: offset 25, level 53. Black (level 63) is reached by a
`shade 0` surface at depth 41,288.

### 5.3 Translucency

Two levels, from the game's 256x256 blend table (Blood: `TRANS.TLU`):

| Bits | Result | Tag |
|---|---|---|
| translucent bit only (sprite `cstat` bit 1, wall bit 7) | about 1/3 of the surface's colour + 2/3 of what is behind | see below |
| with the reversing bit as well (bit 9) | about 2/3 surface + 1/3 behind | see below |

[data] A least-squares fit of `TRANS.TLU` gives
`table[a*256 + b] = 0.656*colour(a) + 0.344*colour(b)` (mean residue
7 of 255 per channel: the table is quantised to the palette).
[static] The plain level indexes it with a = the pixel behind, the
reversed level with a = the surface's pixel; this is the opposite of
other Build games, where the plain level is the more opaque one. The
surface's pixel is shaded first, then blended.

### 5.4 Recipe for the RDP

[n64] The RDP cannot index a lookup per pixel, so:

1. Palette: per `pal` used with a tile, a TLUT
   `colour(lookup[pal][0][i])`; `pal` swaps become palettes, not
   images. Index 255 gets alpha 0 where the surface is masked.
2. Brightness: with `B(level) = 1 - level/64` and the level of 5.2
   computed at each vertex from its view-axis depth, set the vertex
   colour to `B` (grey) and modulate the texture. This is exact at the
   vertices for tables that fade to black. Because the level is
   linear in depth, long walls and floors need vertices where the
   level would clamp (at depth `(63 - shade) * 524288 / V`, and at
   depth `-shade * 524288 / V` for negative shades) or the
   interpolation overshoots.
3. Tables that end in a colour E other than black (table 1, and the
   dark ends of 2, 3, 4, 7 to 11, 14): the result is
   `E + (texture - E) * B`, a blend toward E. Use fog with colour E
   and fog factor `1 - B` at the vertex, leaving the vertex colour
   white, or approximate E by black for the dark ones (error at most
   15 of 255).
4. Fog alone cannot replace step 2: fog multiplies an already shaded
   surface, `(1 - shade/64) * (1 - f)`, while the original subtracts,
   `1 - shade/64 - f`; a dark surface would stay visible too far.
5. Translucency: blender with alpha 1/3 or 2/3, after the opaque pass
   (section 7).

## 6. Sprites

### 6.1 What is drawn

Each frame the engine collects the sprites of the sectors it draws into
a temporary list; the game may edit that list (change tile, shade,
`pal`, position, size, flags; add entries) before it is drawn
(`blood-view.md` section 2). The rules below apply to the entries as
edited. [static]

A sprite is not collected when [static]:

- `cstat` bit 15 (invisible) is set, or `xrepeat` or `yrepeat` is 0;
- it is a face sprite behind the viewer (its position is not in front
  of the plane through the viewer perpendicular to the view axis);
- it is a one-sided wall sprite seen from behind (6.4).

A sprite whose tile is empty is not drawn. [static]

`cstat` bits [doc BUILDINF.TXT]: 1 translucent, 2 x-flip, 3 y-flip,
4 and 5 the kind (0 face, 1 wall, 2 floor), 6 one-sided, 7 "real
centred" (else the position is at the foot), 9 translucence
reversed, 15 invisible. Bits 0 and 8 are for collision. [data] Kind 3
(both bits) does not occur in the 55 maps; bits 13 and 14 occur and
are the game's.
[data] In the map files bit 7 is set on 27,390 of 27,391 sprites:
Blood's sprites are all centred.

### 6.2 Size, offsets, vertical extent

With tile size `sx` by `sy`, the tile's own offsets `(tx, ty)` (the
signed bytes in `picanm`, section 8) and the sprite's `xoffset`,
`yoffset`:

```
xo = tx + xoffset          yo = ty + yoffset
texel height = 4 * yrepeat z units  (= yrepeat/4 world units)
texel width  = xrepeat/4 world units for wall and floor sprites
             = xrepeat/5 world units for face sprites
```

[static] for the form. The face sprite's narrower texel keeps the
art's proportions on the original 320x200 screen, whose pixels were
taller than wide (section 9).

Vertical extent of face and wall sprites (z grows down):

```
bottom = z - yo * 4*yrepeat
if cstat bit 7:  bottom += sy * 2*yrepeat  (+ 2*yrepeat more when sy is odd)
top    = bottom - sy * 4*yrepeat
```

so `yo` raises the picture by `yo` texels, and a centred sprite has its
position `floor(sy/2)` texels above the bottom when `yo = 0`. For a
wall sprite with y-flip, `yo` is negated first; for a face sprite it
is not. [static]

Row 0 of the tile is at `top`; with y-flip row 0 is at the bottom.
Sprites never repeat their tile. Texel 255 is transparent. [static]

### 6.3 Face sprites (kind 0)

A rectangle through the sprite's position, perpendicular to the view
axis (not to the line of sight), upright. With `right` the viewer's
screen-right direction and `w = xrepeat/5`:

```
left edge  = position - right * (floor(sx/2) + xo) * w     (x-flip: xo negated)
right edge = left edge + right * sx * w
```

Column 0 of the tile is at the left edge; with x-flip the picture is
mirrored inside the same rectangle. Bit 6 has no effect. [static]

A face sprite is cut off at its sector's `ceilingz` and `floorz`
(the fields, at the sprite's depth) when that surface is neither
parallaxed nor sloped; a depth buffer does the same wherever the
floor or ceiling is drawn. [static]

Worked example [data] E1M1 map sprite 2: `cstat 385` (bits 0, 7, 8),
`picnum 678` (51x62, tile offsets 0, 31), `xrepeat = yrepeat = 64`,
position (18944, 41472, 28416). `w = 12.8`: left edge
`25 * 12.8 = 320` units left of the position, right edge 332.8 units
right of it (width 652.8). `bottom = 28416 - 31*256 + 62*128 = 28416`
(the feet are at the position because the tile offset is half the
height), `top = 28416 - 62*256 = 12544`.
Map sprite 0: `cstat 128`, `picnum 2331` (9x13, tile offsets 0, -6),
repeats 64: left edge 51.2 left, right edge 64.0 right;
`bottom = -8192 + 6*256 + 13*128 + 128 = -4864`, `top = -8192`.

### 6.4 Wall sprites (kind 1)

An upright rectangle fixed in the world. With `F = (cos ang, sin ang)`
the direction the sprite faces, `R = (sin ang, -cos ang)` and
`w = xrepeat/4`:

```
end 0 = position - R * (floor(sx/2) + xo) * w       (x-flip: xo negated)
end 1 = end 0 + R * sx * w
```

Column 0 of the tile is at end 0, top and bottom as in 6.2. Seen from
the side F points to, end 0 is on the left and the picture reads
normally; from the other side it appears mirrored. With x-flip the
picture is mirrored between the same two ends. With bit 6 the sprite
is seen only from the side F points to
(`(viewer - position) . F > 0`). [static]

The original cuts a wall sprite off at its sector's `ceilingz` and
`floorz` fields when that surface is not parallaxed. [static]

Worked example [data] E1M1 map sprite 110: `cstat 208` (bits 4, 6, 7),
`picnum 651` (32x128), repeats 64, `ang 1536`, position
(21248, 24060, -10240). `F = (0, -1)`, `R = (-1, 0)`, `w = 16`:
end 0 = (21504, 24060), end 1 = (20992, 24060);
`bottom = -10240 + 128*128 = 6144`, `top = 6144 - 128*256 = -26624`;
visible only from y < 24060.
Map sprite 69: `cstat 146`, `picnum 1067` (64x128, tile offsets 0,
-64), `xoffset 1`, `yoffset 1`, `xrepeat 64`, `yrepeat 76`, `ang 512`,
position (-1249, 37380, -40960): `R = (1, 0)`, end 0 at
x = -1249 - 33*16 = -1777, end 1 at -753; `yo = -63`,
`bottom = -40960 + 63*304 + 128*152 = -2352`, `top = -41264`.

### 6.5 Floor sprites (kind 2)

A horizontal rectangle at height `z` (bit 7 and the vertical rules of
6.2 do not apply). With F and R as in 6.4 and, after negating `xo` for
x-flip and `yo` for y-flip:

```
p1 = ( (floor(sx/2) + xo) * xrepeat/4 ,  (floor(sy/2) + yo) * yrepeat/4 )
p0 = ( (ceil(sx/2)  - xo) * xrepeat/4 ,  (ceil(sy/2)  - yo) * yrepeat/4 )

corner 0 = position + F*p1.y + R*p1.x      texel (0, 0)
corner 1 = position + F*p1.y - R*p0.x      texel (sx, 0)
corner 2 = position - F*p0.y - R*p0.x      texel (sx, sy)
corner 3 = position - F*p0.y + R*p1.x      texel (0, sy)
```

With x-flip the texel columns are reversed, with y-flip the rows. A
viewer above the sprite who looks along `ang` sees the picture
upright. With bit 6 the sprite is seen only from above (viewer z less
than the sprite's), or only from below when y-flip is set. [static]

Worked example [data] E1M1 map sprite 159: `cstat 224`, `picnum 713`
(64x64), `xrepeat 56`, `yrepeat 64`, `yoffset -1`, `ang 1536`,
position (11712, 30016, -20480). `F = (0, -1)`, `R = (-1, 0)`;
`p1 = (448, 496)`, `p0 = (448, 528)`. Corners: 0 (11264, 29520),
1 (12160, 29520), 2 (12160, 30544), 3 (11264, 30544).

### 6.6 Shade, palette, translucency

`shade` and `pal` are the entry's fields, with the depth term of 5.2.
Translucency as in 5.3: bit 1 alone is the more transparent level,
bits 1 and 9 the more opaque one. [static]

### 6.7 Voxels

The engine can draw a sprite as a voxel model: when a tile has a model
assigned and the sprite is not a floor sprite, or when the game marks
a list entry as a model and puts the model number in its `picnum`.
[static] Blood decides this in its view code from the tile's view
type and its tile-to-model table (`blood-view.md` section 2.3). The
model format is `../formats/src-voxel.md`. The architecture draws
the tile instead (section 7); a cook that makes impostors or meshes
from the models needs the placement below.

#### 6.7.1 Which sprites are drawn as models (Blood)

A list entry is drawn as a model when all of these hold [static]:

- its tile's view type (bits 28..30 of `picanm`, `blood-view.md`
  section 2) is 6 or 7;
- `voxel.dat` maps the tile to a model (58 tiles do; tiles 605 and 606
  have view type 6 and no model [data] `src-voxel.md` section 3);
- the game's voxel option is on and its detail option is 4 (the
  highest); both are the defaults, and the oracle runs with them, so
  oracle pictures show models [oracle vr-e1m4-vox];
- the sprite is not waiting to respawn (`hitag` bit 4 clear).

The game then makes these changes to the entry before drawing: `cstat`
bits 2 and 3 (flips) and 4 and 5 (alignment) are cleared; the tile's
`picanm` y offset is added to the entry's `yoffset`; for view type 7
the angle is replaced by `(8 * clock) mod 2048`, the clock being the
120 Hz presentation clock, one turn per 256 clock units (2.13 s).
[static]; the spin [oracle vr-e1m4-vox]: at tick 0 (clock 0) the tommy
gun model is at angle 0, at tick 8 (clock 32) at angle 256. View type
6 keeps the sprite's own `ang`. [data] 34 of the 58 modelled tiles
have view type 6, 24 view type 7 (`src-voxel.md` section 4).

In multiplayer the reference can also draw a weapon model above
other players; that is not v1.21 behaviour.

#### 6.7.2 Placement

Model coordinates `(X, Y, Z)` are voxel units of the model grid
(mip 0), `X` in `0..xsiz`, `Y` in `0..ysiz`, `Z` in `0..zsiz`, with
`Z` growing **down** (slab `ztop` 0 is the top of the model); voxel
`(i, j, k)` is the unit cube from `(i, j, k)` to `(i+1, j+1, k+1)`.
The pivot `(xpivot, ypivot, zpivot)` is the KVX header's, divided by
256. With the entry's `x, y, z`, `ang` (after 6.7.1), `xrepeat`,
`yrepeat` and `yoffset` (after adding the tile's y offset):

```
F = (cos ang, sin ang)                 the direction ang points to
L = (sin ang, -cos ang)                F turned a quarter turn to the left (y axis down)
s = xrepeat / 5                        world units per voxel, both horizontal axes
t = 4 * yrepeat                        z units per voxel (= yrepeat/4 world units)

world (x, y) = (x, y) + (X - xpivot) * s * L + (Y - ypivot) * s * F
world z      = z - yoffset * t + (Z - zc) * t
zc = zsiz / 2                          when cstat bit 7 (centred) is set
zc = zsiz / 2 + zpivot                 when it is clear
```

So model +X points to the sprite's left, model +Y along `ang`, and
the point `(xpivot, ypivot)` stands on the sprite's `(x, y)`. For a
centred sprite the model's vertical middle is at `z - yoffset * t`
and `zpivot` plays no part. One voxel is as wide as a face sprite's
texel (6.2) and as tall as any sprite's texel.

Status [oracle vr-e1m4-vox]: E1M4 pictures of three models (tommy
gun, TNT box, medical bag; 640x400, camera 500 to 700 units away).
On one picture of each, a splat of the model with exactly these rules
fits the oracle's silhouette best among 900 variants (horizontal
scale `xrepeat/4`, `/5`, `/6.25`; vertical scale 0.8, 1, 1.25 times
`t`; z shifted by 0, +-750, +-1500; four quarter turns; axes swapped
or mirrored). On nine pictures (three angles of each model) its voxel
colours agree with the picture on 0.88 to 0.99 of the predicted pixels
(some lookup row of the sprite's `pal` maps the voxel's colour to the
pixel); a tenth, 400 units from the medical bag, reaches 0.70. With X
mirrored the same pictures give 0.62 to 0.89, without the tile's y
offset 0.31 to 0.88. The silhouette alone does not separate a model
from its mirror image; the colours do.
Not confirmed: sprites that are not centred (none in Blood's maps:
[data] `cstat` bit 7 is set on 27,390 of 27,391 map sprites), so the
`zpivot` rule is `[static]` (only one model, `BOX1`, has
`zpivot` different from `zsiz/2`, and no map places it [data]); the
x offset below; `xrepeat` different from `yrepeat` (all tested
sprites have them equal).

X offset [static]: the entry's `xoffset` (the tile's x offset is not
added) moves the model by `xoffset * s` along `right = -L` before
placement. Blood's modelled map sprites all have `xoffset` 0 [data
E1M4].

Worked example [data], [oracle vr-e1m4-vox] E1M4, the tommy gun
(run-time sprite 641; tile 558, view type 7, model 47 `TOMMYGUN`,
grid 28 x 117 x 35, pivot (13.5, 58.5, 17.5)), position
(-52480, 70912, 13901), `xrepeat = yrepeat = 48`, `yoffset` 0, tile
y offset 12, at tick 0 (angle 0): `s = 9.6`, `t = 192`, `F = (1, 0)`,
`L = (0, -1)`. The barrel (model Y) runs along x from
`-52480 - 58.5 * 9.6 = -53041.6` to `-51918.4` (1,123 units); model X
0..28 runs along y from 71041.6 down to 70772.8; the middle height is
`13901 - 12 * 192 = 11597`, the model spans z 8237 to 14957, 403 z
units above the floor (`floorz` 15360).
The TNT box (sprite 596, tile 809, model 15, grid 40 x 32 x 20, pivot
(20, 16, 10), `ang` -512 = 1536, repeats 48, tile y offset 12,
position (2816, 30976, -4096)): `F = (0, -1)`, `L = (-1, 0)`; X runs
along -x from 3008 to 2624, Y along -y from 31129.6 to 30822.4,
middle height -6400, z from -8320 to -4480 (`floorz` -4096).

#### 6.7.3 Colour, shade, translucency, clipping

- Voxel colours are indices into the game palette and go through the
  entry's `pal` lookup at one shade level for the whole model: the
  entry's `shade` plus the distance term of 5.2 at the sprite
  position's view-axis depth. [data] The palette stored in every KVX
  is the game palette shifted right by 2 (`src-voxel.md`); [oracle
  vr-e1m4-vox] the colour agreement above uses the game's lookup
  tables on the voxel indices; the one-level shade is `[static]`.
- The translucency bits are ignored: models are drawn opaque.
  [static] [data] One modelled E1M4 sprite (`CATSEYE`, sprite 555)
  has them set.
- The model is cut off at its sector's `floorz` and `ceilingz` when
  that surface is neither parallaxed nor sloped, like a face sprite.
  [static]
- Faces: a voxel is a solid cube; every face that the slab's
  `cullinfo` marks as open toward the outside is drawn.
  [static]
- The original picks a coarser mip with distance: mip 0 while the
  view-axis depth is below `256 * max(xrepeat, yrepeat)` units (12,288
  for repeats 48), mip k below `2^k` times that. [static]

#### 6.7.4 Oracle pictures

Vault-side measurements (`vr-e1m4-vox`): jobs `jobv1` to `jobv4` in
the spec author's vault notes, E1M4 at tick 0 and tick 8, 640x400.
Fixtures for the clean side, at the same poses (capture set `e1m4`,
manifest `$B64_WORK/fixtures/manifest/e1m4.json`, layout in
`oracle-fixtures.md`): `$B64_WORK/fixtures/pic/e1m4/vox-tommygun-d0`,
`-d683`, `-d1365` (and the same three with `-t8`: tick 8, clock 32,
the gun turned by 256), `vox-tntbox-d1024`, `-d1536`, `-d1280`,
`vox-medbag-d683`, `-d900`, `-d1100`, each `-320x200.png` and
`-640x480.png`; poses in `pic/e1m4/poses.txt`, palette
`pic/e1m4/palette-4181b60c.rgb`. Models are on in all of them; the
oracle operator's control run with voxels off differs at every pose.
In `vox-medbag-d683` a second pickup stands close to the camera on
the right.

### 6.8 What the oracle confirmed

A sprite pass was added to the predictor of 2.6; counts are pixels the
formulas call opaque, inside unambiguous texels, 8 pictures at
1280x800. [oracle vr-e1m1]

| Case | Pixels | Agree |
|---|---:|---:|
| wall sprites, centred, one-sided, no flip, no offsets (nearly all from two sprites, tiles 651 and 147) | 825,096 | 1.0000 |
| face sprites with plain tiles, texel width `xrepeat/5` | 282,595 | 0.9816 |
| the same sprites predicted with `xrepeat/6.25` | 220,837 | 0.56 |
| the same sprites predicted with `xrepeat/4` | 352,432 | 0.53 |
| one x-flipped centred face sprite (tile 2334) | 167,375 | 1.0000 |
| one face sprite with an odd width and a tile offset (tile 607, 71x114, offsets 0, 57), two views | 113,422 | 0.954 |

The 0.954 is not explained. At 320x200 without the neighbour filter,
53 views of wall sprites agree on 0.939 of 82,902 pixels.
Not confirmed, `[static]`: everything about floor sprites (the only
one that came into view was translucent), y-flip, sprites that are
not centred, `xoffset`/`yoffset`, wall sprites seen from behind, the
cut at floor and ceiling, both translucency levels (5.3 rests on the
table fit). Sprite numbers at run time differ from the map file's
(the game drops and renumbers sprites when it loads a map); the
worked examples use map file numbers.

## 7. Masked walls, translucency, order

### 7.1 Masked walls

A two-sided wall with `cstat` bit 4 set and bit 5 clear shows
`overpicnum` across its opening (1.4), textured by 2.1/2.2, with
texel 255 transparent. It repeats like any wall, horizontally and
vertically. Bit 7 makes it translucent, bit 9 selects the reversed
level (5.3). Each side of the wall is its own record: a fence seen
from both sides needs the bit on both walls. [static]
[data] 656 masked walls in the 55 maps, 385 of them translucent (66
with the reversed level); E1M1: 34, of which 6 translucent, all 6
reversed.

### 7.2 Order in the original

The original draws all opaque walls, floors and ceilings first, then
masked walls and sprites together from far to near: sprites sorted by
view-axis depth of their position, each masked wall after the sprites
that lie behind it. Sprites at equal depth are ordered by `statnum`,
then by their index, then by vertical distance from the viewer.
[static] The original has no depth buffer: how walls, floors and
ceilings in front of a sprite hide it is the rule of 7.4.

### 7.3 What a depth-buffered renderer must keep

- Opaque pass: walls, floors, ceilings, 1-way walls, in any order.
- Cut-out pass: masked walls and sprites that are not translucent,
  with texel 255 discarded (alpha compare), depth test and write, in
  any order.
- Translucent pass: translucent sprites and masked walls sorted far to
  near by view-axis depth (a sprite by its position, a masked wall by
  its nearer end), depth test without write.
- Sprites that lie in a wall's or floor's plane (decals 4 to 16 units
  off a wall are common: [oracle vr-e1m1] walls 1422 and 1439 each
  have one 4 units in front) need a depth bias toward the viewer.
- A per-pixel depth test is not the original's rule for hiding
  sprites behind walls (7.4); it differs visibly for sprites taller
  than their sector and for sprites that cross a wall's line (7.4.4).
- Bilinear filtering at the border of texel 255 needs the transparent
  texels' colour set to a neighbour's, or the edges darken. [n64]

### 7.4 How walls hide sprites in the original

Each sprite is cut, screen column by screen column, by a list of wall
records left by the world pass. A wall hides a sprite only when the
wall as a whole is judged to be in front of the sprite as a whole
(7.4.2); wall and sprite pixels are never compared by depth. Floors
and ceilings leave no records of their own; they act only through the
lines of 7.4.1. [static] [oracle vr-e1m1-clip]

#### 7.4.1 Wall records

The world pass enters sectors front to back through visible openings
(9.2). Only walls it reaches can leave records: those that face the
camera and lie partly inside the 90-degree view. Each leaves the
records of the table below that apply to it, and some two-sided walls
leave none. A record covers the wall's whole column span: from the
column of its left end to the column of its right end, after the wall
is cut at the view edges. That includes columns where nearer walls
cover it. [static]

| Record | Left by | Effect in its columns |
|---|---|---|
| solid | a one-sided wall; a two-sided wall with `cstat` bit 5 (1-way, 1.4); a two-sided wall through which nothing is visible in any of its columns; a wall reached when all its columns are already closed | the sprite is not drawn |
| top line | a two-sided wall whose two ceilings are not both parallaxed (`ceilingstat` bit 0), when the next sector's ceiling is higher (smaller z) than this sector's at either end of the wall, or the camera z is above the next sector's ceiling plane extended to the camera's (x, y) | rows above the line are not drawn |
| bottom line | the same for floors: the next sector's floor is lower (larger z) at either end, or the camera z is below the next sector's floor plane extended to the camera's (x, y) | rows below the line are not drawn |

A two-sided wall can leave both lines. In each column the stored line
is the edge of the open window as it stands right after this wall.
For the top line that is the lowest of these lines met from the camera
out to and including this wall:

- every ceiling line;
- every bottom edge of an upper wall.

The bottom line is the mirror case: the highest of every floor line
and every top edge of a lower wall. So it is the opening as seen
through every nearer opening, not this wall's own edge. Within one
wall's columns a stored line is straight. It is the projection of a
straight edge, or of several, keeping the most restrictive one; each
edge is a ceiling or floor line along the wall or the edge of an upper
or lower part. [static]

No top line is recorded when the next sector's ceiling is not higher
at either end (for example over an upper wall) and the camera is not
above that ceiling's plane. No bottom line is recorded when the next
floor is not lower at either end and the camera is not below that
floor's plane. The original relies
on a sprite staying between its own sector's ceiling and floor. Seen
from the camera, such a sprite then lies inside the opening. A sprite
that reaches above its sector's ceiling or below its floor is drawn
over the upper or lower wall in front of it, and over the ceiling or
floor beyond. [static] [oracle vr-e1m1-clip]

#### 7.4.2 Is a wall in front of a sprite

Each test below uses the wall's depth range: the view-axis depths (9.2)
of its two ends after the cut at the view edges. The front side of a
wall is the side of the sector it belongs to. All plan tests are exact
on the integer map coordinates; "on the line" means exactly on it.

Face sprite. Let d be the view-axis depth of its position (x, y). The
wall is not in front when d is at most both end depths. It is not in
front either when the position is on the wall's front side or on its
line and d is at most one of the end depths. In every other case the
wall is in front. So when d lies inside the wall's depth range, the
wall hides the sprite exactly when the position is behind the wall's
line. A wall that ends nearer than d hides it on either side.
[static] [oracle vr-e1m1-clip]

Floor sprite. It uses the same depth d of its position. The wall is
not in front when d is at most both end depths. It is in front when d
exceeds both. Otherwise it is in front when the position is strictly
behind the wall's line. It is also in front when the position is on
the line and the wall's next sector is not the sprite's sector.
[static] [oracle vr-e1m1-clip]

Wall sprite (6.4). Take its two ends in the plan, ordered like a
wall's ends (as seen from the camera; one-sided wall sprites seen from
the back are not drawn at all). Cut them at the view edges like a
wall, which gives sprite depths s1, s2; the wall's end depths are
w1, w2.

1. If max(s1, s2) is at most min(w1, w2), not in front.
2. If min(s1, s2) exceeds max(w1, w2), in front.
3. If the sprite's position (x, y) is on the wall's line and either
   sprite end is on it too, the wall is in front exactly when its next
   sector is the sprite's sector. If only an end is on the line, the
   other end decides as in 4.
4. If both sprite ends are on one side of the wall's line, the wall is
   in front when that is the back side.
5. If the wall's line separates the sprite's ends, test the wall's
   ends against the sprite's line. If both wall ends are on one side
   of it, or one is on it, the wall is in front when that side is the
   camera's side of the sprite.
6. Otherwise the two segments cross. If the sprite's position is on
   the wall's line, rule 3 decides. If not, project the crossing point
   to a screen column c. The wall hides the sprite only in the columns
   on c's side where the wall lies between the camera and the sprite,
   column c included. If the crossing point is not in front of the
   camera, the wall does not hide the sprite.

[static] Rules 1, 2, 4 and 5 are [oracle vr-e1m1-clip]. Rules 3 and
6 were not exercised.

#### 7.4.3 Cutting the sprite

Each sprite starts with the whole view and its own extent. Then every
record applies whose columns overlap the sprite's columns and whose
wall is in front by 7.4.2:

- a solid record removes the sprite from the overlapping columns;
- a top line raises the first drawn row to the stored line wherever
  that line is lower;
- a bottom line lowers the last drawn row likewise.

If a solid record that applies covers all of the sprite's columns,
the sprite is not drawn. The result is one row interval per column.
The sprite is drawn over whatever the world pass put there, including
walls, floors and ceilings that are nearer than the sprite but left
no applying record. [static] [oracle vr-e1m1-clip]

Each kind of sprite is also cut by its own sector:

- Face sprite, in a sector whose ceiling is neither sloped nor
  parallaxed: rows more than one above the row where that ceiling's z
  projects at the sprite's depth are not drawn. The same holds below,
  with one row of slack, for a floor that is neither sloped nor
  parallaxed.
- Wall sprite: its top is limited to the sector's `ceilingz` unless
  the ceiling is parallaxed, and its bottom to `floorz` unless the
  floor is parallaxed. These are the stored heights, even when the
  sector is sloped.
- Floor sprite: no cut by its own sector.

[static] (not exercised by the pictures: sector 116 is sloped.)

A defect of the original affects wall sprites only. When rule 1
applies, the decision made for the previously examined record is
reused instead of "not in front". Records are examined from the
last-left to the first-left. The reused decision is "in front" only
right after a solid record applied. In that case a wall entirely
behind the sprite also removes it from that wall's columns. [static]
(Not observed. A reimplementation may treat rule 1 as "not in front".)

#### 7.4.4 What this means, and a depth-buffered equivalent

- A sprite just behind an opening is held in the opening sideways by
  the walls beside it. Those are solid and in front, because the
  sprite is behind their line or beyond their depth range. Vertically
  it is held by the lines of the openings in front of it only when
  7.4.1 records them. Otherwise only its own height keeps it inside,
  so a sprite taller than its sector shows over lintels and sills.
  [static] [oracle vr-e1m1-clip]
- A face sprite whose position is on a wall's front side, inside the
  wall's depth range, is drawn whole across that wall, including the
  parts that are geometrically behind it. One whose position is
  behind the wall's line is hidden in all of that wall's columns,
  including parts geometrically in front. [static]
  [oracle vr-e1m1-clip]
- A per-pixel depth test with the sprite at its position's depth
  matched the original on 0.65 to 0.98 of the decided pixels of the
  checks in 7.4.5. This rule matched on 0.95 to 0.99.
  [oracle vr-e1m1-clip]
- To reproduce it [n64]: on the CPU, per sprite, collect the records
  that apply (7.4.2) over the sprite's columns. The drawable region is
  the sprite's rectangle cut by the solid column ranges and lying
  between two chains of straight pieces (7.4.1). Draw the sprite
  without depth test, in the order of 7.2, as that polygon or as
  scissored vertical strips. The record lists are a by-product of a
  front-to-back portal traversal. Per record they need the wall's
  column span, its clipped end depths, and the two lines as straight
  pieces.

#### 7.4.5 Checks

[oracle vr-e1m1-clip] checks used 640x400 and 640x480 oracle pictures.
Each picture was scored on its "decided" pixels. On those pixels
exactly one of two things matches the oracle pixel: the sprite's texel
(at some shade row), or the predicted world surface. Every other sprite
was left out of the prediction.

The same 20 pictures are published for the clean side as capture set
`e1m1-clip`, under `$B64_WORK/fixtures/pic/e1m1-clip/`. Camera
records are in `poses.txt` and the studied sprite of each picture is in
`sprites.txt`. The pictures are byte-identical across two oracle runs.
The posed pictures come from E1M1 copies in which map sprite 1 (tile
705, sector 65, far from this area) was replaced by the sprite under
study.

| Case | Sprite | Pictures | Rule agrees | Depth test agrees |
|---|---|---|---|---|
| E1M1 TNT explosion, route frames | sprite 868 in sector 116, tiles 984 to 993 at ticks 4229 to 4247, `xrepeat` = `yrepeat` = 80, centred, at (8641, 14624, -14331) | 5 (cameras in sectors 141, 142) | 0.963 to 0.994 | 0.80 to 0.88 |
| same cameras, tick 0 | a copy of it as tile 993 in the map at tick 0 | 3 | 0.982 to 0.994 | 0.73 to 0.87 |
| face sprite in the window niche | tile 991, 89 x 64, (8992, 14624, -25000), sector 116 | 4 (in room 111) | 0.979 to 0.990 | 0.65 to 0.89 |
| wall sprite crossing the wall line y = 14464 | tile 991, 48 x 48, `ang` 300, (8992, 14480, -24000) | 4 | 0.949 to 0.972 | 0.72 to 0.87 |
| floor sprite in the niche | tile 991, 64 x 64, (8900, 14700, -15500) | 4 (looking down) | 0.957 to 0.990 | 0.66 to 0.98 |

Sector 116 is a niche 160 units deep with sloped ceiling and floor
behind room 111's wall line y = 14464, opening through wall 1015.
Room 111's ceiling is parallaxed. Sector 117 (behind wall 1016, west
of 116) opens into 116 through wall 1052. [data] In the route frames,
the records that cut the explosion are:

- solid: wall 1017 (room 111's wall west of the openings), and walls
  1014 and 1043 (east);
- bottom line: wall 1016;
- top and bottom lines: wall 1052.

Wall 1015 and the upper part of wall 1016 leave none. The explosion is
drawn over them because it does not fit in sector 116. Its ceiling and
floor at the sprite's position are at z -38831 and -13025. At tick
4229, tile 984 (74 rows, `picanm` y offset 21) reaches down to
z -9211. From tick 4233, tiles 986 to 993 (y offsets 33 to 59) reach
up to z -40411 to -45531. [data] [oracle vr-e1m1-clip]

The remaining route-frame misses are on wall 1016's lower part.
Other sprites cover it there: blood decals on room 111's wall and
debris in sectors 118 and 119. They are absent from the static
re-pose. [oracle vr-e1m1-clip]

Not exercised:

- rule 6 of 7.4.2;
- the cuts by the sprite's own sector;
- the wall-sprite defect of 7.4.3;
- row rounding of the lines (the checks use column + 0.5, row + 1
  sampling and allow no tolerance).

## 8. Tiles

### 8.1 Pixels

A tile is `tilesizx * tilesizy` bytes, stored column by column: the
byte at offset `i * tilesizy + j` is column i, row j. Each byte is a
palette index; 255 is the transparent index for masked walls, sprites
and masked 2D drawing, and an ordinary (lookup-mapped) colour on
opaque walls, floors and ceilings. [doc BUILDINF.TXT]
[data] Blood: 4,608 tile slots in 18 ART files, 4,417 non-empty;
palette index 255 is (191, 0, 163) in `BLOOD.PAL`; the reference
implementation forces it to black.

### 8.2 The `picanm` word

| Bits | Meaning | Tag |
|---|---|---|
| 0..5 | number of animation frames after this tile (0 = none) | [doc BUILDINF.TXT] |
| 6..7 | animation type: 0 none, 1 oscillate, 2 forward, 3 backward | [doc BUILDINF.TXT] |
| 8..15 | x offset, signed | [doc BUILDINF.TXT] |
| 16..23 | y offset, signed | [doc BUILDINF.TXT] |
| 24..27 | animation speed | [doc BUILDINF.TXT] |
| 28..31 | game's (Blood: view type, `blood-view.md`) | [static] |

The offsets are used by sprites (6.2) and 2D drawing, never by walls,
floors or ceilings. [static]

### 8.3 Animation

Wherever a tile number is drawn (wall `picnum`/`overpicnum`, floor,
ceiling, sky base, sprite) and the tile has frames `n > 0`, the tile
drawn is `picnum + offset` with, for a clock `c` in 1/120 s and
`i = floor(c / 2^speed)`:

| Type | offset |
|---|---|
| oscillate | `k = i mod 2n`; `k` if `k < n`, else `2n - k` |
| forward | `i mod (n + 1)` |
| backward | `-(i mod (n + 1))` |

[static] The size, offsets and repetition are those of the frame
drawn. Blood supplies the clock and gives each sprite its own phase
(`blood-view.md` section 2).

### 8.4 Drawn flags and tiles written at run time

The engine keeps one flag per tile number (public name `gotpic`) and
sets it whenever that tile (after animation) is drawn by any world
or 2D drawing path. It never clears a flag; the game does. [static]
Blood reads the flags for three things [static]:

- the fire tile 2342: the game advances its fire generator only when
  the flag is set, then clears it;
- mirror and stack surfaces (section 10): a flag set during the last
  frame tells the game which of them are on screen and must be
  rendered;
- loading: after a level is prepared, every tile whose flag is set is
  loaded before play starts.

The flags are part of a saved game. One place in the game sets the
flag of a sector's floor or ceiling tile itself; its purpose was not
examined.

Tile 2342 (128x128) is rewritten by the game while it runs; the ART
pixels are a placeholder. [oracle vr-e1m1] On wall 664 45% of the
pixels have palette index 154, which no lookup row of table 0 produces
from the ART pixels; the run-time tile record is still 128x128.
With the tile the generator of `blood-view.md` section 3.5 leaves
after its 100 start-up steps, walls 664 and 760 agree on every
unambiguous pixel (2.6); with 99 or 101 steps on about 0.73.
[data] 107 walls in 12 of the 55 maps use it (59 one-sided, 14
two-sided, 24 masked of which 19 translucent, 10 1-way), with `pal`
0, 5 or 9; no floor, ceiling or sprite does. The generator is
specified in `blood-view.md`; this cart plays a cooked loop of its
frames instead (Main's decision), so the engine needs an animated
tile, not a writable one.

## 9. Camera

### 9.1 Inputs

Per frame the game gives position `(x, y, z)`, angle, `horiz` and the
sector the position is in, and may set the viewing range and aspect
(`setaspect(range, aspect)`, both 65536 by default). [doc BUILD2.TXT]
"For a standard 90 degree 320*200 screen, daxrange and daaspect are
65536."

### 9.2 Projection of the original

For a point at view-axis depth `d`, sideways offset `s` (along
`right`) and height difference `dz = z_point - z_viewer` (z units), on
the 320x200 screen with default range and aspect:

```
column = 160 + 160 * s / d
row    = horiz + 8 * dz / d          ( = horiz + 128 * (dz/16) / d )
```

- Horizontal field of view: 90 degrees over the full width
  (`tan(half) = range/65536`).
- `horiz = 100` puts the horizon in the middle of the screen. Other
  values move the horizon row and nothing else: looking up and down
  is a **shear** of the picture, vertical lines stay vertical.
- The direction through the screen centre has slope
  `(horiz - 100)/128` upward: the equivalent pitch is
  `atan((horiz - 100)/128)`.
- The 320x200 picture filled a 4:3 display, so its pixels were 1.2
  times taller than wide. One world unit of height covers 128/d rows
  of 1.2 against 160/d columns of 1 for one unit of width: heights
  appear at `128*1.2/160 = 0.96` of true proportion.

[oracle vr-e1m1] The predictor uses exactly these two formulas at
320x200 and at 1280x800 (all lengths times 4), with `horiz` 90 and
40 (and 20 for three sprite views); the agreement figures of 2.6,
3.4 and 6.8 depend on them.
Other `horiz` values, other ranges and aspects: [static].

Blood passes `horiz = 90 +` its look value, so its level view has the
horizon 10 rows above the middle (`blood-view.md`).

### 9.3 On a 320x240 square-pixel frame

[n64] Same picture as the original's display: horizontal focal length
160 pixels, vertical focal length `128 * 1.2 = 153.6` rows per unit of
slope, horizon row `120 + 1.2 * (horiz - 100)`. Realise `horiz` as an
offset of the projection centre (an off-centre frustum), not as a
rotation of the view; a rotation tilts vertical edges and breaks the
sky and face sprite rules, which assume an upright screen. Using 160
for both focal lengths gives true proportions, 4% taller than the
original.

Face sprites (6.3) stand perpendicular to the view axis in the map
plane and stay upright under the shear.

### 9.4 A view sector with no height

The game can pass a view sector that has no height at the camera's (x, y),
or whose heights the camera is outside. Blood's swing doors are sectors
with ceiling = floor (E1M1's 50 and 51: both -6144, the ceiling height of
corridor 55). When a door swings over the player, the player's sector,
and so the view's, can be the door. The game then moves the camera z to
just outside the slab (`blood-view.md` 1.2 step 10).

What the original draws [oracle e1m1-doors]: the same picture as from the
sector on the other side of the view sector's walls. At tick 40, from
(10200, 36660, z -6016) the pictures with view sector 50 and with view
sector 55 are equal in every pixel, looking north (`slab-50-n` against
`slab-55-n`) and south (`slab-50-s`). The same holds from (11300, 36660)
with view sector 51 (`slab-51-n`). The view sector's lack of height closes
none of its walls: the flood leaves through its two-sided walls whatever
the view sector's own heights are, and the sectors beyond are drawn as
usual. A renderer that requires open height on the view sector's walls
draws nothing there: a black frame.

Fixtures: `$B64_WORK/fixtures/pic/e1m1-doors/<pose>-320x200.png` and
`<pose>.pose` (requested and drawn camera). They come from the oracle job
`map E1M1`, `run 40`, then one `pic` per pose. In the slab poses the drawn z
is -6016, the game's clamp of the requested 12424.

## 10. Mirrors and room over room (mechanism)

Neither is an engine feature in the original: the game draws the scene
more than once. Both belong to a later milestone; this is what
happens.

**Wall mirrors.** The engine offers a helper that reflects the camera
in a wall's line (position mirrored, angle `2*wallangle - angle`) and,
after the reflected scene is drawn, flips the picture left to right.
The game draws the reflected scene first, then the normal scene on
top; the mirror wall carries a tile that draws nothing, so the
reflection stays visible there. [static] Blood: a wall whose `picnum`
is 504 is a mirror. [data] 10 such walls in 6 of the 55 maps.

**Stacks (room over room).** Two sectors are linked by a pair of
marker sprites (lower sector: sprite type 6, 10, 12 or 14; upper: 7,
9, 11 or 13; partners found through the game's extension data). The
upper sector's floor and the lower sector's ceiling are the two faces
of one opening. To show the other room the game draws the scene once
more from the camera moved by the difference of the two markers'
positions, starting in the other sector, before the normal scene; the
opening's own surface draws nothing. [static]
[data] 54 floors and 55 ceilings in 24 maps have `picnum` 504, the
marker of such an opening; marker pairs: 41 of types 11/12, 193 of
types 9/10, 23 of types 6/7. E1M1 has four such surfaces: the floors
of sectors 28 and 90 and the ceilings of sectors 30 and 65. (Which
marker type sits in the upper sector was read for types 6 and 7 only;
the others are assumed to follow the same pattern.)

**Tile numbers at run time.** [oracle vr-e1m1] In the running game
tile 504 has size 0, and the four opening surfaces of E1M1 no longer
have `picnum` 504 but 30459 (sector 30 ceiling), 30460 (sector 28
floor), 30461 (sector 65 ceiling), 30462 (sector 90 floor), numbers
beyond the ART files; the oracle shows the other room there.
[static] The rule: at map start the reference counts the slots it
needs (one per mirror wall, one plus the tile's animation frame count
per opening floor or ceiling), searches downward from tile number
30464 for that many consecutive unused tile numbers, and gives each
surface its own; a surface whose map tile was a real picture (a
masked or translucent water surface, stat bits 7 and 8 of 3.2) gets a
copy of that picture, one that was 504 stays empty. The game tells
"is this an opening" by the number lying in that range. A cook must
therefore take stack and mirror surfaces from the map's 504 and
marker sprites, not from tile numbers seen at run time.

For a depth-buffered renderer a stack is geometry: the linked sector
group drawn displaced by the marker offset and seen through the
opening polygon; a mirror is the scene reflected in the wall's plane,
clipped to the wall.

## 12. Evidence

(There is no section 11.)

### 12.1 Data checks

Scripts in the vault notes of this spec's author, run on the player's
data (`BLOOD.RFF`, 18 ART files; 55 maps, 124,494 walls, 15,381
sectors, 27,391 sprites; E1M1: 155 sectors, 1,498 walls, 559 sprites,
visibility 800). Each `[data]` claim was printed by one of them:

| Script | Claims |
|---|---|
| `chk_e1m1`, `chk_examples`, `chk_find`, `chk_flat2` | winding, wall part counts, every worked example |
| `chk_slope` | slope sign |
| `chk_census`, `chk_np2_all`, `chk_skyfacts`, `chk_mirror`, `chk_firetile` | bit use, tile sizes, sky headers, mirror and stack counts, fire tile use |
| `chk_pal` | palette, lookup tables, blend table fit |

### 12.2 Oracle checks (`[oracle vr-e1m1]`)

The oracle (the reference implementation built headless, its 8-bit
software renderer, original 320x200 framing) drew E1M1 from posed
cameras at tick 0; a snapshot of the world tables was taken with each
picture. A predictor written only from this document ray-casts each
pixel through the sector tables and names surface, tile, texel and
shade level; the comparison is described in 2.6. Job files and
scripts are in the vault notes; the pictures are not kept. 96
pictures were used: 40 general views at 320x200, 21 of sloped sectors
and a 1-way wall at 320x200, 4 and 13 at 1280x800 for shade and
floors, 8 at 1280x800 aimed at sprites, 10 for single questions.

`[oracle vr-e1m4-vox]` is the same method for voxel models (6.7):
34 E1M4 pictures at 640x400, ticks 0 and 8, 20 of them scored by the splat
predictor of the spec author's vault notes (`voxpred`, `voxfit`).

`[oracle vr-e1m1-clip]` covers the sprite-hiding rule of 7.4 and uses
20 pictures:

- 12 posed E1M1 pictures from copies of the map in which one inert
  sprite was moved and changed (the map file otherwise byte for byte,
  its checksum recomputed);
- 3 pictures re-posing route cameras;
- 5 frames of the e1m1-complete route at ticks 4229, 4233, 4238,
  4243 and 4247, which the oracle operator produced from
  `fixtures/pic/e1m1-pickup/route-input.txt`.

The scripts `chk_cliprule` and `chk_spriteclip` are in the vault
notes. The pictures are not kept.

Known limits of the method: one map, one tick, G = 800; lighting the
game applies only while drawing is not in the snapshot (walls may
differ by a few shade levels from the tables); sprites whose tile the
game changes per view are not scored; the pixel sampling point
(column + 0.5, row + 1) was assumed, not fitted; four pictures whose
camera was not in the intended sector were discarded.

### 12.3 Still `[static]`, in order of risk to a first renderer

1. Floor sprites (6.5), except how walls hide them (7.4).
2. Wall `cstat` bits 3 (x-flip), 8 (y-flip), 1 (swap), and bottom
   alignment of one-sided walls and upper parts (2.1 to 2.3).
3. Floor and ceiling bits 2, 3, 4, 5, `ypanning`; all ceilings on
   unambiguous texels; sloped ceilings (3.1).
4. Sky types 0 and 1, the sky's shade offset, sky on floors (4.2).
5. Sector `visibility`, the clamps of the shade level, the depth used
   for sprites (5.2).
6. Sprite y-flip, non-centred sprites, sprite offsets, one-sidedness,
   translucent blending in pictures (6, 5.3).
7. Masked wall rows on unambiguous texels; draw order (7).
8. Animation timing (8.3); everything in section 10 except the
   run-time tile numbers.

Unexplained observations: wall 567 (shade agrees on 0.69), sector 116
floor (0.995), face sprite tile 607 (0.954), one-sided walls 86, 87,
89, 90, 1440, 79 and 5 (partial misses not inspected).
