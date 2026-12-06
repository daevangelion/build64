#!/bin/sh
# SPDX-License-Identifier: MIT
# Run one Duke Nukem 3D oracle job headless. Inside the vault namespace:
#   podman unshare sh ~/.build64-dirty/oracle-duke/run-job.sh <job-file> [<run-name>]
# Game data: DUKE3D.GRP from $B64_DATA (default $B64_WORK/data/duke), read-only;
# only the GRP is linked, so the CON scripts are the GRP's own.
# Installed into the vault by build64's test/oracle/duke/build.sh.
set -eu
V=$(cd "$(dirname "$0")" && pwd)
JOB=$(realpath "$1")
R=$V/run/${2:-job}
DATA=${B64_DATA:-${B64_WORK:-$HOME/work/build64}/data/duke}
rm -rf "$R"
mkdir -p "$R"
for d in $(awk '$1=="out"{print $2}' "$JOB"); do mkdir -p "$d"; done
cd "$R"
# the game searches the working directory (no user profile directory, no
# settings carried over). Settings given: no effects or music device, a
# 320x200 8-bit window; the rest at the game's defaults.
: > user_profiles_disabled
printf '[Setup]\nForceSetup = 0\n[Screen Setup]\nScreenMode = 0\nScreenWidth = 320\nScreenHeight = 200\nScreenBPP = 8\n[Sound Setup]\nFXDevice = -1\nMusicDevice = -1\nSoundToggle = 0\nMusicToggle = 0\n[Controls]\nUseJoystick = 0\nUseMouse = 0\n' > duke3d.cfg
ln -s "$DATA/DUKE3D.GRP" duke3d.grp
# address randomisation off: a saved game holds a raw pointer (the player
# records' palette), so its bytes repeat only at fixed addresses
if ! HOME=$R DUKE3DGRP=duke3d.grp SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy B64_ORACLE_JOB=$JOB \
    setarch "$(uname -m)" -R "$V/jfduke3d/duke3d" -nosetup > "$R/stdout.log" 2>&1; then
  echo "oracle job failed: $JOB (log: $R/stdout.log)" >&2
  tail -n 15 "$R/stdout.log" >&2
  exit 1
fi
