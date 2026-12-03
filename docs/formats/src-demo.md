# Source format: Blood demo recording (`DEM`)

Status: **no demo is present in the data extract**; nothing here could be
checked against data. Owner: FmtMap (dirty side).

## 1. What the extract holds

`[data]` (checked by `rff.py` in the vault notes of FmtMap and by listing
the extract):

- `$B64_WORK/data/blood/` and `cryptic/` contain no file with the
  extension `.DEM` (any case).
- None of the three archives contains a resource of type `DEM`. The
  resource types present are: `BLOOD.RFF`: TXT, PLU, PAL, FLU, TLU, DAT,
  CLU, KVX, MAP, SEQ, QAV; `sounds.rff`: TXT, MID, TMB, WAV, RAW, SFX;
  `GUI.RFF`: TXT, QBM, QFN, MNU.

So there is no demo for the cook to read and no reader is required for
M0. The engine's own recorded input is the route format of
`docs/architecture.md` section 9, not this one.

## 2. Layout of the original recording, unverified

Everything in this section is `[static]`: read on the dirty side, with no
file to confirm it. It is recorded so that a reader can be written and
then **checked** if a player's copy turns out to ship demo files (the
retail game names them `BLOOD001.DEM`, `BLOOD002.DEM`, ...). Do not rely
on it before such a check.

All fields little-endian. The file is: header, options block, input
packets.

### 2.1 Header (38 bytes)

| Offset | Type | Field | Meaning |
|---:|---|---|---|
| 0 | u32 | signature | `0x1A4D4544` (bytes `44 45 4D 1A`, `"DEM"`, 0x1A) |
| 4 | i16 | version | game version, `0x0115` for 1.21 |
| 6 | i32 | build | build number of the recording program |
| 10 | i32 | `input_count` | total number of input packets |
| 14 | i32 | `player_count` | number of players |
| 18 | i16 | `local_player` | index of the recording player |
| 20 | i16 | `first_player` | first player of the play order |
| 22 | 8 x i16 | `next_player[8]` | play order chain: successor of each player, -1 ends |

A second signature, `0x1A4D4445`, marks recordings made by a modern port
with a different options block and a 17-byte packet; that variant is not
specified.

### 2.2 Options block (373 bytes)

| Offset | Type | Field |
|---:|---|---|
| 0 | u8 | game type (0 single player, then the multi-player modes) |
| 1 | u8 | difficulty, 0..4 |
| 2 | i32 | episode, from 0 |
| 6 | i32 | level within the episode, from 0 |
| 10 | 144 bytes | level name, NUL terminated |
| 154 | 144 bytes | song name, NUL terminated |
| 298 | i32 | CD track number |
| 302 | 16 bytes | save game name |
| 318 | 16 bytes | user map name |
| 334 | i16 | save game slot |
| 336 | i32 | picture entry |
| 340 | u32 | checksum of the map (the map file's trailing CRC, `src-map.md` 10) |
| 344 | u8 | monster setting |
| 345 | i32 | game flags |
| 349 | i32 | network game flags |
| 353 | u8 | weapon setting |
| 354 | u8 | item setting |
| 355 | u8 | respawn setting |
| 356 | u8 | team setting |
| 357 | i32 | monster respawn time |
| 361 | i32 | weapon respawn time |
| 365 | i32 | item respawn time |
| 369 | i32 | special item respawn time |

### 2.3 Input packets (22 bytes each, `input_count` of them)

Packets are stored tick by tick; within one game tick there is one packet
per player, in play order (`first_player`, then along `next_player`).
`input_count` is therefore `ticks * player_count`. The game tick is 1/30 s.

Bit numbering as in `src-map.md` section 2 (bit `n` is bit `n AND 7` of
byte `n >> 3`).

| bit | width | sign | field | meaning |
|---:|---:|---|---|---|
| 0 | 1 | u | `buttons_changed` | change flags used by the network code |
| 1 | 1 | u | `keys_changed` | |
| 2 | 1 | u | `use_changed` | |
| 3 | 1 | u | `weapon_changed` | |
| 4 | 1 | u | `look_changed` | |
| 5 | 1 | u | `run` | run modifier held |
| 6 | 26 | u | - | unused |
| 32 | 8 | s | `forward` | forward speed; the game uses `forward * 256` |
| 40 | 16 | s | `turn` | turn rate; the game uses `turn / 4` angle units (kept as 16.16 fixed point: `turn * 16384`) |
| 56 | 8 | s | `strafe` | sideways speed; the game uses `strafe * 256` |
| 64 | 1 | u | `jump` | |
| 65 | 1 | u | `crouch` | |
| 66 | 1 | u | `fire` | primary fire |
| 67 | 1 | u | `alt_fire` | secondary fire |
| 68 | 1 | u | `look_up` | |
| 69 | 1 | u | `look_down` | |
| 70 | 26 | u | - | unused |
| 96 | 1 | u | `use` | use / open |
| 97 | 1 | u | `jab` | |
| 98 | 1 | u | `prev_item` | |
| 99 | 1 | u | `next_item` | |
| 100 | 1 | u | `use_item` | |
| 101 | 1 | u | `prev_weapon` | |
| 102 | 1 | u | `next_weapon` | |
| 103 | 1 | u | `holster` | |
| 104 | 1 | u | `look_centre` | |
| 105 | 1 | u | `look_left` | |
| 106 | 1 | u | `look_right` | |
| 107 | 1 | u | `turn_around` | |
| 108 | 1 | u | `pause` | |
| 109 | 1 | u | `quit` | |
| 110 | 1 | u | `restart` | |
| 111 | 17 | u | - | unused |
| 128 | 1 | u | `use_beast_vision` | |
| 129 | 1 | u | `use_crystal_ball` | |
| 130 | 1 | u | `use_jump_boots` | |
| 131 | 1 | u | `use_med_kit` | |
| 132 | 28 | u | - | unused |
| 160 | 8 | u | `new_weapon` | weapon number to switch to; 0 none |
| 168 | 8 | s | `look` | vertical look change; the game uses `look / 4` (integer division truncating toward zero) |

Total 176 bits = 22 bytes. File size = `38 + 373 + 22 * input_count`.

## 3. Unknown

- Everything in section 2.
- Whether any distribution of the player's data includes demo files was
  not established; the extract was made without them.
