#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Game trace gate (docs/architecture.md section 9; M2): one trace scene
# (`game NAME input FILE`) on the host and, with --ares, on ares at 4 MiB;
# the cart's state hashes compared with the host's tick by tick, and with
# --reference FILE (e.g. the game's own host trace of the same input) the
# host's with that file. Negative controls through the same path: a copy of
# the host trace with one hash changed must fail the compare, and the scene
# must fail closed, naming its game, in a build that links no game.
#
#   test/run/trace.sh [--ares] [--reference FILE] ROUTE
# Env: BUILD_DIR (default $B64_WORK/builds/trace), TMPDIR, B64_DATA
#      (the data extract), ARES_TIMEOUT (default twice the route's ticks in
#      seconds, at least 600), HOST_TIMEOUT (host run seconds, default
#      ticks / 20, at least 120), TRACE_PACK_ARGS
#      (more n64_pack options, e.g. --sound once engine/snd is merged: the
#      game's map start reads effect sample sizes). B64_GAME is the route's
#      game; the engine's test game builds with B64_TEST=1.
# A match scene's pack always has the sound (--sound): the game's map start
# reads the effect sample sizes, and its hashes are compared with the game
# harness's (make blood-mp), which has them.
# The pack is cooked from the player's data into BUILD_DIR, never the
# repository.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/trace}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
ares=0 reference= route=
while [[ $# -gt 0 ]]; do
 case "$1" in
  --ares) ares=1 ;;
  --reference) reference=$2; shift ;;
  -*) echo 'usage: trace.sh [--ares] [--reference FILE] ROUTE' >&2; exit 2 ;;
  *) route=$1 ;;
 esac
 shift
done
[[ -n $route ]] || { echo 'usage: trace.sh [--ares] [--reference FILE] ROUTE' >&2; exit 2; }
route="$(cd "$(dirname "$route")" && pwd)/$(basename "$route")"
cd "$ROOT"
mkdir -p "$TMPDIR" "$BUILD_DIR/packs"
read -r scene game map play maps ticks match < <(python3 -c 'import sys, importlib.util as u
s = u.spec_from_file_location("routec", sys.argv[1]); m = u.module_from_spec(s); s.loader.exec_module(m)
meta = m.parse(sys.argv[2])[0]
print(meta["scene"], meta["game"] or "-", meta["map"] or "-", int(meta["game_play"]),
      ",".join([meta["map"] or "-"] + meta["maps"]), int(meta["ticks"], 0), int(bool(meta.get("match"))))' tools/routec/routec.py "$route")
[[ $game != - && $map != - ]] || { echo "trace: $route is not a game trace scene" >&2; exit 2; }
pack_args=(${TRACE_PACK_ARGS:-})
[[ $match == 1 ]] && pack_args+=(--sound)
# Default deadlines grow with the scene (play scenes up to 20,000 ticks):
# ares took 0.64 s of wall time per drawn tick on a loaded host (M6, E1M1
# 3,000 ticks in 32 min), later 1.05 s (CP09's episode-end route, 13,650
# ticks in 14,376 s), so 2 s per tick; the host 1/20 s per tick.
export HOST_TIMEOUT="${HOST_TIMEOUT:-$(( ticks / 20 > 120 ? ticks / 20 : 120 ))}"
export ARES_TIMEOUT="${ARES_TIMEOUT:-$(( 2 * ticks > 600 ? 2 * ticks : 600 ))}"
export B64_GAME="$game"
[[ $game == test ]] && export B64_TEST=1
# A play scene draws the 2D layer's tiles too (weapons, HUD): the whole tile store.
tiles=used
[[ $play == 1 ]] && tiles=all
export B64_PACK="$BUILD_DIR/packs/$map-game-$tiles.pack"
# The pack holds the scene's map and the maps its `maps` line names (level exits).
python3 -m tools.cook.n64_pack --data "${B64_DATA:-$work/data/blood}" --maps "$maps" --game \
 --tiles "$tiles" "${pack_args[@]}" -o "$B64_PACK" --report "$BUILD_DIR/packs/$map-game-$tiles.json"
modes=(--host)
[[ $ares == 1 ]] && modes+=(--ares)
for mode in "${modes[@]}"; do
 ARES_EXPANSION_PAK=false \
  test/run/scene.sh "$mode" -j 1 --checks test/run/trace-checks.py "$route"
done
host="$BUILD_DIR/scenes/host/$scene/trace.txt"
if [[ $ares == 1 ]]; then
 python3 test/run/trace-compare.py "$host" "$BUILD_DIR/scenes/ares/$scene/trace.txt"
fi
[[ -z $reference ]] || python3 test/run/trace-compare.py "$host" "$reference"
# Negative control 1: one hash changed (the middle tick, last digit) must fail the compare.
python3 -c 'import sys, re
text = open(sys.argv[1]).read()
ticks = re.findall(r"^tick \d+ [0-9a-f]{16}$", text, re.M)
line = ticks[len(ticks) // 2]
open(sys.argv[2], "w").write(text.replace(line, line[:-1] + ("0" if line[-1] != "0" else "1")))' "$host" "$TMPDIR/perturbed.txt"
if python3 test/run/trace-compare.py "$host" "$TMPDIR/perturbed.txt"; then
 echo "trace FAIL: the compare accepted a perturbed trace" >&2; exit 1
fi
# Negative control 2: the same scene in a build without a game fails closed, naming the game.
if B64_GAME= BUILD_DIR="$BUILD_DIR/nogame" HOST_TIMEOUT="${HOST_TIMEOUT:-120}" test/run/scene.sh --host -j 1 --checks test/run/trace-checks.py \
  "$route" >"$TMPDIR/nogame.txt" 2>&1; then
 echo "trace FAIL: the scene ran in a build without a game" >&2; exit 1
fi
grep -q "trace: scene needs the game $game and this build links no game" "$TMPDIR/nogame.txt" || {
 cat "$TMPDIR/nogame.txt" >&2; echo "trace FAIL: the no-game build did not fail closed naming $game" >&2; exit 1; }
echo "trace: no-game control failed closed: $(grep -o "trace: scene needs the game [^(]*" "$TMPDIR/nogame.txt" | head -1)"
# Negative control 3 (scenes with level exits): the pack without the exits' maps fails closed, naming the map.
if [[ $maps == *,* ]]; then
 missing=${maps#*,}; missing=${missing%%,*}
 python3 -m tools.cook.n64_pack --data "${B64_DATA:-$work/data/blood}" --maps "$map" --game \
  --tiles "$tiles" "${pack_args[@]}" -o "$BUILD_DIR/packs/$map-only.pack" >/dev/null
 if B64_PACK="$BUILD_DIR/packs/$map-only.pack" BUILD_DIR="$BUILD_DIR/nomap" HOST_TIMEOUT="${HOST_TIMEOUT:-120}" test/run/scene.sh --host -j 1 \
   --checks test/run/trace-checks.py "$route" >"$TMPDIR/nomap.txt" 2>&1; then
  echo "trace FAIL: the scene ran without map $missing in its pack" >&2; exit 1
 fi
 grep -q "map: the pack has no map $missing" "$TMPDIR/nomap.txt" || {
  cat "$TMPDIR/nomap.txt" >&2; echo "trace FAIL: the missing map $missing did not fail closed" >&2; exit 1; }
 echo "trace: missing-map control failed closed: map: the pack has no map $missing"
fi
echo "trace PASS $scene game=$game ($([[ $ares == 1 ]] && echo 'host = ares at 4 MiB' || echo 'host only; --ares for the cart'))"
