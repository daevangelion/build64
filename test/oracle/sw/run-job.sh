#!/bin/sh
# SPDX-License-Identifier: MIT
# Run one Shadow Warrior oracle job headless. Inside the vault namespace:
#   B64_SW_GAME=sw|wt|td podman unshare sh ~/.build64-dirty/oracle-sw/run-job.sh <job-file> [<run-name>]
# sw: Shadow Warrior (SW.GRP); wt: Wanton Destruction (WT.GRP, its own level
# table); td: Twin Dragon (SW.GRP with the add-on's loose maps, art and sounds
# from dragon/ found first, as the game's file search does for loose files).
# Installed into the vault by build64's test/oracle/sw/build.sh.
set -eu
V=$(cd "$(dirname "$0")" && pwd)
JOB=$(realpath "$1")
R=$V/run/${2:-job}
DATA=${B64_DATA:-${B64_WORK:-$HOME/work/build64}/data/sw}
GAME=${B64_SW_GAME:-sw}
rm -rf "$R"
mkdir -p "$R"
for d in $(awk '$1=="out"{print $2}' "$JOB"); do mkdir -p "$d"; done
cd "$R"
# the game searches the working directory (no user profile directory, no config carried over);
# settings given: no music device (the setup program's "None"; FX stays on SDL's
# dummy driver: with no FX device the game crashes in FX_SetVolume at map start). Mouse
# speed, music volume and effects volume at the game's defaults: without the keys the game
# takes them from uninitialised locals, which differ per process and reach the saved settings
# (the effects volume through the FX driver's clamp to 0..255)
: > user_profiles_disabled
printf '[Sound Setup]\nMusicDevice = -1\nFXVolume = 192\nMusicVolume = 128\n[Controls]\nMouseSensitivity = 32768\n' > sw.cfg
case $GAME in
  sw) ln -s "$DATA/SW.GRP" sw.grp; GRP=sw.grp ;;
  wt) ln -s "$DATA/WT.GRP" wt.grp; GRP=wt.grp ;;
  td)
    ln -s "$DATA/SW.GRP" sw.grp; GRP=sw.grp
    for f in "$DATA"/dragon/*; do
      b=$(basename "$f")
      case $b in
        *.MAP|*.ART|*.VOC|*.ANM|*.IAF) ln -s "$f" "$(printf '%s' "$b" | tr 'A-Z' 'a-z')" ;;
      esac
    done
    ;;
  *) echo "run-job.sh: B64_SW_GAME must be sw, wt or td" >&2; exit 1 ;;
esac
if ! HOME=$R SWGRP=$GRP SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy B64_ORACLE_JOB=$JOB \
    "$V/jfsw/sw" -nosetup > "$R/stdout.log" 2>&1; then
  echo "oracle job failed: $JOB (log: $R/stdout.log)" >&2
  tail -n 15 "$R/stdout.log" >&2
  exit 1
fi
