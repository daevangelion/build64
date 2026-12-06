# Sizing: the Shadow Warrior carts

Status: revision 7 (SwCook5, 2026-12-06: the static lists cooked, rule S
of `specs/sw-static.md` with `sw-data.md` 8's rulings, in place of the
estimate; `n64-pack.md` 7). Revision 6 (SwCook3, 2026-12-06: large sky
tiles at source size,
`n64-tiles.md` 2; sprite pool 3,072 in every map core). Revision 5
(SwCook3, 2026-12-06: the packs written, with the
transforms of `specs/sw-cook.md` and the cook items of `sw-view.md`,
`sw-sim.md` and `sw-audio.md`: models by distinct file, the group shift,
sky fields and map core version 5, mirror and window links, empty tiles,
map records sections, the parental lock, taunts, cutscene rows in
animation order, the base palette and edition resources). Revision 4
(SwCook-2, 2026-12-05): three carts, one game each, at full quality,
architecture D28; Twin Dragon with all 28 level slots, `specs/sw-data.md`
6. Clean side. Measured by cooking the data of
`$B64_WORK/data/sw` (GOG Shadow Warrior Complete) and the oracle's
`$B64_WORK/data/sw-derived/palookup.bin` with the cook's native writers;
numbers are the written packs' (`total` = 2 MiB + the pack, lists
included).

Reproduce (repository root, cook venv; about 3 min a cart on 6 cores,
cold, and about a minute more for the lists' host build and bake):

```
python3 -m tools.cook.shadow.cart --cart sw|td|wt --lists -o CART.pack --report CART.json
```

## 1. The carts

| | Shadow Warrior | Twin Dragon | Wanton Destruction |
|---|---|---|---|
| files | SW.GRP | SW.GRP with dragon/ over it | WT.GRP |
| tiles stored (numbers 0..6007) | 4,432 | 4,641: SW's with TILES021 replaced, 022 and 023 added | 4,480 |
| maps | 28 | 28: the 16 of dragon/ and the 12 SW maps they do not replace | 32 (4 user maps, `specs/sw-data.md` 6) |
| effect names / samples, with the 10 taunts | 575 / 540 | 591 / 549 (SW's, 52 replaced or added) | 575 / 530 |
| voxel models / tiles / views | 59 / 68 / 472 | the same | the same |
| link entries (mirrors, windows) | 11 | 12 | 20 |
| cutscenes | 4 ANM | 4 ANM (its own ZFCIN.ANM) | 4 ANM |
| music | 13 CD tracks, 2,607 s | the same | the same |

Full quality: cutscenes 320 x 200, music 4-bit at 11,025 Hz. Every tile of
the game's set is stored (the game names tiles in code, as for Blood:
`tools/cook/carts.py`), judged under every `pal` the maps draw it with (31
tables; `pal` 12, which Twin Dragon's and Wanton Destruction's maps use,
draws as `pal` 0) and every `pal` of the parental lock's swaps. 11 tile
numbers are empty entries (340, 2356, 2357, 6000 to 6007, `sw-cook.md` 4).
Identical tiles share texels and identical VOC files are stored once.

## 2. Budget (bytes on the cart)

| Content | Shadow Warrior | Twin Dragon | Wanton Destruction | Format |
|---|---:|---:|---:|---|
| resident image, code units | 2,097,152 | 2,097,152 | 2,097,152 | the pack starts at 2 MiB (n64-pack.md) |
| file table | 2,464 | 2,464 | 2,752 | |
| art: tile texels (TEXL, incl. 472 voxel views) | 18,518,560 | 17,970,112 | 18,932,160 | n64-tiles.md, error limit 4.0 |
| art: TDIR, TMET, TPAL (33 lookups), TABL | 54,624 | 56,672 | 55,824 | compressed where n64_pack does |
| art: opacity masks (MDIR, MBIT) | 1,795,472 | 1,666,112 | 1,817,888 | n64-masks.md |
| art: voxel table (B64M) | 4,560 | 4,544 | 4,592 | n64-models.md, 59 models |
| maps (cores version 5, records, directory) | 1,887,680 | 2,216,896 | 2,250,096 | n64-map.md, LZ |
| sounds (SNDN, SFXB) | 7,566,624 | 8,025,360 | 7,609,712 | n64-snd.md 3.1, B64A 4-bit |
| music | 16,168,224 | 16,168,224 | 16,168,224 | n64-music.md, B64A 4-bit, 11,025 Hz mono |
| cutscenes, 320 x 200 | 2,342,096 | 3,981,616 | 1,584,080 | `tools/cook/n64_cuts.py`, n64-pack.md 39 |
| game resources (PALETTE, PLOCK, EDITION) | 2,048 | 2,048 | 2,048 | n64-game.md 40..42 |
| static lists | 4,504,768 | 7,116,944 | 6,055,136 | n64-pack.md 7, rule S, baked by the engine alone |
| **total** | **54,944,272** | **59,308,144** | **56,579,664** | of 67,108,864 |
| free | 12,164,592 | 7,800,720 | 10,529,200 | |

Static lists (revision 7): rule S lists 6,374, 11,010 and 9,475 sectors
(28, 28 and 32 maps; Twin Dragon's count includes its 12 Shadow Warrior
maps); the bake refuses 59, 61 and 77 of them (over 48 keys or 96
sub-lists, a polygon of more than 32 triangles, coordinates out of range),
which draw today's way, and lists 6,315, 10,949 and 9,398: raw 9,771,776,
15,435,056 and 13,247,264 bytes, LZ streams 4,368,899, 6,912,474 and
5,869,081, sections as above (713, 650 and 644 bytes a listed sector;
Blood's campaign 670). Largest: `$tank` 375,920, `$hidtemp` 321,728,
`$dmdrop` 287,936 (Shadow Warrior). Against the estimate of revision 6:
-1,524,824, -581,185 and -1,756,420 bytes. The tile tables and the voxel
table above are as cooked at this head (the cook's commits after revision
6): +560, +640 and +560 bytes against revision 6 together; the file table
holds one more entry a map.

The game's map start changes the pictures of some listed sectors (the
openings 341 and 342 become 2356 and 2357, mirror walls and the sectors
behind them get 6000 + k: `specs/sw-cook.md` 4, 6), whose lists the cart's
key check then drops: at most 261, 257 and 217 listed sectors, 130,944,
129,888 and 123,024 stream bytes (3.0%, 1.9%, 2.1%). Counted from the
cooked maps; on the oracle's tick-0 snapshots of `sw:$BULLET` and
`wt:$WHIRL` the sectors whose checked fields differ are exactly these, on
`sw:$SHRINE` 10 of its 14.

Large skies (revision 6): 14, 12 and 13 sky tiles keep their full picture
(512 x 300, 1024 x 256 or 300, 128 x 128 and 512 x 256 tiles that the
surface version shrank to 128 x 64 or less), 7, 9 and 8 of them with a
surface version as well for repeating surfaces: +1,238,736, +1,010,128 and
+1,124,752 bytes against revision 5, all texels and tile tables.

Packs of 52,847,120, 57,210,992 and 54,482,512 bytes; without the lists the
carts hold 50,439,504, 52,191,200 and 50,524,528 bytes. Each map's records
section is 48 bytes with no records:
Shadow Warrior keeps its data in the map tables. Against revision 4: +204,912,
+192,640 and +217,088 bytes, mostly the 10 taunts (about 150 KB a cart) and
the voxel views judged under the maps' `pal`s; the 59 models in place of 68
save 72 views. Twin Dragon's texels are smaller with the 12 SW maps than
without them: the maps change which tiles get a surface version and under
which `pal`s each is judged.

## 3. Data facts behind the numbers

- Maps: plain version 7 (`build_map.read_plain`). Most sprites in one file:
  1,961 ($YAMATO), under the pool of 2,048. Highest tile drawn: 5,904 (Twin
  Dragon). Walls cooked as stored (`specs/sw-data.md` 4;
  `BuildMap.wall_defects`): $YAMATO (Shadow Warrior and Wanton Destruction)
  wall 862, which no point2 names; Wanton Destruction's $AUTO wall 426 and
  $BATH walls 108-115 and 118-123 (the loop 108-123 of sector 14), each
  with a nextwall whose end points are not its own reversed.
- Palette: PALETTE.DAT, 6-bit, 32 shade rows, the same in both GRPs.
- Effects: 1,182 VOC files in the three trees, 8-bit PCM in block types 1
  and 9 at 6,000 to 22,222 Hz (11,111 Hz for 985), no repeat or marker
  blocks; 4 files carry a byte after the terminator.
- Cutscenes: LPF ANM, 320 x 200, 4 to 15 frames per second; the
  RunSkipDump re-coding is 8-41% smaller than the files (`src_anm` decodes
  every frame equal to ffmpeg's decoder on the files ffmpeg reads).
- Wanton Destruction's ART files all differ from Shadow Warrior's as files,
  but 4,228 of its 4,470 tiles are identical to Shadow Warrior's tile of the
  same number; Twin Dragon adds 323 tiles of its own to Shadow Warrior's.
