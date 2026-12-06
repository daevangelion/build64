#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior static sectors (docs/specs/sw-static.md; dirty side only,
enters the vault through `podman unshare`).

  static.py measure [<game>:<FILE>...]
        every map of the three games (default all 76), three oracle runs each at
        skill 3: `idle` (3,600 ticks of zero input), `sweep` (every effect the
        map's tags can start, fired three times 1,200 ticks apart: job command
        `triggerall`, patch 0030; when the game ends itself (an error exit or a
        crash), the work is split into halves run as separate sweeps: matches,
        operated sectors and breaking apart, then each range halved, down to
        single items, which are left out and named), `draw` (pictures from every sector holding a
        view or override marker and from the start, tables compared at every
        drawrooms call) -> $B64_FIXTURES_SW/static/<game>/<FILE>.changes and
        manifest/static.json
  static.py rule [--drop <clauses>]
        rule S on the map files against the fixtures: misses (must be 0), shares
        per game -> static/<game>/<FILE>.rule; --drop leaves clauses out
        (negative control; writes nothing)
  static.py check
        re-read the fixtures against the manifest; misses again; every clause's
        negative control must miss on at least one map
  static.py verify [<game>:<FILE>...]
        measure again into scratch and compare every .changes file byte for byte
        (default: all 76)
  static.py survey
        per game: sectors each clause marks and maps where it marks any
        (from the map files only)

B64_ORACLE_SW_DIR (vault path, default ~/.build64-dirty/oracle-sw) selects the
built oracle (it must carry patch 0030).
"""
import collections
import copy
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capture  # noqa: E402
import sim  # noqa: E402
import view  # noqa: E402

ORACLE = os.environ.get("B64_ORACLE_SW_DIR", "~/.build64-dirty/oracle-sw")
capture.VAULT_RUN = ORACLE + "/run-job.sh"
OUT = os.path.join(capture.FIX, "static")
MANIFEST = os.path.join(capture.FIX, "manifest", "static.json")
SKILL = 3
IDLE_TICKS = 3600
SWEEP_STEP = 1200
SWEEPS = 3
PIC_W, PIC_H = 320, 200
ST1 = 2307

# watch masks (patch 0030, test/oracle/sw/USAGE.txt)
S_CZ, S_FZ, S_CHEI, S_FHEI = 0x1, 0x2, 0x4, 0x8
S_CPIC, S_FPIC, S_CSHADE, S_FSHADE, S_CPAL, S_FPAL = 0x10, 0x20, 0x40, 0x80, 0x100, 0x200
S_CSTAT, S_FSTAT, S_CPAN, S_FPAN, S_VIS, S_CSLOPE, S_FSLOPE = 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000
S_OTHER, S_TOPO = 0x20000, 0x40000
W_X, W_Y, W_PIC, W_OVER, W_SHADE, W_PAL, W_CSTAT, W_PAN, W_REP, W_TOPO, W_OTHER = (
    0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400)
CATS = {  # category: (sector bits, wall bits)
    "geometry": (S_CZ | S_FZ | S_CHEI | S_FHEI | S_CSLOPE | S_FSLOPE, W_X | W_Y),
    "texture": (S_CPIC | S_FPIC | S_CSTAT | S_FSTAT | S_CPAN | S_FPAN, W_PIC | W_OVER | W_CSTAT | W_PAN | W_REP),
    "shade": (S_CSHADE | S_FSHADE | S_VIS, W_SHADE),
    "pal": (S_CPAL | S_FPAL, W_PAL),
}
HEIGHTS = S_CZ | S_FZ | S_CHEI | S_FHEI | S_CSLOPE | S_FSLOPE

# marker kinds (`hitag` of a tile-2307 sprite) the rule reads
K = dict(vator=92, spike=106, rotator=143, slidor=145, wall_move=103, wall_move_cansee=104, changor=146,
         exploding=57, copy_dest=58, light=108, light_diffuse=109, floor_pan=19, ceiling_pan=21, wall_pan=23,
         level1=110, level2=111, override=136, flat_floor=99)
VIEW_KINDS = (99, 110, 111, 112, 113, 114, 115, 120, 121, 136)
LIGHT_NEIGHBOURS = 1 << 10  # marker `extra` bit 10: the light also shades the walls facing its sector
# pictures of the game's wall break table (docs/specs/sw-static.md 2, clause W)
BREAK_TILES = frozenset((
    1, 60, 82, 253, 254, 282, 283, 297, 299, 318, 486, 487, 628, 630, 633, 634, 637, 640, 641, 665, 742, 743,
    750, 2667, 2676, 2677, 2687, 2688, 2732, 2769, 2777, 2778, 2801, 2804, 2807, 2810, 3336, 3337, 3350, 3351,
    3352, 3353, 3385, 3389, 3393, 3397, 3401, 3405, 3409, 3413, 4885, 4887, 4890, 4891, 4892, 4893, 4894, 4895,
    4896, 4897, 4902, 4917, 4970, 5078, 5080, 5083, 5086, 5089))
# clause letter -> (True: it marks geometry (and anything else); False: texture,
# shade or pal only, name); clause heights are in rule_s
CLAUSES = collections.OrderedDict((
    ("O", (True, "sector objects")), ("V", (True, "vators")), ("K", (True, "spikes")), ("R", (True, "rotators")),
    ("L", (True, "slidors")), ("M", (True, "wall moves")), ("C", (True, "changors")),
    ("E", (True, "exploding floors and ceilings")), ("Y", (True, "copy destinations")), ("S", (True, "sine waves")),
    ("F", (True, "overlap-view far surfaces, flat floors")), ("D", (True, "moved points")),
    ("G", (False, "lighting")), ("P", (False, "floor and ceiling panning")), ("N", (False, "wall panning")),
    ("U", (False, "surface overrides")), ("W", (False, "breakable walls")),
))


def die(msg):
    sys.stderr.write("static.py: %s\n" % msg)
    sys.exit(1)


def map_key(game, fname):
    return "%s:%s.MAP" % (game, fname)


def fixture_path(game, fname, ext):
    return os.path.join(OUT, game, fname.replace("$", "_") + ext)


def all_maps():
    return [(g, a, f) for g, a, f in sim.heap_maps()]


# ---------------------------------------------------------------- measurement

def read_watch(path):
    out = []
    head = None
    for line in open(path):
        t = line.split()
        if not t:
            continue
        if t[0] == "#":
            head = t
            continue
        out.append((t[0], int(t[1]), int(t[2], 16), int(t[3])))
    if head is None:
        die("%s: no header" % path)
    return head, out


def pose_lines(snap):
    """Picture commands for every sector holding a view or override marker:
    the first such marker's x and y, halfway between floor and ceiling, four
    angles, three pitches; and the player's own view."""
    h, live, S, W, P = view.read_snap_tables(snap)
    seen, lines = set(), ["picplayer start %d %d" % (PIC_W, PIC_H)]
    for i, sp in enumerate(P):
        if i >= h["pool"] or sp["statnum"] >= 1024 or sp["picnum"] != ST1 or sp["hitag"] not in VIEW_KINDS:
            continue
        s = sp["sectnum"]
        if s in seen:
            continue
        seen.add(s)
        z = (S[s]["ceilingz"] + S[s]["floorz"]) // 2
        for ang in (0, 512, 1024, 1536):
            for horiz in (-99, 100, 299):
                lines.append("pic m%d-%d-%d-%d %d %d %d %d %d %d %d %d" % (i, ang, horiz + 100, s, PIC_W, PIC_H,
                                                                         sp["x"], sp["y"], z, ang, horiz, s))
    return lines


def sweep_units(snap):
    """The values `triggerall` acts on at map start: match values (tags > 0 of
    live sprites, sector and wall hitags), every sector, the breakable walls."""
    h, live, S, W, P = view.read_snap_tables(snap)
    v = {sp[k] for i, sp in enumerate(P) if i < h["pool"] and sp["statnum"] < 1024 for k in ("lotag", "hitag")}
    v |= {s["hitag"] for s in S} | {w["hitag"] for w in W}
    return (sorted(x for x in v if x > 0), list(range(len(S))), [i for i, w in enumerate(W) if w["lotag"] == 307])


def run_job_soft(lines, game, outdir, name):
    """capture.run_job, but a job the game ended itself (ABORTED.txt: an error
    exit; or a crash: no FAILED.txt, nonzero status) returns False."""
    os.makedirs(outdir, exist_ok=True)
    job = os.path.join(outdir, "job.txt")
    with open(job, "w") as f:
        f.write("out %s\n" % outdir)
        f.write("".join(l + "\n" for l in lines))
    full = ["podman", "unshare", "env", "B64_SW_GAME=%s" % game, "B64_WORK=%s" % capture.WORK, "sh", "-c",
            "sh %s %s %s-%d" % (capture.VAULT_RUN, job, name, os.getpid())]
    r = subprocess.run(full, capture_output=True, text=True)
    if os.path.exists(os.path.join(outdir, "FAILED.txt")):
        die("job %s failed:\n%s%s" % (name, r.stdout, r.stderr))
    return not r.returncode and not os.path.exists(os.path.join(outdir, "ABORTED.txt"))


NONE = (1, 0)  # an empty range


SWEEP_PARTS = ("match", "sector", "wall")  # triggerall's three ranges: fired matches, operated sectors, broken walls


def sweeps(game, start, tmp, units):
    """Sweep jobs over the three ranges of `triggerall`: one with everything,
    and one per range (effects fired together can block or undo each other).
    A per-range job the game ends is split into halves (by the `units` it
    holds), down to one unit, which is left out; a failed combined job is only
    noted. `units`: per range, the sorted values that matter (match values in
    use, all sectors, breakable walls). Returns ([(ranges, outdir)], [left-out])."""
    done, skipped, k = [], [], 0
    full = ((1, 32767), (0, 32767), (0, 32767))
    queue = [full] + [tuple(full[q] if q == p else NONE for q in range(3)) for p in range(3)]
    while queue:
        item = queue.pop(0)
        d = os.path.join(tmp, "sweep%d" % k)
        k += 1
        nums = " ".join("%d %d" % r for r in item)
        lines = start + ["watch sweep"]
        for r in range(SWEEPS):
            lines += ["triggerall trig%d %s" % (r, nums), "run %d" % SWEEP_STEP]
        if run_job_soft(lines + ["endwatch"], game, d, "sst-sweep"):
            done.append((item, d))
            continue
        if item == full:
            skipped.append("combined")
            continue
        inside = [[v for v in units[p] if lo <= v <= hi] for p, (lo, hi) in enumerate(item)]
        busy = [p for p in range(3) if inside[p]]
        if len(busy) > 1:
            for p in busy:
                queue.append(tuple(item[q] if q == p else NONE for q in range(3)))
        elif busy and len(inside[busy[0]]) > 1:
            p, vals = busy[0], inside[busy[0]]
            mid = vals[len(vals) // 2]
            for r in ((item[p][0], mid - 1), (mid, item[p][1])):
                queue.append(tuple(r if q == p else NONE for q in range(3)))
        elif busy:
            skipped.append("%s-%d" % (SWEEP_PARTS[busy[0]], inside[busy[0]][0]))
        else:
            skipped.append("ranges-" + "-".join("%d-%d" % r for r in item))
    return done, skipped


def measure_map(game, arg, fname):
    os.makedirs(capture.TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="static-", dir=capture.TMP)
    try:
        start = ["skill %d" % SKILL, "map %s" % arg]
        capture.run_job(start + ["info start", "watch idle", "run %d" % IDLE_TICKS, "endwatch"],
                        game, os.path.join(tmp, "idle"), "sst-idle")
        capture.run_job(start + ["snapshot t0"], game, os.path.join(tmp, "snap"), "sst-snap")
        info = capture.read_info(os.path.join(tmp, "idle", "start.info"))
        done, skipped = sweeps(game, start, tmp, sweep_units(os.path.join(tmp, "snap", "t0.snap")))
        poses = pose_lines(os.path.join(tmp, "snap", "t0.snap"))
        capture.run_job(start + ["drawwatch draw"] + poses + ["enddrawwatch"], game, os.path.join(tmp, "draw"),
                        "sst-draw")
        rec = dict(game=game, map=fname, arg=arg, numsectors=info["numsectors"], numwalls=info["numwalls"],
                   pictures=len(poses), runs={})
        lines = ["# build64 sw-static changes: game %s map %s.MAP sectors %d walls %d" %
                 (game, fname, info["numsectors"], info["numwalls"])]
        for run, ext in (("idle", ".watch"), ("sweep", ".watch"), ("draw", ".dwatch")):
            dirs = [d for _, d in done] if run == "sweep" else [os.path.join(tmp, run)]
            merged = {}
            for d in dirs:
                head, part = read_watch(os.path.join(d, run + ext))
                if int(head[4]) != info["numsectors"] or int(head[6]) != info["numwalls"]:
                    die("%s %s: table counts differ" % (game, fname))
                for kind, idx, mask, first in part:
                    m0, f0 = merged.get((kind, idx), (0, first))
                    merged[(kind, idx)] = (m0 | mask, min(f0, first))
            rows = [(kind, idx, mk, first) for (kind, idx), (mk, first) in
                    sorted(merged.items(), key=lambda t: (t[0][0] != "s", t[0][1]))]
            extra = ""
            if run == "sweep":
                trig = [capture.read_info(os.path.join(d, "trig0.trig")) for it, d in done if any(
                    r != (1, 32767) and r != (0, 32767) for r in it)]
                extra = " jobs %d matches %d broken %d left-out %s" % (
                    len(dirs), sum(t["matches"] for t in trig), sum(t["broken"] for t in trig),
                    ",".join(skipped) or "none")
                rec["sweep"] = dict(jobs=[[v for r in it for v in r] for it, _ in done], left_out=skipped,
                                    matches=sum(t["matches"] for t in trig), broken=sum(t["broken"] for t in trig))
            lines.append("# run %s %s %s%s" % (run, "pictures" if run == "draw" else "ticks",
                                              len(poses) if run == "draw" else head[8], extra))
            for kind, idx, mask, first in rows:
                lines.append("%s %s %d %x %d" % (run, kind, idx, mask, first))
            rec["runs"][run] = dict(sectors=sum(1 for r in rows if r[0] == "s"),
                                    walls=sum(1 for r in rows if r[0] == "w"))
        path = fixture_path(game, fname, ".changes")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write("\n".join(lines) + "\n")
        rec["sha256"] = capture.sha256_file(path)
        rec["bytes"] = os.path.getsize(path)
        return rec
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def oracle_info():
    txt = capture.vault("cat %s/BUILD.txt 2>/dev/null; echo binary $(sha256sum < %s/jfsw/sw)" % (ORACLE, ORACLE))
    return [l for l in txt.splitlines() if l.strip()]


def cmd_measure(names):
    maps = all_maps()
    if names:
        maps = [m for m in maps if map_key(m[0], m[2]) in names]
        if len(maps) != len(names):
            die("unknown map in %s" % names)
    man = json.load(open(MANIFEST)) if os.path.exists(MANIFEST) else dict(maps={})
    man.update(oracle=oracle_info(), skill=SKILL, idle_ticks=IDLE_TICKS, sweep=dict(step=SWEEP_STEP, times=SWEEPS),
               pictures=dict(width=PIC_W, height=PIC_H), layout="docs/specs/sw-static.md 4")
    for game, arg, fname in maps:
        rec = measure_map(game, arg, fname)
        man["maps"][map_key(game, fname)] = rec
        print("%s %-9s %4d sectors: idle %3d/%4d sweep %3d/%4d draw %3d/%4d (sectors/walls changed), %d pictures" % (
            game, fname, rec["numsectors"], rec["runs"]["idle"]["sectors"], rec["runs"]["idle"]["walls"],
            rec["runs"]["sweep"]["sectors"], rec["runs"]["sweep"]["walls"], rec["runs"]["draw"]["sectors"],
            rec["runs"]["draw"]["walls"], rec["pictures"]))
        sys.stdout.flush()
        os.makedirs(os.path.dirname(MANIFEST), exist_ok=True)
        with open(MANIFEST, "w") as f:
            json.dump(man, f, indent=1, sort_keys=True)
            f.write("\n")


def read_changes(game, fname):
    """{run: ({sector: mask}, {wall: mask})} from a map's fixture."""
    out = collections.defaultdict(lambda: ({}, {}))
    for line in open(fixture_path(game, fname, ".changes")):
        if line.startswith("#"):
            continue
        run, kind, idx, mask, _ = line.split()
        d = out[run][0 if kind == "s" else 1]
        d[int(idx)] = d.get(int(idx), 0) | int(mask, 16)
    return out


# ---------------------------------------------------------------- the rule

def wall_sector(m):
    own = [0] * len(m["W"])
    for s, sec in enumerate(m["S"]):
        for w in range(sec["wallptr"], sec["wallptr"] + sec["wallnum"]):
            own[w] = s
    return own


def prev_walls(m):
    prev = [0] * len(m["W"])
    for w, wl in enumerate(m["W"]):
        prev[wl["point2"]] = w
    return prev


def drag_walls(m, prev, w):
    """The walls whose point moves with wall w's first point: the walls the
    engine's dragpoint moves (around the point through `nextwall`, one way, and
    the other way if the first does not close)."""
    W = m["W"]
    out, t, n = {w}, w, len(W)
    while n > 0:
        nw = W[t]["nextwall"]
        if nw < 0:
            t = w
            while n > 0:
                nw = W[prev[t]]["nextwall"]
                if nw < 0:
                    break
                t = nw
                if t == w:
                    break
                out.add(t)
                n -= 1
            break
        t = W[nw]["point2"]
        if t == w:
            break
        out.add(t)
        n -= 1
    return out


def ray_sectors(m, x, y, ang, sect):
    """Sectors a level ray from (x, y) at Build angle `ang` crosses, through
    two-sided walls, up to the first one-sided wall (clause N)."""
    S, W = m["S"], m["W"]
    dx, dy = math.cos(ang * math.pi / 1024), math.sin(ang * math.pi / 1024)
    out, s, best_t = [sect], sect, 0.0
    for _ in range(len(S)):
        hit, ht = -1, None
        for w in range(S[s]["wallptr"], S[s]["wallptr"] + S[s]["wallnum"]):
            a, b = W[w], W[W[w]["point2"]]
            ex, ey = b["x"] - a["x"], b["y"] - a["y"]
            den = dx * ey - dy * ex
            if abs(den) < 1e-9:
                continue
            t = ((a["x"] - x) * ey - (a["y"] - y) * ex) / den
            u = ((a["x"] - x) * dy - (a["y"] - y) * dx) / den
            if t > best_t + 1e-6 and -1e-9 <= u <= 1 + 1e-9 and (ht is None or t < ht):
                hit, ht = w, t
        if hit < 0 or W[hit]["nextsector"] < 0:
            break
        s, best_t = W[hit]["nextsector"], ht
        if s in out:
            break
        out.append(s)
    return out


def rule_s(m, drop=()):
    """Rule S on a shifted map file m. Returns (marks {clause: sectors},
    heights {clause: sectors}); a dropped clause marks nothing (and its moved
    points drag nothing)."""
    S, W, P = m["S"], m["W"], m["P"]
    own, prev = wall_sector(m), prev_walls(m)
    ns = len(S)
    marks = collections.defaultdict(set)
    heights = collections.defaultdict(set)
    points = collections.defaultdict(set)  # clause -> walls whose first point may move

    def walls_of(s):
        return range(S[s]["wallptr"], S[s]["wallptr"] + S[s]["wallnum"])

    def neighbours(s):
        return {W[w]["nextsector"] for w in walls_of(s) if W[w]["nextsector"] >= 0}

    def mark(c, s, h=False):
        marks[c].add(s)
        if h:
            heights[c].add(s)

    bykind = collections.defaultdict(list)
    for sp in P:
        if sp["picnum"] == ST1 and 0 <= sp["sectnum"] < ns:
            bykind[sp["hitag"]].append(sp)

    # O sector objects: every sector all of whose points lie strictly inside the
    # box of a bound marker 500 + 5k and a bound marker 501 + 5k (k = 0..19; every
    # pairing when a kind occurs more than once)
    for k in range(20):
        for lo in bykind.get(500 + 5 * k, ()):
            for hi in bykind.get(501 + 5 * k, ()):
                x0, y0, x1, y1 = lo["x"], lo["y"], hi["x"], hi["y"]
                for s in range(ns):
                    if all(x0 < W[w]["x"] < x1 and y0 < W[w]["y"] < y1 for w in walls_of(s)):
                        mark("O", s, True)
                        points["O"].update(walls_of(s))
    for c, kind in (("V", K["vator"]), ("K", K["spike"]), ("C", K["changor"]), ("E", K["exploding"])):
        for sp in bykind.get(kind, ()):
            mark(c, sp["sectnum"], True)
    # R rotators: every point of the sector
    for sp in bykind.get(K["rotator"], ()):
        mark("R", sp["sectnum"])
        points["R"].update(walls_of(sp["sectnum"]))
    # L slidors: the sector's walls with lotag 220-223; a one-sided one moves its own
    # points and the wall stored before it (index - 1, which may belong to another
    # sector); a two-sided one moves its two points with everything joined there
    for sp in bykind.get(K["slidor"], ()):
        mark("L", sp["sectnum"])
        for w in walls_of(sp["sectnum"]):
            if 220 <= W[w]["lotag"] <= 223:
                if W[w]["nextwall"] < 0:
                    if w > 0:
                        mark("L", own[w - 1])
                else:
                    points["L"].update((w, W[w]["point2"]))
    # M wall moves: every wall whose first point is the marker's point
    for kind in (K["wall_move"], K["wall_move_cansee"]):
        for sp in bykind.get(kind, ()):
            for w, wl in enumerate(W):
                if wl["x"] == sp["x"] and wl["y"] == sp["y"]:
                    mark("M", own[w])
    # Y copy destinations: the sector, and the sectors across the two-sided walls
    # of its first loop (from `wallptr` along `point2`; texture only)
    for sp in bykind.get(K["copy_dest"], ()):
        s = sp["sectnum"]
        mark("Y", s, True)
        w = S[s]["wallptr"]
        for _ in range(S[s]["wallnum"]):
            if W[w]["nextsector"] >= 0:
                mark("Y", W[w]["nextsector"])
            w = W[w]["point2"]
            if w == S[s]["wallptr"]:
                break
    # S sine waves: sector lotag 400-459 (floors, ceilings); wall lotag 300 or 301 and
    # the walls after it (point2) up to the one with that lotag + 2: their points
    for s, sec in enumerate(S):
        if 400 <= sec["lotag"] < 460:
            mark("S", s, True)
    for w, wl in enumerate(W):
        if wl["lotag"] in (300, 301):
            mark("S", own[w])
            t = w
            for _ in range(S[own[w]]["wallnum"]):
                if W[t]["lotag"] == wl["lotag"] + 2:
                    break
                points["S"].add(t)
                t = W[t]["point2"]
    # F overlap-view far surfaces (kinds 110, 111) and floors drawn flat (99)
    for kind in (K["level1"], K["level2"], K["flat_floor"]):
        for sp in bykind.get(kind, ()):
            mark("F", sp["sectnum"], True)
    # D moved points: every sector owning a wall the moved points drag
    for c, ws in points.items():
        if c in drop:
            continue
        for w in ws:
            for d in drag_walls(m, prev, w):
                mark("D", own[d])
    # G lighting: the sector; with `extra` bit 10 also the sectors across its two-sided walls
    for kind in (K["light"], K["light_diffuse"]):
        for sp in bykind.get(kind, ()):
            mark("G", sp["sectnum"])
            if sp["extra"] & LIGHT_NEIGHBOURS:
                for n in neighbours(sp["sectnum"]):
                    mark("G", n)
    # P floor and ceiling panning; N wall panning: the sectors of the marker's ray
    for kind in (K["floor_pan"], K["ceiling_pan"]):
        for sp in bykind.get(kind, ()):
            mark("P", sp["sectnum"])
    for sp in bykind.get(K["wall_pan"], ()):
        for s in ray_sectors(m, sp["x"], sp["y"], sp["ang"], sp["sectnum"]):
            mark("N", s)
    # U surface overrides
    for sp in bykind.get(K["override"], ()):
        mark("U", sp["sectnum"])
    # W breakable walls: lotag 307, a break-table picture, or a masked break-table
    # over-picture: the wall's sector; the sector across it too when the over-picture
    # breaks or the wall has a hitag (both sides lose their flags)
    for w, wl in enumerate(W):
        masked = wl["cstat"] & 16 and wl["overpicnum"] in BREAK_TILES
        if wl["lotag"] == 307 or wl["picnum"] in BREAK_TILES or masked:
            mark("W", own[w])
            if wl["nextsector"] >= 0 and (masked or wl["hitag"] > 0):
                mark("W", wl["nextsector"])
    for c in drop:
        marks.pop(c, None)
        heights.pop(c, None)
    return marks, heights


def classes(m, drop=()):
    """(dynamic sectors, geometry-dynamic sectors, height sectors, marks)."""
    marks, heights = rule_s(m, drop)
    full, geo, hts = set(), set(), set()
    for c, (g, _) in CLAUSES.items():
        full |= marks.get(c, set())
        if g:
            geo |= marks.get(c, set())
        hts |= heights.get(c, set())
    return full, geo, hts, marks


def measured(ch, m, runs=("idle", "sweep", "draw")):
    """{sector: categories} of the sectors whose own fields or walls changed,
    and the sectors whose heights changed."""
    own = wall_sector(m)
    cats, hts = collections.defaultdict(set), set()
    for run in runs:
        smask, wmask = ch[run]
        for s, mk in smask.items():
            for c, (sb, _) in CATS.items():
                if mk & sb:
                    cats[s].add(c)
            if mk & HEIGHTS:
                hts.add(s)
        for w, mk in wmask.items():
            for c, (_, wb) in CATS.items():
                if mk & wb:
                    cats[own[w]].add(c)
    return cats, hts


_maps = None


def shifted_maps():
    global _maps
    if _maps is None:
        allm = view.maps()
        _maps = collections.OrderedDict()
        for game, arg, fname in all_maps():
            m = copy.deepcopy(allm[map_key(game, fname)])
            view.combine(m)
            _maps[(game, fname)] = m
    return _maps


def evaluate(drop=(), write=False, quiet=False, compare=False):
    """Rule S against the fixtures. write: (re)write the .rule files; compare:
    count .rule files that differ from the rule (returned in per_game["all"])."""
    per_game = collections.defaultdict(collections.Counter)
    per_clause = collections.defaultdict(collections.Counter)
    rows, total_miss, missing = [], 0, 0
    for (game, fname), m in shifted_maps().items():
        if not os.path.exists(fixture_path(game, fname, ".changes")):
            missing += 1
            continue
        ch = read_changes(game, fname)
        cats, hts = measured(ch, m)
        sim_cats = measured(ch, m, ("idle", "sweep"))[0]
        full, geo, hrule, marks = classes(m, drop)
        ns = len(m["S"])
        mgeo = {s for s, c in cats.items() if "geometry" in c}
        miss = sorted(s for s in cats if s not in full)
        gmiss = sorted(s for s in mgeo if s not in geo)
        hmiss = sorted(s for s in hts if s not in hrule)
        nmiss = len(miss) + len(gmiss) + len(hmiss)
        total_miss += nmiss
        g = per_game[game]
        g.update(maps=1, sectors=ns, rule_static=ns - len(full), never=ns - len(cats), rule_geo=ns - len(geo),
                 never_geo=ns - len(mgeo), rule_still=ns - len(hrule), never_heights=ns - len(hts), miss=nmiss)
        rows.append((game, fname, ns, ns - len(full), ns - len(cats), ns - len(geo), ns - len(mgeo), nmiss))
        by = collections.defaultdict(set)
        for c, ss in marks.items():
            for s in ss:
                by[s].add(c)
        kinds = collections.defaultdict(set)
        for sp in m["P"]:
            if sp["picnum"] == ST1:
                kinds[sp["sectnum"]].add(sp["hitag"])
        for s, cs in by.items():
            for c in cs:
                pc = per_clause[c]
                pc["marked"] += 1
                pc["changed"] += s in cats
                pc["only"] += len(cs) == 1
                pc["only_never"] += len(cs) == 1 and s not in cats
            # listed if the overlap pass drew its far surfaces without lists (spec 2.1)
            if cs == {"F"} and K["flat_floor"] not in kinds[s] and not sim_cats.get(s):
                per_game[game]["far_only"] += 1
        if write or compare:
            lines = ["# build64 sw-static rule S: game %s map %s.MAP sectors %d" % (game, fname, ns),
                     "# sector listed geometry-still heights-still clauses"]
            for s in range(ns):
                lines.append("%d %d %d %d %s" % (s, int(s not in full), int(s not in geo), int(s not in hrule),
                                                 "".join(c for c in CLAUSES if c in by[s]) or "-"))
            text = "\n".join(lines) + "\n"
            path = fixture_path(game, fname, ".rule")
            if write:
                with open(path, "w") as f:
                    f.write(text)
            elif not os.path.exists(path) or open(path).read() != text:
                per_game["all"]["rule_files_differ"] += 1
                print("BAD %s" % path)
        if nmiss and not quiet:
            print("MISS %s:%s any %s geometry %s heights %s" % (
                game, fname, ["%d:%s" % (s, "/".join(sorted(cats[s]))) for s in miss[:8]], gmiss[:8], hmiss[:8]))
    if missing and not quiet:
        print("%d maps without a fixture" % missing)
    return per_game, rows, total_miss, per_clause


def pct(a, b):
    return "%.1f%%" % (100.0 * a / b) if b else "-"


def cmd_rule(drop):
    per_game, rows, total, per_clause = evaluate(drop, write=not drop)
    if not drop:
        print("| game | maps | sectors | listed by rule S | never changed | geometry-still by rule S "
              "| geometry never changed | heights-still by rule S | heights never changed | misses |")
        print("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
        tot = collections.Counter()
        for game in ("sw", "td", "wt", "all"):
            g = tot if game == "all" else per_game[game]
            if game != "all":
                tot.update(g)
            print("| %s | %d | %d | %d (%s) | %d (%s) | %d (%s) | %d (%s) | %d (%s) | %d (%s) | %d |" % (
                game, g["maps"], g["sectors"],
                g["rule_static"], pct(g["rule_static"], g["sectors"]), g["never"], pct(g["never"], g["sectors"]),
                g["rule_geo"], pct(g["rule_geo"], g["sectors"]), g["never_geo"], pct(g["never_geo"], g["sectors"]),
                g["rule_still"], pct(g["rule_still"], g["sectors"]), g["never_heights"],
                pct(g["never_heights"], g["sectors"]), g["miss"]))
        print("overlap far surfaces drawn without lists in the overlap pass would add %d listed sectors" %
              tot["far_only"])
        print("| clause | sectors marked | of them changed | marked by this clause only | of those never changed |")
        print("|---|---:|---:|---:|---:|")
        for c, (_, name) in CLAUSES.items():
            pc = per_clause[c]
            print("| %s %s | %d | %d | %d | %d |" % (c, name, pc["marked"], pc["changed"], pc["only"],
                                                      pc["only_never"]))
        print("per map: game file sectors listed never-changed geometry-still geometry-never-changed misses")
        for r in rows:
            print("  %s %-9s %4d %4d %4d %4d %4d %d" % r)
    print("total misses %d%s" % (total, " (clauses %s dropped)" % ",".join(drop) if drop else ""))
    return total


def cmd_check():
    if not os.path.exists(MANIFEST):
        die("no manifest: run measure")
    man = json.load(open(MANIFEST))
    bad = 0
    for key, rec in sorted(man["maps"].items()):
        game, fname = key.split(":")[0], key.split(":")[1][:-4]
        path = fixture_path(game, fname, ".changes")
        if not os.path.exists(path) or capture.sha256_file(path) != rec["sha256"]:
            print("BAD %s" % path)
            bad += 1
    if len(man["maps"]) != 76:
        print("BAD manifest holds %d maps, not 76" % len(man["maps"]))
        bad += 1
    per_game, _, total, _ = evaluate(quiet=True, compare=True)
    print("rule S misses: %d" % total)
    bad += (total != 0) + per_game["all"]["rule_files_differ"]
    for c in CLAUSES:
        _, _, t, _ = evaluate((c,), quiet=True)
        print("negative control: without clause %s (%s), %d misses" % (c, CLAUSES[c][1], t))
        bad += t == 0
    if bad:
        die("%d problems" % bad)
    print("static fixtures OK")


def cmd_survey():
    sect = collections.defaultdict(collections.Counter)
    nmaps = collections.defaultdict(collections.Counter)
    for (game, fname), m in shifted_maps().items():
        marks, _ = rule_s(m)
        for c, ss in marks.items():
            if ss:
                sect[game][c] += len(ss)
                nmaps[game][c] += 1
    print("| clause | " + " | ".join("%s sectors (maps)" % g for g in ("sw", "td", "wt")) + " |")
    print("|---|---:|---:|---:|")
    for c, (_, name) in CLAUSES.items():
        print("| %s %s | %s |" % (c, name, " | ".join("%d (%d)" % (sect[g][c], nmaps[g][c])
                                                     for g in ("sw", "td", "wt"))))


def cmd_verify(names):
    global OUT
    keep = OUT
    maps = [m for m in all_maps() if not names or map_key(m[0], m[2]) in names]
    scratch = tempfile.mkdtemp(prefix="static-verify-", dir=capture.TMP)
    bad = 0
    try:
        OUT = scratch
        for game, arg, fname in maps:
            measure_map(game, arg, fname)
            a = open(fixture_path(game, fname, ".changes"), "rb").read()
            OUT = keep
            b = open(fixture_path(game, fname, ".changes"), "rb").read()
            OUT = scratch
            print("%s %s %s" % ("same" if a == b else "DIFFERENT", game, fname))
            bad += a != b
    finally:
        OUT = keep
        shutil.rmtree(scratch, ignore_errors=True)
    if bad:
        die("%d maps differ" % bad)


def main(argv):
    if not argv:
        die(__doc__)
    if argv[0] == "measure":
        cmd_measure(argv[1:])
    elif argv[0] == "rule":
        drop = tuple(argv[2].split(",")) if len(argv) > 2 and argv[1] == "--drop" else ()
        cmd_rule(drop)
    elif argv[0] == "check":
        cmd_check()
    elif argv[0] == "survey":
        cmd_survey()
    elif argv[0] == "verify":
        cmd_verify(argv[1:])
    else:
        die(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
