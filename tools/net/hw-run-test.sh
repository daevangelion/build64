#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The bridge's start in tools/net/hw-run.sh, without a console (bridge.py --listen, the REHEARSE=1 path) and
# with a device made busy by B64_BRIDGE_FAKE_BUSY (as the SC64 right after `sc64deployer upload`):
#   retry  bridge.py --listen busy 3 times: it retries and logs `bridge: ready` within its ~5 s window;
#   fail   hw-run.sh REHEARSE=1 with the device busy for good: exit 1, the bridge's busy message on stderr, and no
#          instruction to the player (`the PC as the cart`, `press RESET`) printed.
# No build needed: hw-run's B64_HW is a stand-in directory (it never gets past the bridge).
#
#   tools/net/hw-run-test.sh        exit 0 PASS, 1 FAIL
set -uo pipefail
T="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
fail=0
check() { if eval "$2"; then echo "hw-run-test: $1: ok"; else echo "hw-run-test: $1: FAIL"; fail=1; fi; }

B64_BRIDGE_FAKE_BUSY=3 python3 "$T/tools/net/bridge.py" --listen "$tmp/r.sock" --log "$tmp/retry.log" 2> "$tmp/retry.err" &
pid=$!
for _ in $(seq 100); do grep -qs 'bridge: ready' "$tmp/retry.log" && break; kill -0 $pid 2>/dev/null || break; sleep 0.1; done
check "retry: busy 3 times, then ready" "grep -qs 'bridge: ready' '$tmp/retry.log' && [[ \$(grep -c 'busy.*retrying' '$tmp/retry.log') == 3 ]]"
kill -TERM $pid 2>/dev/null; wait $pid 2>/dev/null

mkdir -p "$tmp/hw/srv/host"
printf '#!/bin/sh\nexit 1\n' > "$tmp/hw/srv/host/b64-server"; chmod +x "$tmp/hw/srv/host/b64-server"
start=$SECONDS
B64_HW="$tmp/hw" REHEARSE=1 PORT=27999 B64_BRIDGE_FAKE_BUSY=1000 "$T/tools/net/hw-run.sh" e1m1 0 > "$tmp/run.out" 2> "$tmp/run.err"
rc=$?
check "fail: hw-run exits 1 (rc=$rc, $((SECONDS - start)) s)" "((rc == 1))"
check "fail: the bridge's busy message on stderr" "grep -q 'did not start: .*is busy' '$tmp/run.err'"
check "fail: no instruction to the player" "! grep -qE 'the PC as the cart|press RESET' '$tmp/run.out' '$tmp/run.err'"
((fail)) && { echo '--- hw-run stdout'; cat "$tmp/run.out"; echo '--- stderr'; cat "$tmp/run.err"; }
echo "hw-run-test: $( ((fail)) && echo FAIL || echo PASS)"
exit "$fail"
