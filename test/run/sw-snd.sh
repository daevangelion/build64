#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Shadow Warrior sound, music and cutscenes on the engine (docs/specs/
# sw-audio.md 8.2: N1-N8; include/b64/snd.h), with a cooked SW cart pack:
#   sw-voices   name-keyed samples (SNDN, taunts RTS01..RTS10): levels,
#               pitch, loop, stop, the voice rule by priority, the counts
#   sw-music    tracks 2..14: loop, keep, pause and resume, restart, once
#               to the end, a missing track
#   sw-cut      B64V cutscenes: the 1/120 s schedule, frame cues playing
#               SW samples by name, skip by B, no skip by START
# Host runs write WAVs and the voice log; test/run/sw-snd-wav.py rebuilds
# each WAV from the log and the pack and must match it frame for frame. With
# --ares the same scenes run on ares at 4 MiB, and the cutscene's pictures
# (CRC per tick) must equal the host's.
#
#   test/run/sw-snd.sh [--ares]
# Env: BUILD_DIR, TMPDIR (default under $B64_WORK/builds/sw-snd),
#      B64_EVIDENCE (default $B64_WORK/evidence/sw-snd),
#      B64_PACK (a cooked SW cart pack; default: cooked here by
#      tools.cook.shadow.cart --cart sw in the cook venv).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/sw-snd}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
export B64_TEST=1
evidence="${B64_EVIDENCE:-$work/evidence/sw-snd}"
mkdir -p "$TMPDIR" "$BUILD_DIR" "$evidence"
ares=0
for arg in "$@"; do
 case "$arg" in
  --ares) ares=1 ;;
  *) echo 'usage: sw-snd.sh [--ares]' >&2; exit 2 ;;
 esac
done
pack="${B64_PACK:-$BUILD_DIR/sw.pack}"
if [[ -z ${B64_PACK:-} ]]; then
 (cd "$ROOT" && env $(python3 -m tools.cook.venv) -m tools.cook.shadow.cart --cart sw -o "$pack" >"$evidence/cook.txt")
fi
checks=(--checks "$ROOT/test/run/m4-checks.py")
declare -A driver=([voices]=engine/snd/scene-swvoices.c [music]=engine/snd/scene-swmusic.c [cut]=engine/cut/scene-swcut.c)
scene() { # mode name
 local mode=$1 name=$2
 B64_PACK="$pack" B64_SCENE_TEST_SOURCES="${driver[$name]}" B64_SND_WAV="$evidence/$mode-$name.wav" B64_SND_VOICELOG=1 \
  HOST_TIMEOUT=120 ARES_TIMEOUT="${ARES_TIMEOUT:-600}" \
  "$ROOT/test/run/scene.sh" "--$mode" -j 1 "${checks[@]}" "$ROOT/test/scenes/sw-$name.route" | tee -a "$evidence/$mode.txt"
 cp "$BUILD_DIR/scenes/$mode/sw-$name/engine.log" "$evidence/$mode-$name.log"
}
: >"$evidence/host.txt"
make -C "$ROOT" --no-print-directory host unit provcheck
for name in voices music cut; do
 scene host "$name"
 python3 "$ROOT/test/run/sw-snd-wav.py" --pack "$pack" --log "$evidence/host-$name.log" --wav "$evidence/host-$name.wav" \
  | sed "s/^/$name: /" | tee -a "$evidence/host.txt"
done
cp "$BUILD_DIR"/scenes/host/sw-cut/boot-[0-9][0-9].ppm "$evidence/" 2>/dev/null || true
if [[ $ares == 1 ]]; then
 : >"$evidence/ares.txt"; export ARES_EXPANSION_PAK=false
 for name in voices cut; do scene ares "$name"; done
 pics() { grep -o '^cut-pic: .*' "$1" | sed 's/ *$//'; }
 if ! diff <(pics "$evidence/host-cut.log") <(pics "$evidence/ares-cut.log") >"$evidence/cut-pictures.diff"; then
  echo "sw-snd: the cart's cutscene pictures differ from the host's ($evidence/cut-pictures.diff)" >&2; exit 1
 fi
 echo "sw-snd: cutscene pictures host = cart ($(pics "$evidence/ares-cut.log" | wc -l) ticks)" | tee -a "$evidence/ares.txt"
 echo 'SW-SND PASS (host and ares at 4 MiB)'
else
 echo 'SW-SND PASS (host only; cart scenes need --ares)'
fi
