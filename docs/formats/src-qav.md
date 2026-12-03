# Source format: Blood screen animation (`QAV`)

Status: checked against every `QAV` resource of the data extract. Owner:
FmtMap (dirty side). Readers: `tools/cook` (clean side).

Tags are those of `docs/PROVENANCE.md` section 6. `[data]` claims were
checked by `qavparse.py` and `seqqav2.py` in the vault notes of FmtMap.

## 1. Scope and evidence

A QAV is a 2D animation drawn over the view: the first-person weapons,
the hands, and a few full-screen effects. It is a list of frames; each
frame has up to 8 tile layers placed on a 320x200 screen, one optional
sound and one optional trigger number.

Checked `[data]`: the 134 resources of type `QAV` in `BLOOD.RFF`, 778,596
bytes, 3,793 frames, 13,713 used layers, as the archive reader of
`src-rff.md` delivers them. Every resource is exactly `36 + 204 *
frame_count` bytes. No other file of the extract holds QAVs.

Dry run: a reader written by a clean-side agent from this document and
`src-rff.md` alone decoded all 134 resources; the SHA-256 of a dump of
every header, frame and layer field (all 8 slots) equals the vault
parser's (`refhash.py`).

Resources are found by archive id or by name `[static]`. `[data]`: ids
and names are both distinct; ids are 0..124, 256, 257 and 512..518.

## 2. Layout

All fields little-endian.

### 2.1 Header (36 bytes)

| Offset | Type | Field | Meaning |
|---:|---|---|---|
| 0 | 4 bytes | signature | `51 41 56 1A` (`"QAV"`, 0x1A) |
| 4 | u16 | version | `0x0200` |
| 6 | 2 bytes | - | undefined, ignore |
| 8 | i32 | `frame_count` | number of frame records |
| 12 | i32 | `ticks_per_frame` | frame duration in clock ticks of 1/120 s |
| 16 | i32 | `duration` | `frame_count * ticks_per_frame` |
| 20 | i32 | `origin_x` | screen x of the animation's origin |
| 24 | i32 | `origin_y` | screen y of the animation's origin |
| 28 | 8 bytes | - | undefined, ignore (run-time fields of the original) |

`[data]`:

- signature and version `0x0200` in all 134.
- bytes 6..7 and 28..35 are zero in 37 resources and arbitrary in 97
  (left-over memory). A reader must not interpret them. `[static]`: the
  original keeps a sprite index at offset 28 and sets it itself before
  use.
- `frame_count`: 1..1160 (the four largest: 1160, 677, 274, 256).
- `ticks_per_frame`: 3..12; 5 in 96 resources.
- `duration` equals `frame_count * ticks_per_frame` in all 134; 5..6770.
- (`origin_x`, `origin_y`): (160, 199) in 112 resources, (159, 199) in 14,
  (160, 100) in 8.

### 2.2 Frame record (204 bytes), `frame_count` times from offset 36

| Offset | Type | Field | Meaning |
|---:|---|---|---|
| 0 | i32 | `trigger` | > 0: number passed to the owner's callback when the frame is reached |
| 4 | i32 | `sound` | > 0: sound effect number played when the frame is reached |
| 8 | u8 | `sound_priority` | priority of that sound |
| 9 | 3 bytes | - | zero |
| 12 | 8 x 24 bytes | `layer[0..7]` | tile layers, section 2.3 |

`[data]`:

- `trigger`: 0 in 3,666 frames; 1..14 in 120 frames; -1 in 7.
- `sound`: 0 in 3,772 frames; -1 in 8; the values 400, 401, 402, 441,
  450, 476, 477 in 13.
- `sound_priority`: 0, 1 or 2; non-zero in 6 frames (5 of them have no
  sound).
- bytes 9..11 are zero in all 3,793 frames.

Zero and negative values of `trigger` and `sound` mean "none" `[static]`.

### 2.3 Layer record (24 bytes)

| Offset | Type | Field | Meaning |
|---:|---|---|---|
| 0 | i32 | `picnum` | tile number; <= 0: the layer is empty |
| 4 | i32 | `x` | x offset from the origin, screen pixels |
| 8 | i32 | `y` | y offset from the origin, screen pixels |
| 12 | i32 | `zoom` | 65536 = natural size |
| 16 | i32 | `stat` | drawing flags, section 2.4 |
| 20 | i8 | `shade` | shade |
| 21 | u8 | `pal` | palette lookup number |
| 22 | u16 | `angle` | rotation, 0..2047 (2048 to the full circle); 0 = upright |

`[data]`, over the 13,713 layers with `picnum > 0`:

- `picnum`: 334..3961, 442 distinct tiles; at most 123 distinct tiles in
  one resource.
- `x`: -185..197; `y`: -302..282.
- `zoom`: 4096..102400; 65536 in 8,456 layers.
- `stat`: the values 0, 1, 4, 5, 33, 37, 256, 257, 260, 289, 293; that is
  only bits 0, 2, 5 and 8 (2,489 / 114 / 2,367 / 1,438 layers).
- `shade`: -128..101. `pal`: 0, 2, 4, 5, 10, 11, 12, 14 (0 in 12,770).
- `angle`: 0..2044; non-zero in 1,635 layers.

Empty layers `[data]`: 16,631 layer slots have `picnum <= 0` (0 in 16,578,
-1 in 51, two other negative values). 1,015 of them carry left-over values
in their other fields; ignore every field of an empty layer. Used layers
are **not** packed to the front: 1,862 frames have a used layer after an
empty one, and 16 frames have no used layer at all. Frames use 0..8
layers.

### 2.4 Drawing a layer

Screen coordinates are those of a 320x200 screen with the origin at the
top left `[static]`; the caller decides how that screen maps to the real
view.

A used layer is drawn with the Build 2D tile call (`rotatesprite`) as
follows `[static]`:

- position (`origin_x + x`, `origin_y + y`), in whole pixels; the tile's
  own centre offsets from the art file apply (the point given is the
  tile's origin, not its top-left corner), because bit 4 of `stat` is
  never set `[data]`;
- zoom `zoom`, angle `angle`, tile `picnum`;
- shade = the layer's `shade` plus a shade supplied by the caller, clamped
  to -128..127;
- palette = the layer's `pal`, unless the caller supplies a palette number
  greater than 0, which replaces it;
- flags = the layer's `stat` OR-ed with flags supplied by the caller.

Flag bits 0..7 are those of the 2D tile call `[doc Ken Silverman,
BUILDINF.TXT, rotatesprite]`: bit 0 translucence, bit 1 scale to the
viewing window, bit 2 y-flip, bit 3 do not clip to the view, bit 4 point
is the top-left corner, bit 5 reversed translucence, bit 6 non-masked,
bit 7 draw to all pages. Layers only ever carry bits 0, 2 and 5 of these
`[data]`.

Bit 8 (0x100) is Blood's own: the layer is mirrored left to right
`[static]`. The original does this by adding 1024 to the angle (modulo
2048), toggling bit 2 (y-flip) and clearing bit 8 before the call: a
half turn plus a vertical flip is a horizontal mirror.

Layers are drawn in slot order 0..7, so a higher slot covers a lower one
`[static]`.

## 3. Playing `[static]`

Game logic, summarised for the cook; not confirmed by data or oracle.

- Time is counted in clock ticks (120 per second; a game tick is 4). The
  frame shown at time `t` is `t / ticks_per_frame`, rounded down; valid
  times are `0 <= t < duration`.
- When play moves from time `t0` to `t1`, every frame boundary `k *
  ticks_per_frame` with `t0 < k * ticks_per_frame <= t1` fires frame `k`'s
  sound (if `sound > 0`) and then its trigger (if `trigger > 0` and the
  owner registered a callback). A caller that wants frame 0 to fire starts
  with a negative `t0` (greater than `-ticks_per_frame`).
- The trigger number is interpreted by the owner (for weapons: which shot
  or effect to perform); the meaning of each number is game logic.
- A sound is played at the player (as a positioned effect with priority
  `16 + sound_priority` when the animation belongs to a sprite).

## 4. For the cook

- The tile set of a QAV is the set of `picnum` values of its used layers
  (at most 123 per resource, 442 in all `[data]`); frames are the
  adjacency order for the tile pack.
- A native form can drop empty layers: the largest resource is 236,676
  bytes (1,160 frames) and the per-frame layer count averages 3.6
  `[data]`.

## 5. Unknown or unconfirmed

- Section 2.4's composition rules, section 3, and the meaning of bit 8 are
  `[static]`.
- Which QAV id is which weapon state is game logic and not specified
  here.
- Bits of `stat` other than 0, 2, 5, 8 never occur in a layer; their
  handling is untested.
