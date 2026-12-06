# Native format: the map pack

Status: version 4 (ConvexFlats, 2026-11-19; version 3 stored triangles,
3 or 6 bytes each, where version 4 stores convex polygons). Writer
`tools/cook/n64_map.py`;
reader `engine/res/map.c`. Rules: `docs/architecture.md` 4.4 and D16. In
the pack both sections of a map are stored compressed (`n64-pack.md` 4,
CartFit 2026-11-18): the layout below is the bytes as used, after the
loader's in-place decode; nothing here changed.
Version 5 (SwCook3, 2026-12-06; Shadow Warrior, `docs/specs/sw-cook.md` 7)
is version 4 with a 160-byte header carrying the sky's horizon scale; Blood
packs stay version 4, byte for byte. The reader takes both.

## 1. Core section

One section per map, read by one DMA chain to the end of its load room at
the start of the `map` row, decoded there in place and used in place. Big
endian. Every part starts at a multiple of
16 from the section start and is padded with zeros to a multiple of 16.
The sprites come last so that the loader extends the sprite table in place
to the pool size (the bytes after the section in the row; a compressed
core's margin borrows them during the decode).

Header, 144 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64M` |
| 4 | u32 | version = 4 |
| 8 | u32 | section bytes |
| 12 | u32 | flags: bit 0 = polygon entries are 16 bits (set when a sector has more than 256 walls) |
| 16 | u32 x 4 | numsectors, numwalls, numsprites (in the section), sprite pool P (D16: 2048; Shadow Warrior 3,072, Main's provisional value of 2026-12-06) |
| 32 | u32 x 4 | visibility, parallaxtype, pskybits, tile set (0 Blood, 1 Cryptic Passage) |
| 48 | i32 x 5 | start x, y, z, angle, sector (the map header's) |
| 68 | u32 x 8 | offsets: sectors, walls, sprites, first polygons, polygons, polygon entries E (a count, at most 65,535), tile list, tile count |
| 100 | i16 x 16 | pskyoff[0..15] (unused entries 0) |
| 132 | u32 x 2 | offset of linked surfaces, their count |
| 140 | u32 | polygon count |

Version 5 adds 16 bytes (header 160 bytes; the first part, the sectors,
starts at 160):

| Offset | Type | Field |
|---:|---|---|
| 144 | u32 | horizon scale of the sky, 16.16 (65536 = 1, version 4's value; Shadow Warrior 8192: the sky moves one eighth as far as the world when looking up or down, `sw-view.md` 6) |
| 148 | 12 bytes | 0 |

Parts, in this order:

| Part | Bytes | Content |
|---|---|---|
| sectors | 40 * S | `sectortype` of `include/b64/build.h`, field by field, big endian |
| walls | 32 * (W + 1) | `walltype`; one spare zero record after the last wall (`build_bind_world` keeps it zero) |
| first polygons | 2 * (S + 1) | u16: the entry of the polygons part where each sector's polygons start; entry S = E |
| polygons | E or 2 * E | entries, u8 (u16 with flag bit 0); per polygon its corner count n, 3 to 10, then n wall numbers relative to the sector's `wallptr`, each below its `wallnum`. One set serves floor and ceiling |
| tile list | 2 * N | u16, ascending: every tile the map's sectors, walls and sprites name, with every animation frame (the static tile set). The loader refuses the map when the store lacks one of them |
| linked surfaces | 20 * L | section 3 |
| sprites | 44 * numsprites | `spritetype`; the map's own sprites (or a snapshot's live sprites), index order |

The polygons of a sector are its triangulation (`tools/cook/triangulate.py`,
every corner an existing wall point) with diagonals removed wherever the
two polygons beside one make a convex polygon of at most 10 corners
(`triangulate.convex_polygons`, exact integers; of six diagonal orders the
one leaving the fewest polygons): they cover exactly what the triangles
cover. Every angle is at most 180 degrees (corners on a
straight edge stay), no point is a corner twice, the corners run in the
orientation of the outer loops, and each polygon starts at its lowest wall
number that turns. 10 corners leave room for the view volume's six cuts
within `B64_GPU_POLY_MAX` (16). Campaign (68 maps): 139,005 triangles,
53,300 polygons; CP09, the most triangles, 6,197 and 2,432.
They are made over the map file's (or the snapshot's) points: where the
game moves points so that they no longer cover the outline (a door loop
turning inside its sector), the renderer cuts the live outline into
polygons of the same format (`engine/render/flatcut.c`, `flatlive.c`,
`docs/design/render.md` 2).

The loader reads the header, checks every offset against the counts, swaps
the words to the host's order on the host (the cart uses them as read),
checks that each sector's polygons end at the next sector's first entry
with 3 to 10 distinct corners each naming one of its walls (its walls
within the wall table) and that they number the header's count (any
failure is fatal), then
allocates `44 * (P - numsprites)` more bytes directly after the section,
then the side tables of `build_world_side_bytes`, and the 13,824-byte
collision scratch, and binds them (`build_bind_world`,
`build_bind_clipscratch`). E1M1 (snapshot tables, host log of the M1
scene, ConvexFlats): core 78,576 bytes (version 3: 79,744), map row in use
after the load 207,840 bytes (209,008); 407 polygons for 1,194 triangles.
Campaign (68 maps): cores 8,586,864 bytes as used, 3,552,771 stored
(version 3: 8,706,416 and 3,616,822).

## 2. Values as the game sees them

Records are stored as the cook's Blood front end leaves them after the
load-time rules of `tools/cook/blood_map.load_rules` (sprite `xvel` =
index, marker links). The loader changes no field. The tables are sized by
the map: sectors and walls at their own counts, sprites at the pool size P
of the header.

## 3. Linked surfaces

Room over room (`docs/specs/build-render.md` section 10). 20 bytes each:
i16 sector, i16 target sector, u16 surface (0 floor, 1 ceiling), u16 0,
i32 dx, dy, dz: the floor or ceiling of `sector` is an opening into
`target`, seen from a camera displaced by (dx, dy, dz). The cook's Blood
front end finds them: marker sprite pairs (lower types 6, 10, 12, 14;
upper 7, 9, 11, 13; partners share their extension record's `param1`)
whose lower sector's ceiling or upper sector's floor shows the opening
picture (tile 504); the displacement is the partner marker's position
minus the own marker's. E1M1 has four (sectors 28/30 and 65/90). The
renderer draws nothing for such a surface and draws the view through it
(`docs/design/render.md` 3). The game will supply links when it moves them
(M3); the table is the map's state at load.

Wall mirrors (M6 Picture) are entries of the same table with surface 2:
`sector` is the wall's sector, `target` the wall number (one of the
sector's walls), displacement 0. The cook lists every wall whose `picnum`
in the map file is 504 (at run time the game gives mirror walls tile
numbers of 30461 and up and `overpicnum` 504, so a snapshot cannot be
used). 11 walls in 7 of the 69 maps: DM1 2322, 2362; E1M3 2269, 2273; E2M4
3838 (two-sided), 5399; E2M6 1781; E6M4 1908, 1912; E6M5 2553; CP02 513.
The loader refuses a mirror whose wall is not in its sector; the table
holds at most 2 * sectors + walls entries. The renderer draws nothing for
the wall and draws the reflected view (`docs/design/render.md` 3).

Shadow Warrior (`tools/cook/shadow/maps.py`, `docs/specs/sw-cook.md` 6,
positions after the group shift of section 3.1 below): a wall whose
`overpicnum` in the map file is 340, with `cstat` bit 5, a `nextsector`, and
that sector's floor not parallaxed, is mirror k (ascending wall order; at
run time the game gives it tile 6000 + k). A plain mirror is an entry of
surface 2 as Blood's. A **window** (wall `lotag` 306, its camera sprite of
`hitag` 1000 and `lotag` the wall's `hitag` with `extra` bit 6 clear) is an
entry of **surface 3**: `sector` the wall's sector, `target` the wall (one
of the sector's, as for surface 2), the u16 after the surface field the
camera sprite's `sectnum` (the view's flood starts there, forced), dx and
dy the camera's position minus the wall's midpoint (each coordinate the sum
of the two ends divided by 2, truncated toward zero), dz 0; the view is not
flipped. A TV camera (`extra` bit 6 set) has no entry (the game draws it).
43 mirrors in 23 of the 76 map files: SW 6 plain, 5 windows, 5 TV; Twin
Dragon's own maps 2 plain; Wanton Destruction 9, 11, 5.

### 3.1 Shadow Warrior's group shift and loader rule

The cook moves the marked sector groups as the game's map start does
(`sw-cook.md` 2: walls, sprites and the start of every group reached from
an offset marker, slots 0 to 31 in order) and clears `cstat` bits 4 and 5
of every sprite whose alignment bits are both set (`sw-cook.md` 3). The
markers stay in the sprite table, status 0, at their shifted positions:
the game deletes them and applies no displacement. A map's tile list also
names the tiles the game puts on its surfaces at map start (2356 and 2357
when it names 341 or 342, 6000 + k per mirror) and the parental lock's
replacements of its wall, floor and ceiling tiles (`sw-cook.md` 8).

## 4. Posed worlds

For scenes compared with oracle pictures the cook may take the sector,
wall and sprite tables from an oracle world snapshot of the same map
(`n64_pack.py --snapshot`): the world as the game left it at that tick
(sprites removed or hidden by the game's map start, doors in their start
positions). The triangulation is made from those tables; linked surfaces
still come from the map file (the snapshot's opening surfaces carry
run-time tile numbers beyond the tile set).

## 5. Game records section

Id core + 1, version 4 (M1Link, 2026-11-18; version 3 had no source
fields). Writer `tools/cook/n64_map.extension`; reader
`engine/res/glue.c`, which reads the section into the `map` row after the
core (`b64_map_alloc`), checks it and hands it to the game as
`game_map_t` (`include/b64/game.h`) together with the core header's start
position, visibility, pskybits and parallaxtype. The engine reads only the
header; the records are the game's.

Header, 48 bytes, big endian:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64X` |
| 4 | u32 | version = 4 |
| 8 | u32 | section bytes |
| 12 | u32 x 3 | counts of xsector, xwall, xsprite records |
| 24 | u32 | xsprite growth: records the game may add beyond the file's (per map; the cook's default 576, M6Lead's decision from the in-tick peak of 614 records on CPBB03, 101 of the file and 513 added, every other map at most 504 added; before, 512 from the oracle's peak of 376 on E1M6; `n64_pack.py --xsprite-growth MAP=N`) |
| 28 | u32 | source map version word (0x0603 or 0x0700; `src-map.md` 3) |
| 32 | u32 | source header `mark` |
| 36 | i32 | source header `revision` |
| 40 | u32 | CRC-32 stored at the end of the source file |
| 44 | u32 | 0 |

Then the three record arrays in the file's bit layout (60, 24, 56 bytes;
`docs/formats/src-map.md` 9.5-9.7), xsectors from offset 48, each in the
order of its owner's index (the k-th record belongs to the k-th owner whose
`extra` is > 0), each padded to 16; the section ends with the xsprite
array's padding. A posed world has no records (counts 0); the source
fields are still the map file's. E1M1: 101 xsector, 49 xwall and 451
xsprite records, 32,560 bytes; the map row holds 214,624 bytes after the
core and the records.
