#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (originally ac3n64 04134cc).
#
# M0 gate, engine part (docs/architecture.md section 10): boot card at
# 4 MiB, pool table carved and enforced, test code unit loaded, called,
# unloaded, negative controls, provcheck. Host always; --ares adds the cart
# runs on ares (Expansion Pak off) and writes the evidence directory.
#
#   test/run/m0.sh [--ares]
# Env: BUILD_DIR, TMPDIR (scratch; defaults under $B64_WORK/builds),
#      B64_EVIDENCE (default $B64_WORK/evidence/m0).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/m0}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
export B64_TEST=1
evidence="${B64_EVIDENCE:-$work/evidence/m0}"
mkdir -p "$TMPDIR" "$BUILD_DIR"
ares=0
for arg in "$@"; do
 case "$arg" in
  --ares) ares=1 ;;
  *) echo 'usage: m0.sh [--ares]' >&2; exit 2 ;;
 esac
done
make -C "$ROOT" --no-print-directory host unit sdk-check
# The engine's test game (code-unit closures, engine/test/units.def) in its own build.
make -C "$ROOT" --no-print-directory BUILD_DIR="$BUILD_DIR/testgame" B64_GAME=test B64_TEST=1 host unit
"$ROOT/test/run/scene.sh" --host -j 1 "$ROOT/test/scenes/boot.route"
"$ROOT/test/run/scene.sh" --host -j 1 "$ROOT/test/scenes/clock-wrap.route"
python3 "$ROOT/test/run/controls.py" --host
make -C "$ROOT" --no-print-directory provcheck
if [[ $ares == 1 ]]; then
 ARES_EXPANSION_PAK=false "$ROOT/test/run/scene.sh" --ares -j 1 "$ROOT/test/scenes/boot.route"
 ARES_EXPANSION_PAK=false "$ROOT/test/run/scene.sh" --ares -j 1 "$ROOT/test/scenes/clock-wrap.route"
 python3 "$ROOT/test/run/controls.py" --cart
 # Test build with the Pak fitted: every word above 4 MiB is still untouched.
 ARES_EXPANSION_PAK=true "$ROOT/test/run/scene.sh" --ares -j 1 "$ROOT/test/scenes/boot.route"
 # The shipping build (no test probes) passes the same scene.
 B64_TEST=0 BUILD_DIR="$BUILD_DIR/shipping" ARES_EXPANSION_PAK=false "$ROOT/test/run/scene.sh" --ares -j 1 "$ROOT/test/scenes/boot.route"
 python3 "$ROOT/test/run/m0-evidence.py" --build "$BUILD_DIR" --out "$evidence"
 echo 'M0 PASS (engine skeleton: host and ares at 4 MiB)'
else
 echo 'M0 PASS (engine skeleton: host only; cart gates need --ares)'
fi
