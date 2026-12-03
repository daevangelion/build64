# Source format: palettes, shade tables, translucency, colour lookups

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec, read by the
clean cook (`tools/cook/src_pal`) and by the renderer lead. Rules:
[../PROVENANCE.md](../PROVENANCE.md).

All resources here live in BLOOD.RFF (`src-rff.md`); all are in the clear
after body decoding. Tags per PROVENANCE section 6; `[data]` = proved by a
dirty-side parser over the three archives and the ART files (parser not
distributed); `[doc BUILD.TXT]` / `[doc BUILDINF.TXT]` = the author's public
engine notes. Colour error figures are Euclidean distances in 8-bit RGB
units (0..441 range); "mean" is over colours 0..254 unless stated.

## 1. Inventory

| RFF type | name | id | bytes | what |
|---|---|---:|---:|---|
| PAL | BLOOD | 0 | 768 | base palette |
| PAL | WATER | 1 | 768 | underwater palette |
| PAL | BEAST | 2 | 768 | beast-vision palette |
| PAL | SEWER | 3 | 768 | goo palette |
| PAL | INVULN1 | 4 | 768 | invulnerability / death-mask palette (byte-identical to BLOOD) |
| PLU | NORMAL | 0 | 16,384 | shade table for `pal` 0 |
| PLU | SATURATE | 1 | 16,384 | `pal` 1 |
| PLU | BEAST | 2 | 16,384 | `pal` 2 |
| PLU | TOMMY | 3 | 16,384 | `pal` 3 |
| PLU | SPIDER3 | 4 | 16,384 | `pal` 4 |
| PLU | GRAY | 5 | 16,384 | `pal` 5 |
| PLU | GRAYISH | 6 | 16,384 | `pal` 6 |
| PLU | SPIDER1 | 7 | 16,384 | `pal` 7 |
| PLU | SPIDER2 | 8 | 16,384 | `pal` 8 |
| PLU | FLAME | 9 | 16,384 | `pal` 9 |
| PLU | COLD | 10 | 16,384 | `pal` 10 |
| PLU | P1 | 11 | 16,384 | `pal` 11 (team colour) |
| PLU | P2 | 12 | 16,384 | `pal` 12 |
| PLU | P3 | 13 | 16,384 | `pal` 13 |
| PLU | P4 | 14 | 16,384 | `pal` 14 |
| FLU | FOG | 0 (no id flag) | 65,536 | fog table (unused by the game, section 6) |
| TLU | TRANS | 0 (no id flag) | 65,536 | translucency table |
| DAT | GAMMA | -- | 4,096 | 16 gamma rows of 256 |
| CLU | INVERSE, RFIRE, FONT | -- | 256 each | 256-entry colour lookups (section 7) |

`[data]` All counts and sizes above are exact; PLU and PAL entries carry the
ID flag with ids 0-14 and 0-4 in exactly the order shown. The directory
order is PLU x15, PAL x5, FLU, TLU, DAT (`GAMMA`), DAT (`COSINE`), CLU x3,
DAT (`LENS`) - see `src-rff.md`. `COSINE` and `LENS` are in `src-tables.md`.
There is no `PALETTE.DAT` or `LOOKUP.DAT` file: every palette-like resource
is in BLOOD.RFF.

## 2. PAL: 256-colour palettes

768 bytes = 256 entries of 3 bytes in the order **R, G, B** (entry `i` at
`3i`). `[data]` Values are **8-bit** (0..255; BLOOD and INVULN1 reach 255).

* BLOOD (and INVULN1): all 768 values are of the form `4*v + 3` for a 6-bit
  level `v` in 1..63, or exactly 0: 726 values with low two bits `11`, 42
  values equal to 0, 64 distinct levels. The 256 entries are pairwise
  distinct. Entry 0 = (0,0,0), entry 1 = (11,11,11), entry 2 = (19,19,19),
  ... entry 255 = (191,0,163).
* WATER: 255 distinct colours, max channel 214, entry 0 = (0,3,9),
  entry 255 = (128,3,140); mean channel (R,G,B) over 0..254 = (79.4, 69.8,
  73.7) against BLOOD's (129.5, 98.9, 80.2).
* BEAST: max 255, 238 distinct, entry 0 = (1,0,0), entry 255 = (192,0,123);
  mean channel (130.5, 65.0, 49.5).
* SEWER: max 104, 245 distinct, entry 0 = (25,26,0), entry 255 = (83,26,26);
  mean channel (64.9, 56.3, 8.6).
* No entry of WATER, BEAST or SEWER equals the BLOOD entry with the same
  index (0 of 256 each); they are separately authored, not derived by a
  formula the cook can know.

**Entry 255.** `[static]` After loading, the game overwrites entry 255 of
every palette with (0,0,0). In the file it is a marker colour (see above).
255 is also the transparent index of tiles (`src-art.md`); an opaque use of
a 255 pixel therefore shows black.

**Which palette is current** `[static]`: palette 0 (BLOOD) normally; 1
(WATER) when the view player is underwater in water, or when the
"reflect shots" power-up is active; 3 (SEWER) when underwater in goo;
2 (BEAST) when underwater in any other medium; 4 (INVULN1) when the "death
mask" power-up is active (it is the same colours as BLOOD). Priority: death
mask, then reflect shots, then underwater cases. The role of
a per-player palette override set by map data (a sprite's data field, used
in a marked water sector) is left to the game spec. The palette is global to
the whole picture: it is applied
after the shade/lookup stage and affects every pixel, HUD included.

**Screen tint** `[static]`. Each tick the displayed palette is the current
palette with per-channel integer offsets added and clamped to 0..255, from
the view player's four effect counters (item-pickup flash `pickup`, pain
`pain`, blindness `blind`, choking `choke`):

    dR = pickup + 2*min(pain,85) - blind - (choke >> 6)
    dG = pickup - 3*min(pain,85) - blind - (choke >> 5)
    dB = -pickup - 3*min(pain,85) - blind - (choke >> 6)

Not applied on menus, the loading screen or the credits.

**Gamma / brightness** `[static]`: when a palette is selected the game
builds the displayed palette by indexing the GAMMA table (section 8) at its
level 0 (identity) with each channel value; the user's brightness setting is
then applied by the engine's own palette stage, using the 16 x 64 brightness
table at the end of `tables.dat` (`src-tables.md`).

## 3. PLU: shade tables (the `pal` and `shade` lookups)

A PLU is **64 rows of 256 bytes** (16,384 bytes; `[data]` every PLU has
exactly this size and the game requires `size / 256 == 64`). Row `s`
(0..63) is a function `c -> index` from a texture pixel index `c` to a
palette index, for shade `s`: row 0 is full brightness, row 63 is the
darkest. Byte `[256*s + c]`.

`[static]` The row actually used is

    row = clamp( (distance term >> 8) + shade, 0, 63 )

where `shade` is the sprite/wall/sector shade (a signed byte, -128..127;
negative = brighter) and the distance term is the engine's distance-based
darkening (render spec). So there are **64 shade levels**; shades <= 0 (at
zero distance) all give row 0 and shades >= 63 give row 63.

**Which `pal` selects which table** `[static]` + `[data]`: the `pal` field
(0..255) of a sprite, wall or sector surface selects PLU number `pal`.
Tables 0..14 are the 15 PLUs of the table in section 1, named by id. The
game also accepts optional PLUs with ids 15..255 in the RFF (user content);
`[data]` the extract has none, so `pal` values above 14 have no table. Team
colours: in team games the player's team index (low two bits) plus 11
selects `pal` 11..14 (P1..P4) `[static]`.

### 3.1 Measured structure per table (`[data]`)

Let `base = PAL[BLOOD]`. "row0==id" is the fraction of palette indices
0..254 with `row0[c] == c`. "row63" is the number of distinct output indices
in row 63. "Constant columns" are `c` whose output is the same in all 64
rows.

| id | name | row0==id | row63 distinct | constant columns | role as measured |
|---:|---|---:|---:|---|---|
| 0 | NORMAL | 1.000 (exactly identity) | 1 (all index 0 = black) | 0 | plain darkening to black |
| 1 | SATURATE | 0.906 (24 colours remapped) | 8, all light greys/whites plus (223,223,255), (243,211,183) | 31 | brightens toward white as shade rises |
| 2 | BEAST | 0.043 | 12, darkest colours dark reds and greys | 0,1,96,97,160,184,185 | recolours nearly everything red |
| 3 | TOMMY | 0.875 | 5 (black, three greys, a dark red) | 0, 48 | darkening, 12.5 % colours swapped |
| 4 | SPIDER3 | 0.812 | 5 | 0 | as TOMMY, 19 % swapped |
| 5 | GRAY | 0.129 | 1 (black) | 0 | greyscale of every colour (index 255 maps to 29) |
| 6 | GRAYISH | 0.251 | 1 (black) | 0 | partial greyscale |
| 7 | SPIDER1 | 0.741 | 5 | 0 | |
| 8 | SPIDER2 | 0.765 | 5 | 0 | |
| 9 | FLAME | 0.122 | 4 | 0 | orange/fire recolour |
| 10 | COLD | 0.031 | 3 | 0, 1 | blue-grey recolour |
| 11 | P1 | 0.843 | 14 | 0 | team colour |
| 12 | P2 | 0.875 | 1 (black) | 0 | team colour |
| 13 | P3 | 0.937 | 1 (black) | 0, 48 | team colour |
| 14 | P4 | 0.843 | 14 | 0 | team colour |

Row 63 of every PLU maps index 255 (the transparent marker) to a colour
index (0, 1, 28 or 232 depending on the table); transparent pixels are
never looked up. `[data]` Row 0 index 255 maps to 255 except in GRAY (29).

### 3.2 How well is `shade` "base colour scaled toward black"? (`[data]`)

For the renderer lead: can shade be vertex colour `base * k(s)`?

**NORMAL.** The displayed colour is `PAL[NORMAL[s][c]]`. Fitting one scalar
`k(s)` per row (least squares of `PAL[row s][c]` against `k * PAL[c]` over
c = 0..254, fog colour black) gives these best-fit `k` for s = 0..63
(row-major, 8 per line):

```
1.0000 0.9973 0.9859 0.9640 0.9437 0.9283 0.9138 0.8949
0.8819 0.8661 0.8531 0.8347 0.8207 0.8064 0.7899 0.7744
0.7586 0.7475 0.7311 0.7120 0.6969 0.6783 0.6618 0.6430
0.6279 0.6126 0.5969 0.5797 0.5625 0.5461 0.5284 0.5121
0.5029 0.4833 0.4683 0.4514 0.4369 0.4218 0.4050 0.3905
0.3765 0.3583 0.3421 0.3285 0.3108 0.2964 0.2795 0.2634
0.2498 0.2320 0.2166 0.2024 0.1899 0.1712 0.1560 0.1391
0.1238 0.1089 0.0930 0.0763 0.0565 0.0443 0.0169 0.0000
```

These follow `k(s) = (64 - s) / 64` closely (s = 16: 0.7586 vs 0.75; s = 32:
0.5029 vs 0.5; s = 48: 0.2498 vs 0.25) except at the very dark end (rows 60-62)
and the first rows. Errors of the true-colour model against the displayed
colour, over all 64 rows:

| model | mean error, all colours | mean error, weighted by tile pixel usage | max error |
|---|---:|---:|---:|
| `k = (63-s)/63` | 9.05 | 5.92 | 83.3 (colour 158, shade 24) |
| `k = (64-s)/64` | 8.94 | 5.91 | 83.5 (colour 158, shade 24) |
| best per-row `k` | 8.81 | 5.81 | 83.6 |
| floor: nearest palette colour to `(64-s)/64 * base`, same colours | 8.73 | | |

(Pixel usage = histogram of palette indices over all pixels of the Blood
tile set, index 255 excluded; 254 of the 255 colours occur.) The error is
almost entirely the **palette's gamut**, not a different shading law: the
table picks the nearest of only 255 colours, so saturated bright colours
(pure yellow 158, 157; saturated blues 120-127) darken to duller colours
the palette happens to contain (colour 158 = (255,255,0) at shade 24 is
(171,135,79) instead of (158,158,0)). 92 % of colours at shade 8, 79 % at
shade 24 and 68 % at shade 40 are exactly the nearest palette colour to the
scaled base. 44 of the 255 colours have non-monotone luma (30/59/11 weights)
as shade increases. Error by 16-colour block at shade 24 (mean, max): greys
(0-31) 3.4-3.7, 7.3; blues 112-127 29.4, 60.6; yellows/oranges 144-159 21.2,
83.3; most other blocks 4-15.

The **other PLUs** are a colour swap (row 0) followed by darkening. Error of
`PAL[PLU[s][c]]` against `k(s) * PAL[PLU[0][c]]` (swap, then scale),
`k = (64-s)/64`, over all 64 rows, then the same with best per-row `k`:

| id | name | mean | pixel-weighted mean | max | best-k mean / weighted / max |
|---:|---|---:|---:|---:|---|
| 0 | NORMAL | 8.9 | 5.9 | 83 | 8.8 / 5.8 / 84 |
| 1 | SATURATE | 197.9 | 194.1 | 435 | not darkening: see below |
| 2 | BEAST | 16.3 | 10.8 | 86 | 13.1 / 9.9 / 89 |
| 3 | TOMMY | 11.0 | 6.2 | 84 | 8.5 / 4.9 / 83 |
| 4 | SPIDER3 | 12.1 | 7.7 | 84 | 9.6 / 6.7 / 83 |
| 5 | GRAY | 3.8 | 3.7 | 16 | 3.7 / 3.6 / 17 |
| 6 | GRAYISH | 8.1 | 6.3 | 49 | 8.0 / 6.3 / 49 |
| 7 | SPIDER1 | 12.9 | 8.8 | 84 | 10.6 / 8.0 / 83 |
| 8 | SPIDER2 | 13.0 | 9.3 | 84 | 10.7 / 8.2 / 83 |
| 9 | FLAME | 13.1 | 9.1 | 84 | 11.0 / 8.3 / 83 |
| 10 | COLD | 8.4 | 5.1 | 70 | 6.0 / 4.0 / 64 |
| 11 | P1 | 14.5 | 8.1 | 85 | 9.4 / 5.8 / 84 |
| 12 | P2 | 9.0 | 6.0 | 83 | 8.8 / 5.9 / 84 |
| 13 | P3 | 8.7 | 5.4 | 83 | 8.6 / 5.3 / 84 |
| 14 | P4 | 14.3 | 7.9 | 85 | 9.2 / 5.7 / 84 |

For the darkening tables the best-fit `k(32)` lies at 0.50-0.55 and
`k(48)` at 0.25-0.33 (BEAST 0.545 / 0.328, P1 and P4 0.550 / 0.331, SPIDER and
TOMMY 0.53 / 0.30), i.e. a little brighter than linear because their dark
rows saturate at dark red/grey colours rather than black (rows 63 of TOMMY,
SPIDER1-3, FLAME, COLD, BEAST, P1 and P4 hold 3-14 dark colours; see the
table above for counts). The fog colour is black for the darkening tables.
**SATURATE is not a darkening table**: its best scalar `k` exceeds 1 (1.277
at s = 32, 1.425 at s = 48); it fits "move toward white" better
(`base + t*(255 - base)` with t = 0.090, 0.202, 0.425, 0.647, 0.860 at s =
8, 16, 32, 48, 63; mean error 10.8, 13.8, 14.8, 14.9, 9.5 at those rows).

## 4. TLU: translucency table

`TRANS` is 65,536 bytes: `tlu[256*i + j]`, a palette index, defined for
palette indices `i`, `j` in 0..254 (both are indices into the **same** base
palette). It gives the palette colour closest to a blend of colour `i` and
colour `j`.

`[data]` Measured: over 3,000 random pairs, `tlu[256*i + j]` matches the
palette entry nearest to `(2/3) * PAL[i] + (1/3) * PAL[j]` for 72.4 % of pairs
(mean RGB error 14.7); the weights 1/2 : 1/2 and 1/3 : 2/3 are worse (mean
error 27.3 and 49.7). A scan of the weight on `j` (using the nearest colour
under 30:59:11 channel weights, rounded `i + ((j - i) * w + 128) >> 8`)
peaks at `w = 90/256 = 0.352` with 82.6 % of all 255 x 255 entries equal to
the table, so the table is "about 65 % colour `i` plus 35 % colour `j`" but
not exactly regenerable from a published formula; copy the table.

Other facts `[data]`: `tlu[256*a + a] == a` for all 255 values of a < 255;
the table is not symmetric (63,610 of 65,536 index pairs differ from their
transpose); row 255 and column 255 are filler (255 is never blended; row 255
is 192 times 255 and 64 other values).

**Use** `[static]`: for a translucent draw the displayed index is
`tlu[256 * dest + texel]` where `texel` is the already-shaded palette index of
the source pixel (the `PLU` output) and `dest` the index already in the
frame; i.e. the **source contributes 1/3 and the destination 2/3** in the
normal mode. The reverse mode swaps the operands, `tlu[256 * texel + dest]`,
so the source contributes 2/3. Blood therefore has exactly two translucency
strengths, 1/3 and 2/3 of the source, both from this one table (the sprite
or wall "translucent" flag chooses normal, with the "reverse" flag it
chooses the reverse).

## 5. How a displayed colour is derived

For a tile pixel `p`, a surface with `pal`, `shade`, a distance term `d`, and
the current palette `Q` (section 2):

1. If `p == 255` and the tile is drawn masked (sprite, masked wall): not
   drawn. Otherwise continue (an opaque draw of 255 is shown as black).
2. `row = clamp((d >> 8) + shade, 0, 63)`; `index = PLU[pal][row][p]`
   (`pal` > 14 has no table in the extract).
3. Translucent draw: `index = tlu[256*dest + index]` (or the reverse).
4. `colour = Q[index]` (8-bit RGB), with entry 255 = black; then the screen
   tint (section 2), the GAMMA row at level 0 (identity), and the engine's
   brightness stage.

On the N64 the PLU stage of `pal` 0 can be replaced by vertex-colour scaling
(section 3.2 gives the errors). Every other `pal` changes colours at row 0
(section 3.1), so it needs its own palette (the architecture's plan: extra
palettes, not extra images) and then scaling on top; SATURATE moves toward
white, and several tables (BEAST, P1, P4, TOMMY, SPIDER1-3, FLAME, COLD) do
not converge to pure black at the dark end.

## 6. FLU: FOG.FLU

65,536 bytes = 256 rows x 256 (`[data]`). Row 0 is the identity map. Row
255 maps every index to 22 = (179,179,179) (grey). The rows group as
16 distance bands x 16 shades: the game's fog-mode lookup is
`row = min(distance >> 8, 15) * 16 + clamp(shade, 0, 15)`, entry
`[256*row + c]` (`[static]`). Measured on palette index 100 (`[data]`): within
band 0, rows 0-15 darken from (27,31,51) to (0,0,0); at shade 0 the colour
of bands 0, 1, 2, 3, ... is (27,31,51), (39,39,67), (55,55,63), (63,63,75), ...
and ends at the grey (179,179,179) in the last bands (rows 240-255 are all
(179,179,179)).

`[static]` The table is loaded only if a global fog-mode flag is true;
no game code sets that flag (it is only saved and restored with saved
games), and
the INI `Fog` key is parsed into the level record and never used. In the
original release fog mode is therefore dead: the FLU is **not** needed for
any map. The cook may skip it.

## 7. CLU: colour lookups

Three 256-byte tables `[data]`:

| name | min..max | distinct | referenced by the game |
|---|---|---:|---|
| RFIRE | 0..232 | 28 | yes: fire tile |
| INVERSE | 0..32 | 33 | no `[static]`: no lookup of it exists |
| FONT | 0..232 | 10 | no `[static]` |

* RFIRE: `[static]` the game animates tile 2342 (128 x 128) every few clock
  ticks from a procedural cellular fire simulation whose cells hold
  values 0..255; each output pixel of the tile is `RFIRE[cell]` (a palette
  index). `[data]` Entries 0-35 are 0; the 28 distinct output values are
  0, 30, 31, 79, 136-139, 144-148, 154, 155, 180, 183, 208, 209, 214-218,
  221-223, 232, in non-monotone order (it follows the palette's colour
  ramps), and the last entries are 31. The cook can treat tile 2342 as a
  dynamic tile and keep RFIRE.
* INVERSE (0..32), FONT (0 then 144..232): present in the archive, unused.

## 8. GAMMA.DAT (resource DAT `GAMMA`)

4,096 bytes = 16 rows x 256 `[data]`. Row `k` (0..15) maps an 8-bit channel
value to an 8-bit value: `gamma[256*k + v]`. Row 0 is the identity (0..255
for v = 0..255). Rows are monotone non-decreasing; row 1 maps v = 63 -> 71,
64 -> 72, 128 -> 136, 255 -> 255; row 8: 63 -> 117, 64 -> 118, 128 -> 173,
255 -> 255; row 15: 63 -> 145, 64 -> 146, 128 -> 193, 255 -> 255 (row 15
reads 242 at v = 224..226, so the curve is not smooth at the top; only row 12
ends below 255, at 254: `gamma[256*12 + 255] = 254`;
number of distinct output levels over v = 64..255: 192 for row 0 falling to
110 for row 15). `[static]` the game number of levels is `size / 256 = 16`.
In the shipped game's palette path the level used is always 0
(identity), so GAMMA is not needed for a 1:1 picture; if the port offers a
brightness option, rows 1-15 are the original curve.

## 9. Acceptance checks for a reader

1. 5 PAL x 768, 15 PLU x 16,384, 1 FLU x 65,536, 1 TLU x 65,536, GAMMA 4,096,
   and three CLU x 256 are found and sized exactly.
2. `PLU[NORMAL]` row 0 is the identity and row 63 is all 0.
3. `PAL[INVULN1] == PAL[BLOOD]` byte for byte; BLOOD has 64 distinct
   channel levels.
4. `TLU[256*a + a] == a` for a in 0..254.
5. GAMMA row 0 is the identity; every row is monotone.
