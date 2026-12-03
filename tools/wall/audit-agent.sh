# SPDX-License-Identifier: MIT
# Ported from MIT ac3n64 655a504.
# Source this file in the orchestrator's shell; do not execute it.
#   . tools/wall/audit-agent.sh && wall_audit_agent <agent-name> <session-uuid> [node] [audit.py options]
# `sessions://` is an internal URL that only the orchestrator shell's own
# `cat` can read, so a child process cannot fetch it: that is why this is a
# function. Pages start at 20 events and fall back to 5 and then 1 when a
# page cannot be read (large events make large pages fail). An event that
# cannot be read even alone makes the audit fail (status 2), never pass.
wall_audit_agent() {
  if [ $# -lt 2 ]; then echo "usage: wall_audit_agent <agent-name> <session-uuid> [node] [audit.py options]" >&2; return 2; fi
  local name=$1 id=$2 node=${3:-$(hostname -s)}
  shift; shift; [ $# -gt 0 ] && shift
  local here=${WALL_DIR:-tools/wall}
  local tmp; tmp="$(mktemp -d "${TMPDIR:-/tmp}/wall-audit.XXXXXX")" || return 2
  local base="sessions://$node/$id/events" cursor="" template="" n=1 ok lim try f rc seq
  while :; do
    ok=0; f="$tmp/$(printf 'page%06d.json' $n)"
    for lim in 20 5 1; do
      for try in 1 2; do
        if cat "$base?limit=$lim${cursor:+&cursor=$cursor}" >"$f" 2>/dev/null &&
           python3 -c 'import json,sys; json.load(open(sys.argv[1]))' "$f" 2>/dev/null; then
          ok=1; break 2
        fi
        sleep 1
      done
    done
    if [ $ok = 0 ]; then
      # The events view cannot serve the next event: read it through the entry view.
      seq=$(( $(python3 "$here/pagefix.py" last "$tmp"/page*.json 2>/dev/null || echo 0) + 1 ))
      if [ -z "$template" ] ||
         ! cat "sessions://$node/$id/entries/seq%3A$seq" >"$tmp/entry.json" 2>/dev/null ||
         ! python3 "$here/pagefix.py" entry "$tmp/entry.json" "$seq" "$f" 2>/dev/null; then
        echo "wall-audit $name: UNREADABLE at event $seq (events and entry views); not a pass"
        rm -rf "$tmp"; return 2
      fi
      cursor="$(python3 "$here/pagefix.py" cursor "$template" "$seq")"
      n=$((n+1))
      continue
    fi
    cursor="$(python3 -c '
import json,sys,re
n=json.load(open(sys.argv[1])).get("next") or ""
m=re.search(r"cursor=([^&]+)",n)
print(m.group(1) if m else "")' "$f")"
    [ -n "$cursor" ] || break
    template=${template:-$cursor}
    n=$((n+1))
    if [ $n -gt 5000 ]; then echo "wall-audit $name: too many pages; not a pass"; rm -rf "$tmp"; return 2; fi
  done
  python3 "$here/audit.py" --agent "$name" "$@" "$tmp"/page*.json
  rc=$?
  rm -rf "$tmp"
  return $rc
}
