#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Re-anneal a tree's plat/n64/hot.ld (tools/layout/README.md): trace frames
# of the game build's campaign scenes and of the posed scenes on the
# cache-trace ares, anneal the render window's order against the I-cache
# model over both builds (place.c), place the .sdata pad and the hot .bss
# block against the D-cache model over the posed frames (dsplit.c), rewrite
# the hot.ld in place, then link the game ROM with it and check its image.
#
#   tools/layout/hotld.sh TREE OUT
#
# TREE: a worktree (its hot.ld is the starting point and is rewritten; its
# Makefile, cook and test/run are used). OUT: a scratch directory outside
# the repository (builds, traces, anneal results, logs). Runs one ares at a
# time through TREE/test/run/ares.sh and make -j4.
# Env (defaults):
#   LAYOUT_ARES   $B64_WORK/ares-trace/build/desktop-ui/ares
#                 (ARES_PATCH=trace tools/ares/build-hw.sh $B64_WORK/ares-trace)
#   LAYOUT_CAMP   "cp03:4,13 cp05:315,335 e4m5:119,551" (campaign frames: render frame t+1 draws tick t)
#   LAYOUT_POSED  "e1m1:20,180,220 cp09:20,60,140 e2m7:20 play:20"
#   LAYOUT_POSED_WEIGHT 3 (a posed frame's misses count this many times)
#   LAYOUT_SPLIT  "split-bb1-4:100 split-bb1-2:250" (split frames of local
#                 matches, tools/layout/NAME.route, game build; trace.sh)
#   LAYOUT_SPLIT_WEIGHT 1, LAYOUT_SPLIT_PACK (default MEASURE_PACK)
#   LAYOUT_ROUTES "route-cp03:120,200 route-cp05:1200,1270 route-e6m9:2500,2550"
#                 (one-view play frames of the M64 timing set's sessions,
#                 tools/layout/NAME.route, game build with MEASURE_PACK; trace.sh)
#   LAYOUT_ROUTE_WEIGHT 3
#   LAYOUT_M64_STALL  (optional) a console's I-fetch stall per section
#                 (m64weights.py stall): the window anneal weights each
#                 section's misses by it (README "Weighting by the cart's samples")
#   LAYOUT_KEEP   "gpu.o(.text.raw_close) gpu.o(.text.texture) gpu.o(.text.b64_gpu_material)
#                 tilecache.o(.text.b64_tile_use_info) tilecache.o(.text.use)" (the
#                 window entries the anneal never drops, put in when absent:
#                 place.c PLACE_KEEP; the draw's material and tile-use path)
#   LAYOUT_TICKS  "cp05:1269 e4m5:590 e2m4:747 e6m9:2561" (late heavy ticks; a tick is
#                 2-4M I-line records, about ten render frames: anneal time grows with them)
#                 (campaign game ticks, 0-based, game build: game_tick to
#                 b64_render_frame; trace.sh tick:MAP:TICKS)
#   LAYOUT_TICK_WEIGHT 1 (a tick's misses count as a campaign frame's)
#   LAYOUT_PACKS  OUT/packs (posed packs, cooked by TREE's cook when missing)
#   LAYOUT_PLAY_SNAP  $B64_WORK/content/layout/t2070.snap
# Required for the trace step when LAYOUT_CAMP, LAYOUT_TICKS, LAYOUT_SPLIT or
# LAYOUT_ROUTES is not empty (no defaults; README "The campaign pack and host
# reference"; both packs must hold static lists, layout.py lists):
#   MEASURE_PACK  the campaign pack (the 68 maps, cooked in the pinned venv)
#   MEASURE_REF   the campaign host reference (blood-host/camp of make blood-camp)
# Optional:
#   LAYOUT_ITERS 150000, LAYOUT_SEEDS "31 32 33 34" (window anneal)
#   LAYOUT_DITERS 12000, LAYOUT_DSEEDS "1 2 3 4" (data placement)
#   LAYOUT_MINPAD 0, LAYOUT_MAXPAD 1024 (bytes of the .sdata and .bss pads)
#   LAYOUT_DEXTRA (the render's per-frame .bss objects the hot block takes
#                 besides its own; OBJ:SYMBOL, layout.py objects)
#   LAYOUT_STEPS "trace i d" (a later step alone reuses OUT's traces)
set -euo pipefail
[[ $# == 2 ]] || { echo "usage: hotld.sh TREE OUT" >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TREE="$(cd "$1" && pwd)"
mkdir -p "$2"; OUT="$(cd "$2" && pwd)"
case "$OUT/" in "$TREE"/*) echo "hotld: OUT must be outside the tree" >&2; exit 2;; esac
HOT=$TREE/plat/n64/hot.ld
CAMP=${LAYOUT_CAMP-cp03:4,13 cp05:315,335 e4m5:119,551}
POSED=${LAYOUT_POSED-e1m1:20,180,220 cp09:20,60,140 e2m7:20 play:20}
SPLIT=${LAYOUT_SPLIT-split-bb1-4:100 split-bb1-2:250}
ROUTES=${LAYOUT_ROUTES-route-cp03:120,200 route-cp05:1200,1270 route-e6m9:2500,2550}
TICKS=${LAYOUT_TICKS-cp05:1269 e4m5:590 e2m4:747 e6m9:2561}
PACKS=${LAYOUT_PACKS:-$OUT/packs}
export TMPDIR=$OUT/t
mkdir -p "$OUT/bin" "$TMPDIR"
STEPS=" ${LAYOUT_STEPS:-trace i d} "
step() { [[ $STEPS == *" $1 "* ]]; }
# Checked before anything is traced: the campaign scenes run after the posed ones.
if step trace && [[ -n $CAMP$TICKS$SPLIT$ROUTES ]]; then
 export LAYOUT_SPLIT_PACK=${LAYOUT_SPLIT_PACK:-${MEASURE_PACK:-}}
 need() {
  [[ -n ${!1:-} ]] && test "$2" "${!1}" && return 0
  echo "hotld: set $1 to $3 (now '${!1:-}'): MEASURE_PACK and MEASURE_REF are required when LAYOUT_CAMP," \
   "LAYOUT_TICKS, LAYOUT_SPLIT or LAYOUT_ROUTES is not empty (tools/layout/README.md, \"The campaign pack and host" \
   "reference\")" >&2
  exit 2
 }
 need MEASURE_PACK -f "the campaign pack file"
 need MEASURE_REF -d "the campaign host reference directory (blood-host/camp of make blood-camp)"
 need LAYOUT_SPLIT_PACK -f "a pack file holding the BloodBath maps (default MEASURE_PACK)"
 python3 "$HERE/layout.py" lists "$MEASURE_PACK" "$LAYOUT_SPLIT_PACK" ||
  { echo "hotld: cook the measure packs with --lists (README \"The campaign pack and host reference\")" >&2; exit 2; }
fi
cp "$HOT" "$OUT/hot-before-${LAYOUT_STEPS:-trace i d}.ld"
cc -O2 -std=c99 -Wall -o "$OUT/bin/place" "$HERE/place.c" -lm
cc -O2 -std=c99 -Wall -o "$OUT/bin/dsplit" "$HERE/dsplit.c" -lm
L="python3 $HERE/layout.py"
xname() { echo "$OUT/x-${1%%:*}-$(echo "${1#*:}" | tr , -).bin"; }

# Trace (the tree's hot.ld as it is): I-lines and data accesses in one stream.
if step trace; then
 specs=()
 for s in $POSED; do specs+=("posed:$s"); done
 for s in $CAMP; do specs+=("camp:$s"); done
 for s in $SPLIT; do specs+=("split:$s"); done
 for s in $ROUTES; do specs+=("route:$s"); done
 for s in $TICKS; do specs+=("tick:$s"); done
 rm -rf "$OUT/camp"
 TRACE_REPORT=0 LAYOUT_PACKS=$PACKS "$HERE/trace.sh" "$TREE" "$OUT" "${specs[@]}"
fi

# I: the window's order over the game build (campaign frames) and the posed
# test build; the seed with the fewest weighted misses wins.
if step i; then
 lay=$OUT/lay; rm -rf "$lay"; mkdir -p "$lay"
 traces=()
 for s in $CAMP; do traces+=("0:$(xname "$s")"); done
 for s in $TICKS; do traces+=("0*${LAYOUT_TICK_WEIGHT:-1}:$(xname "tick-$s")"); done
 for s in $POSED; do traces+=("1*${LAYOUT_POSED_WEIGHT:-3}:$(xname "$s")"); done
 maps=("$OUT/camp/base-0/build64.map" "$OUT/b/e1m1/build64.map")
 for s in $SPLIT; do traces+=("${#maps[@]}*${LAYOUT_SPLIT_WEIGHT:-1}:$(xname "$s")"); maps+=("$OUT/b/${s%%:*}/build64.map"); done
 for s in $ROUTES; do traces+=("${#maps[@]}*${LAYOUT_ROUTE_WEIGHT:-3}:$(xname "$s")"); maps+=("$OUT/b/${s%%:*}/build64.map"); done
 $L prep2 "$HOT" "$lay" "${maps[@]}" -- "${traces[@]}"
 if [[ -n ${LAYOUT_M64_STALL:-} ]]; then
  # each section's modelled misses a frame at the window as it is, then its weight
  PLACE_SECTIONS="$lay/misses.txt" "$OUT/bin/place" "$lay" 0 1 >/dev/null 2>"$lay/place-misses.log"
  python3 "$HERE/m64weights.py" weights "$LAYOUT_M64_STALL" "$lay" "$lay/misses.txt"
 fi
 seeds=${LAYOUT_SEEDS:-31 32 33 34}
 keep=${LAYOUT_KEEP-gpu.o(.text.raw_close) gpu.o(.text.texture) gpu.o(.text.b64_gpu_material) tilecache.o(.text.b64_tile_use_info) tilecache.o(.text.use)}
 for seed in $seeds; do
  PLACE_KEEP=$keep "$OUT/bin/place" "$lay" "${LAYOUT_ITERS:-150000}" $seed >"$lay/order$seed.txt" 2>"$lay/place$seed.log" &
 done
 wait
 grep -h "^start\|^best" "$lay"/place*.log
 best=$(for seed in $seeds; do echo "$(awk '/^best/{print $3}' "$lay/place$seed.log") $seed"; done | sort -n | head -1 | awk '{print $2}')
 echo "I: seed $best"
 $L emit2 "$lay" "$lay/order$best.txt" "$HOT"
fi

# D: the shipped game build's .data end with the new window; the hot .bss
# objects (hot.ld's block and LAYOUT_DEXTRA) of the posed E1M1 build, the
# rest of its .bss moving after them; its E1M1, CP09 and play frames, the
# campaign frames and the split frames (each build's own object addresses).
# Seeds are tried best first; the first whose game image passes every gate,
# in the shipping build and in the test build (B64_TEST=1: the image row
# holds both, include/b64/pools.def), is kept.
# The route pad is B64_ROUTE_EMBED (b64/route.h): no image embeds more of
# a route; a longer one is read from the ROM.
step d || exit 0
DEXTRA=${LAYOUT_DEXTRA-engine/render/render.o:r_split engine/render/render.o:gov_sprites engine/render/render.o:gov_hist
 engine/render/render.o:plane engine/render/render.o:asked engine/render/geom.o:again engine/render/walls.o:cur
 engine/render/flats.o:kept engine/render/sprites.o:ahead engine/render/sprites.o:info engine/render/draw2d.o:d2}
g=$OUT/game; mkdir -p "$g"
game() {
 local b=$g t=0
 [[ $1 == test ]] && b=$g-test t=1
 mkdir -p "$b"
 make -C "$TREE" --no-print-directory -j4 rom BUILD_DIR="$b" B64_GAME=blood B64_TEST=$t SCENE=test/scenes/cart-blood.route \
  ROUTE_PAD=4096 B64_PACK="$PACKS/e1m1.pack" >"$b/make.log" 2>&1 \
  || { [[ $1 == layout && -s $b/build64.map ]] && return 0; grep -E "error|Error|undefined|FAIL|OVER" "$b/make.log" | head -5; return 1; }
 grep -h "size_gate\|^hot" "$b/make.log" | sed "s/^/B64_TEST=$t: /" || true
}
game layout
read -r gdata gsize < <($L blocks "$g/build64.map" game)
# shellcheck disable=SC2086
objects() { { echo "sdata $($L blocks "$1/build64.map" test)"; $L objects "$1/build64.map" "$1/build64.elf" "$HOT" $DEXTRA; } >"$2"; }
objects "$OUT/b/e1m1" "$OUT/objects.txt"
echo "game .data end $gdata, .sdata+.sbss $gsize; traced $(head -1 "$OUT/objects.txt")"
$L rest "$OUT/b/e1m1/build64.map" "$OUT/objects.txt" >>"$OUT/objects.txt"
dtraces=()
for s in $POSED; do
 case ${s%%:*} in e1m1|cp09|play) x=$(xname "$s"); $L dtrace "$x" "${x%.bin}.d" >/dev/null; dtraces+=("${x%.bin}.d");; esac
done
if [[ -n $CAMP ]]; then objects "$OUT/camp/base-0" "$OUT/objects-camp.txt"; fi
for s in $CAMP; do x=$(xname "$s"); $L dtrace "$x" "${x%.bin}.d" >/dev/null; dtraces+=("$OUT/objects-camp.txt:${x%.bin}.d"); done
for s in $SPLIT; do
 x=$(xname "$s"); objects "$OUT/b/${s%%:*}" "$OUT/objects-${s%%:*}.txt"
 $L dtrace "$x" "${x%.bin}.d" >/dev/null; dtraces+=("$OUT/objects-${s%%:*}.txt:${x%.bin}.d")
done
seeds=${LAYOUT_DSEEDS:-1 2 3 4}
for seed in $seeds; do
 "$OUT/bin/dsplit" "$OUT/objects.txt" "$gdata" "$gsize" "${LAYOUT_MINPAD:-0}" "${LAYOUT_MAXPAD:-1024}" "${LAYOUT_DITERS:-12000}" $seed \
  "${dtraces[@]}" >"$OUT/dsplit$seed.txt" &
done
wait
cp "$HOT" "$OUT/hot-window.ld"
for seed in $(for s in $seeds; do echo "$(head -1 "$OUT/dsplit$s.txt" | awk '{print $5}') $s"; done | sort -n | awk '{print $2}'); do
 echo "D: seed $seed: $(head -1 "$OUT/dsplit$seed.txt")"
 cp "$OUT/hot-window.ld" "$HOT"
 $L demit "$OUT/dsplit$seed.txt" "$HOT"
 if game final && game test; then
  cp "$HOT" "$OUT/hot-after.ld"
  echo "hotld: wrote $HOT"
  exit 0
 fi
done
cp "$OUT/hot-window.ld" "$HOT"
echo "hotld: no seed's shipping and test (B64_TEST=1) images both pass the image row; $HOT has the new window and the old data pads" >&2
exit 1
