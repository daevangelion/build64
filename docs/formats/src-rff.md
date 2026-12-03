# Source format: RFF resource archive (BLOOD.RFF, SOUNDS.RFF, GUI.RFF)

Status: revision 1 (FmtArchive, 2026-11-18). Side: dirty spec, read by the
clean cook (`tools/cook/src_rff`). Rules: [../PROVENANCE.md](../PROVENANCE.md).

Everything below is little-endian. "Byte" means 8 bits. Offsets are from the
start of the file unless stated. Tags follow PROVENANCE section 6; `[data]`
claims were proved by a dirty-side parser that decodes every byte of the
three files (the parser is not distributed). Extract used: the three files
in `$B64_WORK/data/blood/` with sizes

| file | bytes | entries |
|---|---:|---:|
| BLOOD.RFF | 9,570,681 | 678 |
| sounds.rff | 28,552,775 | 1,747 |
| GUI.RFF | 7,351 | 7 |

File names on disk may be in any case (`sounds.rff`, `BLOOD.RFF`,
`GUI.RFF` in the extract); readers must open them case-insensitively.

## 1. Layout of a file

```
0x00        header, 32 bytes
0x20        resource bodies, back to back
dir_offset  directory: count entries of 48 bytes, last byte of the file
```

`[data]` In all three files `dir_offset + 48 * count == file size` (the
directory is the tail of the file) and every entry's `offset + size` lies
inside `[32, dir_offset]`. In BLOOD.RFF and GUI.RFF the bodies tile the
region `[32, dir_offset)` exactly, with no gap and no overlap, in directory
order (entry offsets ascend). In sounds.rff the bodies also never overlap,
but the directory is not in offset order and 57 bytes of the body region
are not covered by any entry (section 7).

### 1.1 Header (32 bytes)

| offset | size | field | value in the extract |
|---:|---:|---|---|
| 0 | 4 | signature | bytes `52 46 46 1A` ("RFF", 0x1A) in all three files |
| 4 | 2 | version (u16) | `0x0301` in all three files |
| 6 | 2 | pad (u16) | 0 |
| 8 | 4 | dir_offset (u32) | BLOOD 9,538,137; sounds 28,468,919; GUI 7,015 |
| 12 | 4 | count (u32) | 678; 1,747; 7 |
| 16 | 16 | reserved | not zero, see below; readers ignore it |

`[data]` The reserved 16 bytes hold four u32 words. Words 0-2 look like stale
memory addresses (BLOOD `94A54F83 D82B4F83 FB854F83`, sounds
`94950983 D81B0983 FD750983`, GUI `94950983 D81B0983 C9750983`, all with
high byte `0x83`) and word 3 is 1 in BLOOD and sounds and 0x20 in GUI. They
are not used by anything in this project; do not validate them.

`[static]` The version's high byte selects the directory encoding: major
version 2 (`0x02xx`) = directory stored in the clear, major version 3
(`0x03xx`) = directory encrypted (section 2). Any other major version is an
error. The low byte (`1` here) takes part in the directory key. Only
`0x0301` occurs in the extract, so the clear-directory branch is `[static]`
and untested.

## 2. Encryption

One stream cipher, used for the directory and for resource bodies.

For a byte string `b[0..n)` and a 16-bit start key `K0`:

    out[i] = b[i] XOR ( ((K0 + i) mod 65536) >> 1 ) & 0xFF

The cipher is its own inverse. The key is a 16-bit counter that wraps at
65,536 (it does wrap inside the sounds.rff directory, whose 83,856 bytes
exceed 65,536 - the wrapped decode is what the data requires).

* **Directory** (version major 3): the 48 * count bytes at `dir_offset` are
  decoded with `K0 = (dir_offset * (1 + (version & 0xFF))) mod 65536`.
  For version `0x0301` that is `(2 * dir_offset) mod 65536`.
  `[data]` With this key all 678 + 1,747 + 7 entries of the three files
  decode to printable 3-byte types and 8-byte names, in-range offsets and
  sizes, and the layout of section 3.
* **Resource body**, only for entries whose flags have bit 0x10 (CRYPT):
  the first `min(size, 256)` bytes are decoded with `K0 = 0`; the rest of
  the body is stored in the clear. `[data]` Test vector: raw MAP body starts
  `42 4C 4C 1B`; decoded it is `42 4C 4D 1A` ("BLM", 0x1A) - the key stream
  for the first four bytes is 0, 0, 1, 1. Decoding yields the expected
  magic of every SEQ (`SEQ\x1A`), QAV (`QAV\x1A`), MAP (`BLM\x1A`),
  QFN (`FNT\x1A`) and WAV (`RIFF`) body in the extract (396 + 134 + 55 + 2
  + 2 entries, all matching), so the rule is complete: no body is
  encrypted beyond its first 256 bytes.

## 3. Directory entry (48 bytes, after decoding)

| offset | size | field | notes |
|---:|---:|---|---|
| 0 | 16 | reserved | all zero in every entry of the three files `[data]` |
| 16 | 4 | offset (u32) | absolute file offset of the body |
| 20 | 4 | size (u32) | body length in bytes; stored, not packed |
| 24 | 4 | reserved | zero in every entry `[data]` |
| 28 | 4 | time (u32) | Unix time in seconds (UTC) of the source file; informational |
| 32 | 1 | flags | section 4 |
| 33 | 3 | type | ASCII, upper case, NUL padded (`MAP`, `QAV`, `PLU`, ...) |
| 36 | 8 | name | ASCII, upper case, NUL padded, **not** NUL terminated when 8 long |
| 44 | 4 | id (i32) | meaningful only when flags bit 0x01 is set |

`[data]` `time` ranges 1995-09-09 to 1997-10-06 (BLOOD), 1995-11-11 to
1998-07-15 (sounds), 1995-09-24 to 1998-07-15 (GUI). It is not needed.

`[data]` Names: 144 of the 678 BLOOD names and 641 of the 1,747 sounds names
are exactly 8 characters (no terminator); lengths run 2-8 (BLOOD), 1-8
(sounds), 4-8 (GUI). Every type is exactly 3 characters (11 types in
BLOOD, 6 in sounds, 4 in GUI). All types and all names in the three files
contain no lower-case letters; a few sounds names contain `~` (for example
`BEASTD~1`, eleven RAW names in all). A reader should compare names
case-insensitively and may upper-case game requests.

`[data]` Within one file, (type, id) is unique over entries that have the ID
flag. (type, name) is **not** unique: BLOOD.RFF has 27 repeated pairs (all
`SEQ`, 56 entries; each repeated pair has identical bodies and different
ids), sounds.rff has 10 repeated pairs (all `SFX`, 21 entries; only one pair
has identical bodies, the rest are different effects that share a display
name). For types that are looked up by id (SEQ, QAV, KVX, SFX, MID, WAV,
PLU, PAL) key on (type, id). `[static]` When a lookup by name meets repeated
pairs the original game keeps the entry that appears **last** in the
directory; the cook should key SFX and SEQ by id and fail loudly on a name
lookup that is ambiguous.

## 4. Flags

| bit | name | meaning |
|---:|---|---|
| 0x01 | ID | `id` is valid; the entry can be found by (type, id) |
| 0x02 | EXTERNAL | runtime only; never set in a file `[data]` |
| 0x04 | LOAD | the original loader reads it at start-up (preload hint) |
| 0x08 | LOCK | the original loader pins it in memory (preload hint) |
| 0x10 | CRYPT | first 256 bytes encrypted (section 2) |
| 0x20 | BUFFER | runtime only; never set in a file `[data]` |

`[data]` Flag byte values by type (value: entries):

| file | type | flags |
|---|---|---|
| BLOOD | TXT | 0x01: 1 |
| BLOOD | PLU, PAL | 0x19 (ID, LOCK, CRYPT): 15, 5 |
| BLOOD | FLU, TLU, DAT, CLU | 0x18 (LOCK, CRYPT): 1, 1, 3, 3 |
| BLOOD | KVX | 0x11 (ID, CRYPT): 64 |
| BLOOD | MAP | 0x10 (CRYPT): 55 |
| BLOOD | SEQ | 0x15 (ID, LOAD, CRYPT): 396 |
| BLOOD | QAV | 0x19: 126; 0x11: 8 |
| sounds | TXT, MID, SFX | 0x01 |
| sounds | RAW, TMB | 0x10 |
| sounds | WAV | 0x11 |
| GUI | TXT | 0x01 |
| GUI | MNU | 0x00 |
| GUI | QBM, QFN | 0x14 (LOAD, CRYPT) |

`[data]` Entries without the ID flag have `id == 0` in all three files; so
a (type, name) lookup is the only way to reach them. Ids with the flag
range 0-13,579 (BLOOD: SEQ up to 13,579, QAV up to 518, KVX 0-63, PLU 0-14,
PAL 0-4) and 1-11,001 (sounds: SFX; MID 1-12; WAV 300-301).

The LOAD and LOCK bits only steer memory residency in the original; the
cook ignores them.

## 5. Name and id lookups the game performs

`[static]` The game resolves resources three ways. A cook that wants to
reproduce every game lookup indexes each file twice:

1. by (type, name): used for MAP (level name from the INI, e.g. `E1M1`),
   PLU/PAL/FLU/TLU/CLU/DAT (fixed names, e.g. `NORMAL`, `BLOOD`, `FOG`,
   `TRANS`, `GAMMA`, `COSINE`, `LENS`, `RFIRE`), RAW (the name stored in an
   SFX record), MID (song name from the INI), TMB (`GMTIMBRE`), QBM/QFN/MNU
   (GUI), and QAV by name in some menus.
2. by (type, id) for entries with the ID flag: SEQ, QAV, KVX, SFX, MID,
   WAV, and PLU/PAL (palette number).
3. An external-file override: before every by-name lookup the original
   checks whether a loose file `NAME.TYPE` exists in the game directory
   search path and, if it does, uses that instead of any RFF entry of the
   same (name, type). `[data]` The 14 Cryptic Passage maps `CP01`...`CP09`,
   `CPSL`, `CPBB01`...`CPBB04` exist only as loose `*.MAP` files in the
   extract's `cryptic/` directory and are absent from BLOOD.RFF (BLOOD.RFF
   holds 55 MAP entries, none of them `CP*`). Loose map files are stored
   **unencrypted** (they begin `BLM\x1A` directly) `[data]`.

Name matching is case-insensitive in practice because the game upper-cases
its request and the archive stores upper case.

## 6. Contents by file

Counts and byte totals by type (every byte of every body is accounted for;
the full inventory with ids and totals is in `src-inventory.md`).

BLOOD.RFF (678 entries, 9,538,105 body bytes; entries appear in this order):

| type | n | bytes | spec |
|---|---:|---:|---|
| TXT (`COPYRITE`) | 1 | 71 | `src-inventory.md` |
| PLU | 15 | 245,760 | `src-palette.md` |
| PAL | 5 | 3,840 | `src-palette.md` |
| FLU (`FOG`) | 1 | 65,536 | `src-palette.md` |
| TLU (`TRANS`) | 1 | 65,536 | `src-palette.md` |
| DAT (`GAMMA`, `COSINE`) then CLU x3, then DAT (`LENS`) | 3 + 3 | 31,744 + 768 | `src-palette.md`, `src-tables.md` |
| KVX | 64 | 772,631 | `src-voxel.md` |
| MAP | 55 | 7,530,775 | map spec (not this document) |
| SEQ | 396 | 42,848 | sequence spec (not this document) |
| QAV | 134 | 778,596 | QAV spec (not this document) |

sounds.rff (1,747 entries, 28,468,830 body bytes): TXT 1, MID 12 (136,894),
TMB 1 (3,328), WAV 2 (561,871), then 790 RAW (27,741,401) interleaved with
941 SFX records (25,265): see `src-sound.md`. The entries are in directory
order RAW, SFX, RAW, SFX, ... for the effect block.

GUI.RFF (7 entries, 6,983 body bytes): TXT 1, QBM 3, QFN 2, MNU 1; see
`src-inventory.md`.

`COPYRITE` is a 71-byte TXT (a one-line copyright notice ending CR LF)
present, byte-identical, as the first entry of all three files `[data]`.

## 7. Oddities a reader must tolerate

* `[data]` sounds.rff contains two bodies that have no directory entry:
  29 bytes at offset 16,710,615 (immediately before the body of RAW
  `CERDIE1`) and 28 bytes at offset 16,862,756 (immediately before SFX
  `CERBDIE2`). They are ordinary SFX records (section 5 of `src-sound.md`)
  whose directory entries were removed; they name the samples `cerpain1`
  and `cerdie1`. Nothing refers to them. A reader that walks bodies by
  directory order must not assume bodies are contiguous in sounds.rff.
* `[data]` Directory order in sounds.rff is offset order except for
  entries 1110 (SFX `CERBDIE2`, offset 16,862,784) and 1111 (RAW `CERDIE1`,
  offset 16,710,644), which are listed in swapped order.
* The reserved header words are not zero and the reserved entry bytes are
  zero; neither is validated.
* No resource has size 0 `[data]`; a reader may treat size 0 as an error.

## 8. Acceptance checks for a reader

A reader passes when, for the extract:

1. it opens all three files, finds signature `RFF\x1A`, version `0x0301`,
   and counts 678 / 1,747 / 7;
2. directory decode gives printable types and names for every entry and
   `offset + size <= dir_offset` for every entry;
3. after body decode, every SEQ begins `SEQ\x1A` (396), every QAV `QAV\x1A`
   (134), every MAP `BLM\x1A` (55), both WAV `RIFF`, both QFN `FNT\x1A`, all
   12 MID `MThd`;
4. per-type counts and byte totals equal the tables in section 6;
5. it can fetch by (type, id): `SEQ` id 0..13,579 (396 ids), `SFX` ids
   1..11,001 (941 ids), `KVX` ids 0..63 (64 ids), and by (type, name) any of
   the 649 distinct (type, name) pairs of BLOOD.RFF (678 entries) and the
   1,736 of sounds.rff (1,747 entries).
