#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Pictures of the VI's output, as the emulator shows the screen, beside a
# scene's frame-buffer pictures (what a television gets: the VI's area,
# scaling and the dots it never shows, docs/design/render.md 6.3). The ROM runs
# on ares with the test harness through test/run/ares.sh (ARES_DRIVER: the
# private X server, video presented); at each of the scene's first COUNT
# guest pictures (the harness's `TESTHARNESS screenshot` line) the
# emulator is paused, its screen captured at the next frame shown (ares'
# Capture Screenshot: the VI's whole output after its scaling and filter,
# 640 dots wide) and resumed. A capture is some frames after its guest
# picture (the keys' latency): a still screen (a menu) is the same picture,
# a game in play a few frames later.
#
#   vi-shots.sh ROM OUTPUT-DIR COUNT
#
# OUTPUT-DIR gets vi-NN.png (NN from 01 in the guest pictures' order),
# ares-test-NNNN.ppm (the frame buffers), engine.log, montage.png (the
# captures side by side, for the eye check). The run stops after the last
# capture (the scene's own end and checks are scene.py's). Exit 0 all
# captured, 1 a capture missing, others as ares.sh.
# Env: VI_SHOTS_TIMEOUT (emulator wall seconds, default 900), ARES_* as
# ares.sh (ARES_EXPANSION_PAK=true for the Pak's display modes), TMPDIR.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
self="$ROOT/test/run/vi-shots.sh"

if [[ ${1:-} == --drive ]]; then
 # Run by ares.sh beside the emulator: DISPLAY, ARES_LOG, ARES_OUT.
 want=$2 n=0
 fail() { echo "vi-shots: FAIL: $*" >&2; exit 1; }
 pictures() { grep -ac 'TESTHARNESS screenshot' "$ARES_LOG" || true; }
 # held for a few of the emulator's polls (a bare press can fall between them)
 tap() { xdotool keydown "$1"; sleep 0.15; xdotool keyup "$1"; sleep 0.1; }
 while ((n < want)); do
  deadline=$((SECONDS + 900))
  until (($(pictures) > n)); do
   ((SECONDS < deadline)) || fail "no guest picture $((n + 1)) within 900 s"
   sleep 0.02
  done
  tap F3                                    # pause (after one frame)
  tap F1                                    # capture at the next frame shown
  png= deadline=$((SECONDS + 30))
  # ares writes into a folder per system under its screenshot path
  until png=$(find "$ARES_OUT/vi" -name '*.png' -print -quit) && [[ -n "$png" ]]; do
   ((SECONDS < deadline)) || fail "no capture for guest picture $((n + 1))"
   tap F3                                   # one frame: the capture is taken there
   sleep 0.3
  done
  sleep 0.5                                 # written whole
  n=$((n + 1))
  mv -- "$png" "$(printf '%s/vi-%02d.png' "$ARES_OUT" "$n")"
  tap F2                                    # resume
 done
 exit 0
fi

[[ $# == 3 && $3 =~ ^[1-9][0-9]*$ ]] || { echo 'usage: vi-shots.sh rom output-dir count' >&2; exit 2; }
rom=$(realpath -- "$1") out=$2 count=$3
mkdir -p "$out"
rm -f -- "$out"/vi-*.png "$out"/ares-test-*.ppm "$out"/montage.png
rm -rf -- "$out/vi"
code=0
ARES_DRIVER="$(printf '%q --drive %q' "$self" "$count")" \
 "$ROOT/test/run/ares.sh" "$out" "$rom" "$out/engine.log" "${VI_SHOTS_TIMEOUT:-900}" || code=$?
if ((code == 0)); then
 # a progressive field is 240 lines of 640 dots: shown at 640x480 (4:3)
 montage "$out"/vi-*.png -tile "$((count < 5 ? count : 5))x" -geometry '640x480!+4+4' -background '#404040' "$out/montage.png"
 echo "vi-shots: $count captures in $out"
fi
exit "$code"
