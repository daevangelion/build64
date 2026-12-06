#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# D31 MIDI music proof (docs/design/midi.md 6): the shareware's effects and
# its MIDI songs plus the synthetic song TEMPO (test/run/midi-check.py) in a
# sound-only pack; on the host
#   m10-midi       CBLOOD2 for 20 s: notes, tempo and onsets against the file
#   m10-miditempo  TEMPO looped for 20 s: notes, tempo, length (its loop)
#                  and onsets
# and the checker's falsification: the m10-midi run checked against CBLOOD4's
# file must FAIL. --ares also runs m10-midi on ares at 4 MiB (cost per
# buffer and tick, underruns).
#
#   test/run/midi.sh [--ares]
# Env: BUILD_DIR, TMPDIR (default under $B64_WORK/builds/m10-midi),
#      B64_EVIDENCE (default $B64_WORK/evidence/m10),
#      B64_DATA (default $B64_WORK/data/blood-sw).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/m10-midi}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
export B64_TEST=1
evidence="${B64_EVIDENCE:-$work/evidence/m10}"
data="${B64_DATA:-$work/data/blood-sw}"
mkdir -p "$TMPDIR" "$BUILD_DIR" "$evidence" "$BUILD_DIR/smf"
ares=0
for arg in "$@"; do
 case "$arg" in
  --ares) ares=1 ;;
  *) echo 'usage: midi.sh [--ares]' >&2; exit 2 ;;
 esac
done
pack="$BUILD_DIR/midi.pack"
python3 "$ROOT/test/run/midi-check.py" --make-tempo "$BUILD_DIR/smf/TEMPO.MID"
(cd "$ROOT" && python3 -m tools.cook.n64_midi --data "$data" --extract "$BUILD_DIR/smf")
(cd "$ROOT" && python3 -m tools.cook.n64_snd --data "$data" --midi --midi-song "TEMPO=$BUILD_DIR/smf/TEMPO.MID" \
  --pack "$pack" --report "$evidence/midi-report.json")
checks=(--checks "$ROOT/test/run/m4-checks.py")
host() { # name song: the scene on the host and its checks
 local name=$1 song=$2
 B64_PACK="$pack" B64_SCENE_TEST_SOURCES="engine/snd/scene-${name#m10-}.c" B64_SND_WAV="$evidence/host-$name.wav" \
  B64_SND_NOTES="$evidence/host-$name.notes" \
  "$ROOT/test/run/scene.sh" --host -j 1 "${checks[@]}" "$ROOT/test/scenes/$name.route" | tee -a "$evidence/host.txt"
 python3 "$ROOT/test/run/midi-check.py" --notes "$evidence/host-$name.notes" --wav "$evidence/host-$name.wav" \
  --smf "$BUILD_DIR/smf/$song.MID" | tee -a "$evidence/host.txt"
}
host m10-midi CBLOOD2
host m10-miditempo TEMPO
if python3 "$ROOT/test/run/midi-check.py" --notes "$evidence/host-m10-midi.notes" --wav "$evidence/host-m10-midi.wav" \
   --smf "$BUILD_DIR/smf/CBLOOD4.MID" >"$TMPDIR/control.txt"; then
 cat "$TMPDIR/control.txt" >&2; echo "midi: control passed: the checker cannot tell songs apart" >&2; exit 1
fi
echo "midi control FAIL as required: $(grep -c FAIL "$TMPDIR/control.txt") checks of CBLOOD2's run against CBLOOD4" \
 | tee -a "$evidence/host.txt"
if ((ares)); then
 B64_PACK="$pack" B64_SCENE_TEST_SOURCES=engine/snd/scene-midi.c ARES_TIMEOUT="${ARES_TIMEOUT:-600}" \
  "$ROOT/test/run/scene.sh" --ares -j 1 "${checks[@]}" "$ROOT/test/scenes/m10-midi.route" | tee -a "$evidence/ares.txt"
fi
