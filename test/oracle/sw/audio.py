#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior oracle: sound measurements for docs/specs/sw-audio.md
(dirty side only; enters the vault through `podman unshare`). Needs an oracle
built with patch 0020 (the job commands `sound`, `soundlog`, `teleport`,
`voiceprobe`; test/oracle/sw/USAGE.txt).

  audio.py feedback    the four fixture sets with sound off, then on with the
                       tick clock (twice) and the wall clock (twice): each trace
                       against the fixture, the game's sound-state queries by site
  audio.py girl        Wanton Destruction $TANK: player 0 put 600 units in front
                       of the wash girl, operate once a second for 60 s, in the
                       same five modes; first tick whose state differs from sound off
  audio.py voices      every table entry played alone at the listener with the tick
                       clock: ticks until the voice ends, against the length rule
  audio.py data        SW.RTS directory and the cutscene headers (no oracle run)
  audio.py all         all four

Results go to $B64_WORK/fixtures/sw/audio/ (summary JSON per command, and
voices.txt). B64_SW_ORACLE names the oracle directory in the vault (default
~/.build64-dirty/oracle-sw); scratch is $B64_ORACLE_TMP/audio.
"""
import collections
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capture  # noqa: E402
import swfix  # noqa: E402

ORACLE = os.environ.get("B64_SW_ORACLE", "~/.build64-dirty/oracle-sw")
OUT = os.path.join(capture.FIX, "audio")
TMP = os.path.join(capture.TMP, "audio")
MODES = (("off", None), ("tick", "tick"), ("tick2", "tick"), ("wall", "wall"), ("wall2", "wall"))
GIRL_TICKS = 2400
WASHGIRL = 5032          # the wash girl's actor id (its first tile)


def run(lines, game, outdir, name):
    shutil.rmtree(outdir, ignore_errors=True)
    os.makedirs(outdir)
    job = os.path.join(outdir, "job.txt")
    with open(job, "w") as f:
        f.write("out %s\n" % outdir)
        f.write("".join(l + "\n" for l in lines))
    cmd = "sh %s/run-job.sh %s audio-%s-%d" % (ORACLE, job, name, os.getpid())
    r = subprocess.run(["podman", "unshare", "env", "B64_SW_GAME=" + game, "B64_WORK=" + capture.WORK,
                        "sh", "-c", cmd], capture_output=True, text=True)
    for bad in ("FAILED.txt", "ABORTED.txt"):
        p = os.path.join(outdir, bad)
        if os.path.exists(p):
            capture.die("job %s: %s: %s" % (name, bad, open(p).read().strip()))
    if r.returncode:
        capture.die("job %s failed:\n%s%s" % (name, r.stdout, r.stderr))


def sound_lines(mode):
    return [] if mode is None else ["sound 1 1 %s" % mode]


def read_log(path):
    ev = collections.defaultdict(list)
    for line in open(path):
        t = line.split()
        if t and t[0] != "#":
            ev[t[0]].append(t[1:])
    return ev


def sim_site(site):
    """True for a query made by the simulation, not by the sound list's own upkeep."""
    return not site.startswith("sounds.c:")


def summarise(log):
    ev = read_log(log)
    sites = collections.Counter()
    yes = collections.Counter()
    for tick, site, handle, ans in ev["active"]:
        sites[site] += 1
        yes[site] += int(ans)
    return dict(requests=len(ev["req"]), plays=sum(1 for e in ev["play"] if int(e[-1]) > 0),
                refused=sum(1 for e in ev["play"] if int(e[-1]) <= 0),
                queries={s: [sites[s], yes[s]] for s in sorted(sites)},
                sim_queries=sum(n for s, n in sites.items() if sim_site(s)),
                sim_queries_true=sum(n for s, n in yes.items() if sim_site(s))), ev


def answers(ev):
    return [(e[0], e[1], e[3]) for e in ev["active"]]


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def feedback():
    result = {}
    for name, s in capture.SETS.items():
        fix = os.path.join(capture.FIX, "trace", name, s["run"] + ".trace")
        packets = [os.path.join(capture.FIX, "input", "%s-%s-p%d.txt" % (name, s["run"], p))
                   for p in range(s["players"])]
        per = {}
        logs = {}
        for mode, clock in MODES:
            d = os.path.join(TMP, name, mode)
            lines = sound_lines(clock) + ["soundlog s"] + capture.map_lines(s)
            lines += ["packets %s" % packets[0]] + ["packetsp %d %s" % (p, packets[p]) for p in range(1, len(packets))]
            lines += ["trace t", "run %d" % capture.TICKS, "endtrace"]
            run(lines, s["game"], d, "%s-%s" % (name, mode))
            summ, ev = summarise(os.path.join(d, "s.sndlog"))
            summ["trace_equals_fixture"] = sha(os.path.join(d, "t.trace")) == sha(fix)
            per[mode] = summ
            logs[mode] = answers(ev)
        per["tick_runs_agree"] = logs["tick"] == logs["tick2"]
        per["wall_runs_agree"] = logs["wall"] == logs["wall2"]
        result[name] = per
        print("%-9s %s" % (name, json.dumps({m: per[m]["trace_equals_fixture"] for m, _ in MODES})))
    return result


def girl_input(path):
    press = capture.OPERATE | capture.SPACE
    with open(path, "w") as f:
        f.write("# idle in front of the wash girl, operate for one tick every 40\n")
        for _ in range(GIRL_TICKS // 40):
            f.write("1 0 0 0 0 %d\n39 0 0 0 0 0\n" % press)


def girl():
    os.makedirs(TMP, exist_ok=True)
    inp = os.path.join(TMP, "girl-input.txt")
    girl_input(inp)
    recs = {}
    result = {}
    for mode, clock in MODES:
        d = os.path.join(TMP, "girl", mode)
        lines = sound_lines(clock) + ["soundlog s", "map 6", "teleport %d 600" % WASHGIRL, "input %s" % inp,
                                      "trace t", "run %d" % GIRL_TICKS, "endtrace"]
        run(lines, "wt", d, "girl-" + mode)
        summ, ev = summarise(os.path.join(d, "s.sndlog"))
        _, r = swfix.read_trace(open(os.path.join(d, "t.trace"), "rb").read(), "girl-" + mode)
        recs[mode] = r
        summ["teleport"] = " ".join(ev["teleport"][0]) if ev["teleport"] else None
        summ["krand_calls_end"] = r[-1]["krand_calls"]
        summ["last_hash"] = "%016x" % r[-1]["hash"]
        summ["answers"] = answers(ev)
        result[mode] = summ
    base = recs["off"]
    for mode, _ in MODES:
        r = recs[mode]
        diff = [k for k in range(len(base)) if r[k]["hash"] != base[k]["hash"]]
        result[mode]["first_tick_differing_from_off"] = diff[0] if diff else None
        result[mode]["ticks_differing_from_off"] = len(diff)
        print("girl %-5s krand %d, first differing record %s, sim queries %d (%d true)" % (
            mode, result[mode]["krand_calls_end"], result[mode]["first_tick_differing_from_off"],
            result[mode]["sim_queries"], result[mode]["sim_queries_true"]))
    for a, b in (("tick", "tick2"), ("wall", "wall2")):
        result[a + "_runs_agree"] = (result[a]["answers"] == result[b]["answers"]
                                     and result[a]["last_hash"] == result[b]["last_hash"])
    for mode, _ in MODES:
        result[mode]["answers"] = len(result[mode]["answers"])
    return result


# ---------------------------------------------------------------- data files

def grp(path):
    d = open(path, "rb").read()
    if d[:12] != b"KenSilverman":
        capture.die("%s: not a GRP" % path)
    n = struct.unpack_from("<i", d, 12)[0]
    off, out = 16 + 16 * n, {}
    for i in range(n):
        name = d[16 + 16 * i:28 + 16 * i].rstrip(b"\0").decode().upper()
        size = struct.unpack_from("<i", d, 28 + 16 * i)[0]
        out[name] = d[off:off + size]
        off += size
    return out


def voc_info(body):
    """(rate, samples) of an 8-bit mono VOC: block types 1 and 9 summed."""
    if body[:19] != b"Creative Voice File":
        return None
    at = struct.unpack_from("<H", body, 20)[0]
    rate, n = 0, 0
    while at < len(body) and body[at] != 0:
        kind = body[at]
        size = int.from_bytes(body[at + 1:at + 4], "little")
        blk = body[at + 4:at + 4 + size]
        if kind == 1:
            rate = 1000000 // (256 - blk[0])
            n += size - 2
        elif kind == 9:
            rate = struct.unpack_from("<I", blk, 0)[0]
            n += size - 12
        elif kind == 2:
            n += size
        at += 4 + size
    return rate, n


def game_files(game):
    files = grp(os.path.join(capture.DATA, "WT.GRP" if game == "wt" else "SW.GRP"))
    if game == "td":
        dr = os.path.join(capture.DATA, "dragon")
        for f in os.listdir(dr):
            if f.upper().endswith((".VOC", ".ANM", ".MAP", ".ART")):
                files[f.upper()] = open(os.path.join(dr, f), "rb").read()
    return files


def rts_info(path):
    d = open(path, "rb").read()
    ident, n, ofs = struct.unpack_from("<4sii", d, 0)
    lumps = []
    for i in range(n):
        pos, size, name = struct.unpack_from("<ii8s", d, ofs + 16 * i)
        vi = voc_info(d[pos:pos + size]) if size else None
        lumps.append(dict(index=i, name=name.rstrip(b"\0").decode(), bytes=size,
                          rate=vi[0] if vi else None, samples=vi[1] if vi else None))
    return dict(ident=ident.decode(), lumps=n, directory=ofs, bytes=len(d), sha256=hashlib.sha256(d).hexdigest(),
                entries=lumps)


# The game's frame schedule: 120 Hz clock units each frame is held, as the
# spec states it (sw-audio.md 6); used here only to print totals per file.
def hold(anim, i, n):
    if anim == 0:
        return 120 if i == n - 1 else 360 if i == 1 else 8
    if anim == 2:
        return 10 + (30 if i == 1 else 0) + (120 if i == n - 1 else 0)
    return 16 + (120 if i == n - 1 else 0)


def anm_info(body):
    u16 = lambda o: struct.unpack_from("<H", body, o)[0]
    u32 = lambda o: struct.unpack_from("<I", body, o)[0]
    return dict(width=u16(20), height=u16(22), records=u32(8), frames=u32(64), rate=u16(68),
                last_delta=body[26], bytes=len(body), sha256=hashlib.sha256(body).hexdigest())


def data():
    out = dict(rts=rts_info(os.path.join(capture.DATA, "SW.RTS")))
    td_rts = os.path.join(capture.DATA, "dragon", "Sw.rts")
    out["rts_td_identical"] = open(td_rts, "rb").read() == open(os.path.join(capture.DATA, "SW.RTS"), "rb").read()
    anms = {}
    for game in ("sw", "td", "wt"):
        files = game_files(game)
        for anim, name in enumerate(("SW.ANM", "SWEND.ANM", "SUMOCINM.ANM", "ZFCIN.ANM")):
            a = anm_info(files[name])
            n = a["records"]
            a["shown"] = n - 1
            a["clock_units"] = sum(hold(anim, i, n) for i in range(1, n))
            anms["%s/%s" % (game, name)] = a
    out["anm"] = anms
    return out


# ---------------------------------------------------------------- voice lengths

def pitch_scale(cents):
    """The oracle mixer's pitch: semitone and 4-cent steps, rounded down."""
    q = cents - (cents % 4)
    return 2.0 ** (q / 1200.0)


def voices():
    d = os.path.join(TMP, "voices")
    run(["sound 1 0 tick", "soundlog s", "map 1", "voiceprobe 0 625 4000"], "sw", d, "voices")
    ev = read_log(os.path.join(d, "s.sndlog"))
    table = sw_table()
    files = game_files("sw")
    rows, deltas = [], collections.Counter()
    for e in ev["probe"]:
        num = int(e[0])
        name = table[num]
        if e[1] in ("loop", "noname"):
            rows.append("%3d %-12s %s" % (num, name, e[1]))
            continue
        pitch, handle, ticks = int(e[1]), int(e[2]), e[3]
        vi = voc_info(files.get(name, b""))
        if ticks == "none" or vi is None:
            rows.append("%3d %-12s none (no sample)" % (num, name))
            continue
        rate, n = vi
        ticks = int(ticks)
        pred = math.ceil(40.0 * n / (rate * pitch_scale(pitch)))
        deltas[ticks - pred] += 1
        rows.append("%3d %-12s rate %5d samples %6d pitch %4d ticks %4d rule %4d" % (num, name, rate, n, pitch,
                                                                                      ticks, pred))
    with open(os.path.join(OUT, "voices.txt"), "w") as f:
        f.write("# id name rate samples pitch(cents) measured-ticks rule-ticks; oracle tick clock, MixRate 44100\n")
        f.write("".join(r + "\n" for r in rows))
    print("voices: measured - rule:", dict(sorted(deltas.items())))
    return dict(measured_minus_rule=dict(sorted(deltas.items())), probes=len(ev["probe"]))


def sw_table():
    """Sound id -> VOC name, read from the game reference's table (dirty side)."""
    import re
    src = open(os.path.join(capture.WORK, "ref", "sw-game", "src", "digi.h")).read()
    out = {}
    for m in re.finditer(r'^\s*DIGI_ENTRY\(\s*"([^"]*)"\s*,\s*\w+\s*,\s*(\d+)', src, re.M):
        out[int(m.group(2))] = m.group(1).upper()
    return out


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return
    os.makedirs(OUT, exist_ok=True)
    binary = subprocess.run(["podman", "unshare", "sh", "-c", "sha256sum %s/jfsw/sw" % ORACLE],
                            capture_output=True, text=True).stdout.split()[:1]
    patches = sorted(p for p in os.listdir(os.path.join(HERE, "..", "patches", "sw")) if p.endswith(".patch"))
    todo = ["data", "voices", "feedback", "girl"] if argv == ["all"] else argv
    for cmd in todo:
        fn = dict(feedback=feedback, girl=girl, voices=voices, data=data).get(cmd)
        if not fn:
            capture.die("unknown command %s" % cmd)
        res = dict(result=fn(), oracle=dict(binary_sha256=binary[0] if binary else None, patches=patches))
        with open(os.path.join(OUT, "audio-%s.json" % cmd), "w") as f:
            json.dump(res, f, indent=1, sort_keys=True)
            f.write("\n")


if __name__ == "__main__":
    main(sys.argv[1:])
