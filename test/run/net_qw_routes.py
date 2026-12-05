#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the online test's long client routes (docs/design/net-qw.md 11.2):
`game blood play` scenes with a BloodBath match block and `at T pad ...
port P` events for the four players, 20,000 ticks. Input runs cannot cover
20,000 ticks of four players (include/b64/route.h: 2,720 runs, 64 KiB), pad
events can (4,096). Each client of test/run/net-qw.py plays the pad of its
slot (or --input-slot K) through the controls table (docs/controls.md).

    python3 test/run/net_qw_routes.py [--check]

writes (or with --check compares) test/scenes/net-qw-{bb1,cpbb03}-pads.route
and net-qw-bb1-turn.route. The pattern is seeded, so the files are
reproducible:

- pads: segments of 20..50 ticks; the stick walks (mostly forward) and
  turns; Z (fire) held in half the segments, R (altfire) in some, C-left /
  C-right strafes, A jumps; a quarter of the segments start with a D-pad
  right press (next weapon: every weapon the player holds gets fired) and
  a quarter with a B press (use: respawns a dead player).
- turn: the same, but the stick's x is never inside the dead zone, so the
  player turns on every tick (the angle test, 3.4).
"""
import argparse
import pathlib
import random
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
TICKS = 20000
EVENTS_MAX = 4096          # include/b64/route.h B64_ROUTE_PLAY_EVENTS
PAD_A, PAD_B, PAD_Z, PAD_RIGHT, PAD_R, PAD_CL, PAD_CR = 0x8000, 0x4000, 0x2000, 0x0100, 0x0010, 0x0002, 0x0001
MATCH = "match bloodbath 4 skill 2 monsters 0 weapons 2 items 1 respawn 0 ff 1 keys 0"


def events(seed, port, turn_always):
    r = random.Random(f"{seed}:{port}")
    out, t = [], 0
    while t < TICKS:
        length = r.randint(20, 50)
        buttons = 0
        if r.random() < 0.5:
            buttons |= PAD_Z
        if r.random() < 0.1:
            buttons |= PAD_R
        if r.random() < 0.2:
            buttons |= r.choice((PAD_CL, PAD_CR))
        if r.random() < 0.05:
            buttons |= PAD_A
        y = r.choice((80, 80, 60, 40, 0, -40))
        if turn_always:
            x = r.choice((-1, 1)) * r.randint(8, 80)
        else:
            x = r.choice((0, 0, r.randint(-80, 80)))
        press = 0
        roll = r.random()
        if roll < 0.25:
            press = PAD_RIGHT
        elif roll < 0.5:
            press = PAD_B
        if press:
            out.append((t, buttons | press, x, y))
            t += 1
            length -= 1
        out.append((t, buttons, x, y))
        t += length
    return out


def route(name, map_name, seed, turn_always, what):
    lines = [
        "# SPDX-License-Identifier: MIT",
        f"# Online test client input (docs/design/net-qw.md 11.2, {what}): written by",
        "# test/run/net_qw_routes.py (seeded); four players' pads, 20,000 ticks.",
        "# Each b64-host --client plays the pad of its slot; the match block and",
        "# the map are the server's (b64-server --route).",
        f"scene {name}",
        "start boot",
        f"map {map_name}",
        f"ticks {TICKS}",
        "seed 0",
        "game blood play",
        "hash every 0",
        MATCH,
        "observe pools",
    ]
    every = sorted((t, port, b, x, y) for port in range(4) for t, b, x, y in events(seed, port, turn_always))
    lines += [f"at {t} pad 0x{b:04x} {x} {y} port {port}" for t, port, b, x, y in every]
    count = len(every)
    if count > EVENTS_MAX:
        raise SystemExit(f"{name}: {count} events, more than {EVENTS_MAX}")
    return "\n".join(lines) + "\n"


ROUTES = {
    "net-qw-bb1-pads": ("bb1", 1, False, "exact-4, loss, join on BB1"),
    "net-qw-cpbb03-pads": ("cpbb03", 2, False, "exact-4 on CPBB03"),
    "net-qw-bb1-turn": ("bb1", 3, True, "angle: every player turns every tick"),
}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="compare with the committed files")
    ns = ap.parse_args()
    bad = 0
    for name, (map_name, seed, turn, what) in ROUTES.items():
        text = route(name, map_name, seed, turn, what)
        path = ROOT / "test/scenes" / f"{name}.route"
        if ns.check:
            if not path.exists() or path.read_text() != text:
                print(f"net_qw_routes: {path} differs")
                bad = 1
        else:
            path.write_text(text)
            print(f"net_qw_routes: wrote {path} ({text.count(chr(10) + 'at ')} events)")
    sys.exit(bad)


if __name__ == "__main__":
    main()
