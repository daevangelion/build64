# build64 engine architecture

Status: revision 0 (Main, 2026-11-18). Binding rules:
[PROVENANCE.md](PROVENANCE.md). Source formats: `formats/src-*`. Native
formats: `formats/n64-*`. Behaviour specs: `specs/`. Agent rules:
`../AGENTS.md`.

Sections 1-4 and 9-11 are fixed by Main. Sections 5-8 are outlines; the
lead for each area owns the detail and replaces the outline with the design
it builds, keeping the budgets. Numbers tagged **[EST]** are estimates to be
replaced by measurements; untagged numbers are measured or are limits.

## 1. Scope

A new engine for the Nintendo 64 **without the Expansion Pak (4 MiB)** for
games built on the Build engine, with Blood (v1.21 data, One Unit Whole
Blood / Fresh Supply data files) as the first game.

- Two parts with a hard line between them. The **core engine** (`engine/`,
  `plat/`, MIT) knows the Build world model (sectors, walls, sprites,
  tiles, palettes) and nothing about any game. The **game** (`game/blood/`,
  GPL-2.0) is Blood's logic ported from NBlood. A second Build game is a
  second directory under `game/` and a second cook front end; nothing in
  `engine/` may name Blood.
- The engine is written from specifications behind a Chinese wall
  (PROVENANCE.md). It is not a port of the Build engine and need not draw
  the same pixels: it draws the same world with what the N64 is good at
  (triangles, Z-buffer, bilinear CI textures, vertex shade, fog), not with
  a column renderer.
- Simulation behaviour does matter: the game code's results depend on the
  collision and query functions of the Build API. Those are implemented to
  match recorded oracle calls (section 9).
- Built for memory and frame time first. One process, one thread plus
  interrupt callbacks. The simulation is deterministic and identical on
  host and cart: integer and fixed-point state only, fixed 30 Hz tick, no
  floating point in `game/` or in any engine code the simulation calls.
- The game is built for 4 MiB, and every cart gate runs with the emulator
  set to 4 MiB. An Expansion Pak, when present, enables only the display
  options of D27; the simulation, the stock memory layout and everything a
  4 MiB console does are unchanged by it.
- Working code over ceremony: a milestone is a thing that runs on the cart.
  Documents exist to carry facts across the wall and to pin interfaces.

## 2. Top-level structure

```
build64/
  engine/core     frame loop, time, log, assert, fixed-point math
  engine/mem      carve, pools, the budget table, code-frame allocator
  engine/io       asynchronous cart reads (DMA), piece scheduler
  engine/res      file table, map pack loader, tile cache
  engine/code     TLB code units: load, unload, dispatch tables
  engine/world    the Build world model and API: sector/wall/sprite
                  tables, sprite lists, sector queries, collision, math
                  tables (clean-room, from docs/specs)
  engine/render   visibility, sector and wall geometry, sprites, sky, 2D
  engine/snd      effect voices, music stream
  engine/ui       text, tile blits, front-end plumbing
  engine/save     save media
  engine/in       pad to game input
  engine/test     route VM, state hash, scene loader, stats records
  game/blood      Blood game logic in C99 (GPL-2.0, from NBlood)
  plat/n64        libdragon back end: the only code that includes it
  plat/host       host back end (same limits, modelled cart reads)
  include/b64/    shared headers (one integrator owns them)
  tools/cook      source readers (rff, art, map, ...) -> native packs
  tools/restab    file-table builder
  tools/routec    route compiler
  tools/provcheck repository check
  tools/wall      transcript audit
  test/run        gates (m0.sh ..., scene.sh)
  test/scenes     scene definitions
  test/oracle     oracle patches and capture scripts (dirty side)
  docs/
```

`engine/` and `plat/` never include a `game/` header; the game is reached
through `include/b64/game.h`. `game/` includes `include/b64/build.h` (the
Build API) and `include/b64/eng.h` (engine services) and nothing else from
the engine; it never includes libdragon.

## 3. Platform

- One build host for all work (12 cores, local ares). Work root
  `$B64_WORK` (default `~/work/build64`:
  `builds/ tmp/ wt/ data/ ref/ fixtures/ content/ evidence/ locks/`).
  Bulk and cold storage outside it (no builds, no worktrees, no symlinks
  there). Evidence paths in this document are under `$B64_WORK` and are
  not published.
- libdragon fork `https://github.com/daevangelion/libdragon` (branch
  `tlbcode`, revision pinned by the Makefile, dde6197a), built into the
  read-only prefix `$N64_INST`. Toolchain `$N64_GCCPREFIX`: libdragon's
  GCC 16.2 toolchain release. `make sdk-check` verifies the prefix's
  `MANIFEST.json`; `docs/BUILDING.md` builds both.
- Cart builds use `N64_TLBCODE=1` (section 6). **C99 everywhere**:
  `-std=c99 -O2 -Wall -Wextra -Werror` for `engine/` and `game/`;
  `plat/n64` is `-std=gnu99` because the SDK headers need GNU extensions.
  No C++, no exceptions, no `malloc` after `mem_boot_carve`.
- 320x240, 16-bit colour, Z-buffer (D3), two framebuffers. Simulation
  30 Hz (Blood's own game tick) on the clock; each loop runs the ticks that
  are due (at most 4, excess dropped and counted) and renders once; the pad
  is sampled at every vertical blank and each tick takes the sample for its
  due time. Scenes and traces stay tick-exact (m6-playloop bf9651d).
- Emulator for cart gates: the patched ares
  (hl64's ares build, `ARES_BINARY`) under a private Xvfb, **Expansion
  Pak off**, through `test/run/ares.sh` only, with slot locks in
  `$B64_WORK/locks`.
- Cart: 64 MiB. Save medium: decided in M5.

## 4. Budgets

### 4.1 Memory (4 MiB = 4096 KiB)

| Pool | KiB | Holds | Basis |
|---|---:|---|---|
| resident image | 712 | text, rodata, data, bss of everything not in a code unit; the row holds the largest image put on a cart, test builds (`B64_TEST=1`) included | Raised to 712 KiB (2026-12-06, Main) for the D31 MIDI sequencer and voices, which run in the audio interrupt and so cannot be a code unit: 6.4 KB of code after -Os and moving song checks into `init`, net +4,600 B; Blood shipping 717,880 B, test 726,072 B (the test image crosses an 8 KiB `.sdata` step, 3,536 B of pad), taken from the reserve; Blood's shipping image was 719,192 of 720,896 before it. Merge set 18 (m8-int-16 628209d, annealed): every cart, shipping and test, 720,872 B of 720,896 (24 B room; unpadded room 6,808 shipping, 168 test). Raised to 704 KiB (2026-12-04) for the QR crash record in libdragon (about 5.2 KB with the TLB capture), taken from the reserve. Merge set 17 (m8-int-15 9057c0f, annealed): shipping 702,312 B (700,040 unpadded), test 710,504 B (706,232 unpadded) of 712,704: the game's checks are traps in cart test builds (GameAssert, -16 KB of test image), the cheaper exact floor recuts added about 3.8 KB, the SC64 link is the `net` unit. Merge set 16 (m8-int-14 128745a, annealed): shipping 695,480 B (693,064 unpadded), test 711,864 B (710,776 unpadded). Raised to 696 KiB for merge set 16 (2026-12-03) for the live floor and ceiling cuts (+8,224 B, FloorRetri); TEXTURES, SCREEN EDGE and the settings record added about 1.2 KB of code. Merge set 13 (m7-int-10 3de83ab, with M7): shipping image 662,472 B, test image 678,856 B. Lowered from 704 KiB (2026-12-01) after boot, map-start and save code moved into transient code units (ColdEngine, ColdGame), newlib's FILE/signal code left the cart, and the embedded route pad went from 20,480 to 4,096 B (routes over 4 KiB are read from the ROM). Raised to 672 KiB for merge set 14 (2026-12-02): its test image is 683,032 B without data pads (+4,440 B over set 13 from the tint skip, band fix, world queries, quick wins and play-loop logging), and the anneal's data placement needs pad room. Raised to 688 KiB for merge set 15 (2026-12-02): its test image is 699,072 B unpadded (+12,720 B for the cooked lists' per-frame draw and check path, +1,552 RSP audio, +1,768 the slimming and the two-cart split); pad room 5 KiB. History: 640, 672, 688 (2026-11-19), 696, 704 (2026-11-20), 647 (shipping image only, corrected the same day), 664 (2026-12-01), 672, 688 (2026-12-02), 696 (2026-12-03), 704 (2026-12-04), 712 (2026-12-06) |
| code-unit frames | 128 | 32 frames of 4 KiB for units resident during play | **[EST]** |
| stack + boot reserve | 64 | libdragon main stack at the top of RAM | libdragon |
| framebuffers x2 | 300 | 320x240x16 | exact |
| Z-buffer | 150 | 320x240x16 | exact |
| GPU | 144 | rspq and rdpq buffers (the 48 KiB RDP record buffer is gone: C1 writes raw RDP records into the polygon ring) | merge set 20 (a2d730f): a stock 4 MiB boot uses 143,568 B in every log (3,888 B room); 192 until then (cart E1M1 at 129699d: 188,592 B) |
| render | 196 | the renderer's per-frame working buffers (item lists, sprite records, visibility, corners, the flood span cache, per-item wall heights), carved at boot instead of linked as bss | measured worst 163,359 B before the per-item heights record (about 15 KB) and the larger flood span cache (about 6 KB); raised from 160 (2026-11-19); 196 from merge set 13: the listed sprites' kept surfaces (12,288 B, SpriteBake2), taken from the tile row |
| audio | 128 | effect voices, resident effects, stream windows, output buffers | measured: 95,408 B peak, all at boot (8 voices, output at 11,025 Hz); with RSP audio (D5, merge set 15): 104,960 B |
| library heap | 4 | libdragon's own `malloc` use, measured at boot and frozen | tr64 measured 1.3 KB; build64 measured 192 B peak in 5 calls, all at boot, over 149 cart logs (Slim1); 4 KiB from 2026-12-02, overflow stops with a fatal message |
| map | 664 | sectors, walls, the sprite pool (D16) with its lists, the game's per-map tables and extension records, sector triangulation, render and clip scratch, the opacity-mask directory and cache (O1), at the loaded map's own counts | measured on the cart, CP09 with the game (600 ticks of a play input, host = cart): peak 648,884 of 679,936 B (470,096 after core, masks and clip scratch; 526,896 after extension records; then the game's tables); the renderer's per-map scratch adds 6,936 B in a play scene |
| tile cache | 1056 | texture images and palettes in GPU-ready form, loaded on demand from the cart, evicted least recently drawn; lent to save and load (M5) | 1056 from merge set 20 (the GPU row's 48 KiB; stand-ins 1,622 -> 1,364 over 12 maps against set 19, not strictly comparable); worst measured frame working set 285,024 B (E1M1 posed scenes); 1076 from merge set 13 (12 KiB to the render row; stand-ins measured unchanged on cp03, e4m5, e4m9, e1m1); 1136 after the library heap shrank (+60), then 1008 after the cooked-list cache (-128), merge set 15 |
| cooked-list cache | 128 | the cooked static-geometry lists of the sectors in view (D25): 23 KiB of tables and 105 KiB of lists, refilled from the cart through `engine/io` | 112 and 96 KiB measured more waiting for lists on every route (BakeFix3) |
| game state | 256 | actors' extra state, event queue, sequences, player, HUD, save buffer; an online client (D26, thin mode) holds the game's thin state (about 110 KB) and the engine's network memory (about 48 KiB) here instead | measured on the cart: 235,858 B (CP09); thin mode estimated (`docs/specs/blood-net.md` 5, `docs/design/net-qw.md`) |
| game resources | 112 | read-only data the simulation reads every tick, loaded once at boot: all SEQ animations, the weapon QAVs the game loads, the cosine and surface tables, their directories | measured on the cart: 93,552 B |
| I/O staging | 48 | read pieces, decompression window | **[EST]** |
| **total** | **4090** | | |
| reserve | 6 | unassigned; nothing may use it without a row here | 22 until 2026-12-04 (8 KiB to the resident image for the QR crash record); 14 until 2026-12-06 (8 KiB to the resident image for the MIDI sequencer) |

Rules:

- `mem_boot_carve` takes every pool once, in a fixed order, from one
  region. Pools are bump or fixed-slot allocators; none grows, none frees
  to another. Exceeding a pool is `sys_error` naming the pool, in every
  build.
- The build fails when the resident image exceeds its row
  (`test/run/size_gate` reads the linked cart ELF).
- The host build is `-m32`, carves the same pools at the same sizes, and
  fails in the same places.
- Song row (D31, Main 2026-12-06): on a cart whose pack carries MIDI songs,
  a fixed song row (64 KiB, size read from the pack) is carved at boot out
  of the tile row and holds the playing song and its instrument samples;
  it never grows or frees. Carts with CD music, and carts without songs,
  carve no song row and keep the tile row whole. The row's size is a
  property of the pool table: SW's stock 4 MiB table (`pools-sw-stock.def`,
  tiles 504 KiB, 512 from 2026-12-06 when every stock table moved to the
  4,090 KiB total) carves none, because 64 KiB there raised `$bullet`'s
  stand-ins from 208 to 1,060 and lost 195 sprites (MidiSynth, measured);
  so SW shareware plays its MIDI songs only with an Expansion Pak.
- World tables are sized by the loaded map, not by the Build engine's
  compile-time maxima. The cook records each map's counts and the growth
  the game needs (sprites spawned during play); the limits the game sees
  come from the map pack.
- Tiles are never all resident. A map names its static tile set (walls,
  floors, ceilings, placed sprites); animation frames of actors, weapons
  and effects come and go through the cache. A tile that is not resident
  when it is drawn is requested and the draw uses a stand-in (the last
  frame of that animation, or a flat colour from the tile's average) until
  it arrives; the simulation never waits for a tile. A flat colour is drawn
  as untextured triangles (shade and depth: rsp_gpu.S, rsp_bakedraw.S); a
  textured one under the flat combiner would sample whatever TMEM holds
  (test/run/rdpq-online.sh, libdragon's RDP validator over an online join).

### 4.2 Frame

- The frame target covers the **whole play loop** (user, 2026-12-02): one
  game tick plus one draw, measured on the cart with test-only work (state
  hashing) off. 33,333 microseconds is the target, so one tick per frame
  keeps the game at 30 Hz; a gate fails above 50,000. The shipping loop
  (D22) must also drop no ticks on the play routes.
- The first loop after a map loads may take up to 100,000 microseconds (the
  screen is fading in); every other loop keeps the 50,000 gate (user,
  2026-12-02).
- Draw time, still logged and still used by the D21 governor, is the
  emulated time of a production-path frame from just after the back buffer
  is obtained to GPU completion. Gate results recorded before 2026-12-02
  (10.1) are draw time only.
- Triangle budget per frame: set in M1 from measured cost; until then
  2,500 **[EST]**.
- Cart reads during play: at most 32 KiB per frame in pieces of at most
  4 KiB, all through `engine/io`. The host models the cart bus at
  195 microseconds per KiB and counts it against the frame.
- At most one code unit is loaded per frame during play.
- ares charges nothing for RDP work, so frame times are CPU times. RdpCost
  (2026-12-01, `tools/rdpcost/`, `m8-rdpcost` 6dd169c; evidence
  `$B64_WORK/evidence/m8/RdpCost/`) rasterised the captured command
  streams of 12 heavy frames and priced them from the N64 Programming
  Manual and n64brew timings **[EST]**: the RDP needs 5.5-19.4 ms on the
  central model (11-26% of the CPU frame) and at most 17-50 ms if every
  short span pays RDRAM latency, below the CPU time on every frame. No frame
  is RDP-bound; pixels (overdraw 3.1-5.2 screens, 8.3 on a 4-view frame)
  and Z traffic dominate, texture loads 0.3-0.6 ms. Unverified on hardware.
- The frame time above is draw time only; the game tick is not in it.
  FrameProf (2026-12-01, evidence `$B64_WORK/evidence/m8/FrameProf/`)
  measured the tick on the cart without the test routes' state hashing
  (which adds only 0.2-1.5 ms to draw time): 5 ms on a quiet e1m1 tick,
  13.5 on cp03 t1, 22 on cp05 @1270, 28 on e4m5 t591, 57 on e6m9 @2562 and
  84 on e2m4 @748 (world queries 10-56 ms of it). Tick + draw at those
  frames: about 21, 60, 78, 75, 117 and 118 ms. Under D22 a tick over
  33 ms cannot keep the game at 30 Hz. Audio costs 3.7-7.5 ms per draw and
  1.5-2 ms per tick (about 10% of the CPU).

### 4.3 Cart (64 MiB)

| Content | Budget | Basis |
|---|---:|---|
| resident image, code units, file table | 2 MiB | |
| maps (all episodes, Plasma Pak, Cryptic Passage) | 6 MiB | measured, 68 maps: cores 3,616,732 B stored (8,706,176 raw) + game records 321,355 B (2,153,648 raw), compressed with the engine's in-place LZ (load-time sections, 4.4); CP09 loads in 170 ms on ares |
| opacity masks (O1) | 2.5 MiB | measured: one shared 1-bit store for both tile sets, 2,427,040 B |
| tiles | 23 MiB | cook at m1-frame c99d011: 20,642,448 B (19.7 MiB) for both sets, including 926 surface copies reduced to one TMEM load (687 CI4, 149 CI8, 223 I4, 9 IA4); before the one-load surfaces 23,402,016 B |
| effects | 11 MiB | cooked: 10,963,024 B, own 4-bit ADPCM, 22,050 Hz samples low-passed and stored at 11,025 Hz (D5) |
| music | 12 MiB | cooked: 12,069,440 B, 8 CD tracks, own 4-bit ADPCM at 11,025 Hz mono (D5) |
| reserve | 1.5 MiB | cutscene video only if it fits here. Whole campaign ROM measured at m6-engine 6ad372e: 59,408,384 B of 67,108,864 |

### 4.4 Native formats are laid out for cart DMA

The cart is read by PI DMA and nothing else: no file system on the play
path. Formats are designed around that, not around the source files.

- Every section starts at a ROM offset that is a multiple of 16 and is
  padded to a multiple of 16; it is read by **one DMA straight to its
  final address** in its pool (16-byte aligned) and used in place: big
  endian, fixed layouts, offsets relative to the section start, no parse
  pass, no relocation pass, no copy.
- The file table is resident and gives (ROM offset, size, check) for every
  section; a request is one table lookup and one DMA.
- What is read during play is stored **uncompressed and GPU-ready**: a
  tile is its texel rows as the RDP loads them, already split to fit TMEM,
  followed by its palette; an effect is in the format the mixer plays.
  Compression is for sections loaded behind a loading screen only (map
  core), and only if the cart budget needs it.
- Things drawn together are stored together: the cook orders tile records
  so that an animation's frames and an actor's view angles are adjacent
  and a single DMA of a few KiB brings the next frames.
- Piece size is 4 KiB at most so that a read never holds the bus across a
  frame's audio deadline; larger sections are chains of pieces written to
  consecutive addresses.
- Each format is specified in `docs/formats/n64-*.md` before its reader is
  written, with the alignment, piece and adjacency rules it relies on.

## 5. Data flow (outline)

```
player's data (RFF archives, ART tiles, palettes, maps, sounds, CD tracks)
   --> tools/cook/src_* (readers, from docs/formats/src-*)
   --> IR (maps, tiles, palettes and shade tables, sequences, sounds)
   --> writers --> sections + file table --> ROM
```

- Source readers are generic Build readers (ART, MAP v7, palette and
  lookup tables, voxels) plus one front end per game (Blood: RFF archive,
  its encrypted map variant and extension records, SEQ, QAV, SFX, INI).
- **Tiles**: the cook chooses the cheapest RDP format per tile that stays
  under an error limit, and reports the error per tile (D12). In order of
  preference: **I4 / IA4** (and I8 / IA8) drawn through a two-colour ramp
  in the colour combiner (the cook fits the two ramp colours per tile and
  per palette swap: much of the source art is one hue from dark to
  light); then **CI4**; then **CI8**, each with RGBA5551 palettes.
  Intensity formats need no palette load and may use all 4 KiB of TMEM
  (CI formats leave 2 KiB for texels), so they also allow larger pieces
  per upload. Palette swaps used by a map become extra ramps or palettes,
  not extra images. Images are resampled to sizes the RDP tiles well
  (powers of two for anything that repeats) and split to fit TMEM. Shade
  is not baked: the renderer applies it per vertex. Anything else that
  can be decided once is decided in the cook, not on the cart.
- **Maps**: the world tables in the engine's in-memory layout, plus cooked
  render aids (per-sector triangulation, wall-to-sector adjacency, static
  tile set, bounds) and the game's extension records as opaque sections
  the engine hands to the game.
- Cooked output is keyed by (cook tool hash, source data hash, manifest)
  and cached under `$B64_WORK/content/<key>/`.

## 6. Code residency

As tr64: all program text except the boot path and the exception vectors
is linked at mapped addresses; one wired TLB entry maps the resident text.
Cold code is linked as **units** at fixed virtual addresses, kept in the
ROM, and loaded into 4 KiB frames on request (libdragon `tlbcode`).

Kernel mode (since a99f650, SDK dde6197a): `N64_TLBCODE` builds run with
Status KX, SX and UX clear. The M64 FPGA core (MiSTer-derived) does not
translate instruction fetches from 64-bit kseg2 when KX is set, and it
silently skips a TLBR while one of its own lookups is in flight (tr64
`docs/hw/m64-tlb.md`). So: the TLB refill vector is 0x80000000; PI and cart
addresses go through kseg1, never xkphys; unit load and unload invalidate
the caches by index for the unit's page colours; the exception frame is
`reg_block_t` (560 B) plus 32 ABI bytes, with BadVAddr saved at entry, and
`plat/n64/code.c` checks the unwinder's size against it; the TLB snapshot
repeats a skipped TLBR. ROMs built on the earlier SDK fault at the first
unit call on that core. `B64_ARES_HW=1` runs scenes on an ares built with
`tools/ares/hw-likeness.patch`, which reproduces the untranslated fetch
(the old ROMs fault there the same way).

Expected units **[EST]**: `init`; `front` (menus); `save`; one unit per
enemy family's AI; rarely used trigger and effect code; `dbg` (test builds
only). The list is settled when the code exists (M3).

Rules: a unit holds text and read-only data only; resident code calls a
unit only through `engine/code`'s dispatch table; a unit calls resident
code directly; no unit references another unit; load and unload happen at
one point of the frame; the cook proves per map that the units the map
needs fit the frame pool and the TLB. Hot code placement follows tr64
section 6.1 (`plat/n64/hot.ld`) once there is a frame worth measuring.
One exception (Main, 2026-12-06, for Shadow Warrior's save registry): a
game unit's read-only data may hold the addresses of functions in other
game units (their TLB addresses are fixed), to compare saved pointers with;
nothing may call, jump to or read through such a word. Executable sections
never reference another unit, and nothing references an engine unit;
`test/run/unit-refs.py` enforces this with a planted control.

Fit at map start and pause (CodeFit, 2026-12-05; Main approved). The
closure U is the units resident during play: `bake`, the map's enemy
families, and in any match `split` and `mp`. Rules:
- During a map load `split` and `bake` step aside (they hold no state and
  nothing calls them during a load; resident data never points into them,
  checked on the host) and come back at the end of the map start, so the
  start's peak is the game closure plus `gstart`.
- At every map start, on the host and the cart, a guard proves U plus the
  pause's units fits 32 frames: `front`, or `save` when they swap (U +
  max(front, save) <= 32), and fails naming the map and the need. A match's
  pause loads `front` only; a setting changed there is written at once by
  swapping `front` out and `save` in for the write, with pad input ignored.
- `front` and `save` are built at -Os (4 and 3 pages) with byte-identical
  saves.
- A game may declare one save unit of its own (Shadow Warrior's `gsave`,
  holding its save registry) through `game_declare`; Main 2026-12-06. It is
  loaded only while `save` is, and never with `front`: in single player the
  pause need is save + max(front, the game's save unit) (IntSw4 691beac;
  Blood keeps its rule). The guard
  (`engine/res/glue.c` `pause_need`) and `codefit.py` both take it from the
  declaration, so neither can miss it; Blood declares none and its numbers
  do not change. The game's save unit is built at -Os too, with a page
  budget no larger than `front`'s (SW: `gsave` at most 4 pages), so no
  map's need grows on any SW, TD or WT cart; codefit's control declares the
  unit one page too big and must fail.
  It counts only where a game save or load can happen (single player, and
  the online join decode if it loads the unit); a match's pause stays
  max(front, save), and the engine stops with a fatal error if the game's
  save unit is loaded during a split-screen or online match.
- `tools/cook/codefit.py` runs after every cart ROM link: every pack map in
  single player and in a match, plus the online-client rows; a planted
  overflow is its negative control. The bridge's custom-map proof adds the
  online-client rows.
- A game may also declare play units of its own (`game_decl_t.play_units`;
  Main 2026-12-06, Duke's `view` unit, 7 pages): code units its map start
  always puts in the closure because the view needs them every frame. They
  are counted in every map's closure and in the online-client rows, from
  the declaration, so codefit never has to guess them; Blood and SW
  declare none.
- The PC server's pool is unbounded: it never runs on a cart, and N64
  clients of a custom map are refused by the bridge's proof.

## 7. Renderer (outline)

The world is 2D sectors with heights: every frame the renderer builds
triangles from the live world tables (floors, ceilings and walls move,
pan and change shade during play), so geometry is generated, not cooked.

- Visibility: flood from the camera's sector through two-sided walls,
  clipping to the screen interval each opening leaves; sectors and sprites
  outside it are not submitted. The Z-buffer resolves the rest.
- Walls: one- and two-sided walls as quads with the texture alignment
  rules of `docs/specs/build-render.md`, tessellated where texture
  coordinates would exceed the RDP's range. Masked and translucent walls
  after the opaque pass.
- Floors and ceilings: the cook's convex polygons (3 to 10 corners) of each
  sector over its
  wall points, slopes applied at draw time; parallax skies as a
  background layer.
- Sprites: view-facing billboards, wall-aligned and floor-aligned quads;
  voxel models (64 KVX models on 58 tiles) are cooked into 8 view tiles
  each and drawn as billboards choosing the view nearest the camera's view
  axis, placed per `specs/build-render.md` 6.7 (D20).
- Shade and visibility: Build's shade value and distance darkening become
  vertex colour and fog; palette swaps select a palette; translucency is
  the RDP blender.
- 2D: status bar, weapon animations, text, menus as tile rectangles.
- Counts reported by every scene: triangles submitted, texture uploads,
  tile cache hits/misses/evictions, command bytes.
- The host back end consumes the same submissions, rasterises in software
  and writes the picture.

## 8. Engine and game

Three headers define the line:

- `include/b64/build.h`: the Build API. The world tables (`sector`,
  `wall`, `sprite` and their list heads, with the field names the public
  format documentation uses), sprite list maintenance, sector queries
  (which sector contains a point, floor and ceiling heights with slopes),
  collision (movement clipping, push-out, height range, hit scan, line of
  sight, near-tag search), integer math (sine table, angle, square root,
  scale and divide helpers, the engine random generator), tile metadata.
  Specified in `docs/specs/build-*.md`; implemented in `engine/world`.
- `include/b64/eng.h`: engine services the game calls: resources by name
  or id, sound and music requests, 2D drawing requests, view setup, input
  state, save buffer, log, fatal error.
- `include/b64/game.h`: what the engine calls: `game_init`,
  `game_map_start`, `game_tick(input)`, `game_view` (camera and per-sprite
  draw overrides), `game_draw_2d`, `game_state_hash`, `game_save` /
  `game_load`, `game_stop_info`.

`game/blood` is NBlood's game code ported to C99 file by file, keeping its
names so traces compare field by field: actors and AI, weapons, player,
triggers and the event queue, sequences, effects, level flow. NBlood's
renderer glue, menus, networking, editor support, console and its modern
extensions (`NOONE_EXTENSIONS`) are not ported; drawing goes through
`eng.h`. The whole game state lives in the `game state` pool and is hashed
field by field.

## 9. Verification

1. **Host first.** Every change is checked by host tests that run in
   seconds. The host build enforces the cart's memory and I/O limits.
2. **Scenes, not playthroughs.** A scene (`test/scenes/*.route`) names a
   map, a start state and at most 20 seconds of recorded input, with the
   observables to check: state hash, trace against an oracle fixture,
   picture, frame time, pool peaks. The engine boots straight into a scene.
3. **Cart runs are scenes on ares at 4 MiB**, through `test/run/ares.sh`.
4. **The oracle is NBlood built for the host inside the vault** with
   exporters added by `test/oracle/patches`: (a) per-tick state traces of
   the player, sprites and moving sectors for recorded input; (b)
   **recorded Build API calls**: inputs, the world state they ran against
   (map name plus tick) and outputs, for every collision and query
   function; (c) pictures from posed cameras. Fixtures go to
   `$B64_WORK/fixtures/` through key allowlists and contain numbers
   and pictures only.
5. **`engine/world` is tested against (b)**: each function replays its
   recorded calls and reports the fraction reproduced exactly. Exact is
   the target; a shortfall is reported with the failing cases, and the
   spec owner refines the spec from them. **`game/blood` is tested against
   (a)**: equal traces, or a first difference traced to a listed engine
   API difference.
6. **Pictures are judged by eye against (c)**, by the lead and by Main:
   same geometry, textures, shade, sprites; no holes. No pixel metric is a
   gate.
7. **A check must be able to fail**: every gate ships with a negative
   control through the production path.
8. **Wave discipline.** Agents in a concurrent wave work in their own
   worktrees and run only their own focused tests. The integrator merges
   and runs the gate set once.
   Milestone gate sets (`test/run/m*.sh --ares`) run only when a milestone
   is recorded, never as routine regression checks (user, 2026-11-19).
   Before a merge to `main` or a ROM delivery the check is the host gates
   (seconds), the cart scenes covering what changed, and for a ROM the
   campaign smoke (every map loads and runs on the cart against host
   hashes), one play check of the ROM itself, and the pad smoke of the
   delivered ROM file: `test/run/pad-smoke.sh ROM OUTDIR` (ares without
   the test harness, real key presses: START, menus, new game, walk, fire,
   pause; look at `OUTDIR/montage.png`), also with `B64_ARES_HW=1
   PAD_SMOKE_TIMEOUT=3000`. Every scripted scene drives the pad from route
   events under the harness, so only this check exercises the controller
   path a player uses (until df39ea3 every shipping ROM stopped on the
   title 4 s after boot, and no scripted check could see it).
   Preview ROMs (a branch the user wants to try before its merge set
   lands) go to the user's ROM folder as soon as they link and pass the size gate,
   named `build64-blood-<feature>-preview-<sha>.z64`; the pad smoke and
   the feature's scenes run on that same file afterwards and any failure
   is reported at once (user, 2026-12-01).
   Checks run on a byte-identical copy of the delivered file, never on
   the file in the user's ROM folder itself: ares writes save files (`.flash`, `.pak`)
   beside the ROM it runs, and those belong to the user.
9. **Performance numbers** come only from ares runs through the harness:
   emulated time, never host wall time.

## 10. Milestones and gates

Each gate passes on host and on ares at 4 MiB.

| | Milestone | Gate |
|---|---|---|
| M0 | Skeleton, wall, source readers, oracle, sizing | boot card at 4 MiB; pool table carved and enforced with a negative control; a test code unit loaded, called, unloaded; provcheck; the cook reads every map, tile, palette, sequence and sound of the data extract with no unexplained byte and writes the **sizing report** (per map: bytes each pool of 4.1 would hold); the oracle writes a state trace, API call fixtures and posed pictures for E1M1 |
| M1 | The world drawn: sectors, walls, slopes, skies, placed sprites, shade, palettes, tile cache | posed cameras on E1M1 and the sizing report's worst maps: pictures beside the oracle's, triangle and upload counts, cache behaviour, frame time on the cart |
| M2 | Build API (`engine/world`) and a walking player | API replay rates per function; player movement, view, doors and lifts in E1M1 from the pad; trace against the oracle over input windows; state hash equal on host and cart |
| M3 | The game: actors, AI, weapons, items, triggers, effects, level end; game code units | E1M1 completes from a route on host and cart; traces against the oracle; unit residency proved per map |
| M4 | Audio: effects, music stream | no underruns in scenes; cost measured on the cart |
| M5 | Front end: menus, HUD, messages, save, episode flow | menu routes; save round trip |
| M6 | Campaign: every map passes its scenes; mirrors and stacked sectors; cart fits 64 MiB; performance pass | whole-campaign run, once |
| M7 | Local multiplayer: 2-4 players on one console, co-op, BloodBath and teams, split screen (D23) | multiplayer sessions host = oracle and host = cart; 2- and 4-view frame times on every BloodBath map and the co-op set; pad smoke with four pads; menu routes for every mode |

### 10.1 Milestone record

**M0, passed 2026-11-18** at d7aecf6: `BUILD_DIR=$B64_WORK/builds/Main
test/run/m0.sh --ares`, the cook unit tests and the inventory, run by Main
on the merged tree; evidence under `$B64_WORK/evidence/m0/`.

| Check | Observed |
|---|---|
| Boot at 4 MiB (ares, Expansion Pak off) | boot card shown (viewed); host, cart, cart with Pak fitted and shipping cart state hash equal (`b84a49c7`); 2.6 s per cart run, whole gate 55 s |
| Pool table | 12 pools carved; nothing at or above `80400000`; 1,048,576 guard words above 4 MiB unchanged with a Pak fitted |
| Resident image | 122,616 B test build, 122,216 B shipping, against 655,360 B |
| Code units | `init` released after boot; `test` loaded, called, unloaded, reloaded; the unloaded call is reported as "code unit test not loaded" |
| Negative controls | pool one byte too small, unloaded unit, allocation after boot, write above 4 MiB, image row too small, missing map loader, hot order, formatter engines: each fails for its stated reason |
| Wall | vault behind a sub-uid; transcript audit PASS for every merged clean agent (Skel, CookTiles, CookMap), FAIL on a dirty agent's transcript as the positive control |
| Source formats | 13 specs; the cook reads 678 + 1,747 + 7 archive entries, 4,417 tiles (+92 add-on), 15 lookups, 941 effect records, 69 maps, 396 SEQ, 134 QAV with zero unexplained bytes; 173 of 179 stated quantities equal, the other 6 were errors in the specs, since corrected; census 3,193 cells equal |
| Triangulation | 22,348 sectors, 139,415 triangles over existing wall points; 22,344 exact covers, 22 sectors without interior, 4 approximate |
| Sizing | maps: `formats/sizing-maps.md` (map row raised to 560 KiB, D16); tiles and sound: `formats/sizing-tiles.md` (cart rows above) |
| Behaviour specs | Build API inventory (871 symbols, 202 the simulation depends on), world, sprite lists, math, tiles, collision, render, Blood view; a spec-only implementation of the collision functions reproduced 1,108,682 of 1,108,682 recorded calls |
| Oracle | NBlood 497385d headless in the vault; two fresh runs byte-identical; 5 snapshots, 22 functions x 20,000 probe calls each, three 600-tick traces, 24 posed pictures on E1M1, E2M7, CP09 |

What M0 changed in the design: the map row and sprite pool (D16); tiles
are CI4/CI8 keeping source palette indices, so a palette swap or shade
level is a palette, not a cooked image (intensity ramps qualified for 1,101
tiles but saved 26,864 B and 318 TMEM loads in total: they stay an option
only if cart measurements show palette loads cost frame time); the fire
texture is cooked as a loop; hit scans need resident opacity masks (O1).

Not covered: real hardware; anything drawn; Cryptic Passage maps in the
collision harness.

**M2, the simulation on the Build API, 2026-11-18** at d69b94d (game at
m3-game 893359d, engine/world at be0b46d). Run by GameLead and World,
re-run in part by Main on the merged tree.

| Check | Observed |
|---|---|
| `engine/world` against recorded oracle calls (host) | 1,108,682 of 1,108,682 (55 maps as loaded) and 2,200,000 of 2,200,000 (5 snapshots of the running game), every function 100%; negative control (moved walls) caught |
| `engine/world` on the cart | self-test scene at 4 MiB in test and shipping builds: 1,428 and 1,463 checks pass |
| Game port | 52 C99 files from NBlood's game code (`game/blood/PORT.md`), host and cart, no warnings |
| Traces, host, against the oracle | E1M1 walk, move, act: 601 of 601 records equal in every traced field and hash; off-by-one-tick control caught at tick 121 |
| Host against cart | E1M1 walk on ares at 4 MiB: state hash equal on all 601 lines, enemy families in code units loaded by the per-map closure (D18) |
| Unit closure | all 69 maps start; 12 oracle play sessions (9,000 ticks each) and 3 E1M1 inputs with the closure guard: 15 of 15; dropped-family control fails naming the unit |
| Memory | state row 234,368 of 262,144 B; CP09 map tables projected 515,472 B; image 652,440 of 655,360 B with the game (renderer buffers move to the new render row) |

Not covered: the 9,000-tick sessions compared against oracle traces (only
run under the guard); maps other than E1M1 on the cart; tick time on the
cart; the game drawn (M3).

**M6 gate run, 2026-12-01** at 0862b46 (merge set 11), run once by Main on
a frozen worktree; evidence `$B64_WORK/evidence/m6/Main/gates-0862b46/`.
Not yet passed: the frame-time target fails on 14 maps.

| Check | Observed |
|---|---|
| M0, M1, M4, M5 gate sets, host and ares at 4 MiB | all PASS (boot, pools, units; posed scenes and sheets; audio, 0 underruns; front end, save round trip, power-cut and corrupt-byte controls, options) |
| `engine/world` replay | all totals 100%; negative control noticed (27,367 of 63,228 calls differ) |
| Whole campaign on the cart, every tick (68 maps x 3,000 ticks) | loads 68/68, host = cart 68/68, host = oracle 68/68; every frame under 50 ms on 54 of 68 maps, under 33.3 ms on 17. Over 50 ms, mostly late in the session: e6m9 82.0 @2550, e2m4 65.9, e1m5 63.9, bb8 63.6, e4m6 61.8, e1m4 58.2, cp05 56.0, e6m6 55.9, cp03 54.8, cp08 53.9, cp04 53.5, e1m2 52.1, cpsl 50.8, e4m5 50.7. Most of them draw 280-400 texture uploads a frame (normal frames about 40); the 600-tick smokes that showed 68/68 never reach those ticks |
| E1M1 completion host = cart | not in this run (no make target); passed on set 12 (5c67d4b) through `test/run/trace.sh` |

From here, ROM smokes keep the 600-tick form for speed, and the full-cart
run is repeated before M6 is recorded as passed (LateFrames, m6-lateframes).

**Full-cart run at merge set 13**, m7-int-10 1039c02 (with M7, the code
units and the late-frame work), run by Int10, 2026-12-01; evidence
`$B64_WORK/evidence/m7/Int10/campaign/`. Loads 68/68, host = cart
68/68, host = oracle 68/68 (both negative controls caught); every frame
under 50 ms on **66 of 68** maps, under 33.3 ms on 18. Over 50 ms:
e6m9 53 frames (ticks 1330-1393 at 50.3-53.0 ms, 2546-2562, worst 62.6 @2562)
and cp05 9 frames (ticks 1241-1270, worst 53.1 @1270). cp05 is within the
user's acceptance of about 1% of frames over 50 ms on the geometry-bound
wide views (cp03, cp05, cp08). M6 is not recorded as passed while e6m9
misses; its fixes in flight are the tint skip (m6-tintskip cf94074) and
the occlusion tests (m8-occlwin).

**Play-loop baseline** (tick + draw, 4.2 as of 2026-12-02), main + LoopMetric's
logging (`m8-loopmetric` 6c255ef), 68-map 600-tick smoke on the cart,
hashing at 30-tick checkpoints; evidence
`$B64_WORK/evidence/m8/LoopMetric/smoke-6c255ef/`. Loads, host = cart
and host = oracle 68/68. Every loop within 33.3 ms on 17 maps, within 50 ms
on 40; 901 of 40,800 loops over 50 ms, 4,895 over 33.3. Worst: e4m5 85.2 ms
@594 (37.7 tick + 47.5 draw). The first tick after map start is the worst
loop on 24 maps; 7 maps go over 50 ms only there. Draw alone stays within
50 ms on all 68. The full 3,000-tick run is in progress; its first maps fail
on late ticks (e1m1 83.0 ms @2573 with a 55.5 ms tick, e1m4 87.7 @1777).
Full 3,000-tick run, same tree (evidence
`$B64_WORK/evidence/m8/LoopMetric/full-6c255ef/`): loads, host = cart
(30-tick checkpoints) and host = oracle 68/68. Every loop within 33.3 ms on
1 map (bb3), within 50 ms on 11; 7,106 of 204,000 loops over 50 ms (3,446
tick-dominated, 3,660 draw-dominated), 34,790 over 33.3. Worst loops mostly
between ticks 1,500 and 2,800: e2m4 142.5 ms @757 (98.1 tick + 44.4 draw),
e6m9 118.7 @2558 (60.3 + 58.3), e6m6 108.3, e2m3 108.0, cp08 105.5, e4m4
100.3. Draw alone within 50 ms on 64 of 68.
Merge set 14 (main 6fd9e2b, m8-int-12 43f87a5), full 3,000-tick run, timing
mode (evidence `$B64_WORK/evidence/m8/Int12/full-43f87a5/`): loads,
host = cart, host = oracle 68/68. First loop after a map load excluded
(4.2): every loop within 50 ms on 15 maps (11 before), within 33.3 on 3
(1); loops over 50 ms 7,090 -> 4,339 of 203,932, over 33.3 34,750 ->
29,167. First loops after a load: worst 67.3 ms, none over 100. Worst:
e2m4 124.5 @749 (78.3 tick + 46.2 draw), e6m9 102.2 (46.6 + 55.5), e2m3
100.4. Real-time play route: 0 underruns, worst loop 41.3 ms, none over 50.

## 11. Decisions

| # | Decision | State |
|---|---|---|
| D1 | Game logic is a C99 port of NBlood's `source/blood` (GPL-2.0), with NBlood built for the host as the oracle | user, 2026-11-18 (open implementations allowed; C99) |
| D2 | 4 MiB is a hard requirement checked by every gate | user, 2026-11-18 |
| D3 | Z-buffer kept; revisited in the performance pass | Main's choice; open to the user |
| D4 | Cart 3D back end: view transform, clipping and depth-band cuts on the CPU in integers; **projection on the RSP** in our own rspq overlay (`plat/n64/rsp_gpu.S`: per-lane reciprocal with two Newton steps, x/y/z/w, clamps) feeding libdragon's triangle setup on the RSP (included from the SDK, not copied); depth in three bands linear in 1/d (`design/render.md` 6.2); tiny3d is not linked (its s15.16 clip space lost near vertices: 0.3% error at depth 58). Measured for the RSP step (2026-11-19): CP03 t5 78.0 -> 70.7 ms, E1M1 p0 32.7 -> 29.3; screen x and y equal to the CPU path for all 472,655 posed vertices, depth within 1 | M1Lead 2026-11-18; Rsp 2026-11-19, from the measurements |
| D5 | Audio is mixed on the CPU in integers with the project's own 4-bit ADPCM (PlayStation-style filters, 16 samples in 9 bytes), output at **11,025 Hz** mono-mixed stereo; effects stored at 11,025 Hz (22,050 Hz sources low-passed and halved in the cook), music (the 8 CD tracks) at 11,025 Hz, all streamed except 3 resident samples; 8 voices. History: chosen over libdragon's RSP mixer with VADPCM on cost and SNR (2026-11-18); output rate lowered from 22,050 Hz on 2026-11-19 because audio was 20-24% of a combat frame: now 1.86 ms per 33 ms in the bench and 12% of the worst combat frame; content above 5.5 kHz (2.1% of the bench's energy) is lost; 6.8 MB of cart freed. MIDI music is not synthesised. Reopened 2026-12-02: audio is about 10% of the CPU on busy frames (3.7-7.5 ms per draw, 1.5-2 ms per tick; FrameProf); the user chose decode and mixing in RSP microcode, quality no worse than today (AudioRsp) | SndPerf, 2026-11-19, from the measurements; user, 2026-12-02: move to the RSP |
| D6 | The engine core is clean-room behind a Chinese wall; MIT | user, 2026-11-18 |
| D7 | No pixel matching: the picture is designed for the RDP (triangles, Z, CI textures, vertex shade, fog) and judged by eye against oracle pictures | user, 2026-11-18 |
| D8 | Native formats are designed for cart DMA (4.4) | user, 2026-11-18 |
| D9 | Implementation by Claude Opus 5.5 for every agent (user, 2026-11-18, after the default model and the GPT agents ran out of quota). Agents commit to their own branches when a piece builds and passes its checks; Main arranges one independent review per slice on working code, and before commit only for allocator, loader, paging and harness-verdict changes | user, 2026-11-18 |
| D10 | One engine, one build path: no separate experiments; the only build variant is the test flag | as tr64 D13 |
| D11 | One project host (12 cores, local ares); a second host was the source of the SDK, the fork and the reference projects only | Main's choice; open to the user |
| D12 | Data is cooked for the RDP: per tile the cheapest of I4/IA4/I8/IA8 with a fitted colour ramp, CI4, CI8, chosen by measured error. Tiles drawn on repeating surfaces are cooked to fit TMEM in one load (power of two, downscaled where needed) and drawn as wrapped polygons, not strips: E1M1 worst pose 79.2 -> 58.0 ms, polygons 1,038 -> 456, uploads 303 -> 123. Intensity formats measured on the cart against CI4 for the 19 qualifying E1M1 tiles: frame within 1 ms on every pose, fewer palette loads (44 against 50) and more texels per load; kept as the cook's default | user, 2026-11-18; measured by M1Lead |
| D13 | Sprite lists: the engine owns the sprite table and the list arrays and provides the standard list functions (`specs/build-sprites.md`). Since m6-gamereset b2dbcae Blood changes the lists only through them (discipline A: its InsertSprite, DeleteSprite, ChangeSpriteSect, ChangeSpriteStat call insertsprite, deletesprite, changespritesect, changespritestat; tail insertion and first-in first-out index reuse are the engine's, equal to what the game did, proved by the host gates). So engine/world keeps per sector a side list of sprites whose status the game declared passive (`build_sprite_passive_status`: never CSTAT_SPRITE_BLOCK or BLOCK_HITSCAN; Blood declares status 1, the effects), which getzrange, clipmove and hitscan walk; the game calls `build_sprites_restored()` after a save load; a host check build walks the full lists and stops on any skipped sprite that matches. Basis: 30% of E4M5's heaviest game tick was the sprite walk, 96.6% of visits effects | Main 2026-11-18; changed 2026-11-20 from WorldTick's measurement |
| D14 | The game runs as the oracle runs: NBlood's non-vanilla branches, modern extensions off, the sprite pool of D16, the real-time clock the simulation reads pinned to the tick clock, floating point in the simulation replaced by fixed point and listed in `test/oracle/README.md` when it changes a result | Main, 2026-11-18 |
| D15 | Tile animation frame selection for drawing is engine code; the rule variant is chosen by the game at start-up and the clock comes through the view call | Main, 2026-11-18 |
| D16 | Sprite pool 2048 on the cart and in the oracle (a job option there), carried as a field of the map pack so a map can raise it. Basis: worst file count 1,200; E1M1 traces identical at pool 4096 and 16384 with a peak of 487 live sprites; 4096 costs 105 KiB more in every map. Revisit with play peaks from the heaviest maps | Main, 2026-11-18 |
| D17 | **Nothing in the engine is wedded to the original engine's architecture or file formats.** The only fixed shapes are the Build API the ported game calls (`build.h` tables and functions, with oracle-exact results) and the game's own behaviour. Everything behind them (render data, visibility, geometry, tiles, masks, sound, resources, residency) is designed for the N64: cook whatever can be computed once (static sector geometry RDP-ready, per-wall texture constants, sector-to-sector visibility, light/shade), keep in RAM only what is touched every frame, and fetch the rest from the cart by DMA when needed. Cart DMA is fast and cheap to issue (about 5 MB/s, a 4 KiB piece in about 0.8 ms): a bounded synchronous read on a rare path (an opacity mask on a hit, an animation's frames when it starts) is acceptable; memory and CPU time per frame are the scarce things, and trading cart bytes and DMA for them is the default | user, 2026-11-18 |
| D18 | Exception to section 6's dispatch rule for the game's enemy families: resident data (AI state tables, sequence callbacks) may point at a family unit's functions, because the game asks the engine at map start to load every family the map can contain (its sprites plus every spawn and transformation path). The closure is proved per map on the host for all maps (a guard fails on any call into a family outside it) and an unloaded call stays a fatal "code unit X not loaded". Measured: 19 family files, 92,925 B text+rodata at -Os, worst case 23 pages | Main, 2026-11-18, on GameLead's measurement |
| D19 | Loading a save restores the saved state exactly: ticks after a load equal an uninterrupted run. The reference re-initialises actors and AI on load (enemies restart their AI states; some sprite flags change on a second round trip); the port does not, and `game/blood/PORT.md` section 7 lists it as a deliberate difference. The save holds the world tables, sprite lists and both generators, and the state hash covers them | Main, 2026-11-18 |
| D20 | Voxel models are cooked impostors: 8 orthographic views per model as ordinary tiles (568,352 B of texels for the campaign), drawn as angle-selected billboards. Measured: no frame-time difference against the flat tiles; place, size, orientation, colour and spin match the oracle's E1M4 pictures by eye; views can be up to about 15 degrees off | Main, 2026-11-19 |
| D21 | Draw distance is a render-only governor; the simulation never sees it. Surfaces are always drawn to 22,000 (the original's far plane, no fog there); sprites have their own reach (floor 8,192) and are cut first; past 22,000 the view widens up to 44,000 only while a whole-frame cost model (refitted per merge set, rms about 1.8 ms) predicts the frame plus its 90th-percentile error under 33.3 ms (30.7 ms), and gives the extension up within the frame that would exceed it; distant surfaces fade to the shade-63 colour. Far plane of the projection 327,680. Measured: CP03 123.4 -> 87.6 ms on its introduction (37ed179); the set-6 slowdowns on cp07, cp09, e3m8, e1m3 were the extension and were removed by the 2026-11-20 rules (FramePerf) The 22,000 surface floor stays even in frames over budget (user, 2026-12-01): on cp05, cp03 and cp08 about 1% of frames stay over 50 ms because of distant geometry rather than lose the distant library facade of cp03. | Main 2026-11-19, from RenderPerf's and FramePerf's measurements |
| D22 | Real-time play loop on the cart: the game ticks at 30 Hz on the clock; each loop runs the ticks that are due (at most 4, excess dropped and counted), serves cart reads and sound between back-to-back ticks (up to 4 ms each), starts another tick only if it ends within the 81 ms audio queue, then renders once; the pad is sampled at every vertical blank and each tick reads the samples due by its own time. Measurement scenes render every tick instead. Measured: play check voice underruns 27,818 -> 0 with the serving and the cap (PlayLoop, 8d23d83) | Main 2026-11-19, from PlayLoop's measurements |
| D23 | Local multiplayer (M7): 2-4 players, one pad each, co-op, BloodBath and teams, the game's own multiplayer rules as written plus: a frag limit (menu, default 20) and a time limit (menu, default off) for BloodBath and teams; no map rotation; saving disabled in multiplayer as in the original; when the sprite tables are full, the oldest gib pieces are removed. This is a safety net that play does not reach: in 4-player BloodBath sessions of 20,000 ticks with every weapon (350 and 331 deaths on bb1 and cpbb03) the original and the port stay equal on every tick, and extension records rise and fall between about 300 and 480 (why they fall was not measured), under the port's table (map records + 576); only an artificial loop of explosive deaths where no gib is ever damaged fills the port's table, after 83-110 deaths; the original, with 16,384 extension records, runs that loop until its 2,048-sprite pool is full and its own assertion ends the game, after 223-318 deaths (fixtures/mp/*-dm4-burst). Screen: 2 players top and bottom, 320x120 each, both views every frame at 30 Hz, a compact HUD per view, the draw distance shortened only when a frame runs over; 3-4 players in quarters, 160x120 each, all views every frame, a small HUD per view, and an adaptive draw distance: 8,192 while the frame has time, shrinking toward 4,096 with fog only in frames that would run over (user, 2026-12-01: fixed 4,096 lost whole rooms in E3M8 and E4M5; fixed 6,144 left 13-15 fps on the heaviest maps), accepting about 15-20 fps on the heaviest maps; the game ticks at 30 Hz in every mode. Basis: SplitMeasure (2 views mean 21 ms, 4 views 44 ms, about 3.6 ms fixed per view of which the full HUD is about 2 ms); MpGame (the port's game logic already runs N players; all per-player tables hold 8); OracleOp (the oracle replays 2-4 player sessions deterministically) | user, 2026-11-20 |
| D24 | No occlusion tests at collection: two designs measured and dropped (2026-12-01). Rejecting walls and flats outside the openings their sector was seen through, or under one pixel, was made exact on the host (check mode on the 68-map campaign and 19 scenes, zero pixels from rejected surfaces) but loses on the cart: cp03 t1 47.0 -> 66.3 ms, cp05 @1270 54.5 -> 68.2 ms (the tests' slope evaluations, 64-bit divides and the I-cache they displace cost about 22 ms). With the tests free (a host-made list replayed, annealed) the ceiling is -1.9 ms on cp03 t1 and -5.6 ms on cp05; a pixel-only test costs 3.9-4.5 ms and saves 3.5-4.8. Code placement alone moves these frames by 5-10 ms, so the I-cache, not the surface count, is the larger lever. The -1.9/-5.6 ms ceiling was set by Main's pinned-replay rule, which kept rejected surfaces listed and asking for tiles; never describing or listing them saved 9.3 / 13.5 ms against the same unannealed control. Reopened under rules: rejected surfaces not listed; zero pixels from them in check mode; picture differences traced to governor or texture stand-ins, stand-ins per map not above base; no 64-bit divides or per-crossing slope work; gate -5 ms annealed on cp03 t1 and cp05 @1270. The second design (OcclWin5: a crossing log in the flood, 32-bit window records, no slope work or 64-bit divides) rejected 48 of 85 no-pixel surfaces on cp03 t1 and 79 of 140 on cp05 @1270 with 0 bad pixels, but on the cart (cp03 t1, one unannealed placement) the tests cost 14.3 ms (flood +6.3, collect +8.4) and saved 7.9 (submit -4.7, collect -2.3): net +6.4 ms. Rejection itself is worth about 8 ms there; only a test that costs well under that (e.g. visibility decided at cook time) can collect it. Work kept in `$B64_WORK/evidence/m8/OcclWin/` and `.../OcclWin5/` | RenderNext, OcclWin 1-4; Main, from the measurements |
| D25 | Static/dynamic split under study (2026-12-01, StaticSplit, `m8-staticsplit` 1dbb100; evidence `$B64_WORK/evidence/m8/StaticSplit/`). Observed on 102 host runs (68 campaign sessions, 34 split routes): after map start 97.9% of sectors, 97.3% of walls and 97.2% of flat triangles never change geometry (e2m9 lowest, 60.2% of sectors); 80-82% also never change texture or shade. Estimated CPU saved by drawing static sectors from baked lists through the RSP: cp03 t1 about 30 ms, cp05 @1270 about 34, e6m9 @2562 about 20, e4m5 about 13, 4-view frames 11-12 **[EST]**; the RSP takes about 15 ms on cp03/cp05 (+-50%), IMEM needs a second overlay or a merged path, baked lists are made on the CPU when a sector enters a 128 KiB cache (no cart bytes; whole-map lists are 848 KB). Gates before any product code: (1) RSP microbenchmark within 2x of the model and the IMEM plan settled (RspBench); (2) prototype on cp03 t1 and cp05 @1270 saving at least 10 ms each, annealed; stop if the RSP becomes the bottleneck or overlay swaps cost over about 3 ms. The 128 KiB would come from the tile row (user decision when gate 2 passes). Gate 1 (RspBench, `m8-rspbench` 355de8d): measured 92-115 cycles/vertex, 232/drawn triangle, 3,511-7,164/clipped (1.3-2.3x the model); cp03 t1's static set 16.3 ms of RSP, cp05 @1270 14.0 ms; transform and projection exact (max error 0); IMEM: a 4,092 B draw overlay plus a 2,136 B clip overlay, 8.6-9.8 us per switch. Today's RSP path itself costs 8.1/9.4 ms on those frames, not the modelled 3.1/4.3, so the gate's limit (19.2 ms) was set too low; missed by 0.18 ms on cp03. Main's ruling: proceed to gate 2, which measures the whole frame (BakeProto). Gate 2 (BakeProto 1-3, `m8-bakeproto` f524d38, both trees annealed, stock ares 4 MiB; draw ms base -> prototype): cp03 t1 48.2 -> 34.5, cp05 @1270 53.0 -> 47.1 (-8.7 without that frame's 2.8 ms bake), e6m9 @2562 62.3 -> 46.8, e4m5 t591 47.0 -> 41.0, e1m1 p0 25.4 -> 24.8, 4-view e1m1 79.0 -> 76.1; uploads equal; pictures within one shade step on long receding surfaces. FAILED as written: cp05 short of -10 ms, and frames that bake are up to 15 ms slower (1.7-3.7 ms per newly baked sector); 176 KiB taken from the tile row raises cp05's stand-ins from 403 to 465 over 1,270 ticks | StaticSplit; Main. User (2026-12-02): continue: fix the bake hitches (per-frame bake cap, bake ahead in light frames, cheaper bake), the 176 KiB come from the tile row, re-gate on the full-run play-loop metric (4.2). Cooked lists (BakeFix, 2026-12-02): baked at cook time and streamed through `engine/io` (12.2 MB compressed for all maps; about 0.3 ms per sector against 1.7-3.7 ms to bake at runtime); annealed: cp03 t1 -14.7 ms, e6m9 @2562 -17.0, cp05 @1270 -12.2; 9-map smoke loops over 50 ms 459 -> 261; open: single-frame overshoots up to +4.5 ms and more stand-ins (BakeFix3). User (2026-12-02): the lists may use each cart's share of the cart space. Final round (BakeFix3, `m8-bakeproto` b18fc2b): lists made by the cook (`n64_pack.py --lists`, pack section 0x4000+m; 12,054,768 B for 68 maps: cart 1 6.77 MB, cart 2 5.29 MB), no runtime bake on the cart (a missing or mismatched list is drawn today's way), 128 KiB list cache from the tile row, frame-end work held to a measured 1 ms budget (worst 1.05-1.19 ms); annealed: cp03 t1 -13.1 ms, e6m9 @2562 -16.1, cp05 @1270 -11.2; 9-map smoke loops over 50 ms 474 -> 244, mean and worst loop lower on all 9; single frames up to +3.4 ms on three routes (layout and the smaller tile cache), stand-ins +14%. Main's ruling (2026-12-02): accepted for merge set 15; the remaining single-frame regressions are within the layout spread measured elsewhere (3-5 ms on e4m5) |
| D26 | Online play (user, 2026-12-03): a QuakeWorld-style client and server from the start, with no lockstep stage. The **server** is the host build run headless as the only authority. **Clients** send per-tick usercmds; the server sends delta-compressed snapshots (what is near each client, moved sector heights and wall points, the client's own player state) and sound and effect events; a client predicts only its own player's movement and interpolates the rest. **The N64 runs no network stack**: it talks to a bridge on the PC through SummerCart64 USB (PI registers and the 8 KiB buffer, polled, no cart interrupt; its own driver, not libdragon's `usb.c`, which buffers in the ROM window we use), and the bridge owns UDP, server address, NAT, reconnects and encryption. A **PC client** (SDL2 with an OpenGL back end for `b64/gpu.h`) speaks the same protocol. Research: `$B64_WORK/evidence/net/REPORT.md` (NetResearch). First milestone: an N64 on the SC64 (and ares with its SC64 USB emulation) exchanges per-tick messages with the headless server through the bridge (met 2026-12-03, NetLink, in ares). Placement (Main, 2026-12-03): the link, the client and server code and the game's online code (`game/blood/net.c`, reachable only through its `game_net_*` entry points, `docs/specs/blood-net.md` 6) live in the `net` code unit. Resident code calls `game_set_mode` and the thin map start through pointers the `net` unit hands out while it is loaded, with `code_is_loaded("net")` asserted at each call and the pointers cleared on unload, as D18 allows for enemy families. Design: `docs/design/net.md`, `net-qw.md` | user; Main |
| D27 | Expansion Pak display options and RSP submission (user, 2026-12-05, on RcpMeasure's M64 measurements, `m8-rcpmeasure`, `$B64_WORK/evidence/m8/RcpMeasure`). Measured on the M64: the CPU is the limit (38-90% of the loop mean, p95 85-98%), the RSP 8-18% and the RDP 12-21% busy; RDP time is 4-8 ms per frame, 75-89% of it per pixel; a busy RDP slows the CPU 0.2-0.3 ms per ms of overlap; CPU submission is 12-27 ms of the loop. Decisions: (1) with an Expansion Pak fitted, a RESOLUTION option offers 320x240 (default), 640x240 progressive, and 640x400 interlaced, stretched by the VI to fill the 4:3 screen (user, 2026-12-05: 640x400 replaces the first plan's 640x480 interlaced). On the M64 (HiRes4, `m8-hires-m64`) 640x400 runs 1.6-5.2 ms of loop mean slower than 320x240 on cp03, cp05, e6m9 and BB1 4-view, e6m9's worst frame is 89.5 ms. Its sound-effect warble was a stream read landing in a slot a queued RSP mix job had not yet consumed (present in every mode, worst at 640x400); fixed in `m8-hires` 71ee639 (HiRes5). On the M64 (2026-12-06, probe v3) every mode had 0 AI, stream and music underruns and 34 of 34 hashes equal, and the user heard no wobble and no gaps; the user then ruled that 640x400 ships **without** the experimental label. The frame buffers, Z buffer and a third frame buffer (the RDP draws while the next tick runs) live in the Pak's upper 4 MiB, the stock 4 MiB rows are unchanged, and without a Pak the option is not shown; the setting is saved, and falls back to 320x240 when the Pak is absent at boot. (2) RSP submission, revised by the user (2026-12-05) after the first RSP stage: P1 (building the frame's RDP records on the RSP) is kept only if it saves at least 1 ms of loop mean on cp03 or BB1 4-view on the M64 with no route slower; P2 is dropped; the CPU-only hot spots (tile binds, describe, collect, 2D) are cut on the CPU instead. Gates: every 4 MiB gate unchanged; Pak modes have their own scenes (ares with the Pak) and M64 timing | user; Main |
| D28 | Shadow Warrior is the second game (user, 2026-12-05), in this repository as `game/sw/` (GPL-2.0, ported from the 3D Realms source release, `docs/PROVENANCE.md` 5) on the same clean engine, started in parallel with Blood's remaining work. Scope: Shadow Warrior, Twin Dragon, Wanton Destruction, with online play and bots as for Blood. Data: the user's GOG Shadow Warrior Complete 2.0.0.7, extracted to `$B64_WORK/data/sw/` (SW.GRP 45.3 MiB: art 24.5, sounds 13.2, maps 4.2, cutscenes 2.5, voxels 0.7; Twin Dragon 16 maps, art 3.5, sounds 1.8 MiB; WT.GRP shares 612 of 698 entries with SW.GRP, 27.3 MiB its own; 13 OGG CD tracks, 59 MiB) **[data]**. Carts (user, 2026-12-05, on SwCook-2's cook of every map, `docs/formats/sizing-sw.md` on `m9-swcook`): **three carts**, Shadow Warrior, Twin Dragon and Wanton Destruction each on its own at full quality. Measured first: SW + Twin Dragon 66.8 MiB against the 64 MiB cart (art 23.3, music 15.4, drawing lists about 10.4 **[EST]**, sounds 8.0, cutscenes 4.7, maps 3.0), Wanton Destruction alone 54.4 MiB. No earlier N64 port found (GitHub and web search, 2026-12-05). Engine work beyond Blood is specified in `docs/specs/sw-*.md` (sim, view, cook, audio, static, net, save). Memory (user, 2026-12-06, on IntSw1's first SW cart link: resident image 1,028,808 B against the 720,896 B row, `game/sw` 525,809 B, engine and SDK 494,591 B): **Pak first**: SW is made fully playable with the Expansion Pak (display buffers in the Pak's upper 4 MiB, the image and tile rows grown in the lower 4 MiB; provisional `pools-sw.def`), the stock 4 MiB fit is worked on in parallel (data out of the image, per-weapon code units, a smaller tile row), and SW ships 4 MiB if it passes Blood's gates, otherwise it requires the Pak. Without a Pak a Pak-only build stops at boot with a message | user; Main |
| D29 | Front-end menu structure (user, 2026-12-06), one front end for every game. **Main menu:** NEW GAME, LOAD GAME, MULTIPLAYER, SETTINGS; the JOIN SERVER row leaves the main menu. **MULTIPLAYER:** SPLIT SCREEN (today's match setup) and ONLINE (today's join: the server browser on the cart, the address screen on the PC). ONLINE is shown dimmed and not selectable when there is no network link, with one line saying so. **SETTINGS:** three pages instead of one long list. VIDEO: TEXTURES, RESOLUTION (Pak only), SCREEN EDGE X, SCREEN EDGE Y, CROSSHAIR. AUDIO: FX, MUSIC. CONTROLS: LAYOUT, TURN, LOOK. The pause menu's options row opens the same SETTINGS. The settings record and its bytes do not change; settings are written as today (on leaving a page, by the front/save swap). New labels come from each game's UI section, with the cook supplying them. | decided |
| D30 | Duke Nukem 3D is the third game (user, 2026-12-06), in this repository as `game/duke/` (GPL-2.0, ported from the 3D Realms source release of 2003, `docs/PROVENANCE.md` 5) on the same clean engine and the same front end, with the same feature set as Blood and Shadow Warrior: saves, split screen, online play and bots. Data: the user's GOG Duke Nukem 3D: Atomic Edition 1.5 installer, extracted to `$B64_WORK/data/duke/` (`DUKE3D.GRP` 44,356,548 B, sha256 `5eaee377…`: 456 entries, 41 maps E1L1-E1L8 and E2-E4 L1-L11, ART 19.41 MiB, ANM cutscenes 9.95 MiB, VOC 6.63 MiB in 331 files, MAP 4.75 MiB, 42 MIDI songs 1.20 MiB, 158.7 min, CON scripts 0.22 MiB) **[data]**. No add-ons in that installer. One cart, Atomic E1-E4, expected to fit **[EST]**, measured when the cook exists. Engine work beyond Blood and SW is specified in `docs/specs/duke-*.md`, as for SW. | user; Main |
| D31 | On-cart MIDI music (user, 2026-12-06, for Duke, whose only music is MIDI). A clean engine sequencer plays Standard MIDI Files from the pack through a sample synth on the existing mixer, with a General MIDI instrument bank cooked from a permissively licensed soundfont (a few MiB on the cart). Written from the public MIDI 1.0, General MIDI and SoundFont 2 specifications. It also gives the Blood and Shadow Warrior shareware carts their MIDI music. Budgets (voices, CPU and RSP time per frame) are measured on ares and the M64 before it ships. | user; Main |

## 12. Open issues

| # | Issue | Owner | State |
|---|---|---|---|
| O1 | The simulation tests tile texels: a hit scan passes through transparent texels of face sprites and masked walls | cook + world leads | closed 2026-11-18 (D17): a whole-game 1-bit opacity store on the cart (4.75 MB for both tile sets), a direct-mapped cache of 64 B blocks in the map row filled by a synchronous read on a miss; results cannot depend on the cache. `world-replay` with the store bound: 53,388,757 texels and 5,305,282 API calls exact; E1M1 completion route host = cart = game harness for 4,440 ticks (31 misses in 53 queries) |
| O2 | Map row: the worst maps hold 8,002 walls (256 KiB at 32 B); 448 KiB was too small | Main | closed 2026-11-18: row 560 KiB, D16 |
| O3 | The game's own save stream is 187,455 B on E1M1 (game state tables at a 2048 sprite pool), more than any N64 save medium (FlashRAM 128 KiB, SRAM 32 KiB). M5 must save a difference against the map-start state the cart rebuilds from the pack, compacted, and measure it on the heaviest maps | M5 lead | closed 2026-11-18 (dc568a5): a save is the stream's difference against the map start the cart rebuilds (game_new + map load), coded with the engine's own LZ and range coder, in one of 2 FlashRAM slots of 3 sectors, power-cut safe (`formats/n64-save.md`). Measured: E1M1 0.7-1.4 KB; heavy maps (CP09, E1M6, E2M5, E3M1, 72 points) mean 28.2 KB, max 40.5 KB of the 49,024 B slot. The base must rebuild identically after any earlier game: `blood-trace --reset` (340 new games equal a fresh boot, a save loaded after another map) since 2f69d67 |
| O4 | Map row on CP09: world tables 407,568 B + game per-map tables 192,864 B exceeded 560 KiB | Main | closed 2026-11-18: rest positions only for walls that can move (game tables 107,904 B), GPU row 232 -> 192 KiB, map row 600 KiB; confirm with one measured CP09 load |
