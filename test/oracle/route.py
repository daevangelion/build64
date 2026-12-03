#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Closed-loop route builder for oracle input scripts (dirty-side tooling).

The oracle is open loop: an input script is a list of per-tick records. To
make the player reach a place, this helper runs the oracle with the script so
far, reads the resulting trace, and appends turn and walk ticks until the
player is where it should be. The finished script is frozen as a text file
under test/oracle/inputs/ and a capture replays it.

  import route
  r = route.Route("walk", "E1M1")
  r.add(120).add(3, jump=1, strafe=2048).add(27, strafe=2048).add(8)
  r.goto(-3000, 31300).goto(-1300, 35800)
  r.turn_to(512).add(1, use=1).add(60)
  r.save("test/oracle/inputs/e1m1-walk.txt", ticks=600)

Scratch: $B64_ORACLE_TMP/route (default $B64_WORK/tmp/oracle/route).
"""
import itertools
import math
import os
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import b64fix  # noqa: E402

WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work" / "build64"))
TMP = pathlib.Path(os.environ.get("B64_ORACLE_TMP", WORK / "tmp" / "oracle")) / "route"
KEYS = ("forward", "strafe", "turn", "look", "jump", "crouch", "fire", "altfire", "use", "weapon", "run")
HEADER = "# count forward strafe turn look jump crouch fire altfire use weapon run\n"


def tick(**kw):
    rec = dict.fromkeys(KEYS, 0)
    rec.update(kw)
    return tuple(rec[k] for k in KEYS)


def write_script(path, ticks):
    lines = [HEADER]
    for rec, group in itertools.groupby(ticks):
        lines.append(" ".join(map(str, (len(list(group)),) + rec)) + "\n")
    pathlib.Path(path).write_text("".join(lines))


class Route:
    def __init__(self, name, mapname, cryptic=0):
        self.name, self.map, self.cryptic = name, mapname, cryptic
        self.ticks = []
        self.dir = TMP / name
        self.dir.mkdir(parents=True, exist_ok=True)
        self.trace = None

    def run(self):
        """Replay the script so far; returns the trace."""
        inp, job = self.dir / "input.txt", self.dir / "route.job"
        write_script(inp, self.ticks)
        job.write_text("out %s\nmap %s\ninput %s\nsnapshot s0\ntrace t\nrun %d\nendtrace\n"
                       % (self.dir, self.map, inp, len(self.ticks)))
        cmd = 'B64_CRYPTIC=%d sh "$HOME/.build64-dirty/oracle/run-job.sh" "%s" "route-%s"' % (
            self.cryptic, job, self.name)
        r = subprocess.run(["podman", "unshare", "sh", "-c", cmd], capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(r.stderr[-2000:])
        self.trace = b64fix.Trace((self.dir / "t.trace").read_bytes(), keep=False)
        return self.trace

    def state(self, record=-1):
        p = self.trace.records[record]["player"]
        return p["x"], p["y"], (p["ang_q16"] / 65536.0) % 2048, p

    def add(self, n, **kw):
        """n ticks of one input record (keys of KEYS; turn/look are 16.16)."""
        self.ticks += [tick(**kw)] * n
        return self

    def turn_to(self, ang, rate=48):
        """Turn to an absolute angle at `rate` angle units per tick."""
        self.run()
        _, _, now, _ = self.state()
        left = int(round(((ang - now + 1024) % 2048 - 1024) * 65536))
        while left:
            step = max(-rate * 65536, min(rate * 65536, left))
            self.ticks.append(tick(turn=step))
            left -= step
        return self

    def face(self, x, y):
        self.run()
        px, py, _, _ = self.state()
        return self.turn_to(math.degrees(math.atan2(y - py, x - px)) / 360 * 2048 % 2048)

    def walk_to(self, x, y, speed=2048, tol=48, limit=400, **kw):
        """Face (x, y), walk, and cut the script at the tick of closest approach."""
        self.face(x, y)
        first = len(self.ticks)
        self.run()
        px, py, _, _ = self.state()
        self.ticks += [tick(forward=speed, **kw)] * min(int(math.hypot(x - px, y - py) / 60) + 40, limit)
        self.run()
        best, cut = None, first
        for i in range(first, len(self.trace.records)):
            p = self.trace.records[i]["player"]
            d = math.hypot(p["x"] - x, p["y"] - y)
            if best is None or d < best:
                best, cut = d, i
            if d < tol:
                break
        self.ticks = self.ticks[:cut]  # record i is the state after i ticks
        return self

    def goto(self, x, y, tol=64, tries=2, brake=8, **kw):
        """walk_to with a pause first (the player keeps momentum) and a retry."""
        for _ in range(tries):
            self.add(brake)
            self.walk_to(x, y, tol=tol, **kw)
            self.run()
            px, py, _, _ = self.state()
            if math.hypot(px - x, py - y) <= tol * 2:
                break
        return self

    def save(self, path, ticks=None, **pad):
        """Write the script; with `ticks`, pad with one record (default idle) to that length."""
        if ticks is not None:
            if len(self.ticks) > ticks:
                raise SystemExit("route is %d ticks, longer than %d" % (len(self.ticks), ticks))
            self.add(ticks - len(self.ticks), **pad)
        write_script(path, self.ticks)
        self.run()
        x, y, ang, p = self.state()
        print("%s: %d ticks, ends at (%d, %d, %d) angle %.1f sector %d health %d" % (
            path, len(self.ticks), x, y, p["z"], ang, p["sectnum"], p["health"]))
