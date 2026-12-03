#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# M5 gate (docs/architecture.md section 10): the front end and saves, on the
# host and, with --ares, on ares at 4 MiB (Expansion Pak off). Test build
# (the save controls are test probes). Scenes (test/scenes/m5-*.route):
#   m5-straight   title -> new game E1M1 -> walk: the reference hashes
#   m5-roundtrip  the same walk, paused, saved, quit to the title, loaded,
#                 continued: every game tick after the load equals the
#                 straight run (and the same compare against a copy of the
#                 straight run with one hash changed must fail); its picture
#                 of game tick 260 equals m5-straight's (the tile cache lent
#                 to the save and the load refilled with the right tiles)
#   m5-savecut    power-cut control: a second write of slot 0 cut halfway;
#                 slot 0 still holds the first save, which loads and runs on
#   m5-corrupt    corrupted-byte control: the slot is reported damaged and
#                 cannot be loaded
#   m5-options    option steps reach the sound engine as volume numbers
#   controls-e1m1 the pad's game mapping in play (docs/controls.md): L held
#                 crouches, A jumps without opening the gate, B opens it
#                 (engine/test/scene-controls.c, test/run/controls-checks.py)
# Pictures (title with PRESS START, main, episode and skill menus, pause,
# save and load menus, SAVED, LOADING, options menu, damaged slot, game
# tick 260; standing, crouched, jumping, the gate opening) are left as PNG
# under the evidence directory for viewing.
#
#   test/run/m5.sh [--ares]
# Env: BUILD_DIR (default $B64_WORK/builds/m5), TMPDIR, B64_DATA,
#      B64_EVIDENCE (default $B64_WORK/evidence/m5/gate).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/m5}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
export B64_GAME=blood B64_TEST=1
evidence="${B64_EVIDENCE:-$work/evidence/m5/gate}"
data="${B64_DATA:-$work/data/blood}"
ares=0
for arg in "$@"; do
 case "$arg" in
  --ares) ares=1 ;;
  *) echo 'usage: m5.sh [--ares]' >&2; exit 2 ;;
 esac
done
cd "$ROOT"
mkdir -p "$TMPDIR" "$BUILD_DIR/packs" "$BUILD_DIR/saves" "$evidence"
make --no-print-directory codec-unit save-unit
python3 -m tools.cook.n64_pack --data "$data" --maps e1m1 --game --tiles all --ui --sound \
 -o "$BUILD_DIR/packs/m5.pack" --report "$BUILD_DIR/packs/m5.json" >/dev/null
export B64_PACK="$BUILD_DIR/packs/m5.pack"
modes=(host)
[[ $ares == 1 ]] && modes+=(ares)
for mode in "${modes[@]}"; do
 for scene in straight roundtrip savecut corrupt options; do
  # Each scene starts with an erased medium: on the host a fresh file; on
  # ares no FlashRAM file beside the scene's ROM (ares keeps the cart's
  # save as ROM-name.flash in the ROM's directory when its settings name no
  # save directory, and the harness runs it with private, empty settings).
  export B64_SAVE_FILE="$BUILD_DIR/saves/$mode-$scene.fla"
  rm -f "$B64_SAVE_FILE" "$BUILD_DIR/scene-builds/m5-$scene/build64.flash"
  # Pictures of an earlier run (the runner keeps the artifact directory).
  rm -f "$BUILD_DIR/scenes/$mode/m5-$scene"/*.ppm
  HOST_TIMEOUT=300 ARES_TIMEOUT="${ARES_TIMEOUT:-900}" ARES_EXPANSION_PAK=false \
   test/run/scene.sh "--$mode" -j 1 --checks test/run/m5-checks.py "test/scenes/m5-$scene.route"
 done
 rm -f "$BUILD_DIR/scenes/$mode/controls-e1m1"/*.ppm
 B64_SCENE_TEST_SOURCES=engine/test/scene-controls.c HOST_TIMEOUT=300 ARES_TIMEOUT="${ARES_TIMEOUT:-900}" \
  ARES_EXPANSION_PAK=false test/run/scene.sh "--$mode" -j 1 --checks test/run/controls-checks.py \
  test/scenes/controls-e1m1.route
 out="$BUILD_DIR/scenes/$mode"
 python3 test/run/m5-checks.py roundtrip "$out/m5-straight/trace.txt" "$out/m5-roundtrip/engine.log" 300
 # Negative control: one changed hash in the reference must be caught.
 sed '250s/ [0-9a-f]\{16\}$/ 0000000000000000/' "$out/m5-straight/trace.txt" >"$TMPDIR/m5-broken.txt"
 if python3 test/run/m5-checks.py roundtrip "$TMPDIR/m5-broken.txt" "$out/m5-roundtrip/engine.log" 300 >/dev/null 2>&1; then
  echo "m5 FAIL: the round-trip compare missed a changed hash" >&2; exit 1
 fi
 echo "m5 roundtrip negative control: a changed hash at game tick 249 is caught"
 python3 test/run/m5-checks.py picture "$out/m5-straight/game-tick-260.ppm" "$out/m5-roundtrip/game-tick-260.ppm"
 if python3 test/run/m5-checks.py picture "$out/m5-straight/game-tick-260.ppm" "$out/m5-roundtrip/pause-menu.ppm" >/dev/null 2>&1; then
  echo "m5 FAIL: the picture compare missed a different picture" >&2; exit 1
 fi
 python3 test/run/m5-checks.py savecut "$out/m5-straight/trace.txt" "$out/m5-savecut/engine.log"
 python3 test/run/m5-checks.py corrupt "$out/m5-corrupt/engine.log"
 python3 test/run/m5-checks.py options "$out/m5-options/engine.log"
 rm -rf "$evidence/$mode"; mkdir -p "$evidence/$mode"
 for scene in m5-straight m5-roundtrip m5-savecut m5-corrupt m5-options controls-e1m1; do
  cp "$out/$scene/engine.log" "$evidence/$mode/$scene.log"
  for picture in "$out/$scene"/*.ppm; do
   [[ -e $picture ]] || continue
   python3 -c 'import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])' \
    "$picture" "$evidence/$mode/$scene-$(basename "${picture%.ppm}").png"
  done
 done
done
make --no-print-directory provcheck >/dev/null
echo "M5 PASS (${modes[*]}): save round trip, power-cut and corrupted-byte controls, options, pad mapping in play; pictures in $evidence"
