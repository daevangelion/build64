#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior oracle: saved games for docs/specs/sw-save.md (dirty side
only; enters the vault through `podman unshare`). Needs oracle patch 0040.

  save.py list                  save sets
  save.py inputs                write the long-play controller scripts (inputs/save-*.txt; done once)
  save.py capture [<set>...]    capture into $B64_FIXTURES_SW/save (default all sets)
  save.py verify [<set>...]     a fresh capture per set, every file compared with the tree
  save.py check                 re-read every file the manifest names (sizes, hashes, traces)
  save.py peaks [<game>:<arg>...]
                                fight-heavy peaks (the swyamato script, god switch, `roam` every
                                300 ticks, 10,200 ticks) on the maps named (default all 76; <arg> as
                                sim.py's heap: slot number or map file) -> save/manifest/peaks.json,
                                merged with the rows already there from the same binary (several
                                chunks may run at once); a run still going after B64_PEAKS_LIMIT
                                seconds (default 900) is ended and its row says so

Per set: one continuous run with the game's own save (and the measurement
stream) at the set's points; per point fresh processes that start the map,
load the save over it and run on to the next point, every tick's hashes
compared with the continuous run: `exact` (the generator, the timing state
and the free sprite slots' `filler` bytes put back: what a port does) and
`timing` (the same without the `filler` bytes); at one point per set also
the game's own load and the generator-only repair (`seed`), 300 ticks. Stream sizes are
coded with the engine's codec: B64_CODEC_TEST names a built
engine/save/test/codec-test (make $BUILD_DIR/save-test/codec-test).

Tree: save/input/<set>-<run>-p0.txt (the packets played), save/trace/<set>/<run>.trace
and .hashes (the continuous run), save/stream/<set>/<run>-t<tick>.sws (measurement
streams; t0 is the base), save/manifest/save.json. B64_ORACLE_SW_DIR (vault
path, default ~/.build64-dirty/oracle-sw) selects the built oracle.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capture  # noqa: E402
import swfix  # noqa: E402

ORACLE = os.environ.get("B64_ORACLE_SW_DIR", "~/.build64-dirty/oracle-sw")
capture.VAULT_RUN = ORACLE + "/run-job.sh"
OUT = os.path.join(capture.FIX, "save")
CODEC = os.environ.get("B64_CODEC_TEST", os.path.join(capture.WORK, "builds", "SpecSwSave", "save-test", "codec-test"))

RUN, SHOOT, OPERATE, JUMP, CRAWL = capture.RUN, capture.SHOOT, capture.OPERATE, capture.JUMP, capture.CRAWL
SPACE = capture.SPACE

LONG_POINTS = [1500, 3000, 4500, 6000, 7500, 9000]
# slots of the measurement stream's per-sprite record pool: above the largest peak measured (1,106)
SLOTS = 1280
SETS = {
    # the capture sets' own runs (fixtures/sw/input, trace): one save each, loaded and run to tick 600
    "swbullet": dict(game="sw", level=1, run="walk", packets="fixtures", points=[300], after=300, god=0,
                     why="first map; the save while alive and armed"),
    "tdwhirl": dict(game="td", level=5, run="walk", packets="fixtures", points=[450], after=150, god=0,
                    why="Twin Dragon; the save in the player's death sequence (killed between ticks 400 and 500)"),
    "wtwhirl": dict(game="wt", level=5, run="walk", packets="fixtures", points=[300], after=300, god=0,
                    why="Wanton Destruction"),
    # long play on the largest maps (most live sprites, most game memory)
    "swyamato": dict(game="sw", level=18, run="long", packets="script", points=LONG_POINTS, after=1500, god=1,
                     why="$YAMATO: most live sprites at map start"),
    "swdozer": dict(game="sw", level=2, run="long", packets="script", points=LONG_POINTS, after=1500, god=1,
                    why="$DOZER: most game memory of any map"),
    "swseabase": dict(game="sw", level=19, run="long", packets="script", points=LONG_POINTS, after=1500, god=1,
                      why="$SEABASE: a large map with sector objects"),
    # measurement only: the same play with player 0 moved in front of the next live enemy
    # every 300 ticks (`roam`, not in the packets: no fixture files, sizes and load checks only)
    "swyamato-roam": dict(game="sw", level=18, run="roam", packets="script", script="swyamato", points=LONG_POINTS,
                          after=1500, god=1, roam=300, why="$YAMATO, every enemy area visited"),
    "swdozer-roam": dict(game="sw", level=2, run="roam", packets="script", script="swdozer", points=LONG_POINTS,
                         after=1500, god=1, roam=300, why="$DOZER, every enemy area visited"),
    "swseabase-roam": dict(game="sw", level=19, run="roam", packets="script", script="swseabase", points=LONG_POINTS,
                           after=1500, god=1, roam=300, why="$SEABASE, every enemy area visited"),
}
REPAIR_POINT = {"swbullet": 300, "tdwhirl": 450, "wtwhirl": 300, "swyamato": 4500, "swdozer": 4500,
                "swseabase": 4500, "swyamato-roam": 4500, "swdozer-roam": 4500, "swseabase-roam": 4500}


def timeline(s, first, last, saves):
    """Job lines from tick `first` to `last`: `roam` k before tick k x s['roam']
    (k = 0, 1, ...), the save commands at the set's points when `saves`
    (before the `roam` of the same tick)."""
    ev = {}
    if s.get("roam"):
        for t in range(0, last, s["roam"]):
            ev.setdefault(t, []).append("roam %d" % (t // s["roam"]))
    if saves:
        for k in s["points"]:
            ev.setdefault(k, []).insert(0, "savestream t%d" % k)
            ev[k].insert(0, "savegame t%d" % k)
    lines, done = [], first
    for t in sorted(ev):
        if t < first or t >= last:
            continue
        if t > done:
            lines.append("run %d" % (t - done))
            done = t
        lines += ev[t]
    if last > done:
        lines.append("run %d" % (last - done))
    return lines


def die(msg):
    sys.stderr.write("save.py: %s\n" % msg)
    sys.exit(1)


def sha256(path):
    return capture.sha256_file(path)


# ---------------------------------------------------------------- long-play scripts

def script_file(name):
    return os.path.join(HERE, "inputs", "save-%s-p0.txt" % name)


def long_script(seed, ticks):
    """A fixed pseudo-random mix of running, turning, strafing, firing, opening,
    jumping, weapon keys and crouching (controller lines, turned into packets
    with the player's angle by the oracle)."""
    x = seed & 0xffffffff or 1

    def rnd(n):
        nonlocal x
        x ^= (x << 13) & 0xffffffff
        x ^= x >> 17
        x ^= (x << 5) & 0xffffffff
        return x % n

    out = []
    total = 0
    while total < ticks:
        r = rnd(100)
        if r < 40:
            k = 20 + rnd(80)
            turn = 0 if rnd(2) else (5 + rnd(11)) * (1 if rnd(2) else -1)
            out.append((k, 70, 0, turn, 0, RUN | (SHOOT if rnd(2) else 0)))
        elif r < 55:
            out.append((8 + rnd(32), 0, 0, 28 if rnd(2) else -28, 0, 0))
        elif r < 65:
            out.append((10 + rnd(20), 0, 70 if rnd(2) else -70, 0, 0, RUN))
        elif r < 75:
            out.append((10 + rnd(30), 0, 0, 0 if rnd(2) else (4 if rnd(2) else -4), 0, SHOOT))
        elif r < 83:
            out += [(1, 0, 0, 0, 0, OPERATE | SPACE), (5, 0, 0, 0, 0, 0)]
        elif r < 88:
            out += [(1, 70, 0, 0, 0, RUN | JUMP), (15, 70, 0, 0, 0, RUN)]
        elif r < 95:
            out += [(1, 0, 0, 0, 0, 2 + rnd(9)), (5, 0, 0, 0, 0, 0)]
        else:
            out.append((20 + rnd(20), 35, 0, 0, 0, CRAWL))
        total = sum(l[0] for l in out)
    over = total - ticks
    if over:
        c = out[-1]
        out[-1] = (c[0] - over,) + c[1:]
    return out


def do_inputs():
    for name, s in SETS.items():
        if s["packets"] != "script":
            continue
        ticks = s["points"][-1] + s["after"]
        seed = int(hashlib.sha256(name.encode()).hexdigest()[:8], 16)
        capture.write_script(script_file(name), long_script(seed, ticks),
                             "save.py long play, %s, %d ticks, seed %08x" % (name, ticks, seed))
        print("wrote %s" % script_file(name))


# ---------------------------------------------------------------- capture

def read_kv(path):
    out = {}
    for line in open(path):
        t = line.split()
        if len(t) >= 2:
            out[t[0]] = t[1] if len(t) == 2 else t[1:]
    return out


def read_hashes(path):
    out = {}
    for line in open(path):
        t, h, w = line.split()
        out[int(t)] = (h, w)
    return out


def write_hashes(path, recs):
    with open(path, "w") as f:
        for r in recs:
            f.write("%d %016x %016x\n" % (r["tick"], r["hash"], r["world"]))


def trace_hashes(path):
    _, recs = swfix.read_trace(open(path, "rb").read(), os.path.basename(path))
    return recs


def codec(base, stream):
    r = subprocess.run([CODEC, base, stream], capture_output=True, text=True)
    if r.returncode:
        die("codec-test failed on %s: %s" % (stream, r.stderr))
    kv = dict(t.split("=") for t in r.stdout.split()[1:])
    return {k: int(v) for k, v in kv.items() if k in ("raw", "base", "changed", "coded")}


def compare(load, cont, first, last):
    """Ticks first..last of a load's trace against the continuous run: count of
    equal state hashes, equal world hashes, first tick that differs."""
    eq = weq = 0
    diff = None
    for t in range(first, last + 1):
        a, b = load.get(t), cont.get(t)
        if a is None or b is None:
            die("tick %d missing" % t)
        eq += a[0] == b[0]
        weq += a[1] == b[1]
        if diff is None and a[0] != b[0]:
            diff = t
    return dict(ticks=last - first + 1, state_equal=eq, world_equal=weq, first_difference=diff)


def capture_set(name, dest):
    s = SETS[name]
    if not os.path.exists(CODEC):
        die("no codec-test at %s (B64_CODEC_TEST)" % CODEC)
    tmp = os.path.join(capture.TMP, "save-%s-%d" % (name, os.getpid()))
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    run = s["run"]
    last = s["points"][-1] + s["after"]
    if s["packets"] == "fixtures":
        packets = os.path.join(capture.FIX, "input", "%s-%s-p0.txt" % (name, run))
        inp = ["packets %s" % packets]
    else:
        script = script_file(s.get("script", name))
        if not os.path.exists(script):
            die("no script %s (save.py inputs)" % script)
        inp = ["input %s" % script, "record rec"]
    # continuous run
    lines = ["map %d" % s["level"]] + inp + ["saveslots %d" % SLOTS, "savebase t0"]
    if s["god"]:
        lines.append("god 1")
    lines.append("trace cont")
    lines += timeline(s, 0, last, True) + ["endtrace"]
    if s["packets"] == "script":
        lines.append("endrecord")
    lines += ["heap end", "info end"]
    capture.run_job(lines, s["game"], tmp, "save-" + name)
    if s["packets"] == "script":
        packets = os.path.join(tmp, "rec-p0.txt")
    recs = trace_hashes(os.path.join(tmp, "cont.trace"))
    cont = {r["tick"]: ("%016x" % r["hash"], "%016x" % r["world"]) for r in recs}
    if s["packets"] == "fixtures":
        fix = read_hashes(os.path.join(capture.FIX, "trace", name, "%s.hashes" % run))
        bad = [t for t in fix if cont.get(t) != fix[t]]
        if bad:
            die("%s: the run with saves differs from the capture set at tick %d" % (name, bad[0]))
    # loads, each in a fresh process: the map started, the save loaded over it
    points = []
    for i, k in enumerate(s["points"]):
        end = s["points"][i + 1] if i + 1 < len(s["points"]) else last
        modes = [("exact", "exact"), ("timing", "timing")]
        if k == REPAIR_POINT[name]:
            modes += [("game", ""), ("seed", "seed")]
        pt = dict(tick=k, loads={})
        for tag, mode in modes:
            ldir = os.path.join(tmp, "load-%d-%s" % (k, tag))
            os.makedirs(ldir)
            for ext in (".sav", ".savx", ".savf"):
                shutil.copy(os.path.join(tmp, "t%d%s" % (k, ext)), ldir)
            n = end - k if tag in ("exact", "timing") else min(300, end - k)
            capture.run_job(["map %d" % s["level"], "packets %s" % packets,
                             ("loadgame t%d %s" % (k, mode)).strip(), "trace load"] + timeline(s, k, k + n, False)
                            + ["endtrace"],
                            s["game"], ldir, "save-%s-%d-%s" % (name, k, tag))
            lrecs = trace_hashes(os.path.join(ldir, "load.trace"))
            load = {r["tick"]: ("%016x" % r["hash"], "%016x" % r["world"]) for r in lrecs}
            pt["loads"][tag] = compare(load, cont, k, k + n)
        savx = read_kv(os.path.join(tmp, "t%d.savx" % k))
        info = read_kv(os.path.join(tmp, "t%d.swsinfo" % k))
        size = codec(os.path.join(tmp, "t0.sws"), os.path.join(tmp, "t%d.sws" % k))
        sections = []
        for line in open(os.path.join(tmp, "t%d.swsinfo" % k)):
            t = line.split()
            if t[0] == "section":
                sections.append(dict(offset=int(t[1]), bytes=int(t[2]), changed=int(t[3]), name=" ".join(t[4:])))
        pt.update(game_save_bytes=int(savx["stream_bytes"]), game_save_result=int(savx["result"]),
                  game_save_file_bytes=int(savx["bytes"]),
                  symbols_missing=int(savx["symbols_missing"]),
                  stream=dict(bytes=size["raw"], base=size["base"], changed=size["changed"], coded=size["coded"],
                              changed_without_free=int(info["changed_without_free"]),
                              records=int(info["records"]), slot_peak=int(info["slot_peak"]),
                              free_sprites=int(info["free_sprites"]), free_record_slots=int(info["free_record_slots"]),
                              unresolved=int(info["unresolved"]), sections=sections))
        points.append(pt)
    # the tree
    files = {}

    def put(src, rel):
        p = os.path.join(dest, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        shutil.copy(src, p)
        files[rel] = sha256(p)

    if not s.get("roam"):
        put(packets, "input/%s-%s-p0.txt" % (name, run))
        put(os.path.join(tmp, "cont.trace"), "trace/%s/%s.trace" % (name, run))
        hp = os.path.join(tmp, "cont.hashes")
        write_hashes(hp, recs)
        put(hp, "trace/%s/%s.hashes" % (name, run))
        put(os.path.join(tmp, "t0.sws"), "stream/%s/%s-t0.sws" % (name, run))
        for k in s["points"]:
            put(os.path.join(tmp, "t%d.sws" % k), "stream/%s/%s-t%d.sws" % (name, run, k))
    end = read_kv(os.path.join(tmp, "end.info"))
    heap = read_kv(os.path.join(tmp, "end.heap"))
    cap = dict(set=name, game=s["game"], level=s["level"], map=end["mapfile"], run=run, god=s["god"],
               why=s["why"], ticks=last, points=points, files=files,
               end=dict(players=end.get("player"), live_peak=int(end["live_peak"]),
                        records_peak=int(heap["users_peak"]), heap_peak=int(heap["peak"]),
                        krand_calls=int(end["krand_calls"]),
                        last_hash="%016x" % recs[-1]["hash"]),
               data=capture.data_files(s["game"]))
    shutil.rmtree(tmp)
    return cap


def oracle_info():
    b = capture.vault("cat %s/BUILD.txt 2>/dev/null; echo binary $(sha256sum < %s/jfsw/sw | cut -d' ' -f1)"
                      % (ORACLE, ORACLE))
    out = dict(patches={}, dir=ORACLE.replace(os.path.expanduser("~"), "~"))
    for line in b.splitlines():
        k, _, v = line.partition(" ")
        if k == "patch":
            a, c = v.split()
            out["patches"][a] = c
        elif k in ("commit", "binary", "flags", "cflags", "compiler"):
            out[k] = v
    pdir = os.path.join(HERE, "..", "patches", "sw")
    for name in sorted(os.listdir(pdir)):
        if name.endswith(".patch"):
            out["patches"][name] = sha256(os.path.join(pdir, name))
    return out


def manifest_path(dest):
    return os.path.join(dest, "manifest", "save.json")


def do_capture(names, dest):
    path = manifest_path(dest)
    man = json.load(open(path)) if os.path.exists(path) else dict(format=1, sets={})
    man["oracle"] = oracle_info()
    man["codec"] = "engine/save/save_codec.c via codec-test (XOR against the t0 stream, then coded)"
    for name in names:
        cap = capture_set(name, dest)
        man["sets"][name] = cap
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            json.dump(man, f, indent=1, sort_keys=True)
            f.write("\n")
        for pt in cap["points"]:
            ld = " ".join("%s %d/%d first-diff %s" % (t, v["state_equal"], v["ticks"], v["first_difference"])
                          for t, v in sorted(pt["loads"].items()))
            print("%s t%d: game save %d B, stream %d B, changed %d, coded %d; %s" % (
                name, pt["tick"], pt["game_save_bytes"], pt["stream"]["bytes"], pt["stream"]["changed"],
                pt["stream"]["coded"], ld), flush=True)


def do_verify(names):
    tmp = os.path.join(capture.TMP, "save-verify-%d" % os.getpid())
    shutil.rmtree(tmp, ignore_errors=True)
    old = json.load(open(manifest_path(OUT)))
    bad = 0
    for name in names:
        if name not in old["sets"]:
            print("%s: not in the manifest" % name)
            bad += 1
            continue
        cap = capture_set(name, tmp)
        for rel, h in cap["files"].items():
            if old["sets"][name]["files"].get(rel) != h:
                print("%s: %s differs" % (name, rel))
                bad += 1
        # the game's file is compressed with its pointers in it: its size moves with the
        # process's addresses, so it is not compared
        def strip(pts):
            return [{k: v for k, v in p.items() if k != "game_save_file_bytes"} for p in pts]
        if strip(cap["points"]) != strip(old["sets"][name]["points"]):
            print("%s: points differ" % name)
            bad += 1
    shutil.rmtree(tmp, ignore_errors=True)
    if bad:
        die("%d differences" % bad)
    print("verify: %s equal" % ", ".join(names))


def do_check():
    man = json.load(open(manifest_path(OUT)))
    n = 0
    for name, cap in sorted(man["sets"].items()):
        for rel, h in cap["files"].items():
            if sha256(os.path.join(OUT, rel)) != h:
                die("%s: %s hash" % (name, rel))
            n += 1
        if cap["files"]:
            recs = trace_hashes(os.path.join(OUT, "trace", name, "%s.trace" % cap["run"]))
            hashes = read_hashes(os.path.join(OUT, "trace", name, "%s.hashes" % cap["run"]))
            if len(recs) != cap["ticks"] + 1 or any(hashes[r["tick"]] != ("%016x" % r["hash"], "%016x" % r["world"])
                                                     for r in recs):
                die("%s: trace and hashes disagree" % name)
        for pt in cap["points"]:
            ex = pt["loads"]["exact"]
            if ex["state_equal"] != ex["ticks"] or ex["world_equal"] != ex["ticks"]:
                die("%s t%d: the exact load does not continue the run" % (name, pt["tick"]))
    print("check: %d files, %d sets" % (n, len(man["sets"])))


def main(argv):
    if not argv:
        die(__doc__)
    cmd, args = argv[0], argv[1:]
    names = args or list(SETS)
    for n in names:
        if cmd in ("capture", "verify") and n not in SETS:
            die("unknown set %s" % n)
    if cmd == "list":
        for n, s in SETS.items():
            print("%-10s %s level %d, saves at %s, %s" % (n, s["game"], s["level"], s["points"], s["why"]))
    elif cmd == "inputs":
        do_inputs()
    elif cmd == "capture":
        do_capture(names, OUT)
    elif cmd == "verify":
        do_verify(names)
    elif cmd == "check":
        do_check()
    elif cmd == "peaks":
        do_peaks(args)
    else:
        die(__doc__)


def do_peaks(sel):
    import fcntl
    import time
    import tempfile
    import sim
    os.makedirs(capture.TMP, exist_ok=True)
    limit = int(os.environ.get("B64_PEAKS_LIMIT", "900"))
    maps = sim.heap_maps()
    keys = ["%s:%s" % (g, a) for g, a, _ in maps]
    for k in sel:
        if k not in keys:
            die("unknown map %s (one of %s)" % (k, " ".join(keys)))
    s = dict(roam=300, points=[])
    rows = {}
    for game, arg, fname in maps:
        if sel and "%s:%s" % (game, arg) not in sel:
            continue
        tmp = tempfile.mkdtemp(prefix="save-peaks-", dir=capture.TMP)
        lines = ["map %s" % arg, "input %s" % script_file("swyamato"), "god 1"] + timeline(s, 0, 10200, False) + \
                ["heap end", "info end"]
        row = dict(game=game, map=fname, arg=arg)
        t0 = time.time()
        try:
            capture.run_job(lines, game, tmp, "save-peaks", limit=limit)
            h, i = sim.read_keys(os.path.join(tmp, "end.heap")), sim.read_keys(os.path.join(tmp, "end.info"))
            row.update(live_peak=i["live_peak"], records_peak=h["users_peak"], heap_peak_host=h["peak"],
                       heap_peak_cart=h["peak"] - h["users_peak"] * (h["sizeof_user"] - 288))
        except SystemExit:
            ab = os.path.join(tmp, "ABORTED.txt")
            if os.path.exists(ab):
                row["aborted"] = open(ab).read().strip()
            elif time.time() - t0 >= limit:
                row["aborted"] = "no end within %d s (ended by the time limit)" % limit
            else:
                row["aborted"] = "failed"
        row["seconds"] = int(time.time() - t0)
        rows["%s:%s" % (game, arg)] = row
        print(json.dumps(row), flush=True)
        shutil.rmtree(tmp, ignore_errors=True)
    path = os.path.join(OUT, "manifest", "peaks.json")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    oracle = oracle_info()
    with open(os.path.join(capture.TMP, "peaks.lock"), "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        old = json.load(open(path)) if os.path.exists(path) else {}
        if old.get("oracle", {}).get("binary") == oracle.get("binary"):
            for r in old.get("maps", []):
                rows.setdefault("%s:%s" % (r["game"], r["arg"]), r)
        out = [rows[k] for k in keys if k in rows]
        with open(path + ".new", "w") as f:
            json.dump(dict(oracle=oracle, ticks=10200, input="inputs/save-swyamato-p0.txt, god switch, roam every 300",
                           cart_bytes="host peak - records x (host record - 288)", limit_seconds=limit,
                           complete=len(out) == len(keys), maps=out), f, indent=1, sort_keys=True)
            f.write("\n")
        os.replace(path + ".new", path)


if __name__ == "__main__":
    main(sys.argv[1:])
