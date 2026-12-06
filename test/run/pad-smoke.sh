#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The shipping ROM on the real pad path (docs/architecture.md 9.8). The cart
# runs in ares WITHOUT the test harness (th_present() is false, as on a
# console), and controller 1 is driven by key presses on the private X
# server through ares' own input mapping (test/run/ares.sh ARES_DRIVER).
# From the title: START opens the main menu, the D-pad and the stick move
# the menus, A on NEW GAME, episode 1 and the default skill starts E1M1,
# the player walks (stick) and fires (Z), START pauses, A resumes.
#
#   pad-smoke.sh ROM OUTPUT-DIR
#
# Verdict from the guest's ISViewer log: the front end reads the pad
# (scripted=0); the scene does not end (no `scene:` line) and keeps ticking
# past the route's ticks; the new game starts E1M1; the resume line shows
# the game ticks the walk and the fire took (at least 60). OUTPUT-DIR gets
# guest.log, the X screen after each step (pad-NN-NAME.png) and
# montage.png for the eye check (menu cursor moves, walk, muzzle flash and
# ammo, pause menu). The guest's log reaches ISViewer only at its flush
# points (a front-end action, a report), so the steps are timed in wall
# seconds scaled by the emulator's speed, measured on the title (the
# route's ticks from the front end's start to its `front:` line). Exit 0
# PASS, 1 FAIL, others as ares.sh (2 missing
# prerequisite, 75 no free slot, 124 deadline).
# Negative control: a ROM from before m6-padfix stops on the title at tick
# 120 and FAILs (no pace line past tick 120, no new game).
#
#   pad-smoke.sh --four ROM OUTPUT-DIR
#
# Four pads (local multiplayer, D23; controllers 2-4 keys: ares.sh): pad 1
# opens MULTIPLAYER (the main menu's third row) and its SPLIT SCREEN, sets
# four players, START,
# and on the join screen (every pad connected) starts the co-op match on
# E1M1; all four walk (sticks), turn and fire (Z) at once; player 3's
# START pauses and player 3's A resumes. Verdict: the front end reads the
# pads (scripted=0), the match starts with 4 players, player 3 paused it,
# the resume line shows at least 60 game ticks. Look at montage.png: four
# quarters, each view moved and fired.
# Env: B64_ARES_HW=1 (the hardware-likeness lane; see ares.sh),
#      ARES_BINARY, PAD_SMOKE_TIMEOUT (emulator wall seconds, default 900),
#      PAD_SMOKE_MAP (the first map of the first listed episode; default
#      the cart's, from the front end's `cart=` id (tools/cook/carts.py):
#      e6m1 on the Plasma Pak and Cryptic Passage cart (2), else e1m1),
#      TMPDIR.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
self="$ROOT/test/run/pad-smoke.sh"

if [[ ${1:-} == --drive || ${1:-} == --drive-four ]]; then
 # Run by ares.sh beside the emulator: DISPLAY, ARES_LOG, ARES_OUT.
 n=0
 fail() { echo "pad-smoke: FAIL: $*" >&2; exit 1; }
 # The latest game-loop tick the guest's log shows (a pace line every 30 ticks).
 tick() { local t; t=$(grep -aoE 'pace: tick=[0-9]+' "$ARES_LOG" | tail -n 1 || true); echo "${t#pace: tick=}"; }
 await_log() {
  local deadline=$((SECONDS + $2))
  until grep -aEq -- "$1" "$ARES_LOG"; do
   ((SECONDS < deadline)) || fail "no /$1/ in the guest log within $2 s"
   sleep 0.1
  done
 }
 # About N seconds of emulated time (at least 0.3 s of wall time each), so
 # the same script holds keys long enough on the fast and the interpreter lane.
 emu() { sleep "$(awk -v r="$rate" -v n="$1" 'BEGIN { s = r * n; if (s < 0.3 * n) s = 0.3 * n; print s }')"; }
 shot() { n=$((n + 1)); import -window root "$(printf '%s/pad-%02d-%s.png' "$ARES_OUT" "$n" "$1")"; }
 press() { xdotool keydown "$1"; emu 1; xdotool keyup "$1"; emu 1; }
 await_log 'ui: front end game [a-z]+ ' 300
 t0=$(date +%s.%N)
 await_log '^front: ticks=[0-9]+ ' 300
 t1=$(date +%s.%N)
 ticks=$(grep -aoE '^front: ticks=[0-9]+' "$ARES_LOG" | head -n 1); ticks=${ticks#front: ticks=}
 rate=$(awk -v a="$t0" -v b="$t1" -v t="$ticks" 'BEGIN { print (b - a) * 30 / t }')
 echo "pad-smoke: $rate wall seconds per emulated second on the title"
 emu 2; shot title
 if [[ $1 == --drive-four ]]; then
  # Keys of pads 1-4 (ares.sh): stick up, right; A; Z; START.
  press Return; shot main-menu
  press Down; press Down; shot main-multiplayer
  press j; shot multiplayer
  press j; shot mp-settings
  press Down; press Right; press Right; shot mp-four-players
  press Up; press Up; press j; shot join
  press j
  await_log 'play: match mode=1 players=4 ' 120
  emu 5; shot match-start
  xdotool keydown w t i c; emu 3; shot walk-all; xdotool keyup w t i c; emu 1
  xdotool keydown d h o z; emu 1; xdotool keyup d h o z; emu 1; shot turned-all
  xdotool keydown space r l KP_3; emu 1; shot fire-all; emu 1; xdotool keyup space r l KP_3; emu 1; shot after-fire
  press b; shot pause-p3
  press p
  await_log 'ui: resume game tick [0-9]+' 60
  emu 1; shot resumed
  resumed=$(grep -aoE 'ui: resume game tick [0-9]+' "$ARES_LOG" | tail -n 1); resumed=${resumed##* }
  grep -aEq 'ui: front end game [a-z]+ .* scripted=0' "$ARES_LOG" || fail "the front end did not read the pad (scripted=1)"
  grep -aEq '^ui: player 3 paused at game tick [0-9]+' "$ARES_LOG" || fail "player 3's START did not pause the match"
  ! grep -aq '^scene: ticks=' "$ARES_LOG" || fail "the scene ended (scene: line) outside the harness"
  ((resumed >= 60)) || fail "the match ran $resumed ticks before the pause (walk and fire take more)"
  echo "pad-smoke: four pads, game_ticks_at_pause=$resumed screenshots=$n"
  exit 0
 fi
 press Return; shot main-menu
 press Down; shot main-dpad-down
 press Up; shot main-dpad-up
 press s; shot main-stick-down
 press w; shot main-stick-up
 press j; shot episodes
 press Down; shot episodes-dpad-down
 press w; shot episodes-stick-up
 press j; shot skills
 press j
 cart=$(grep -aoE '^ui: front end game [a-z]+ .* cart=[0-9]+' "$ARES_LOG" | head -n 1 || true); cart=${cart##*cart=}
 case $cart in 2) first=e6m1 ;; *) first=e1m1 ;; esac
 map=${PAD_SMOKE_MAP:-$first}
 echo "pad-smoke: cart=$cart new game on $map"
 await_log "ui: new game episode=[0-9]+ skill=[0-9]+ map $map" 120
 emu 5; shot "$map-start"
 xdotool keydown w; emu 3; shot walk; xdotool keyup w; emu 1
 xdotool keydown d; emu 1; xdotool keyup d; emu 1; shot turned
 xdotool keydown space; emu 1; shot fire; emu 1; xdotool keyup space; emu 1; shot after-fire
 press Return; shot pause
 press j
 await_log 'ui: resume game tick [0-9]+' 60
 emu 1; shot resumed
 resumed=$(grep -aoE 'ui: resume game tick [0-9]+' "$ARES_LOG" | tail -n 1); resumed=${resumed##* }
 last=$(tick)
 grep -aEq 'ui: front end game [a-z]+ .* scripted=0' "$ARES_LOG" || fail "the front end did not read the pad (scripted=1)"
 ! grep -aq '^scene: ticks=' "$ARES_LOG" || fail "the scene ended (scene: line) outside the harness"
 ((${last:-0} > ticks)) || fail "the game loop's last tick in the log is ${last:-0}, not past the route's $ticks"
 ((resumed >= 60)) || fail "the game ran $resumed ticks before the pause (walk and fire take more)"
 echo "pad-smoke: guest ticks=$last game_ticks_at_pause=$resumed screenshots=$n"
 exit 0
fi

drive=--drive
[[ ${1:-} == --four ]] && { drive=--drive-four; shift; }
[[ $# == 2 ]] || { echo 'usage: pad-smoke.sh [--four] ROM OUTPUT-DIR' >&2; exit 2; }
rom=$1 out=$2
for tool in xdotool import magick; do
 command -v "$tool" >/dev/null || { echo "pad-smoke: $tool missing" >&2; exit 2; }
done
mkdir -p "$out"
rm -f -- "$out"/pad-*.png "$out/montage.png" "$out/guest.log"
code=0
ARES_HARNESS=0 ARES_DRIVER="\"$self\" $drive" \
 "$ROOT/test/run/ares.sh" "$out" "$rom" "$out/guest.log" "${PAD_SMOKE_TIMEOUT:-900}" || code=$?
shopt -s nullglob
shots=("$out"/pad-*.png)
if ((${#shots[@]})); then
 magick montage "${shots[@]}" -resize 50% -tile 4x -geometry +4+4 -title "$(basename "$rom")" \
  "$out/montage.png" 2>/dev/null || true
fi
grep -aE '^(ui|front|play|trace):' "$out/guest.log" || true
if ((code == 0)); then echo "pad-smoke: PASS $rom ($out)"; else echo "pad-smoke: FAIL $rom (exit $code; $out)"; fi
exit "$code"
