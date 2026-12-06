# Sizing: the Shadow Warrior carts

Status: revision 5 (SwCook3, 2026-12-06: the packs written, with the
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
numbers are the written packs' (`total` = 2 MiB + the pack + the estimated
lists).

Reproduce (repository root; about 3 min a cart on 6 cores, cold):

```
python3 -m tools.cook.shadow.cart --cart sw|td|wt -o CART.pack --report CART.json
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
| file table | 1,792 | 1,792 | 1,984 | |
| art: tile texels (TEXL, incl. 472 voxel views) | 17,279,968 | 16,960,112 | 17,807,472 | n64-tiles.md, error limit 4.0 |
| art: TDIR, TMET, TPAL (33 lookups), TABL | 53,952 | 55,888 | 55,216 | compressed where n64_pack does |
| art: opacity masks (MDIR, MBIT) | 1,795,472 | 1,666,112 | 1,817,888 | n64-masks.md |
| art: voxel table (B64M) | 4,544 | 4,560 | 4,576 | n64-models.md, 59 models |
| maps (cores version 5, records, directory) | 1,887,680 | 2,216,880 | 2,250,112 | n64-map.md, LZ |
| sounds (SNDN, SFXB) | 7,566,624 | 8,025,360 | 7,609,712 | n64-snd.md 3.1, B64A 4-bit |
| music | 16,168,224 | 16,168,224 | 16,168,224 | n64-music.md, B64A 4-bit, 11,025 Hz mono |
| cutscenes, 320 x 200 | 2,342,096 | 3,981,616 | 1,584,080 | `tools/cook/n64_cuts.py`, n64-pack.md 39 |
| game resources (PALETTE, PLOCK, EDITION) | 2,048 | 2,048 | 2,048 | n64-game.md 40..42 |
| static lists **[EST]** | 6,029,592 | 7,698,129 | 7,811,556 | not baked; Blood's 66.9 bytes per wall |
| **total** | **55,229,144** | **58,877,873** | **57,210,020** | of 67,108,864 |
| free | 11,879,720 | 8,230,991 | 9,898,844 | |

Without the lists the carts hold 49,199,552, 51,179,744 and 49,398,464
bytes (packs of 47,102,400, 49,082,592 and 47,301,312 bytes). Counting the
lists by sectors instead of walls moves them by -89,067, +460,148 and
-64,575 bytes. Each map's records section is 48 bytes with no records:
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
