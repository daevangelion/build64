# Native format: the tile store

Status: version 7 (SpriteBake, 2026-11-30: each piece of a sprite version
with transparent texels names its rectangle, section 2); version 6 (ViewFx,
2026-11-19: TPAL per base palette; TDIR and
TMET unchanged); version 5 (M1Filter, 2026-11-18: TPAL brightness per lookup and
shade level; version 4, M1Filter: the colour transparent texels take
under the RDP's filter, flag POINT, the CI8 head; version 3 by M1Frame:
surface versions, I4/IA4 ramps, second-entry table; version 2 by M1Lead).
Writer `tools/cook/n64_tiles.py`
(on `tools/cook/tilefmt.py`, `rdp.py`); reader `engine/res/tilecache.c`;
consumer `plat/*/gpu.c`. Rules: `docs/architecture.md` 4.4, D8, D12.
Sizing study: `docs/formats/sizing-tiles.md`.

## 1. Tile directory (TDIR, one per tile set)

Header 16 bytes: `B64T`, version 7, entry count (tile numbers 0..count-1),
bytes of the texel store (TEXL). Then one 8-byte entry per tile number:

| Bytes | Field |
|---|---|
| 0-3 | bits 28-31 format; 24-27 flags; 0-23 offset of its first piece in TEXL / 16 |
| 4-5 | CI8, CI4: RGBA5551 average of its opaque texels under lookup 0 at shade 0 (the stand-in colour). I4, IA4: the ramp's ends lo, hi as source palette indices (section 3); the cart's stand-in is the mean of their lookup-0 colours |
| 6 | width code: 0 = the source width (`tilesiz`); 1..0x7f: the cooked width is 2^(code-1); 0x80 + k: the source width halved k times, each time rounding up (a sprite version stored reduced, section 2) |
| 7 | height code, likewise |

Format codes: 0 not in the store; 1 CI8; 2 CI4; 3 empty (stored, no opaque
texel: draws nothing); 4 I4 and 5 IA4 through a colour ramp (surface
versions only). Flags: bit 0 the cooked texels include transparent ones;
bit 1 WRAPS, the entry is a surface version (section 2); bit 2 SECOND, the
tile also has a second entry; bit 3 POINT, drawn point sampled (section
3, filtering). Identical cooked tiles share their pieces.

After the entries, the **second-entry table**: count (4 bytes), 4 bytes 0,
then per entry, ascending by tile number, 12 bytes: tile number (2), 2
bytes 0, and an 8-byte entry as above. A tile has a second entry when the
maps draw it both on repeating surfaces and as a sprite: its first entry is
the sprite version, its second the surface version. A tile only drawn on
surfaces has just its surface version, as its first entry; any other tile
(sprites, and tiles no map names) just its sprite version. The renderer
asks for the surface version for walls, masked walls, floors, ceilings and
sky, the other for sprites and the 2D layer; a tile with one version serves
both (the cache keeps a second entry's piece under piece number 255).

Voxel model impostors (`n64-models.md`) are pictures cooked as sprite
versions into the same TEXL, after every tile; their 8-byte entries are in
the model section, and the cache takes them as tile numbers from
`B64_TILE_MODEL_BASE` (0x7e00) up, so a tile set has fewer entries than
that (checked at bind).

## 2. Pieces (TEXL)

**Sprite version.** A tile is cooked at its source size, or, under the
cook's `--art` option (`tools/cook/n64_pack.py`; a tile's use class from
`tools/cook/artbudget.py`), at the source size halved once or twice in each
direction, rounding up, or (a `rows:N` rule) with its height alone halved
once when that leaves it at most N pieces: the source picture resampled
by area under lookup 0 into the palette indices it already uses
(`sizing-tiles.md` section 6), then cooked as any tile. The directory's
size codes say which (section 1);
the renderer scales texture coordinates by cooked size / source size, as it
does for a surface version. Offsets, the opacity masks and `tilesiz` keep
the source size. Under a `drop` rule a tile's version is not stored at all
(format 0 when it was the tile's only one), unless a map of the pack names
the tile: the map loader refuses a map whose tile the store lacks. Its rows
are cut into **pieces** of whole rows, top to bottom:

- row pitch = row bytes (CI8: width; CI4: width/2 rounded up) rounded up to
  8, as TMEM wants it;
- rows per piece = 2048 / pitch (the half of TMEM a palette format may use);
- a CI4 piece starts with its 16-byte **index map** (section 3), then its
  rows; a CI8 piece of a tile with transparent texels starts with a 16-byte
  **head** (byte 0: the source index of the colour those texels take under
  the filter, section 3; bytes 1-15: 0), then its rows; any other CI8 piece
  is its rows;
- a sprite version with transparent texels (flag MASKED, not WRAPS) names
  in every piece its **rectangle**: x0, y0, x1, y1, big-endian u16, cooked
  texels, y over the whole tile's rows: the box of the piece's opaque
  texels widened by one texel each way, clipped to the tile's columns and
  the piece's rows (all 0: the piece has no opaque texel and draws
  nothing). CI8: head bytes 8-15 (bytes 1-7 stay 0). CI4: the head is 32
  bytes, the index map, the rectangle, 8 bytes 0. Every texel the RDP's
  filter reads for a pixel outside the rectangle is transparent, and a
  point-sampled pixel there reads one, so the alpha compare drops every
  pixel the rectangle leaves out: the renderer draws the rectangle instead
  of the whole piece and no visible texel moves (`tools/cook/n64_tiles.py`
  `piece_rects`). Version 6 had no rectangle and a 16-byte CI4 head;
- each piece is padded to 16 bytes and is at most 4,096 bytes: one DMA
  straight into a tile cache block, then one LOAD_BLOCK into TMEM.

The pieces of a tile are consecutive; piece k starts at
k * pad16(head + rows_per_piece * pitch), head being 16 or 0 as above (it
never changes rows per piece: they are bound by TMEM; 32 for a CI4 sprite
version with transparent texels). Texel rows are big-endian nibbles
(CI4, I4, IA4: left texel in the high nibble) or bytes (CI8), padded with
zero.

**Surface version** (flag WRAPS): one piece that TMEM holds in one load,
both sides powers of two, so the RDP wraps it (`docs/design/render.md` 4.5)
and a surface is drawn as whole polygons. The cook starts from the period a
repeating surface shows: the width resampled to the next power of two
(nearest texel; the renderer scales u by cooked / source width), the height
padded to P(tilesizy), the next power of two, with copies of the last row
(rows past the picture in a period show its last row; the renderer scales v
by cooked height / P(tilesizy)). Candidates, each at the largest
power-of-two size within the period whose texels fit its share of TMEM
(of equal texel counts, the one reduced least in its more reduced
direction), reduced by area averaging to colours the tile already uses
(`tools/cook/tilescale.py`):

| Format | TMEM for texels | Largest sizes |
|---|---:|---|
| I4 (opaque) / IA4 (transparent texels) | 4,096 | 128x64, 64x128 |
| CI4 | 2,048 | 64x64, 128x32 |
| CI8 | 2,048 | 64x32, 32x64 |

The cook keeps the candidate with the least error measured against the full
period at source resolution, point sampled (CIE76 per opaque texel, under
every lookup the maps use with the tile; an opaque texel the reduction made
transparent counts 50) plus twice the shift of the tile's mean colour (a
large surface changing hue shows more than blur; measured on E1M1's hall
walls, which turned olive as I4 without this term): the reduction is part
of the error. The error of
every surface version is in the pack report (`surface_tiles_detail`,
`surface_error_bins`). A tile that already fits is not reduced. Sky tiles
are surface versions too (they wrap around the cylinder; their rows clamp),
except **star fields** (M6 Picture, `n64_tiles.star_field`): a sky tile with
at least 8 isolated highlights (texels of mean channel above 40 whose 24
neighbours in 5x5 average below 12) keeps only its sprite version (source
size, in pieces) and gets flag POINT. Area reduction to TMEM size
(64x256 to CI4 32x128 or I4 64x128) averaged each one-texel star with two to
four dark texels and the filter spread the rest: CP09's stars showed at a
quarter to a half of their brightness. Of the 112 sky tiles of both sets
only Cryptic Passage's star sky (4037-4052, 13 to 28 highlights each;
clouds and mountains at most 3) qualifies: CP09's store 1,275,984 ->
1,362,864 texel bytes (+86,880), 4 pieces per tile instead of 1.

## 3. Palettes and ramps: how a texel reaches the screen
Texels keep **source palette indices**. CI8 texels are the source indices
themselves; a CI4 tile's 16 codes map to 16 source indices through its
index map (the medoids of the clusters `tilefmt` fits, measured against
every palette swap the maps use with the tile; error limit 4 CIE76, D12).

Lookup palettes (TPAL, resident), version 6, all offsets fixed:

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 16 | `B64P`, version, lookups (16), base palette variants V (1..16), u32 each |
| 16 | 16 | per base palette id 0..15 (`docs/specs/blood-view.md` 4.1, the PAL resource id): the variant it draws, 0..V-1 |
| 32 | 64 | per base palette id its **rectangle** (R, G, B, alpha 0..255; alpha 0: none), blended over the finished frame of a base palette that has no variant of its own |
| 96 | 64 | per lookup 0..15 the colour its shade table ends in (R, G, B, 255) |
| 160 | 4,096 | per lookup its **brightness**: 64 levels x (R, G, B, 255), the vertex colour of shade level s, alpha included |
| 4,256 | V x 8,192 | per variant, per lookup 256 RGBA5551 words: entry i = the variant's base palette colour of `lookup[pal][0][i]` (shade row 0, base palette entry 255 black), entry 255 with alpha 0 |

A lookup the game does not have repeats lookup 0. The version is the tile
store's (the cache refuses another); version 6 changed only this section,
so the cook's texel cache (`TEXEL_VERSION`) stays at 5.

**Base palettes** (version 6, ViewFx; `docs/specs/blood-view.md` 4.2, 4.4).
Blood cooks variants for base palettes 0 (`BLOOD`), 1 (`WATER`) and 3
(`SEWER`): V = 3, 28,832 bytes (version 5: 12,368). Palette 4 (`INVULN1`)
is byte-identical to 0 and draws variant 0 with no rectangle; palette 2
(`BEAST`) is not reached in play (the game side: the swim posture always
comes with medium water or goo), so it draws variant 0 under the
least-squares rectangle the cook fits, (134, 0, 0) at alpha 57 (RMS 16.8 of
255; 4.4's table: (133, 0, 0), 56/256); ids without a resource draw
variant 0 unchanged. The renderer selects the base palette once per frame
(`b64_tiles_base`): every TLUT of the frame, CI8 straight from the
variant, CI4 and the I4/IA4 ramp ends and the CI8 edge colours built
through it (the 32-byte small palettes are keyed by variant too), so the
whole screen, 3D and 2D layer, is drawn in it, exactly and with the same
palette loads. The brightness rows and fade colours are computed under
base palette 0 for every variant (they are ratios of a shade row to row 0;
the stand-in colours of absent pieces are base palette 0's too).

Brightness (version 5, M1Filter): per channel c,
`round(248 * sum_i w_i colour(lookup[pal][s][i])_c / sum_i w_i colour(lookup[pal][0][i])_c)`,
w_i the number of texels of source index i in the stored tiles (255
excluded): the mean darkening of row s relative to row 0, which the TLUT
holds. Row 63 of the tables that fade to black is 0. Table 0 is not
grey-linear per channel: weighted over the E1M1, E2M7 and CP09 tiles,
against `1 - s/64` blue is 2 to 22% brighter from level 36 on, green 2 to
3% darker from level 8 to 44, red up to 5% brighter (4% darker at 56),
which `B = 1 - s/64` (build-render.md 5.4 step 2) loses. The factor 248:
the frame buffer keeps 5 bits per channel and shows q as q * 255 / 31, so a
dithered combiner output v is shown as about v * 255 / 248.

On the cart:

- **Palette swap** (`pal`): a CI8 surface loads the 256-entry TLUT of its
  `pal` straight from TPAL; a CI4 surface uses a 16-entry TLUT made on the
  CPU from its index map through TPAL (cached per (tile, version, pal) in
  a 256-slot table of 32-byte palettes, rebuilt only when a slot is reused).
  No image is cooked per swap.
- **Ramps** (I4, IA4, D12): the texel is an intensity i; the colour is
  lo + (hi - lo) * i in the combiner (lo in PRIM, hi in ENV; 2-cycle mode,
  then times the shade), where lo and hi are the TPAL colours of the
  entry's two source indices under the surface's lookup: a palette swap
  costs nothing and needs no palette load. The cook fits the ramp with
  tilefmt under lookup 0, then tries the six source indices nearest each
  end and keeps the pair with the least error under every lookup used.
  IA4 has 3 bits of intensity and an alpha bit.
- **Shade and distance darkening** (`build-render.md` 5.2, 5.4 step 2): the
  level `shade + max(depth * V / 524288 - 1/2, 0)` (the mean of 5.2's
  `floor`), clamped to 0..63, is computed at every vertex from its
  view-axis depth; the vertex colour is the lookup's brightness at the
  nearest whole level (TPAL; at most half a level off at a vertex, inside
  the two levels the depth bands allow); the combiner multiplies texel
  by vertex colour, `(texel * colour + 128) / 256`, and the RDP's
  magic-square dither writes 5 bits per channel without losing the mean
  (truncation lost about a tenth of the picture's brightness, measured,
  `docs/design/render.md` 5). The 2D layer takes the brightness of its
  whole shade level. Polygons
  are cut where the level clamps and in depth bands so that the RDP's
  screen-linear colour stays within two levels of the depth-linear level
  (`docs/design/render.md` 4.3). So a palette is per lookup, not per
  (lookup, shade level): no palette is built per shade.
  Lookup 0's rows do shift hue (browns, palette indices 48-95, turn dark
  red from about level 20: index 56 at row 40 is (59, 31, 27), the
  multiply gives (51, 31, 20)); over the 255 indices the mean CIE76 of the
  multiply against the table is 3 to 6 at levels 4-56 (up to 51 for single
  indices). Per-shade-band palettes (a TLUT per band, entry
  `colour(lookup[s_b][i]) / brightness(s_b)`) were measured and not kept
  (M6 Picture, `docs/design/render.md` 5).
- Tables that end in a colour other than black (5.4 step 3): the dark ends
  of lookups 2-4, 7-11, 14 are drawn as black (error at most 15 of 255, as
  the spec allows); lookup 1 (white) is used by no map surface. The fade
  colours are in TPAL for the fog path when a scene needs it.
- **Palette loads per frame** are counted (`palettes=` in every pose
  report): one per change of CI8 lookup or CI4 (tile, pal) in the sorted
  draw order. Measured on the host, last frame of each pose: E1M1 5 to 63,
  E2M7 3 to 28, CP09 7 to 31 (`docs/design/render.md` 7).

**Filtering** (`docs/design/render.md` 6). The cart draws world surfaces
and sprites through the RDP's bilinear filter, which mixes three of the
four texels around a point (the 2D layer stays point sampled). The filter
looks texels up in the TLUT before it mixes them, so a transparent texel
lends its palette colour to the opaque texels beside it: where index 255
is black (lookup 0) every outline would get a dark rim. The alpha compare
keeps pixels at least half opaque (threshold 128), the outline point
sampling draws, and a transparent texel gives that outline at most half of
its colour. So transparent texels take a colour chosen by the cook:

- I4, IA4: per texel, the intensity of an opaque 4-neighbour
  (`tilefmt.encode`), alpha 0.
- CI4 with transparent texels: code 0 is the transparent one; its
  index-map entry is the source index of their colour, and the cart clears
  that entry's alpha bit when it builds the TLUT (so a palette swap
  changes it with the rest).
- CI8 with transparent texels: the piece head names the source index; the
  cart takes its colour under the surface's lookup with alpha 0 (a 2-byte
  word in the same 32-byte palette slots as CI4) and loads it into TLUT
  entry 255 after the lookup's 256 entries, whenever a filtered CI8
  cut-out is bound; another CI8 material gets the lookup's own entry 255
  back with the whole palette.

One colour per tile: the cook takes, for every transparent texel that the
filter mixes with opaque ones (its four neighbours and the two on its
rising diagonal), the mean of those neighbours' colours as drawn, and
chooses the source index with the least error over those texels:
`tilefmt.tile_error` of half the CIE76 distance, under the worst lookup
the maps use with the tile (`n64_tiles._bleed`). A tile whose error is
above 12 (chosen by eye on the E1M1, E2M7 and CP09 cut-outs against
per-texel colours: above it thin bright parts such as candles, flames and
a one-texel red rim show a dull rim) gets flag POINT and is drawn point
sampled, as is every frame of an animation (`picanm`) one of whose frames
has it, so an animation does not change sharpness. The pack report lists
them (`point_tiles`, `fringe_detail`): E1M1 11 of 142 CI cut-outs (318,
505, 580-587, 658), E2M7 9 of 112 (318, 506-509, 938-941), CP09 17 of 223
(318, 580-587, 628-630, 938-941, 4075).

Known difference: transparent texels of a masked tile drawn on an opaque
surface (a one-sided or 1-way wall, a floor) show their chosen colour, not
index 255's; no surface of the M1 maps does this.

## 4. Tile metadata (TMET, one per tile set)

Header 16 bytes (`B64I`, version, count, 0); then `tilesiz` (count x i16
x, y; padded to 16); then `picanm` (count x 5 bytes: frames, x offset, y
offset, speed | type << 6, view bits): the layouts `build_bind_tiles`
binds (`include/b64/build.h`), used in place (the host swaps `tilesiz`).

## 5. Sizes

`--tiles used` stores the tiles of the named maps. E1M1 at version 2: 242
tiles, 193 CI4, 49 CI8, 511 pieces, 844,960 bytes. At version 3: 243 entries (86 surface versions: 60 CI4, 7 CI8, 19 I4; 1 tile with both versions), 323 pieces, 508,576 bytes; surface errors (per-texel plus twice the mean shift) 8 under 2, 30 under 4, 11 under 6, 9 under 8, 22 under 12, 6 above.
At version 4: the same tiles and pieces, 509,840 bytes (the heads of the
pieces of CI8 tiles with transparent texels); version 5 the same texels,
TPAL 12,368 bytes (+4,096: the brightness rows).
The whole-game store (`--tiles all`, both tile sets): version 2
23,402,016 bytes; version 3 20,642,448 bytes (5,267 cooked tiles, 926 surface versions: 687 CI4, 149 CI8, 223 I4, 9 IA4 over both sets; 12,331 pieces; pack 20,930,288 bytes); version 4 20,728,208 bytes, pack 21,016,048 bytes (CI tiles with transparent texels by tile number: 6,625 filtered, 550 point sampled).

## 6. Intensity formats

I4 and IA4 are written for surface versions only (section 2), where the
4 KiB of TMEM they may fill (no TLUT) lets a surface keep twice the texels
of CI4 in one load. The cart measurement against CI4 (`n64_pack
--no-intensity`) is in `docs/design/render.md` 8.
