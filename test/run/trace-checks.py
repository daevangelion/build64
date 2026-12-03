# SPDX-License-Identifier: MIT
"""Observables of game trace scenes (route version 3) for test/run/scene.py
--checks:

    observe trace     the log holds `tick N HHHHHHHHLLLLLLLL` for every
                      tick 0..ticks in order; the lines are written to the
                      scene's artifacts as trace.txt for
                      test/run/trace-compare.py; a play scene's pictures
                      (`at T shot NAME`) are copied to NAME.ppm
                      With `hash every N` (N != 1) the ticks are 0, the
                      multiples of N and the last (N = 0: 0 and the last),
                      and trace.txt holds those (test/run/campaign.py
                      --timing compares them; trace-compare.py needs every
                      tick).

A log line holding anything but printable ASCII and tabs is torn output (the
cart's ISViewer buffer overwritten mid-write): if tick lines are then
missing, the scene fails as a harness fault naming that line, not as a
game or host/cart difference.
"""
import re
import shutil

LINE = re.compile(r"^tick (\d+) ([0-9a-f]{16})$", re.M)
TORN = re.compile(r"[^\t\r\x20-\x7e]")


def torn_lines(log):
    """(1-based line number, line) of each log line that is not printable ASCII."""
    return [(i, line) for i, line in enumerate(log.split("\n"), 1) if TORN.search(line)]


def observe_trace(ctx, args):
    if args:
        raise ValueError("trace takes no operands")
    if not ctx["meta"].get("game"):
        raise ValueError("trace observable requires a game trace scene (`game NAME input FILE`)")
    found = LINE.findall(ctx["log"])
    ticks = int(ctx["meta"]["ticks"])
    every = int(ctx["meta"].get("hash_every", 1))
    expected = expected_ticks(ticks, every)
    shown = expected if len(expected) <= 6 else expected[:3] + ["...", expected[-1]]
    want = f"ticks 0..{ticks}" if every == 1 else f"ticks {', '.join(map(str, shown))} (hash every {every})"
    if [int(t) for t, _ in found] != expected:
        torn = torn_lines(ctx["log"])
        if torn:
            line, text = torn[0]
            raise ValueError(f"trace: harness fault: {len(torn)} torn log line(s), first at line {line}: "
                             f"{text[:60]!r}; {len(found)} tick lines, expected {want}")
        raise ValueError(f"trace: {len(found)} tick lines, expected {want} in order")
    (ctx["artifacts"] / "trace.txt").write_text("".join(f"tick {t} {h}\n" for t, h in found))
    names = ctx["meta"].get("shots", [])
    if len(ctx["shots"]) != len(names):
        raise ValueError(f"trace: {len(ctx['shots'])} pictures for {len(names)} shots")
    for name, picture in zip(names, ctx["shots"]):
        shutil.copyfile(picture, ctx["artifacts"] / f"{name}.ppm")
    ctx["results"]["trace-ticks"] = ticks
    ctx["results"]["trace-last"] = found[-1][1]


def expected_ticks(ticks, every):
    """The ticks a trace scene hashes (engine/test/trace.c, `hash every N`)."""
    if every == 1:
        return list(range(ticks + 1))
    return sorted({0, ticks} | (set(range(every, ticks, every)) if every else set()))


CHECKS = {"trace": observe_trace}
