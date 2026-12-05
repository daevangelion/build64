#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The settings swap gate (docs/design/codefit.md): a match's pause has no
# unit `save`, so leaving OPTIONS with a change writes the settings record
# by swapping `front` for `save`; the record must survive a power-off.
# test/scenes/mp-settings-swap.route changes SCREEN EDGE in an E6M5 co-op
# pause on an erased medium, then mp-settings-swap-boot.route powers on
# with that medium (host: the same B64_SAVE_FILE; ares: the chip image the
# harness writes at the first scene's exit, ARES_FLASH_OUT, given to the
# second as ARES_FLASH_IN: a harness run never reads a <rom>.flash) and
# must read it back
# (test/run/settings-swap.py, which prints the swap's times). Then its
# negative control: the swap scene's own boot (an erased medium, the
# defaults) as the power-on log must fail.
#
#   test/run/settings-swap.sh [--ares]
# Env: B64_PACK (a pp-cp cart pack cooked with --game --ui; required),
#      BUILD_DIR (default $B64_WORK/builds/settings-swap), TMPDIR.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/settings-swap}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
export B64_GAME=blood
# The swap scene's events (968 bytes compiled) would move the resident
# image's .sdata a pad step; its head alone (176 bytes) keeps a short
# scene's layout, the events read from the ROM (Makefile ROUTE_HEAD).
export ROUTE_HEAD=1
[[ -n "${B64_PACK:-}" && -f "$B64_PACK" ]] || { echo 'settings-swap: B64_PACK (a pp-cp pack) is required' >&2; exit 2; }
modes=(host)
for arg in "$@"; do
 case "$arg" in
  --ares) modes+=(ares) ;;
  *) echo 'usage: settings-swap.sh [--ares]' >&2; exit 2 ;;
 esac
done
cd "$ROOT"
mkdir -p "$TMPDIR" "$BUILD_DIR/saves"
swap=mp-settings-swap boot=mp-settings-swap-boot
for mode in "${modes[@]}"; do
 export B64_SAVE_FILE="$BUILD_DIR/saves/$mode-$swap.fla"
 rm -f "$B64_SAVE_FILE"
 HOST_TIMEOUT=300 ARES_TIMEOUT="${ARES_TIMEOUT:-1200}" ARES_FLASH_OUT="$B64_SAVE_FILE" \
  test/run/scene.sh "--$mode" -j 1 "test/scenes/$swap.route"
 [[ -f "$B64_SAVE_FILE" ]] || { echo "settings-swap FAIL ($mode): no medium after $swap" >&2; exit 1; }
 HOST_TIMEOUT=300 ARES_TIMEOUT="${ARES_TIMEOUT:-1200}" ARES_FLASH_IN="$B64_SAVE_FILE" \
  test/run/scene.sh "--$mode" -j 1 "test/scenes/$boot.route"
 out="$BUILD_DIR/scenes/$mode"
 python3 test/run/settings-swap.py "$out/$swap/engine.log" "$out/$boot/engine.log"
 if python3 test/run/settings-swap.py "$out/$swap/engine.log" "$out/$swap/engine.log" >/dev/null 2>&1; then
  echo "settings-swap FAIL ($mode): the check passed a power-on that read the defaults" >&2; exit 1
 fi
 echo "settings-swap negative control ($mode): a power-on on an erased medium is caught"
done
echo "settings-swap PASS (${modes[*]})"
