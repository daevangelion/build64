# The Blood shareware installer

The public Blood shareware v1.11 installer, the only input of the shareware
build (`docs/formats/n64-pack.md` 5). Facts checked by unpacking it and
comparing every output with the extract the shareware pack was developed
on [data].

## 1. The download

| Field | Value |
|---|---|
| URL | `https://www.classicdosgames.com/files/games/monolith/blood.exe` |
| size | 17,349,441 bytes |
| SHA-256 | `b0b07c03dd86b9776dc98b3df7d08d97b904bd8763ce3b34dc22a4219314a485` |
| type | a DOS self-extracting PKZIP archive: a ZIP with an executable stub before it |

The ZIP holds three members: `INSTALL.EXE` (143,925 bytes), `MONO320.PCX`
(19,431) and `SHARE.SHR` (17,410,851). Only `SHARE.SHR` is needed. Python's
`zipfile` opens the file as it is (the stub is skipped by the central
directory's offsets) [data].

## 2. `SHARE.SHR`

A 58-byte header the unpacker does not need, then records back to back to
the end of the file, no padding, no directory [data]:

| Offset in record | Size | Field |
|---|---|---|
| 0 | 13 | file name, ASCII, upper case, zero padded (8.3) |
| 136 | 4 | `csize`: bytes of compressed data, little-endian |
| 168 | `csize` | the file, compressed as one PKWARE Data Compression Library ("implode", binary or ASCII literal mode as its first byte says, dictionary 1, 2 or 4 KiB as its second byte says) stream |

Next record at `record + 168 + csize`. The last record ends exactly at the
end of the file (17,410,851). The other header bytes are not needed.

The 23 records in order: `BLOOD.EXE`, `BLOOD.INI`, `BLOOD.RFF`,
`COMMIT.DAT`, `COMMIT.EXE`, `DOS4GW.EXE`, `GUI.RFF`, `SETMAIN.EXE`,
`SETUP.EXE`, `SOUNDS.RFF`, `SURFACE.DAT`, `TABLES.DAT`, `SHARE000.ART`,
`VOXEL.DAT`, `README.TXT`, `MONOLITH.TXT`, `BLOODHLP.TXT`, `BLOOD000.DEM`,
`BLOOD001.DEM`, `BLOOD002.DEM`, `TENGAME.INI`, `MODEM.PCK`, `UNSTALL.EXE`.

An unpacker skips every `*.EXE` record by its `csize` without decoding it
(the executables are forbidden to the clean and game sides,
`docs/PROVENANCE.md` 3) and writes the other 17 files.

The decompressor is the public PKWARE DCL format (Ben Rudiak-Gould's
description, comp.compression, 2001; Mark Adler's `blast.c` in zlib's
`contrib/blast`, zlib licence). Every stream ends with its end code exactly
at `csize`.

## 3. The 17 files

| File | Bytes | SHA-256 |
|---|---:|---|
| `BLOOD.INI` | 3,945 | `9ea502e2407df1384a5207b806b72b4a70ab161e3aab9636b6f9aeece9344937` |
| `BLOOD.RFF` | 3,536,782 | `a5f46ec0a2dc8472195de3364f22681cada2a65d8eaebf645021cf6cab8c1e32` |
| `BLOOD000.DEM` | 28,043 | `902ada6a2c667e4cbf3ce9859c7fb99230704c9f6781ab623d3abb579d7e904b` |
| `BLOOD001.DEM` | 58,381 | `ddb7f272c24cabe576cbfaf3f01f0b88a37e57a809468f46d4c6f587768ee7b6` |
| `BLOOD002.DEM` | 23,335 | `1b67d326d137fa3aeedb16b8bea2f4ef26ecae45b8668cfcf11b9a48876b9203` |
| `BLOODHLP.TXT` | 35,412 | `bb7ad0f8f2ab7444bd2a9d162a140978c1aa81134dba9d8366df11fab5724adb` |
| `COMMIT.DAT` | 735 | `59c8d6b324e79deba0f365aca198cc025684d9312161ed51c333f6bb3a8bb274` |
| `GUI.RFF` | 7,145 | `57f24594f528bbfc34350075fb1f6a5373d5b31835e5f04deb6b2110f14df46d` |
| `MODEM.PCK` | 3,847 | `75ebb5ebc930751f2a282f620d3219329764fa9a8aab4da54091e25df3c7fc30` |
| `MONOLITH.TXT` | 4,594 | `54415ffaceee2981a9a8ab44080cf3e326c65dfb57a778b7e7d40828bbcfdd6d` |
| `README.TXT` | 16,434 | `2630196d69c3bac78083752464fe681f17c47c22046fb0e37b86c3d9a607fe57` |
| `SHARE000.ART` | 16,097,641 | `781a07e9af212c27e10a4b30f6344e3403a39675565cbd78b63f68f285270bba` |
| `SOUNDS.RFF` | 12,830,764 | `2745f8043d4bb4a06ea104ffa89eee21b878114f318d7fe8552bfc9c1df2b721` |
| `SURFACE.DAT` | 4,096 | `345dda8e493e754ed42d35d6c724a91f8241b1ba41073c8588c63e0c09dfba57` |
| `TABLES.DAT` | 8,448 | `1737d2a42f9f163894577be0ef6a49dcdf4f4fd4fed7d0df2b610c6a2920a91f` |
| `TENGAME.INI` | 119 | `6f77970a59218e164d4f7f736bae73696d66e18a4228691a960c8715d1995ce0` |
| `VOXEL.DAT` | 8,192 | `c9cb3b14d0b6459d7f502e6e6859fc988d4a3f73f9652567148a05bae11235a6` |

## 4. Distribution terms

`BLOODHLP.TXT`: "You may freely distribute Blood shareware provided that you
include all the original files and that you do not charge for
distribution." A published ROM cooked from the shareware is therefore
released together with the unmodified installer (section 1), free of
charge.
