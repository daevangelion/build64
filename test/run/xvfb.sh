# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (originally ac3n64 04134cc).
# Private X server, a direct child in its own process group. Sourced by ares.sh.
xvfb_start() {
 local n
 XVFB_DIR="$(mktemp -d "$TMPDIR/xvfb.XXXXXX")"
 printf '%s\n' "$XVFB_DIR" >"$dir/xvfb.dir"
 mkfifo "$XVFB_DIR/display"
 defer_signals
 setsid Xvfb -displayfd 3 -screen 0 1280x800x24 3>"$XVFB_DIR/display" >"$XVFB_DIR/log" 2>&1 {slotfd}>&- &
 XVFB_PID=$!
 resume_signals
 if ! read -r -t 15 n <"$XVFB_DIR/display"; then
  echo 'Xvfb did not report a private display' >&2; return 1
 fi
 DISPLAY_NUM=":$n"
 printf '%s\n' "$XVFB_PID" >"$dir/xvfb.pid"
}
