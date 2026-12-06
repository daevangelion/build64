#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Online play on real hardware (M64 or N64 + SummerCart64, docs/design/net.md 7, the full QW client):
# the server with its bots (computer players inside b64-server, docs/specs/blood-bots.md 7) and the bridge on this PC.
#
#   tools/net/hw-run.sh [bb1|e1m1|custom] [BOTS]    default: bb1 with 3 bots
#
# Before: tools/net/hw-build.sh has run; the SC64 is on this PC's USB (the bridge opens it through libftdi, net.md
# 7.2); `sc64deployer upload` of the ROM has exited.
# Then, once hw-run says so (the bridge has claimed the SC64; a device the deployer still holds is retried for about
# 5 s): press RESET (or switch the console on), pick MULTIPLAYER > ONLINE in the main menu (controller 1 plays). A bridge that
# fails to start (busy, no access, no SC64) ends the run with its message and exit 1.
# The bridge starts first; the server starts with its bots when the cart's HELLO reaches the bridge, so a late
# join still finds a match (b64-server --bots BOTS --bot-skill BOT_SKILL; the walk graph comes from the server's
# cache, $B64_WORK/cache/bots, or is built in a few seconds). The server waits for the cart (1 client; bots do
# not count) before its clock starts. The match ends at MATCH_TICKS server ticks (default 3600: 2 minutes at 30 Hz;
# b64-server --ticks, the same end as a route's; the routes run 20,000, about 11 minutes: MATCH_TICKS=20000).
# Ctrl-C (or RUN_SECONDS) ends the run in order: the server
# stops (DROP to every client, which logs its end lines), then the bridge (BYE, its summary line), then the rest;
# the end lines are printed from the logs (OUT/logs/DATE).
# REHEARSE=1: the same without a console: the bridge listens on a local socket (bridge.py --listen) and the PC client
# stands in for the cart on the SC64's byte stream (B64_NET_SOCKET, net.md 3.4): JOIN SERVER from the start (--join),
# slot 0's pads of net-qw-bb1-pads (--input-route), offscreen unless SDL_VIDEODRIVER is set.
# Optional PC player: OUT/srv/pc/b64-pc --cart OUT/srv/build64.z64 --connect 127.0.0.1:27464 --name PC (it takes the
# newest bot's slot).
# ORDER (net.md 7.4, start orders): bridge-first (default; the server starts on the cart's HELLO), console-first (the
# console joins first, seen in the SC64 buffer through sc64deployer dump, or the PC stand-in starts first and keeps
# trying the socket; the bridge starts CONSOLE_LEAD seconds later, default 5), server-late (bridge first; the server
# starts SERVER_LATE seconds after the cart's HELLO, default 8, under the client's 15 s "server not responding").
# STOP_ON=bye (with no bots): the run ends once the cart has left (DISCONNECT). STOP_ON=end: the run ends once the
# server has ended (tick MATCH_TICKS: DROP "server shut down" to every client); the default with REHEARSE=1 and
# RUN_SECONDS=0. With STOP_ON=bye the server's end stops the run too.
# DROP_PACKS=1: the server's match with drop packs (b64-server --drop-packs, docs/specs/blood-droppack.md).
# Env: MATCH_TICKS (3600), BOT_SKILL (1-5, default 3), BOT_SEED (default 1), B64_HW (OUT of hw-build.sh, default
# $B64_WORK/builds/net-qw-hw), DROP_PACKS (0), PORT (27464), RUN_SECONDS (0: until Ctrl-C),
# REHEARSE (0), SC64 (the bridge's --usb: auto, a serial number or BUS:DEV; default auto), BRIDGE_STATS (the
# bridge's --stats, default 10).
# custom (docs/specs/net-custommaps.md 7 item 4): the server serves a custom map (b64-server --map, --art, its N64 fit
# proof with OUT/srv/host/b64-host) on BB1's route and slots: CUSTOM_MAP (default OUT/custom/bbcustom.map),
# CUSTOM_ART (default OUT/custom/art; "none": the map alone). The bridge downloads it, cooks it against the cart's
# ROM (OUT/rom/client.z64) and writes the cart's slot; the server's bots play the server's map. Caches in
# OUT/mapcache/{server,bridge} (CLEAR_CACHE=1 empties them first: the run downloads and cooks again).
# Exit: 0 when the run ended as asked (Ctrl-C, RUN_SECONDS, STOP_ON), 1 when the bridge, the server or the cart's
# stand-in failed, 2 on a usage error.
set -uo pipefail
T="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
H=${B64_HW:-${B64_WORK:-$HOME/work/build64}/builds/net-qw-hw}
[[ -x $H/srv/host/b64-server ]] || { echo "hw-run: no $H/srv/host/b64-server: run tools/net/hw-build.sh first (or set B64_HW)" >&2; exit 2; }
H="$(cd "$H" && pwd)"
MAP=${1:-bb1}; BOTS=${2:-3}; PORT=${PORT:-27464}; RUN_SECONDS=${RUN_SECONDS:-0}; REHEARSE=${REHEARSE:-0}
ORDER=${ORDER:-bridge-first}; CONSOLE_LEAD=${CONSOLE_LEAD:-5}; SERVER_LATE=${SERVER_LATE:-8}; STOP_ON=${STOP_ON:-}
MATCH_TICKS=${MATCH_TICKS:-3600}
BOT_SKILL=${BOT_SKILL:-3}; BOT_SEED=${BOT_SEED:-1}
[[ $MATCH_TICKS =~ ^[1-9][0-9]*$ ]] || { echo "hw-run: MATCH_TICKS takes a number of ticks, not \"$MATCH_TICKS\"" >&2; exit 2; }
[[ $BOT_SKILL =~ ^[1-5]$ ]] || { echo "hw-run: BOT_SKILL takes 1..5, not \"$BOT_SKILL\"" >&2; exit 2; }
((REHEARSE && RUN_SECONDS == 0)) && : "${STOP_ON:=end}"
case $MAP in
  bb1) srv=(--route "$H/net-qw-server-bb1.rbc" --slots 4); ((BOTS <= 3)) || { echo "hw-run: BB1 has 4 slots" >&2; exit 2; } ;;
  e1m1) srv=(--route "$H/net-qw-server-e1m1.rbc" --slots $((1 + BOTS))) ;;
  custom)
    CUSTOM_MAP=${CUSTOM_MAP:-$H/custom/bbcustom.map}; CUSTOM_ART=${CUSTOM_ART:-$H/custom/art}
    [[ -r $CUSTOM_MAP ]] || { echo "hw-run: no $CUSTOM_MAP (hw-build.sh makes OUT/custom)" >&2; exit 2; }
    srv=(--route "$H/net-qw-server-bb1.rbc" --slots 4 --map "$CUSTOM_MAP" --cook-host "$H/srv/host/b64-host")
    [[ $CUSTOM_ART == none ]] || srv+=(--art "$CUSTOM_ART")
    ((BOTS <= 3)) || { echo "hw-run: custom (BB1's route) has 4 slots" >&2; exit 2; }
    ((${CLEAR_CACHE:-0})) && rm -rf "$H/mapcache"
    mkdir -p "$H/mapcache/server" "$H/mapcache/bridge"
    # the cook (tools/cook/n64_custom.py) for the server and the bridge: this tree, the cook's interpreter
    export B64_ROOT=$T B64_COOK="env $(cd "$T" && python3 -m tools.cook.venv | tr '\n' ' ')"
    custom=(--cart "$H/rom/client.z64" --host-bin "$H/srv/host/b64-host" --map-cache "$H/mapcache/bridge") ;;
  *) echo "usage: hw-run.sh [bb1|e1m1|custom] [BOTS]" >&2; exit 2 ;;
esac
[[ ${DROP_PACKS:-0} == 1 ]] && srv+=(--drop-packs)
custom=("${custom[@]+"${custom[@]}"}")
cd "$H"; log=$H/logs/$(date +%Y%m%d-%H%M%S); mkdir -p "$log"
spid=; bpid=; cpid=
finish() {
  local rc=$?
  trap - EXIT INT TERM
  touch "$log/stop"
  # The server first: its DROP reaches every client through the still running bridge.
  [[ -n $spid ]] && { kill -TERM "$spid" 2>/dev/null; wait "$spid" 2>/dev/null; }
  sleep 2
  [[ -n $bpid ]] && { kill -TERM "$bpid" 2>/dev/null; wait "$bpid" 2>/dev/null; }
  kill -TERM ${cpid:+"$cpid"} 2>/dev/null; wait 2>/dev/null
  echo "== logs in $log"
  [[ -e $log/server.log ]] && grep -hE '^qw-server: (start|join|ready|clock|drop|timeout|end|bot)|^qw-server-client:|^qw-server-bots?:|^bots: graph|^server: client' "$log/server.log"
  if ((REHEARSE)); then grep -hE '^qw-client: (state|end)|^qw-client-stats:|^ui: (join|online end)' "$log/cart.log" | cut -c1-300
  else grep -E 'isv: (net|qw)' "$log/bridge.log" | tail -n 12; grep -E 'bridge: cart(-end)? ' "$log/bridge.log" | tail -n 2; fi
  grep -E 'summary' "$log/bridge.log" | tail -n 1
  exit "$rc"
}
trap finish EXIT
trap 'exit 0' INT TERM
sock=$log/sc64.sock
bridge() {
  if ((REHEARSE)); then
    python3 "$T/tools/net/bridge.py" --server "127.0.0.1:$PORT" --listen "$sock" --log "$log/bridge.log" "${custom[@]}" \
      2> "$log/bridge.err" &
    bpid=$!
  else
    python3 "$T/tools/net/bridge.py" --server "127.0.0.1:$PORT" --usb "${SC64:-auto}" --isv 0x03FF0000 \
      --log "$log/bridge.log" --stats "${BRIDGE_STATS:-10}" "${custom[@]}" 2> "$log/bridge.err" & bpid=$!
  fi
  # Up once it has claimed the device (bridge: ready); its exit before that is the run's failure.
  local deadline=$((SECONDS + 60))
  until grep -qs 'bridge: ready' "$log/bridge.log"; do
    if ! kill -0 "$bpid" 2>/dev/null || ((SECONDS >= deadline)); then
      echo "hw-run: the bridge did not start: $(tail -n 3 "$log/bridge.err" 2>/dev/null)" >&2
      exit 1
    fi
    sleep 0.1
  done
  echo "hw-run: bridge up ($(date +%T)), logs $log"
}
# The PC standing in for the cart: it joins at once and, with no bridge yet, keeps trying the socket (plat/host/net.c).
cart() {
  B64_NET_SOCKET=$sock SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-offscreen} "$H/srv/pc/b64-pc" --cart "$H/srv/build64.z64" \
    --join --name CART --input-route "$H/net-qw-bb1-pads.rbc" --input-slot 0 --nosound > "$log/cart.log" 2>&1 & cpid=$!
  echo "hw-run: the PC as the cart on $sock ($(date +%T))"
}
echo "hw-run: order $ORDER: server on UDP $PORT ($MAP, $BOTS bots). Ctrl-C to stop."
case $ORDER in
  bridge-first|server-late)
    bridge
    if ((REHEARSE)); then cart; else
      echo "hw-run: press RESET (or switch the console on), JOIN SERVER: the server starts on the cart's HELLO" \
        "$( [[ $ORDER == server-late ]] && echo "+ ${SERVER_LATE}s")."
    fi ;;
  console-first)
    if ((REHEARSE)); then cart; else
      # The cart's JOIN starts the client, which writes its status words (magic, seq, ...) at buffer offset
      # 0x1C00 every second (engine/net/qw_client.c status_words): read with the deployer, which may hold the
      # SC64 while no bridge does. The SC64 keeps its buffer over RESET and ROM uploads (an earlier session's
      # words and the link's DMA probe pattern stay there), so the JOIN is a new seq under the magic.
      echo "hw-run: press RESET (or switch the console on) and JOIN SERVER: the bridge starts ${CONSOLE_LEAD}s after it."
      words() { timeout 20 sc64deployer dump 0x05001C00 8 "$log/status.bin" >/dev/null 2>&1 &&
                od -An -tx1 "$log/status.bin" | tr -d ' \n'; }
      until before=$(words); do sleep 0.5; done
      until now=$(words) && [[ $now == 42363453* && $now != "$before" ]]; do sleep 0.5; done
      echo "hw-run: the cart joined ($(date +%T))"
    fi
    sleep "$CONSOLE_LEAD"
    bridge ;;
  *) echo "hw-run: ORDER is bridge-first, console-first or server-late" >&2; exit 2 ;;
esac
start=$SECONDS
until grep -qs 'client HELLO' "$log/bridge.log"; do
  kill -0 "$bpid" 2>/dev/null || exit 1
  ((RUN_SECONDS > 0 && SECONDS - start >= RUN_SECONDS)) && exit 0
  sleep 0.5
done
if [[ $ORDER == server-late ]]; then echo "hw-run: cart HELLO; the server starts in ${SERVER_LATE}s"; sleep "$SERVER_LATE"; fi
bots=(); ((BOTS > 0)) && bots=(--bots "$BOTS" --bot-skill "$BOT_SKILL" --bot-seed "$BOT_SEED")
B64_MAP_CACHE=$H/mapcache/server "$H/srv/host/b64-server" --cart "$H/srv/build64.z64" "${srv[@]}" --port "$PORT" \
  --ticks "$MATCH_TICKS" --wait-clients 1 "${bots[@]}" > "$log/server.log" 2>&1 & spid=$!
echo "hw-run: cart HELLO: server with $BOTS bots (skill $BOT_SKILL) started ($(date +%T))"
if [[ $STOP_ON == bye ]]; then
  # The run ends once the cart has left (DISCONNECT: its BYE at the server).
  until grep -qsE '^qw-server: (bye|end)' "$log/server.log"; do kill -0 "$bpid" 2>/dev/null || exit 1; sleep 1; done
  echo "hw-run: the cart left or the server ended ($(date +%T))"; sleep 2
elif [[ $STOP_ON == end ]]; then
  until grep -qs '^qw-server: end' "$log/server.log"; do kill -0 "$bpid" 2>/dev/null || exit 1; sleep 1; done
  echo "hw-run: the server ended ($(date +%T))"; sleep 3
elif ((RUN_SECONDS > 0)); then
  left=$((RUN_SECONDS - (SECONDS - start)))
  # In the background, so Ctrl-C and SIGTERM end the run at once.
  ((left > 0)) && { sleep "$left" & wait $!; }
else wait "$bpid"; fi
