# tools/layout: plat/n64/hot.ld from traced frames

`plat/n64/hot.ld` decides where the hot code and data sit in the VR4300's
caches (docs/design/render.md section 8): the I-cache is 16 KiB with
32-byte lines, the D-cache 8 KiB with 16-byte lines (write-back), both
direct mapped. The file holds three things these tools choose from
traced frames:

- the render window: the order of the functions the measured frame runs,
  after a fixed prefix (the frame-wait loop), at the start of `.text`;
- the `.sdata` pad: the D-cache set `.sdata` (then `.sbss`) starts on;
- the hot `.bss` block: its set and the order of its objects.

Every code change moves the I-window, so a tree is re-annealed before its
frame times are compared and when it is merged.

## One command

```
rtk tools/layout/hotld.sh TREE OUT
```

TREE is a worktree; its `plat/n64/hot.ld` is the starting point and is
rewritten in place. OUT is a scratch directory outside the repository
(for example `$B64_WORK/builds/<name>/layout`). The run
takes about an hour: ten traced scenes on the cache-trace ares (one slot at
a time; the campaign ones run up to tick 552), four window anneals and four
data anneals in parallel, a few game-build links.

Prerequisites (once per host):

- the cache-trace ares: `ARES_PATCH=trace tools/ares/build-hw.sh
  $B64_WORK/ares-trace` (the shared ares plus
  `tools/ares/trace.patch`; about 3 minutes);
- the posed play state's snapshot, `LAYOUT_PLAY_SNAP` (default
  `$B64_WORK/content/layout/t2070.snap`: E1M1's
  world as the campaign autopilot left it at tick 2070, 342 sprites; game
  data, never in the repository);
- the campaign pack and host reference (`MEASURE_PACK`, `MEASURE_REF`;
  required, no defaults: next section).

### The campaign pack and host reference

The campaign scenes (`LAYOUT_CAMP`, `LAYOUT_TICKS`) run through
`test/run/campaign.sh --pack MEASURE_PACK --reference MEASURE_REF`, and the
split scenes (`LAYOUT_SPLIT`) link with `LAYOUT_SPLIT_PACK` (default
`MEASURE_PACK`). `hotld.sh` checks all three before it traces anything and
stops naming the one missing; `trace.sh` (camp:, tick:, split: specs) and
`measure.sh` (unless `MEASURE_MAPS=` is empty) check theirs. There are no
defaults: both are scratch of the agent that made them, so make your own
from the tree you anneal, under your own `builds/<name>`:

- `MEASURE_PACK`: the 68 campaign maps cooked as `campaign.py` cooks them,
  in the pinned venv (`python3 -m tools.cook.venv` prints the cook's `env`
  arguments, settings then interpreter; docs/BUILDING.md 5). About 6
  minutes, 63 MB:

  ```
  export B64_COOK_VENV=$B64_WORK/builds/<name>/venv-cook
  mapfile -t cookpy < <(python3 -m tools.cook.venv)
  maps=$(python3 -c "import sys; sys.path.insert(0,'test/run'); import campaign; print(','.join(campaign.MAPS))")
  env "${cookpy[@]}" -m tools.cook.n64_pack --data $B64_WORK/data/blood --maps "$maps" \
    --art effect=rows:1 --game --tiles all --sound --ui --lists \
    -o $B64_WORK/builds/<name>/packs/camp.pack --report $B64_WORK/builds/<name>/packs/camp.json
  ```

- `MEASURE_REF`: the host reference of the same tree, `blood-host/camp`
  of `make blood-camp` (the game's host harness on the oracle sessions:
  `<map>.txt` and `<map>.hashes` per map; about 20 minutes). Copy it out of
  the build directory so a later gate run cannot change it:

  ```
  make -j4 BUILD_DIR=$B64_WORK/builds/<name>/g blood-camp
  cp -r $B64_WORK/builds/<name>/g/blood-host/camp $B64_WORK/builds/<name>/gref/camp
  ```

Then `MEASURE_PACK=.../packs/camp.pack MEASURE_REF=.../gref/camp
tools/layout/hotld.sh TREE OUT`.

Both packs must hold static lists (`--lists`, n64-pack.md 7): `hotld.sh`
and `trace.sh` refuse one that does not (`layout.py lists PACK...`, tested
by `tools/layout/tests.py` in `make unit`). A map with lists draws its
static sectors from them (engine/render/bake.c) and runs little of the
path that draws them otherwise; a frame traced without them trains the
window on code the cart's maps do not run. The posed scenes cannot have
lists (their packs are cooked from oracle snapshots, which `n64_pack.py`
refuses with `--lists`), so they train the window on the unlisted path
only; the route frames below balance them.

### Route frames (`LAYOUT_ROUTES`)

`route:NAME:FRAMES` (`trace.sh`; `hotld.sh` default `route-cp03:120,200
route-cp05:1200,1270 route-e6m9:2500,2550`, weight `LAYOUT_ROUTE_WEIGHT`
3) traces one-view play frames of `tools/layout/NAME.route` in the game
build with `MEASURE_PACK`, from `b64_render_frame` to `b64_tiles_stats`:
the campaign sessions of the console timing set (one render per tick,
inside the windows its PC samples were taken in), whose frames draw
through the lists. Each route is a build of its own (`place.c` takes up
to 8 builds).
The timing set's split-screen match is a split spec,
`split-bb1x4:FRAMES` (`tools/layout/split-bb1x4.route`: rcp.py's bb1x4,
one render per tick).

### Entries the anneal keeps (`LAYOUT_KEEP`)

`place.c` may drop any window entry. `LAYOUT_KEEP` (default the draw's
material and tile-use path: `gpu.o(.text.raw_close)`, `.text.texture`,
`.text.b64_gpu_material`, `tilecache.o(.text.b64_tile_use_info)`,
`(.text.use)`) names entries (by a part of their hot.ld line) that are
put in the window when it lacks them and are never dropped, only moved
(`PLACE_KEEP`).

### Weighting by the cart's samples (`LAYOUT_M64_STALL`)

The model counts every I-cache miss alike, but the frames it is trained on
are not the frames a console runs: on the M64 (D27 (2) profile, rcpprof
PC samples, run 9f689e61) 39% of the draw's samples fell on word 0 of a
32-byte line against 12.5% for an even spread (a fetch miss stalls the
sample on the line's first word), about 30% of the draw, and 37% of that
stall fell in sections the window then left out (r_bake_sector,
corner_back, bake_gpu_draw, b64_tile_use's split part, r_view_pair).
`m64weights.py stall MAP LOG...` turns a measurement build's samples
(`rcp.py parse` logs, that build's linker map) into each section's stall
in ms a frame, the mean over the logs: the word-0 samples beyond the
mean of words 1-7, leaving out sections of one line and the loops that
wait for the RSP, RDP or VI. With `LAYOUT_M64_STALL` naming that file,
the i step first runs `place` at the window as it is (`PLACE_SECTIONS`:
each section's modelled misses a frame over every traced frame), then
`m64weights.py weights` gives each section with at least 0.005 ms of stall
and 2 modelled misses a frame the weight (its stall / its misses) / (the
same over all such sections), held within 0.25 to 4 (`lay/weights.txt`);
the others keep 1. The anneal then counts a miss on a section's lines
that many times, so it is steered toward the sections whose console stall
the traces under-count. The stall file is of the build the samples were
taken on; sections renamed since keep weight 1.

The campaign build links with the tree's hot.ld as it is, so that hot.ld
must already pass the size gate: when a merge has pushed the image over
the row through the data pads (`layout.py blocks MAP pads`), first move
the `.bss` pad's constant in hot.ld so both builds' pads are small (the
trace says `no trace for camp:...` and names the campaign log's
`size_gate OVER` line). The trace step then starts from that hot.ld and
the d step chooses both pads again.

dsplit chooses the pads from the shipping build's `.data` end, but the
test build (`B64_TEST=1`) ends its `.data` elsewhere and is the larger
image: when no seed passes both, bound the pads by the test build. With
`layout.py blocks MAP game` of `OUT/game` and `OUT/game-test` giving the
two ends, `LAYOUT_MINPAD` = (test end - shipping end) mod 8192, rounded up
to 16, puts the test build's `.sdata` pad near 0; `LAYOUT_MAXPAD` =
MINPAD + R : MINPAD + R, with R the test build's room (712,704 less its
unpadded image), caps both of its pads; then `LAYOUT_STEPS=d` alone with
`OUT/hot-window.ld` copied back to the tree's hot.ld. On m8-netengine
(2026-12-04): ends 0x9e128 and 0x9f9b8, MINPAD 6288; MAXPAD 8176:8176 gave
15,557 transfers a frame and a test room of 184 B, 6800:7000 gave 15,706
and 1,432 B (kept).

### The play snapshot

`t2070.snap` (144,328 B) and `t2070.view` (`clock 8280 pose 579 28475
-15142 48496640 5898240 149`) are a host dump of the campaign autopilot's
E1M1 on the tree of m6-campaign 4726b67 (a newer tree's game can leave a
different world at that tick); host only, about two minutes (regenerated
byte-size and view line equal, 2026-11-30):

```
d=<scratch>/campwt; mkdir -p $d
git -C <repo> archive 4726b67 | tar -x -C $d
python3 tools/layout/snapdump.py $d
cd $d && B64_SNAPDUMP_CLOCK=8280 B64_SNAPDUMP=$B64_WORK/content/layout/t2070 \
  BUILD_DIR=<scratch build> B64_EVIDENCE=<scratch evidence> test/run/campaign.sh --maps e1m1 \
  --ticks 2075 --reference <a campaign host reference directory, blood-host/camp>
```

Steps (`LAYOUT_STEPS`, default `trace i d`; a later step alone reuses OUT):

1. **trace** (`trace.sh`, `TRACE_REPORT=0`): the tree's hot.ld as it is;
   I-lines and data accesses (`B64_XTRACE`) of the measured frame (entry of
   `b64_render_frame` to that of `b64_tiles_stats`) in the posed scenes'
   engine-only builds (`LAYOUT_POSED`: E1M1 poses 0, 4, 5; CP09 poses 0, 1,
   3; E2M7 pose 0; the play state) and in the game build's campaign scenes
   (`LAYOUT_CAMP`: CP03 ticks 3 and 12, CP05 314 and 334, E4M5 118 and 550;
   not the frames the set is judged on).
2. **i**: `layout.py prep2` puts both builds' `.text` sections on one index
   by hot.ld entry, in the order the link script gives them without hot.ld
   (`*(.text)` then `*(.text.*)`, files in link order, sections in header
   order, then crti's `.init` and `.fini`, which the script puts last;
   alignments from the objects), so a section taken out of the window is
   modelled where the linker puts it; prep2 stops when the model places any
   section of a traced build off that build's link. `place.c` anneals the
   window (`LAYOUT_ITERS` 150,000, seeds `LAYOUT_SEEDS`) against a cold-started
   direct-mapped I-cache model over both builds at once: game-only entries
   stay at the window's tail, so the engine-only build lacks nothing before
   them; a posed frame's misses count `LAYOUT_POSED_WEIGHT` (3) times, so
   the campaign's heavier frames do not buy their gain from the posed
   scenes. The seed with the fewest weighted misses wins; `emit2` writes it.
3. **d**: as before 2026-11-20: links the game build (`B64_GAME=blood`,
   `cart-blood.route`, `ROUTE_PAD=4096`: B64_ROUTE_EMBED, the most of a
   route an image embeds) to learn where its `.data` ends;
   `dsplit.c` (seeds `LAYOUT_DSEEDS`, `LAYOUT_DITERS` 12,000) chooses the
   `.sdata` pad (`LAYOUT_MINPAD`..`LAYOUT_MAXPAD`), the `.bss` pad and the
   hot objects' order over the posed E1M1, CP09 and play frames, the
   campaign frames and the split frames (each build's own object
   addresses), the rest of `.bss` moving after the block; the hot objects
   are hot.ld's block plus `LAYOUT_DEXTRA` (the render's per-frame state:
   r_split, gov_sprites, gov_hist, plane, asked, again, cur, kept, ahead,
   info, d2). The first seed (best first) whose game ROM passes every gate
   in the shipping build and in the test build (`B64_TEST=1`, `game-test/`:
   the image row holds both; the pads alone moved annealed test images
   8 KiB over it) is kept; when none does, hotld.sh says so, leaves the
   new window with the old pads and exits 1.

Game ticks (`LAYOUT_TICKS`, default `cp05:1269 e4m5:590 e2m4:747
e6m9:2561`, 0-based; `trace.sh tick:MAP:TICKS`, from `game_tick` to
`b64_render_frame`) join the window anneal with weight `LAYOUT_TICK_WEIGHT`
(1): world code thrashed itself in heavy ticks the render frames never
trained. A tick is 2-4M line records (about ten render frames), so the
anneal's time grows with each one (four: 15.4M records, about 4 hours).

OUT keeps `hot-before-*.ld`, `hot-window.ld`, `hot-after.ld`, the traces
(`x-*.bin`), the builds (`b/<scene>`, `camp/base-0`), the anneal logs
(`lay/`), `objects.txt`, `dsplit*.txt` and the game link (`game/make.log`).

### Validated and measured (main db590e4, 2026-11-20)

The model against traces of the built candidate: E1M1 pose 0 frame 20
7,288 modelled / 7,319 traced I-misses (main 7,768 / 7,775); CP03 tick 1
11,864 / 11,630 (main 17,707). On frames not trained on, the window takes
the I-misses a frame from 17.0-17.7k to 11.6-12.1k (CP03 t1-9), 17.3-19.4k
to 12.2-13.4k (CP05 t417-421), 25.6k to 17.4k (E4M5 t590), 20.0k to 15.6k
(E4M9 t531, a map not trained on), 16.9k to 14.3k (CPBB03 t5), 7.8k to
7.3k (E1M1 pose 0). Cart (stock ares, 4 MiB, campaign10 pack, worst frame
of 600 ticks; posed pose-max; same data addresses, image 708,776 B both):

| hot.ld | cp03 | cp05 | cpbb03 | e4m5 | e4m9 | E1M1 | CP09 | E2M7 | play |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| main db590e4 | 50.8 | 47.8 | 43.4 | 51.8 | 49.2 | 24.6 | 21.8 | 17.1 | 35.2 |
| campaign + posed x3 | 47.5 | 44.0 | 41.2 | 48.7 | 45.9 | 24.3 | 21.3 | 17.0 | 34.5 |

Measured and not kept: the window trained on campaign frames alone (cp03
48.5, e4m5 47.6, e4m9 45.2, but E1M1 26.9, play 37.4), and a model that
took the rest of `.text` in the traced link's order (it mispredicted every
posed frame: E1M1 frame 20 7,641 modelled, 10,766 traced).

### Reproduced

`main`'s hot.ld at 88dca75 is Int6's anneal of 5061a0d (1b0d3ba). The
pipeline as moved into the repository (64b7489, posed frames only,
`anneal.c`) gives it byte for byte from an export of 5061a0d with
`LAYOUT_MINPAD=512 LAYOUT_MAXPAD=688 LAYOUT_DSEEDS=2` (window 52,880
modelled misses over the seven frames; data 11,158 transfers a frame,
`.sdata` pad 608 B, `.bss` pad 224 B; Int6 chose MAXPAD 688 and seed 2 by
hand). `place.c` replaced `anneal.c` on 2026-11-20.

## Measuring

```
rtk tools/layout/measure.sh TREE OUT       # frame times, OUT/summary.txt
rtk tools/layout/trace.sh TREE OUT SPEC... # cache traces and where the misses come from
```

`measure.sh` runs the set a hot.ld is judged on, on stock ares at 4 MiB:
the posed scenes (pose-max of every pose of E1M1, CP09, E2M7, and the play
state) and the campaign's worst frame over the first 600 ticks of CP03,
CP05, CPBB03, E4M5 and E4M9 (`test/run/campaign.sh` over
`MEASURE_PACK`). Two hot.lds are compared only with everything else equal
(same tree, same pack).

`trace.sh` traces chosen frames on the cache-trace ares with `B64_XTRACE`
(I-lines and data accesses in one stream, in program order) and runs
`misses.py` on each: per frame and per phase (setup, flood, collect, sort,
submit by item kind, through openings, the 2D layer, frame end, the audio
and I/O pumps) the misses of the direct-mapped caches, of a fully
associative LRU cache of the same size (compulsory plus capacity: what
placement cannot remove) and the first touches, and the pairs of functions
(or data objects, pools, stack kilobytes) that evict each other. SPEC is
`posed:SCENE:FRAMES`, `camp:MAP:FRAMES` (campaign render frame t+1 draws
tick t) or `split:NAME:FRAMES` (a local match's play scene,
`tools/layout/NAME.route`, in the game build with `LAYOUT_SPLIT_PACK`, a
pack holding the BloodBath maps; FRAMES its split frames, each traced from
`b64_render_views`: every view's world, the views' 2D layers, the frame's
end). `hotld.sh` adds `LAYOUT_SPLIT` (default `split-bb1-4:100
split-bb1-2:250`, weight `LAYOUT_SPLIT_WEIGHT` 1) to the window anneal: in
a 4-view BB1 frame the 2D layers took 4,753 I-misses (conflicts 2,984:
`lookup` against `eng_rotatesprite`, `flush` against `b64_gpu_rects`)
while `draw2d.o` sat outside the window (SplitPerf, 2026-12-01).

## Other tools

`dsplit.c` also models the rest of `.bss` moving with the hot block (dsplit
"rest" lines from `layout.py rest`), a pad-sum limit (`MAXPAD:SUM`) and one
placement's cost (ITERS 0); `layout.py dtrace` turns an XTRACE into its
data trace. Trained on campaign frames with seven more hot objects (again,
asked, cur, kept, info, d2, gov_hist) it modelled 27.2k -> 23.5k transfers
a frame on frames not trained on (main 88dca75). In `hotld.sh` since
m7-engine d639362 (SplitPerf4, 2026-12-01): left outside the block, those
objects followed the grown `.bss` onto the sets of the stack's hot
kilobyte (0x3ff400), and CP03 tick 1 took 3,900 more D-misses and 2,500
more write-backs than 4fbe608 (`trace.sh camp:cp03:2`); with them in the
block (worst frame, stock ares, campaign11 pack) CP03 48.7 -> 46.1 ms, E4M5
49.6 -> 47.6, E1M1 26.4 -> 25.4, CP09 22.1 -> 21.6, E2M7 17.2 -> 17.0,
play 42.8 -> 42.7. `place.c` with `PLACE_DUMP=k` and ITERATIONS 0
prints every section's modelled address in build k (to check a link).

## The cache-trace ares

`tools/ares/trace.patch` on the shared ares (built by
`tools/ares/build-hw.sh` with `ARES_PATCH=trace`); with none of these set
no trace file is opened. Environment, read at power-on:

- `B64_ITRACE_START`, `B64_ITRACE_STOP` (hex, low 32 bits of a virtual
  address), `B64_ITRACE_FRAMES` (comma list, ascending, 0-based): a frame
  is traced from the entry of START to the entry of STOP; frames count the
  entries of START outside a traced frame.
- `B64_ITRACE=FILE`: every 32-byte I-line entered (u32 virtual address,
  0xffffffff before each frame).
- `B64_DTRACE=FILE`: D-cache fills (line) and write-backs (line | 1), each
  with the PC (u32 pairs).
- `B64_ATRACE=FILE`: every cached data access (physical 16-byte line | 1
  for a write; repeats of a line are one record).
- `B64_XTRACE=FILE`: I-lines and data accesses (line | 2, | 1 for a write)
  in one stream.
- `B64_DIAG_NO_ICACHE`, `B64_DIAG_NO_DCACHE`: no miss penalty (bounds,
  never frame times).

The emulator's caches are the VR4300's: misses cost 48 cycles (I) and 40
per transfer (D) at 93.75 MHz, about 0.5 and 0.43 microseconds.
