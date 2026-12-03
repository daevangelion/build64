#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compare two game traces line by line: the `tick N HHHHHHHHLLLLLLLL` lines
of an engine log (a trace scene, engine/test/trace.c) or of a host
reference's hash file. Every other line is ignored. Both must hold ticks
0, 1, ... N in order with no gap; they pass when they hold the same ticks
with the same hashes.

    test/run/trace-compare.py A B
Exit 0 and `trace-compare PASS ticks=N last=HASH`, or 1 with the first
difference."""
import pathlib
import re
import sys

LINE = re.compile(r"^tick (\d+) ([0-9a-f]{16})$")


def ticks(path):
    out = []
    for number, line in enumerate(pathlib.Path(path).read_text(errors="replace").splitlines(), 1):
        if not line.startswith("tick "):
            continue
        match = LINE.match(line)
        if not match:
            raise ValueError(f"{path}:{number}: malformed trace line {line!r}")
        if int(match[1]) != len(out):
            raise ValueError(f"{path}:{number}: tick {match[1]} where tick {len(out)} was due")
        out.append(match[2])
    if not out:
        raise ValueError(f"{path}: no trace lines")
    return out


def main(argv):
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        a, b = ticks(argv[1]), ticks(argv[2])
    except (OSError, ValueError) as error:
        print(f"trace-compare FAIL: {error}")
        return 1
    for tick, (x, y) in enumerate(zip(a, b)):
        if x != y:
            print(f"trace-compare FAIL: first difference at tick {tick}: {argv[1]} {x}, {argv[2]} {y}")
            return 1
    if len(a) != len(b):
        print(f"trace-compare FAIL: {argv[1]} has ticks 0..{len(a) - 1}, {argv[2]} has ticks 0..{len(b) - 1}")
        return 1
    print(f"trace-compare PASS ticks={len(a) - 1} last={a[-1]}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
