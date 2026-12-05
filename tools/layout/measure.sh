#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Frame times of a tree on stock ares at 4 MiB, the set a hot.ld is judged on
# (tools/layout/README.md): the posed scenes (E1M1, CP09, E2M7: pose-max of
# every pose; the posed play state) and the campaign's worst frames of the
# heavy maps. Compare two trees only at equal everything else.
#
#   tools/layout/measure.sh TREE OUT     -> OUT/summary.txt
#
# Env (defaults): MEASURE_POSED "e1m1 cp09 e2m7 play" (empty: none),
#   MEASURE_MAPS cp03,cp05,cpbb03,e4m5,e4m9 (empty: none), MEASURE_TICKS 600,
#   MEASURE_PACK (no default; required unless MEASURE_MAPS is empty): the campaign pack,
#   MEASURE_REF  (no default; required unless MEASURE_MAPS is empty): its host reference,
#                blood-host/camp of make blood-camp (README "The campaign pack and host reference"),
#   LAYOUT_PACKS, LAYOUT_PLAY_SNAP as hotld.sh (posed packs; cooked when missing),
#   ARES_BINARY (stock ares by default; the diagnostic no-miss lanes are DIAG=noi|nod|none).
set -euo pipefail
work=${B64_WORK:-$HOME/work/build64}
[[ $# == 2 ]] || { echo "usage: measure.sh TREE OUT" >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TREE="$(cd "$1" && pwd)"
mkdir -p "$2"; OUT="$(cd "$2" && pwd)"
case "$OUT/" in "$TREE"/*) echo "measure: OUT must be outside the tree" >&2; exit 2;; esac
PACKS=${LAYOUT_PACKS:-$OUT/packs}
SNAP=${LAYOUT_PLAY_SNAP:-$work/content/layout/t2070.snap}
posed=${MEASURE_POSED-e1m1 cp09 e2m7 play}
maps=${MEASURE_MAPS-cp03,cp05,cpbb03,e4m5,e4m9}
if [[ -n $maps ]]; then
 [[ -n ${MEASURE_PACK:-} && -f $MEASURE_PACK && -n ${MEASURE_REF:-} && -d $MEASURE_REF ]] || {
  echo "measure: set MEASURE_PACK to the campaign pack file and MEASURE_REF to its host reference directory" \
   "(now '${MEASURE_PACK:-}', '${MEASURE_REF:-}'; tools/layout/README.md, \"The campaign pack and host reference\")," \
   "or MEASURE_MAPS= for the posed scenes only" >&2; exit 2; }
fi
export TMPDIR=$OUT/t
mkdir -p "$PACKS" "$TMPDIR"
envs=(ARES_EXPANSION_PAK=false)
if [[ -n ${DIAG:-} ]]; then
 envs+=(ARES_BINARY=${ARES_BINARY:-$work/ares-trace/build/desktop-ui/ares})
 [[ $DIAG == noi || $DIAG == none ]] && envs+=(B64_DIAG_NO_ICACHE=1)
 [[ $DIAG == nod || $DIAG == none ]] && envs+=(B64_DIAG_NO_DCACHE=1)
fi
sum=$OUT/summary.txt; : >"$sum"
for s in $posed; do
 m=$s; [[ $s == play ]] && m=e1m1
 route=$TREE/test/scenes/m1-$s.route; [[ $s == play ]] && route=$HERE/play-e1m1.route
 snap=$SNAP; [[ $s == play ]] || snap=$(ls "$work/fixtures/snap/$m"/*-t0.snap | head -1)
 [[ -f $PACKS/$s.pack ]] || (cd "$TREE" && python3 -m tools.cook.n64_pack --maps $m --snapshot "$m=$snap" -o "$PACKS/$s.pack" \
  --report "$PACKS/$s.json" >/dev/null)
 b=$OUT/b/$s; mkdir -p "$b"
 make -C "$TREE" --no-print-directory -j4 rom BUILD_DIR="$b" SCENE="$route" B64_PACK="$PACKS/$s.pack" >"$b/make.log" 2>&1 \
  || { grep -E "error|Error|undefined|FAIL" "$b/make.log" | head -20; exit 1; }
 d=$b/ares; rm -rf "$d"; mkdir -p "$d"
 for try in 1 2 3 4; do
  rc=0; (cd "$TREE" && env "${envs[@]}" test/run/ares.sh "$d" "$b/build64.z64" "$d/engine.log" 900 >/dev/null 2>&1) || rc=$?
  [[ $rc == 75 ]] || break
 done
 [[ $rc == 0 ]] || echo "measure: ares exit $rc on $s" >&2
 grep -E "^pose-max:" "$d/engine.log" | sed -E 's/.*index=([0-9]+).*frame_us=([0-9]+).*/\1 \2/' >"$b/poses.txt" || true
 [[ -s $b/poses.txt ]] || { echo "measure: no pose-max from $s" >&2; exit 1; }
 awk -v s=$s '{ if ($2 > w) { w = $2; p = $1 } if ($1 == 0) z = $2 } END { printf "posed %-6s worst %6d us (pose %d) pose0 %6d us\n", s, w, p, z }' \
  "$b/poses.txt" | tee -a "$sum"
done
if [[ -n $maps ]]; then
 c=$OUT/camp
 (cd "$TREE" && env -u MAKEFLAGS -u ROUTE_PAD -u SCENE -u B64_PACK -u B64_GAME "${envs[@]}" BUILD_DIR="$c" B64_EVIDENCE="$c/ev" \
  test/run/campaign.sh --ares --cart-jobs 1 --host-jobs 2 --maps "$maps" --cart-ticks "${MEASURE_TICKS:-600}" \
  --pack "$MEASURE_PACK" --reference "$MEASURE_REF" >"$c.log" 2>&1) || true
 for m in ${maps//,/ }; do
  l=$c/scenes/ares/camp-$m/engine.log
  w=$(grep -a '^play-worst:' "$l" 2>/dev/null | head -1 | sed -E 's/.*tick=([0-9]+) frame_us=([0-9]+).*/\2 \1/')
  [[ -n $w ]] || { echo "measure: no worst frame from $m (see $c.log)" >&2; continue; }
  set -- $w
  printf "camp  %-6s worst %6d us (tick %d)\n" $m $1 $2 | tee -a "$sum"
 done
 grep -a "pool: image" "$c/scenes/ares/camp-${maps%%,*}/engine.log" | head -1 | tee -a "$sum" || true
fi
