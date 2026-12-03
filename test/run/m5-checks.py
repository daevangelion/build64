#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""M5 checks (test/run/m5.sh).

As a test/run/scene.py --checks plugin:

    observe front     a front-end scene (`game NAME front`) ran to its end
                      (`front: ticks=N ...`); its `tick K HASH` lines (game
                      ticks: K counts from the new game, again from the
                      loaded save's tick after a load) go to the artifacts as
                      trace.txt, its `ui:`/`save:` lines to front.txt, its
                      pictures (`at T shot NAME`) to NAME.ppm

As a program, comparisons between scenes' logs (exit 1 on failure):

    m5-checks.py roundtrip STRAIGHT ROUNDTRIP [MIN]   every tick line after
        the last `ui: load done` equals STRAIGHT's line of the same game
        tick; at least MIN (default 100) of them
    m5-checks.py savecut STRAIGHT SAVECUT     the second write was cut, the
        power-on found slot 0 holding the first save, the load gave that
        save's game tick and the ticks after it equal STRAIGHT's
    m5-checks.py corrupt LOG                  the corrupted copy is reported
        damaged after the power-on and nothing was loaded
    m5-checks.py options LOG                  the option steps reached the
        sound engine as volume numbers
    m5-checks.py picture STRAIGHT ROUNDTRIP   two pictures (PPM) of the same
        game tick, without and after the save and load, are identical: the
        tile cache lent to the save and the load refilled with the right
        tiles (none stale, none missing)
"""
import pathlib
import re
import shutil
import sys

TICK = re.compile(r"^tick (\d+) ([0-9a-f]{16})$", re.M)


def observe_front(ctx, args):
    if args:
        raise ValueError("front takes no operands")
    if not ctx["meta"].get("game_front"):
        raise ValueError("front observable requires a front-end scene (`game NAME front`)")
    log = ctx["log"]
    end = re.search(r"^front: ticks=(\d+) frames=(\d+) game_ticks=(\d+)", log, re.M)
    if not end or int(end[1]) != int(ctx["meta"]["ticks"]):
        raise ValueError("front: the scene did not reach its last tick")
    (ctx["artifacts"] / "trace.txt").write_text("".join(f"tick {t} {h}\n" for t, h in TICK.findall(log)))
    (ctx["artifacts"] / "front.txt").write_text("".join(l + "\n" for l in log.splitlines()
                                                        if l.startswith(("ui:", "save:", "front:", "code:"))))
    names = ctx["meta"].get("shots", [])
    if len(ctx["shots"]) != len(names):
        raise ValueError(f"front: {len(ctx['shots'])} pictures for {len(names)} shots")
    for name, picture in zip(names, ctx["shots"]):
        shutil.copyfile(picture, ctx["artifacts"] / f"{name}.ppm")
    ctx["results"]["front-frames"] = int(end[2])
    ctx["results"]["front-game-ticks"] = int(end[3])


CHECKS = {"front": observe_front}


def ticks(text):
    return [(int(t), h) for t, h in TICK.findall(text)]


def after(text, marker):
    at = text.rfind(marker)
    if at < 0:
        raise SystemExit(f"m5: no `{marker}` line")
    return text[at:]


def compare(straight, rest, minimum):
    reference = dict(ticks(straight))
    got = ticks(rest)
    if len(got) < minimum:
        raise SystemExit(f"m5: {len(got)} game ticks after the load, need {minimum}")
    for tick, value in got:
        if reference.get(tick) != value:
            raise SystemExit(f"m5: game tick {tick} differs after the load: {value} against {reference.get(tick)}")
    return got


def main(argv):
    mode, *files = argv
    if mode == "picture":
        a, b = (pathlib.Path(f).read_bytes() for f in files)
        if a != b:
            differ = sum(x != y for x, y in zip(a, b)) + abs(len(a) - len(b))
            raise SystemExit(f"m5: pictures {files[0]} and {files[1]} differ in {differ} bytes")
        print(f"m5 picture PASS: {pathlib.Path(files[1]).name} after the save and load equals the straight run's ({len(a)} bytes)")
        return
    minimum = 100
    if mode == "roundtrip" and len(files) > 2:
        minimum = int(files.pop())
    text = [pathlib.Path(f).read_text(errors="replace") for f in files]
    if mode == "roundtrip":
        got = compare(text[0], after(text[1], "ui: load done"), minimum)
        print(f"m5 roundtrip PASS: game ticks {got[0][0]}..{got[-1][0]} after the load equal the straight run ({len(got)} lines)")
    elif mode == "savecut":
        log = text[1]
        writes = re.findall(r"^ui: save done slot=0 payload=(\d+)", log, re.M)
        if len(writes) != 1 or "ui: control power cut during the write of slot 0" not in log:
            raise SystemExit("m5: savecut needs one committed write and one cut write of slot 0")
        first = re.search(r"^ui: save slot=0 at game tick (\d+)", log, re.M)
        cut = after(log, "ui: control power cut during the write")
        slot = re.search(r"^ui: slot 0 state=1 seq=(\d+) bytes=(\d+) map=\S+ ticks=(\d+)", cut, re.M)
        if not slot or int(slot[2]) != int(writes[0]) or int(slot[3]) != int(first[1]):
            raise SystemExit("m5: after the power-on slot 0 is not the first save")
        load = re.search(r"^ui: load done slot=0 .* game_tick=(\d+)", cut, re.M)
        if not load or int(load[1]) != int(first[1]):
            raise SystemExit("m5: the load after the cut did not give the first save's tick")
        got = compare(text[0], after(log, "ui: load done"), 30)
        print(f"m5 savecut PASS: cut write left slot 0 = first save (game tick {first[1]}, {writes[0]} B); "
              f"{len(got)} ticks after its load equal the straight run")
    elif mode == "corrupt":
        log = text[0]
        if not re.search(r"^ui: control corrupt slot=0 .*result=0", log, re.M):
            raise SystemExit("m5: no corruption control")
        if not re.search(r"^ui: slot 0 state=2 ", after(log, "ui: control corrupt"), re.M):
            raise SystemExit("m5: the corrupted slot is not reported damaged after the power-on")
        if "ui: load done" in log:
            raise SystemExit("m5: a damaged slot was loaded")
        print("m5 corrupt PASS: slot 0 reported damaged after the power-on; no load")
    elif mode == "options":
        steps = re.findall(r"^ui: options fx=(\d+) music=(\d+) layout=(\d+) .*\(volume fx=(\d+) music=(\d+) of 255\)", text[0], re.M)
        want = [("12", "12", "0"), ("13", "12", "0"), ("14", "12", "0"), ("14", "11", "0"), ("14", "10", "0"), ("14", "10", "1")]
        if [s[:3] for s in steps] != want or any(int(s[3]) != int(s[0]) * 17 or int(s[4]) != int(s[1]) * 17 for s in steps):
            raise SystemExit(f"m5: option steps {steps}")
        print("m5 options PASS: " + ", ".join(f"fx {s[3]} music {s[4]}" for s in steps))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
