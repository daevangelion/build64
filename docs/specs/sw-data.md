# Shadow Warrior: data facts for the cook

Scope: what the cook needs to know about Shadow Warrior's data (D28) that is
set by the game rather than stored in the files. Written by Main from the
game reference and the engine the game was released with, in answer to
SwCook's questions of 2026-12-05. Tags as in `docs/PROVENANCE.md` 6.

## 1. Sky and visibility at map start

- The map files carry no sky or visibility fields. At every map start the
  game sets: sky tiles per panorama `1 << 0` (one tile), every sky tile offset
  0, sky type 1, sky vertical offset 0, sky vertical scale 8192 [static].
  A map's sky marker then sets the tiles per panorama to `1 << lotag`
  [oracle pic/*/poses.txt]: `lotag` 1 in most maps, 2 in a few [data].
  Values per map: `sw-cook.md` 7; the sky picture: `sw-view.md` 6
  (SpecSwView, 2026-12-05).
- **Visibility** comes from the map: if sector 0's `extra` field is not -1,
  the map's visibility is that value and sector 0's `extra` is then set to 0
  for play; otherwise the visibility is 512, the engine's default [static].
  The cook reads `extra` from the map and stores the result in the core
  header.

## 2. Palette lookups (`pal`)

- SW ships no lookup file. The game builds its `pal` tables at boot from its
  own remap tables and fog colours [static]. The pal numbers it builds are 0
  to 11, 13 to 15, 16 to 30 (15 colour maps used for players and other
  things) and 32 (night-vision highlight); 12 and 31 are not built [static].
- The finished tables are measured from the oracle, not rebuilt by the cook:
  OracleSW exports them to `$B64_WORK/data/sw-derived/palookup.bin`
  [oracle]. Layout, all integers little-endian:

  | Offset | Size | Field |
  |---|---|---|
  | 0 | 4 | magic `SWPL` |
  | 4 | 2 | rows per table (32) |
  | 6 | 2 | table count N |
  | 8 | N x (2 + rows x 256) | per table: `pal` number (u16), then its rows, row 0 first |

- Measured (OracleSW, 2026-12-05): 31 tables, `pal` 0-11, 13-30 and 32,
  254,022 bytes; the `pal` 0 table equals `PALETTE.DAT`'s shade table; SW,
  Twin Dragon and Wanton Destruction build identical tables. The
  translucency table is `transluc.bin` next to it (65,536 bytes, equal to
  the last 64 KiB of `PALETTE.DAT`). Hashes are in `manifest.json` in the
  same directory [oracle].
- The port makes the same two files itself: `make sw-derived OUT=DIR
  [SW_GRP=FILE]` runs the game's `InitPalette` (colormap.c, built with
  `SW_DERIVED`, driven by `game/sw/tool/derived.c`) over the lookup maker
  `game/sw/tool/lookup.c`, written from 2.1, on a GRP's `PALETTE.DAT` and
  checks both against the hashes above; the
  registered, shareware and Wanton Destruction GRPs give them byte for
  byte. `tools/build.py` makes them so for the shareware cart.

### 2.1 How a table is built (for a cook-time export)

Main, 2026-12-06, so a tool can rebuild `palookup.bin` from a GRP's
`PALETTE.DAT` instead of the measured file. All facts [static].

- **Inputs.** The palette P: 256 colours (r, g, b), each 0..63, the first
  768 bytes of `PALETTE.DAT`. The base table T0 (`pal` 0): its 32 shade
  rows of 256 entries. For each other `pal`, the game supplies a remap M
  (256 palette indices) and a fog colour F = (f_r, f_g, f_b), each 0..63.
- **Fog (0,0,0).** Row s, entry j is T0[s][M[j]].
- **Any other fog.** Row s (0..31), entry j is C(t), with p = P[M[j]] and,
  per channel, t_c = p_c + floor((f_c - p_c) * 2048 * s / 65536), the
  floor rounding towards minus infinity.
- **Closest colour C(t).** Weights (w_r, w_g, w_b) = (30, 59, 11), set when
  the palette is loaded [static]; the game's own call setting (1, 1, 1) is
  compiled out (`#if 0` in its palette setup) [static], and SwLookup's fit
  to the export finds (30, 59, 11) the only weights that reproduce the fog
  tables [measured]. Distance d(t, c) = w_r(t_r - c_r)^2 +
  w_g(t_g - c_g)^2 + w_b(t_b - c_b)^2.
  - Cell of a colour or target x: L(x) = 64*(x_r div 8) + 8*(x_g div 8) +
    (x_b div 8). The near set N(t) is the palette colours c whose L(c) -
    L(t) is one of the 27 values 64a + 8b + e, a, b, e in {-1, 0, 1}. It is
    the linear cell number that counts, so neighbours wrap across rows
    (offset -1 from a cell with x_b div 8 = 0 reaches the previous green
    row's last cell).
  - Bound B(t) = 1 + the least over the three channels of
    w_c * (8 + q[t_c mod 8])^2, with q = 0, 1, 2, 3, 4, 3, 2, 1.
  - If some c in N(t) has d(t, c) < B(t), C(t) is the one with the least d.
    Ties go to the colour met first in this order. Cells come by the offset
    code k = 9(a+1) + 3(b+1) + (e+1): first k = 13 (the target's own cell),
    then k = 25 down to 14, then k = 26, then k = 12 down to 0. Within a
    cell, colours come by ascending palette index.
  - Otherwise C(t) is the colour with the least d over all 256. Ties go to
    the highest palette index.
- **Check.** The export must equal the measured file byte for byte for
  SW, shareware SW and WT; a changed `PALETTE.DAT` must fail its hash.

## 3. Shade rows

`PALETTE.DAT` has 32 shade rows. The row rule is Blood's
(`docs/formats/src-palette.md` 3) with the last row at 31: row =
clamp((distance term >> 8) + shade, 0, 31). There is no halving; shades of
31 or more give row 31 [oracle `fixtures/sw/shade/bullet.shaderow`: `$BULLET`
wall 1978, distance row 20, 16 shades from -128 to 127, row = clamp(20 +
shade, 0, 31) at all 16].

## 4. Irregular walls

These are cooked as they are, without repair [data for the defects; static
for the tolerance]:

- `$YAMATO` wall 862 (both GRPs): no wall points to it, and it duplicates 863.
- WT `$AUTO` wall 426: `nextwall` 447.
- WT `$BATH` walls 108-115 and 118-123: the loop of sector 14, whose
  `nextwall`s point into walls 1504-1517 (`nextsector` 223). Measured by
  SwCook (2026-12-05); the first version of this spec named only wall 108.

The original engine plays these maps with them. The engine must therefore
tolerate a wall that no other wall points to, and a `nextwall` whose end
points are not the reverse of the wall's. The cook lists these walls by map
and wall in its report and has a test that they survive the cook unchanged.

**A `pal` with no table** (maps use `pal` 12, which the game never builds)
draws as `pal` 0 [static]. The cook judges such tiles under `pal` 0.

## 5. Sounds

The sound table (sound id to VOC name, pitch range, priority, loop) is game
code and stays on the game side (`game/sw`). The cook writes a **name-keyed
sample directory**: one record per distinct VOC, keyed by its upper-case 8.3
name, with the rate rule Blood's cook uses. Twin Dragon's loose VOCs replace
same-named entries for cart 1's Twin Dragon set. The game looks samples up by
name.

## 6. Maps per game

| Game | Level table | Files |
|---|---|---|
| Shadow Warrior | 22 levels: `$BULLET $DOZER $SHRINE $WOODS` (shareware episode), `$WHIRL $TANK $BOAT $GARDEN $OUTPOST $HIDTEMP $PLAX1 $BATH $AIRPORT $REFINER $NEWMINE $SUBBASE $ROCK $YAMATO $SEABASE $VOLCANO $SHORE $AUTO`; multiplayer: `TANK $DMWOODS $DMSHRIN $RUSH` (deathmatch), `SHOTGUN $DMDROP` (capture the flag) | Shadow Warrior cart: all 28 maps of `SW.GRP` [static] |
| Twin Dragon | the same 28 level slots; its 16 maps in `dragon/` replace the same-named SW maps, and the other 12 slots play SW's own maps (the reference runs Twin Dragon as SW with the add-on's files first [oracle `tdwhirl` manifest]) | Twin Dragon cart: all 28 slots, its 16 maps plus SW's 12 it does not replace (D28, three carts) |
| Wanton Destruction | the same file names, from `WT.GRP` | Wanton Destruction cart: the 28 table maps, plus `WDCTF WDDM01 WDDM02 WDDM03`, which the table does not name, carried as user maps (32 in all) |

The table also names `TITLE.MAP`, which neither GRP holds. The game's title
screen works without it.

## 7. Music

When music starts, stops and changes: `sw-audio.md` 6.

The CD track for each level slot is [static]:

| Level slot | Track |
|---|---|
| title (0) | 2 |
| shareware levels 1-4 | 4, 9, 12, 10 |
| levels 5-22 | 5, 6, 8, 11, 12, 5, 10, 4, 6, 9, 7, 10, 8, 7, 9, 10, 11, 5 |
| multiplayer 23-28 | 11, 8, 7, 13, 5, 6 |
| boss fight | 13 |
| level end | 3 |
| credits | 14 (2 if absent) |

Online play on slot 0 picks one of the tracks for slots 4 to 13 at random.
All 13 tracks (2 to 14) are used, so both carts carry all 13.

## 8. Static sectors

SW's static-sector rule is rule S, `docs/specs/sw-static.md` (zero misses on
all 76 maps against the oracle). Main's rulings (2026-12-06): the cook lists
a sector by the rule's **listed** bit (geometry, texture, shade and pal all
still), written in rule B's two-bit format, so the engine's list path is
unchanged. Listing by the geometry-still bit (about 10% more sectors) and
listing overlap-view sectors (`over_sects`, 3.3% more) wait for a measured
need.
