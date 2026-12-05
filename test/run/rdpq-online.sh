#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# libdragon's RDP validator over online play: the cart built with
# B64_RDPQ_DEBUG=1 B64_SHARP=1 joins b64-server's BB1 in ares (hardware-likeness
# lane) through test/run/net.sh (test/scenes/net-qw-n64-bb1-rdpq.route). The
# join loads the map with no tile resident, so the first frames draw many
# stand-ins (a tile's flat colour while its texels load). The check: no
# textured triangle drawn under a combiner that reads no texel (plat/n64/sys.c
# textured_flat); a stand-in's triangles are untextured (rsp_bakedraw.S
# tri_flat), or the RDP samples whatever TMEM holds.
#
# Env: BUILD_DIR (required: the cart's scene build and the server's go below
# it), B64_PACK (required: a pack holding bb1, the cart's and the server's),
# NET_PORT, ARES_TIMEOUT (default 1500).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
: "${BUILD_DIR:?BUILD_DIR required}"
: "${B64_PACK:?B64_PACK required (a pack holding bb1)}"
export B64_GAME=blood B64_RDPQ_DEBUG=1 B64_SHARP=1 B64_ARES_HW=1
export NET_ROUTE=test/scenes/net-qw-n64-bb1-rdpq.route NET_SERVER_ROUTE=test/scenes/net-qw-server-bb1.route
export NET_TICK_US="${NET_TICK_US:-95000}" ARES_TIMEOUT="${ARES_TIMEOUT:-1500}"
log=$BUILD_DIR/scenes/ares/net-qw-n64-bb1-rdpq/engine.log
"$ROOT/test/run/net.sh" ares
line=$(grep -a '^rdpq-validate: kinds=' "$log" | tail -1 || true)
[[ $line =~ textured_flat=([0-9]+) ]] || { echo "rdpq-online FAIL: no validator tally in $log" >&2; exit 1; }
grep -aq '^qw-client: state=PLAYING' "$log" || { echo "rdpq-online FAIL: the client never played" >&2; exit 1; }
echo "rdpq-online: ${line#rdpq-validate: }"
if (( BASH_REMATCH[1] != 0 )); then
 echo "rdpq-online FAIL: ${BASH_REMATCH[1]} textured triangles under a combiner without texels" >&2
 exit 1
fi
echo "rdpq-online PASS"
