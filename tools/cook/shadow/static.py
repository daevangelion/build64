# SPDX-License-Identifier: MIT
"""Shadow Warrior's static sectors, rule S (docs/specs/sw-static.md 2), on
the cooked map (shadow/maps.py: after the sector-group shift of
sw-cook.md 2), from its sector, wall and sprite fields alone.

    python3 -m tools.cook.shadow.static check [--data DIR] [--fixtures DIR]
        [--drop CLAUSE]

`check` runs the rule on every map file the fixtures name
($B64_WORK/fixtures/sw/static/<game>/<FILE>.rule, `$` written `_`) and
compares the three bits of every sector and its clause letters with the
fixture's; --drop leaves one clause out (a negative control: it must
mismatch). The cook lists a sector by its listed bit, in rule B's two-bit
format (sw-data.md 8): bit 0 may be baked = listed, bit 1 heights never
move = heights-still (`rule_bits`)."""
import argparse
import math
import os
import pathlib
import sys
from fractions import Fraction

from .. import WORK
from . import maps as swmaps
from .source import DATA, Data

FIXTURES = WORK / "fixtures/sw/static"
GAMES = ("sw", "td", "wt")
CLAUSES = "OVKRLMCEYSFDGPNUW"
GEOMETRY = set("OVKRLMCEYSFD")      # group G: the outline or heights may change
BREAK = {1, 60, 82, 253, 254, 282, 283, 297, 299, 318, 486, 487, 628, 630, 633, 634, 637, 640, 641, 665, 742, 743,
         750, 2667, 2676, 2677, 2687, 2688, 2732, 2769, 2777, 2778, 2801, 2804, 2807, 2810, 3336, 3337, 3350, 3351,
         3352, 3353, 3385, 3389, 3393, 3397, 3401, 3405, 3409, 3413, 4885, 4887, 4890, 4891, 4892, 4893, 4894, 4895,
         4896, 4897, 4902, 4917, 4970, 5078, 5080, 5083, 5086, 5089}
WALL_MASKED = 0x10          # wall cstat bit 4
LIGHT_FAR = 1024            # light marker `extra` bit 10: also the far side of its two-sided walls
ANGLES = 2048


class Rule:
    """Per sector: the clause letters that mark it, and which marks reach
    its heights (H)."""

    def __init__(self, ns):
        self.clauses = [set() for _ in range(ns)]
        self.heights = [set() for _ in range(ns)]

    def mark(self, clause, sect, heights=False):
        if 0 <= sect < len(self.clauses):
            self.clauses[sect].add(clause)
            if heights:
                self.heights[sect].add(clause)

    def rows(self, drop=""):
        """[(listed, geometry-still, heights-still, clauses)] per sector, as
        if the clauses of `drop` were not in the rule."""
        out = []
        for c, h in zip(self.clauses, self.heights):
            c, h = c - set(drop), h - set(drop)
            out.append((not c, not c & GEOMETRY, not h, "".join(k for k in CLAUSES if k in c) or "-"))
        return out


def _owner(sectors, nw):
    owner = [-1] * nw
    for i, s in enumerate(sectors):
        for w in range(s.wallptr, s.wallptr + s.wallnum):
            if 0 <= w < nw:
                owner[w] = i
    return owner


def _prev(walls, sectors, owner, w):
    """lastwall (build-world.md): the wall whose point2 is w, else w."""
    s = sectors[owner[w]]
    if w > s.wallptr and walls[w - 1].point2 == w:
        return w - 1
    for v in range(s.wallptr, s.wallptr + s.wallnum):
        if walls[v].point2 == w:
            return v
    return w


def dragged(walls, sectors, owner, w):
    """The walls dragpoint moves with wall w's point (build-collision.md 10)."""
    moved, steps = [w], 0
    seen = {w}
    v = w
    while steps < 16384:
        n = walls[v].nextwall
        if n < 0:
            break
        v = walls[n].point2
        steps += 1
        if v in seen:
            break
        seen.add(v)
        moved.append(v)
    v = w
    while steps < 16384:
        p = _prev(walls, sectors, owner, v)
        n = walls[p].nextwall
        if n < 0:
            break
        v = n
        steps += 1
        if v in seen:
            break
        seen.add(v)
        moved.append(v)
    return moved


def _sin(a):
    return round(16384 * math.sin(2 * math.pi * (a & (ANGLES - 1)) / ANGLES))


def ray_sectors(sectors, walls, x, y, ang, sect):
    """The sectors a level ray from (x, y) along `ang` enters from `sect`
    through two-sided walls, up to the first one-sided wall. In each sector
    the ray leaves by the wall it meets first strictly beyond where it
    entered (a marker standing on a wall enters the far sector at once and
    looks on from there), a wall's two end points included, the lower wall
    index on a tie: so the fixtures of sw-static.md 4 have it."""
    vx, vy = _sin(ang + 512), _sin(ang)
    out, t0 = [], Fraction(0)
    seen = set()
    while 0 <= sect < len(sectors) and sect not in seen:
        seen.add(sect)
        out.append(sect)
        best = None
        s = sectors[sect]
        for w in range(s.wallptr, s.wallptr + s.wallnum):
            a, b = walls[w], walls[walls[w].point2]
            bot = vx * (a.y - b.y) - vy * (a.x - b.x)
            if bot == 0:
                continue
            topt = (a.x - x) * (a.y - b.y) - (a.y - y) * (a.x - b.x)
            topu = vx * (a.y - y) - vy * (a.x - x)
            if bot > 0 and (topt < 0 or topu < 0 or topu > bot):
                continue
            if bot < 0 and (topt > 0 or topu > 0 or topu < bot):
                continue
            t = Fraction(topt, bot)
            if t <= t0:
                continue
            if best is None or t < best[0]:
                best = (t, w)
        if best is None:
            break
        t0, w = best
        n = walls[w].nextsector
        if n < 0:
            break
        sect = n
    return out


def rule_s(sectors, walls, sprites):
    """The Rule of the cooked map's tables (shadow/maps.Cooked)."""
    ns, nw = len(sectors), len(walls)
    owner = _owner(sectors, nw)
    r = Rule(ns)
    points = set()          # walls whose first point O, R, L or S names (clause D)
    markers = [p for p in sprites if p.picnum == swmaps.MARKER]
    by_kind = {}
    for p in markers:
        by_kind.setdefault(p.hitag, []).append(p)

    def kind(*ks):
        return [p for k in ks for p in by_kind.get(k, ())]

    def span(s):
        return range(sectors[s].wallptr, sectors[s].wallptr + sectors[s].wallnum)

    def across(s, clause, heights=False):
        for w in span(s):
            r.mark(clause, walls[w].nextsector, heights)

    # O: sector objects, the sectors inside every pairing of bound markers.
    for k in range(20):
        for a in kind(500 + 5 * k):
            for b in kind(501 + 5 * k):
                for s in range(ns):
                    if all(a.x < walls[w].x < b.x and a.y < walls[w].y < b.y for w in span(s)):
                        r.mark("O", s, True)
                        points.update(span(s))
    for clause, ks in (("V", (92,)), ("K", (106,)), ("C", (146,)), ("E", (57,)), ("F", (110, 111, 99))):
        for p in kind(*ks):
            r.mark(clause, p.sectnum, True)
    for p in kind(143):
        r.mark("R", p.sectnum)
        if 0 <= p.sectnum < ns:
            points.update(span(p.sectnum))
    for p in kind(145):
        r.mark("L", p.sectnum)
        if not 0 <= p.sectnum < ns:
            continue
        for w in span(p.sectnum):
            if not 220 <= walls[w].lotag <= 223:
                continue
            if walls[w].nextwall < 0:
                if w > 0:
                    r.mark("L", owner[w - 1])
            else:
                points.update((w, walls[w].point2))
    movers = {(p.x, p.y) for p in kind(103, 104)}
    for w, wall in enumerate(walls):
        if (wall.x, wall.y) in movers:
            r.mark("M", owner[w])
    for p in kind(58):
        r.mark("Y", p.sectnum, True)
        if not 0 <= p.sectnum < ns:
            continue
        first = w = sectors[p.sectnum].wallptr
        while True:
            r.mark("Y", walls[w].nextsector)
            w = walls[w].point2
            if w == first or not 0 <= w < nw:
                break
    for s, sec in enumerate(sectors):
        if 400 <= sec.lotag <= 459:
            r.mark("S", s, True)
    for w, wall in enumerate(walls):
        if wall.lotag in (300, 301):
            r.mark("S", owner[w])
            end, v = wall.lotag + 2, w
            while True:
                points.add(v)
                v = walls[v].point2
                if v == w or walls[v].lotag == end:
                    break
    for w in sorted(points):
        for v in dragged(walls, sectors, owner, w):
            r.mark("D", owner[v])
    for p in kind(108, 109):
        r.mark("G", p.sectnum)
        if p.extra & LIGHT_FAR and 0 <= p.sectnum < ns:
            across(p.sectnum, "G")
    for p in kind(19, 21):
        r.mark("P", p.sectnum)
    for p in kind(23):
        for s in ray_sectors(sectors, walls, p.x, p.y, p.ang, p.sectnum):
            r.mark("N", s)
    for p in kind(136):
        r.mark("U", p.sectnum)
    for w, wall in enumerate(walls):
        over = bool(wall.cstat & WALL_MASKED) and wall.overpicnum in BREAK
        if wall.lotag == 307 or wall.picnum in BREAK or over:
            r.mark("W", owner[w])
            if over or wall.hitag > 0:
                r.mark("W", wall.nextsector)
    return r


def rule_bits(m):
    """(listed, heights-still) per sector of a map as shadow/cart.map_view
    gives it: rule B's two bits (n64_lists.ruleb_header; sw-data.md 8)."""
    c = m.cooked
    rows = rule_s(c.sectors, c.walls, c.sprites).rows()
    return [r[0] for r in rows], [r[2] for r in rows]


def fixture_name(file_name):
    return file_name[:-4].replace("$", "_")


def read_fixture(path):
    rows = []
    for line in path.read_text().splitlines():
        if line.startswith("#") or not line.strip():
            continue
        i, a, b, c, clauses = line.split()
        if int(i) != len(rows):
            raise ValueError(f"{path}: row {i} out of order")
        rows.append((a == "1", b == "1", c == "1", clauses))
    return rows


def check(data, fixtures, drop=""):
    """(maps, sectors, mismatching sectors per bit and clauses, first
    mismatches) of the rule against every fixture."""
    counts = {"maps": 0, "sectors": 0, "listed": 0, "geometry": 0, "heights": 0, "clauses": 0}
    first = []
    listed = 0
    for game in GAMES:
        for path in sorted((fixtures / game).glob("*.rule")):
            name = next(n for n in data.layers(game).names() if n.endswith(".MAP") and fixture_name(n) == path.stem)
            c = swmaps.cook(data.map(game, name))
            got = rule_s(c.sectors, c.walls, c.sprites).rows(drop)
            want = read_fixture(path)
            counts["maps"] += 1
            if len(got) != len(want):
                raise ValueError(f"{game}:{name}: {len(got)} sectors, fixture {len(want)}")
            counts["sectors"] += len(got)
            for s, (g, e) in enumerate(zip(got, want)):
                listed += g[0]
                for key, k in (("listed", 0), ("geometry", 1), ("heights", 2), ("clauses", 3)):
                    if g[k] != e[k]:
                        counts[key] += 1
                        if len(first) < 20:
                            first.append(f"{game}:{name} sector {s}: {key} {g[k]} fixture {e[k]} "
                                         f"(clauses {g[3]} / {e[3]})")
    counts["listed_sectors"] = listed
    return counts, first


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=("check",))
    ap.add_argument("--data", type=pathlib.Path, default=pathlib.Path(os.environ.get("B64_SW_DATA", DATA)))
    ap.add_argument("--fixtures", type=pathlib.Path, default=FIXTURES)
    ap.add_argument("--drop", default="", help="clause letters left out of the rule (negative control)")
    ns = ap.parse_args(argv)
    if set(ns.drop) - set(CLAUSES):
        ap.error(f"--drop: clauses are {CLAUSES}")
    counts, first = check(Data(ns.data), ns.fixtures, ns.drop)
    for line in first:
        print(line)
    print("rule S: " + " ".join(f"{k}={v}" for k, v in counts.items()) + (f" drop={ns.drop}" if ns.drop else ""))
    bad = counts["listed"] + counts["geometry"] + counts["heights"] + counts["clauses"]
    return 0 if bool(bad) == bool(ns.drop) else 1


if __name__ == "__main__":
    sys.exit(main())
