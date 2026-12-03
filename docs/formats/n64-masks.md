# Native format: texel masks

Status: version 2 (CartFit, 2026-11-18; version 1 had one bitmaps section
per tile set). Writer `tools/cook/n64_masks.py` (every pack of
`n64_pack.py`, both tile sets); readers `engine/res/masks.c` (cart and
host) and `engine/world/test/replay.c` (`make world-replay`), both through
`engine/res/maskbits.c`. Rules: `docs/specs/build-tiles.md` section 5,
`docs/architecture.md` 4.4, open issue O1.

## 1. What and why

The game's bullet trace asks whether the texel it hit is transparent
(`build_texel_transparent`, `include/b64/build.h`). The answer must not
depend on the tile cache, which holds resampled pictures of only some
tiles. These sections answer it for **every** tile of a tile set (sprite
frames, effects and actors that can be hit are not known from the map) from
the **source** ART pixels: a texel is transparent when its index is 255.

## 2. Sections

Ids `20 + 2t` (directory of tile set t: 0 Blood, 1 Cryptic Passage, whose
ART files replace the base files of the same name) and `21` (the bitmaps of
both sets). Big endian. All start with a 16-byte header and are padded to
16. The directories are stored compressed in the pack when that is smaller
(`n64-pack.md` 4); the bitmaps section never is (it is read by 64-byte
block).

Directory (MDIR):

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64K` |
| 4 | u32 | version = 2 |
| 8 | u32 | N: tile numbers 0..N-1, the tile set's count (as its metadata) |
| 12 | u32 | bytes of the bitmaps section before its padding |
| 16 | u32 x N | entry of tile t |

Entry: 0 = no transparent texel (or no texels), 1 = every texel
transparent, else the byte offset (>= 16) of the tile's bitmap in the
bitmaps section.

Bitmaps (MBIT): header `B64B`, version 2, bytes before padding, number of
distinct bitmaps; then the bitmaps, unaligned. A tile of width w and height
h has a bitmap of ceil(w h / 8) bytes: texel (x, y) is bit x h + y, in byte
(x h + y) / 8, bit (x h + y) mod 8 counted from the least significant. That
is the ART's own column order (`src-art.md`). Tiles with identical bitmaps
share one, within a set and across the two sets: the cook adds Blood's
bitmaps first, then only the Cryptic Passage bitmaps Blood does not have.

## 3. The query

`b64_mask_texel` (`engine/res/maskbits.c`): entry 0 or 1 answers directly;
otherwise byte `entry + (x h + y) / 8` of the bitmaps section, one bit.
`build_texel_transparent` has already answered texels outside the tile
(opaque, counted). The engine reads the directory of the loaded map's tile
set into the `map` row at map load (`b64_pack_load`, decoded in place) and
keeps a cache of 128 blocks of 64 bytes (8 KiB, block b in slot b mod 128,
plus 512 B of tags) in the same row; a miss reads the block's 64 bytes by
one cart read ahead of the queued reads (`b64_io_submit_first`) and waits
for it, outside the frame's read budget. The answer never depends on the
cache. Counts: `masks:` line of game scenes (queries, misses, bytes read).

## 4. Sizes (Blood 1.21 data)

| Set | Tiles with texels | No transparent texel | All transparent | Bitmaps new (found shared) | Raw 1-bit | Directory (stored) |
|---|---:|---:|---:|---:|---:|---:|
| Blood | 4,417 | 802 | 5 | 3,269 (341) | 3,252,678 | 18,320 (13,768) |
| Cryptic Passage | 4,417 | 859 | 5 | 22 (3,531) | 3,423,282 | 18,320 (13,574) |

Bitmaps section: 3,291 distinct bitmaps, 2,427,040 bytes (version 1: two
sections of 2,337,376 and 2,379,072). Cart: 2,454,400 bytes for both sets
(version 1: 4,753,088). Map row at map load: the directory's load room
(18,336) and the cache (17,408).

Checked by `make world-replay`: every texel of both ART sets (26,011,860
and 27,376,897) through the bound store (the directories decoded by the
engine's decoder) equals the ART; one flipped bitmap byte is noticed.
