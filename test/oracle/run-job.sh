#!/bin/sh
# SPDX-License-Identifier: MIT
# Run one oracle job headless. Inside the vault namespace:
#   podman unshare sh ~/.build64-dirty/oracle/run-job.sh <job-file> [<run-name>]
# B64_CRYPTIC=1 selects the Cryptic Passage add-on (its INI, maps and the two
# ART files that replace the base game's).
# Installed into the vault by build64's test/oracle/build.sh.
set -eu
V=$(cd "$(dirname "$0")" && pwd)
JOB=$(realpath "$1")
R=$V/run/${2:-job}
DATA=${B64_DATA:-${B64_WORK:-$HOME/work/build64}/data/blood}
rm -rf "$R"
mkdir -p "$R"
for d in $(awk '$1=="out"{print $2}' "$JOB"); do mkdir -p "$d"; done
cd "$R"
set -- -usecwd "-j=$DATA" -nosetup -quick -nodemo
if [ "${B64_CRYPTIC:-0}" = 1 ]; then
  set -- -usecwd "-j=$DATA/cryptic" "-j=$DATA" -ini=CRYPTIC.INI -nosetup -quick -nodemo
  # The add-on's INI names two extra ART files, CPART07.AR_ and CPART15.AR_,
  # that the game loads over the base tiles. The data extract holds them as
  # cryptic/tiles007.ART and cryptic/tiles015.ART: give them their names back.
  ln -s "$DATA/cryptic/tiles007.ART" "$R/CPART07.AR_"
  ln -s "$DATA/cryptic/tiles015.ART" "$R/CPART15.AR_"
fi
if ! HOME=$R SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy B64_ORACLE_JOB=$JOB \
    "$V/nblood/nblood" "$@" > "$R/stdout.log" 2>&1; then
  echo "oracle job failed: $JOB (log: $R/stdout.log)" >&2
  tail -n 15 "$R/stdout.log" >&2
  exit 1
fi
