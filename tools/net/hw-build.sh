#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Online play on real hardware (docs/design/net.md 7, the full QW client):
# build everything tools/net/hw-run.sh needs, from this tree.
#
#   tools/net/hw-build.sh [OUT]     (OUT default $B64_WORK/builds/net-qw-hw)
#
# OUT/rom/build64-blood-net-SHA.z64: the shipping cart ROM (test/run/ship.sh
# blood; OUT/rom/client.z64 links to it). OUT/srv: b64-server, b64-host (the
# bots), b64-pc and a ROM linked from the same pack (SERVERINFO's content id
# is the pack table's CRC: a client with another pack is refused at join).
# OUT/*.rbc: the BB1 and E1M1 server routes and the bots' pads.
# OUT/custom: the custom-map fixture (test/run/net_custom_fixture.py: bbcustom.map with its own ART in art/, and
# bbbig.map with 40 more 256x256 tiles in bigart/), for hw-run.sh custom (docs/specs/net-custommaps.md 7 item 4).
# Env: B64_COOK_VENV, B64_DATA as test/run/ship.sh.
set -euo pipefail
T="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export B64_WORK="${B64_WORK:-$HOME/work/build64}"
o=${1:-$B64_WORK/builds/net-qw-hw}
mkdir -p "$o"; H="$(cd "$o" && pwd)"
case "$H/" in "$T"/*) echo "hw-build: OUT must be outside the tree" >&2; exit 2;; esac
cd "$T"
unset HOST_TIMEOUT SCENE ROUTE_PAD B64_PACK B64_GAME B64_TEST MAKEFLAGS
sha=$(git rev-parse --short HEAD)
mkdir -p "$H/rom" "$H/ship"
# 1. The cart ROM, cooked and linked exactly as a delivery (whole blood cart, B64_TEST=0).
BUILD_DIR="$H/ship" TMPDIR="$H/ship/tmp" test/run/ship.sh "$H/rom" blood
mv "$H/rom/build64-blood-$sha.z64" "$H/rom/build64-blood-net-$sha.z64"
ln -sfn "build64-blood-net-$sha.z64" "$H/rom/client.z64"
# 2. Server, bots and PC client from the same pack.
make -j4 --no-print-directory BUILD_DIR="$H/srv" B64_GAME=blood B64_TEST=0 ROUTE_PAD=4096 \
  SCENE=test/scenes/cart-blood.route B64_PACK="$H/ship/packs/blood.pack" rom host server pc > "$H/srv.log" 2>&1 \
  || { tail -n 20 "$H/srv.log" >&2; exit 1; }
cmp -s "$H/srv/build64.z64" "$H/ship/rom-blood/build64.z64" || echo "hw-build: note: srv ROM differs from the shipping ROM (same pack)"
python3 tools/fatal/archive.py "$H/srv/build64.elf" > /dev/null   # the fatal screen's ELF archive (ship.sh archives the cart's)
# 3. Routes: the BB1 and E1M1 servers, the bots' pads.
for r in net-qw-server-bb1 net-qw-server-e1m1 net-qw-bb1-pads; do
  python3 tools/routec/routec.py "test/scenes/$r.route" -o "$H/$r.rbc"
done
# 4. The custom-map fixture (made from the player's data, never committed).
env $(python3 -m tools.cook.venv | tr '\n' ' ') test/run/net_custom_fixture.py "$H/custom" --big 40 > /dev/null
rm -rf "$H/ship/rom-blood" "$H/ship/tmp"
echo "hw-build: ROM $H/rom/build64-blood-net-$sha.z64 ($(stat -c %s "$H/rom/build64-blood-net-$sha.z64") B," \
  "sha256 $(sha256sum "$H/rom/build64-blood-net-$sha.z64" | cut -d' ' -f1)); server $H/srv/host/b64-server"
