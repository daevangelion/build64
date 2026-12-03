# Design: the tile cache (M1)

Status: M1 (M1Lead, 2026-11-18). Code: `engine/res/tilecache.c`,
`include/b64/tiles.h`. Store format: `docs/formats/n64-tiles.md`.
Architecture 4.1 (row `tiles`, stand-ins), 4.2 (read budget).

## 1. The row

At boot of a map scene the `tiles` row is laid out once:

| Part | Bytes |
|---|---:|
| lookup palettes (TPAL) | 8,272 |
| tile directory of the larger tile set | 36,608 |
| tile metadata (`tilesiz`, `picanm`) | 41,200 |
| `picsiz`, drawn flags (`gotpic`) | 4,574 + 572 |
| block descriptors (1,536 x 20) | 30,720 |
| hash buckets (1,024 x 2) | 2,048 |
| CI4 palettes made per (tile, lookup): 256 slots x 32, keys, frames | 10,240 |
| **arena**: everything else (row 1,088 KiB since M1) | 969,584 |

144,528 bytes of tables in all (measured, TPAL v5 with the shade table). Binding a tile set (map load)
reads its directory and metadata and binds the Build API's tile tables
(`build_bind_tiles`); a change of tile set drops every resident piece.

M6: when the pack has the voxel model section (`formats/n64-models.md`,
decision D20) it is read into the row after the tables and stays there;
the models' views are cached and drawn as tile numbers
`B64_TILE_MODEL_BASE` (0x7e00) and up, like tiles, with no `gotpic` bit.
The arena of the E1M4 game scene (host, m6-int) is 945,536 bytes.

## 2. Arena

One address-ordered chain of blocks (free, loading, ready), each a 16-byte
multiple, with descriptors from a fixed pool. A piece takes the first free
block that fits; when none does, the least recently drawn ready piece is
evicted (and its neighbours merged) until one fits. A piece drawn in the
current frame is never evicted: the RDP may still read it. Lookup is a
hash on (tile, piece).

The free blocks are listed in address order per 16 KiB region of the
arena (by their first byte; 64 lists, each with its largest block), so a
search skips every region with nothing large enough and a freed block is
linked among its region's few: the same first fit, the same pieces
resident. With one list, a busy arena's hundreds of small free blocks were
walked on every eviction and every search (E6M9 tick 2562: 233 free
blocks, about 6,500 list steps in that frame).

## 3. Reads

`b64_tile_use(tile, piece, pal)` marks the tile drawn (`gotpic`, 8.4),
returns the texels and the palette of `pal` when the piece is resident,
and otherwise requests it and returns 0: the renderer then draws the
surface's stand-in (a flat colour of the tile's average; nothing for a
tile with holes, which would become a block). A request is one DMA of the
piece (at most 4 KiB) through `engine/io` straight into its block; at most
8 requests in flight and 24 KiB of the frame's 32 KiB read budget (the rest
is for deadline reads, `b64_io_submit_first`). Completed reads are
published at the next frame start. The simulation never waits for a tile.

Requests are made while the frame's surfaces are collected, nearest
sectors first, so the budget goes to what is near; the renderer pumps
`engine/io` while it builds the frame.

**Sprites hold their last picture** (M6 Flicker, `engine/render/sprites.c`).
A sprite's picture changes as it animates (picanm animations such as
torches and fire, and the game's sequences, which step through
consecutive tiles with their rotation views; a model's view as the
camera turns), and the next picture is often not resident: the map
start's hints are capped and the start view reads only the pictures it
shows. A sprite tile has holes, so its stand-in was nothing, and an
animated sprite blinked out for the frames its next picture took to
arrive. Measured over the first 300 ticks of the campaign scenes (every
tick drawn, before this): E1M1 23 / 30 such vanishings (host / cart),
E1M4 121 / 102, E2M1 42 / 42, E4M5 95 / 95, CP09 37 / 37; of them
picanm-animated 12 / 19, 90 / 83, 13 / 13, 3 / 3, 13 / 13. Now:

- **Hold.** The submission records, per sprite, the picture it was drawn
  with whole (a list for the current and one for the last frame, 2 x 512
  records of 4 bytes in the `render` row). A sprite is its entry's owner
  (the map sprite) and, for a picanm-animated entry, its animation: the
  game's sprite pass adds entries of the same owner (a torch's flame
  beside its holder), and an index reused for a sprite with another
  animation starts afresh. A sprite drawn in the last frame whose picture
  has a piece not resident is drawn with its kept picture (positioned by
  that tile's own size and offsets), or for an animation with its nearest
  resident frame; only when none is resident does it vanish (counted).
  The collection already learns whether a sprite's pieces are resident
  (it asks for them; the item carries a bit): a resident sprite costs one
  record, and only a sprite with a piece missing searches the last
  frame's list. A sprite whose very first picture is not resident still
  appears when it arrives, a frame or more late.
- **Read ahead.** When a sprite's picture is missing, the rest of its
  animation (in animation order) or its next pictures are requested after
  the frame's own reads and the 2D layer's (`b64_tile_prefetch`: within
  the frame's budget and slots, never evicting a piece drawn this frame):
  a game sequence's by the step from its last picture (sequences step by
  1, or by the views of a rotated picture; the next two tiles without a
  last picture or for a step over 16), a model's the next view in the
  direction the camera turns. At most 32 pictures a frame. (Asking for
  every changed sprite's next pictures in every frame, not only on a
  miss, held fewer frames, E4M5 73 -> 45, but its search of the last
  frame's records for every drawn sprite, out of the render window, took
  E4M5 tick 591's surface time from 5.2 to 8.2 ms.)
- **Warm.** The start view (`b64_render_warm`) also preloads every frame
  of each animated sprite's animation it collects (E1M4: 195 tiles,
  94,480 bytes behind the loading screen, held frames 50 -> 10).

Counted per frame (`held`, `vanished`, `vanished_anim` in the render
stats) and on the play line; the campaign smoke fails a map with a
vanished sprite on the host or the cart. With all three, host, first 300
ticks: vanished 0 on E1M1, E1M4, E2M1, E4M5, CP09; held frames 7, 10,
21, 73, 13 (most within the first 60 frames, while the start view's
reads fill the budget).

Cost, cart, equal placement (main db590e4 with the same growth in each
render-window function and the same section starts; campaign sessions,
600 ticks): CP03 tick 1 52.6 -> 52.3 ms, E4M5 tick 591 52.8 -> 50.8 (the
run's worst 52.8 -> 51.7), mean frame CP03 10.56 -> 10.63, E4M5 27.00 ->
27.16; posed E1M1 pose 0 26.6 -> 27.1 at its worst (loading) frame, 24.8
-> 24.9 at its last.

**The 2D layer reads in the frame** (`b64_tile_use_now`, M6 RenderFix).
A 2D tile has no stand-in: a weapon frame missing on its first frame left
the flash, the gun body or the launcher out of that frame on the cart
(e1m1-weapons1: flare, shotgun and napalm fire, tommy gun alt-fire). An
absent piece of a tile `eng_rotatesprite` draws is read at once and drawn
in the same frame when it fits the frame's tile read budget (the same
24 KiB as the requests), what the frame may still read from the cart
(32 KiB), and room is found without evicting a piece drawn this frame;
its read goes ahead of the queued ones (`b64_io_submit_first`, behind the
one in flight) and is waited for: about 0.8 ms per 4 KiB piece on the
cart. Otherwise it is an ordinary request. Should the frame's cart budget
run out while it waits behind a longer read, it stays an ordinary
request, published with the next frame. Counted as a miss, a request and
an arrival. Check: `engine/res/test/tiles-now.route` (a scene-test
source; fails with a read that evicts a piece drawn in its frame, or one
past the budget).

**The 2D layer reads ahead** (`b64_tile_prefetch`, M6 HudPerf). A
weapon's animation frames are consecutive tiles of several pieces each,
and their first draws were those same-frame reads: about 2 ms of waiting
on the weapon-raise ticks of every map. So when the 2D layer closes, for
each multi-piece tile it drew (at most four a frame) the next two tile
numbers' absent pieces are requested as ordinary reads, after the layer's
own: within the frame's budget and request slots, never evicting a piece
drawn this frame, without marking the tile drawn (`gotpic`) or counting
a miss. They land in a later frame before the animation reaches them.

**Preloads.** Outside a frame a whole tile can be read at once
(`b64_tile_preload`: every piece of both versions, synchronous reads, no
eviction; a tile that does not fit is refused and left to its first draw,
counted with its bytes). Three callers:

- **The game's map-start hints** (`eng_tile_hint`, in the loading state
  only; a hint during play reads nothing). They are advisory (D17: the
  engine decides residency) and **capped**: they are read in the game's
  order while the bytes they have read, kept tiles not counted, stay below
  half the arena; every later hint is ignored and its tile is read on its
  first draw. The other half is left for what play asks for. Blood hints
  every tile its map can show: E1M4 43,258 hints, 34,416 ignored, 476,032
  bytes read of a 945,536-byte arena (`game: map e1m4 start` line, host,
  m6-int). Hints, ignored hints and refusals are on that line.
- **Kept tiles** (below), which the game names before its hints (`eng.h`).
- **The start view** (`b64_render_warm`, play scenes): after the game's map
  start the renderer floods and collects the first frame's view with every
  tile a surface asks for preloaded instead of requested; nothing is drawn.
  The start pictures then have no stand-ins on their first frame (host:
  E1M5, E2M1, E1M3, E1M7 had 54, 5, 4 and 6 stand-ins after 60 frames
  before it, 0 at frame 1 with it; 1b674d0). Each start-picture frame gets
  its own cart read allowance.

**Kept tiles** (M6). At map start the game may name tiles that must never
miss a first frame (`eng_tile_keep`: the status bar, HUD digits and icons;
the engine keeps its message font the same way). They are read at once and
**pinned**: each resident piece's block is taken out of the use order and
both its use links are set to a mark (`KEPT`), so eviction, which walks
the use order from the oldest, never finds it; the block stays in the
address chain. After the arena is lent to a save or load every kept tile
is read and pinned again before the next frame (a kept tile that no
longer fits is fatal). At most 65,536 bytes and 256 tiles a map; a keep
over that bound is refused, and fatal in test builds; refusals are
counted on the `game: map ... start` log line. Why: Blood's map start
hints about 19,400 tiles (35 MB on E1M1) against a 951,536-byte arena; a
HUD digit preloaded and not drawn for a while was evicted as the oldest
piece, and on its first draw the 2D layer left it out for a frame.

## 4. Counters

Per frame: hits, misses, evictions, denied requests (no slot, budget, or
no room), bytes requested, bytes arrived, the working set (bytes of
resident pieces drawn this frame); and resident bytes and pieces. Totals
over the scene. Every pose report carries them.

## 5. Measured (host scenes of the M1 gate, cache behaviour equal on cart)

| Scene | Poses | Bytes read | Resident at end | Evictions | Largest frame read |
|---|---:|---:|---:|---:|---:|
| E1M1 | 12 | 610,352 | 610,352 | 0 | 16,512 |
| E2M7 | 6 | 121,376 | 121,376 | 0 | 16,512 |
| CP09 | 6 | 473,392 | 473,392 | 0 | 16,512 |

A new view needs about 10 frames to bring all its pieces in (16 KiB per
frame, 8 requests); every picture of the gate is taken with no stand-in.
