#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The shipping ROMs (docs/formats/n64-pack.md section 5, docs/architecture.md
# 9.8): Blood as the two-cart set (tools/cook/carts.py), the shareware, and
# on request the whole campaign as one cart. Per ROM: its pack cooked from the
# player's data into BUILD_DIR/packs with its maps' static lists (--lists,
# n64-pack.md 7) in the pinned cook venv (tools/cook/venv.py, the same pack
# tools/build.py cooks), the shipping build (B64_TEST=0,
# ROUTE_PAD=4096, test/scenes/cart-blood.route), the size gate of the ROM
# rule, the code-frame fit proof of every map of its pack (make codefit:
# tools/cook/codefit.py on the same build's host; a failing map stops the
# ROM), and the ROM copied to OUTDIR as
#   build64-blood-<sha>.z64            cart 1, Blood (--cart blood)
#   build64-blood-pp-cp-<sha>.z64      cart 2, Plasma Pak & Cryptic Passage (--cart pp-cp)
#   build64-blood-shareware-<sha>.z64  the shareware (--data-set shareware)
#   build64-blood-campaign-<sha>.z64   the whole campaign on one cart (68 maps)
# <sha> is the tree's HEAD (short). Checks run on copies, never on OUTDIR's
# files (ares writes save files beside the ROM it runs).
# Each ROM's ELF goes to the fatal screen's archive, $B64_WORK/elf/<build id>.elf
# (tools/fatal/archive.py), where tools/fatal/decode.py finds it.
#
#   test/run/ship.sh OUTDIR [blood] [pp-cp] [shareware] [campaign]
#     (default: blood pp-cp shareware)
# Env: BUILD_DIR (default $B64_WORK/builds/ship), TMPDIR, B64_DATA (default
#      $B64_WORK/data/blood), B64_COOK_VENV (default $B64_WORK/venv-cook).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
[[ $# -ge 1 ]] || { echo 'usage: ship.sh OUTDIR [blood] [pp-cp] [shareware] [campaign]' >&2; exit 2; }
out=$1; shift
kinds=("$@"); [[ ${#kinds[@]} -gt 0 ]] || kinds=(blood pp-cp shareware)
work="${B64_WORK:-$HOME/work/build64}"
export BUILD_DIR="${BUILD_DIR:-$work/builds/ship}"
export TMPDIR="${TMPDIR:-$BUILD_DIR/tmp}"
data="${B64_DATA:-$work/data/blood}"
cd "$ROOT"
sha=$(git rev-parse --short HEAD)
mkdir -p "$out" "$TMPDIR" "$BUILD_DIR/packs"
# the cook's env arguments: its settings, then the venv's interpreter
cookenv=$(python3 -m tools.cook.venv)
mapfile -t cookpy <<< "$cookenv"
for kind in "${kinds[@]}"; do
 pack="$BUILD_DIR/packs/$kind.pack"
 case $kind in
  blood|pp-cp) cook=(--data "$data" --cart "$kind" --art effect=rows:1); name=blood; [[ $kind == pp-cp ]] && name=blood-pp-cp ;;
  shareware) cook=(--data-set shareware --maps e1m1,e1m2,e1m3,e1m4,e1m5,e1m6,e1m7,e1m8); name=blood-shareware ;;
  campaign) cook=(--data "$data" --maps "$(python3 -c 'import sys; sys.path.insert(0, "test/run"); import campaign; print(",".join(campaign.MAPS))')"
                  --art effect=rows:1); name=blood-campaign ;;
  *) echo "ship: unknown ROM $kind" >&2; exit 2 ;;
 esac
 env "${cookpy[@]}" -m tools.cook.n64_pack "${cook[@]}" --game --tiles all --sound --ui --lists -o "$pack" \
  --report "${pack%.pack}.json" > "${pack%.pack}.log"
 tail -n 1 "${pack%.pack}.log"
 env -u MAKEFLAGS -u SCENE -u ROUTE_PAD -u B64_PACK -u B64_GAME -u B64_TEST make -j4 --no-print-directory \
  BUILD_DIR="$BUILD_DIR/rom-$kind" B64_PACK="$pack" B64_GAME=blood B64_TEST=0 ROUTE_PAD=4096 \
  SCENE=test/scenes/cart-blood.route rom codefit > "$BUILD_DIR/rom-$kind.log" 2>&1 \
  || { echo "ship: $kind: the ROM did not build (tail of $BUILD_DIR/rom-$kind.log):" >&2; tail -n 5 "$BUILD_DIR/rom-$kind.log" >&2; exit 1; }
 grep -E '^codefit: [0-9]+ maps|^codefit: control' "$BUILD_DIR/rom-$kind.log"
 rom="$out/build64-$name-$sha.z64"
 cp "$BUILD_DIR/rom-$kind/build64.z64" "$rom"
 elf=$(B64_WORK="$work" python3 tools/fatal/archive.py "$BUILD_DIR/rom-$kind/build64.elf")
 echo "ship: $kind -> $rom $(stat -c %s "$rom") bytes, sha256 $(sha256sum "$rom" | cut -c1-16), ELF $elf"
done
