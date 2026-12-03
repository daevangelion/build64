# Sizing: tiles for the RDP, and sound effects

Status: revision 1 (CookTiles, 2026-11-18). Clean side. Measured from the
data extract with the cook's own readers; numbers and conclusions only (the
pictures behind them are game data and live in
`$B64_WORK/evidence/m0/CookTiles/`). Decision D12 and
`../architecture.md` sections 4.3, 4.4 and 5 "Tiles" are what this answers.

Reproduce (repository root; the study takes 5.5 min in full on 10 cores,
2 min with `--no-pairs` and no sheets):

```
python3 -m tools.cook.inventory
python3 -m tools.cook.tilestudy --out $B64_WORK/evidence/m0/CookTiles/run --sheets 4,5,6,8
python3 -m tools.cook.tilemask
python3 -m tools.cook.sndsize
```

Two independent full runs gave the same result digest (sha256
`f5854ccb24fa…e43d1` over every tile's fits). The inventory agrees with
`src-*.md` on 173 of 179 stated quantities; the other 6 are errors in the
specs' text, reported to their owner.

## 1. What was measured

**Tiles.** 4,509: the 4,417 of the Blood set plus the 92 Cryptic Passage
tiles that differ from the Blood tile of the same number (the cart carries
both games). 27,892,324 source texels, 17,142,435 of them opaque. 3,644
tiles have transparent texels (index 255); in every one of them at least
1 % of the texels are transparent (1-10 %: 48 tiles, 10-50 %: 1,733, over
50 %: 1,863), so transparency is always real coverage, never a stray pixel.
5 tiles have no opaque texel (4096, 4192, 4288, 4384, 4480) and cook to
nothing. Colours used per tile: 1-15: 910 tiles, 16-32: 949, 33-64: 1,247,
65-128: 1,279, more: 119.

**Lookups.** The base palette (PLU 0 at shade 0 is the identity) and PLU
1-14 at shade 0. Shade is not baked.

**Error metric.** CIE76: Euclidean distance in CIELAB (D65) between the
source colour, read as sRGB, and the colour the RDP shows, which is 5 bits
per channel expanded by bit replication. CIELAB rather than a pure
cube-root space because its linear toe keeps near-black differences small;
most of this art is dark. Per tile and encoding, over the **opaque** texels
only: mean, 95th percentile, 99th percentile, maximum. One number per tile:

    error = max(mean, p95 / 2, p99 / 3)

so a limit L means mean <= L, 95 % of the texels within 2L and 99 % within
3L. The percentile terms are what stops an encoding from dropping a small
accent colour. The 5-bit channels are part of the error everywhere: CI8,
which is otherwise exact, has a mean tile error of 1.48 (worst tile 3.70,
worst single colour 5.14). That is the floor; an encoding no worse than CI8
is always accepted.

**Candidates.** An encoding is a function of the source index (no dither),
so every fit works on the tile's index histogram and the whole study is
exact, not sampled.

| format | bits | TMEM per load | fitted as |
|---|---:|---:|---|
| I4 / I8 | 4 / 8 | 4,096 B | opaque tiles; intensity through a ramp `lo + (hi - lo) * I`, modelled as the combiner computes it, `lo + (((hi - lo) * I8 + 128) >> 8)`, then truncated to 5 bits; ends fitted by alternating nearest-level assignment (CIELAB) and least squares (RGB) |
| IA4 / IA8 | 4 / 8 | 4,096 B | tiles with transparency: 3 or 4 bits of intensity (8 or 16 levels), alpha from index 255 |
| CI4 | 4 | 2,048 B | 16 entries (15 + a transparent one), weighted k-means in CIELAB |
| CI8 | 8 | 2,048 B | exact |

Ramps were fitted in two variants: free `lo` and `hi` (needs a second
combiner cycle for the shade multiply), and `lo` = black (texel times
vertex colour, one cycle). CI4 and CI8 were fitted for two storage
designs: **own palettes** (an RGBA5551 palette per tile and per palette
swap, the architecture outline) and the **tile store** the renderer lead
is building (every lookup is one resident 256-entry palette; a CI8 tile
keeps its source indices and has no palette of its own; a CI4 tile's 16
entries are source palette indices, stored as a 16-byte map, so any palette
swap is 16 reads and needs no cooking per swap).

**Cost.** Cart bytes of a tile = texel rows at TMEM pitch (each row padded
to 8 bytes, as the RDP loads it) + palette, index map or ramp colours,
padded to 16. Pieces = full-width row strips of `floor(TMEM / pitch)` rows
(the rule of libdragon's `rdpq_tex.c`); a row always fits, so no tile needs
a vertical cut.

## 2. Findings

1. **The bytes are in 4 bits against 8 bits, not in intensity against
   palette.** Every tile in CI8 is 27.4 MiB and 16,394 pieces, more than
   the 26 MiB row. Every tile in CI4 is 14.2 MiB. The limit decides where
   between the two the cart lands.
2. **Intensity ramps buy almost nothing.** With own palettes at limit 4,
   1,101 tiles (24 % of the tiles, 11 % of the texels) are within the limit
   as a ramp, 950 of them with `lo` = black. Against the same tiles in CI4 they
   save 26,864 bytes (the palettes) and 318 of 11,442 pieces (199 tiles
   need fewer pieces because a ramp may fill all 4 KiB of TMEM), and their
   mean error rises from 1.26 to 2.14. A CI4 palette can hold any 16
   colours of a ramp, so CI4 is never worse than I4 or IA4 at equal fitting
   effort. In the tile store, where a ramp tile must carry a ramp per
   lookup, ramps cost 114,064 bytes more than CI4 instead.
3. **I8 and IA8 are never chosen**: wherever they are within a limit, CI4
   is too, at half the texel bytes. Forcing the outline's order (I8/IA8
   before CI4) at limit 4 moves 128 tiles to them and costs 365,328 bytes.
4. **The art is not mostly one hue.** 921 tiles (20 %) are exact in CI4
   (at most 16 colours); half the tiles use more than 42 colours.

The renderer lead has taken 2 and 3 as the basis for the tile store:
**CI4 (16 source indices) and CI8 (source indices) only, no ramps.** That
is the headline design below; ramps are kept as the measured, rejected
alternative.

## 3. Trade-off

Tile store (CI4 by source index, CI8 raw), base palette:

| limit | CI4 | CI8 | cart bytes | MiB | of all-CI8 | of all-CI4 | pieces |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 3 | 2,649 | 1,855 | 22,539,984 | 21.50 | 78.5 % | 151.5 % | 13,435 |
| **4** | **3,513** | **991** | **19,267,664** | **18.38** | **67.1 %** | **129.5 %** | **11,821** |
| 5 | 3,995 | 509 | 17,352,240 | 16.55 | 60.5 % | 116.6 % | 10,855 |
| 6 | 4,391 | 113 | 15,529,632 | 14.81 | 54.1 % | 104.4 % | 9,949 |
| 8 | 4,501 | 3 | 14,896,384 | 14.21 | 51.9 % | 100.1 % | 9,634 |
| all CI8 | 0 | 4,504 | 28,699,488 | 27.37 | 100 % | | 16,394 |
| all CI4 | 4,504 | 0 | 14,878,640 | 14.19 | | 100 % | 9,626 |

All CI4 regardless of error: median tile error 2.72, 90 % of tiles within
5.11, 99 % within 6.45, worst 9.71.

Rejected alternative, own palettes with ramps (cheapest first: I4/IA4, CI4,
I8/IA8, CI8):

| limit | I4 | IA4 | CI4 | I8 | IA8 | CI8 | cart bytes | MiB | pieces |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 3 | 197 | 740 | 1,764 | 0 | 0 | 1,803 | 22,638,592 | 21.59 | 13,088 |
| 4 | 249 | 852 | 2,453 | 0 | 0 | 950 | 19,371,584 | 18.47 | 11,442 |
| 5 | 320 | 1,021 | 2,761 | 0 | 0 | 402 | 17,028,544 | 16.24 | 10,131 |
| 6 | 421 | 1,232 | 2,793 | 0 | 0 | 58 | 15,339,440 | 14.63 | 9,088 |
| 8 | 623 | 1,759 | 2,119 | 0 | 0 | 3 | 14,915,632 | 14.22 | 8,280 |
| 5, ramps 4 | 249 | 852 | 3,001 | 0 | 0 | 402 | 17,033,072 | 16.24 | 10,310 |

(all CI8 with own palettes 29,167,248 bytes, all CI4 14,950,704). Source
indices instead of free palettes cost CI4 41 tiles at limit 4 (950 -> 991
in CI8) and replace 279,572 bytes of palettes and ramp colours by 56,208
bytes of index maps.

## 4. Recommended limit: 4

Chosen by looking, not by the numbers: contact sheets of the 40 worst and
40 typical accepted tiles per format at limits 4, 5, 6 and 8 (source
beside every encoding with its error), and 3x enlargements of the worst
accepted tiles.

| limit | CI4, worst accepted | ramps, worst accepted (rejected design) |
|---:|---|---|
| 4 | same picture at 1x; at 3x a little coarser in soft gradients (tiles 832, 3751, 1493). Nothing a player would name | hue and structure kept (70, 130, 340, 364); 8-level IA4 shows faint banding on skin (3225) |
| 5 | bands in skin and cloth gradients at 3x; trousers of 1191 lose their green (3613, 1191, 1251) | first real damage: speckled or flattened low-contrast texture (1123, 286, 2209) |
| 6 | clear posterising, one hue replacing another in clothing (1401, 1571, 1388) | hues lost: grey iron bars turn brown (137), a sky's grey half turns brown (3678), crates gain dark speckle (452, 462) |
| 8 | broken: a painted face becomes blotches (Cryptic 4065), a window's colours merge (264), the 180-colour gib piles are coarse (866-868) | accents gone: rust, lava and rock take the tile's main hue (11, 232, 794, 2504) |

At 4 the worst accepted tile is hard to tell from CI8; at 5 the worst ones
show at close range. The cart does not need more than 4: 18.38 MiB is 71 %
of the 26 MiB row. The pressure is the 1,152 KiB tile cache, so limit 5 for
CI4 is the measured fallback if the cache needs it: 16.55 MiB, 509 tiles in
CI8 instead of 991, 966 fewer pieces, with the visible cost in the row
above.

**At limit 4, tile store:**

| format | tiles | source texels | cart bytes | pieces | median error | worst |
|---|---:|---:|---:|---:|---:|---:|
| CI4 | 3,513 (77.9 %) | 19,050,705 | 10,134,448 | 6,845 | 2.35 | 4.00 |
| CI8 | 991 (22.0 %) | 8,841,338 | 9,133,216 | 4,976 | 1.86 | 2.57 |
| none | 5 | 281 | 0 | 0 | | |
| **total** | **4,509** | | **19,267,664 (18.38 MiB)** | **11,821** | | |

Blood set 17,802,448 bytes, Cryptic Passage replacements 1,465,216. Of the
total, 19,201,928 are texel rows (800,831 of them the padding of rows to 8
bytes, 4.2 %), 56,208 the CI4 index maps, 9,528 padding to 16. One index
map per tile is counted; a map at the head of every CI4 piece would add
53,312. A mean cooked tile is 4,278 bytes: the tile cache holds about 276
of them.

Worst accepted (error; mean, p95, p99): CI4 3751 (4.0; 3.0, 7.3, 12.0),
3884, 3939, 1091, 1897, 1493, 832, 3589. CI8 (the floor): Cryptic 4019
(2.6), 1136, 1721-1724, 3402 (2.5).

## 5. Palette swaps

A swap reuses the tile's texels. With own palettes it refits the palette;
in the tile store it reads another global palette through the same 16
indices. Either way the texels were clustered for the base palette, and a
PLU that sends two colours of one cluster to different places breaks the
cluster. Tile store, limit 4:

| PLU | name | tiles whose base choice stays within 4 | if fitted for base + this PLU together: CI4 / CI8 | MiB |
|---:|---|---:|---:|---:|
| 1 | SATURATE | 4,320 (95.9 %) | 3,457 / 1,047 | 18.64 |
| 2 | BEAST | 2,713 (60.2 %) | 2,883 / 1,621 | 20.59 |
| 3 | TOMMY | 2,966 (65.9 %) | 3,030 / 1,474 | 20.14 |
| 4 | SPIDER3 | 2,935 (65.2 %) | 2,853 / 1,651 | 20.70 |
| 5 | GRAY | 3,834 (85.1 %) | 3,187 / 1,317 | 19.58 |
| 6 | GRAYISH | 3,122 (69.3 %) | 3,092 / 1,412 | 19.90 |
| 7 | SPIDER1 | 3,275 (72.7 %) | 3,201 / 1,303 | 19.50 |
| 8 | SPIDER2 | 2,696 (59.9 %) | 2,848 / 1,656 | 20.81 |
| 9 | FLAME | 2,446 (54.3 %) | 2,736 / 1,768 | 21.24 |
| 10 | COLD | 3,109 (69.0 %) | 2,935 / 1,569 | 20.46 |
| 11 | P1 | 3,158 (70.1 %) | 3,184 / 1,320 | 19.66 |
| 12 | P2 | 3,162 (70.2 %) | 3,033 / 1,471 | 20.14 |
| 13 | P3 | 3,169 (70.4 %) | 3,205 / 1,299 | 19.54 |
| 14 | P4 | 3,163 (70.2 %) | 3,217 / 1,287 | 19.51 |

The last two columns are the upper bound for one swap: every tile of the
game shared between the base palette and that PLU (`tilefmt.analyse(...,
fit_with=(0, k))`). If every tile had to hold under all 15 lookups: 25.66
MiB with texels fitted for the base palette (CI4 1,206, CI8 3,298), 24.93
MiB fitted for all together (CI4 1,583, CI8 2,921). CI8 is always exact
under any swap. So swaps work as palettes, not images, **provided the cook
knows which lookups each tile is drawn with** and fits (or promotes to
CI8) for those; a tile cooked for the base palette alone is outside the
limit under a given PLU for 4-46 % of tiles. The real cost is far below
the bounds: swaps apply to few tiles. It needs the tile-by-lookup table
from the maps and from the game's tables (section 9, question 1).

With own palettes a swap costs 32 bytes (CI4) or 2 bytes per colour (CI8,
mean 202); in the tile store it costs nothing.

## 6. TMEM pieces

Pieces per tile at native size, limit 4, tile store (CI formats: 2 KiB of
texels per load):

| | tiles | 1 | 2 | 3-4 | 5-8 | 9-16 | 17+ | pieces | max |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| CI4 | 3,513 | 2,042 | 616 | 678 | 163 | 6 | 8 | 6,845 | 17 |
| CI8 | 991 | 115 | 134 | 317 | 301 | 113 | 11 | 4,976 | 34 |
| all | 4,504 | 2,157 | 750 | 995 | 464 | 119 | 19 | 11,821 | 34 |
| all CI8 | 4,504 | 1,601 | 709 | 945 | 952 | 272 | 25 | 16,394 | 34 |
| all CI4 | 4,504 | 2,284 | 924 | 998 | 273 | 13 | 12 | 9,626 | 17 |

48 % of the tiles are one load, 65 % at most two; 1,597 need more than
two, 602 more than four, 138 more than eight. One shared row at every seam
(needed if strips are to filter into each other) makes it 12,580 pieces
and 783,840 bytes more. Rejected design for comparison: ramps in 4 KiB
loads brought the total to 11,442.

Dimensions that are not a power of two (it matters only for tiles that
repeat, which is map knowledge):

| tiles | n | width not 2^k | height not 2^k | neither | both 2^k |
|---|---:|---:|---:|---:|---:|
| all | 4,509 | 3,291 | 3,476 | 3,076 | 818 |
| no transparent texel (walls, floors, skies, screens) | 865 | 126 | 214 | 108 | 633 |
| with transparent texels (sprites, masked walls) | 3,644 | 3,165 | 3,262 | 2,968 | 185 |

### Downscale candidates

602 tiles need more than 4 pieces (425 CI8, 177 CI4). Halving the longer
side until at most 4 pieces remain, staying in the tile's own palette
indices (`tilescale.resample`), and measuring against the source at its
own size with bilinear enlargement:

| area kept | tiles | error added, median of tile means | median p95 | worst tile mean |
|---|---:|---:|---:|---:|
| 1/2 | 446 | 5.06 | 14.21 | 12.29 |
| 1/4 | 135 | 7.95 | 19.01 | 20.89 |
| 1/8 or less | 21 | 9.95 | 26.04 | 15.17 |

**Halving a tile once costs more than the whole format limit** (5.1
against 4), so size is the last thing to give up, and only where piece
count forces it. (The measure is harsh on purpose: it compares at the
source's own size. A wall seen at half size on a 320 x 240 screen loses
less.) The candidates fall into four groups:

| group | tiles | native | cook to | note |
|---|---:|---|---|---|
| full-screen pictures (2044, 2046, 2049-2052, 2518, 2570, 2571, 2574, 2592, 2593; 2200 is 320 x 56) | 14 | 17 pieces CI4, 34 CI8 | keep | drawn in 2D as strips; no reason to shrink |
| 64 x 400 (2500-2515, 3491-3506, 3678-3693), opaque | 48 | 7 pieces CI4 | 64 x 200: 4 pieces | added error 2.94 median: the cheapest group to halve |
| Cryptic Passage 256 x 256, 256 x 128, 128 x 256 | 21 | 16-32 pieces | 128 x 128 or 64 x 64 | added error 6-15: paintings and signs, the costliest to shrink |
| the rest, median 116 x 124, mostly large sprites in CI8 | 519 | 5-15 pieces (200 need 5, 103 need 6) | one halving of the longer side | added error about 5 |

The full list with cooked size and added error per tile is
`downscale-over-4.csv` in the evidence directory.

## 7. Cook options measured (limit 4, tile store)

| option | effect |
|---|---|
| crop tiles with transparency to the bounding box of their opaque texels | keeps 97.5 % of the texels; saves 378,656 bytes (2 %). Not worth a crop rectangle per tile |
| store identical tiles once | 96 redundant copies, 43,696 bytes |
| byte-tight rows instead of 8-byte rows | 800,831 bytes, but then a row is not what the RDP loads (4.4) |
| CI4 texels in 3,968 bytes of TMEM with the 16-entry TLUT in the last 128 | 5,093 CI4 pieces instead of 6,845. **Not verified on hardware or ares**; libdragon assumes 2,048 |
| I4 / IA4 for tiles with one hue | see section 2: 318 pieces, at a second combiner cycle or a ramp per lookup |

### Opacity masks

For the question "is texel (x, y) of tile t opaque" when the texels are not
resident (`python3 -m tools.cook.tilemask`; exact encodings only). All
3,615 Blood-set tiles with a transparent texel (19,669,773 texels), then
the 29 Cryptic Passage variants:

| encoding | Blood set bytes | bits per texel | Cryptic variants |
|---|---:|---:|---:|
| bitmap, rows padded to a byte | 2,556,319 | 1.040 | 91,632 |
| bounding box + bitmap of the box | 2,554,089 | 1.039 | 61,246 |
| per-row runs, u16 offset per row | 1,396,820 | 0.568 | 20,186 |
| per-column runs, u16 offset per column | 1,279,188 | 0.520 | 18,736 |
| per-row runs, one count byte per row | 1,156,050 | 0.470 | 16,178 |
| per-column runs, one count byte per column | 1,053,276 | 0.428 | 14,774 |
| smallest of these per tile + 1 tag byte | 896,250 | 0.365 | 12,585 |

No exact encoding makes the whole game's masks resident (0.9-2.5 MiB of a
4 MiB machine): masks have to be per map or travel with the tile. The
per-map figures are the map slice's (`python3 -m tools.cook.mapmasks`).

## 8. Sound effects

`python3 -m tools.cook.sndsize`. Every referenced RAW once (a RAW played
at two rates counts at the lower one), 16 bytes of header per sample,
padded to 16. **VADPCM, not IMA**: the mixer of the pinned SDK plays VADPCM
from its compressed frames in the RSP mixer (libdragon fork `ef443550`,
`WAVEFORM_FORMAT_VADPCM`), with 4, 3 or 2 residual bits: a frame is 16
samples in 9, 7 or 5 bytes, plus a 128-byte predictor codebook per sample.
IMA would be exactly 4 bits per sample, 11 % smaller than 4-bit VADPCM, and
would need a new decoder on the CPU.

| class | samples | sample count | seconds | PCM 8-bit | VADPCM 4-bit | VADPCM 3-bit | VADPCM 2-bit |
|---|---:|---:|---:|---:|---:|---:|---:|
| 11,025 Hz | 520 | 11,244,180 | 1,019.9 | 11,255,168 | 6,404,848 | 4,998,960 | 3,593,152 |
| 22,050 Hz | 267 | 16,349,792 | 741.5 | 16,355,712 | 9,238,064 | 7,194,096 | 5,150,080 |
| 22,050 Hz class stored at 11,025 | 267 | 8,174,936 | 741.5 | 8,180,928 | 4,639,776 | 3,617,776 | 2,595,568 |
| WAV `LOGO`, `GT` | 2 | 561,783 | 37.5 | 561,824 | 316,304 | 246,080 | 175,856 |
| unreferenced RAW (dropped) | 3 | 147,429 | 13.4 | 147,504 | 83,408 | 64,960 | 46,528 |

Against the 12 MiB effects row (12,582,912 bytes), the two rate classes
together:

| plan | PCM 8-bit | VADPCM 4-bit | VADPCM 3-bit | VADPCM 2-bit |
|---|---:|---:|---:|---:|
| source rates | 26.33 MiB (219 %) | **14.92 MiB (124 %)** | 11.63 MiB (97 %) | 8.34 MiB (69 %) |
| 22,050 Hz class at 11,025 Hz | 18.54 MiB (154 %) | 10.53 MiB (88 %) | 8.22 MiB (68 %) | 5.90 MiB (49 %) |

**4-bit ADPCM at source rates does not fit the row** (and neither does IMA:
13.2 MiB). What fits: 3-bit VADPCM at source rates (97 %, no headroom), or
4-bit with the 22,050 Hz class resampled to 11,025 Hz (88 %), or moving
about 3 MiB of the tile row's slack (7.6 MiB at limit 4) to effects and
keeping 4 bits at source rates. The quality of 3-bit and 2-bit residuals on
this 8-bit material was not measured; that is the audio lead's listening
test (M4).

## 9. Open questions for the renderer lead

1. **Tile-by-lookup usage.** Which PLUs each tile is drawn with (maps:
   sector, wall and sprite `pal`; game: actor recolours, team colours).
   The cook needs it to fit CI4 for those lookups together or promote to
   CI8 (section 5). Until it exists, tiles are fitted for the base palette.
2. **Which tiles repeat** (wall, floor, ceiling use in any map): only
   those need a power-of-two size; 126 widths and 214 heights of the 865
   opaque tiles are not one. `tilescale.resample` keeps the result in the
   tile's own indices.
3. **Filtering across strips.** Point sampling needs nothing. Bilinear
   across a seam needs a shared row: +783,840 bytes, +759 pieces.
4. **Piece budget per frame.** 1,597 tiles need more than two loads. Is
   the answer more triangles (one band per piece), a cap with downscaling
   (section 6, and what it costs), or the 64 x 400 group only?
5. **CI4 in 3,968 bytes of TMEM** (TLUT in the last 128 bytes): 1,752
   fewer pieces if the hardware and ares allow it. Needs one cart test.
6. **Dither.** Not studied. An ordered dither in the cook would hide CI4
   banding at limit 5 at no byte cost, but an encoding would no longer be
   a function of the source index, and the error metric here would not
   see the gain.
7. **Shade.** Errors are at shade 0. The darker rows of a PLU are not a
   scaled row 0 (`src-palette.md` 3.2); what vertex colour does to 5-bit
   palette entries was not measured here.
8. **Opaque draws of tiles with transparent texels** show index 255 as
   black: true in the tile store if entry 255 of every global palette is
   black with alpha 0.
9. **Run-time tiles**: 2342 (fire, 128 x 128) is in the study as an
   ordinary tile (CI4) but is rewritten during play; 4077-4079 are not in
   the Blood set. They need a store entry that is not cooked texels.

## 10. Not verified

- Nothing here ran on the cart or in ares. The ramp and 5-bit truncation
  model is from public RDP documentation, not a measurement of the
  emulator; the piece rule is libdragon's, not a load test.
- The error metric and the limit were judged on a desktop screen from
  contact sheets and 3x enlargements, not through the N64's video output
  or with filtering, shade or fog.
- Tile and lookup use per map (questions 1, 2), so every swap figure is a
  bound, not the cart's number.
- VADPCM sizes are arithmetic from the frame layout; no file was encoded.

## 11. The whole-game store by use, and at reduced size (M6)

`python3 -m tools.cook.artbudget --out DIR [--sheets]` (1.7 min; two runs
gave the same per-tile table). The store of `n64-tiles.md` version 6 for
both tile sets, rebuilt by the pack cook's own rules: 5,267 cooked tiles,
12,352 pieces, 20,763,424 bytes (the pack's 21,330,112 less the voxel
impostors). A tile's use is taken from data only: the maps (surfaces, sky,
placed sprites by status list, less the logic sprites the game hides),
every SEQ (blocks from id 4096: monsters and player; below: effects) and
QAV (ids below 256: weapons), the front end's tables, the HUD tiles of
`blood-view.md` 5, and the sprites alive in the oracle's 80 key-record
files. A cooked tile counts once, under its first owner.

| use | cooked tiles | bytes | pieces | at half size: bytes | pieces | error added (median) |
|---|---:|---:|---:|---:|---:|---:|
| world surfaces | 857 | 2,010,416 | 857 | 788,928 | 857 | 5.6 |
| sky | 69 | 197,680 | 90 | 73,376 | 69 | 5.1 |
| actors (frames and views) | 1,666 | 11,415,120 | 6,420 | 2,895,440 | 2,235 | 6.3 |
| pickups | 62 | 54,192 | 68 | 13,616 | 62 | 7.5 |
| decor sprites | 1,058 | 3,712,336 | 2,264 | 915,216 | 1,175 | 6.3 |
| effects | 339 | 631,296 | 528 | 174,320 | 359 | 5.8 |
| weapons and HUD | 262 | 687,648 | 507 | 180,240 | 283 | 5.7 |
| fonts, front-end pictures | 329 | 136,096 | 378 | 39,216 | 335 | 12.3 |
| QAV 256+ (PC help, credits, menu) only | 52 | 363,744 | 217 | 93,152 | 83 | 6.1 |
| named by no map of its set, SEQ, QAV, front end, oracle record | 573 | 1,554,896 | 1,023 | 403,616 | 599 | 5.7 |
| **total** | **5,267** | **20,763,424** | **12,352** | **5,577,120** | **6,057** | |

Half size is the stored size halved in each direction and recooked by the
same rules; the error is CIE76 against the source at its own size under
bilinear enlargement (section 6's measure). Facts behind a budget:

- **Actors are 55 % of the bytes and 52 % of the pieces**; 7.7 MB of their
  11.4 MB are CI8, and 1,445 of 1,666 need more than one piece.
- **How large sprites are drawn.** A texel of a sprite at `xrepeat` r
  covers r x 40 / distance columns of a 320-wide, 90-degree view: at 256
  units (touching) 6.3 columns for the median actor (repeat 40), so
  "the size ever drawn" removes nothing (78,387 bytes of 15.8 MB by the
  largest repeat in use). Over the oracle's samples within 4,096 units the
  median actor texel covers 0.58 column; it covers more than half a column
  (half size then shows) in 62 % of samples, more than one in 22 %, more
  than two in 10 %. Decor: 41 / 21 / 11 %; effects 50 / 30 / 17 %. A wall's
  stored texel is 17.9 units (median): 11 columns at 256 units.
- **Seen on sheets** (source, stored size, half, quarter at one scale, and
  actors at 1 and 0.58 column per texel): at 0.58 column half size is hard
  to tell from the stored size; at one column faces and teeth soften; at
  two it is plainly soft; a quarter is not usable. Weapons (always 1:1)
  and fonts must stay. World surfaces are already one TMEM load; their
  worst (signs, windows: 264, Cryptic 4013, 4009) are at +15 to +19 as
  stored and unreadable at half.
- **Budgets** (MB of 10^6 bytes, pieces): without the last two rows 18.84,
  11,112; then actors, decor and effects at half 7.07, 5,669; or those
  three reduced only until a tile needs at most two pieces 8.69, 5,960;
  every class at half 5.58, 6,057.
- 493 tiles (1,161,792 bytes) of art identical in both tile sets are cooked
  twice because the two map sets use other palette swaps with them.
- The last row is an upper bound of what is unreachable: tiles the game
  names only in its code, and that no oracle record shows, are in it. 225
  of its tiles (942,768 bytes) have no transparent texel.

**Opacity masks** (2,427,017 bytes, 3,291 bitmaps; a bitmap shared by
several tiles counts under its best use): actors 1,695,623; decor 365,895;
weapons and HUD 121,360; effects 94,547; unreferenced 81,785; QAV 256+
54,798; pickups 8,022; fonts 3,387; world 1,600. No hit scan reaches a 2D
or unreferenced tile: 260,910 bytes (10.8 %). A further 244,267 bytes
belong to effect, pickup and decor tiles never seen on a sprite with the
hit-scan flag in the maps or the oracle (the game side must confirm).

## 12. Reduced art on the cart: frame time (M6)

The reductions of section 11 as a cook option (`n64_pack --art
CLASS=RULE,...`, `n64-tiles.md` section 2), three whole-campaign packs
(68 maps, `--game --tiles all --sound --ui`), stock ares at 4 MiB through
`test/run/ares.sh`, one run each:

- **A** as stored;
- **D** `actor=1/2,decor=1/2,effect=1/2,pc2d=drop,unreferenced=drop`;
- **E** `actor=1:2,decor=1:2,effect=1:2,pc2d=drop,unreferenced=drop`.

| | A | E | D |
|---|---:|---:|---:|
| Store bytes (with the model views) | 21,330,112 | 9,282,816 | 7,655,280 |
| Pieces | 12,962 | 6,599 | 6,313 |
| Cart ends at | 53,178,240 | 41,125,088 | 39,498,000 |
| E4M5 play, ticks 0-304 (305 frames): worst frame, ms | 76.0 | 71.9 | 72.2 |
| frames over 50 ms | 137 | 135 | 135 |
| mean frame, ms | 35.5 | 33.4 | 33.3 |
| mean sprite collect, ms | 8.5 | 8.1 | 8.1 |
| mean rest of the build (sort, submit), ms | 20.7 | 18.9 | 18.8 |
| mean polygons | 222.5 | 191.9 | 189.8 |
| mean tile uploads (most in a frame) | 83.5 (197) | 50.7 (100) | 48.3 (96) |
| mean upload bytes | 119,184 | 54,693 | 46,510 |
| frames with a stand-in | 77 | 57 | 47 |
| E1M1 play state posed (338 sprites): frame, ms | 49.7 | 49.5 | 49.9 |
| polygons; tile uploads | 505; 54 | 503; 52 | 497; 45 |

- The reduced art removes 14 to 15 % of E4M5's polygons, 39 to 42 % of its
  tile uploads and 54 to 61 % of its upload bytes, and takes 2.1 to 2.2 ms
  (6 %) off the mean frame and 3.8 to 4.1 ms (5 %) off the worst: about 65
  microseconds for each piece
  no longer drawn. The frames over 50 ms stay over it. The E1M1 view, whose
  338 sprites are nearly all one piece already, does not change (within
  the 0.4 ms between runs).
- E and D measure alike. E keeps 1,028 of 3,250 actor versions as stored,
  but in 146 of the 253 actor sequences of two or more frames it stores
  the frames of one view at different sizes (a 2-piece frame as stored
  beside a 3-piece frame at half): the actor changes sharpness while it
  animates.
- Cart pictures at 800 units (xrepeat 38 to 40, about two screen columns to
  a source texel): the half-size actor has lost its face and its outline
  steps in blocks of two texels; at 1,600 units the loss is slight.
- `drop` keeps the 13 unreferenced tiles a campaign map names (logic
  sprites the game hides): the map loader refuses a map without them.
