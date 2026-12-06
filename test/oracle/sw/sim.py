#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior oracle: recorded engine calls for docs/specs/sw-sim.md
(dirty side only; enters the vault through `podman unshare`). Layouts:
docs/specs/oracle-fixtures.md section 7 (functions 1-17, 19-22) and
docs/specs/sw-sim.md section 3 (functions 23-26).

  sim.py list                 probe sets
  sim.py probes [<set>...]    capture into $B64_FIXTURES_SW/sim (default all sets)
  sim.py verify [<set>...]    a fresh capture per set, every file compared with the tree
  sim.py check                re-read every file the manifest names (headers, sizes,
                              hashes; snapshots equal the sim sets' own snapshots)
  sim.py heap                 the game's allocations on every map of the three games:
                              3,000 ticks of zero input from the map start ->
                              $B64_FIXTURES_SW/sim/manifest/heap.json

Tree: sim/snap/<set>/<run>-t<tick>.snap, sim/api/<function>/<set>-<run>-t<tick>.probe,
sim/manifest/probes.json. B64_ORACLE_SW_DIR (vault path, default
~/.build64-dirty/oracle-sw) selects the built oracle, for a copy under notes/.
"""
import json
import os
import shutil
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capture  # noqa: E402

ORACLE = os.environ.get("B64_ORACLE_SW_DIR", "~/.build64-dirty/oracle-sw")
capture.VAULT_RUN = ORACLE + "/run-job.sh"
OUT = os.path.join(capture.FIX, "sim")
RECORDS = 10000

# Function number -> (name, inputs, outputs).
FUNCTIONS = {
    1: ("inside", 3, 1), 2: ("updatesector", 3, 1), 3: ("updatesectorz", 4, 1),
    4: ("getzsofslope", 3, 2), 5: ("getceilzofslope", 3, 1), 6: ("getflorzofslope", 3, 1),
    7: ("nextsectorneighborz", 4, 1), 8: ("getzrange", 6, 4), 9: ("clipmove", 11, 5),
    10: ("pushmove", 8, 5), 11: ("hitscan", 10, 7), 12: ("cansee", 8, 1), 13: ("neartag", 7, 4),
    14: ("ksqrt", 1, 1), 15: ("getangle", 2, 1), 16: ("rotatepoint", 5, 2), 17: ("krand", 1, 2),
    19: ("mulscale", 3, 1), 20: ("divscale", 3, 1), 21: ("scale", 3, 1), 22: ("dmulscale", 5, 1),
    23: ("setspritez", 4, 3), 24: ("setsprite", 4, 3), 25: ("dragpoint", 3, 17), 26: ("spritelists", 3, 10),
}

# Probe sets: the capture sets' maps and runs (capture.SETS) at the ticks of
# their snapshots, plus the largest map at its start.
SETS = {
    "swbullet": dict(base="swbullet", ticks=[0, 300, 600], seed=1101),
    "tdwhirl": dict(base="tdwhirl", ticks=[0], seed=1201),
    "wtwhirl": dict(base="wtwhirl", ticks=[0], seed=1301),
    "dmtank": dict(base="dmtank", ticks=[0], seed=1401),
    "swyamato": dict(game="sw", level=18, mapfile="$YAMATO.MAP", players=1, gametype=0, run="start",
                     ticks=[0], seed=1501,
                     why="the map with the most live sprites at map start (1,742; 768 sectors, 5,876 walls)"),
}


def set_def(name):
    s = dict(SETS[name])
    if "base" in s:
        b = capture.SETS[s["base"]]
        for k in ("game", "level", "mapfile", "players", "gametype", "run", "netopts"):
            if k in b:
                s.setdefault(k, b[k])
    return s


# Level slots 1-28 of the game's table (SW and Twin Dragon; Wanton
# Destruction's table uses the same file names), docs/specs/sw-data.md 6.
LEVEL_FILES = ["$BULLET", "$DOZER", "$SHRINE", "$WOODS", "$WHIRL", "$TANK", "$BOAT", "$GARDEN", "$OUTPOST",
               "$HIDTEMP", "$PLAX1", "$BATH", "$AIRPORT", "$REFINER", "$NEWMINE", "$SUBBASE", "$ROCK", "$YAMATO",
               "$SEABASE", "$VOLCANO", "$SHORE", "$AUTO", "TANK", "$DMWOODS", "$DMSHRIN", "$RUSH", "SHOTGUN",
               "$DMDROP"]
WT_USER_MAPS = ["WDCTF", "WDDM01", "WDDM02", "WDDM03"]
HEAP_TICKS = 3000


def heap_maps():
    """(game, map argument, file name) of every map: SW's 28 slots, Twin
    Dragon's slots whose map is in dragon/, Wanton Destruction's 28 slots
    and its 4 maps outside the table (loaded by file name)."""
    out = [("sw", str(i + 1), f) for i, f in enumerate(LEVEL_FILES)]
    td = {n.upper() for n in os.listdir(os.path.join(capture.DATA, "dragon"))}
    out += [("td", str(i + 1), f) for i, f in enumerate(LEVEL_FILES) if f + ".MAP" in td]
    out += [("wt", str(i + 1), f) for i, f in enumerate(LEVEL_FILES)]
    out += [("wt", f + ".MAP", f) for f in WT_USER_MAPS]
    return out


def read_keys(path):
    return {t[0]: int(t[1]) for t in (l.split() for l in open(path)) if len(t) == 2 and t[1].lstrip("-").isdigit()}


def do_heap():
    os.makedirs(capture.TMP, exist_ok=True)
    rows = []
    for game, arg, fname in heap_maps():
        tmp = tempfile.mkdtemp(prefix="sim-heap-", dir=capture.TMP)
        try:
            capture.run_job(["map %s" % arg, "info start", "heap t0", "run %d" % HEAP_TICKS, "heap end", "info end"],
                            game, tmp, "sim-heap")
            i0, h0 = read_keys(os.path.join(tmp, "start.info")), read_keys(os.path.join(tmp, "t0.heap"))
            h1, i1 = read_keys(os.path.join(tmp, "end.heap")), read_keys(os.path.join(tmp, "end.info"))
            rows.append(dict(game=game, map=fname, arg=arg, numsectors=i0["numsectors"], numwalls=i0["numwalls"],
                             live_sprites_t0=i0["live_sprites"], live_sprites_peak=i1["live_peak"],
                             bytes_t0=h0["live"], bytes_end=h1["live"], bytes_peak=h1["peak"],
                             blocks_t0=h0["blocks"], blocks_peak=h1["blocks_peak"], users_t0=h0["users"],
                             users_peak=h1["users_peak"], sectusers=h1["sectusers"],
                             sizeof_user=h1["sizeof_user"], sizeof_sectuser=h1["sizeof_sectuser"]))
            r = rows[-1]
            print("%s %-9s %4d sectors %5d walls: bytes %7d -> peak %7d, users %4d -> peak %4d, blocks peak %5d" % (
                game, fname, r["numsectors"], r["numwalls"], r["bytes_t0"], r["bytes_peak"], r["users_t0"],
                r["users_peak"], r["blocks_peak"]))
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
    path = os.path.join(OUT, "manifest", "heap.json")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        json.dump(dict(oracle=oracle_info(), ticks=HEAP_TICKS, input="zero packets", host="x86-64 (8-byte pointers)",
                       maps=rows), f, indent=1, sort_keys=True)
        f.write("\n")


def job_lines(name, s):
    lines = capture.map_lines(s)
    done = 0
    for k, t in enumerate(s["ticks"]):
        if t > done:
            if done == 0:
                for p in range(s["players"]):
                    path = os.path.join(capture.FIX, "input", "%s-%s-p%d.txt" % (s["base"], s["run"], p))
                    lines.append("packetsp %d %s" % (p, path) if p else "packets %s" % path)
            lines.append("run %d" % (t - done))
            done = t
        tag = "%s-t%d" % (s["run"], t)
        lines.append("snapshot %s" % tag)
        lines.append("probe %s %d %d" % (tag, RECORDS, s["seed"] + k))
    return lines


def read_probe_header(path):
    with open(path, "rb") as f:
        h = f.read(40)
    if len(h) != 40 or h[:4] != b"B64P":
        capture.die("%s: not a probe file" % path)
    return struct.unpack("<9i", h[4:])  # version fn tick sectors walls nin nout records reserved


def snap_counts(path):
    with open(path, "rb") as f:
        h = f.read(24)
    return struct.unpack("<3i", h[12:24])  # sectors walls live


def capture_set(name, dest):
    s = set_def(name)
    tmp = tempfile.mkdtemp(prefix="sim-%s-" % name, dir=capture.TMP)
    try:
        capture.run_job(job_lines(name, s), s["game"], tmp, "sim-" + name)
        files = {}
        for t in s["ticks"]:
            tag = "%s-t%d" % (s["run"], t)
            snap = os.path.join(dest, "snap", name, tag + ".snap")
            os.makedirs(os.path.dirname(snap), exist_ok=True)
            shutil.move(os.path.join(tmp, tag + ".snap"), snap)
            sectors, walls, live = snap_counts(snap)
            files[os.path.relpath(snap, dest)] = dict(sha256=capture.sha256_file(snap), tick=t, numsectors=sectors,
                                                      numwalls=walls, live_sprites=live)
            for fn, (fname, nin, nout) in sorted(FUNCTIONS.items()):
                src = os.path.join(tmp, "%s.%s.probe" % (tag, fname))
                if not os.path.exists(src):
                    capture.die("%s: %s missing" % (name, os.path.basename(src)))
                v, f, tick, ns, nw, i, o, recs, _ = read_probe_header(src)
                if (v, f, tick, ns, nw, i, o, recs) != (1, fn, t, sectors, walls, nin, nout, RECORDS):
                    capture.die("%s: header of %s" % (name, src))
                if os.path.getsize(src) != 40 + 4 * (nin + nout) * recs:
                    capture.die("%s: size of %s" % (name, src))
                dst = os.path.join(dest, "api", fname, "%s-%s.probe" % (name, tag))
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                shutil.move(src, dst)
                files[os.path.relpath(dst, dest)] = dict(sha256=capture.sha256_file(dst), function=fn, records=recs)
        return dict(game=s["game"], game_name=capture.GAME_NAMES[s["game"]], level=s["level"], map=s["mapfile"],
                    players=s["players"], run=s["run"], ticks=s["ticks"], seed=s["seed"], records=RECORDS,
                    why=s.get("why", "the %s capture set's map and run" % s.get("base", name)),
                    data=capture.data_files(s["game"]), files=files)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def oracle_info():
    patches = {}
    pdir = os.path.join(HERE, "..", "patches", "sw")
    for n in sorted(os.listdir(pdir)):
        if n.endswith(".patch"):
            patches[n] = capture.sha256_file(os.path.join(pdir, n))
    return dict(binary_sha256=capture.vault("sha256sum < %s/jfsw/sw" % ORACLE).split()[0], patches=patches)


def manifest_path(dest):
    return os.path.join(dest, "manifest", "probes.json")


def do_probes(names, dest):
    os.makedirs(capture.TMP, exist_ok=True)
    path = manifest_path(dest)
    man = json.load(open(path)) if os.path.exists(path) else dict(sets={})
    man["oracle"] = oracle_info()
    man["layout"] = "docs/specs/oracle-fixtures.md 7; functions 23-26: docs/specs/sw-sim.md 3"
    man["functions"] = {str(k): dict(name=v[0], inputs=v[1], outputs=v[2]) for k, v in FUNCTIONS.items()}
    for name in names:
        man["sets"][name] = capture_set(name, dest)
        print("%s: %d files" % (name, len(man["sets"][name]["files"])))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write("\n")


def check():
    man = json.load(open(manifest_path(OUT)))
    n = 0
    for name, s in man["sets"].items():
        for rel, info in s["files"].items():
            p = os.path.join(OUT, rel)
            if capture.sha256_file(p) != info["sha256"]:
                capture.die("%s: hash differs from the manifest" % p)
            if rel.endswith(".probe"):
                v, fn, tick, ns, nw, i, o, recs, _ = read_probe_header(p)
                want = FUNCTIONS[fn]
                if (fn, i, o, recs) != (info["function"], want[1], want[2], info["records"]) or \
                        os.path.getsize(p) != 40 + 4 * (i + o) * recs:
                    capture.die("%s: header or size" % p)
            n += 1
        # the capture set's own snapshots, where it has them, are the same bytes
        base = SETS[name].get("base")
        if base:
            for t in s["ticks"]:
                mine = os.path.join(OUT, "snap", name, "%s-t%d.snap" % (s["run"], t))
                theirs = os.path.join(capture.FIX, "snap", base, "%s-t%d.snap" % (s["run"], t))
                if os.path.exists(theirs) and open(mine, "rb").read() != open(theirs, "rb").read():
                    capture.die("%s differs from %s" % (mine, theirs))
    print("check: %d files, every hash, header and size as the manifest says; snapshots equal the capture sets'" % n)


def verify(names):
    os.makedirs(capture.TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="sim-verify-", dir=capture.TMP)
    try:
        do_probes(names, tmp)
        bad = 0
        for root, _, fs in os.walk(os.path.join(tmp, "api")):
            for f in fs:
                a = os.path.join(root, f)
                b = os.path.join(OUT, os.path.relpath(a, tmp))
                if not os.path.exists(b) or open(a, "rb").read() != open(b, "rb").read():
                    print("differs: %s" % os.path.relpath(a, tmp))
                    bad += 1
        print("verify: %s" % ("every probe file equal" if not bad else "%d files differ" % bad))
        return bad
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main(argv):
    if not argv or argv[0] == "list":
        for k in SETS:
            s = set_def(k)
            print("%-9s %s level %d (%s), ticks %s" % (k, s["game"], s["level"], s["mapfile"], s["ticks"]))
        return 0
    if argv[0] == "heap":
        do_heap()
        return 0
    names = argv[1:] or list(SETS)
    for n in names:
        if n not in SETS:
            capture.die("unknown set %s" % n)
    if argv[0] == "probes":
        do_probes(names, OUT)
    elif argv[0] == "verify":
        return 1 if verify(names) else 0
    elif argv[0] == "check":
        check()
    else:
        capture.die("unknown command %s" % argv[0])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
