#!/bin/sh
# SPDX-License-Identifier: MIT
# Oracle driver (dirty side only; it enters the vault with `podman unshare`).
#   run.sh build              build the oracle in the vault (build.sh)
#   run.sh list               capture sets
#   run.sh <set>... | all     capture into $B64_WORK/fixtures
#   run.sh verify [<set>...]  two fresh captures per set, compared file by file
#   run.sh check              re-read every fixture named by the manifests
#   run.sh play gen|run|verify [<map>...]   long play sessions (play.py)
#   run.sh campaign list|gen|run|verify     one session and start picture per map (campaign.py)
#   run.sh mp list|run|verify [<key>...]    multiplayer sessions (mp.py)
# See README.md; layouts in docs/specs/oracle-fixtures.md.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
case "${1:-}" in
  build) exec sh "$HERE/build.sh" ;;
  check) shift; exec python3 "$HERE/check.py" "$@" ;;
  play) shift; exec python3 "$HERE/play.py" "$@" ;;
  campaign) shift; exec python3 "$HERE/campaign.py" "$@" ;;
  mp) shift; exec python3 "$HERE/mp.py" "$@" ;;
  "") exec python3 "$HERE/capture.py" --help ;;
  *) exec python3 "$HERE/capture.py" "$@" ;;
esac
