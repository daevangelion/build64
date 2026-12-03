#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# M1 gate (docs/architecture.md section 10): the world drawn from the
# oracle's posed cameras on E1M1 and on the captured worst maps (E2M7 slopes,
# CP09 most sectors), on the host and, with --ares, on ares at 4 MiB;
# comparison sheets host | cart | oracle; negative controls; the skeleton's
# gates still pass.
#
#   test/run/m1.sh [--ares]
# Env: BUILD_DIR, TMPDIR (scratch; default $B64_WORK/builds/m1),
#      B64_EVIDENCE (default $B64_WORK/evidence/m1/gate),
#      B64_FIXTURES (default $B64_WORK/fixtures).
# Packs are cooked from the player's data into BUILD_DIR, never the repository.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/m1}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
evidence="${B64_EVIDENCE:-$work/evidence/m1/gate}"
fixtures="${B64_FIXTURES:-$work/fixtures}"
maps=(e1m1 e2m7 cp09)
mkdir -p "$TMPDIR" "$BUILD_DIR/packs"
ares=0
for arg in "$@"; do
 case "$arg" in
  --ares) ares=1 ;;
  *) echo 'usage: m1.sh [--ares]' >&2; exit 2 ;;
 esac
done
cd "$ROOT"
make --no-print-directory host unit provcheck
snapshot() { ls "$fixtures/snap/$1"/*-t0.snap | head -1; }
for map in "${maps[@]}"; do
 python3 -m tools.cook.n64_pack --maps "$map" --snapshot "$map=$(snapshot "$map")" \
  -o "$BUILD_DIR/packs/$map.pack" --report "$BUILD_DIR/packs/$map.json"
done
controls=()
[[ $ares == 1 ]] && controls+=(--ares)
python3 test/run/m1-controls.py --build "$BUILD_DIR/controls" --snapshot "$(snapshot e1m1)" "${controls[@]}"
modes=(--host)
[[ $ares == 1 ]] && modes+=(--ares)
for mode in "${modes[@]}"; do
 for map in "${maps[@]}"; do
  B64_PACK="$BUILD_DIR/packs/$map.pack" HOST_TIMEOUT=120 ARES_TIMEOUT="${ARES_TIMEOUT:-600}" ARES_EXPANSION_PAK=false \
   "$ROOT/test/run/scene.sh" "$mode" -j 1 --checks "$ROOT/test/run/m1-checks.py" "$ROOT/test/scenes/m1-$map.route"
 done
done
rm -rf "$evidence"
mkdir -p "$evidence"
for map in "${maps[@]}"; do
 args=(--host "$BUILD_DIR/scenes/host/m1-$map")
 [[ $ares == 1 ]] && args+=(--cart "$BUILD_DIR/scenes/ares/m1-$map")
 python3 test/run/m1-sheet.py --route "test/scenes/m1-$map.route" "${args[@]}" --fixtures "$fixtures" --out "$evidence/sheets"
 for mode in host ares; do
  [[ -f "$BUILD_DIR/scenes/$mode/m1-$map/m1-poses.txt" ]] && cp "$BUILD_DIR/scenes/$mode/m1-$map/m1-poses.txt" "$evidence/$map-$mode-poses.txt"
 done
 cp "$BUILD_DIR/packs/$map.json" "$evidence/$map-pack.json"
done
if [[ $ares == 1 ]]; then
 # The skeleton's gate still passes with the M1 engine linked.
 BUILD_DIR="$BUILD_DIR/m0" "$ROOT/test/run/m0.sh" --ares
 echo "M1 PASS (host and ares at 4 MiB; sheets in $evidence/sheets)"
else
 echo "M1 PASS (host only; cart gates need --ares; sheets in $evidence/sheets)"
fi
