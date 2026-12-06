#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Cache traces of chosen frames of a tree on the cache-trace ares, and where
# their misses come from (misses.py), tools/layout/README.md.
#
#   tools/layout/trace.sh TREE OUT SPEC...   -> OUT/x-<name>.bin, OUT/x-<name>.txt
#
# SPEC: posed:SCENE:FRAMES (SCENE e1m1|cp09|e2m7|play; FRAMES the renders to
# trace, 0-based: a pose is held 40 frames, frame 20 of pose k is 40k+20) or
# camp:MAP:FRAMES (a campaign scene; render frame t+1 draws game tick t) or
# tick:MAP:TICKS (a campaign scene's game ticks, 0-based: each traced from
# the entry of game_tick to that of b64_render_frame; b64_play_tick is
# inlined, its entry never runs) or
# split:NAME:FRAMES (tools/layout/NAME.route, a local match's play scene in
# the game build with LAYOUT_SPLIT_PACK; FRAMES its split frames, each traced
# from b64_render_views: every view's world and 2D layer) or
# route:NAME:FRAMES (tools/layout/NAME.route, a one-view play scene in the
# game build with MEASURE_PACK; FRAMES its render frames, from
# b64_render_frame).
# FRAMES: comma list, ascending. Each trace runs from the entry of
# TRACE_START (default b64_render_frame: the measured frame) to that of
# TRACE_STOP (default b64_tiles_stats).
# Env: LAYOUT_ARES, LAYOUT_PACKS, LAYOUT_PLAY_SNAP, LAYOUT_SPLIT_PACK as
# hotld.sh; MEASURE_PACK, MEASURE_REF (required by camp: and tick: specs,
# no defaults; route: needs MEASURE_PACK) as measure.sh; TRACE_REPORT=0
# skips misses.py. The game build's packs must hold static lists (layout.py
# lists): a frame without them trains the window on code the cart's maps do
# not run.
set -euo pipefail
work=${B64_WORK:-$HOME/work/build64}
[[ $# -ge 3 ]] || { echo "usage: trace.sh TREE OUT SPEC..." >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TREE="$(cd "$1" && pwd)"
mkdir -p "$2"; OUT="$(cd "$2" && pwd)"
shift 2
case "$OUT/" in "$TREE"/*) echo "trace: OUT must be outside the tree" >&2; exit 2;; esac
ARES=${LAYOUT_ARES:-$work/ares-trace/build/desktop-ui/ares}
PACKS=${LAYOUT_PACKS:-$OUT/packs}
SNAP=${LAYOUT_PLAY_SNAP:-$work/content/layout/t2070.snap}
SPLIT_PACK=${LAYOUT_SPLIT_PACK:-${MEASURE_PACK:-}}
NM=${N64_GCCPREFIX:-$HOME/sdks/mips64-toolchain}/bin/mips64-elf-nm
export TMPDIR=$OUT/t
mkdir -p "$PACKS" "$TMPDIR"
addr() { $NM "$1" | awk -v s=$2 '$3==s{print substr($1,length($1)-7)}'; }
need() {
 [[ -n $2 ]] && test "$3" "$2" && return 0
 echo "trace: set $1 to $4 (now '$2'; tools/layout/README.md, \"The campaign pack and host reference\")" >&2
 exit 2
}
listed() { python3 "$HERE/layout.py" lists "$1" || { echo "trace: $2 $1 has no static lists" >&2; exit 2; }; }
for spec in "$@"; do
 case ${spec%%:*} in
  camp|tick) need MEASURE_PACK "${MEASURE_PACK:-}" -f "the campaign pack file"
   need MEASURE_REF "${MEASURE_REF:-}" -d "the campaign host reference directory (blood-host/camp of make blood-camp)"
   listed "$MEASURE_PACK" MEASURE_PACK ;;
  route) need MEASURE_PACK "${MEASURE_PACK:-}" -f "the campaign pack file"; listed "$MEASURE_PACK" MEASURE_PACK ;;
  split) need LAYOUT_SPLIT_PACK "$SPLIT_PACK" -f "a pack file holding the BloodBath maps (default MEASURE_PACK)"
   listed "$SPLIT_PACK" LAYOUT_SPLIT_PACK ;;
 esac
done
camp() {
 (cd "$TREE" && env -u MAKEFLAGS -u ROUTE_PAD -u SCENE -u B64_PACK -u B64_GAME "$@" BUILD_DIR="$OUT/camp" B64_EVIDENCE="$OUT/camp/ev" \
  test/run/campaign.sh --ares --cart-jobs 1 --host-jobs 2 --maps "$map" --cart-ticks "$ticks" \
  --pack "$MEASURE_PACK" --reference "$MEASURE_REF" >"$OUT/camp-$map.log" 2>&1) || true
}
for spec in "$@"; do
 IFS=: read -r kind name frames <<<"$spec"
 clog=
 x=$OUT/x-$name-${frames//,/-}.bin; [[ $kind == tick ]] && x=$OUT/x-tick-$name-${frames//,/-}.bin
 rm -f "$x"
 if [[ $kind == posed ]]; then
  m=$name; [[ $name == play ]] && m=e1m1
  route=$TREE/test/scenes/m1-$name.route; [[ $name == play ]] && route=$HERE/play-e1m1.route
  snap=$SNAP; [[ $name == play ]] || snap=$(ls "$work/fixtures/snap/$m"/*-t0.snap | head -1)
  [[ -f $PACKS/$name.pack ]] || (cd "$TREE" && python3 -m tools.cook.n64_pack --maps $m --snapshot "$m=$snap" \
   -o "$PACKS/$name.pack" --report "$PACKS/$name.json" >/dev/null)
  b=$OUT/b/$name; mkdir -p "$b"
  make -C "$TREE" --no-print-directory -j4 rom BUILD_DIR="$b" SCENE="$route" B64_PACK="$PACKS/$name.pack" >"$b/make.log" 2>&1 \
   || { grep -E "error|Error|undefined|FAIL" "$b/make.log" | head -20; exit 1; }
  elf=$b/build64.elf map=$b/build64.map log=$b/trace/engine.log
  rm -rf "$b/trace"; mkdir -p "$b/trace"
  (cd "$TREE" && env ARES_BINARY="$ARES" ARES_EXPANSION_PAK=false B64_XTRACE="$x" \
   B64_ITRACE_START=$(addr "$elf" ${TRACE_START:-b64_render_frame}) B64_ITRACE_STOP=$(addr "$elf" ${TRACE_STOP:-b64_tiles_stats}) \
   B64_ITRACE_FRAMES=$frames test/run/ares.sh "$b/trace" "$b/build64.z64" "$log" 900 >/dev/null 2>&1) || true
 elif [[ $kind == split || $kind == route ]]; then
  pack=$SPLIT_PACK start=b64_render_views
  [[ $kind == route ]] && pack=$MEASURE_PACK start=b64_render_frame
  b=$OUT/b/$name; mkdir -p "$b"
  make -C "$TREE" --no-print-directory -j4 rom BUILD_DIR="$b" SCENE="$HERE/$name.route" B64_GAME=blood B64_TEST=0 \
   B64_PACK="$pack" >"$b/make.log" 2>&1 || { grep -E "error|Error|undefined|FAIL|OVER" "$b/make.log" | head -20; exit 1; }
  elf=$b/build64.elf map=$b/build64.map log=$b/trace/engine.log
  rm -rf "$b/trace"; mkdir -p "$b/trace"
  (cd "$TREE" && env ARES_BINARY="$ARES" ARES_EXPANSION_PAK=false B64_XTRACE="$x" \
   B64_ITRACE_START=$(addr "$elf" $start) B64_ITRACE_STOP=$(addr "$elf" b64_tiles_stats) \
   B64_ITRACE_FRAMES=$frames test/run/ares.sh "$b/trace" "$b/build64.z64" "$log" 3600 >/dev/null 2>&1) || true
 else
  map=$name
  # The campaign build's addresses first (two ticks, the least it runs), then the traced run.
  elf=$OUT/camp/base-0/build64.elf
  [[ -f $elf ]] || { ticks=2; camp; }
  [[ -f $elf ]] || { echo "trace: no campaign build (see $OUT/camp-$map.log)" >&2; exit 1; }
  clog=$OUT/camp-$map.log
  ticks=$(( ${frames##*,} + 2 ))
  start=${TRACE_START:-b64_render_frame} stop=${TRACE_STOP:-b64_tiles_stats}
  [[ $kind == tick ]] && start=game_tick stop=b64_render_frame
  camp ARES_BINARY="$ARES" B64_XTRACE="$x" B64_ITRACE_START=$(addr "$elf" $start) \
   B64_ITRACE_STOP=$(addr "$elf" $stop) B64_ITRACE_FRAMES=$frames
  map=$OUT/camp/base-0/build64.map log=$OUT/camp/scenes/ares/camp-$name/engine.log
  cp "$elf" "${x%.bin}.elf"
 fi
 [[ -s $x ]] || { echo "trace: no trace for $spec${clog:+ (see $clog$(grep -a -m1 -o 'size_gate OVER pool=image resident=[0-9]*' "$clog" |
  sed 's/^/: the tree'"'"'s hot.ld links the campaign build /'))}" >&2; exit 1; }
 [[ $kind == posed ]] && map=$OUT/b/$name/build64.map
 [[ ${TRACE_REPORT:-1} == 1 ]] || { echo "$spec: $(stat -c %s "$x") B"; continue; }
 python3 "$HERE/misses.py" "$map" "$elf" "$x" --log "$log" --sets >"${x%.bin}.txt"
 echo "$spec: $(grep -E '^ (I|D):' "${x%.bin}.txt" | tr '\n' ' ' | tr -s ' ')"
done
