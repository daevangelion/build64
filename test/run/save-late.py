#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Save-late regression (`make save-late`, docs/formats/n64-save.md 3.1): a
save whose payload is over the largest copy (49,024 B) unless free records
are saved as the base's. Host only; the retail data and one scene build.

test/scenes/save-late-e4m7.route (E4M7 on the oracle's campaign input,
2,400 ticks, the session without give1800: see the route) with
engine/test/scene-saveload.c, three runs of one binary:

  save    after game tick 1800 a save the front end's way, written to
          slot 0, then loaded from it: the payload fits; the state hash
          before the save, after it and after the load are equal; and every
          tick's hash 0..2400 equals the plain run's
  plain   the same scene without the save (B64_SAVELOAD=plain)
  nofree  the same save with the free records as they are
          (B64_SAVELOAD=nofree), the save before the rule: refused, its
          payload over the largest copy

Negative control through the same compare: the plain trace with tick
AT + 1's hash changed must differ from the save run's.

    test/run/save-late.py
Env: BUILD_DIR (default $B64_WORK/builds/save-late), TMPDIR, B64_DATA
(the data extract, default $B64_WORK/data/blood), B64_PACK (a pack holding
E4M7 cooked as test/run/campaign.py cooks; default: cooked into BUILD_DIR),
HOST_TIMEOUT (seconds a run, default 1800), MAKEFLAGS (default -j4)."""
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
ROUTE = ROOT / "test/scenes/save-late-e4m7.route"
SCENE = "save-late-e4m7"
AT = 1800
TICKS = 2400
EFFECT_ART = "effect=rows:1"  # test/run/campaign.py EFFECT_ART
LINE = re.compile(r"^saves: saveload tick=(\d+) map=(\w+) stream=(\d+) freed=(-?\d+) payload=(-?\d+) max=(\d+) "
                  r"live=([0-9a-f]{16}) saved=([0-9a-f]{16}) loaded=([0-9a-f-]+) result=([\w-]+) write_us=\d+ pumps=\d+$", re.M)
TICK = re.compile(r"^tick (\d+) ([0-9a-f]{16})$", re.M)


def run(argv, log, env, timeout):
    with open(log, "wb") as out:
        code = subprocess.run(list(map(str, argv)), cwd=ROOT, env=env, stdout=out, stderr=subprocess.STDOUT,
                              timeout=timeout).returncode
    if code:
        raise RuntimeError(f"exit {code}: {' '.join(map(str, argv))} (log {log})")
    return pathlib.Path(log).read_text(errors="replace")


def saveload(log, name):
    found = LINE.findall(log)
    if len(found) != 1:
        raise ValueError(f"{name}: {len(found)} `saves: saveload` lines, expected 1")
    keys = ("tick", "map", "stream", "freed", "payload", "max", "live", "saved", "loaded", "result")
    return dict(zip(keys, found[0]))


def trace(log, name):
    found = [(int(t), h) for t, h in TICK.findall(log)]
    if [t for t, _ in found] != list(range(TICKS + 1)):
        raise ValueError(f"{name}: {len(found)} tick lines, expected ticks 0..{TICKS} in order")
    return [h for _, h in found]


def first_difference(a, b):
    return next((t for t, (x, y) in enumerate(zip(a, b)) if x != y), None)


def main():
    build = pathlib.Path(os.environ.get("BUILD_DIR", B64_WORK / "builds/save-late")).resolve()
    tmp = pathlib.Path(os.environ.get("TMPDIR", str(build / "tmp")))
    tmp.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, BUILD_DIR=str(build), TMPDIR=str(tmp), B64_GAME="blood",
               HOST_TIMEOUT=os.environ.get("HOST_TIMEOUT", "1800"))
    env.setdefault("MAKEFLAGS", "-j4")
    timeout = float(env["HOST_TIMEOUT"])
    for key in ("B64_SAVELOAD", "B64_SAVELOAD_AT", "B64_TEST", "B64_SCENE_TEST_SOURCES"):
        env.pop(key, None)
    pack = os.environ.get("B64_PACK")
    if not pack:
        pack = build / "packs/save-late.pack"
        pack.parent.mkdir(parents=True, exist_ok=True)
        data = os.environ.get("B64_DATA", str(B64_WORK / "data/blood"))
        run([sys.executable, "-m", "tools.cook.n64_pack", "--data", data, "--maps", "e4m7", "--game", "--tiles", "all",
             "--sound", "--ui", "--lists", "--art", EFFECT_ART, "-o", pack, "--report", pack.with_suffix(".json")],
            pack.with_suffix(".log"), env, 3600)
    env["B64_PACK"] = str(pack)
    env["B64_SCENE_TEST_SOURCES"] = "engine/test/scene-saveload.c"
    saves = build / "saves"
    saves.mkdir(parents=True, exist_ok=True)
    out = build / "scenes/host" / SCENE
    logs = {}
    # The save run builds the scene (test/run/scene.py) and checks its pools and trace.
    env["B64_SAVE_FILE"] = str(saves / "save.fla")
    pathlib.Path(env["B64_SAVE_FILE"]).unlink(missing_ok=True)
    print(run([sys.executable, "test/run/scene.py", "--host", "--checks", "test/run/trace-checks.py", ROUTE],
              tmp / "save-late-scene.txt", env, timeout + 600).strip().splitlines()[-1])
    logs["save"] = (out / "engine.log").read_text(errors="replace")
    binary = build / "scene-builds" / SCENE / "host/b64-host"
    rom = build / "scene-builds" / SCENE / "build64.z64"
    for mode in ("plain", "nofree"):
        env["B64_SAVE_FILE"] = str(saves / f"{mode}.fla")
        pathlib.Path(env["B64_SAVE_FILE"]).unlink(missing_ok=True)
        logs[mode] = run([binary, "--cart", rom, "--route", out / "scene.rbc", "--shot", tmp / f"{mode}.ppm"],
                         out / f"{mode}.log", dict(env, B64_SAVELOAD=mode), timeout)
        (tmp / f"{mode}.ppm").unlink(missing_ok=True)
    s, nf = saveload(logs["save"], "save"), saveload(logs["nofree"], "nofree")
    if LINE.search(logs["plain"]):
        raise ValueError("plain: a save ran")
    traces = {name: trace(log, name) for name, log in logs.items()}
    if int(s["tick"]) != AT or s["map"] != "e4m7":
        raise ValueError(f"save: at tick {s['tick']} of {s['map']}, expected {AT} of e4m7")
    if s["result"] != "ok" or not 0 <= int(s["payload"]) <= int(s["max"]):
        raise ValueError(f"save: result={s['result']} payload={s['payload']} max={s['max']}")
    if not s["live"] == s["saved"] == s["loaded"] == traces["plain"][AT]:
        raise ValueError(f"save: hashes live={s['live']} saved={s['saved']} loaded={s['loaded']} "
                         f"plain tick {AT}={traces['plain'][AT]}")
    if nf["result"] != "too-large" or int(nf["payload"]) <= int(nf["max"]) or nf["freed"] != "0":
        raise ValueError(f"nofree: result={nf['result']} payload={nf['payload']} max={nf['max']} freed={nf['freed']}")
    tick = first_difference(traces["save"], traces["plain"])
    if tick is not None:
        raise ValueError(f"save run differs from the plain run at tick {tick}: {traces['save'][tick]} "
                         f"vs {traces['plain'][tick]}")
    control = list(traces["plain"])
    control[AT + 1] = f"{int(control[AT + 1], 16) ^ 1:016x}"
    if first_difference(traces["save"], control) != AT + 1:
        raise ValueError("control: a changed hash after the load was not caught")
    print(f"save-late PASS tick={AT} stream={s['stream']} freed={s['freed']} payload={s['payload']} max={s['max']} "
          f"hash={s['loaded']} ticks=0..{TICKS} last={traces['save'][-1]}; "
          f"nofree payload={nf['payload']} result={nf['result']}; control caught at tick {AT + 1}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        raise SystemExit(f"save-late FAIL: {error}")
