# Source format: Blood sequence (`SEQ`)

Status: checked against every `SEQ` resource of the data extract. Owner:
FmtMap (dirty side). Readers: `tools/cook` (clean side).

Tags are those of `docs/PROVENANCE.md` section 6. `[data]` claims were
checked by `seqparse.py`, `seqtail.py` and `seqqav2.py` in the vault notes
of FmtMap.

## 1. Scope and evidence

A sequence is a short animation script: a list of frames, each naming a
tile and the appearance and collision attributes that the animated object
(a sprite, a wall, a masked wall, a floor or a ceiling) takes while the
frame is current, plus a frame duration, a loop/remove rule and one
optional sound.

Checked `[data]`: the 396 resources of type `SEQ` in `BLOOD.RFF`, 42,848
bytes, 4,507 frames, as the archive reader of `src-rff.md` delivers them.
Every byte is accounted for by section 2. No other file of the extract
holds sequences.

Dry run: a reader written by a clean-side agent from this document and
`src-rff.md` alone decoded all 396 resources; the SHA-256 of a dump of
every header and frame field equals the vault parser's (`refhash.py`).

Sequences are addressed **by archive resource id**, not by name
`[static]`. `[data]`: the 396 ids are distinct; the names are not (27
names occur twice, with different ids). Ids 0..70 are all present (71
sequences); the other 325 lie in 34 blocks of 256 ids whose number
(`id >> 8`) is in 16..53 and whose index (`id AND 255`) is 0..18. The
blocks belong to object classes of the game; which block belongs to what
is game logic.

## 2. Layout

All fields little-endian.

### 2.1 Header (16 bytes)

| Offset | Type | Field | Meaning |
|---:|---|---|---|
| 0 | 4 bytes | signature | `53 45 51 1A` (`"SEQ"`, 0x1A) |
| 4 | u16 | version | high byte major, low byte minor |
| 6 | i16 | `frame_count` | number of frame records |
| 8 | i16 | `ticks_per_frame` | frame duration in clock ticks of 1/120 s |
| 10 | i16 | `sound` | sound effect number for the frames' `play_sound` flag; 0 none |
| 12 | i32 | `flags` | bit 0: loop; bit 1: remove the object at the end |

`[data]`:

- signature present in all 396; version is `0x0300` in all 396.
- `frame_count`: 0..117. One sequence has 0 frames (id 4615, 16 bytes).
- `ticks_per_frame`: 5..225, never 0 or negative.
- `sound`: 0 in 386 sequences; 4, 10, 35, 152, 302, 503 in the other 10.
- `flags`: 0 (270 sequences), 1 (82), 2 (44). No other bit is set.

A reader rejects a wrong signature and a major version other than 3
`[static]`, and a negative `frame_count`.

### 2.2 Frame record (8 bytes), `frame_count` times from offset 16

Bit numbering as in `src-map.md` section 2: bit `n` of the record is bit
`n AND 7` of byte `n >> 3`; equivalently the record is one little-endian
64-bit integer and a field of width `w` at bit `p` is
`(record >> p) AND (2^w - 1)`.

| bit | byte.bit | width | sign | field | observed | nonzero | meaning |
|---:|---:|---:|---|---|---|---:|---|
| 0 | 0.0 | 12 | u | `tile` | 249..4022 | 4507 | tile number, low 12 bits |
| 12 | 1.4 | 1 | u | `translucent` | 0..1 | 134 | object is drawn translucent |
| 13 | 1.5 | 1 | u | `translucent_rev` | 0..1 | 56 | reversed translucence |
| 14 | 1.6 | 1 | u | `blocking` | 0..1 | 1793 | object blocks movement |
| 15 | 1.7 | 1 | u | `hitscan` | 0..1 | 1302 | object blocks hit scans |
| 16 | 2.0 | 8 | u | `xrepeat` | 0..64 | 4040 | sprite `xrepeat`; 0 = leave unchanged |
| 24 | 3.0 | 8 | u | `yrepeat` | 0..64 | 4040 | sprite `yrepeat`; 0 = leave unchanged |
| 32 | 4.0 | 8 | s | `shade` | -128..33 | 4384 | shade |
| 40 | 5.0 | 5 | u | `pal` | 0..13 | 1363 | palette lookup number; 0 = leave unchanged |
| 45 | 5.5 | 1 | u | `trigger` | 0..1 | 155 | notify the owner of the sequence when this frame starts |
| 46 | 5.6 | 1 | u | `smoke` | 0..1 | 703 | game flag on the sprite (smoke trail) |
| 47 | 5.7 | 1 | u | `autoaim` | 0..1 | 770 | game flag on the sprite (auto-aim target) |
| 48 | 6.0 | 1 | u | `pushable` | 0..1 | 145 | sprite can be operated by the use action |
| 49 | 6.1 | 1 | u | `play_sound` | 0..1 | 4 | play the header's `sound` when this frame starts |
| 50 | 6.2 | 1 | u | `invisible` | 0..1 | 1 | sprite is not drawn |
| 51 | 6.3 | 1 | u | `xflip` | 0..1 | 24 | game flag on the sprite (mirror left-right) |
| 52 | 6.4 | 1 | u | `yflip` | 0..1 | 24 | game flag on the sprite (mirror top-bottom) |
| 53 | 6.5 | 4 | u | `tile_high` | 0..0 | 0 | tile number, bits 12..15 |
| 57 | 7.1 | 7 | u | `reserved` | 0..0 | 0 | unused |

Positions and widths `[static]`, supported by `[data]`: `reserved` and
`tile_high` are 0 in all 4,507 frames, tiles stay inside the art range,
`xrepeat` and `yrepeat` are 0 together (467 frames) or both non-zero, and
`pal` stays within the palette numbers the maps use (0..14).

The tile number is `tile + (tile_high << 12)`. `[static]`: when the
version's minor byte is 0 the game ignores `tile_high` (treats it as 0);
that is every sequence of the extract, and the field is 0 in all of them
`[data]`, so a reader may use the sum unconditionally.

`[data]`: 958 distinct tiles are referenced; the largest sequence has 117
frames (952 bytes).

### 2.3 After the frames

The resource is `16 + 8 * frame_count` bytes long in 339 sequences and
`16 + 8 * (frame_count + 1)` bytes in the other 57 `[data]`. The extra 8
bytes are a slack record after the last frame: zero in 7 sequences, a copy
of the last frame in 3, unrelated bytes in 47. No frame index reaches it.
A reader ignores it and accepts exactly these two sizes.

## 3. How the fields are used `[static]`

This is game logic (it is ported in `game/blood`); it is summarised here
because the cook needs it to build tile sets and because it fixes the
meaning of the bits above. Nothing in this section is confirmed by data or
oracle yet.

- A sequence is started on one object. The first frame is applied at once.
- Time advances by 4 clock ticks per game tick (30 game ticks per second,
  120 clock ticks per second). With `T = ticks_per_frame`, the frame shown
  `n` game ticks after the start is `max(0, ceil(4 * n / T) - 1)`, until
  the end rule applies. A frame therefore lasts `T / 4` game ticks on
  average and the first frame lasts one game tick longer than the division
  suggests when `T` is a multiple of 4 (`T = 12`: frame 1 starts at game
  tick 4, frame 2 at tick 7, frame 3 at tick 10).
- When the frame index reaches `frame_count`: with `flags` bit 0 set the
  sequence restarts at frame 0; otherwise it stops and the object keeps the
  last frame. If it stops and `flags` bit 1 is set, a sprite target is
  deleted (a monster that is to respawn is kept and scheduled instead), and
  a masked-wall target has wall `cstat` bits 3, 4 and 5 (x-flip, masking,
  one-way) cleared on both sides.
- What a frame changes, by target:

| Target | Fields applied |
|---|---|
| sprite | `picnum` = tile; `pal` if non-zero; `shade`; `xrepeat`, `yrepeat` if non-zero; sprite `cstat` bit 1 = `translucent`, bit 9 = `translucent_rev`, bit 0 = `blocking`, bit 8 = `hitscan`, bit 15 = `invisible`, bit 12 = `pushable`; game flags `smoke`, `autoaim`, `xflip`, `yflip` |
| wall | `picnum` = tile; `pal` if non-zero; wall `cstat` bit 7 = `translucent`, bit 9 = `translucent_rev`, bit 0 = `blocking`, bit 6 = `hitscan` |
| masked wall | `overpicnum` = tile on the wall and on its `nextwall`; `pal` if non-zero and the same four `cstat` bits, on both walls |
| floor | `floorpicnum` = tile; `floorshade` = `shade`; `floorpal` if non-zero |
| ceiling | `ceilingpicnum` = tile; `ceilingshade` = `shade`; `ceilingpal` if non-zero |

  Each listed `cstat` bit is set when the frame bit is 1 and cleared when
  it is 0.
- `play_sound`: the game plays sound effect number `sound` (a resource id
  of the sound archive) at the sprite's position when the frame starts.
  `[data]`: 4 frames in 4 sequences have the bit; 6 sequences have a
  non-zero `sound` and no frame that plays it.
- `trigger`: the party that started the sequence may have registered a
  callback; it runs when a frame with this bit starts. `[data]`: 155
  frames in 116 sequences.

## 4. For the cook

- The static tile set of a sequence is the set of its frames' tile
  numbers; the frames are the natural adjacency order for the tile pack
  (`docs/architecture.md` 4.4).
- A reader must not require `frame_count > 0`.

## 5. Unknown or unconfirmed

- Everything in section 3 is `[static]`.
- Minor versions other than 0 do not occur; whether `tile_high` is ever
  non-zero in other data is unknown.
- Which id block belongs to which class of object is not specified here.
