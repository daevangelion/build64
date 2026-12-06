#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior oracle captures (dirty side only; enters the vault through
`podman unshare`). Layouts: test/oracle/README.md, section "Shadow Warrior".

  capture.py list                   capture sets
  capture.py route <set>...         build the controller scripts of a set closed-loop
                                    (inputs/<set>-p<n>.txt; done once, then frozen)
  capture.py <set>... | all         capture into $B64_WORK/fixtures/sw
  capture.py verify [<set>...]      two fresh captures per set, every file compared
  capture.py check                  re-read every fixture the manifests name; negative control
  capture.py derived                palette lookups and translucency table for the cook
                                    -> $B64_WORK/data/sw-derived (all three games must agree)
  capture.py shaderow               the shade-row fixture (fixtures/sw/shade/, manifest/shade.json)

Scratch: $B64_ORACLE_TMP (default $B64_WORK/tmp/oracle-sw), removed after each
capture. B64_FIXTURES_SW redirects the output tree.
"""
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import swfix  # noqa: E402

WORK = os.environ.get("B64_WORK", os.path.expanduser("~/work/build64"))
DATA = os.path.join(WORK, "data", "sw")
FIX = os.environ.get("B64_FIXTURES_SW", os.path.join(WORK, "fixtures", "sw"))
DERIVED = os.path.join(WORK, "data", "sw-derived")
TMP = os.environ.get("B64_ORACLE_TMP", os.path.join(WORK, "tmp", "oracle-sw"))
VAULT_RUN = "~/.build64-dirty/oracle-sw/run-job.sh"
TICKS = 600

# sync bits of the game's input packet (SK_* bit numbers of the game)
RUN, SHOOT, OPERATE, JUMP, CRAWL = 1 << 16, 1 << 17, 1 << 18, 1 << 19, 1 << 20
LOOK_UP, LOOK_DOWN, CENTER, TURN180 = 1 << 12, 1 << 13, 1 << 8, 1 << 25
SPACE = -(1 << 31)  # bit 31 (space bar / open), as the signed 32-bit packet field

SETS = {
    "swbullet": dict(game="sw", level=1, mapfile="$BULLET.MAP", players=1, gametype=0, run="walk",
                     why="Shadow Warrior, first map (Seppuku Station)"),
    "tdwhirl": dict(game="td", level=5, mapfile="$WHIRL.MAP", players=1, gametype=0, run="walk",
                    why="Twin Dragon, first map (Home Sweet Home; the add-on's loose $WHIRL.MAP over SW.GRP)"),
    "wtwhirl": dict(game="wt", level=5, mapfile="$WHIRL.MAP", players=1, gametype=0, run="walk",
                    why="Wanton Destruction, first map of its own (Chinatown; levels 1-4 are SW's)"),
    "dmtank": dict(game="sw", level=23, mapfile="TANK.MAP", players=2, gametype=1, run="duel",
                   netopts=[0, 0, 0, 1, 0, 0, 1],
                   why="Shadow Warrior deathmatch (Heavy Metal), two players, WangBang with respawn"),
}
GAME_NAMES = {"sw": "Shadow Warrior (SW.GRP)", "td": "Twin Dragon (SW.GRP + dragon/ loose files)",
              "wt": "Wanton Destruction (WT.GRP)"}


def die(msg):
    sys.stderr.write("capture.py: %s\n" % msg)
    sys.exit(1)


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def vault(cmd, env=None):
    full = ["podman", "unshare"]
    if env:
        full += ["env"] + ["%s=%s" % kv for kv in sorted(env.items())]
    full += ["sh", "-c", cmd]
    r = subprocess.run(full, capture_output=True, text=True)
    if r.returncode:
        die("vault command failed: %s\n%s%s" % (cmd, r.stdout, r.stderr))
    return r.stdout


def run_job(lines, game, outdir, name, limit=None):
    """Run one job; `limit` (seconds) kills the job's process group after that long
    (the vault command then fails). SIGKILL: the game takes SIGTERM as a quit event
    and runs on, and `timeout -k` would kill only run-job.sh."""
    os.makedirs(outdir, exist_ok=True)
    job = os.path.join(outdir, "job.txt")
    with open(job, "w") as f:
        f.write("out %s\n" % outdir)
        f.write("".join(l + "\n" for l in lines))
    # the run directory in the vault is per process: several captures may run at once
    pre = "timeout -s KILL %d " % limit if limit else ""
    vault("%ssh %s %s %s-%d" % (pre, VAULT_RUN, job, name, os.getpid()), env={"B64_SW_GAME": game, "B64_WORK": WORK})
    for bad in ("FAILED.txt", "ABORTED.txt"):
        p = os.path.join(outdir, bad)
        if os.path.exists(p):
            die("job %s: %s: %s" % (name, bad, open(p).read().strip()))


def map_lines(s):
    out = []
    if s["players"] > 1:
        out.append("players %d %d" % (s["players"], s["gametype"]))
        out.append("netopts %s" % " ".join(str(v) for v in s["netopts"]))
    out.append("map %d" % s["level"])
    return out


def read_info(path):
    info = {"pl": {}}
    for line in open(path):
        t = line.split()
        if not t:
            continue
        if t[0] == "player":
            p = int(t[1])
            info["pl"][p] = dict(x=int(t[3]), y=int(t[4]), z=int(t[5]), ang=int(t[7]), sect=int(t[9]),
                                      sprite=int(t[11]), health=int(t[13]), dead=int(t[15]), kills=int(t[17]))
        elif t[0] in ("variant", "mapfile"):
            info[t[0]] = t[1]
        elif t[0] == "bounds":
            info[t[0]] = [int(v) for v in t[1:]]
        else:
            info[t[0]] = int(t[1])
    return info


# ---------------------------------------------------------------- scripts

def script_path(name, p):
    return os.path.join(HERE, "inputs", "%s-p%d.txt" % (name, p))


def write_script(path, lines, title):
    with open(path, "w") as f:
        f.write("# sw script: count forward strafe turn aim bits (%s)\n" % title)
        for c, fwd, st, tu, aim, bits in lines:
            f.write("%d %d %d %d %d %d\n" % (c, fwd, st, tu, aim, bits))


def ticks_of(lines):
    return sum(l[0] for l in lines)


# The plan of one player's 600 ticks: fixed action blocks and movement blocks
# whose heading is chosen closed-loop (('move', ticks, forward, bits)).
def plan(duel):
    w = 35
    r = 70
    blocks = [
        ("fixed", [(20, 0, 0, 0, 0, 0)]),
        ("move", 50, w, 0),
        ("move", 50, r, RUN),
        ("fixed", [(15, 0, w, 0, 0, 0), (15, 0, -w, 0, 0, 0)]),
        ("fixed", [(1, 0, 0, 0, 0, 2), (9, 0, 0, 0, 0, 0)]),  # weapon key 2 (shuriken)
        ("face" if duel else "fixed", [(30, 0, 0, 0, 0, SHOOT)]),
        ("move", 40, r, RUN, [(3, JUMP), (17, 0), (3, JUMP), (17, 0)]),
        ("move", 40, w, CRAWL),
        ("fixed", [(10, 0, 0, 0, 0, LOOK_UP), (15, 0, 0, 0, 0, LOOK_DOWN), (1, 0, 0, 0, 0, CENTER),
                   (4, 0, 0, 0, 0, 0)]),
        ("move", 40, w, 0, [(1, OPERATE | SPACE), (9, 0)] * 4),
        ("fixed", [(1, 0, 0, 0, 0, TURN180), (9, 0, 0, 0, 0, 0)]),
        ("move", 60, r, RUN),
        ("face" if duel else "fixed", [(40, r, 0, 10, 0, RUN | SHOOT)]),
        ("move", 60, r, RUN),
        ("move", 90, w, 0),
    ]
    return blocks


def move_lines(ticks, fwd, bits, k, pattern=None):
    """k ticks turning (sign = direction, angvel 28) while moving, then straight;
    pattern: (ticks, extra bits) pieces OR-ed over the block."""
    per = [(fwd, 0, (28 if k > 0 else -28) if i < abs(k) else 0, 0, bits) for i in range(ticks)]
    if pattern:
        i = 0
        out = list(per)
        for n, extra in pattern:
            for j in range(i, min(ticks, i + n)):
                f, s, t, a, b = out[j]
                out[j] = (f, s, t, a, b | extra)
            i += n
        per = out
    lines = []
    for v in per:
        if lines and lines[-1][1:] == v:
            lines[-1] = (lines[-1][0] + 1,) + v
        else:
            lines.append((1,) + v)
    return lines


def probe(s, scripts, ticks, tmp, tag):
    """Run the scripts for `ticks` ticks and return the info at the end."""
    out = os.path.join(tmp, tag)
    paths = []
    for p, lines in enumerate(scripts):
        path = os.path.join(tmp, "%s-p%d.txt" % (tag, p))
        write_script(path, lines, "probe")
        paths.append(path)
    job = map_lines(s) + ["input %s" % paths[0]] + ["inputp %d %s" % (p, paths[p]) for p in range(1, len(paths))]
    job += ["run %d" % ticks, "info end"]
    run_job(job, s["game"], out, "sw-route")
    info = read_info(os.path.join(out, "end.info"))
    shutil.rmtree(out)
    return info


def angle_to(a, b):
    return int(round(math.atan2(b["y"] - a["y"], b["x"] - a["x"]) * 1024 / math.pi)) & 2047


def delta_ang(target, cur):
    d = (target - cur) & 2047
    return d - 2048 if d > 1024 else d


def route(name):
    s = SETS[name]
    n = s["players"]
    duel = n > 1
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(dir=TMP, prefix="route-")
    scripts = [[] for _ in range(n)]
    visited = [[] for _ in range(n)]
    blocks = plan(duel)
    for bi, blk in enumerate(blocks):
        kind = blk[0]
        for p in range(n):
            start = ticks_of(scripts[p])
            if kind == "fixed":
                scripts[p] += blk[1]
                continue
            if kind == "face":
                # turn toward the nearest other player (closed loop), then the block
                lines = blk[1]
                info = probe(s, scripts, start, tmp, "f")
                me = info["pl"][p]
                other = min((info["pl"][q] for q in range(n) if q != p),
                            key=lambda o: (o["x"] - me["x"]) ** 2 + (o["y"] - me["y"]) ** 2)
                d = delta_ang(angle_to(me, other), me["ang"])
                turn = []
                steps = min(8, abs(d) // 141)
                if steps:
                    turn.append((steps, 0, 0, 100 if d > 0 else -100, 0, 0))
                used = ticks_of(turn)
                rest = list(lines)
                c0 = rest[0]
                rest[0] = (c0[0] - used,) + c0[1:]
                if rest[0][0] <= 0:
                    die("face block too short")
                scripts[p] += turn + rest
                print("%s p%d face: delta %d, %d turn ticks" % (name, p, d, steps), flush=True)
                continue
            ticks, fwd, bits = blk[1], blk[2], blk[3]
            pattern = blk[4] if len(blk) > 4 else None
            base = probe(s, scripts, start, tmp, "b")["pl"][p] if start else None
            best = None
            for k in (0, 4, -4, 8, -8, 13, -13, 20):
                cand = [sc[:] for sc in scripts]
                cand[p] = scripts[p] + move_lines(ticks, fwd, bits, k, pattern)
                for q in range(n):  # the others idle over this block while p is chosen
                    if q != p and ticks_of(cand[q]) < start + ticks:
                        cand[q] = cand[q] + [(start + ticks - ticks_of(cand[q]), 0, 0, 0, 0, 0)]
                end = probe(s, cand, start + ticks, tmp, "c")["pl"][p]
                b0 = base or end
                disp = math.hypot(end["x"] - b0["x"], end["y"] - b0["y"]) if base else 0
                far = min((math.hypot(end["x"] - v[0], end["y"] - v[1]) for v in visited[p]), default=0)
                score = disp + 0.5 * far - (100000 if end["dead"] else 0)
                if best is None or score > best[0]:
                    best = (score, k, end)
            scripts[p] += move_lines(ticks, fwd, bits, best[1], pattern)
            visited[p].append((best[2]["x"], best[2]["y"]))
            print("%s p%d block %d: turn %d ticks, end %d %d" % (name, p, bi, best[1], best[2]["x"], best[2]["y"]),
                  flush=True)
    for p in range(n):
        if ticks_of(scripts[p]) != TICKS:
            die("%s p%d script holds %d ticks" % (name, p, ticks_of(scripts[p])))
        write_script(script_path(name, p), scripts[p], "%s player %d, built by capture.py route" % (name, p))
    shutil.rmtree(tmp)


# ---------------------------------------------------------------- capture

def oracle_build():
    txt = vault("cat ~/.build64-dirty/oracle-sw/BUILD.txt")
    b = {"project": None, "commit": None, "submodules": {}, "patches": {}, "flags": None, "cflags": None,
         "compiler": None}
    for line in txt.splitlines():
        k, _, v = line.partition(" ")
        if k == "submodule":
            a, c = v.split()
            b["submodules"][a] = c
        elif k == "patch":
            a, c = v.split()
            b["patches"][a] = c
        elif k in b:
            b[k] = v
    b["binary_sha256"] = vault("sha256sum < ~/.build64-dirty/oracle-sw/jfsw/sw").split()[0]
    for name in os.listdir(os.path.join(HERE, "..", "patches", "sw")):
        if name.endswith(".patch"):
            h = sha256_file(os.path.join(HERE, "..", "patches", "sw", name))
            if b["patches"].get(name) != h:
                die("the built oracle does not carry %s as in the repository: run sw/build.sh" % name)
    return b


_data_hash = {}


def data_files(game):
    if game == "sw":
        names = ["SW.GRP"]
    elif game == "wt":
        names = ["WT.GRP"]
    else:
        names = ["SW.GRP"] + sorted("dragon/" + f for f in os.listdir(os.path.join(DATA, "dragon"))
                                    if f.upper().endswith((".MAP", ".ART", ".VOC", ".ANM", ".IAF")))
    out = {}
    for n in names:
        if n not in _data_hash:
            _data_hash[n] = sha256_file(os.path.join(DATA, n))
        out[n] = _data_hash[n]
    return out


STATE_KEYS = ("level", "numsectors", "numwalls", "live_sprites", "skill", "players", "gametype", "norespawn",
              "killlimit", "timelimit", "spawnmarkers", "teamplay", "hurtteammate", "nuke", "autoaim",
              "spritepool", "maxsprites", "maxsectors", "maxwalls", "randomseed", "mapcrc", "mapbytes")


def expected_map(game, mapfile):
    """(CRC-32, size) of the map file the set must load: the add-on's loose file
    for Twin Dragon, else the GRP entry."""
    if game == "td":
        data = open(os.path.join(DATA, "dragon", mapfile), "rb").read()
        return zlib.crc32(data), len(data)
    with open(os.path.join(DATA, "WT.GRP" if game == "wt" else "SW.GRP"), "rb") as f:
        if f.read(12) != b"KenSilverman":
            die("not a GRP file")
        n = struct.unpack("<I", f.read(4))[0]
        off = 16 + 16 * n
        for _ in range(n):
            name, size = struct.unpack("<12sI", f.read(16))
            if name.rstrip(b"\0").decode("latin1").upper() == mapfile:
                f.seek(off)
                data = f.read(size)
                return zlib.crc32(data), len(data)
            off += size
    die("%s not in the %s GRP" % (mapfile, game))


def capture_set(name, dest):
    """Capture one set into the fixture tree `dest`; returns its manifest."""
    s = SETS[name]
    n = s["players"]
    run = s["run"]
    for p in range(n):
        if not os.path.exists(script_path(name, p)):
            die("%s: no script %s (run: capture.py route %s)" % (name, script_path(name, p), name))
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(dir=TMP, prefix="cap-%s-" % name)
    a = os.path.join(tmp, "a")
    job = map_lines(s) + ["info start", "snapshot %s-t0" % run, "record rec",
                          "input %s" % script_path(name, 0)]
    job += ["inputp %d %s" % (p, script_path(name, p)) for p in range(1, n)]
    job += ["trace %s" % run, "run %d" % (TICKS // 2), "snapshot %s-t%d" % (run, TICKS // 2),
            "run %d" % (TICKS - TICKS // 2), "endtrace", "endrecord", "snapshot %s-t%d" % (run, TICKS), "info end"]
    run_job(job, s["game"], a, "sw-cap")
    # replay from the recorded packets alone, no snapshots: must give the same trace
    b = os.path.join(tmp, "b")
    job = map_lines(s) + ["packets %s" % os.path.join(a, "rec-p0.txt")]
    job += ["packetsp %d %s" % (p, os.path.join(a, "rec-p%d.txt" % p)) for p in range(1, n)]
    job += ["trace %s" % run, "run %d" % TICKS, "endtrace"]
    run_job(job, s["game"], b, "sw-replay")
    tr = open(os.path.join(a, run + ".trace"), "rb").read()
    if tr != open(os.path.join(b, run + ".trace"), "rb").read():
        die("%s: the packet replay does not reproduce the scripted trace" % name)
    hdr, recs = swfix.read_trace(tr, name)
    if hdr["records"] != TICKS + 1 or hdr["players"] != n:
        die("%s: trace header %r" % (name, hdr))
    # packets file = the trace's inputs, tick by tick
    for p in range(n):
        pk = swfix.read_lines(os.path.join(a, "rec-p%d.txt" % p), 6)
        if len(pk) != TICKS or any(tuple(recs[k + 1]["inputs"][p].values()) != pk[k] for k in range(TICKS)):
            die("%s: packet recording of player %d disagrees with the trace inputs" % (name, p))
    snaps = {}
    for t in (0, TICKS // 2, TICKS):
        sh, live = swfix.read_snap(open(os.path.join(a, "%s-t%d.snap" % (run, t)), "rb").read(), name)
        rec = recs[t]
        if sh["tick"] != t or sh["live"] != rec["live"] or sh["randomseed"] != rec["randomseed"] \
                or sh["krand_calls"] != rec["krand_calls"] or sh["totalclock"] != 3 * t:
            die("%s: snapshot t%d disagrees with trace record %d" % (name, t, t))
        snaps[t] = sh
    i0 = read_info(os.path.join(a, "start.info"))
    i1 = read_info(os.path.join(a, "end.info"))
    if i0["mapfile"].upper() != s["mapfile"]:
        die("%s: loaded %s, expected %s" % (name, i0["mapfile"], s["mapfile"]))
    if (i0["mapcrc"], i0["mapbytes"]) != expected_map(s["game"], s["mapfile"]):
        die("%s: the loaded map file is not the expected one (crc %08x, %d bytes)" % (name, i0["mapcrc"],
                                                                                      i0["mapbytes"]))
    if i1["level_exits_ignored"]:
        print("%s: level exit at tick %d (ignored; the run stayed on the map)" % (name, i1["first_exit_tick"]))

    # export
    m = name
    files = []

    def put(src, rel):
        dst = os.path.join(dest, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        files.append(dict(path=rel, bytes=os.path.getsize(dst), sha256=sha256_file(dst)))
        return dst

    inputs = []
    for p in range(n):
        rel = "input/%s-%s-p%d.txt" % (m, run, p)
        put(os.path.join(a, "rec-p%d.txt" % p), rel)
        inputs.append(files.pop())
    for t in (0, TICKS // 2, TICKS):
        put(os.path.join(a, "%s-t%d.snap" % (run, t)), "snap/%s/%s-t%d.snap" % (m, run, t))
    put(os.path.join(a, run + ".trace"), "trace/%s/%s.trace" % (m, run))
    hp = os.path.join(tmp, "hashes")
    with open(hp, "w") as f:
        for r in recs:
            f.write("%d %016x %016x\n" % (r["tick"], r["hash"], r["world"]))
    put(hp, "trace/%s/%s.hashes" % (m, run))

    peak_live = max(r["live"] for r in recs)
    state = {k: i0[k] for k in STATE_KEYS}
    state["start"] = [dict(x=i0["pl"][p]["x"], y=i0["pl"][p]["y"], z=i0["pl"][p]["z"],
                           ang=i0["pl"][p]["ang"], sectnum=i0["pl"][p]["sect"],
                           sprite=i0["pl"][p]["sprite"]) for p in range(n)]
    end = dict(level_exits_ignored=i1["level_exits_ignored"], first_exit_tick=i1["first_exit_tick"],
               players=[dict(health=i1["pl"][p]["health"], dead=i1["pl"][p]["dead"],
                             kills=i1["pl"][p]["kills"]) for p in range(n)],
               krand_calls=recs[-1]["krand_calls"], randomseed=recs[-1]["randomseed"],
               last_hash="%016x" % recs[-1]["hash"], last_world="%016x" % recs[-1]["world"])
    capture = dict(kind="sim", name=run, map=s["mapfile"], level=s["level"], ticks=TICKS, input=inputs,
                   state=state, end=end, peaks=dict(live_sprites=peak_live), files=files)
    shutil.rmtree(tmp)
    return capture


def manifest(name, capture, build):
    s = SETS[name]
    settings = dict(
        game=s["game"], game_name=GAME_NAMES[s["game"]], level=s["level"], players=s["players"],
        gametype=s["gametype"], netopts=s.get("netopts"), skill=capture["state"]["skill"],
        sprite_pool=capture["state"]["spritepool"], tick_rate=40, synctics=3, why=s["why"],
        clock="totalclock = 3 x ticks done before every tick and every capture; the wall clock is never read",
        sound="off (sound effects, music, ambient sounds, voices)",
        char="plain char unsigned (-funsigned-char), -O2, -fno-strict-aliasing, x86-64",
    )
    return dict(format=1, set=name, oracle=build, settings=settings, data=data_files(s["game"]),
                captures=[capture])


def do_capture(names, dest):
    build = oracle_build()
    for name in names:
        cap = capture_set(name, dest)
        man = manifest(name, cap, build)
        path = os.path.join(dest, "manifest", name + ".json")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            json.dump(man, f, indent=1, sort_keys=True)
            f.write("\n")
        print("%s: %d files, last hash %s" % (name, len(cap["files"]) + len(cap["input"]), cap["end"]["last_hash"]),
              flush=True)


def tree_files(root):
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            p = os.path.join(d, f)
            out[os.path.relpath(p, root)] = open(p, "rb").read()
    return out


def verify(names):
    os.makedirs(TMP, exist_ok=True)
    bad = 0
    for name in names:
        trees = []
        for k in range(2):
            t = tempfile.mkdtemp(dir=TMP, prefix="verify-")
            do_capture([name], t)
            trees.append(t)
        f0, f1 = tree_files(trees[0]), tree_files(trees[1])
        ref = {}
        for rel in f0:
            fp = os.path.join(FIX, rel)
            if os.path.exists(fp):
                ref[rel] = open(fp, "rb").read()
        for rel in sorted(set(f0) | set(f1)):
            if f0.get(rel) != f1.get(rel):
                print("DIFF between fresh captures: %s" % rel)
                bad += 1
            elif rel.startswith("manifest/"):
                continue  # compared through their file lists
            elif ref.get(rel) != f0.get(rel):
                print("DIFF against %s: %s" % (FIX, rel))
                bad += 1
        for t in trees:
            shutil.rmtree(t)
        print("%s: %d files compared" % (name, len(f0)))
    if bad:
        die("%d differences" % bad)
    print("verify: identical")


def check():
    mans = sorted(f for f in os.listdir(os.path.join(FIX, "manifest")) if f.endswith(".json"))
    if not mans:
        die("no manifests in %s" % FIX)
    named = set()
    n = 0
    for mf in mans:
        man = json.load(open(os.path.join(FIX, "manifest", mf)))
        if "captures" not in man:
            continue  # static.json: static.py's own layout, read by `static.py check`
        for cap in man["captures"]:
            for ent in cap["files"] + cap.get("input", []):
                p = os.path.join(FIX, ent["path"])
                if ent["path"] in named:
                    die("%s named twice" % ent["path"])
                named.add(ent["path"])
                data = open(p, "rb").read()
                if len(data) != ent["bytes"] or hashlib.sha256(data).hexdigest() != ent["sha256"]:
                    die("%s: size or hash differs from the manifest" % ent["path"])
                if p.endswith(".trace"):
                    hdr, recs = swfix.read_trace(data, ent["path"])
                    hp = p[:-6] + ".hashes"
                    lines = open(hp).read().split("\n")[:-1]
                    if lines != ["%d %016x %016x" % (r["tick"], r["hash"], r["world"]) for r in recs]:
                        die("%s: hashes file disagrees with the trace" % hp)
                    if "%016x" % recs[-1]["hash"] != cap["end"]["last_hash"]:
                        die("%s: last hash differs from the manifest" % ent["path"])
                    trace_ref = (ent["path"], data)
                elif p.endswith(".snap"):
                    swfix.read_snap(data, ent["path"])
                elif ent["path"].startswith("input/"):
                    if len(swfix.read_lines(p, 6)) != cap["ticks"]:
                        die("%s: not %d ticks" % (ent["path"], cap["ticks"]))
                elif p.endswith(".shaderow"):
                    drawn = [l.split() for l in open(p) if l.startswith("shade ")]
                    if [(int(t[1]), int(t[3])) for t in drawn] != [(r["shade"], r["drawn"]) for r in cap["shades"]]:
                        die("%s: disagrees with the manifest" % ent["path"])
                n += 1
    on_disk = set()
    for d in ("input", "snap", "trace", "shade"):
        for rel in tree_files(os.path.join(FIX, d)) if os.path.isdir(os.path.join(FIX, d)) else {}:
            on_disk.add(os.path.join(d, rel))
    extra = on_disk - named - {p for p in on_disk if p.endswith(".hashes")}
    if extra:
        die("files not named by any manifest: %s" % sorted(extra)[:5])
    # negative control: one flipped byte in a trace record must be caught
    path, data = trace_ref
    bad = bytearray(data)
    bad[len(bad) // 2] ^= 1
    try:
        swfix.read_trace(bytes(bad), "flipped")
    except ValueError as e:
        print("negative control caught: %s" % e)
    else:
        die("negative control: a flipped byte in %s was not detected" % path)
    print("check: %d files from %d manifests read and verified" % (n, len(mans)))


# ---------------------------------------------------------------- palette data for the cook

def read_swpl(data):
    """SWPL file -> (rows, {pal: table bytes}); parsed to the last byte."""
    if data[:4] != b"SWPL":
        raise ValueError("not an SWPL file")
    rows, n = struct.unpack_from("<HH", data, 4)
    p, out = 8, {}
    for _ in range(n):
        pal = struct.unpack_from("<H", data, p)[0]
        if pal in out:
            raise ValueError("pal %d twice" % pal)
        out[pal] = data[p + 2:p + 2 + rows * 256]
        p += 2 + rows * 256
    if p != len(data):
        raise ValueError("SWPL: %d trailing bytes" % (len(data) - p))
    return rows, out


def derived():
    """palookup.bin and transluc.bin as the game builds them at boot (before any
    map), for each of the three games; they must be identical."""
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(dir=TMP, prefix="derived-")
    got = {}
    for game in ("sw", "wt", "td"):
        out = os.path.join(tmp, game)
        run_job(["palookup palookup", "transluc transluc"], game, out, "sw-derived")
        got[game] = (open(os.path.join(out, "palookup.bin"), "rb").read(),
                     open(os.path.join(out, "transluc.bin"), "rb").read())
    if got["sw"] != got["wt"] or got["sw"] != got["td"]:
        die("the three games build different palette tables")
    pl, tr = got["sw"]
    rows, tables = read_swpl(pl)
    if len(tr) != 65536:
        die("transluc: %d bytes" % len(tr))
    os.makedirs(DERIVED, exist_ok=True)
    files = []
    for name, data in (("palookup.bin", pl), ("transluc.bin", tr)):
        with open(os.path.join(DERIVED, name), "wb") as f:
            f.write(data)
        files.append(dict(path=name, bytes=len(data), sha256=hashlib.sha256(data).hexdigest()))
    man = dict(format=1, oracle=oracle_build(), rows=rows, pals=sorted(tables), files=files,
               games=["sw", "wt", "td"],
               note="built by the game at boot from PALETTE.DAT and its own remap tables, before any map; "
                    "identical for Shadow Warrior, Wanton Destruction and Twin Dragon; transluc.bin is the "
                    "engine's translucency table as loaded from PALETTE.DAT")
    with open(os.path.join(DERIVED, "manifest.json"), "w") as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write("\n")
    shutil.rmtree(tmp)
    print("derived: %d tables of %d rows (pals %s), transluc 65536 bytes -> %s" % (
        len(tables), rows, " ".join(str(p) for p in sorted(tables)), DERIVED))


SHADES = (-128, -20, -5, 0, 4, 8, 12, 16, 20, 24, 28, 31, 32, 40, 64, 127)


def shaderow():
    """One far wall of $BULLET.MAP drawn by the classic renderer at a range of
    shades; the drawn index and the lookup rows it implies."""
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(dir=TMP, prefix="shade-")
    run_job(["map 1", "shaderow bullet -1 %s" % " ".join(str(s) for s in SHADES)], "sw", tmp, "sw-shade")
    src = os.path.join(tmp, "bullet.shaderow")
    rel = "shade/bullet.shaderow"
    dst = os.path.join(FIX, rel)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)
    rec = {}
    rows = []
    for line in open(dst):
        t = line.split()
        if t[0] == "shade":
            rows.append(dict(shade=int(t[1]), drawn=int(t[3]),
                             rows=[] if t[5] == "none" else [int(v) for v in t[5].split(",")]))
        elif t[0] in ("wall", "camera", "hit"):
            rec[t[0]] = t[1:]
        elif t[0] in ("visibility", "numpalookups", "color"):
            rec[t[0]] = int(t[1])
    base = [r for r in rows if r["shade"] == 0][0]["rows"]
    if len(base) != 1:
        die("shaderow: shade 0 does not name one row: %r" % base)
    for r in rows:
        want = min(max(base[0] + r["shade"], 0), rec["numpalookups"] - 1)
        if want not in r["rows"]:
            die("shaderow: shade %d drew row(s) %r, the rule gives %d" % (r["shade"], r["rows"], want))
    w = rec["wall"]
    cap = dict(kind="shaderow", map="$BULLET.MAP", level=1, wall=int(w[0]), sector=int(w[2]), picnum=int(w[4]),
               pal=int(w[6]), distance=int(rec["hit"][4]), visibility=rec["visibility"], color=rec["color"],
               distance_row=base[0], shades=rows,
               rule="row = clamp(distance row + shade, 0, %d), confirmed at every shade listed"
                    % (rec["numpalookups"] - 1),
               files=[dict(path=rel, bytes=os.path.getsize(dst), sha256=sha256_file(dst))])
    man = dict(format=1, set="shade", oracle=oracle_build(), data=data_files("sw"), captures=[cap],
               settings=dict(renderer="classic 8-bit software renderer (jfbuild drawrooms), 640x480, no sprites drawn",
                             method="the wall's tile filled with one colour; the pixel at the screen centre read back"))
    with open(os.path.join(FIX, "manifest", "shade.json"), "w") as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write("\n")
    shutil.rmtree(tmp)
    print("shaderow: wall %s pal %s distance %s: distance row %d; rule holds at %d shades" % (
        w[0], w[6], rec["hit"][4], base[0], len(rows)))


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return
    cmd = argv[0]
    if cmd == "list":
        for k, s in SETS.items():
            print("%-9s %s level %d (%s), %d player(s): %s" % (k, s["game"], s["level"], s["mapfile"], s["players"],
                                                              s["why"]))
    elif cmd == "route":
        for name in argv[1:]:
            route(name)
    elif cmd == "verify":
        verify(argv[1:] or list(SETS))
    elif cmd == "check":
        check()
    elif cmd == "derived":
        derived()
    elif cmd == "shaderow":
        os.makedirs(os.path.join(FIX, "manifest"), exist_ok=True)
        shaderow()
    else:
        names = list(SETS) if argv == ["all"] else argv
        for name in names:
            if name not in SETS:
                die("unknown set %s" % name)
        do_capture(names, FIX)


if __name__ == "__main__":
    main(sys.argv[1:])
