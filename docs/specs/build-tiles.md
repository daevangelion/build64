# Build API: tile metadata, animation and tile access

Status: revision 1 (ApiWorld, dirty side, 2026-11-18). Part of the Build API
specification: `build-api.md` (inventory), `build-world.md`,
`build-sprites.md`, `build-math.md`, `build-collision.md`,
`build-render.md`. The ART container itself (how pixels are stored) is a
source format and belongs to `docs/formats/`; this file specifies what the
game reads about tiles and which tile calls it makes.

## 0. Evidence

| Tag | What it is |
|---|---|
| `[data]` | Direct parse of the 18 ART files of the data extract (`tiles000.art` ... `TILES017.ART`), `surface.dat` and `voxel.dat` by `notes/ApiWorld/chktiles.py` in the vault. |
| `[oracle tiles]` | Harness `hspr.cpp` (mode `tiles`), linked against the oracle's engine and game objects: loads the art through the game's own start-up call and dumps the size, animation and `picsiz` tables (4,417 records) and 63,167 animation results over the 113 animated tiles; compared with the direct parse by `chktiles.py`. |
| `[oracle anim]` | The same harness (mode `anim`) with synthetic tile parameters: 119,952 calls of the game's and of the engine's animation function; `chkanim.py` re-implements section animateoffs and finds 0 mismatches. |
| `[doc BUILDINF.TXT]`, `[doc BUILD.TXT]`, `[doc BUILD.H]` | Ken Silverman's notes and header for game programmers. |
| `[static]` | Read from source; `[static: inventory script]` is the count from `build-api.md`. |

## 1. Tile numbers

- A tile is identified by a number (`picnum`). The world tables store it
  as `int16`. `[doc BUILDINF.TXT]`
- The data extract defines tile slots 0..4607 (18 files of 256 slots
  each); 4,417 slots hold pixels (both dimensions > 0); no slot has
  exactly one dimension 0 and none is negative. `[data]`
- Table size in the oracle's port: `MAXTILES` = 30720; the author's
  release has 9216. The game uses `MAXTILES` (as `kMaxTiles`) to size its
  own per-tile tables and `MAXUSERTILES` = `MAXTILES` - 256 as an upper
  bound. build64 sizes tile tables from the cooked content; the game-side
  constant only has to be at least 4608 plus the run-time tiles of
  section 6. `[static]`
- Largest tile: 320 wide, 400 high; total pixels 26,011,860. 740 tiles
  have both dimensions a power of two; 1,140 have a power-of-two width and
  950 a power-of-two height. `[data]`

## tilesiz

`vec2_16_t tilesiz[MAXTILES];` with fields `int16_t x, y`: width and
height of the tile in pixels; 0 x 0 for an undefined tile. (The author's
interface has two arrays `tilesizx[]`, `tilesizy[]`; the port the game
code is written against uses the struct.) `[doc BUILD.H]` `[static]`
`[oracle tiles: equal to the ART headers for all 4,417 tiles]`

The simulation reads tile sizes in five files: to compute a sprite's
world extent (`build-world.md#sprite`), an explosion radius, and the
texel hit by a bullet (section 5). `[static: inventory script]`

## picanm

Source: one little-endian `uint32` per tile in the ART file.
`[doc BUILDINF.TXT]` `[data]`

| Bits | Field of `picanm[t]` | Type | Meaning |
|---|---|---|---|
| 0-5 | `num` | `uint8_t` | number of additional animation frames, 0..63 |
| 6-7 | bits 6-7 of `sf` | | animation type: 0 none, 1 (`PICANM_ANIMTYPE_OSC`, value 64) oscillating, 2 (`PICANM_ANIMTYPE_FWD`, 128) forward, 3 (`PICANM_ANIMTYPE_BACK`, 192) backward |
| 8-15 | `xofs` | `int8_t` | x centre offset in pixels, signed |
| 16-23 | `yofs` | `int8_t` | y centre offset in pixels, signed |
| 24-27 | bits 0-3 of `sf` | | animation speed exponent, 0..15 |
| 28-31 | `extra` | `uint8_t` | not used by the engine; Blood: see below |

`picanm_t` is `{ uint8_t num; int8_t xofs, yofs; uint8_t sf; uint8_t extra; }`
(the port has one more byte of renderer flags the game never touches).
`sf` = (bits 24-27) | (bits 6-7 << 6); bits 4-5 of `sf` are 0 (they are 0
in every tile of the data). Masks: `PICANM_ANIMSPEED_MASK` = 15,
`PICANM_ANIMTYPE_MASK` = 192. `[static]`
`[oracle tiles: all five fields equal this decoding for 4,417 tiles]`

- A tile with zero area has an all-zero `picanm` after loading even if
  the file has bits set (one such slot in the data: 2600). `[oracle tiles]`
- Offsets in the data: `xofs` -69..55, `yofs` -114..100; 2,295 tiles have
  a non-zero offset. `[data]`
- Sign convention of the offsets as the engine applies them to sprites
  (a positive `yofs` moves the picture up, a positive `xofs` moves it
  toward the sprite's left): `build-render.md`. The game itself uses
  `yofs` to compute a sprite's top and bottom (`build-world.md#sprite`)
  and both offsets in the bullet test of section 5. `[static]`
- Animation in the data: 101 forward, 12 oscillating, 0 backward tiles;
  speeds 3..9; frame counts 1..15; every frame of every animated tile
  holds pixels; 67 animated tiles have frames of differing size. No tile
  has `num` > 0 with type 0. `[data]`
- The game writes `xofs`/`yofs` (clamped to -127..127) when it creates a
  tile at run time and copies whole `picanm` records for mirror tiles.
  `[static]`

**Blood's use of `extra`.** Bits 28-30 (`extra & 7`) are the tile's view
type, read by the game's view code and its preloader: 0 single view, 1
five views mirrored to eight directions, 2 eight views, 3 two views, 6
and 7 voxel (7 spinning); 4 and 5 do not occur. The views of a tile are
consecutive blocks of `num` + 1 tiles: view v starts at tile + v * (`num`
+ 1). Counts in the data: 4,078 / 256 / 11 / 12 tiles of type 0 / 1 / 2 /
3, 36 of type 6, 24 of type 7. `[static]` `[data]` Choosing the view is
game code (`game_view`); the cook needs the rule only to keep a tile's
views adjacent (`architecture.md` 4.4).

Bit 31 (`extra & 8`) is set in 1,028 tiles; no game or engine code reads
it. Meaning unknown. `[data]` `[static]`

## picsiz

`char picsiz[MAXTILES];` (unsigned use): low nibble ex, high nibble ey,
`picsiz[t]` = ex | (ey << 4), where for a dimension n

e(n) = the largest j in 1..15 with 2^j <= n, and 1 when n < 2.

So e(1) = 1, e(2) = e(3) = 1, e(4) = 2, e(64) = 6, e(320) = 8. The value
for sizes 0 and 1 is 1, not 0. `[oracle tiles: equal for 4,417 tiles after this rule; a plain floor(log2) fails for the 9 tiles that are 1 pixel wide or high]`

`void tileUpdatePicSiz(int32_t picnum);` recomputes the entry from
`tilesiz`; `tileSetSize` calls it. `[static]`

The simulation reads `picsiz` in two files: floor and ceiling panning
(the shift counts for wrap-around) and the bullet test of section 5,
where "tile width equals 1 << ex" is its test for a power-of-two tile.
`[static]`

## animateoffs

`int32_t animateoffs(int tilenum, int tag);` returns the number to
**add to a tile number** to get the frame to draw now. The renderer calls
it for every wall, floor, ceiling and sprite picture it draws when the
tile's animation type is not 0. `[static]`

Blood replaces the engine's function with its own through a hook
(`animateoffs_replace`), and the game's view code also calls its own
function directly for face sprites. **build64 needs the Blood rule**; the
engine default is given for a second game. Both are a function of the
tile's `num` (frames), type, speed, a clock and the tag.

`tag` identifies the object being drawn: `[static]`

| Object | Tag |
|---|---|
| floor or ceiling | the sector number |
| wall (software renderer) | 16384 |
| sprite | 32768 + sprite index |
| 2D tile blit (`rotatesprite`) | -16384 (0xC000 as a 16-bit value) |

**Counter.** Let s = speed (0..15).

- Engine default: i = clock >> s, with clock = `totalclocklock`, the value
  of `totalclock` latched when the 3D view started drawing. The tag is
  ignored. `[static]` `[oracle anim]`
- Blood: clock = the game's frame clock (`gFrameClock`, a game variable:
  0 at level start, +4 per 30 Hz simulation tick; the view code
  substitutes `totalclock` while drawing some 2D screens). Tile numbers
  outside 0..`MAXTILES`-1 give 0.
  - If (tag & 0xC000) = 0x8000 (a sprite): c = `Bcrc32` of the two bytes
    (tag & 255), ((tag >> 8) & 255) in that order (`build-math.md#bcrc32`);
    u = (c + clock) mod 2^32; i = (u >> s) read as `int32` (the shift is
    logical, so i is negative only when s = 0 and bit 31 of u is set).
  - Otherwise i = clock >> s (arithmetic).
  `[static]` `[oracle anim]` `[oracle tiles]`

So in Blood every sprite index has its own fixed phase, walls and sectors
animate in step, and the engine default has no per-sprite phase.

**Offset from the counter.** With n = `num`; if n = 0 the result is 0.
`[static]` `[oracle anim: all four types, speeds 0..15, negative counters]`

| Type | Offset |
|---|---|
| none | 0 |
| oscillating | k = rem(i, 2n); offset = k if k < n, else 2n - k. Sequence 0, 1, ..., n, n-1, ..., 1, period 2n |
| forward | rem(i, n + 1): 0, 1, ..., n, period n + 1 |
| backward | -rem(i, n + 1): 0, -1, ..., -n |

`rem` has the sign of i (`build-math.md` section 0), so a negative
counter gives offsets of the opposite sign (for example forward, i = -1:
-1). The game never produces a negative clock; a negative i arises only
in the sprite case with speed 0, which no tile in the data has.
`[oracle anim]` `[data]`

Test vectors (synthetic tile parameters; "Blood offset" is the game's
function with its frame clock set to the clock column, "engine-default
offset" the engine's with `totalclocklock` set to it): `[oracle anim]`

| frames `num` | type | speed | clock | tag | Blood offset | engine-default offset |
|---:|---|---:|---:|---:|---:|---:|
| 3 | forward | 3 | 0 | 0 | 0 | 0 |
| 3 | forward | 3 | 7 | 0 | 0 | 0 |
| 3 | forward | 3 | 8 | 0 | 1 | 1 |
| 3 | forward | 3 | 31 | 0 | 3 | 3 |
| 3 | forward | 3 | 32 | 0 | 0 | 0 |
| 3 | forward | 3 | 120 | 0 | 3 | 3 |
| 3 | forward | 3 | 120 | 16384 | 3 | 3 |
| 3 | forward | 3 | 120 | 32768 | 2 | 3 |
| 3 | forward | 3 | 120 | 32769 | 2 | 3 |
| 3 | forward | 3 | 120 | 32770 | 2 | 3 |
| 3 | forward | 3 | 120 | 32773 | 2 | 3 |
| 3 | forward | 3 | 120 | 34002 | 2 | 3 |
| 3 | forward | 3 | 120 | 49152 | 3 | 3 |
| 3 | forward | 3 | 120 | -16384 | 3 | 3 |
| 3 | forward | 3 | 120 | 98307 | 2 | 3 |
| 7 | oscillate | 4 | 0 | 5 | 0 | 0 |
| 7 | oscillate | 4 | 100 | 5 | 6 | 6 |
| 7 | oscillate | 4 | 120 | 5 | 7 | 7 |
| 7 | oscillate | 4 | 255 | 5 | 1 | 1 |
| 7 | oscillate | 4 | 1000 | 5 | 6 | 6 |
| 7 | oscillate | 4 | 1000 | 32773 | 2 | 6 |
| 7 | oscillate | 4 | 1000 | 36863 | 4 | 6 |
| 1 | oscillate | 3 | 8 | 0 | 1 | 1 |
| 1 | oscillate | 3 | 16 | 0 | 0 | 0 |
| 2 | oscillate | 0 | 3 | 0 | 1 | 1 |
| 2 | oscillate | 0 | 5 | 0 | 1 | 1 |
| 15 | backward | 1 | 9 | 0 | -4 | -4 |
| 15 | backward | 1 | 100 | 0 | -2 | -2 |
| 15 | backward | 1 | 100 | 32768 | -1 | -2 |
| 63 | backward | 0 | 127 | 0 | -63 | -63 |
| 63 | forward | 0 | 127 | 0 | 63 | 63 |
| 63 | forward | 9 | 65536 | 0 | 0 | 0 |
| 2 | forward | 15 | 1000000 | 32868 | 2 | 0 |
| 3 | none | 3 | 120 | 0 | 0 | 0 |
| 0 | forward | 3 | 120 | 0 | 0 | 0 |
| 3 | forward | 0 | 2147483647 | 32768 | 2 | 3 |
| 3 | forward | 0 | 2147483647 | 32769 | 1 | 3 |
| 7 | oscillate | 0 | 2147483646 | 32770 | 7 | 0 |
| 3 | backward | 0 | 2147483647 | 32769 | -1 | -3 |
| 3 | forward | 3 | -1 | 0 | -1 | -1 |
| 3 | forward | 3 | -100 | 0 | -1 | -1 |
| 7 | oscillate | 4 | -100 | 0 | -7 | -7 |
| 3 | backward | 1 | -4 | 0 | 2 | 2 |
| 3 | forward | 3 | -100 | 32769 | 3 | -1 |

For reference, the phase term of the first sprite indices: `Bcrc32` of
bytes (00 80) = `0xAC6191DF`; see `build-math.md#bcrc32` for more values.

In build64 the renderer asks for the offset per drawn object; the rule
and the clock are the game's. Proposal: `engine/render` owns the Blood
rule above as the engine's rule selected at start-up (as with the sprite
list discipline), with the clock passed in through `game_view`, so that
no call into game code is needed per wall.

## gotpic

`char gotpic[(MAXTILES + 7) >> 3];` one bit per tile, bit t is
`gotpic[t >> 3] & (1 << (t & 7))`. The engine sets the bit of every tile
it draws (walls, floors, ceilings, sprites, 2D blits) and never clears
it; the game clears bits itself. `[doc BUILD.TXT, entry introducing gotpic]`

Blood uses it as follows: `[static]`

- cleared wholesale before level precaching; the precache then loads
  every tile whose bit is set;
- to learn whether a special tile was on screen in the last frame and
  must be updated: the dynamic fire tile 2342, the mirror tile 504 and
  the mirror placeholder tiles;
- the simulation **sets** the bit of a sector's floor or ceiling tile
  when the viewing player passes through a stacked-sector link (one
  file), so that the linked view is prepared;
- the whole array is written to and read from saved games.

It is view state, not simulation state: nothing in the simulation reads
it. It must exist, and the renderer must set the bits; it should be
excluded from the state hash.

## 5. Texels read by the simulation <a id="texels"></a>

`waloff[t]` (`intptr_t`) is the address of tile t's pixels in memory, or 0
when the tile is not loaded; `bool tileLoad(int16_t t)` loads it (true on
success); `walock[t]` is the cache lock byte (0: the cache may discard the
tile; non-zero: locked; 255, `CACHE1D_PERMANENT`, is what the game uses
for tiles it owns).
`[doc BUILD.H]` `[doc BUILDINF.TXT]` `[static]`

Pixels are stored by column: the pixel at column x, row y of a tile of
height h is byte x * h + y; value 255 is transparent. `[doc BUILDINF.TXT]`

**The simulation reads pixels.** The game's bullet trace (one simulation
file), after the engine's `hitscan` reports a face sprite or a masked
wall, computes the texel that was hit and treats the hit as a miss when
that texel is 255, then continues the trace behind the object. It uses
`tilesiz`, `picanm[].xofs`/`yofs`, `picsiz` and `waloff` data for this.
`[static]`

This contradicts `architecture.md` 4.1 ("the simulation never waits for a
tile") unless the engine provides the answer without the tile cache.
Requirement on the engine side:

- a synchronous query "is texel (x, y) of tile t transparent" that never
  depends on what is resident, backed by a cooked 1-bit-per-texel mask
  (column order, so that index x * h + y is preserved) for every tile
  that can be hit this way: tiles used by face sprites that block bullets
  and tiles used as `overpicnum` of masked walls;
- the mask must come from the **source** pixels (value 255), before any
  resampling the cook does for the RDP.

Upper bound on the cost if masks were kept for every tile: 26,011,860
texels = 3.1 MiB as bits, so the set has to be restricted to the tiles
above, and resident per map. The exact arithmetic that picks the texel is
game code and ports with the game; only the pixel lookup changes shape.
This is listed as a risk in `build-api.md`.

## 6. Tiles created and modified at run time <a id="runtime-tiles"></a>

Calls the game makes (all in view, effect and front-end files, none in
the simulation proper): `[static: inventory script]`

| Call | Purpose | Blood's use |
|---|---|---|
| `intptr_t tileCreate(int16_t tile, int32_t xsiz, int32_t ysiz)` | allocate a writable tile of that size; returns the pixel address, or 0 when a size is <= 0 or the tile number is out of range; sets `tilesiz` and `picsiz`, clears `picanm[tile]`, sets the lock to 255 | render targets: the tilted-view buffer (tile 4078), the crystal-ball buffer 4079 and lens buffer 4077, mirror and stacked-sector placeholder tiles (16 tiles from 4080 in the original), text shadow tiles of the view code |
| `void tileDelete(int32_t tile)` | forget a tile: size 0 x 0, no pixels | mirror placeholders between levels |
| `void tileSetSize(int32_t tile, int16_t x, int16_t y)` | set the size and `picsiz` only | video frames, mirror tiles |
| `void tileInvalidate(int16_t tile, int32_t pal, int32_t how)` | tell the renderer the pixels of a tile changed | the fire tile 2342 every frame it is visible, the crosshair, the lens buffer, video frames |
| `bool tileLoad(int16_t tile)` | section 5; false when the tile number is out of range or the tile has no area | precache; before reading or patching pixels |
| `int32_t tileGetCRC32(int16_t tile)`, `vec2_16_t tileGetSize(int16_t tile)` | checksum and size | detecting replaced menu art; not needed |
| `renderSetTarget(tile, xsiz, ysiz)` / `renderRestoreTarget()` | draw the 3D view into a tile | tilted view, crystal ball; see `build-render.md` |

The dynamic effects (procedural fire written into tile 2342, the
crystal-ball lens, the tilted "drunk" view, mirrors drawn through
placeholder tiles, the choke hands) all assume that a tile is a CPU
byte array the game can write and the renderer will read. On the N64
these map to engine services with a different shape (a small CPU texture
uploaded when changed; a render-to-texture or a second view pass);
disposition `engine service` in `build-api.md`. None of them feeds back
into the simulation.

The game also has two tables of its own indexed by tile number, loaded
from loose files of the data extract: `[data]` `[static]`

| File | Size | Content |
|---|---:|---|
| `surface.dat` | 4096 | one byte per tile 0..4095: surface material 0..14 (values 0..14 all occur); read by the simulation to choose impact effects and sounds |
| `voxel.dat` | 8192 | 4096 little-endian `int16`: voxel model index per tile, -1 for none; 58 tiles have one (largest index 63) |

They are game data delivered by the resource service, not engine tables.

## 7. Not verified

- The Cryptic Passage replacement art (`cryptic/tiles007.ART`,
  `cryptic/tiles015.ART`) was not parsed.
- The sign conventions of `xofs`/`yofs` on screen are left to
  `build-render.md`.
- No animation type 3 tile and no speed-0 tile exists in the data; those
  branches are verified with synthetic parameters only.
- The engine-default clock latch (`totalclocklock`) was set by hand in
  the harness; when exactly the engine latches it is `[static]`.
- The sizes quoted for the game's run-time buffers are from source.
