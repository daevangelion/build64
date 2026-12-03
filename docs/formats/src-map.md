# Source format: Blood map (`BLM`)

Status: checked against every map of the data extract (section 1). Owner:
FmtMap (dirty side). Readers: `tools/cook` (clean side).

Tags are those of `docs/PROVENANCE.md` section 6. `[data]` claims were
checked by the scripts `blmap.py`, `mapstats.py`, `anom.py`, `extra.py`,
`check2.py`, `order.py`, `angcheck.py`, `winding.py`, `census.py` and
`gentables.py` in the vault notes of FmtMap; `speccheck.py` rebuilds a
decoder from the tables printed in this document and compares it with
`blmap.py` on every record of every map (277,381 records, all equal).
Per-map numbers are in `src-map-census.md`.

## 1. Scope and evidence

A Blood map is one file: a signature, a header, a list of sky tile
offsets, then the Build version-7 sector, wall and sprite records, each
optionally followed by a Blood extension record (xsector, xwall, xsprite),
and a checksum. Most of it is obfuscated with a byte-wise XOR.

Checked `[data]`:

- 69 maps: the 55 resources of type `MAP` in `BLOOD.RFF` and the 14 files
  `cryptic/*.MAP`; 10,391,481 bytes in total (map bytes as the archive
  reader of `src-rff.md` delivers them).
- All 69 parse to the last byte: the layout of section 3 consumes exactly
  the file size (0 bytes left over, 0 bytes short) and the stored checksum
  equals the computed one in all 69.
- Totals: 22,348 sectors, 180,694 walls, 35,085 sprites, 9,634 xsector,
  2,473 xwall and 27,147 xsprite records.
- `BLOOD.RFF` SHA-256
  `bda76c1608f2bfd84e32723064c8fd1b6db7d3536de6544d0415739ab6b72a44`.
- Dry run: a reader written by a clean-side agent from this document and
  `src-rff.md` alone, with no other source, decoded all 69 maps; the
  SHA-256 of a dump of every header, sky, record and extension field it
  produced equals the vault parser's for each of the 69 maps
  (`refhash.py`).

"The file" below always means the map's bytes as the archive reader
delivers them (after the archive's own decoding for a resource of
`BLOOD.RFF`; the file as it is for `cryptic/*.MAP`). Offsets, the
checksum and the obfuscation all refer to those bytes.

The reader described here reports fields **as stored**. Fields that the
original recomputes when it loads a map (sprite `xvel`, `owner_index`,
`progress`, `marker0`, `marker1`, the version-6 `absent_teams`) are
listed with their rules in sections 8.3, 9.3, 9.4 and 9.7; whoever builds
the in-memory tables applies each rule once.

## 2. Conventions

- All multi-byte fields are little-endian. `[data]`
- `i8/i16/i32` are signed two's complement, `u8/u16/u32` unsigned.
- Offsets are in bytes from the start of the structure being described.
- **XOR obfuscation** of a byte range with a key `k`: byte `i` of the range
  (counting from 0 at the start of that range) is stored as
  `plain[i] XOR ((k + i) AND 255)`. The same operation decodes. Only the
  low 8 bits of `k` matter. Each record is a range of its own: the counter
  `i` restarts at 0 for every sector, every wall and every sprite.
  `[static]`, confirmed `[data]`: with the keys of section 3 the decoded
  records of all 68 obfuscated maps satisfy the structural checks of
  section 12.
- **Bit fields** in the extension records: number the bits of a record
  from 0; bit `n` is bit `n AND 7` (bit 0 = least significant) of byte
  `n >> 3`. A field of width `w` at bit `p` is the integer formed by bits
  `p .. p+w-1` with bit `p` as its least significant bit. Equivalently:
  read the whole record as one little-endian integer, shift right by `p`
  and mask `w` bits. A signed field is the two's complement value of those
  `w` bits. `[static]`, confirmed `[data]` (section 9.2).

## 3. File layout

`nsky = 1 << pskybits`. `S`, `W`, `P` are the record counts of the header;
`XS`, `XW`, `XP` the number of sectors, walls and sprites whose `extra`
field is greater than 0.

| Order | Part | Size in bytes | Version 7.00 key | Version 6.03 |
|---:|---|---:|---|---|
| 1 | signature and version | 6 | not obfuscated | same |
| 2 | header | 37 | `0x4D` (when obfuscated, section 5) | not obfuscated |
| 3 | secondary header | 128 | `numwalls` | absent |
| 4 | sky tile offsets | `2 * nsky` | `2 * nsky` | not obfuscated |
| 5 | `S` times: sector record | 40 | `revision * 40` | not obfuscated |
|   | ... followed, if `extra > 0`, by an xsector record | 60 | not obfuscated | same |
| 6 | `W` times: wall record | 32 | `(revision * 40) OR 0x4D` | not obfuscated |
|   | ... followed, if `extra > 0`, by an xwall record | 24 | not obfuscated | same |
| 7 | `P` times: sprite record | 44 | `(revision * 44) OR 0x4D` | not obfuscated |
|   | ... followed, if `extra > 0`, by an xsprite record | 56 | not obfuscated | same |
| 8 | checksum | 4 | not obfuscated | same |

File size = `6 + 37 + (128 if version 7) + 2*nsky + 40*S + 60*XS + 32*W +
24*XW + 44*P + 56*XP + 4`. `[data]` exact for all 69 maps.

`revision` is the header field (section 5). `OR` is bitwise on the whole
integer before the low 8 bits are taken (so the key's low byte is
`((revision * 40) AND 255) OR 0x4D`). The extension records are stored in
clear in both versions. Keys are taken modulo 256 of the two's complement
integer (a negative or very large `revision` is not an error; only
91..29178 occur). In version 7 parts 3 to 7 are obfuscated whether or not
the header was (section 5). `[static]` for the keys, `[data]` for the
result.

## 4. Signature and version

| Offset | Type | Field | Value |
|---:|---|---|---|
| 0 | 4 bytes | signature | `42 4C 4D 1A` (`"BLM"`, 0x1A) |
| 4 | u16 | version | high byte major, low byte minor |

`[data]`: 68 maps have version `0x0700` (7.00); one (`BB9` in `BLOOD.RFF`)
has `0x0603` (6.03). No other value occurs.

The cook accepts exactly 7.00 and 6.03, the two versions that occur, and
rejects any other value with an error naming the version. `[static]`: the
original looks at the major byte only (7: obfuscated layout with the
secondary header; 6: clear layout; anything else is an error) and, for
major 6, applies extra conversions of xsector timing fields when the
minor byte is below 3. Those conversions are **not specified here**
(section 13); no such file exists in the extract.

Differences of version 6.03 `[data]` (one map, parses to the last byte with
a correct checksum): nothing is obfuscated, there is no secondary header,
and the extension record sizes are fixed at 60, 24 and 56. One field rule
differs, section 9.7 (`absent_teams`).

## 5. Header (37 bytes at file offset 6)

| Offset | Type | Field | Meaning |
|---:|---|---|---|
| 0 | i32 | `posx` | editor start position x |
| 4 | i32 | `posy` | editor start position y |
| 8 | i32 | `posz` | editor start position z |
| 12 | i16 | `ang` | editor start angle, 0..2047 |
| 14 | i16 | `cursectnum` | sector of the start position |
| 16 | i16 | `pskybits` | log2 of the number of sky tile offsets |
| 18 | i32 | `visibility` | global visibility of the map |
| 22 | u32 | `mark` | 0, `0x7474614D` or `0x4D617474` |
| 26 | u8 | `parallaxtype` | sky projection mode, 0..2 |
| 27 | i32 | `revision` | save counter; also the source of the record keys |
| 31 | i16 | `numsectors` | `S` |
| 33 | i16 | `numwalls` | `W` |
| 35 | i16 | `numsprites` | `P` |

Field names `posx posy posz ang cursectnum` and the count names are the
public ones of the Build map `[doc Ken Silverman, BUILDINF.TXT, "MAP
FORMAT"]`; `pskybits` `[doc Ken Silverman, BUILD.TXT, entry introducing
pskyoff/pskybits]`. Layout `[static]`, confirmed `[data]` by the exact
size formula of section 3, which depends on `pskybits` and the three
counts, and by `0 <= cursectnum < numsectors` in all 69 maps.

**Is the header obfuscated?** Read the u32 at offset 22 of the stored
header. If it is 0, `0x7474614D` or `0x4D617474` the header is in clear;
otherwise decode all 37 bytes with key `0x4D` `[static]`. `[data]`: the
header is obfuscated in all 68 version-7 maps and in clear in the 6.03
map. The test cannot misfire on a valid file: an obfuscated `mark` of 0
is stored as `0x66656463`.

After decoding, `mark` must be one of the three values (version 7) or 0
(version 6); anything else is a corrupt file `[static]`. `[data]`: 0 in 68
maps, `0x7474614D` in one (`cryptic/CPBB02.MAP`). A non-zero `mark` makes
the original draw a small marker tile over the view during play
`[static]`; the cook may ignore it.

Observed values `[data]`:

- `pskybits`: 4 in 63 maps, 3 in one (`E2M7`), 0 in five (`E3M7`, `E4M7`,
  `BB4`, `E6M9`, `DM3`). Valid values are 0..8: the engine's sky list
  holds at most 256 entries `[doc Ken Silverman, BUILD.TXT, entry
  introducing pskyoff/pskybits]`; a reader rejects anything else.
- `visibility`: 0..1040; 800 in 30 maps; 0 in 8 maps.
- `parallaxtype`: 0 in 27 maps, 1 in one (`cryptic/CP05.MAP`), 2 in 41.
  What each mode draws is for `docs/specs/build-render.md`; `[static]`
  the value is copied to the engine's sky mode unchanged.
- `revision`: 91..29178.
- `ang`: 12..2046.

**The header position is not the player start.** `[data]`: the point
(`posx`, `posy`) is outside sector `cursectnum` in 10 of 69 maps (even-odd
test over the sector's walls), and `posz` is outside that sector's
`[ceilingz, floorz]` in 17. It is where the map editor's cursor was at the
last save. The player start is a sprite (section 11) `[static]`.

## 6. Secondary header (128 bytes, version 7 only)

Decode with key `numwalls` (the header's value) `[static]`.

| Offset | Type | Field |
|---:|---|---|
| 0 | 64 bytes | text, NUL padded |
| 64 | i32 | xsprite record size |
| 68 | i32 | xwall record size |
| 72 | i32 | xsector record size |
| 76 | 52 bytes | padding |

`[data]`: in all 68 version-7 maps the text is the same 57-character ASCII
copyright notice followed by NULs, the sizes are 56, 24 and 60, and the
padding is 52 zero bytes. (That one fixed plain text decodes correctly in
68 maps with 68 different wall counts confirms the key.)

A reader checks that the three sizes are exactly 56, 24 and 60 and fails
otherwise. `[static]`: the original accepts smaller sizes and treats the
missing tail of each record as zero bits; no such file exists in the
extract.

## 7. Sky tile offsets

`nsky = 1 << pskybits` values of type i16. Version 7: decode the whole
list (`2 * nsky` bytes, one range) with key `2 * nsky`. `[static]`,
confirmed `[data]`: decoded lists are `0, 1, ..., nsky-1` in every map (63
maps with 16 entries, one with 8, five with the single entry 0).

Entry `i` is added to the `picnum` of a parallaxed ceiling or floor to get
the tile of the `i`-th section of the sky `[doc Ken Silverman, BUILD.TXT,
entry introducing pskyoff/pskybits]`. A sky therefore uses `nsky`
consecutive tiles starting at the surface's `picnum`; the census column
"sky tiles" counts them.

## 8. Sector, wall and sprite records

The three records are the Build map version-7 structures, unchanged in
size and field order `[doc Ken Silverman, BUILDINF.TXT, "MAP FORMAT"]`.
Field names are the public ones. `[data]`: offsets confirmed by the
structural checks of section 12 on every record of every map.

### 8.1 Sector (40 bytes)

| Offset | Type | Field | Notes; observed range `[data]` |
|---:|---|---|---|
| 0 | i16 | `wallptr` | index of the sector's first wall; 0..7990 |
| 2 | i16 | `wallnum` | number of walls; 2..278 |
| 4 | i32 | `ceilingz` | z of the ceiling at the sector's first wall point; -567296..1843200 |
| 8 | i32 | `floorz` | z of the floor at the first wall point; -518144..2899968 |
| 12 | u16 | `ceilingstat` | flag bits, section 8.4 |
| 14 | u16 | `floorstat` | flag bits, section 8.4 |
| 16 | i16 | `ceilingpicnum` | tile; 0..4070 |
| 18 | i16 | `ceilingheinum` | slope; -10496..32512 |
| 20 | i8 | `ceilingshade` | -128..63 |
| 21 | u8 | `ceilingpal` | palette lookup number; 0..12 |
| 22 | u8 | `ceilingxpanning` | 0..255 |
| 23 | u8 | `ceilingypanning` | 0..255 |
| 24 | i16 | `floorpicnum` | tile; 0..4078 |
| 26 | i16 | `floorheinum` | slope; -13312..32512 |
| 28 | i8 | `floorshade` | -128..63 |
| 29 | u8 | `floorpal` | 0..12 |
| 30 | u8 | `floorxpanning` | 0..255 |
| 31 | u8 | `floorypanning` | 0..255 |
| 32 | u8 | `visibility` | 0..255; 0 in 21,065 sectors |
| 33 | u8 | `filler` | Blood: slope-alignment wall offset, see below; non-zero in 30 sectors |
| 34 | i16 | `lotag` | Blood: the sector **type**, section 11 |
| 36 | i16 | `hitag` | non-zero in 3 sectors (19, 28, 77), all in `E3M6` |
| 38 | i16 | `extra` | > 0: an xsector record follows; otherwise -1 |

`filler` `[static]`: when non-zero, the game uses the wall `wallptr +
filler` of this sector as the reference wall for aligning this sector's
slopes to the neighbouring sector at map start, and keeps the value
outside the sector table (the engine's `filler` byte is cleared after
loading). The cook passes the byte to the game unchanged. `[data]`: values
2 (24 sectors), 3, 6, 8, 70 (2 sectors) and 128; in 3 sectors the value is
not below `wallnum`.

### 8.2 Wall (32 bytes)

| Offset | Type | Field | Notes; observed range `[data]` |
|---:|---|---|---|
| 0 | i32 | `x` | left end point; -113920..130816 |
| 4 | i32 | `y` | -130816..130560 |
| 8 | i16 | `point2` | index of the next wall of the loop (its left point is this wall's right point) |
| 10 | i16 | `nextwall` | wall on the other side, or -1 |
| 12 | i16 | `nextsector` | sector on the other side, or -1 |
| 14 | u16 | `cstat` | flag bits, section 8.4 |
| 16 | i16 | `picnum` | tile; 0..4078 |
| 18 | i16 | `overpicnum` | tile of the masked or one-way part; -1..2499 |
| 20 | i8 | `shade` | -128..63 |
| 21 | u8 | `pal` | 0..14 |
| 22 | u8 | `xrepeat` | 0..255 |
| 23 | u8 | `yrepeat` | 0..64 |
| 24 | u8 | `xpanning` | 0..255 |
| 25 | u8 | `ypanning` | 0..255 |
| 26 | i16 | `lotag` | Blood: the wall **type**; values 0, 20, 21, 511 |
| 28 | i16 | `hitag` | 0 in every wall |
| 30 | i16 | `extra` | > 0: an xwall record follows; otherwise -1 |

### 8.3 Sprite (44 bytes)

| Offset | Type | Field | Notes; observed range `[data]` |
|---:|---|---|---|
| 0 | i32 | `x` | -113152..125440 |
| 4 | i32 | `y` | -129024..124928 |
| 8 | i32 | `z` | -461824..1873920 |
| 12 | u16 | `cstat` | flag bits, section 8.4 |
| 14 | i16 | `picnum` | tile; 0..4095 (0 in 1,655 sprites) |
| 16 | i8 | `shade` | -128..63 |
| 17 | u8 | `pal` | 0..14 |
| 18 | u8 | `clipdist` | 32 in all but 2 sprites (0) |
| 19 | u8 | `filler` | 0 in every sprite; see below |
| 20 | u8 | `xrepeat` | 0..255 |
| 21 | u8 | `yrepeat` | 0..255 |
| 22 | i8 | `xoffset` | -96..96; non-zero in 234 sprites |
| 23 | i8 | `yoffset` | -40..40; non-zero in 63 sprites |
| 24 | i16 | `sectnum` | sector the sprite is in; always `0 <= sectnum < S` |
| 26 | i16 | `statnum` | status list, section 11; values 0, 3, 4, 6, 10, 11, 12, 16 |
| 28 | i16 | `ang` | facing; not reduced, -8192..28672 (section 8.5) |
| 30 | i16 | `owner` | -1, except marker sprites (section 9.3) |
| 32 | i16 | `xvel` | Blood: the sprite's own index; stale in the file, see below |
| 34 | i16 | `yvel` | 0 in every sprite |
| 36 | i16 | `zvel` | 0 in every sprite; Blood keeps the sprite's initial type here at run time `[static]` |
| 38 | i16 | `lotag` | Blood: the sprite **type**, section 11 |
| 40 | i16 | `hitag` | 0 in every sprite; Blood keeps run-time flag bits here `[static]` |
| 42 | i16 | `extra` | > 0: an xsprite record follows; otherwise -1 |

`xvel` `[data]`: equals the sprite's index in the file in 34,607 sprites
and differs in 478. `[static]`: the loader overwrites it with the index;
a reader does the same and never trusts the stored value.

`filler` `[static]`: a detail level; the game hides the sprite when the
value exceeds the player's detail setting, and keeps it outside the sprite
table. Always 0 in the extract.

The sprite's position in the file is its index. Sprites are not grouped by
sector or by `statnum` in the file `[data]` (in none of the 69 maps).

### 8.4 Flag bits

Bit 0 is the least significant. Meanings of bits 0..9 (and sprite bit 15)
`[doc Ken Silverman, BUILDINF.TXT, "MAP FORMAT"]`; the others are Blood's
and `[static]`. Counts `[data]` over all 69 maps.

`ceilingstat` / `floorstat` (22,348 sectors; counts ceiling / floor):

| Bit | Mask | Meaning | Ceiling | Floor |
|---:|---|---|---:|---:|
| 0 | 0x0001 | parallaxing (sky) | 3,155 | 24 |
| 1 | 0x0002 | sloped (`heinum` is used) | 4,050 | 2,549 |
| 2 | 0x0004 | swap texture x and y | 2,059 | 2,001 |
| 3 | 0x0008 | "double smooshiness": texture drawn at half size | 1,601 | 3,625 |
| 4 | 0x0010 | x-flip | 507 | 1,553 |
| 5 | 0x0020 | y-flip | 455 | 1,279 |
| 6 | 0x0040 | align texture to the sector's first wall | 3,183 | 2,820 |
| 7 | 0x0080 | Blood: surface of a stacked-sector link is drawn see-through `[static]` | 15 | 77 |
| 8..14 | | never set | 0 | 0 |
| 15 | 0x8000 | Blood, floor only: sprites in the sector take their shade from the floor `[static]` | 0 | 118 |

Wall `cstat` (180,694 walls):

| Bit | Mask | Meaning | Count |
|---:|---|---|---:|
| 0 | 0x0001 | blocking (movement) | 4,566 |
| 1 | 0x0002 | bottoms of invisible walls swapped | 2,582 |
| 2 | 0x0004 | align picture on bottom | 17,576 |
| 3 | 0x0008 | x-flip | 2,844 |
| 4 | 0x0010 | masking wall | 1,168 |
| 5 | 0x0020 | one-way wall | 73 |
| 6 | 0x0040 | blocking (hit scan) | 627 |
| 7 | 0x0080 | translucent | 923 |
| 8 | 0x0100 | y-flip | 1,067 |
| 9 | 0x0200 | translucence reversed | 115 |
| 10..13 | | never set | 0 |
| 14 | 0x4000 | Blood: wall is carried by its sector's motion, forward `[static]` | 1,435 |
| 15 | 0x8000 | Blood: wall is carried by its sector's motion, reversed `[static]` | 368 |

Bits 4 and 5 only draw something on a wall with `nextwall >= 0`: 962 such
walls have bit 4, 35 have bit 5; 206 one-sided walls carry bit 4 and 38
carry bit 5; 2 walls carry both `[data]`.

Sprite `cstat` (35,085 sprites):

| Bit | Mask | Meaning | Count |
|---:|---|---|---:|
| 0 | 0x0001 | blocking (movement) | 5,570 |
| 1 | 0x0002 | translucent | 909 |
| 2 | 0x0004 | x-flip | 1,028 |
| 3 | 0x0008 | y-flip | 816 |
| 4..5 | 0x0030 | 0 = face sprite, 1 = wall sprite, 2 = floor sprite | 27,689 / 5,673 / 1,723; 3 never |
| 6 | 0x0040 | one-sided | 5,873 |
| 7 | 0x0080 | real centering (z is the centre, not the foot) | 35,084 |
| 8 | 0x0100 | blocking (hit scan) | 14,108 |
| 9 | 0x0200 | translucence reversed | 428 |
| 10..12 | | never set in a file; Blood sets bit 12 at run time `[static]` | 0 |
| 13 | 0x2000 | Blood: sprite is carried by its sector's motion, forward `[static]` | 686 |
| 14 | 0x4000 | Blood: sprite is carried by its sector's motion, reversed `[static]` | 68 |
| 15 | 0x8000 | invisible | 7,844 |

### 8.5 Units

- `x`, `y`: Build world units. `z` uses units 16 times finer than `x` and
  `y` (a height of one x/y unit is 16 z units), and **z grows downward**
  (a ceiling has a smaller z than its floor) `[doc Ken Silverman,
  BUILDINF.TXT: "Z coordinates are all shifted up 4"]`. `[data]`:
  `ceilingz <= floorz` in every sector (equal in 879).
- Angles: 2048 units to the full circle, 0..2047, clockwise when the map
  is viewed with y pointing down `[doc Ken Silverman, BUILDINF.TXT: "All
  angles are from 0-2047, clockwise"]`. In map coordinates the direction
  of angle `a` is `(cos(2*pi*a/2048), +sin(2*pi*a/2048))`: 0 points along
  +x, 512 along +y, 1024 along -x, 1536 along -y `[static]`, supported by
  `[data]`: of the 632 wall-aligned sprites lying within 16 units of a
  diagonal wall of their sector, 617 face along that wall's normal under
  this rule and 22 under the mirrored rule `(cos, -sin)` (`angcheck.py`).
  Sprite `ang` is stored unreduced in 1,439 sprites `[data]`; the
  direction is `ang AND 2047` `[static]`.
- `heinum`: slope as rise over run; 0 is flat, 4096 is 45 degrees `[doc
  Ken Silverman, BUILDINF.TXT]`. It applies only when bit 1 of the stat
  word is set. `[data]`: 148 ceilings and 217 floors have a non-zero
  `heinum` with the bit clear, 1,411 ceilings and 834 floors have the bit
  set with `heinum` 0; both are flat.
- `shade`, `pal`, `xrepeat`, `yrepeat`, `xpanning`, `ypanning`,
  `visibility`, `clipdist`, `xoffset`, `yoffset`: as in the Build
  structures `[doc Ken Silverman, BUILDINF.TXT]`; how they are drawn and
  clipped is specified in `docs/specs/`.

### 8.6 Loops and winding

The walls of a sector form closed loops through `point2` (section 12).
For a loop let `A` be the sum over its walls of `x * y2 - x2 * y`, with
(`x`, `y`) the wall's point and (`x2`, `y2`) the point of the wall
`point2` names (twice the signed area in the stored coordinates).
`[data]` (`winding.py`), over 22,348 sectors and 24,901 loops:

- The loop with the largest `|A|` of a sector has `A > 0` in 22,325
  sectors, `A = 0` in 22 (no area) and `A < 0` in one.
- Of the 2,553 other loops, 2,462 have `A < 0` (holes) and 91 have
  `A > 0`: 56 sectors are made of several separate outer loops.
- 1,477 sectors have more than one loop; the most in one sector is 24.

`A > 0` is clockwise when the map is drawn with y pointing down. The
sector's interior is then on the right of a wall for someone walking from
the wall's point to its `point2` point in that view; holes run the other
way. A triangulator must not assume exactly one outer loop, nor a
non-zero area.

## 9. Extension records

### 9.1 Linkage through `extra`

A sector, wall or sprite record whose `extra` is greater than 0 is
followed **immediately** by one extension record of its kind (60, 24 or
56 bytes, not obfuscated); a record whose `extra` is 0 or negative is not.
`[data]`: this rule accounts for every byte of all 69 maps; `extra` is
never 0 and never below -1.

The stored value of `extra` is the slot number the editor used and has no
other meaning to a reader `[data]`: within a map the values are distinct
but neither dense nor in file order; the largest are 511 (sectors), 511
(walls) and 2047 (sprites).

`[static]` The original renumbers at load: it gives each extension record
a slot in its own tables in file order, **counting down** from
(capacity - 1), and writes that slot into the owner's `extra`. So the n-th
extension record of a kind in the file (n from 0) gets slot
`capacity - 1 - n`, and slot 0 is never used. The capacities are limits of
the loading program, not of the file (the oracle build: 16384 xsprite,
16384 xwall, 4096 xsector). The cook keeps the association owner record
to extension record and the file order; which slot numbers the game sees
is decided by the game's own tables.

Type and extension are independent `[data]`: 9 sectors have a non-zero
type and no xsector, 6,820 have an xsector and type 0; 1,945 sprites
have a non-zero type and no xsprite, 588 have an xsprite and type 0; 4
walls of type 20 have no xwall.

### 9.2 Evidence for the bit layouts

The field positions and widths of sections 9.5 to 9.7 are `[static]`.
They are supported by `[data]`: decoded with these tables, every field
named "pad" is 0 in every record, every run-time field is 0, channel
numbers, key numbers, angles and palettes stay in their natural ranges
(columns "observed" and "nonzero" below), `owner_index` equals the
owner's index in all 9,634 xsector and 2,473 xwall records, and link
sprites pair up by `param1` (section 11). The meanings in the last column
are `[static]`; they are game logic and are given so that the fields can
be told apart, not as a specification of the game.

### 9.3 Marker links (xsector `marker0`, `marker1`)

`[static]` After loading, the original walks the sprites with `statnum`
10 in status-list order. For a sprite of type 3, 5 or 8 whose `owner` is
a valid sector index with an xsector, that xsector's `marker0` becomes
the sprite's index; for type 4, `marker1`. A `statnum` 10 sprite that
matches neither rule is deleted. The stored `marker0`/`marker1` values
are therefore never used.

`[data]`: there are 1,461 sprites with `statnum` 10; their types are 3
(514), 4 (514), 5 (355) and 8 (78); every one has an `owner` in
`0..S-1` naming a sector that has an xsector; none has an xsprite. No
sprite of another `statnum` has `owner` other than -1. The stored marker
fields are stale: 0xFFFF in 8,687 (`marker0`) and 8,813 (`marker1`)
records; 302 fields name a sprite that is not a marker (294 of them hold
0); of the 1,466 fields that do name a marker, 5 name one whose `owner`
is a different sector.

### 9.4 `progress`

`[static]` The loader sets `progress` to `state * 65536` and
`owner_index` to the owner's index, whatever the file holds. `[data]`:
the stored `progress` is already `state * 65536` except in 15 xsprite
records (state 1, progress 0); the stored xsprite `owner_index` differs
from the owner's index in 449 records.

### 9.5 xsector (60 bytes, 480 bits)

"observed" is the range over all 9,634 records, "nonzero" the number of
records with a non-zero value.

| bit | byte.bit | width | sign | field | observed | nonzero | meaning |
|---:|---:|---:|---|---|---|---:|---|
| 0 | 0.0 | 14 | s | `owner_index` | 0..984 | 9603 | index of the owning sector as last saved; ignore and use the record's position |
| 14 | 1.6 | 1 | u | `state` | 0..1 | 856 | current state: 0 off, 1 on |
| 15 | 1.7 | 17 | u | `progress` | 0..65536 | 856 | position between off (0) and on (65536); file value is ignored, see 9.4 |
| 32 | 4.0 | 16 | u | `param` | 0..427 | 44 | type-specific parameter |
| 48 | 6.0 | 10 | u | `tx_channel` | 0..1023 | 903 | channel the object sends on; 0 none |
| 58 | 7.2 | 3 | u | `wave_on` | 0..3 | 607 | easing curve selector for the off-to-on travel |
| 61 | 7.5 | 3 | u | `wave_off` | 0..3 | 400 | easing curve selector for the on-to-off travel |
| 64 | 8.0 | 10 | u | `rx_channel` | 0..1023 | 3301 | channel the object listens on; 0 none |
| 74 | 9.2 | 8 | u | `command` | 0..66 | 1172 | command sent on `tx_channel` |
| 82 | 10.2 | 1 | u | `send_on` | 0..1 | 1035 | send when the state becomes on |
| 83 | 10.3 | 1 | u | `send_off` | 0..1 | 396 | send when the state becomes off |
| 84 | 10.4 | 12 | u | `travel_time_on` | 0..255 | 2777 | duration of the off-to-on travel, tenths of a second |
| 96 | 12.0 | 12 | u | `hold_time_on` | 0..255 | 933 | delay before the automatic return after reaching on, tenths of a second |
| 108 | 13.4 | 1 | u | `rest_state` | 0..1 | 1 | state the object returns to |
| 109 | 13.5 | 1 | u | `interruptible` | 0..1 | 415 | may be commanded while travelling |
| 110 | 13.6 | 8 | s | `light_amplitude` | -128..127 | 4567 | shade amplitude of the sector lighting effect |
| 118 | 14.6 | 8 | u | `light_freq` | 0..200 | 3823 | frequency of the lighting effect |
| 126 | 15.6 | 1 | u | `hold_flag_on` | 0..1 | 972 | automatic return is armed after reaching on |
| 127 | 15.7 | 1 | u | `hold_flag_off` | 0..1 | 142 | automatic return is armed after reaching off |
| 128 | 16.0 | 8 | u | `light_phase` | 0..255 | 1541 | phase of the lighting effect |
| 136 | 17.0 | 4 | u | `light_wave` | 0..12 | 3856 | waveform selector of the lighting effect |
| 140 | 17.4 | 1 | u | `light_always` | 0..1 | 3065 | lighting effect runs in both states |
| 141 | 17.5 | 1 | u | `light_floor` | 0..1 | 4453 | lighting effect changes the floor shade |
| 142 | 17.6 | 1 | u | `light_ceiling` | 0..1 | 4178 | lighting effect changes the ceiling shade |
| 143 | 17.7 | 1 | u | `light_walls` | 0..1 | 4379 | lighting effect changes the wall shades |
| 144 | 18.0 | 8 | s | `light_scratch` | 0..0 | 0 | run-time shade scratch value |
| 152 | 19.0 | 1 | u | `pan_always` | 0..1 | 448 | texture panning runs in both states |
| 153 | 19.1 | 1 | u | `pan_floor` | 0..1 | 428 | panning moves the floor texture |
| 154 | 19.2 | 1 | u | `pan_ceiling` | 0..1 | 46 | panning moves the ceiling texture |
| 155 | 19.3 | 1 | u | `pan_drag` | 0..1 | 440 | panning floor carries objects standing on it |
| 156 | 19.4 | 1 | u | `underwater` | 0..1 | 861 | sector is submerged |
| 157 | 19.5 | 3 | u | `depth` | 0..7 | 162 | liquid depth class of the floor |
| 160 | 20.0 | 8 | u | `pan_speed` | 0..255 | 483 | panning speed |
| 168 | 21.0 | 11 | u | `pan_angle` | 0..1536 | 252 | panning direction, angle units |
| 179 | 22.3 | 1 | u | `pad0` | 0..0 | 0 | unused |
| 180 | 22.4 | 1 | u | `decoupled` | 0..1 | 45 | sending and receiving work independently of each other |
| 181 | 22.5 | 1 | u | `one_shot` | 0..1 | 831 | object triggers once, then locks |
| 182 | 22.6 | 1 | u | `latched` | 0..0 | 0 | run-time latch of `one_shot` |
| 183 | 22.7 | 3 | u | `key` | 0..6 | 116 | key number needed to operate; 0 none |
| 186 | 23.2 | 1 | u | `trig_push` | 0..1 | 134 | triggered by the use action |
| 187 | 23.3 | 1 | u | `trig_vector` | 0..0 | 0 | triggered by a bullet (hit scan) |
| 188 | 23.4 | 1 | u | `trig_reserved` | 0..0 | 0 | reserved trigger bit |
| 189 | 23.5 | 1 | u | `trig_enter` | 0..1 | 623 | triggered when a player enters the sector |
| 190 | 23.6 | 1 | u | `trig_exit` | 0..1 | 9 | triggered when a player leaves the sector |
| 191 | 23.7 | 1 | u | `trig_wall_push` | 0..1 | 519 | triggered by the use action on one of the sector's walls |
| 192 | 24.0 | 1 | u | `colored_light` | 0..1 | 85 | lighting effect also switches to the second palettes |
| 193 | 24.1 | 1 | u | `pad1` | 0..0 | 0 | unused |
| 194 | 24.2 | 12 | u | `travel_time_off` | 0..255 | 2131 | duration of the on-to-off travel, tenths of a second |
| 206 | 25.6 | 12 | u | `hold_time_off` | 0..255 | 99 | delay before the automatic return after reaching off, tenths of a second |
| 218 | 27.2 | 1 | u | `stop_flag_on` | 0..0 | 0 | run-time flag |
| 219 | 27.3 | 1 | u | `stop_flag_off` | 0..0 | 0 | run-time flag |
| 220 | 27.4 | 4 | u | `ceiling_pal2` | 0..10 | 85 | second ceiling palette for `colored_light` |
| 224 | 28.0 | 32 | s | `off_ceiling_z` | -567296..923648 | 1968 | ceiling z in the off state (moving sectors) |
| 256 | 32.0 | 32 | s | `on_ceiling_z` | -567296..877568 | 1960 | ceiling z in the on state |
| 288 | 36.0 | 32 | s | `off_floor_z` | -414720..1704960 | 1947 | floor z in the off state |
| 320 | 40.0 | 32 | s | `on_floor_z` | -411648..1664000 | 1949 | floor z in the on state |
| 352 | 44.0 | 16 | u | `marker0` | 0..65535 | 9630 | sprite index of the sector's first marker; stale in the file, see 9.3 |
| 368 | 46.0 | 16 | u | `marker1` | 0..65535 | 9334 | sprite index of the sector's second marker; stale in the file, see 9.3 |
| 384 | 48.0 | 1 | u | `crush` | 0..1 | 42 | moving sector damages what blocks it |
| 385 | 48.1 | 8 | u | `ceiling_xpan_frac` | 0..242 | 17 | fraction (1/256) below `ceilingxpanning` |
| 393 | 49.1 | 8 | u | `ceiling_ypan_frac` | 0..224 | 36 | fraction (1/256) below `ceilingypanning` |
| 401 | 50.1 | 8 | u | `floor_xpan_frac` | 0..254 | 211 | fraction (1/256) below `floorxpanning` |
| 409 | 51.1 | 3 | u | `damage_type` | 0..4 | 105 | damage class the sector deals |
| 412 | 51.4 | 4 | u | `floor_pal2` | 0..10 | 85 | second floor palette for `colored_light` |
| 416 | 52.0 | 8 | u | `floor_ypan_frac` | 0..248 | 391 | fraction (1/256) below `floorypanning` |
| 424 | 53.0 | 1 | u | `locked` | 0..1 | 29 | object ignores triggers until unlocked |
| 425 | 53.1 | 10 | u | `wind_speed` | 0..300 | 161 | wind speed |
| 435 | 54.3 | 11 | u | `wind_angle` | 0..1536 | 109 | wind direction, angle units |
| 446 | 55.6 | 1 | u | `wind_always` | 0..1 | 156 | wind runs in both states |
| 447 | 55.7 | 1 | u | `monster_lockout` | 0..1 | 496 | monsters cannot trigger the object |
| 448 | 56.0 | 11 | u | `bob_theta` | 0..1996 | 37 | phase of the bobbing motion, angle units |
| 459 | 57.3 | 5 | u | `bob_z_range` | 0..14 | 251 | amplitude of the bobbing motion |
| 464 | 58.0 | 12 | s | `bob_speed` | 0..60 | 251 | phase step of the bobbing motion |
| 476 | 59.4 | 1 | u | `bob_always` | 0..1 | 229 | bobbing runs in both states |
| 477 | 59.5 | 1 | u | `bob_floor` | 0..1 | 167 | bobbing moves the floor |
| 478 | 59.6 | 1 | u | `bob_ceiling` | 0..1 | 79 | bobbing moves the ceiling |
| 479 | 59.7 | 1 | u | `bob_rotate` | 0..1 | 2 | rotation variant of the bobbing motion |

`command` values in xsector records `[data]`: 0, 1, 2, 3, 5, 6, 7, 9, 10,
64, 65, 66.

### 9.6 xwall (24 bytes, 192 bits)

2,473 records.

| bit | byte.bit | width | sign | field | observed | nonzero | meaning |
|---:|---:|---:|---|---|---|---:|---|
| 0 | 0.0 | 14 | s | `owner_index` | 0..7802 | 2472 | index of the owning wall as last saved; ignore |
| 14 | 1.6 | 1 | u | `state` | 0..1 | 33 | current state: 0 off, 1 on |
| 15 | 1.7 | 17 | u | `progress` | 0..65536 | 33 | as xsector |
| 32 | 4.0 | 16 | s | `param` | 0..13 | 301 | type-specific parameter |
| 48 | 6.0 | 10 | u | `tx_channel` | 0..922 | 1224 | channel the object sends on; 0 none |
| 58 | 7.2 | 6 | u | `pad0` | 0..0 | 0 | unused |
| 64 | 8.0 | 10 | u | `rx_channel` | 0..1011 | 227 | channel the object listens on; 0 none |
| 74 | 9.2 | 8 | u | `command` | 0..72 | 1212 | command sent on `tx_channel` |
| 82 | 10.2 | 1 | u | `send_on` | 0..1 | 1240 | send when the state becomes on |
| 83 | 10.3 | 1 | u | `send_off` | 0..1 | 1197 | send when the state becomes off |
| 84 | 10.4 | 12 | u | `travel_time` | 0..0 | 0 | travel duration, tenths of a second |
| 96 | 12.0 | 12 | u | `hold_time` | 0..140 | 23 | delay before the automatic return, tenths of a second |
| 108 | 13.4 | 1 | u | `rest_state` | 0..0 | 0 | state the object returns to |
| 109 | 13.5 | 1 | u | `interruptible` | 0..1 | 41 | may be commanded while travelling |
| 110 | 13.6 | 1 | u | `pan_always` | 0..1 | 585 | texture panning runs in both states |
| 111 | 13.7 | 8 | s | `pan_x_speed` | -18..127 | 507 | horizontal panning speed |
| 119 | 14.7 | 8 | s | `pan_y_speed` | -128..32 | 201 | vertical panning speed |
| 127 | 15.7 | 1 | u | `decoupled` | 0..1 | 1 | as xsector |
| 128 | 16.0 | 1 | u | `one_shot` | 0..1 | 86 | object triggers once, then locks |
| 129 | 16.1 | 1 | u | `latched` | 0..0 | 0 | run-time latch of `one_shot` |
| 130 | 16.2 | 3 | u | `key` | 0..6 | 219 | key number needed to operate; 0 none |
| 133 | 16.5 | 1 | u | `trig_push` | 0..1 | 1116 | triggered by the use action |
| 134 | 16.6 | 1 | u | `trig_vector` | 0..1 | 315 | triggered by a bullet (hit scan) |
| 135 | 16.7 | 1 | u | `trig_reserved` | 0..1 | 2 | reserved trigger bit |
| 136 | 17.0 | 2 | u | `pad1` | 0..0 | 0 | unused |
| 138 | 17.2 | 8 | u | `xpan_frac` | 0..224 | 480 | fraction (1/256) below `xpanning` |
| 146 | 18.2 | 8 | u | `ypan_frac` | 0..224 | 211 | fraction (1/256) below `ypanning` |
| 154 | 19.2 | 1 | u | `locked` | 0..1 | 42 | object ignores triggers until unlocked |
| 155 | 19.3 | 1 | u | `monster_lockout` | 0..1 | 89 | monsters cannot trigger the object |
| 156 | 19.4 | 4 | u | `pad2` | 0..0 | 0 | unused |
| 160 | 20.0 | 32 | u | `pad3` | 0..0 | 0 | unused |

`command` values in xwall records `[data]`: 0, 1, 3, 64, 65, 72.

### 9.7 xsprite (56 bytes, 448 bits)

27,147 records.

| bit | byte.bit | width | sign | field | observed | nonzero | meaning |
|---:|---:|---:|---|---|---|---:|---|
| 0 | 0.0 | 14 | s | `owner_index` | 0..1199 | 27113 | index of the owning sprite as last saved; ignore |
| 14 | 1.6 | 1 | u | `state` | 0..1 | 2888 | current state: 0 off, 1 on |
| 15 | 1.7 | 17 | u | `progress` | 0..65536 | 2873 | as xsector |
| 32 | 4.0 | 10 | u | `tx_channel` | 0..1011 | 2623 | channel the object sends on; 0 none |
| 42 | 5.2 | 10 | u | `rx_channel` | 0..1011 | 4461 | channel the object listens on; 0 none |
| 52 | 6.4 | 8 | u | `command` | 0..81 | 2471 | command sent on `tx_channel` |
| 60 | 7.4 | 1 | u | `send_on` | 0..1 | 2288 | send when the state becomes on |
| 61 | 7.5 | 1 | u | `send_off` | 0..1 | 2377 | send when the state becomes off |
| 62 | 7.6 | 2 | u | `wave` | 0..3 | 26 | easing curve selector |
| 64 | 8.0 | 12 | u | `travel_time` | 0..255 | 585 | travel duration, tenths of a second |
| 76 | 9.4 | 12 | u | `hold_time` | 0..255 | 1945 | delay before the automatic return, tenths of a second |
| 88 | 11.0 | 1 | u | `rest_state` | 0..1 | 2 | state the object returns to |
| 89 | 11.1 | 1 | u | `interruptible` | 0..1 | 5 | may be commanded while travelling |
| 90 | 11.2 | 2 | u | `pad0` | 0..0 | 0 | unused |
| 92 | 11.4 | 2 | u | `respawn_pending` | 0..0 | 0 | run-time respawn stage |
| 94 | 11.6 | 1 | u | `pad1` | 0..0 | 0 | unused |
| 95 | 11.7 | 1 | u | `absent_teams` | 0..1 | 972 | sprite is removed at map start in team games |
| 96 | 12.0 | 8 | u | `drop_item` | 0..144 | 673 | type number of the item left when the object is destroyed; 0 none |
| 104 | 13.0 | 1 | u | `decoupled` | 0..1 | 1 | as xsector |
| 105 | 13.1 | 1 | u | `one_shot` | 0..1 | 1366 | object triggers once, then locks |
| 106 | 13.2 | 1 | u | `latched` | 0..0 | 0 | run-time latch of `one_shot` |
| 107 | 13.3 | 3 | u | `key` | 0..6 | 50 | key number needed to operate; 0 none |
| 110 | 13.6 | 1 | u | `trig_push` | 0..1 | 813 | triggered by the use action |
| 111 | 13.7 | 1 | u | `trig_vector` | 0..1 | 250 | triggered by a bullet (hit scan) |
| 112 | 14.0 | 1 | u | `trig_impact` | 0..1 | 63 | triggered by an explosion or projectile impact |
| 113 | 14.1 | 1 | u | `trig_pickup` | 0..1 | 103 | triggered when picked up |
| 114 | 14.2 | 1 | u | `trig_touch` | 0..1 | 2 | triggered when touched |
| 115 | 14.3 | 1 | u | `trig_sight` | 0..0 | 0 | triggered when seen |
| 116 | 14.4 | 1 | u | `trig_proximity` | 0..1 | 29 | triggered when something comes near |
| 117 | 14.5 | 2 | u | `pad2` | 0..0 | 0 | unused |
| 119 | 14.7 | 5 | u | `absent_skill` | 0..31 | 2591 | bit n set: sprite is removed at map start at difficulty n (0..4) |
| 124 | 15.4 | 1 | u | `absent_single` | 0..1 | 1761 | sprite is removed at map start in single-player games |
| 125 | 15.5 | 1 | u | `absent_bloodbath` | 0..1 | 1066 | sprite is removed at map start in deathmatch games |
| 126 | 15.6 | 1 | u | `absent_coop` | 0..1 | 1700 | sprite is removed at map start in cooperative games |
| 127 | 15.7 | 1 | u | `monster_lockout` | 0..1 | 181 | monsters cannot trigger the object |
| 128 | 16.0 | 16 | s | `param1` | 0..9012 | 10883 | type-specific parameter |
| 144 | 18.0 | 16 | s | `param2` | 0..4546 | 5431 | type-specific parameter |
| 160 | 20.0 | 16 | s | `param3` | 0..4546 | 4130 | type-specific parameter |
| 176 | 22.0 | 11 | u | `goal_angle` | 0..0 | 0 | run-time (monster steering) |
| 187 | 23.3 | 2 | s | `dodge_dir` | 0..0 | 0 | run-time (monster steering) |
| 189 | 23.5 | 1 | u | `locked` | 0..1 | 161 | object ignores triggers until unlocked |
| 190 | 23.6 | 2 | u | `medium` | 0..0 | 0 | run-time (what the sprite is immersed in) |
| 192 | 24.0 | 2 | u | `respawn` | 0..3 | 41 | respawn rule selector |
| 194 | 24.2 | 16 | u | `param4` | 0..4546 | 6901 | type-specific parameter |
| 210 | 26.2 | 6 | u | `pad3` | 0..0 | 0 | unused |
| 216 | 27.0 | 8 | u | `lock_msg` | 0..4 | 10 | message number shown when the object is locked |
| 224 | 28.0 | 12 | u | `health` | 0..0 | 0 | run-time health |
| 236 | 29.4 | 1 | u | `deaf` | 0..1 | 15 | monster does not react to sound |
| 237 | 29.5 | 1 | u | `ambush` | 0..0 | 0 | monster flag |
| 238 | 29.6 | 1 | u | `guard` | 0..1 | 19 | monster holds its position |
| 239 | 29.7 | 1 | u | `flag4` | 0..0 | 0 | reserved monster flag |
| 240 | 30.0 | 16 | s | `target` | 0..0 | 0 | run-time (sprite index of a monster's target) |
| 256 | 32.0 | 32 | s | `target_x` | 0..0 | 0 | run-time |
| 288 | 36.0 | 32 | s | `target_y` | 0..0 | 0 | run-time |
| 320 | 40.0 | 32 | s | `target_z` | 0..0 | 0 | run-time |
| 352 | 44.0 | 16 | u | `burn_time` | 0..0 | 0 | run-time |
| 368 | 46.0 | 16 | s | `burn_source` | 0..0 | 0 | run-time |
| 384 | 48.0 | 16 | u | `height` | 0..0 | 0 | run-time |
| 400 | 50.0 | 16 | u | `state_timer` | 0..0 | 0 | run-time |
| 416 | 52.0 | 32 | u | `runtime_slot` | 0..0 | 0 | run-time; holds a memory address in the original; ignore |

`command` values in xsprite records `[data]`: 0..3, 5..9, 11, 64..76, 81.

Version 6 rule `[static]`: in a version-6 map the loader replaces
`absent_teams` by the value of `absent_bloodbath` after reading the
record. `[data]`: in the one 6.03 map both bits are 0 in all 106
xsprite records, so the rule has no visible effect in the extract.

The `absent_*` fields decide which sprites exist once a game has started;
the sizing of the sprite table must use the file's sprite count (an upper
bound), not the count after removal.

## 10. Checksum and end of file

The last 4 bytes are a u32: the CRC-32 of every preceding byte of the
file **as stored** (obfuscated bytes, not decoded ones). CRC-32 is the
common one (reflected polynomial `0xEDB88320`, initial value
`0xFFFFFFFF`, final complement; the CRC of the ASCII string `123456789`
is `0xCBF43926`). `[data]`: equal in all 69 maps. A mismatch is a corrupt
file `[static]`.

Nothing follows the checksum `[data]`.

## 11. `statnum` and type numbers in the data

`statnum` is the Build status list a sprite starts on. Type numbers are
in `lotag`. The lists below are what the 69 maps contain `[data]`; the
one-line descriptions are `[static]` and only orient the reader. Names
and behaviour of individual types are game logic and are not part of
this specification.

| `statnum` | Sprites | Types present (count) | Description |
|---:|---:|---|---|
| 0 | 13,545 | 0 (6,581); 1..2 (988); 6..7, 9..12 (802); 18..19 (294); 20..23 (1,747); 30, 32 (589); 700..703, 706..709, 711 (2,544) | scenery and logic objects that are not simulated every tick: decoration, player starts (1, 2), link points between stacked or submerged sectors (6..12), switches (20..23), sound and effect generators (700..711) |
| 3 | 6,360 | 41..46 (630); 50 (43); 60, 62..70, 72, 73, 76, 79 (3,977); 29 values within 100..146 (1,710) | things the player picks up |
| 4 | 4,472 | 400, 401, 403, 404, 406..408, 410..413, 415..417, 427 | destructible and usable objects |
| 6 | 5,475 | 201..214, 216..224, 227, 229, 230, 244..249, 251 | monsters |
| 10 | 1,461 | 3, 4, 5, 8 | sector markers (section 9.3); always invisible helpers |
| 11 | 1,269 | 452, 454..459 | traps and hazards |
| 12 | 2,479 | 710 | ambient sound sources |
| 16 | 24 | 15 | path markers (only in `cryptic/CPSL.MAP`) |

No other `statnum` occurs in a file. The game moves sprites to other
lists and creates sprites on lists 1, 2, 5, 7, 8, 9, 13, 14 and 15 during
play `[static]`.

Link points come in pairs `[data]`: in every map the multiset of `param1`
values of the type-6 sprites equals that of the type-7 sprites, likewise
types 9 and 10, and types 11 and 12. The pair with equal `param1` joins
two sectors (stacked sectors, water surfaces) `[static]`.

Sector types (`lotag`) `[data]`: 0 (19,525 sectors), 600 (1,698), 602
(54), 604 (78), 607 (3), 612 (3), 613 (15), 614 (383), 615 (43), 616
(132), 617 (300), 618 (109), 619 (5).

Wall types (`lotag`) `[data]`: 0 (180,335 walls), 20 (42), 21 (4), 511
(313).

Key numbers (`key`) run 1..6 `[data]`.

Channels `[data]`: `tx_channel` and `rx_channel` are 0..1023. Numbers
below 100 are reserved for the game itself (17 distinct ones occur: 1..5,
7, 8, 51, 60, 65, 70, 75, 80, 81, 88, 89, 99); from 100 up they are free
for the map (2,424 sending channels have a listener in the same map, 127
have none).

## 12. Irregular data a reader must accept

Checks that hold for every record of all 69 maps `[data]`:

- The sectors' wall ranges are consecutive and cover the wall table
  exactly: sector 0 has `wallptr` 0, each next sector's `wallptr` is the
  previous `wallptr + wallnum`, and the last ends at `numwalls`.
- `point2` of a wall lies inside its own sector's wall range, and within a
  sector `point2` is a permutation of the range (every wall is the
  `point2` of exactly one wall). The walls of a sector thus split into
  closed loops.
- `nextwall` and `nextsector` are both -1 or both valid indices.
- For a wall with `nextwall >= 0`, its two end points are the end points
  of `wall[nextwall]` in reverse order.
- `0 <= sectnum < S` for every sprite.

Things that are **not** guaranteed `[data]`:

1. **A loop is not always a run of consecutive wall indices.** In 13 maps
   (75 links in total) a sector stores an inner loop in the middle of
   another loop's index run (example shape: walls `a..a+10`, then a
   separate loop `a+11..a+14`, then wall `a+15` whose `point2` closes the
   first loop back to `a`). Always follow `point2`; never assume that a
   loop ends where `point2 < index`.
2. One sector has `wallnum` 2 (`E6M7`, sector 144): a degenerate sliver
   with no area.
3. `nextwall` is not reciprocal for one wall (`E3M5`, wall 264: its
   partner points to a third wall), and for one wall `nextsector` is not
   the sector that owns `nextwall` (`cryptic/CP02.MAP`, wall 1836).
4. 25 walls have `xrepeat` or `yrepeat` 0; 2 sprites (markers) have
   `xrepeat`, `yrepeat` and `clipdist` 0.
5. `overpicnum` is -1 on 1,656 two-sided walls and 0 on 96,996.
6. 1,655 sprites have `picnum` 0 (logic objects, mostly invisible).
7. Sprite `ang` is outside 0..2047 in 1,439 sprites.
8. Stale fields that must be recomputed, not trusted: sprite `xvel`
   (8.3), `owner_index`, `progress` (9.4), `marker0`, `marker1` (9.3),
   the header position (5).
9. Flag combinations with no effect: section 8.4 (masking bits on
   one-sided walls) and section 8.5 (`heinum` without the slope bit).
10. 879 sectors have `ceilingz == floorz`.

## 13. Unknown or unconfirmed

- `[static]` only, no data or oracle evidence yet: the meaning of every
  extension field (last column of 9.5 to 9.7), the Blood flag bits of
  8.4, the renumbering of `extra` (9.1), the marker rule's deletion case
  (9.3; no sprite in the extract triggers it), the use of sector `filler`
  (8.1) and of `mark` (5), the version-6 `absent_teams` rule (9.7), the
  header-obfuscation test for a version-7 file whose header is in clear
  (no such file exists in the extract), and the acceptance of smaller
  extension record sizes (6).
- Not specified: map versions 6.00 to 6.02 (none in the extract).
- Not specified here: what the type numbers, commands, waves and damage
  classes do. That is game logic and lives in `game/blood`.
- `parallaxtype` and `visibility` are passed through; their effect on the
  picture is for the render specification.
