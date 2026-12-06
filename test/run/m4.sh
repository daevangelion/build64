#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# M4 gate (docs/architecture.md section 10): effects and music from the
# cooked sound sections, on host and (with --ares) on ares at 4 MiB.
#   m4-burst      16 overlapping effects, the voice rule's steals and refusals
#   m4-ambient    a looping ambient source, owner loops (raw volume, whole)
#   m4-music      music start, loop seam, track change
#   m4-bench      eight 22,050 Hz effects + music: cost per tick
#   m4-play       gameplay: game/blood on e1m1 from scripted input, with the
#                 per-tick state hash of play scenes (frames far longer than
#                 the output queue): no stream or output underrun
#   m4-starve     negative controls: the read allowance cut, in the bench
#   m4-playstarve and in gameplay; both must report underruns (FAIL)
# Host runs write their output as WAV files to the evidence directory.
# Host, held mix jobs (plat/host/snd.c B64_SND_HOLD, the cart's RSP running a
# job after the reads that follow its planning): burst, ambient, music, bench
# and play with each job executed a pump after it is planned must write the
# WAV of the same jobs executed at once; the negative control `blind` (the
# engine cannot see the queued jobs, so a read lands in a slot a queued job
# decodes from) must write another.
#
#   test/run/m4.sh [--ares]
# Env: BUILD_DIR, TMPDIR (default under $B64_WORK/builds/m4),
#      B64_EVIDENCE (default $B64_WORK/evidence/m4),
#      B64_DATA (default $B64_WORK/data/blood).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/m4}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
export B64_TEST=1
evidence="${B64_EVIDENCE:-$work/evidence/m4}"
data="${B64_DATA:-$work/data/blood}"
mkdir -p "$TMPDIR" "$BUILD_DIR" "$evidence"
ares=0
for arg in "$@"; do
 case "$arg" in
  --ares) ares=1 ;;
  *) echo 'usage: m4.sh [--ares]' >&2; exit 2 ;;
 esac
done
# Sound-only pack for the engine scenes; the game pack (map, game resources,
# every tile, sound) for the gameplay scenes.
sound_pack="$BUILD_DIR/sound.pack" game_pack="$BUILD_DIR/game.pack"
(cd "$ROOT" && python3 -m tools.cook.n64_snd --data "$data" --music --pack "$sound_pack" --report "$evidence/sound-report.json")
(cd "$ROOT" && python3 -m tools.cook.n64_pack --data "$data" --maps e1m1 --game --tiles all --sound -o "$game_pack" \
  --report "$BUILD_DIR/game.json" >/dev/null)
checks=(--checks "$ROOT/test/run/m4-checks.py")
scene() { # mode name [driver]: one scene, its own pack and game
 local mode=$1 name=$2 driver=${3:-} hold=${B64_SND_HOLD:-}
 local wav="$evidence/$mode-$name${hold:+-hold-${hold/,/-}}.wav"
 if [[ $name == play* ]]; then
  B64_GAME=blood B64_PACK="$game_pack" B64_SCENE_TEST_SOURCES="$driver" B64_SND_WAV="$wav" B64_SND_HOLD="$hold" \
   HOST_TIMEOUT=300 ARES_TIMEOUT="${ARES_TIMEOUT:-600}" \
   "$ROOT/test/run/scene.sh" "--$mode" -j 1 "${checks[@]}" "$ROOT/test/scenes/m4-$name.route"
 else
  B64_PACK="$sound_pack" B64_SCENE_TEST_SOURCES="$driver" B64_SND_WAV="$wav" B64_SND_HOLD="$hold" \
   "$ROOT/test/run/scene.sh" "--$mode" -j 1 "${checks[@]}" "$ROOT/test/scenes/m4-$name.route"
 fi
}
run() { # mode name
 local mode=$1 name=$2 driver=
 [[ $name == play ]] || driver="engine/snd/scene-$name.c"
 scene "$mode" "$name" "$driver" | tee -a "$evidence/$mode.txt"
}
control() { # mode name: the starved scene must fail on its underrun check
 local mode=$1 name=$2 out
 if out=$(scene "$mode" "$name" "engine/snd/scene-$name.c" 2>&1); then
  echo "m4: negative control $name passed its underrun check ($mode): the gate cannot see a starved stream" >&2; exit 1
 fi
 grep -q 'underruns=[1-9][0-9]*, expected =0' <<<"$out" || { echo "$out" >&2; echo "m4: control $name failed for another reason" >&2; exit 1; }
 echo "m4 control $name FAIL as required ($mode): $(grep -o 'snd-[a-z]*: underruns=[0-9]*, expected =0' <<<"$out")" | tee -a "$evidence/$mode.txt"
}
held() { # name: held jobs write the unhindered WAV; the blind control does not
 local name=$1 driver= hold now blind
 [[ $name == play ]] || driver="engine/snd/scene-$name.c"
 for hold in 1,now 1 1,blind; do B64_SND_HOLD=$hold scene host "$name" "$driver" >/dev/null; done
 now=$(sha256sum <"$evidence/host-$name-hold-1-now.wav") hold=$(sha256sum <"$evidence/host-$name-hold-1.wav")
 blind=$(sha256sum <"$evidence/host-$name-hold-1-blind.wav")
 [[ $hold == "$now" ]] || { echo "m4: held jobs changed m4-$name's output (a read over a queued job's slot)" >&2; exit 1; }
 [[ $blind != "$now" ]] || { echo "m4: blind control m4-$name matched: the held check cannot see a slot read over" >&2; exit 1; }
 echo "m4 held m4-$name PASS (host): WAV of jobs held a pump = unhindered ${now:0:16}, blind control differs ${blind:0:16}" \
  | tee -a "$evidence/host.txt"
}
: >"$evidence/host.txt"
make -C "$ROOT" --no-print-directory host unit provcheck
modes=(host)
[[ $ares == 1 ]] && modes+=(ares)
for mode in "${modes[@]}"; do
 [[ $mode == ares ]] && { : >"$evidence/ares.txt"; export ARES_EXPANSION_PAK=false; }
 for name in burst ambient music bench play; do run "$mode" "$name"; done
 control "$mode" starve
 control "$mode" playstarve
done
for name in burst ambient music bench play; do held "$name"; done
if [[ $ares == 1 ]]; then echo 'M4 PASS (host and ares at 4 MiB)'; else echo 'M4 PASS (host only; cart gates need --ares)'; fi
