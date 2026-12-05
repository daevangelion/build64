#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The online link end to end (docs/design/net.md section 6): b64-server,
# tools/net/bridge.py and a client, then the client's, bridge's and
# server's summaries.
#
#   test/run/net.sh host    the host front end's JOIN SERVER
#                           (test/scenes/net-link-host.route, 900 ticks)
#                           through the bridge's local socket
#   test/run/net.sh ares    the cart's JOIN SERVER (test/scenes/net-link.route,
#                           3,000 ticks) on ares with its SC64 USB model
#                           (ARES_SC64=1) through the bridge's FIFOs
#
# The link check (the default routes; with NET_ROUTE the route's own
# observations decide): the QW client's counts at its last tick (the front
# logs them while online) pass when the client is still PLAYING with no drop
# reason, the server acknowledged its usercmds (acked: qw-client-stats
# pred_ticks, the frames whose U was its own usercmd, > 0), and the acks
# still arrive at its end: the newest usercmd made minus the newest a frame
# acknowledged as its own (qw-client-cmds newest - acked_newest) is at most
# LINK_BEHIND_MAX ticks (one second).
#
# Env: BUILD_DIR (required; the client's scene build and the server build
# go below it), B64_PACK (required: a cooked pack holding e1m1; the server
# runs Blood from its route, b64-server needs one; the client's front end
# needs --game --ui, the cart's a whole-cart pack), NET_PORT (UDP, default
# 27464), NET_ROUTE (the client's route in place of the default),
# NET_SERVER_ROUTE (the server's route, default
# test/scenes/net-qw-server-e1m1.route), NET_TICK_US (the server's tick,
# default 33333 on the host, 58000 on ares, as test/run/net-qw.py n64; about
# 95000 matches ares' pace under load), ARES_TIMEOUT (default 1500),
# NET_RELAY (tools/net/relay.py's impairment arguments: the relay sits
# between the bridge and the server on NET_RELAY_PORT, default NET_PORT +
# 1000; the negative controls of the link check, for example
# NET_RELAY="--only up --loss 1 --impair-at 20": the acks stop mid-session).
# Artifacts: BUILD_DIR/net-<mode>/{server,bridge,relay}.log and the scene's own.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
mode=${1:-}
[[ $mode == host || $mode == ares ]] || { echo 'usage: net.sh host|ares' >&2; exit 2; }
: "${BUILD_DIR:?BUILD_DIR required}"
out=$BUILD_DIR/net-$mode
server_build=$BUILD_DIR/net-server
port=${NET_PORT:-27464}
LINK_BEHIND_MAX=30
link_check=0; [[ -z ${NET_ROUTE:-} ]] && link_check=1
if [[ $mode == host ]]; then tick_us=${NET_TICK_US:-33333}; else tick_us=${NET_TICK_US:-58000}; fi
mkdir -p "$out" "$server_build"
rm -f "$out"/server.log "$out"/bridge.log "$out"/relay.log "$out"/usb-in "$out"/usb-out "$out"/bridge.sock
cd "$ROOT"
pids=()
cleanup() {
 local pid
 for pid in "${pids[@]}"; do kill -TERM "$pid" 2>/dev/null || true; done
 for pid in "${pids[@]}"; do wait "$pid" 2>/dev/null || true; done
}
trap cleanup EXIT
: "${B64_PACK:?B64_PACK required (b64-server runs a game route)}"
server_route=${NET_SERVER_ROUTE:-test/scenes/net-qw-server-e1m1.route}
make --no-print-directory -j4 BUILD_DIR="$server_build" B64_GAME=blood B64_PACK="$B64_PACK" \
 SCENE="$server_route" server >"$out/server-build.log" 2>&1
python3 tools/routec/routec.py "$server_route" -o "$server_build/server.rbc"
server_args=(--cart "$server_build/build64.z64" --route "$server_build/server.rbc")
order=${NET_ORDER:-bridge-first}
case $order in bridge-first|console-first|server-late) ;; *) echo 'net.sh: NET_ORDER bridge-first|console-first|server-late' >&2; exit 2;; esac
server=("$server_build/host/b64-server" --port "$port" --tick-us "$tick_us" "${server_args[@]}")
if [[ $order == server-late ]]; then
 # The server starts NET_LATE seconds after the client's HELLO reached the bridge.
 ( until grep -qs 'client HELLO' "$out/bridge.log"; do sleep 0.5; done; sleep "${NET_LATE:-8}"
   echo "net.sh: server starts $(date +%T)" >&2; exec "${server[@]}" >"$out/server.log" 2>&1 ) &
else
 "${server[@]}" >"$out/server.log" 2>&1 &
fi
pids+=($!)
# The bridge's server: b64-server, or the relay in front of it (NET_RELAY).
bridge_port=$port
if [[ -n ${NET_RELAY:-} ]]; then
 bridge_port=${NET_RELAY_PORT:-$((port + 1000))}
 read -ra relay_args <<<"$NET_RELAY"
 python3 -u tools/net/relay.py --listen "$bridge_port" --server "127.0.0.1:$port" --log "$out/relay.log" \
  "${relay_args[@]}" &
 pids+=($!)
 for _ in $(seq 50); do grep -qs 'relay: listen ' "$out/relay.log" && break; sleep 0.1; done
 grep -qs 'relay: listen ' "$out/relay.log" || { echo "net.sh: the relay did not start (NET_RELAY=$NET_RELAY)" >&2; exit 2; }
 echo "net.sh: relay $NET_RELAY on $bridge_port $(date +%T)" >&2
fi
bridge() {
 if [[ $mode == host ]]; then
  python3 tools/net/bridge.py --server "127.0.0.1:$bridge_port" --listen "$out/bridge.sock" --log "$out/bridge.log" &
  pids+=($!)
  for _ in $(seq 50); do [[ -S $out/bridge.sock ]] && break; sleep 0.1; done
 else
  python3 tools/net/bridge.py --server "127.0.0.1:$bridge_port" --fifo "$out/usb-in" "$out/usb-out" --log "$out/bridge.log" &
  pids+=($!)
  for _ in $(seq 50); do [[ -p $out/usb-out ]] && break; sleep 0.1; done
 fi
 echo "net.sh: bridge up $(date +%T)" >&2
}
if [[ $mode == host ]]; then
 route=${NET_ROUTE:-test/scenes/net-link-host.route}
 client=(env B64_NET_SOCKET="$out/bridge.sock" HOST_TIMEOUT="${HOST_TIMEOUT:-120}" test/run/scene.sh --host "$route")
else
 route=${NET_ROUTE:-test/scenes/net-link.route}
 client=(env ARES_SC64=1 ARES_SC64_USB_IN="$out/usb-in" ARES_SC64_USB_OUT="$out/usb-out" ARES_TIMEOUT="${ARES_TIMEOUT:-1500}"
         test/run/scene.sh --ares "$route")
fi
status=0
if [[ $order == console-first ]]; then
 # The client first: on the host it keeps trying the bridge's socket; ares needs
 # its FIFOs to exist and have a reader, which this shell holds until the bridge
 # has them too (the cart's frames wait in the pipe, as in the SC64).
 if [[ $mode == ares ]]; then
  for f in "$out/usb-in" "$out/usb-out"; do [[ -p $f ]] || mkfifo "$f"; done
  exec 7<>"$out/usb-in" 8<>"$out/usb-out"
 fi
 # The scene's build comes first: the lead counts from the client running
 # (the host process up; the cart's log past boot).
 sc=$(awk '$1 == "scene" { print $2; exit }' "$route")
 rm -f "$BUILD_DIR/scenes/$mode/$sc/engine.log"
 "${client[@]}" & cpid=$!
 for _ in $(seq 1800); do
  if [[ $mode == host ]]; then pgrep -f "b64-host .*scenes/host/$sc/scene.rbc" >/dev/null && break
  else grep -aqsE '^(ui: front end|qw-client: |net: )' "$BUILD_DIR/scenes/ares/$sc/engine.log" && break; fi
  kill -0 "$cpid" 2>/dev/null || break
  sleep 0.5
 done
 echo "net.sh: client running $(date +%T); the bridge in ${NET_LEAD:-10} s" >&2
 sleep "${NET_LEAD:-10}"
 bridge
 wait "$cpid" || status=$?
 [[ $mode == ares ]] && exec 7>&- 8>&-
else
 bridge
 "${client[@]}" || status=$?
fi
scene=$BUILD_DIR/scenes/$mode/$(awk '$1 == "scene" { print $2; exit }' "$route")
cleanup
pids=()
grep -ah '^\(net: \(frames_out\|usb\)\|qw-client: end\|qw-client-cmds:\)' "$scene/engine.log" || true
grep -h 'bridge: summary' "$out/bridge.log" || true
grep -h '^\(server: client\|qw-server: end\)' "$out/server.log" | tail -5 || true
[[ -s $out/relay.log ]] && { grep -h 'relay: \(impairment\|summary\)' "$out/relay.log" || true; }
if ((link_check)); then
 # The link check: the client's own counts at its last tick (see the head).
 log=$scene/engine.log
 end=$(grep -a '^qw-client: end ' "$log" | tail -1 || true)
 stats=$(grep -a '^qw-client-stats: ' "$log" | tail -1 || true)
 cmds=$(grep -a '^qw-client-cmds: ' "$log" | tail -1 || true)
 val() { [[ $2 =~ (^|[[:space:]])$1=([^[:space:]]*) ]] && echo "${BASH_REMATCH[2]}" || echo none; }
 state=$(val state "$end"); reason=${end#*drop_reason=}; [[ $end == *drop_reason=* ]] || reason=none
 acked=$(val pred_ticks "$stats"); subst=$(val pred_substituted "$stats")
 made=$(val made "$cmds"); newest=$(val newest "$cmds"); acked_newest=$(val acked_newest "$cmds")
 behind=none
 [[ $newest =~ ^[0-9]+$ && $acked_newest =~ ^[0-9]+$ ]] && behind=$((newest - acked_newest))
 why=()
 [[ $state == PLAYING && $reason == none ]] || why+=("client not PLAYING at its end (state=$state drop_reason=$reason)")
 [[ $acked =~ ^[0-9]+$ ]] && ((acked > 0)) || why+=("no usercmd acknowledged (acked=$acked)")
 [[ $behind =~ ^-?[0-9]+$ ]] && ((behind <= LINK_BEHIND_MAX)) ||
  why+=("acks stopped: the newest acknowledged usercmd $behind ticks behind the newest made (max $LINK_BEHIND_MAX)")
 echo "net.sh: link state=$state drop_reason=$reason acked=$acked substituted=$subst made=$made newest=$newest" \
  "acked_newest=$acked_newest behind=$behind"
 if ((${#why[@]})); then
  printf 'net.sh: link FAIL: %s\n' "${why[@]}"
  status=1
 else
  echo "net.sh: link PASS"
 fi
fi
exit "$status"
