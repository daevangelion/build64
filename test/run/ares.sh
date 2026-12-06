#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (originally ac3n64 04134cc).
#
# The only way a cart ROM is run: the patched ares (test harness device at
# 0x13FE0000, plat/n64/harness.h) under a private Xvfb, Expansion Pak off,
# without video output (the harness's pictures are read from RDRAM; nothing
# is presented), holding one of four slot locks so that at most four
# emulators run on this host, started beside other emulators only while the
# host is not oversubscribed (load gate below). Direct children are required
# for kill/wait.
#
#   ares.sh OUTPUT-DIR ROM LOG TIMEOUT-SECONDS
#
# OUTPUT-DIR receives ares-test-NNNN.ppm (guest screenshots), wall.txt
# (emulator wall seconds), slot.txt, the pid files. LOG is the guest log.
# Exit: the guest's exit code; 124 emulator deadline; 75 no free slot (or the
# load gate still closed) within ARES_QUEUE_SECONDS; 2 prerequisite missing;
# 130/143 interrupted.
# Env: ARES_BINARY (another emulator build; no fallback when set),
#      ARES_EXPANSION_PAK=true (only the above-4-MiB write guard uses it),
#      ARES_QUEUE_SECONDS (default 600), TMPDIR,
#      ARES_VIDEO=gl: present frames as before 2026-12-03 (OpenGL 3.2 on
#      Mesa's llvmpipe in the Xvfb; the default with ARES_DRIVER, whose
#      commands take pictures of the X screen); none: no video output (the
#      default otherwise; tools/ares/README.md, harness speed).
#      ARES_LOAD_MAX (default: 2 x cores; 0 = no gate), ARES_LOAD_SPACING
#      (default 20 s): with another slot in use, wait (logged on stderr,
#      waited seconds in gate.txt) while the 1-minute load average is at
#      least ARES_LOAD_MAX or the last start was under ARES_LOAD_SPACING
#      seconds ago; the wait counts against ARES_QUEUE_SECONDS.
#      B64_ARES_HW=1: the hardware-likeness lane (tools/ares/README.md): the
#      ares of tools/ares/build-hw.sh (default ARES_BINARY
#      $B64_WORK/ares-hw/build/desktop-ui/ares) in the
#      interpreter, with ARES_HW_LIKE=$B64_ARES_HW_LIKE (default fetch).
#      ARES_HARNESS=0: no test harness device (th_present() is false: the
#      cart runs as on a console, without screenshots or exit); the guest's
#      ISViewer log still reaches LOG.
#      ARES_DRIVER=COMMAND: controllers 1-4 are the keyboard of the private
#      X server (the keys below; input taken without window focus), and
#      COMMAND runs beside the emulator with DISPLAY, ARES_LOG (the guest
#      log) and ARES_OUT (OUTPUT-DIR) exported; when it exits the emulator
#      is stopped and its status is the run's (test/run/pad-smoke.sh).
#      Keys (xdotool names), controller 1: stick up/down/left/right =
#      w/s/a/d, D-pad = Up/Down/Left/Right, A = j, B = k, Z = space, L = q,
#      R = e, START = Return, C-up/down/left/right = KP_8/KP_2/KP_4/KP_6.
#      Controllers 2-4 (local multiplayer, D23): stick up/down/left/right,
#      A, Z, START = 2: t/g/f/h, y, r, u; 3: i/m/n/o, p, l, b; 4: c/v/x/z,
#      KP_1, KP_3, KP_5. All four ports hold a controller in this ares.
#      Emulator keys: F1 captures the emulator's screen (the VI's output as
#      it shows it, not a frame buffer) as a PNG into OUTPUT-DIR/vi/ at the
#      next frame shown, F2 pauses or resumes, F3 advances one frame
#      (pausing first; test/run/vi-shots.sh).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
. "$ROOT/test/run/xvfb.sh"
[[ $# == 4 ]] || { echo 'usage: ares.sh output-dir rom log timeout-seconds' >&2; exit 2; }
dir=$1 rom=$2 log=$3 timeout_s=$4
work=${B64_WORK:-$HOME/work/build64}
hw=()
if [[ -n "${B64_ARES_HW:-}" ]]; then
 binary=${ARES_BINARY-$work/ares-hw/build/desktop-ui/ares}
 hw=(--setting General/ForceInterpreter=true)
 export ARES_HW_LIKE="${B64_ARES_HW_LIKE:-fetch}"
else
 binary=${ARES_BINARY-$HOME/hl64-ares/build/desktop-ui/ares}
 unset ARES_HW_LIKE
fi
harness=1
[[ ${ARES_HARNESS:-1} == 0 ]] && harness=
driver=${ARES_DRIVER:-}
video=${ARES_VIDEO:-}
[[ -n "$video" ]] || { [[ -n "$driver" ]] && video=gl || video=none; }
case $video in
 none) videodriver=None ;;
 gl) videodriver='OpenGL 3.2' ;;
 *) echo "ares: ARES_VIDEO is none or gl" >&2; exit 2 ;;
esac
pad=()
if [[ -n "$driver" ]]; then
 # Keyboard device 0x1, group 0, the ruby Xlib key index:
 # a=35 d=38 e=39 j=44 k=45 q=51 s=53 w=57 KP_2=71 KP_4=73 KP_6=75 KP_8=77
 # Up=84 Down=85 Left=86 Right=87 Return=89 space=90 (letters a..z are
 # 35..60, KP_1..KP_9 70..78).
 pad=(--setting Input/Defocus=Allow)
 for map in L-Up=57 L-Down=53 L-Left=35 L-Right=38 Pad.Up=84 Pad.Down=85 Pad.Left=86 Pad.Right=87 \
            A..South=44 X..West=45 R-Trigger=90 L-Bumper=51 R-Bumper=39 Start=89 \
            R-Up=77 R-Down=71 R-Left=73 R-Right=75; do
  pad+=(--setting "VirtualPad1/${map%%=*}=0x1/0/${map#*=}")
 done
 for map in 2/L-Up=54 2/L-Down=41 2/L-Left=40 2/L-Right=42 2/A..South=59 2/R-Trigger=52 2/Start=55 \
            3/L-Up=43 3/L-Down=47 3/L-Left=48 3/L-Right=49 3/A..South=50 3/R-Trigger=46 3/Start=36 \
            4/L-Up=37 4/L-Down=56 4/L-Left=58 4/L-Right=60 4/A..South=70 4/R-Trigger=72 4/Start=74; do
  pad+=(--setting "VirtualPad${map%%=*}=0x1/0/${map#*=}")
 done
 mkdir -p "$dir/vi"
 pad+=(--setting Hotkey/CaptureScreenshot=0x1/0/1 --setting Hotkey/PauseEmulation=0x1/0/2
       --setting Hotkey/FrameAdvance=0x1/0/3 --setting "Paths/Screenshots=$(cd "$dir/vi" && pwd)/")
 command -v xdotool >/dev/null || { echo 'ares: ARES_DRIVER needs xdotool' >&2; exit 2; }
fi
locks=$work/locks
slots=4
[[ -x "$binary" ]] || { echo "ares missing: $binary" >&2; exit 2; }
[[ -d "$locks" ]] || { echo "ares slot lock directory missing: $locks" >&2; exit 2; }
[[ -f "$rom" ]] || { echo "ares: ROM missing: $rom" >&2; exit 2; }
export TMPDIR="${TMPDIR:-$work/tmp/ares}"
mkdir -p "$dir" "$TMPDIR"
XVFB_PID= XVFB_DIR= pid= slotfd=
cleanup() {
 local child
 trap - EXIT INT TERM
 for child in "$pid" "$XVFB_PID"; do
  if [[ -n "$child" ]]; then
   # Before setsid, the child has no group of its own: kill its PID instead.
   kill -TERM -- "-$child" 2>/dev/null || kill -TERM "$child" 2>/dev/null || true
   wait "$child" 2>/dev/null || true
  fi
 done
 [[ -z "$XVFB_DIR" ]] || rm -rf -- "$XVFB_DIR"
 [[ -z "$slotfd" ]] || { exec {slotfd}>&-; } 2>/dev/null || true
}
trap cleanup EXIT
trap 'cleanup; exit 130' INT
trap 'cleanup; exit 143' TERM
# Queue signal handling across fork/$! publication; a trap must never clean
# an unrecorded child. Exec resets these caught handlers in the children.
defer_signals() {
 launch_signal=0
 trap 'launch_signal=130' INT
 trap 'launch_signal=143' TERM
}
resume_signals() {
 trap 'cleanup; exit 130' INT
 trap 'cleanup; exit 143' TERM
 if [[ $launch_signal != 0 ]]; then cleanup; exit "$launch_signal"; fi
}
printf '%s\n' "$$" >"$dir/waiting.pid"
queue_until=$((SECONDS + ${ARES_QUEUE_SECONDS:-600}))
# Load gate: a slot is taken beside running emulators only while the
# 1-minute load average is below load_max and load_spacing seconds after the
# previous start (the average needs that long to begin counting it). Gate
# decisions are serialised by $locks/ares-start, which holds that start time.
# A waiter holds no slot; with no other slot in use it starts at once.
load_max=${ARES_LOAD_MAX:-$((2 * $(nproc)))}
load_spacing=${ARES_LOAD_SPACING:-20}
[[ $load_max =~ ^[0-9]+([.][0-9]+)?$ && $load_spacing =~ ^[0-9]+$ ]] || {
 echo 'ares: ARES_LOAD_MAX is a number (0: no load gate), ARES_LOAD_SPACING whole seconds' >&2; exit 2; }
exec {gatefd}>>"$locks/ares-start"
gated=
while :; do
 why=
 if flock -w 1 "$gatefd"; then
  slot= busy=0
  for ((s = 0; s < slots; ++s)); do
   exec {fd}>>"$locks/ares-slot$s"
   if ! flock -n "$fd"; then busy=$((busy + 1)); exec {fd}>&-
   elif [[ -z "$slot" ]]; then slot=$s slotfd=$fd
   else exec {fd}>&-; fi
  done
  if [[ -n "$slot" ]]; then
   read -r load _ </proc/loadavg
   now=$(date +%s) last=$(<"$locks/ares-start")
   [[ $last =~ ^[0-9]+$ ]] || last=0
   if ((busy)); then
    if awk "BEGIN { exit !($load_max > 0 && $load >= $load_max) }"; then
     why="1-minute load $load >= $load_max"
    elif awk "BEGIN { exit !($load_max > 0) }" && ((now - last < load_spacing)); then
     why="last start $((now - last)) s ago < $load_spacing s"
    fi
   fi
   if [[ -z "$why" ]]; then
    printf '%s\n' "$now" >"$locks/ares-start"
    exec {gatefd}>&-
    break
   fi
   exec {slotfd}>&-
   slot= slotfd=
   if [[ -z "$gated" ]]; then
    gated=$SECONDS
    echo "ares: load gate: waiting ($why, $busy of $slots slots in use; ARES_LOAD_MAX, ARES_LOAD_SPACING)" >&2
   fi
  fi
  flock -u "$gatefd"
 fi
 if ((SECONDS >= queue_until)); then
  echo "ares: no free slot in $locks${why:+ (load gate: $why)}" >&2; exit 75
 fi
 if [[ -n "$why" ]]; then sleep 2; else sleep 0.05; fi
done
if [[ -n "$gated" ]]; then
 echo "ares: load gate: started after $((SECONDS - gated)) s (1-minute load $load)" >&2
 printf '%s\n' "$((SECONDS - gated))" >"$dir/gate.txt"
fi
printf '%s\n' "$slot" >"$dir/slot.txt"
xvfb_start
# Nothing is read from or written to the user's or another project's
# emulator settings and saves.
mkdir -p "$XVFB_DIR/xdg-data" "$XVFB_DIR/xdg-config"
start=$(date +%s%N)
defer_signals
(
 cd "$dir"
 export DISPLAY="$DISPLAY_NUM" LIBGL_ALWAYS_SOFTWARE=1
 if [[ -n "$harness" ]]; then export ARES_TEST_HARNESS=1; else unset ARES_TEST_HARNESS; export ARES_ISVIEWER=1; fi
 export XDG_DATA_HOME="$XVFB_DIR/xdg-data" XDG_CONFIG_HOME="$XVFB_DIR/xdg-config"
 exec setsid timeout -k 3 "$timeout_s" "$binary" \
  --system 'Nintendo 64' --setting "Video/Driver=$videodriver" --setting Audio/Driver=None \
  --setting Input/Driver=SDL --setting General/HomebrewMode=true \
  --setting Boot/AwaitGDBClient=false --setting Boot/Debugger=false \
  --setting "Nintendo64/ExpansionPak=${ARES_EXPANSION_PAK:-false}" ${hw[@]+"${hw[@]}"} ${pad[@]+"${pad[@]}"} "$rom"
) >"$log" 2>&1 &
# The emulator group intentionally inherits the lock: killing this shell
# without its trap must not allow a fifth emulator to start.
pid=$!
resume_signals
printf '%s\n' "$pid" >"$dir/ares.pid"
code=0
if [[ -n "$driver" ]]; then
 # The driver ends the run; the emulator must still be running when it does.
 (export DISPLAY="$DISPLAY_NUM" ARES_LOG="$log" ARES_OUT="$dir"; exec bash -c "$driver") || code=$?
 if ! kill -0 "$pid" 2>/dev/null; then
  echo 'ares: the emulator exited before the driver finished' >&2; ((code)) || code=1
 fi
 kill -TERM -- "-$pid" 2>/dev/null || kill -TERM "$pid" 2>/dev/null || true
 wait "$pid" 2>/dev/null || true
else
 wait "$pid" || code=$?
fi
pid=
elapsed=$(( $(date +%s%N) - start ))
printf '%d.%03d\n' "$((elapsed/1000000000))" "$((elapsed%1000000000/1000000))" >"$dir/wall.txt"
exit "$code"
