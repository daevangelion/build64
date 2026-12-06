# The Shadow Warrior shareware archive

The public Shadow Warrior shareware v1.2 archive, the only input of the
Shadow Warrior shareware cart (D28). Facts checked by unpacking it with
Python's `zipfile` on 2026-12-06 [data].

## 1. The download

| Field | Value |
|---|---|
| URL | `https://www.classicdosgames.com/files/games/apogee/3dsw12.zip` |
| size | 13,299,147 bytes |
| SHA-256 | `6e41b3769d0373fc160c2113469c6f8bc2932dc1a77b69c81c1bd9644a189a8f` |
| type | a ZIP: `SWSW12.SHR` (13,233,269), `FILE_ID.DIZ` (451), `INSTALL.EXE` (142,326), `LICENSE.TXT` (6,689) |

`SWSW12.SHR` (SHA-256
`550bc3b064a5e74d9554fbc179bfc90fb8d891d2e8dcf183683b5c2db0c98795`) is itself
a ZIP (deflate) that Python's `zipfile` opens as it is. Only `SW.GRP` and
`SW.RTS` are needed. The `*.EXE` and `MODEM.PCK` members are never written
out or opened.

## 2. The files inside `SWSW12.SHR`

| File | Bytes | SHA-256 |
|---|---:|---|
| `SW.GRP` | 26,056,769 | `2c0ac44eb663dfe3c01513f6f081fc5dd6de3e5c31d9bf48d124086caee57906` |
| `SW.RTS` | 267,626 | `fcc363ff26a47fb029d81356c585f3dcd626a135051e5f91173a3c4cacb5e777` |
| `LICENSE.TXT` | 6,689 | `41a8d37ff59966e4ba76090752b43bf924f75313c0cb55f229122b39f7a7bdea` |
| `CREDITS.TXT` | 2,618 | `c2e51c9d2d509bae255852b031d5fd6dab92103e3a1678cf7cf6a57c522131db` |
| `ORDER.FRM` | 5,714 | `e0596c5390896a27001f6cf263bc7a6b5f087a7499c5df18f1530de6c959bcd4` |
| `TENGAME.INI` | 119 | `9d162025655f1d86e39a746e3b377d6b94713a346be770bcadc4116eb744f540` |
| `ULTRAMID.INI` | 6,975 | `42129bbe07312728edc05ba3efc1b0e2ea89015d6c05db7a64312f452037d39d` |
| `SW.EXE`, `COMMIT.EXE`, `SETMAIN.EXE`, `SETUP.EXE`, `SWHELP.EXE`, `MODEM.PCK` | | not used |

`SW.GRP` holds 483 entries: 22 ART (13.85 MiB), 375 VOC (7.94 MiB), 4 MAP
(`$BULLET`, `$SHRINE`, `$DOZER`, `$WOODS`; 0.90 MiB), 2 ANM (`SW.ANM`,
`SWEND.ANM`), 63 KVX, 3 SYM, 2 DAT and **5 MIDI songs** (`THEME.MID`,
`E1L01.MID` to `E1L04.MID`): the shareware has no CD tracks, so its music is
these songs. MIDI is not synthesised on the cart (D5, `src-sound.md` 5), so
the shareware cart has no music, exactly as Blood's shareware cart.

The extract the cook reads is `$B64_WORK/data/sw-shareware/` (no
executables), made from this archive.

The shareware `PALETTE.DAT` and `TABLES.DAT` are byte-identical to the
registered game's, so the measured palette tables of `sw-data.md` 2
(`$B64_WORK/data/sw-derived/palookup.bin`, `transluc.bin`) hold for it
[data, SwShareCook 2026-12-06]. The shareware cook requires `palookup.bin`
with its pinned SHA-256 and fails without it (`tools/build.py
--sw-derived DIR`); a CI build needs a game-side export of the tables,
proved byte-equal to the measured file, before it can run.

## 3. Distribution terms

`LICENSE.TXT` [3][A] lets individuals share the shareware episode without
charge, and [3][D] requires that "all of the Game's files as released by
3D Realms will be included without modification". [7][D] adds "Except as
explicitly permitted herein, you will not modify the Game". A published ROM
cooked from the shareware is therefore released, as for Blood
(`src-sw-installer.md` 4), free of charge and together with the unmodified
archive of section 1. These terms are stricter than Blood's: whether a
cooked ROM counts as modifying the Game is the user's call before any
public release.

Decision (user, 2026-12-06): publish. CI builds the shareware cart from
the public archive and releases it free of charge as the rolling
pre-release `sw-shareware-latest`, the ROM inside a zip together with the
unmodified `3dsw12.zip` and its `LICENSE.TXT`.
