# Native format: voxel model impostors (B64M)

Status: version 1 (M6 Voxels, 2026-11-19). Writer `tools/cook/n64_models.py`
(called by `tools/cook/n64_pack.py`; pictures cooked by the tile store,
`n64-tiles.md`); reader `engine/res/tilecache.c`; drawn by
`engine/render/sprites.c`. Placement and colour rules:
`docs/specs/build-render.md` 6.7; source: `docs/formats/src-voxel.md`.

Blood draws 58 tiles (pickups, decorations) as KVX voxel models. The cart
draws each model as an **impostor**: the cook renders the model from 8
directions into 8 pictures, each cooked like a sprite tile into the texel
store (TEXL), and the renderer draws the picture of the direction nearest
the view on a face sprite's rectangle.

## 1. Pictures

From mip 0 of every KVX resource (all 64 models, ids 0..63, including the
6 that `voxel.dat` does not map: the game may name any model number). Axes
of `build-render.md` 6.7.2: model +X to the sprite's left, +Y along its
`ang`, Z down; voxel `(i, j, k)` is the unit cube from `(i, j, k)`.

**View k** (0..7) looks along the model-relative angle `k * 256` (2048 a
turn), the world direction `ang + k * 256`: in model coordinates the view
direction is `D = (-sin a, cos a)` and the picture's right
`R = (-cos a, -sin a)`, `a = k * 2 pi / 8`. View 0 looks along +Y with model
-X to the right (the camera behind the model, as the sprite faces); view 2
along -X, view 4 along -Y, view 6 along +X.

Orthographic, one texel per voxel across the view and one row per voxel of
height: `zsiz` rows, row 0 the top of the model (Z = 0). Measured from the
pivot `p = (xpivot, ypivot) / 256`, the picture spans `u = (q - p) . R` over
the grid's four corners `q`, from `umin` to `umax`; its width is
`ceil(umax - umin)` texels (xsiz or ysiz on the axial views, about
`(xsiz + ysiz) / sqrt 2` on the diagonal ones), column 0 starting at
`umin`. Each texel takes the colour index of the nearest voxel (along D)
that the line through the texel's centre crosses in the texel's row
(sampled every 1/16 voxel along D); 255 (transparent) where it crosses
none. No voxel of the 64 models has colour 255 (the cook refuses one). The
**anchor** is the pivot's column, `-umin` texels from the left edge.

Each picture goes through `n64_tiles.Store.add` as a sprite version: CI4
within the error limit under every palette swap the maps use with the
model's tile (pal 0 always), else CI8; transparent texels with the colour
they take under the filter, POINT when no colour hides them; rows in pieces
of at most 4 KiB; identical pictures share pieces. The pictures are added
after every tile of both tile sets, so the tiles' texel offsets do not
depend on the models.

## 2. Section (id 24, compressed, resident)

Big endian, every part padded to 16 bytes:

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 16 | `B64M`, version 1, model numbers N (0..N-1, at most 64), tile rows T (u32 each) |
| 16 | 4 T | per mapped tile, ascending: tile number (u16), model number (u16) — `voxel.dat` |
| pad16(16 + 4 T) | 112 N | per model number its record |

Record, 112 bytes (all zero for a model number with no resource):

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 2 | rows: `zsiz` (the height of every picture; 0 = no model) |
| 2 | 2 | i16: the row of the model's vertical middle x 16, `zsiz * 8` (centred sprites) |
| 4 | 2 | i16: the same for a sprite that is not centred, `(zsiz / 2 + zpivot / 256) * 16` rounded (6.7.2's `zc`) |
| 6 | 4 | xsiz, ysiz (u16, information) |
| 10 | 6 | 0 |
| 16 + 12 k | 12 | view k: an 8-byte entry as TDIR's (`n64-tiles.md` 1: format CI8, CI4 or 3 empty; flags MASKED, POINT; offset of its first piece in TEXL / 16; the stand-in colour; bytes 6, 7 are 0), width in texels (u16), anchor x 16 (i16) |

**Shadow Warrior** (`tools/cook/shadow/cart.py`, `docs/specs/sw-cook.md`
5): the tile rows come from `SWVOXFIL.TXT`, whose 68 voxel numbers name 59
distinct KVX files; the cook numbers the models itself, model k the k-th
distinct file (upper case) in the order of first appearance, 0 to 58, and
each tile row names its file's model (68 rows). The rows are placed by the
pivot: offset 2 holds `zpivot / 256 * 16` (centred) and offset 4
`2 * zpivot / 256 * 16` (not centred), both rounded; they equal Blood's
values when `zpivot = zsiz / 2` (12 of the 59 models differ by 0.5 to 2
voxels). Each model's pictures are judged under every `pal` the maps use
with its tiles.

The engine loads the section at boot into the `tiles` row, before the
arena (7,424 bytes for Blood), and refuses it (fatal) for a wrong magic or
version, more than 64 model numbers, a size other than
`pad16(16 + 4 T) + 112 N`, tile rows not ascending or naming a model with
no record, or a view with another format, other flags, width 0, nonzero
bytes 6-7 or an offset outside TEXL. A pack without it is valid: then
`eng_tile_model` answers -1 for every tile and an entry marked as a model
is not drawn.

**Finding a picture.** View v of model m is tile number
`B64_TILE_MODEL_BASE + 8 m + v` (`0x7e00`; a tile set's directory must
have fewer entries, checked at bind) for the tile cache: `b64_tile_info`,
`b64_tile_use` and `b64_tile_preload` take it like a tile number, its
size from the record (width, rows), its pieces read on demand into the
arena and evicted like any piece; it sets no `gotpic` bit. `b64_tile_model`
gives the picture's tile record with its number, anchor and middle rows.

## 3. Drawing (`engine/render/sprites.c`)

A list entry whose `cstat` alignment bits are 48
(`CSTAT_SPRITE_ALIGNMENT_SLAB`) is model `picnum` (`build-render.md`
6.7.1; Blood's view code marks them, `eng_tile_model`):

- **View**: `k = ((view angle - ang) * 8 / 2048)` rounded to the nearest
  integer, mod 8, a tie (exactly between two views) to the larger k; the
  view angle is the camera's (16.16, the reflected camera's in a mirror's
  view, whose picture is then flipped as every face sprite's is). The
  view axis is used, not the line of sight to the model.
- **Rectangle**: a face sprite's (6.3), perpendicular to the view axis
  through the entry's position, `s = xrepeat / 5` world units per texel
  across and `t = 4 * yrepeat` z units per row; the anchor column on the
  position, moved right by `xoffset * s`; the middle row (centred: zsiz/2;
  else zsiz/2 + zpivot) at `z - yoffset * t`.
- **Colour**: the entry's `pal` and `shade`, one shade level at the
  position's view-axis depth (flat depth, as face sprites), opaque: the
  cut-out pass whatever the translucency bits.
- **Cut** at the sector's ceiling and floor fields when neither parallaxed
  nor sloped, as a face sprite. Not drawn when the position is not in
  front of the viewer's plane.

## 4. Measured (Blood 1.21 data)

64 models, 58 mapped tiles, 512 views: 460 CI4, 52 CI8, 10 point sampled,
602 pieces, 539,696 texel bytes; section 7,424 bytes as used, 4,405
stored.
