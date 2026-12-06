#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Duke Nukem 3D static sectors (docs/specs/duke-static.md; dirty side only,
enters the vault through `podman unshare`).

  static.py survey
        sectors each clause of rule D marks, and maps where it marks any (map files only)
  static.py measure [<FILE>...]
        every map (default all 41), three oracle runs each at skill 3 (`idle`,
        `sweep`, `draw`; patch 0030, docs/specs/duke-static.md 4)
        -> $B64_WORK/fixtures/duke/static/<FILE>.changes and manifest/static.json
  static.py rule [--drop <clauses>]
        rule D against the fixtures: misses (must be 0), shares
        -> static/<FILE>.rule; --drop leaves clauses out (negative control; writes nothing)
  static.py check
        re-read the fixtures against the manifest; misses again; every clause's
        negative control must miss on at least one map
  static.py verify [<FILE>...]
        measure again into scratch and compare every .changes file byte for byte
"""
import collections
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dukedata as dd  # noqa: E402

VAULT = os.environ.get("B64_ORACLE_DUKE_DIR", ".build64-dirty/notes/SpecDuke2/oracle-duke")
OUT = os.path.join(dd.FIX, "static")
MANIFEST = os.path.join(dd.FIX, "manifest", "static.json")
TMP = os.path.join(dd.WORK, "tmp", "SpecDuke2", "static-runs")
SKILL = 3
IDLE_TICKS = 3600
SWEEP_STEP = 1200
SWEEPS = 3
PIC_W, PIC_H = 320, 200

# watch masks (patch 0030, docs/specs/duke-static.md 4)
S_CZ, S_FZ, S_CHEI, S_FHEI = 0x1, 0x2, 0x4, 0x8
S_CPIC, S_FPIC, S_CSHADE, S_FSHADE, S_CPAL, S_FPAL = 0x10, 0x20, 0x40, 0x80, 0x100, 0x200
S_CSTAT, S_FSTAT, S_CPAN, S_FPAN, S_VIS, S_CSLOPE, S_FSLOPE = 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000
W_X, W_Y, W_PIC, W_OVER, W_SHADE, W_PAL, W_CSTAT, W_PAN, W_REP = 0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100
CATS = {  # category: (sector bits, wall bits)
    "geometry": (S_CZ | S_FZ | S_CHEI | S_FHEI | S_CSLOPE | S_FSLOPE, W_X | W_Y),
    "texture": (S_CPIC | S_FPIC | S_CSTAT | S_FSTAT | S_CPAN | S_FPAN, W_PIC | W_OVER | W_CSTAT | W_PAN | W_REP),
    "shade": (S_CSHADE | S_FSHADE | S_VIS, W_SHADE),
    "pal": (S_CPAL | S_FPAL, W_PAL),
}
HEIGHTS = S_CZ | S_FZ | S_CHEI | S_FHEI | S_CSLOPE | S_FSLOPE

SE = 1
TOUCHPLATE, CYCLER = 3, 7
BOLTS = (634, 635, 636, 637)
FANSPRITE, FANSHADOW = 407, 412
CLOUDYSKIES = 79
# SE types (sprite lotag) by what they change in their own sector (docs/specs/duke-static.md 2)
SE_POINTS = (0, 2, 5, 6, 11, 14, 15, 16, 26, 30)     # every point of the sector moves (and drags)
SE_POINTS_HEIGHTS = (2, 5, 16, 26)                    # ... and a height or slope too (0: only on sector lotag 30)
SE_BRIDGE = 20                                        # the two points nearest the SE; floor and ceiling panning
SE_HEIGHTS = (13, 17, 18, 19, 21, 22, 25, 29, 31, 32, 35)
SE_LIGHTS_SWAPPED = (3, 4)                            # far side of walls with cstat bit 1
SE_LIGHTS_ALL = (8, 9)                                # far side of every two-sided wall
SE_LIGHTS_OWN = (12,)
SE_PANNING = (24, 34)
SE_SHIELD = 19                                        # also SE-0 sectors of its match, far side of its 230 walls
# sector lotags (bits 14 and 15 cleared) the game operates by moving heights or points
OPERATED = (9, 16, 17, 18, 19, 20, 21, 22, 26, 29)
SWITCHES = frozenset((130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 146, 147, 148, 149, 162, 163, 164,
                      165, 166, 167, 168, 169, 170, 171, 712, 713, 860, 861, 862, 863, 864, 865, 1111, 1112, 1122,
                      1123, 1142, 1143))
BREAK_PICS = frozenset((120, 122, 124, 263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 293, 297, 299,
                        301, 305, 306, 307, 701, 703, 705, 806, 867, 1212, 1215, 1280, 1289, 1298, 3370, 4120, 4123,
                        4125, 4127, 4128, 4129, 4130, 4131, 4132, 4133, 4134, 4136, 4138, 4140, 4142, 4181))
BREAK_OVER = frozenset((560, 663, 664, 665, 230))     # mirror, force fields: the wall only
BREAK_OVER_BOTH = frozenset((407, 503, 510))          # fan, glass, stained glass: both sides
CEILING_LIGHTS = frozenset((120, 122, 124, 701, 703, 705))
CLAUSES = collections.OrderedDict((
    ("O", (True, "SE moving points")), ("B", (True, "SE bridges")), ("V", (True, "SE moving heights")),
    ("X", (True, "SE force shields")), ("S", (True, "operated sectors")), ("T", (True, "touch plates")),
    ("D", (True, "moved points")),
    ("E", (False, "SE lights")), ("C", (False, "cyclers")), ("L", (False, "electric bolts")),
    ("P", (False, "SE panning")), ("W", (False, "walls: switches, breakables, force fields")),
    ("K", (False, "breakable ceiling lights")), ("F", (False, "fan shadows")), ("R", (False, "moving clouds")),
))


def die(msg):
    sys.stderr.write("static.py: %s\n" % msg)
    sys.exit(1)


def map_list():
    """[(FILE, episode, level)] in episode order."""
    out = []
    for name, _ in dd.maps():
        f = name[:-4]
        e, l = f[1:].split("L")
        out.append((f, int(e), int(l)))
    return sorted(out, key=lambda t: (t[1], t[2]))


def fixture_path(fname, ext):
    return os.path.join(OUT, fname + ext)


# ---------------------------------------------------------------- measurement

def read_watch(path):
    out, head = [], None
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


def read_kv(path):
    d = {}
    for line in open(path):
        t = line.split()
        if len(t) >= 2:
            try:
                d[t[0]] = int(t[1])
            except ValueError:
                d[t[0]] = " ".join(t[1:])
    return d


NONE = (1, 0)  # an empty range
SWEEP_PARTS = ("match", "sector", "wall")  # triggerall's three ranges


def sweep_units(m):
    """Per range, the values that matter: match values in use, all sectors, all walls."""
    v = set()
    for sp in m.sprites:
        v.add(sp.lotag)
        v.add(sp.hitag)
    for s in m.sectors:
        v.add(s.hitag)
    for w in m.walls:
        v.add(w.lotag)
        v.add(w.hitag)
    return sorted(x for x in v if 0 <= x <= 32767), list(range(len(m.sectors))), list(range(len(m.walls)))


def sweeps(start, tmp, units):
    """Sweep jobs over triggerall's three ranges: one with everything, one per
    range; a per-range job the game ends is halved down to one unit, which is
    left out. Returns ([(ranges, outdir)], [left-out])."""
    done, skipped, k = [], [], 0
    full = ((0, 32767), (0, 32767), (0, 32767))
    queue = [full] + [tuple(full[q] if q == p else NONE for q in range(3)) for p in range(3)]
    while queue:
        item = queue.pop(0)
        d = os.path.join(tmp, "sweep%d" % k)
        k += 1
        nums = " ".join("%d %d" % r for r in item)
        lines = start + ["watch sweep"]
        for r in range(SWEEPS):
            lines += ["triggerall trig%d %s" % (r, nums), "run %d" % SWEEP_STEP]
        ok, _ = dd.run_job(lines + ["endwatch"], d, "dst-sweep", VAULT)
        if ok:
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


def measure_map(fname, ep, lev, m):
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="static-", dir=TMP)
    try:
        start = ["skill %d" % SKILL, "god 1", "map %d %d" % (ep, lev)]
        ok, _ = dd.run_job(start + ["info start", "watch idle", "run %d" % IDLE_TICKS, "endwatch"],
                           os.path.join(tmp, "idle"), "dst-idle", VAULT)
        if not ok:
            die("%s: idle run ended" % fname)
        info = read_kv(os.path.join(tmp, "idle", "start.info"))
        done, skipped = sweeps(start, tmp, sweep_units(m))
        ok, _ = dd.run_job(start + ["run 30", "drawwatch draw", "pic2d start %d %d 8" % (PIC_W, PIC_H),
                                    "enddrawwatch"], os.path.join(tmp, "draw"), "dst-draw", VAULT)
        if not ok:
            die("%s: draw run ended" % fname)
        ns, nw = len(m.sectors), len(m.walls)
        rec = dict(map=fname, episode=ep, level=lev, numsectors=ns, numwalls=nw, runs={})
        lines = ["# build64 duke-static changes: map %s.MAP sectors %d walls %d" % (fname, ns, nw)]
        for run, ext in (("idle", ".watch"), ("sweep", ".watch"), ("draw", ".dwatch")):
            dirs = [d for _, d in done] if run == "sweep" else [os.path.join(tmp, run)]
            merged = {}
            head = None
            for d in dirs:
                head, part = read_watch(os.path.join(d, run + ext))
                if int(head[4]) != ns or int(head[6]) != nw:
                    die("%s: table counts differ from the map file" % fname)
                for kind, idx, mask, first in part:
                    m0, f0 = merged.get((kind, idx), (0, first))
                    merged[(kind, idx)] = (m0 | mask, min(f0, first))
            rows = [(kind, idx, mk, first) for (kind, idx), (mk, first) in
                    sorted(merged.items(), key=lambda t: (t[0][0] != "s", t[0][1]))]
            extra = ""
            if run == "sweep":
                trig = [read_kv(os.path.join(d, "trig0.trig")) for it, d in done]
                extra = " jobs %d left-out %s" % (len(dirs), ",".join(skipped) or "none")
                rec["sweep"] = dict(jobs=[[v for r in it for v in r] for it, _ in done], left_out=skipped,
                                    matches=max([t["matches"] for t in trig] or [0]),
                                    walls=max([t["broken"] for t in trig] or [0]))
            lines.append("# run %s %s %s%s" % (run, "pictures" if run == "draw" else "ticks",
                                              1 if run == "draw" else (head[8] if head else 0), extra))
            for kind, idx, mask, first in rows:
                lines.append("%s %s %d %x %d" % (run, kind, idx, mask, first))
            rec["runs"][run] = dict(sectors=sum(1 for r in rows if r[0] == "s"),
                                    walls=sum(1 for r in rows if r[0] == "w"))
        rec["start"] = dict(sectors=info.get("numsectors"), walls=info.get("numwalls"))
        path = fixture_path(fname, ".changes")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write("\n".join(lines) + "\n")
        rec["sha256"] = dd.sha256_file(path)
        rec["bytes"] = os.path.getsize(path)
        return rec
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def cmd_measure(names):
    mp = dict(dd.maps())
    todo = [t for t in map_list() if not names or t[0] in names]
    if names and len(todo) != len(names):
        die("unknown map in %s" % names)
    man = json.load(open(MANIFEST)) if os.path.exists(MANIFEST) else dict(maps={})
    man.update(oracle=dd.vault_build_info(VAULT), skill=SKILL, god=1, idle_ticks=IDLE_TICKS,
               sweep=dict(step=SWEEP_STEP, times=SWEEPS), picture=dict(width=PIC_W, height=PIC_H, screen_size=8),
               data=dict(grp_sha256=dd.sha256_file(os.path.join(dd.DATA, "DUKE3D.GRP"))),
               layout="docs/specs/duke-static.md 4")
    for fname, ep, lev in todo:
        rec = measure_map(fname, ep, lev, mp[fname + ".MAP"])
        man["maps"][fname] = rec
        r = rec["runs"]
        print("%-6s %4d sectors: idle %3d/%4d sweep %3d/%4d draw %3d/%4d (sectors/walls changed) left out %s" % (
            fname, rec["numsectors"], r["idle"]["sectors"], r["idle"]["walls"], r["sweep"]["sectors"],
            r["sweep"]["walls"], r["draw"]["sectors"], r["draw"]["walls"], ",".join(rec["sweep"]["left_out"]) or "-"))
        sys.stdout.flush()
        os.makedirs(os.path.dirname(MANIFEST), exist_ok=True)
        with open(MANIFEST, "w") as f:
            json.dump(man, f, indent=1, sort_keys=True)
            f.write("\n")


def read_changes(fname):
    """{run: ({sector: mask}, {wall: mask})} from a map's fixture."""
    out = collections.defaultdict(lambda: ({}, {}))
    for line in open(fixture_path(fname, ".changes")):
        if line.startswith("#"):
            continue
        run, kind, idx, mask, _ = line.split()
        d = out[run][0 if kind == "s" else 1]
        d[int(idx)] = d.get(int(idx), 0) | int(mask, 16)
    return out


def find_distance_2d(x, y):
    """The engine's approximate distance (Build's FindDistance2D)."""
    x, y = abs(x), abs(y)
    if x < y:
        x, y = y, x
    t = y + (y >> 1)
    return x - (x >> 5) - (x >> 7) + (t >> 2) + (t >> 6)


def prev_walls(m):
    prev = [0] * len(m.walls)
    for w, wl in enumerate(m.walls):
        prev[wl.point2] = w
    return prev


def drag_walls(m, prev, w):
    """The walls whose point moves with wall w's first point under the engine's
    three-argument dragpoint (around the point through `nextwall`, one way, and
    the other way if the first does not close)."""
    W = m.walls
    out, t, n = {w}, w, len(W)
    while n > 0:
        nw = W[t].nextwall
        if nw < 0:
            t = w
            while n > 0:
                nw = W[prev[t]].nextwall
                if nw < 0:
                    break
                t = nw
                if t == w:
                    break
                out.add(t)
                n -= 1
            break
        t = W[nw].point2
        if t == w:
            break
        out.add(t)
        n -= 1
    return out


def rule_d(m, drop=()):
    """Rule D on a map file. Returns (marks {clause: sectors}, heights {clause: sectors});
    a dropped clause marks nothing (and its moved points drag nothing)."""
    S, W, P = m.sectors, m.walls, m.sprites
    own, prev = m.wallsect, prev_walls(m)
    ns = len(S)
    marks = collections.defaultdict(set)
    heights = collections.defaultdict(set)
    points = collections.defaultdict(set)

    def walls_of(s):
        return range(S[s].wallptr, S[s].wallptr + S[s].wallnum)

    def mark(c, s, h=False):
        marks[c].add(s)
        if h:
            heights[c].add(s)

    ses = [sp for sp in P if sp.picnum == SE and 0 <= sp.sectnum < ns]
    for sp in ses:
        s, t = sp.sectnum, sp.lotag
        if t in SE_POINTS:
            mark("O", s, t in SE_POINTS_HEIGHTS or (t == 0 and S[s].lotag == 30))
            points["O"].update(walls_of(s))
            if t == 5:  # the boss also moves the ceiling of the first neighbour with hitag 0 and lotag < 3
                for w in walls_of(s):
                    n = W[w].nextsector
                    if n >= 0 and S[n].hitag == 0 and S[n].lotag < 3:
                        mark("O", n, True)
                        break
        if t == SE_BRIDGE:
            mark("B", s)
            near = sorted(walls_of(s), key=lambda w: (find_distance_2d(sp.x - W[w].x, sp.y - W[w].y), w))
            points["B"].update(near[:2])
        if t in SE_HEIGHTS:
            mark("V", s, True)
        if t == SE_SHIELD:
            mark("X", s, True)
            for w in walls_of(s):
                if W[w].overpicnum == 230 and W[w].nextsector >= 0:
                    mark("X", W[w].nextsector)
            for sq in ses:
                if sq.lotag == 0 and sq.hitag == sp.hitag:
                    mark("X", sq.sectnum)
        if t in SE_LIGHTS_SWAPPED + SE_LIGHTS_ALL + SE_LIGHTS_OWN:
            mark("E", s)
            for w in walls_of(s):
                nw = W[w].nextwall
                if nw < 0 or t in SE_LIGHTS_OWN:
                    continue
                if (t in SE_LIGHTS_SWAPPED and W[w].cstat & 2) or (t in SE_LIGHTS_ALL and W[nw].hitag != 1):
                    mark("E", W[w].nextsector)
        if t in SE_PANNING:
            mark("P", s)
    for s, sec in enumerate(S):
        if (sec.lotag & 0x3fff) in OPERATED:
            mark("S", s, True)
        if (sec.ceilingstat & 1) and sec.ceilingpicnum == CLOUDYSKIES:
            mark("R", s)
        if sec.ceilingpicnum in CEILING_LIGHTS:
            mark("K", s)
    for sp in P:
        if not 0 <= sp.sectnum < ns:
            continue
        if sp.picnum == TOUCHPLATE:
            mark("T", sp.sectnum, True)
        elif sp.picnum == CYCLER:
            mark("C", sp.sectnum)
            for w in walls_of(sp.sectnum):  # the far side of walls with cstat bit 1, as the lights of SE 3 and 4
                if W[w].cstat & 2 and W[w].nextwall >= 0 and W[w].hitag != 1:
                    mark("C", W[w].nextsector)
        elif sp.picnum in BOLTS:
            mark("L", sp.sectnum)
        elif sp.picnum == FANSPRITE and S[sp.sectnum].floorpicnum == FANSHADOW:
            mark("F", sp.sectnum)
    for w, wl in enumerate(W):
        sw = wl.picnum in SWITCHES and wl.lotag != 0
        if sw or wl.picnum in BREAK_PICS or wl.overpicnum in BREAK_OVER or wl.overpicnum in BREAK_OVER_BOTH:
            mark("W", own[w])
            if wl.overpicnum in BREAK_OVER_BOTH and wl.nextsector >= 0:
                mark("W", wl.nextsector)
    for c, ws in points.items():
        if c in drop:
            continue
        for w in ws:
            for d in drag_walls(m, prev, w):
                mark("D", own[d])
    for c in drop:
        marks.pop(c, None)
        heights.pop(c, None)
    return marks, heights


def classes(m, drop=()):
    """(dynamic sectors, geometry-dynamic sectors, height sectors, marks)."""
    marks, heights = rule_d(m, drop)
    full, geo, hts = set(), set(), set()
    for c, (g, _) in CLAUSES.items():
        full |= marks.get(c, set())
        if g:
            geo |= marks.get(c, set())
        hts |= heights.get(c, set())
    return full, geo, hts, marks


def measured(ch, m, runs=("idle", "sweep", "draw")):
    """({sector: categories} of the sectors whose own fields or walls changed,
    the sectors whose heights changed)."""
    own = m.wallsect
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


def evaluate(drop=(), write=False, quiet=False, compare=False):
    """Rule D against the fixtures. write: (re)write the .rule files; compare:
    count .rule files that differ from the rule (tot['rule_files_differ'])."""
    tot = collections.Counter()
    per_clause = collections.defaultdict(collections.Counter)
    runs = collections.defaultdict(collections.Counter)
    rows, missing = [], 0
    mp = dict(dd.maps())
    for fname, _, _ in map_list():
        if not os.path.exists(fixture_path(fname, ".changes")):
            missing += 1
            continue
        m = mp[fname + ".MAP"]
        ch = read_changes(fname)
        cats, hts = measured(ch, m)
        full, geo, hrule, marks = classes(m, drop)
        ns = len(m.sectors)
        mgeo = {s for s, c in cats.items() if "geometry" in c}
        miss = sorted(s for s in cats if s not in full)
        gmiss = sorted(s for s in mgeo if s not in geo)
        hmiss = sorted(s for s in hts if s not in hrule)
        nmiss = len(miss) + len(gmiss) + len(hmiss)
        tot.update(maps=1, sectors=ns, rule_static=ns - len(full), never=ns - len(cats), rule_geo=ns - len(geo),
                   never_geo=ns - len(mgeo), rule_still=ns - len(hrule), never_heights=ns - len(hts), miss=nmiss)
        for run in ("idle", "sweep", "draw"):
            c1, _ = measured(ch, m, (run,))
            runs[run]["changed"] += len(c1)
            runs[run]["geometry"] += sum(1 for c in c1.values() if "geometry" in c)
            runs[run]["shade"] += sum(1 for c in c1.values() if "shade" in c)
        rows.append((fname, ns, ns - len(full), ns - len(cats), ns - len(geo), ns - len(mgeo), nmiss))
        by = collections.defaultdict(set)
        for c, ss in marks.items():
            for s in ss:
                by[s].add(c)
        for s, cs in by.items():
            for c in cs:
                pc = per_clause[c]
                pc["marked"] += 1
                pc["changed"] += s in cats
                pc["only"] += len(cs) == 1
                pc["only_never"] += len(cs) == 1 and s not in cats
        if write or compare:
            lines = ["# build64 duke-static rule D: map %s.MAP sectors %d" % (fname, ns),
                     "# sector listed geometry-still heights-still clauses"]
            for s in range(ns):
                lines.append("%d %d %d %d %s" % (s, int(s not in full), int(s not in geo), int(s not in hrule),
                                                 "".join(c for c in CLAUSES if c in by[s]) or "-"))
            text = "\n".join(lines) + "\n"
            path = fixture_path(fname, ".rule")
            if write:
                with open(path, "w") as f:
                    f.write(text)
            elif not os.path.exists(path) or open(path).read() != text:
                tot["rule_files_differ"] += 1
                print("BAD %s" % path)
        if nmiss and not quiet:
            print("MISS %s any %s geometry %s heights %s" % (
                fname, ["%d:%s" % (s, "/".join(sorted(cats[s]))) for s in miss[:8]], gmiss[:8], hmiss[:8]))
    if missing and not quiet:
        print("%d maps without a fixture" % missing)
    return tot, rows, per_clause, runs


def pct(a, b):
    return "%.1f%%" % (100.0 * a / b) if b else "-"


def cmd_rule(drop):
    tot, rows, per_clause, runs = evaluate(drop, write=not drop)
    if not drop:
        g = tot
        print("| maps | sectors | listed by rule D | never changed | geometry-still by rule D | geometry never changed "
              "| heights-still by rule D | heights never changed | misses |")
        print("|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
        print("| %d | %d | %d (%s) | %d (%s) | %d (%s) | %d (%s) | %d (%s) | %d (%s) | %d |" % (
            g["maps"], g["sectors"], g["rule_static"], pct(g["rule_static"], g["sectors"]), g["never"],
            pct(g["never"], g["sectors"]), g["rule_geo"], pct(g["rule_geo"], g["sectors"]), g["never_geo"],
            pct(g["never_geo"], g["sectors"]), g["rule_still"], pct(g["rule_still"], g["sectors"]),
            g["never_heights"], pct(g["never_heights"], g["sectors"]), g["miss"]))
        for run in ("idle", "sweep", "draw"):
            r = runs[run]
            print("run %s: %d sectors changed (%s), geometry %d (%s), shade %d (%s)" % (
                run, r["changed"], pct(r["changed"], g["sectors"]), r["geometry"], pct(r["geometry"], g["sectors"]),
                r["shade"], pct(r["shade"], g["sectors"])))
        print("| clause | sectors marked | of them changed | marked by this clause only | of those never changed |")
        print("|---|---:|---:|---:|---:|")
        for c, (_, name) in CLAUSES.items():
            pc = per_clause[c]
            print("| %s %s | %d | %d | %d | %d |" % (c, name, pc["marked"], pc["changed"], pc["only"],
                                                      pc["only_never"]))
        print("per map: file sectors listed never-changed geometry-still geometry-never-changed misses")
        for r in rows:
            print("  %-6s %4d %4d %4d %4d %4d %d" % r)
    print("total misses %d%s" % (tot["miss"], " (clauses %s dropped)" % ",".join(drop) if drop else ""))
    return tot["miss"]


def cmd_check():
    if not os.path.exists(MANIFEST):
        die("no manifest: run measure")
    man = json.load(open(MANIFEST))
    bad = 0
    for fname, rec in sorted(man["maps"].items()):
        path = fixture_path(fname, ".changes")
        if not os.path.exists(path) or dd.sha256_file(path) != rec["sha256"]:
            print("BAD %s" % path)
            bad += 1
    if len(man["maps"]) != 41:
        print("BAD manifest holds %d maps, not 41" % len(man["maps"]))
        bad += 1
    tot, _, _, _ = evaluate(quiet=True, compare=True)
    print("rule D misses: %d" % tot["miss"])
    bad += (tot["miss"] != 0) + tot["rule_files_differ"]
    for c in CLAUSES:
        t, _, _, _ = evaluate((c,), quiet=True)
        print("negative control: without clause %s (%s), %d misses" % (c, CLAUSES[c][1], t["miss"]))
    if bad:
        die("%d problems" % bad)
    print("static fixtures OK")


def cmd_verify(names):
    global OUT
    keep = OUT
    mp = dict(dd.maps())
    todo = [t for t in map_list() if not names or t[0] in names]
    os.makedirs(TMP, exist_ok=True)
    scratch = tempfile.mkdtemp(prefix="static-verify-", dir=TMP)
    bad = 0
    try:
        for fname, ep, lev in todo:
            OUT = scratch
            measure_map(fname, ep, lev, mp[fname + ".MAP"])
            a = open(fixture_path(fname, ".changes"), "rb").read()
            OUT = keep
            b = open(fixture_path(fname, ".changes"), "rb").read()
            print("%s %s" % ("same" if a == b else "DIFFERENT", fname))
            bad += a != b
    finally:
        OUT = keep
        shutil.rmtree(scratch, ignore_errors=True)
    if bad:
        die("%d maps differ" % bad)


def cmd_survey():
    sect, nmaps = collections.Counter(), collections.Counter()
    tot = collections.Counter()
    for name, m in dd.maps():
        full, geo, hts, marks = classes(m)
        ns = len(m.sectors)
        tot.update(maps=1, sectors=ns, listed=ns - len(full), geo=ns - len(geo), still=ns - len(hts))
        for c, ss in marks.items():
            if ss:
                sect[c] += len(ss)
                nmaps[c] += 1
        print("%-9s %4d sectors: listed %4d geometry-still %4d heights-still %4d" % (
            name, ns, ns - len(full), ns - len(geo), ns - len(hts)))
    print("all %d maps, %d sectors: listed %d (%.1f%%), geometry-still %d (%.1f%%), heights-still %d (%.1f%%)" % (
        tot["maps"], tot["sectors"], tot["listed"], 100.0 * tot["listed"] / tot["sectors"], tot["geo"],
        100.0 * tot["geo"] / tot["sectors"], tot["still"], 100.0 * tot["still"] / tot["sectors"]))
    print("| clause | sectors (maps) |")
    print("|---|---:|")
    for c, (_, name) in CLAUSES.items():
        print("| %s %s | %d (%d) |" % (c, name, sect[c], nmaps[c]))


def main(argv):
    if not argv:
        die(__doc__)
    if argv[0] == "survey":
        cmd_survey()
    elif argv[0] == "measure":
        cmd_measure(argv[1:])
    elif argv[0] == "rule":
        drop = tuple(argv[2].split(",")) if len(argv) > 2 and argv[1] == "--drop" else ()
        cmd_rule(drop)
    elif argv[0] == "check":
        cmd_check()
    elif argv[0] == "verify":
        cmd_verify(argv[1:])
    else:
        die(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
