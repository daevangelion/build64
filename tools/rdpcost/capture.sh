#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# RDP command streams of chosen frames on the capture ares, then their cost
# estimate (tools/rdpcost/rdpcost.py). Adapted from tools/layout/trace.sh.
#
#   tools/rdpcost/capture.sh TREE OUT SPEC...  -> OUT/cap-<tag>.bin, OUT/<tag>.log, OUT/<tag>.txt/.json
#
# SPEC: camp:MAP:FRAMES (a campaign scene from RDPCOST_PACK; frame t or t+1
# draws game tick t: capture a few around a tick, rdpcost.py --log names
# each frame's tick from the log's frame lines), posed:SCENE:FRAMES
# (test/scenes/m1-SCENE.route on its snapshot pack; frame 40k+20 is pose k)
# or split:NAME:FRAMES (tools/rdpcost/NAME.route, a local match in the
# shipping game build on RDPCOST_PACK). Outputs are tagged NAME, posed-SCENE
# for posed. FRAMES: comma list, ascending, 0-based renders; each runs from
# one entry of b64_render_frame (split: b64_render_views) to the next.
# Env: RDPCOST_ARES (default $B64_WORK/builds/RdpCost/ares-rdp/build/desktop-ui/ares,
#   built by ARES_PATCH=tools/rdpcost/capture.patch tools/ares/build-hw.sh),
#   RDPCOST_PACK (a campaign pack holding the maps), RDPCOST_REF (game
#   harness results for those maps, as campaign.py --reference).
set -euo pipefail
work=${B64_WORK:-$HOME/work/build64}
[[ $# -ge 3 ]] || { echo "usage: capture.sh TREE OUT SPEC..." >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TREE="$(cd "$1" && pwd)"
mkdir -p "$2"; OUT="$(cd "$2" && pwd)"
shift 2
case "$OUT/" in "$TREE"/*) echo "capture: OUT must be outside the tree" >&2; exit 2;; esac
ARES=${RDPCOST_ARES:-$work/builds/RdpCost/ares-rdp/build/desktop-ui/ares}
PACK=${RDPCOST_PACK:?a campaign pack}
REF=${RDPCOST_REF:?game harness results}
NM=${N64_GCCPREFIX:-$HOME/sdks/mips64-toolchain}/bin/mips64-elf-nm
export TMPDIR=$OUT/t
mkdir -p "$TMPDIR"
addr() { $NM "$1" | awk -v s=$2 '$3==s{print substr($1,length($1)-7)}'; }
camp() {
 (cd "$TREE" && env -u MAKEFLAGS -u ROUTE_PAD -u SCENE -u B64_PACK -u B64_GAME "$@" BUILD_DIR="$OUT/camp" B64_EVIDENCE="$OUT/camp/ev" \
  test/run/campaign.sh --ares --full-cart --cart-jobs 1 --host-jobs 2 --maps "$map" --ticks "$ticks" \
  --pack "$PACK" --reference "$REF" >"$OUT/camp-$map.log" 2>&1) || true
}
run() {   # ROM START-SYMBOL FRAMES CAPTURE LOG
 local elf=${1%.z64}.elf d; d=$(dirname "$5")
 rm -rf "$d"; mkdir -p "$d"
 for try in 1 2 3 4; do
  rc=0; (cd "$TREE" && env ARES_BINARY="$ARES" ARES_EXPANSION_PAK=false B64_RDPCAP="$4" B64_RDPCAP_START=$(addr "$elf" $2) \
   B64_RDPCAP_FRAMES=$3 test/run/ares.sh "$d" "$1" "$5" 3600 >/dev/null 2>&1) || rc=$?
  [[ $rc == 75 ]] || break
 done
}
for spec in "$@"; do
 IFS=: read -r kind name frames <<<"$spec"
 tag=$name; [[ $kind == posed ]] && tag=posed-$name
 x=$OUT/cap-$tag.bin; rm -f "$x"
 if [[ $kind == posed ]]; then
  snap=$(ls "$work/fixtures/snap/$name"/*-t0.snap | head -1)
  [[ -f $OUT/packs/$name.pack ]] || { mkdir -p "$OUT/packs"; (cd "$TREE" && python3 -m tools.cook.n64_pack --maps $name \
   --snapshot "$name=$snap" -o "$OUT/packs/$name.pack" --report "$OUT/packs/$name.json" >/dev/null); }
  b=$OUT/b/$name; mkdir -p "$b"
  make -C "$TREE" --no-print-directory -j4 rom BUILD_DIR="$b" SCENE="$TREE/test/scenes/m1-$name.route" \
   B64_PACK="$OUT/packs/$name.pack" >"$b/make.log" 2>&1 || { grep -E "error|Error|undefined|FAIL" "$b/make.log" | head -20; exit 1; }
  run "$b/build64.z64" b64_render_frame "$frames" "$x" "$b/run/engine.log"
  cp "$b/run/engine.log" "$OUT/$tag.log"
  rm -f "$b/build64.z64"
 elif [[ $kind == split ]]; then
  b=$OUT/b/$name; mkdir -p "$b"
  make -C "$TREE" --no-print-directory -j4 rom BUILD_DIR="$b" SCENE="$HERE/$name.route" B64_GAME=blood B64_TEST=0 \
   B64_PACK="$PACK" >"$b/make.log" 2>&1 || { grep -E "error|Error|undefined|FAIL|OVER" "$b/make.log" | head -20; exit 1; }
  run "$b/build64.z64" b64_render_views "$frames" "$x" "$b/run/engine.log"
  cp "$b/run/engine.log" "$OUT/$name.log"
  rm -f "$b/build64.z64"
 else
  map=$name
  # The campaign build's addresses first (two ticks, the least it runs), then the captured run.
  elf=$OUT/camp/base-0/build64.elf
  [[ -f $elf ]] || { ticks=2; camp; }
  [[ -f $elf ]] || { echo "capture: no campaign build (see $OUT/camp-$map.log)" >&2; exit 1; }
  ticks=$(( ${frames##*,} + 2 ))
  camp ARES_BINARY="$ARES" B64_RDPCAP="$x" B64_RDPCAP_START=$(addr "$elf" b64_render_frame) B64_RDPCAP_FRAMES=$frames
  cp "$OUT/camp/scenes/ares/camp-$map/engine.log" "$OUT/$name.log" || true
 fi
 [[ -s $x ]] || { echo "capture: no capture for $spec" >&2; exit 1; }
 python3 "$HERE/rdpcost.py" "$x" --name "$tag" --log "$OUT/$tag.log" --json "$OUT/$tag.json" >"$OUT/$tag.txt"
 echo "$spec: $(stat -c %s "$x") B"
done
