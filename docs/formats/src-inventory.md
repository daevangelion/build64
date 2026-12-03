# Source data inventory (the extract) and what is not explained

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec. Rules:
[../PROVENANCE.md](../PROVENANCE.md).

Tags per PROVENANCE section 6; `[data]` = proved by a dirty-side parser
(not distributed) that read every byte of the files named. The extract is
`$B64_WORK/data/blood/`: 51 files, 106,187,339 bytes.

## 1. Files of the extract

| file(s) | bytes | content | spec |
|---|---:|---|---|
| `BLOOD.RFF` | 9,570,681 | system resources, 678 entries | `src-rff.md` and the type specs below |
| `sounds.rff` | 28,552,775 | sound resources, 1,747 entries | `src-rff.md`, `src-sound.md` |
| `GUI.RFF` | 7,351 | GUI resources, 7 entries | this file |
| `tiles000.art` ... `tiles015.art` (16) | 26,013,791 (sum) | tiles 0-4095 | `src-art.md` |
| `TILES016.ART`, `TILES017.ART` | 24,574 + 10,647 | tiles 4096-4607 | `src-art.md` |
| `cryptic/tiles007.ART`, `cryptic/tiles015.ART` | 1,170,729 + 3,335,444 | Cryptic Passage replacements | `src-art.md` |
| `tables.dat` | 8,448 | sine/arctangent tables, fonts, brightness | `src-tables.md` |
| `surface.dat` | 4,096 | tile -> surface type | `src-tables.md` |
| `voxel.dat` | 8,192 | tile -> voxel id | `src-voxel.md` |
| `blood.ini` | 13,092 | episodes, maps | `src-ini.md` |
| `cryptic/CRYPTIC.INI` | 4,035 | Cryptic Passage episodes, maps | `src-ini.md` |
| `blood02.ogg` ... `blood09.ogg` (8) | 31,679,863 | CD tracks 2-9 | `src-sound.md` |
| `cryptic/CRYPTIC.ogv` | 2,922,915 | Cryptic Passage ending movie | `src-sound.md` |
| `cryptic/*.MAP` (14) | 2,860,706 | Cryptic Passage maps, loose | map spec; `src-rff.md` section 5 |

Sizes of ART files `[data]`: the 16 `tiles000.art`..`tiles015.art` sum to
26,013,791 bytes; with `TILES016.ART` and `TILES017.ART` the 18 main-directory
files sum to 26,049,012; the two Cryptic replacements sum to 4,506,173
(per-file sizes in `src-art.md` section 4).

Not present in the extract (and not needed as far as the specs can tell):
the Smacker cutscene videos and their WAVs named in blood.ini (`movie\cs1.smk`
... `cs6.smk`, `*822m.wav`), `SHADE.DAT`, per-map ART files, demo files, saved
games, the game executables, `PALETTE.DAT` and `LOOKUP.DAT` (their data is in
BLOOD.RFF, `src-palette.md`).

## 2. Resource types in the three RFFs `[data]`

Every directory entry of every file is listed here (678 + 1,747 + 7 = 2,432
entries).

### BLOOD.RFF (678 entries, 9,538,105 body bytes)

| type | n | bytes | ids | spec |
|---|---:|---:|---|---|
| TXT | 1 | 71 | -- | section 4 |
| PLU | 15 | 245,760 | 0-14 | `src-palette.md` |
| PAL | 5 | 3,840 | 0-4 | `src-palette.md` |
| FLU | 1 | 65,536 | -- | `src-palette.md` |
| TLU | 1 | 65,536 | -- | `src-palette.md` |
| DAT | 3 | 31,744 | -- (`GAMMA` 4,096, `COSINE` 2,048, `LENS` 25,600) | `src-palette.md`, `src-tables.md` |
| CLU | 3 | 768 | -- (`INVERSE`, `RFIRE`, `FONT`, 256 each) | `src-palette.md` |
| KVX | 64 | 772,631 | 0-63 | `src-voxel.md` |
| MAP | 55 | 7,530,775 | -- (names E1M1..E6M9, BB1-BB9, DM1-DM3) | map spec; section 3 here |
| SEQ | 396 | 42,848 | 0-13,579 | sequence spec; section 3 here |
| QAV | 134 | 778,596 | 0-518 | QAV spec; section 3 here |
| **all** | **678** | **9,538,105** | | |

### sounds.rff (1,747 entries, 28,468,830 body bytes + 57 unreferenced bytes)

| type | n | bytes | ids | spec |
|---|---:|---:|---|---|
| TXT | 1 | 71 | -- | section 4 |
| MID | 12 | 136,894 | 1-12 | `src-sound.md` |
| TMB | 1 | 3,328 | -- | `src-sound.md` |
| WAV | 2 | 561,871 | 300-301 | `src-sound.md` |
| RAW | 790 | 27,741,401 | -- | `src-sound.md` |
| SFX | 941 | 25,265 | 1-11,001 | `src-sound.md` |
| **all** | **1,747** | **28,468,830** | | |

### GUI.RFF (7 entries, 6,983 body bytes)

| type | n | bytes | spec |
|---|---:|---:|---|
| TXT | 1 | 71 | section 4 |
| QBM | 3 (`MOUSE1`, `UPARROW`, `DNARROW`) | 200 | section 4 |
| QFN | 2 (`FONT1`, `FONT2`) | 5,136 | section 4 |
| MNU | 1 (`MATT`) | 1,576 | section 4 |

Byte accounting `[data]`: BLOOD.RFF 9,570,681 = 32 (header) + 9,538,105
(bodies) + 32,544 (678 x 48 directory); sounds.rff 28,552,775 = 32 +
28,468,830 + 57 (two removed-SFX leftovers, `src-rff.md` section 7) +
83,856 (1,747 x 48); GUI.RFF 7,351 = 32 + 6,983 + 336. Nothing else is in
the files.

## 3. MAP, SEQ and QAV (not specified here)

Their formats belong to the map, sequence and QAV specs. Headline facts
needed to account for the bytes `[data]`:

* **MAP** (55 in BLOOD.RFF, 7,530,775 bytes, 15,449-365,383 each; 14 loose
  Cryptic Passage files, 2,860,706 bytes): every body begins `BLM\x1A` (after
  body decoding, `src-rff.md` section 2) followed by a u16 version: 0x0700
  for 54 of the 55 RFF maps and for all 14 loose files, 0x0603 for `BB9` (the
  one RFF map that no INI references). Loose map files are not encrypted.
* **SEQ**: all 396 begin `SEQ\x1A` + u16 version 0x0300; 16-952 bytes;
  entries have the ID, LOAD and CRYPT flags; 27 name pairs repeat with
  distinct ids (`src-rff.md` section 3).
* **QAV**: all 134 begin `QAV\x1A` + u16 version 0x0200; 240-236,676 bytes;
  126 entries have flags 0x19 (ID, LOCK, CRYPT), 8 have 0x11.

## 4. Types specified only here

### TXT

71 bytes in each of the three RFFs, byte-identical: a one-line copyright
notice (ASCII, ends CR LF). Unused by gameplay; the cook ignores it.

### QBM (GUI bitmap)

12-byte header + pixels + 1 trailing byte `[data]` (3 resources: 134, 33,
33 bytes):

| offset | size | field | values seen |
|---:|---:|---|---|
| 0 | 1 | type | 1 |
| 1 | 1 | transparent colour | 255 |
| 2 | 2 | width (u16) | 11, 5, 5 |
| 4 | 2 | height (u16) | 11, 4, 4 |
| 6 | 2 | bytes per row (u16) | = width |
| 8 | 2 | unknown | 0 (`MOUSE1`), 0x201F |
| 10 | 2 | unknown | 0, 0x0504 |
| 12 | bpl*h | pixels, **row-major**, one palette index per byte | |
| end | 1 | unknown trailing byte | 0x4A, 0x0A, 0x0A |

`[data]` Row-major confirmed by rendering `UPARROW` and `DNARROW` (the
arrows point up and down); index 255 transparent. Palette: the base
palette. Used only for the editor-style GUI cursor and scroll arrows
`[static]`.

### QFN (GUI bitmap font)

`[data]` Layout (`FONT1` 2,621 bytes, `FONT2` 2,515 bytes):

| offset | size | field |
|---:|---:|---|
| 0 | 4 | signature `46 4E 54 1A` ("FNT", 0x1A) |
| 4 | 2 | `00 01` (version 0x0100 as bytes 00 01) |
| 8 | 2 | u16 = number of pixel bytes after the glyph table (541, 435) = file size - 0x820 |
| 0x0F | 1 | baseline offset (6 in both) |
| 0x10-0x13 | 4 | `FF 01 08 08` (FONT1) / `FF 01 08 09` (FONT2); meaning unknown |
| 0x20 | 256 x 8 | glyph records, one per character code 0..255 |
| 0x820 | n | pixels |

Glyph record: u32 `offset` (byte offset into the pixel area), u8 `w`, u8
`h`, u8 `ox`, i8 `oy`. **Pixels are 1 bit each, column-major**: a glyph
is `w` columns of `ceil(h/8)` bytes; pixel (x, y) is bit `y mod 8` (least
significant bit = topmost row of the byte) of the byte at
`pixels[offset + x * ceil(h/8) + y div 8]`; a set bit is ink, a clear bit
is background. `[data]` Verified on both fonts: the glyph offsets are the
running sum of `w * ceil(h/8)` over the non-empty glyphs in character-code
order, and the sum equals the pixel-area size exactly (541 and 435 bytes);
glyphs `L` and `g` render correctly only with LSB = top. Widths up to 8,
heights up to 8 (FONT1) and 9 (FONT2). `ox` equals `w` in all 94 non-empty
glyphs of both fonts (it is the advance width; the space, code 32, is an empty
glyph with `ox` 3 in FONT1 and 2 in FONT2; every other empty record has `ox`
0), and `oy` ranges -6..1 (meaning inferred: the glyph's top row relative
to the baseline, L: -6, g: -4 with baseline 6). In each font 94 of the 256 glyph records have a non-zero size, all
among character codes 33-127. All other header bytes (0x00-0x1F) are zero.
`[static]` The QFN fonts belong to the legacy dialog GUI; no QFN resource is in
BLOOD.RFF, so the game's QFN-to-tile expansion (which would fill tiles from
4096) finds nothing and those tiles come from ART.

### MNU

`MATT` (1,576 bytes, flags 0x00, not encrypted): text in INI syntax
(`src-ini.md` section 2), CR LF line ends, with seven sections (`TEN`,
`DWANGO`, `RTIME`, `ENGAGE`, `HEAT`, `KALI`, `MPATH`), each with `Title` and
`Line1`..`Line8` keys: promotional text for online multiplayer services.
Not needed.

## 5. Headline numbers (for the sizing report)

| quantity | value |
|---|---:|
| RFF entries | 678 + 1,747 + 7 |
| ART tiles defined: Blood set / Cryptic set | 4,417 / 4,417 |
| tile pixels: Blood set / Cryptic set | 26,011,860 / 27,376,897 |
| ART files | 18 + 2 replacements |
| palettes (PAL) | 5 |
| shade tables (PLU) | 15 x 64 shades x 256 |
| translucency tables / fog tables / colour lookups / gamma rows | 1 / 1 / 3 / 16 |
| voxel models | 64 (58 mapped to tiles), 218,720 voxels at full resolution |
| SFX records / RAW samples / referenced RAWs | 941 / 790 / 787 |
| RAW bytes / seconds | 27,741,401 / about 1,761 s referenced + 13 s unreferenced |
| MIDI songs | 12 (136,894 bytes) |
| CD tracks | 8 (31,679,863 bytes, 1,946 s) |
| maps: RFF / Cryptic loose / INI references | 55 / 14 / 68 |
| episodes | 6 Blood + 2 Cryptic Passage |

## 6. What the specs leave unexplained (checked, not understood)

Listed so that no unknown is silent; none blocks the cook.

1. RFF header: the 16 reserved bytes (stale-address-like words, `src-rff.md`
   section 1.1). Directory entries: the 16 + 4 reserved bytes are zero, the
   entry time field is informational.
2. ART: the `numtiles` header word is junk. picanm bits 4-5 of the high
   half are ordinary offset/speed bits; there is no unexplained bit (view
   bits 28-30 and the registered flag bit 31 are documented in `src-art.md`).
   207 tiles carry a non-zero speed but no animation.
3. Palette: INVERSE and FONT colour lookups are present but unreferenced; FOG
   (FLU) is only used by a mode no game code enables; the in-game purpose of
   the INVULN1 palette (identical to BLOOD) is only a name.
4. KVX: cullinfo bits are explained by exterior exposure with a measured
   agreement of 99.99-100 % (3-4 slabs of 72,077 disagree per bit).
5. Sound: 14 SFX records with no sample, 3 samples with no SFX record, two
   removed-record leftovers in sounds.rff, 31 SFX loop starts (all resolved
   ones are inside their sample), `pitchRange` used only by a modern game
   extension, TMB timbre bank used only by the FM synthesiser.
6. QBM header words at offsets 8 and 10 and its trailing byte; QFN header
   bytes 0x10-0x13.
7. INI: keys `Authors` and `Lockmessage`, never read; episode 6's comment
   line names a different title than its `Title` key.
8. Maps: `BB9` is in BLOOD.RFF, not in blood.ini, with an older map version.
9. Tiles 4077, 4078, 4079 (scratch buffers) and 2342 (fire) are filled at
   run time (`src-art.md` section 7).
