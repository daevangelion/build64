# Sizing: the `map` pool

Status: M0 sizing report for the row `map` of `docs/architecture.md` 4.1
(448 KiB, an estimate) and input to its open issue O2. Owner: CookMap
(clean side). Every number is measured by the cook from the data extract:
69 maps (55 in `BLOOD.RFF`, 14 loose Cryptic Passage files), read by
`tools/cook/blood_map.py`, triangulated by `tools/cook/triangulate.py`.

The tables of sections 3 to 6 are generated. Do not edit them by hand:

    python3 -m tools.cook.mapsizing --update docs/formats/sizing-maps.md
    python3 -m tools.cook.mapsizing --check docs/formats/sizing-maps.md

`--check` regenerates them and compares every cell. Other models:
`python3 -m tools.cook.mapsizing --help` (each option changes one
assumption of section 2).

## 1. What the pool holds

Bytes are those of the tables at the loaded map's own counts `S` sectors,
`W` walls, `P` sprites in the file, `XS`/`XW`/`XP` extension records in the
file (`src-map-census.md`). Every table is one section, padded to a
multiple of 16 bytes (`architecture.md` 4.4).

| Part | Bytes before padding | Basis |
|---|---|---|
| sectors | 40 * S | Build layout (`specs/build-world.md`) |
| walls | 32 * W | Build layout |
| sprites | 44 * pool | Build layout; `pool` is assumption A1 |
| sprite lists | 2 * (S + 1) + 2 * 1025 + 8 * pool | `specs/build-sprites.md` section 1: a head per sector, a head per status number 0..1024, four `int16` links per sprite slot |
| bit arrays | 2 * ceil(S / 8) + ceil(W / 8) + ceil(pool / 8) | `specs/build-world.md`, Globals: the overhead-map bits of sectors, walls and sprites and the drawn-sector bits |
| xsector, xwall | size * XS, size * XW | `src-map.md` 9.5, 9.6; sizes are assumption A3 |
| xsprite | size * min(XP + growth, pool) | `src-map.md` 9.7; assumptions A2, A3 |
| triangulation | 2 * (S + 1) + 3 * index * T | `T` triangles (section 6); per sector the number of its first triangle, per triangle three wall numbers relative to the sector's first wall; `index` is 1 byte, 2 in a map that has a sector of more than 256 walls |
| neighbour lists | 2 * (S + 1) + 2 * N | per sector the distinct sectors behind its walls (`N` in all); assumption A4 |
| wall sectors | 2 * W | the sector that owns each wall; assumption A4 |

Not counted: anything the game keeps per sprite, wall or sector outside
these records (it belongs to the `game state` row), the map's static tile
list and the tiles themselves.

## 2. Assumptions

- **A1, sprite pool.** 4096 slots in every map: decision D14 of
  `architecture.md` (the pool size decides which index a created sprite
  gets). The head-room for sprites created during play is therefore
  4096 - P: between 2,896 and 4,032 slots. The file never holds more than
  1,200 sprites. Option `--sprite-pool N`; `--sprite-pool 0` sizes the pool
  as P + `--sprite-growth`.
- **A2, extension records of created sprites.** 512 xsprite records beyond
  the file's, in every map. This number is **not measured**: the file
  formats do not say which created sprites get an extension record. Option
  `--xsprite-growth N`. The oracle can replace it with the peak count per
  map. M6: the cook's default (`n64_map.XSPRITE_GROWTH`, and this tool's
  default) is now 576 from the measured in-tick peak of the 68 campaign
  sessions (cpbb03: 101 file records + 513); the tables below were made
  with 512 (each 64 more records add 3,584 B at the packed 56 B).
- **A3, extension record size.** Default: the record as a struct of
  ordinary integers, each field (padding excluded) in the smallest of 1, 2
  or 4 bytes that holds it, largest first: 108 bytes for an xsector, 36
  for an xwall, 88 for an xsprite. Option `--xlayout packed` keeps the
  file's bit layout: 60, 24 and 56 bytes.
- **A4, adjacency.** Both tables are counted in the default model. Both
  can be derived from the wall table: the sectors' wall ranges are
  consecutive and ordered (`src-map.md` section 12), so the sector of a
  wall is a binary search over at most 986 `wallptr` values, and a
  sector's neighbours are the `nextsector` values of its own walls (8
  walls on average, 278 at most). Options `--no-neighbours`,
  `--no-wall-sector`.
- **A5, triangulation.** Stored for every sector. Option `--fans` leaves
  out the triangles of every one-loop sector that a fan from one of its
  walls covers and stores that wall instead (4 bytes per sector, no
  index).

## 3. Every map, default model

Columns are bytes. "extension" is xsector + xwall + xsprite; "adjacency"
is neighbour lists + wall sectors; "proposed KiB" is the total under
scenario C of section 5.

| map | sectors + walls | sprites | lists + bits | extension | triangles | triangulation | adjacency | total | KiB | KiB over 448 | proposed KiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| E1M1 | 54144 | 180224 | 35920 | 97440 | 1207 | 3952 | 4048 | 375728 | 366.9 | -81.1 | 327.6 |
| E1M2 | 91536 | 180224 | 36400 | 114144 | 1910 | 6384 | 7072 | 435760 | 425.5 | -22.5 | 376.8 |
| E1M3 | 88336 | 180224 | 36416 | 150224 | 1666 | 5680 | 7248 | 468128 | 457.2 | 9.2 | 394.7 |
| E1M4 | 132752 | 180224 | 36736 | 138608 | 2997 | 9792 | 10128 | 508240 | 496.3 | 48.3 | 435.7 |
| E1M5 | 133232 | 180224 | 36800 | 126128 | 2896 | 9552 | 10320 | 496256 | 484.6 | 36.6 | 427.4 |
| E1M6 | 184816 | 180224 | 37200 | 157920 | 4131 | 13456 | 13888 | 587504 | 573.7 | 125.7 | 501.6 |
| E1M7 | 24144 | 180224 | 35584 | 67776 | 604 | 1936 | 1760 | 311424 | 304.1 | -143.9 | 278.0 |
| E1M8 | 96592 | 180224 | 36672 | 146992 | 1614 | 5728 | 7744 | 473952 | 462.8 | 14.8 | 400.3 |
| E2M1 | 83024 | 180224 | 36208 | 94960 | 1849 | 6064 | 6416 | 406896 | 397.4 | -50.6 | 356.4 |
| E2M2 | 84144 | 180224 | 36320 | 90672 | 1786 | 5952 | 6544 | 403856 | 394.4 | -53.6 | 355.0 |
| E2M3 | 103456 | 180224 | 36480 | 88288 | 2197 | 7280 | 8368 | 424096 | 414.2 | -33.8 | 373.9 |
| E2M4 | 205920 | 180224 | 37504 | 144080 | 4418 | 14544 | 16160 | 598432 | 584.4 | 136.4 | 515.1 |
| E2M5 | 248992 | 180224 | 38016 | 148112 | 5248 | 17328 | 19280 | 651952 | 636.7 | 188.7 | 563.7 |
| E2M6 | 72528 | 180224 | 36144 | 85280 | 1525 | 5056 | 5520 | 384752 | 375.7 | -72.3 | 339.1 |
| E2M7 | 145680 | 180224 | 36896 | 121312 | 3127 | 10304 | 11552 | 505968 | 494.1 | 46.1 | 438.2 |
| E2M8 | 24896 | 180224 | 35600 | 59280 | 598 | 1936 | 1824 | 303760 | 296.6 | -151.4 | 273.7 |
| E2M9 | 58736 | 180224 | 35952 | 100640 | 1360 | 4416 | 4464 | 384432 | 375.4 | -72.6 | 334.4 |
| E3M1 | 94672 | 180224 | 36528 | 123920 | 1717 | 5920 | 7568 | 448832 | 438.3 | -9.7 | 385.8 |
| E3M2 | 159392 | 180224 | 37184 | 129296 | 3256 | 10912 | 12768 | 529776 | 517.4 | 69.4 | 457.4 |
| E3M4 | 123248 | 180224 | 36768 | 116272 | 2534 | 8496 | 9760 | 474768 | 463.6 | 15.6 | 411.4 |
| E3M5 | 99664 | 180224 | 36464 | 99632 | 2022 | 6768 | 7648 | 430400 | 420.3 | -27.7 | 375.8 |
| E3M7 | 38896 | 180224 | 35840 | 67728 | 786 | 2656 | 2960 | 328304 | 320.6 | -127.4 | 293.2 |
| E3M3 | 83632 | 180224 | 36352 | 106432 | 1612 | 5472 | 6864 | 418976 | 409.2 | -38.8 | 362.7 |
| E3M6 | 153968 | 180224 | 37104 | 143440 | 3068 | 10288 | 12224 | 537248 | 524.7 | 76.7 | 459.9 |
| E3M8 | 162848 | 180224 | 37312 | 105584 | 3126 | 10656 | 13600 | 510224 | 498.3 | 50.3 | 445.7 |
| E4M1 | 64832 | 180224 | 36064 | 96720 | 1347 | 4480 | 5088 | 387408 | 378.3 | -69.7 | 337.8 |
| E4M2 | 78112 | 180224 | 36304 | 81520 | 1534 | 5200 | 6080 | 387440 | 378.4 | -69.6 | 342.6 |
| E4M3 | 131968 | 180224 | 36864 | 96352 | 2755 | 9216 | 10704 | 465328 | 454.4 | 6.4 | 408.4 |
| E4M5 | 76448 | 180224 | 36192 | 79200 | 1629 | 5408 | 6032 | 383504 | 374.5 | -73.5 | 340.1 |
| E4M6 | 149760 | 180224 | 37056 | 120336 | 3032 | 10144 | 12064 | 509584 | 497.6 | 49.6 | 441.3 |
| E4M8 | 30336 | 180224 | 35664 | 57936 | 712 | 2320 | 2288 | 308768 | 301.5 | -146.5 | 278.5 |
| E4M7 | 49184 | 180224 | 35888 | 70624 | 1113 | 3648 | 3712 | 343280 | 335.2 | -112.8 | 305.9 |
| E4M9 | 58944 | 180224 | 36080 | 85936 | 1161 | 3952 | 4624 | 369760 | 361.1 | -86.9 | 325.5 |
| E4M4 | 98192 | 180224 | 36320 | 95680 | 2396 | 7728 | 7280 | 425424 | 415.5 | -32.5 | 373.5 |
| BB2 | 52384 | 180224 | 35968 | 67104 | 1042 | 3504 | 4208 | 343392 | 335.3 | -112.7 | 306.9 |
| BB3 | 14336 | 180224 | 35552 | 50656 | 308 | 1040 | 1104 | 282912 | 276.3 | -171.7 | 257.2 |
| BB4 | 23680 | 180224 | 35616 | 62016 | 517 | 1696 | 1824 | 305056 | 297.9 | -150.1 | 273.8 |
| BB1 | 51808 | 180224 | 35936 | 75280 | 1094 | 3632 | 4032 | 350912 | 342.7 | -105.3 | 311.3 |
| BB5 | 42976 | 180224 | 35792 | 54800 | 963 | 3152 | 3216 | 320160 | 312.7 | -135.3 | 290.0 |
| BB6 | 57584 | 180224 | 35968 | 101856 | 1244 | 4096 | 4304 | 384032 | 375.0 | -73.0 | 333.9 |
| BB7 | 16752 | 180224 | 35536 | 54448 | 389 | 1264 | 1296 | 289520 | 282.7 | -165.3 | 262.0 |
| BB8 | 23936 | 180224 | 35648 | 61584 | 494 | 1664 | 1920 | 304976 | 297.8 | -150.2 | 273.8 |
| BB9 | 20592 | 180224 | 35616 | 58496 | 410 | 1392 | 1712 | 298032 | 291.0 | -157.0 | 268.3 |
| E6M1 | 32928 | 180224 | 35744 | 95648 | 651 | 2224 | 2672 | 349440 | 341.2 | -106.8 | 304.0 |
| E6M3 | 63104 | 180224 | 36128 | 97488 | 1189 | 4064 | 5152 | 386160 | 377.1 | -70.9 | 336.6 |
| E6M8 | 21904 | 180224 | 35632 | 66352 | 420 | 1440 | 1888 | 307440 | 300.2 | -147.8 | 274.6 |
| E6M2 | 72384 | 180224 | 36240 | 78640 | 1455 | 4912 | 5776 | 378176 | 369.3 | -78.7 | 335.6 |
| E6M4 | 105968 | 180224 | 36560 | 141504 | 2113 | 7104 | 8320 | 479680 | 468.4 | 20.4 | 408.0 |
| E6M9 | 42544 | 180224 | 35872 | 85680 | 814 | 2768 | 3584 | 350672 | 342.5 | -105.5 | 307.8 |
| E6M5 | 95360 | 180224 | 36448 | 93936 | 1913 | 6432 | 7824 | 420224 | 410.4 | -37.6 | 368.3 |
| E6M6 | 129920 | 180224 | 36656 | 92976 | 2871 | 9376 | 10288 | 459440 | 448.7 | 0.7 | 405.0 |
| E6M7 | 136576 | 180224 | 36896 | 115056 | 2723 | 9136 | 10832 | 488720 | 477.3 | 29.3 | 424.3 |
| DM1 | 87168 | 180224 | 36336 | 96240 | 1859 | 6176 | 7008 | 413152 | 403.5 | -44.5 | 361.3 |
| DM2 | 14208 | 180224 | 35536 | 53184 | 288 | 976 | 1200 | 285328 | 278.6 | -169.4 | 258.6 |
| DM3 | 6144 | 180224 | 35456 | 53232 | 129 | 448 | 496 | 276000 | 269.5 | -178.5 | 250.1 |
| CP01 | 228832 | 180224 | 37584 | 134336 | 5224 | 16960 | 17392 | 615328 | 600.9 | 152.9 | 534.2 |
| CP02 | 210416 | 180224 | 37776 | 125152 | 4183 | 14096 | 17632 | 585296 | 571.6 | 123.6 | 507.0 |
| CP03 | 151472 | 180224 | 36944 | 88640 | 3321 | 10912 | 12128 | 480320 | 469.1 | 21.1 | 423.5 |
| CP04 | 176384 | 180224 | 37472 | 115744 | 3418 | 11600 | 14528 | 535952 | 523.4 | 75.4 | 465.6 |
| CP05 | 164416 | 180224 | 37056 | 104320 | 3593 | 11792 | 13072 | 510880 | 498.9 | 50.9 | 447.7 |
| CP06 | 162288 | 180224 | 37280 | 112832 | 3126 | 10624 | 13472 | 516720 | 504.6 | 56.6 | 449.4 |
| CP07 | 131808 | 180224 | 36800 | 93968 | 2941 | 9712 | 10240 | 462752 | 451.9 | 3.9 | 406.8 |
| CP08 | 157648 | 180224 | 37136 | 119152 | 3237 | 10800 | 12864 | 517824 | 505.7 | 57.7 | 447.1 |
| CP09 | 295504 | 180224 | 38592 | 137952 | 6197 | 20576 | 24048 | 696896 | 680.6 | 232.6 | 605.8 |
| CPBB01 | 79104 | 180224 | 36384 | 58960 | 1383 | 4848 | 6832 | 366352 | 357.8 | -90.2 | 329.6 |
| CPBB02 | 89504 | 180224 | 36384 | 71232 | 1874 | 6272 | 6992 | 390608 | 381.5 | -66.5 | 348.8 |
| CPBB03 | 48864 | 180224 | 35904 | 59696 | 1028 | 3408 | 3776 | 331872 | 324.1 | -123.9 | 298.8 |
| CPBB04 | 102064 | 180224 | 36512 | 71392 | 2056 | 6896 | 8448 | 405536 | 396.0 | -52.0 | 361.8 |
| CPSL | 78832 | 180224 | 36080 | 70448 | 2015 | 12480 | 5856 | 383920 | 374.9 | -73.1 | 343.5 |

## 4. The eight largest, by part

| worst map | sectors | walls | sprites | sprite lists | bit arrays | xsector | xwall | xsprite | triangulation | neighbour lists | wall sectors | total | total KiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| CP09 | 39440 | 256064 | 180224 | 36816 | 1776 | 29808 | 1664 | 106480 | 20576 | 8032 | 16016 | 696896 | 680.6 |
| E2M5 | 31520 | 217472 | 180224 | 36416 | 1600 | 21072 | 3216 | 123824 | 17328 | 5680 | 13600 | 651952 | 636.7 |
| CP01 | 25568 | 203264 | 180224 | 36112 | 1472 | 26144 | 2848 | 105344 | 16960 | 4688 | 12704 | 615328 | 600.9 |
| E2M4 | 25280 | 180640 | 180224 | 36112 | 1392 | 29920 | 1520 | 112640 | 14544 | 4864 | 11296 | 598432 | 584.4 |
| E1M6 | 21040 | 163776 | 180224 | 35888 | 1312 | 31872 | 1088 | 124960 | 13456 | 3648 | 10240 | 587504 | 573.7 |
| CP02 | 30608 | 179808 | 180224 | 36368 | 1408 | 37584 | 1408 | 86160 | 14096 | 6384 | 11248 | 585296 | 571.6 |
| E3M6 | 21328 | 132640 | 180224 | 35904 | 1200 | 29600 | 15456 | 98384 | 10288 | 3920 | 8304 | 537248 | 524.7 |
| CP04 | 26848 | 149536 | 180224 | 36176 | 1296 | 33056 | 1984 | 80704 | 11600 | 5168 | 9360 | 535952 | 523.4 |

## 5. Scenarios

Each row changes the model as its name says and gives the two largest
maps, the number of maps (of 69) above 448 KiB and the smallest map.

| scenario | worst map | bytes | KiB | second | second KiB | maps over 448 KiB | smallest map KiB |
|---|---:|---:|---:|---:|---:|---:|---:|
| A: the default model | CP09 | 696896 | 680.6 | E2M5 | 636.7 | 26 | 269.5 |
| B: A with extension records in the file's bit layout | CP09 | 644368 | 629.3 | E2M5 | 582.5 | 15 | 250.6 |
| C: B without the two adjacency tables (proposed) | CP09 | 620320 | 605.8 | E2M5 | 563.7 | 10 | 250.1 |
| D: C with implicit fans | CP09 | 616016 | 601.6 | E2M5 | 558.4 | 9 | 249.9 |
| E: C with no extension records for created sprites | CP09 | 591648 | 577.8 | E2M5 | 535.7 | 6 | 222.1 |
| F: C with extension records for 1024 created sprites | CP09 | 648992 | 633.8 | E2M5 | 591.7 | 19 | 278.1 |
| G: C with a sprite pool of 2048 | CP09 | 513568 | 501.5 | E2M5 | 459.4 | 2 | 145.9 |
| H: C with a sprite pool of the file's sprites + 1024 | CP09 | 522752 | 510.5 | E2M5 | 467.8 | 2 | 98.3 |
| I: C with a sprite pool of the file's sprites + 512 | CP09 | 496064 | 484.4 | E2M5 | 441.7 | 1 | 72.3 |

## 6. Triangulation

One triangulation per sector serves its floor and its ceiling.

| quantity | value |
|---|---:|
| sectors | 22348 |
| triangles | 139415 |
| sectors without a triangle | 22 |
| most triangles in one sector | 322 |
| most triangles in one map | 6197 (CP09) |
| one-loop sectors that a fan covers | 17770 |
| triangles in those sectors | 56989 |
| maps with a sector of more than 256 walls | 1 |
| bytes, all maps, plain | 470096 |
| bytes, all maps, implicit fans | 342592 |

From `python3 -m tools.cook.triangulate` (all 69 maps):

- Triangles per sector: median 2, mean 6.24, 90th percentile 14, 99th
  percentile 49, largest 322 (a sector of 278 walls in 24 loops). 11,267
  sectors are two triangles, 613 are one.
- 22,344 sectors are covered exactly: every triangle lies inside the
  sector, no two overlap, and their areas sum to the area of the sector's
  interior (integer arithmetic, checked by code independent of the
  triangulator). No vertex is added anywhere.
- 22 sectors have no interior (no triangle). One sector is wound backwards
  and is covered like any other.
- 4 sectors have two walls that cross between wall points, so an exact
  cover would need a new vertex there. They get an approximate cover from
  their wall points and a flag. Two are slivers under one map unit wide
  (cover off by 239 and 694 square units of 9.5 and 1.0 million); the other
  two are one shape used in two maps, with no sprite in it and no wall of
  another sector leading to it.
- Size matters to the renderer more than count: 10,357 triangles are wider
  than 4,096 map units, 2,445 wider than 8,192, 635 wider than 16,384, 170
  wider than 32,768; the largest spans 109,056.
- When a sector moves: the triangles are numbers of the sector's own
  walls, so they stay valid under any motion that moves all of its wall
  points together and keeps orientation (translation, rotation). 34
  triangles in 17 sectors are less than 2 units high and can turn over
  when rotated points are rounded. A triangulation is still valid exactly
  when every triangle keeps a positive area and the areas still sum to
  the outline's; that test is cheap enough for a test build.
- Sectors whose shape can change, as far as the files tell (walls flagged
  as carried by their sector's motion, `src-map.md` 8.4): in 482 sectors
  some wall points are carried and others are not, in 42 all are carried
  but not by one sector in one direction, in 19 all are carried together.
  The 524 sectors of the first two kinds hold 5,070 triangles (3.6 % of
  all), 10 walls at the median and 100 at most; they need a triangulation
  made or checked while they move. 551 further sectors own marker sprites
  (`src-map.md` 9.3) and have no carried wall point; whether they move as
  a whole, and so reshape the 514 unflagged sectors that touch them, is
  game logic that the files do not state.

## 7. Conclusions

1. **448 KiB cannot hold the largest maps under any model that keeps
   D14.** The largest map needs 288.6 KiB for its sectors and walls alone
   (39,440 + 256,064 bytes); the 4096-slot sprite table with its list
   links, status heads and bits adds 210.5 KiB (215,568 bytes) in every
   map. With the sector heads and the sector and wall bits that is
   502.3 KiB before any extension record or render aid. Under the default
   model 26 of 69 maps exceed the row and the largest takes 680.6 KiB.
2. **Two compactions are justified by the numbers.**
   - Keep extension records in the file's bit layout (60, 24, 56 bytes)
     instead of unpacked structs (108, 36, 88): 51.3 KiB less in the
     largest map (scenario A to B), 54.2 KiB less in the second.
   - Drop both adjacency tables and derive them (A4): 23.5 KiB less in the
     largest map (scenario B to C).
3. **Not justified for memory:** implicit fans save 4.2 KiB in the largest
   map (scenario C to D). They do save 124.5 KiB of cart over all maps
   (470,096 to 342,592 bytes of triangulation), which is 2 % of the 6 MiB
   map budget; decide it with the native map format, not here.
4. **Proposed row: 624 KiB**, for scenario C (D14's pool, bit-packed
   extension records, 512 created xsprites, plain triangulation, no
   adjacency tables): the largest map takes 605.8 KiB and the largest of
   `BLOOD.RFF` 563.7 KiB. 624 leaves 18.2 KiB, room for 333 more xsprite
   records. It takes 176 KiB from the reserve of 486 KiB, leaving 310.
5. **The remaining lever is the sprite pool, and it is D14's to pull.**
   Each 512 slots cost 26.1 KiB (records, links, bits). A pool of 2048
   would bring the largest map to 501.5 KiB (scenario G) and the row to
   512 KiB; a pool of the file's sprites + 1024 gives 510.5 KiB (scenario
   H). Both change which indices created sprites get.
6. **A2 is the unmeasured number.** Each 256 xsprite records cost 14.0 KiB
   packed (22.0 unpacked). With none for created sprites the largest map
   takes 577.8 KiB (scenario E), with 1024 it takes 633.8 KiB (scenario
   F); if every one of the 4096 slots had a record it would take
   763.6 KiB. The oracle can report the peak number of live sprites and
   of xsprite records over recorded input on the largest maps; the row
   follows from scenario C with that number in place of 512.
7. The Cryptic Passage maps set the worst case (the largest map and four
   of the eight largest); without them scenario C needs 563.7 KiB.
