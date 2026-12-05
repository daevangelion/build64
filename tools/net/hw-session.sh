#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# One hardware session over the three start orders (docs/design/net.md 7.4), the
# acceptance run and a JOIN after local play, with tools/net/hw-run.sh; the user follows
# the steps printed below and nothing has to be timed between us:
#
#   1. console-first, co-op E1M1 alone: the bridge is down. RESET, JOIN SERVER: the
#      cart's JOIN is seen in the SC64 buffer, the bridge starts 5 s later. Play about
#      a minute, START, DISCONNECT (the run ends on the cart's BYE).
#   2. server-late, co-op E1M1 alone: the bridge restarts (the console is on, at the
#      title). JOIN SERVER: the server starts 8 s after the cart's HELLO. Play about a
#      minute, DISCONNECT.
#   3. bridge-first, BB1 with 3 bots: RESET, JOIN SERVER, play until the server ends
#      (MATCH_TICKS server ticks, default 3600, about 2 minutes; it drops the cart to the
#      title). The run ends when the server has ended.
#   4. bridge-first, co-op E1M1 alone, JOIN after local play: on the title NEW GAME and
#      2-3 map loads of local play, then the menu's JOIN SERVER (no RESET): play about a
#      minute, DISCONNECT.
#
#   tools/net/hw-session.sh          (Env: MATCH_TICKS, B64_HW, PORT and SC64 as hw-run.sh;
#                                     MATCH_TICKS=20000 is the 11-minute match of the routes)
set -uo pipefail
T="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
echo "hw-session: 1/4 console-first ($(date +%T))"
ORDER=console-first STOP_ON=bye "$T/tools/net/hw-run.sh" e1m1 0 || exit
echo "hw-session: 2/4 server-late ($(date +%T))"
ORDER=server-late STOP_ON=bye "$T/tools/net/hw-run.sh" e1m1 0 || exit
echo "hw-session: 3/4 bridge-first, the acceptance run ($(date +%T))"
ORDER=bridge-first STOP_ON=end "$T/tools/net/hw-run.sh" bb1 3 || exit
echo "hw-session: 4/4 bridge-first, JOIN after local play ($(date +%T))"
ORDER=bridge-first STOP_ON=bye "$T/tools/net/hw-run.sh" e1m1 0
