# Sizing: the Shadow Warrior carts

Status: revision 4 (SwCook-2, 2026-12-05: three carts, one game each, at
full quality, architecture D28; Twin Dragon with all 28 level slots,
`specs/sw-data.md` 6). Clean side. Measured by cooking the data of
`$B64_WORK/data/sw` (GOG Shadow Warrior Complete) and the oracle's
`$B64_WORK/data/sw-derived/palookup.bin` with the cook's native writers;
numbers only.

Reproduce (repository root; about 3 min a cart on 6 cores, cold):

```
python3 -m tools.cook.shadow.cart --cart sw|td|wt --cache $B64_WORK/tmp/<you>/cache --report CART.json
```

## 1. The carts

| | Shadow Warrior | Twin Dragon | Wanton Destruction |
|---|---|---|---|
| files | SW.GRP | SW.GRP with dragon/ over it | WT.GRP |
| tiles (numbers 0..) | 4,422 (5,524) | 4,631 (5,904): SW's with TILES021 replaced, 022 and 023 added | 4,470 (5,679) |
| maps | 28 | 28: the 16 of dragon/ and the 12 SW maps they do not replace | 32 (4 user maps, `specs/sw-data.md` 6) |
| effect names / samples | 565 / 530 | 581 / 539 (SW's, 52 replaced or added) | 565 / 520 |
| cutscenes | 4 ANM | 4 ANM (its own ZFCIN.ANM) | 4 ANM |
| music | 13 CD tracks, 2,607 s | the same | the same |

Full quality: cutscenes 320 x 200, music 4-bit at 11,025 Hz. Every tile of
the game's set is stored (the game names tiles in code, as for Blood:
`tools/cook/carts.py`), judged under every `pal` the maps draw it with (31
tables; `pal` 12, which Twin Dragon's and Wanton Destruction's maps use,
draws as `pal` 0). Identical tiles share texels and identical VOC and ANM
files are stored once.

## 2. Budget (bytes on the cart)

| Content | Shadow Warrior | Twin Dragon | Wanton Destruction | Format |
|---|---:|---:|---:|---|
| resident image, code units | 2,097,152 | 2,097,152 | 2,097,152 | the pack starts at 2 MiB (n64-pack.md) |
| file table | 1,040 | 1,040 | 1,136 | |
| art: tile texels (TEXL, incl. 544 voxel views) | 17,226,176 | 16,918,800 | 17,742,160 | n64-tiles.md, error limit 4.0 |
| art: TDIR, TMET, TPAL (33 lookups), TABL | 53,904 | 55,888 | 55,184 | compressed where n64_pack does |
| art: opacity masks (MDIR, MBIT) | 1,795,456 | 1,666,112 | 1,817,872 | n64-masks.md |
| art: voxel table (B64M) | 4,416 | 4,448 | 4,416 | n64-models.md, 68 models |
| maps (cores, directory) | 1,890,224 | 2,219,136 | 2,252,112 | n64-map.md, LZ |
| sounds (SNDN, SFXB) | 7,415,952 | 7,874,688 | 7,459,040 | n64-snd.md 3.1, B64A 4-bit |
| music | 16,168,224 | 16,168,224 | 16,168,224 | n64-music.md, B64A 4-bit, 11,025 Hz mono |
| cutscenes, 320 x 200 | 2,342,096 | 3,981,616 | 1,584,080 | `tools/cook/n64_cuts.py` (proposed) |
| static lists **[EST]** | 6,029,592 | 7,698,129 | 7,811,556 | not baked; Blood's 66.9 bytes per wall |
| **total** | **55,024,232** | **58,685,233** | **56,992,932** | of 67,108,864 |
| free | 12,084,632 | 8,423,631 | 10,115,932 | |

Without the lists the carts hold 48,994,640, 50,987,104 and 49,181,376
bytes. Counting the lists by sectors instead of walls moves them by
-89,067, +460,148 and -64,575 bytes. Map sections carry no game records:
Shadow Warrior keeps its data in the map tables. Twin Dragon's texels are
smaller with the 12 SW maps than without them: the maps change which tiles
get a surface version and under which `pal`s each is judged.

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
