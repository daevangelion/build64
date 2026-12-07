# Native format: game resources

Status: version 1 (M1Link, 2026-11-18). Writer `tools/cook/n64_game.py`
(through `n64_pack.py --game`); reader `engine/res/resources.c`
(`eng_res` of `include/b64/eng.h`). Rules: `docs/architecture.md` 4.1
(`game resources` row) and 4.4.

## 1. What and when

The read-only source resources the game reads, one pack section per type.
The engine reads every present resident section once at boot, before
`game_init`, by one DMA chain each into the `gameres` row, and keeps them
resident; nothing is reloaded per map. Of a non-resident section (QAV) it
keeps only the header and directory there and reads byte ranges of a body
from the cart on request (`eng_res_read`, through a 1,024-byte bounce
buffer of the same row, during play as well). A missing section means the
game gets nothing for every id of that type.

| Id | Type (`ENG_RES_*`) | Entries | Source |
|---:|---|---|---|
| 32 | 0 `SEQ` | every SEQ resource of BLOOD.RFF, by resource id | the file's bytes as stored (`docs/formats/src-seq.md`) |
| 33 | 1 `QAVSIM` | QAV resources with id 0..124 (the weapon animations) and 518 (the choking hand): the game's list | the 36-byte header, then bytes 0..11 of each 204-byte frame (`docs/formats/src-qav.md`), little endian as stored |
| 34 | 2 `COSINE` | id 0 | BLOOD.RFF DAT `COSINE`, 2,048 bytes (`docs/formats/src-tables.md` 4) |
| 35 | 3 `SURFACE` | id 0 | `surface.dat`, 4,096 bytes (`docs/formats/src-tables.md` 3) |
| 36 | 4 `QAV` (not resident) | the QAVSIM ids | the whole files as stored (`docs/formats/src-qav.md`), for the weapon layer's drawing part |
| 37 | 5 `INI` | id 0 `blood.ini`, id 1 `cryptic/CRYPTIC.INI` (when present) | the text as stored (`docs/formats/src-ini.md`), for the game's level table |
| 40 | 8 `PALETTE` | id 0 | Shadow Warrior: `PALETTE.DAT`'s first 768 bytes as stored, the base palette in 6-bit R, G, B per index (`docs/specs/sw-sim.md` 4.1, 4.3) |
| 41 | 9 `PLOCK` | id 0 | Shadow Warrior: the parental lock of `SWPLOCK.TXT` (`docs/specs/sw-cook.md` 8), cooked: u16 pairs (tile, replacement), **big endian**, ascending tile; 296 pairs, 257 of them replacement 6145 (not drawn) |
| 42 | 10 `EDITION` | id 0 | Shadow Warrior: the cart's edition, u32 **big endian**: 0 Shadow Warrior, 1 Twin Dragon, 2 Wanton Destruction, 3 Shadow Warrior shareware (`eng_edition`, `sw-sim.md` 4.1) |
| 43 | 11 `CON` | id 0 | Duke Nukem 3D: the compiled CON scripts, the image the game's host tool writes (`docs/specs/duke-cook.md` 4: script words, per-tile actor entries, the compiler's tables, a versioned header), words **big endian**; stored unchanged by the cook, compressed in the pack, resident and read-only. Header (big endian, `make duke-con`, GameDuke 2026-12-06): `DCON`, u32 version 2 (the trimmed image; version 1 is refused), the SHA-256 of `GAME.CON`, `DEFS.CON`, `USER.CON` (32 bytes each), u32 image bytes; the game's own parts from byte 108. The cook (`tools/cook/duke/cart.py`) refuses an image whose magic, version, size or hashes differ from the GRP's files |

Ids 5..8 belong to sound; 32..47 are reserved for game resource types
(38 and 39, the UI and cutscene sections, are not B64G: types 6 and 7 are
unused). The bodies of types 0..5 and 8 are source bytes as stored; 9 and
10 are cooked, in the cart's byte order; 11 is the game tool's image, in
the cart's byte order.

## 2. Section

Big endian words; the bodies are the source bytes unchanged (the game
decodes them).

Header, 16 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64G` |
| 4 | u32 | version = 1 |
| 8 | u32 | type (0..3, as the table above; equals section id - 32) |
| 12 | u32 | entry count N (at least 1) |

Then N entries of 12 bytes, ids strictly increasing: i32 resource id, u32
offset of the body from the section start, u32 body bytes (at least 1).
Bodies follow the entries in id order, each starting at a multiple of 4 and
padded with zeros to a multiple of 4; the first starts at `16 + 12 * N`
rounded up to 4, each next one directly after the previous padded body, and
the last padded body ends at the section's end. The reader checks every
one of these rules at boot and fails naming the section; a lookup is one
binary search over the entries, used in place.

## 3. Sizes (Blood 1.21 data)

Measured by the E1M1 trace scene (`res:` log line, `gameres` pool row):

| Section | Entries | Section bytes | Row bytes (padded to 16) |
|---|---:|---:|---:|
| SEQ | 396 | 47,616 | 47,616 |
| QAVSIM | 125 | 20,008 | 20,016 |
| COSINE | 1 | 2,076 | 2,080 |
| SURFACE | 1 | 4,124 | 4,128 |
| QAV (cart) | 125 | 243,880 | 1,520 directory + 1,024 bounce buffer |
| INI | 2 | | 17,168 |
| **total** | | | **93,552** of the row's 114,688 |

M6 adds QAV 518 (the choking hand) to the QAVSIM ids: cooked QAVSIM 126
entries, 20,476 B (row 20,480), QAV 126 entries, 251,068 B (directory
1,536 B): the row total becomes 94,032 B (computed from the cooked
sections; not yet measured on the cart).
