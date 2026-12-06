# SPDX-License-Identifier: MIT
"""Duke Nukem 3D's static sectors, rule D (docs/specs/duke-static.md 2), on
the map as the cook holds it (duke/maps.py: the file's tables unchanged),
from its sector, wall and sprite fields alone. Three bits per sector:
listed (no clause), geometry-still (no clause of group G), heights-still
(no mark with an H). The cook lists by the listed bit, in rule B's two-bit
format (duke-static.md 2.1): bit 0 may be baked = listed, bit 1 heights
never move = heights-still (`rule_bits`)."""
from ..shadow.static import dragged

CLAUSES = "OBVXSTDECLPWKFR"
SE = 1                      # sector effector sprites' tile; their type is the lotag, their match the hitag
TOUCH_PLATE = 3
CYCLER = 7
BOLTS = range(634, 638)
FAN = 407
FAN_SHADOW = 412
CLOUDS = 79
SHIELD_OVER = 230
STAT_PARALLAX = 1
WALL_BLOCK_BIT1 = 2         # wall cstat bit 1 (value 2)
O_TYPES = {0, 2, 5, 6, 11, 14, 15, 16, 26, 30}
O_HEIGHTS = {2, 5, 16, 26}
O_HEIGHT_LOTAG = 30         # type 0 in a sector of this lotag moves its floor
V_TYPES = {13, 17, 18, 19, 21, 22, 25, 29, 31, 32, 35}
FORCE_SHIELD = 19
BRIDGE = 20
E_FAR_BIT1 = {3, 4}
E_FAR_HITAG = {8, 9}
E_TYPES = {3, 4, 8, 9, 12}
P_TYPES = {24, 34}
S_LOTAGS = {9, 16, 17, 18, 19, 20, 21, 22, 26, 29}
SWITCHES = {*range(130, 142), *range(146, 150), *range(162, 172), 712, 713, *range(860, 866), 1111, 1112, 1122,
            1123, 1142, 1143}
BREAKABLE = {120, 122, 124, *range(263, 276), 293, 297, 299, 301, *range(305, 308), 701, 703, 705, 806, 867, 1212,
             1215, 1280, 1289, 1298, 3370, 4120, 4123, 4125, *range(4127, 4135), 4136, 4138, 4140, 4142, 4181}
BREAKABLE_OVER = {230, 407, 503, 510, 560, 663, 664, 665}
FAR_OVER = {407, 503, 510}
CEILING_LIGHTS = {120, 122, 124, 701, 703, 705}


def find_distance_2d(x, y):
    """sw-support.md 1 (FindDistance2D), for map coordinates (no wrap)."""
    a, b = abs(x), abs(y)
    big, small = max(a, b), min(a, b)
    t = small + (small >> 1)
    return big - (big >> 5) - (big >> 7) + (t >> 2) + (t >> 6)


class Rule:
    """Per sector: the clause letters that mark it, which of the marks are
    of group G, and which reach its heights (H)."""

    def __init__(self, ns):
        self.clauses = [set() for _ in range(ns)]
        self.geometry = [set() for _ in range(ns)]
        self.heights = [set() for _ in range(ns)]

    def mark(self, clause, sect, geometry=False, heights=False):
        if 0 <= sect < len(self.clauses):
            self.clauses[sect].add(clause)
            if geometry:
                self.geometry[sect].add(clause)
            if heights:
                self.heights[sect].add(clause)

    def rows(self, drop=""):
        """[(listed, geometry-still, heights-still, clauses)] per sector, as
        if the clauses of `drop` were not in the rule."""
        out = []
        for c, g, h in zip(self.clauses, self.geometry, self.heights):
            c, g, h = c - set(drop), g - set(drop), h - set(drop)
            out.append((not c, not g, not h, "".join(k for k in CLAUSES if k in c) or "-"))
        return out


def rule_d(sectors, walls, sprites):
    """The Rule of a map's tables (duke-static.md 2)."""
    ns, nw = len(sectors), len(walls)
    owner = [-1] * nw
    for i, s in enumerate(sectors):
        for w in range(s.wallptr, s.wallptr + s.wallnum):
            if 0 <= w < nw:
                owner[w] = i
    r = Rule(ns)
    points = set()          # walls whose first point O or B names (clause D)

    def span(s):
        return range(sectors[s].wallptr, sectors[s].wallptr + sectors[s].wallnum) if 0 <= s < ns else range(0)

    def across(s, clause, test):
        for w in span(s):
            if walls[w].nextsector >= 0 and test(w):
                r.mark(clause, walls[w].nextsector)

    effectors = [p for p in sprites if p.picnum == SE]
    for p in effectors:
        kind, sect = p.lotag, p.sectnum
        if kind in O_TYPES:
            heights = kind in O_HEIGHTS or (kind == 0 and 0 <= sect < ns and sectors[sect].lotag == O_HEIGHT_LOTAG)
            r.mark("O", sect, True, heights)
            points.update(span(sect))
            if kind == 5:
                for w in span(sect):
                    n = walls[w].nextsector
                    if n >= 0 and sectors[n].hitag == 0 and sectors[n].lotag < 3:
                        r.mark("O", n, True, True)
                        break
        if kind == BRIDGE:
            r.mark("B", sect, True)
            near = sorted(span(sect), key=lambda w: (find_distance_2d(walls[w].x - p.x, walls[w].y - p.y), w))
            points.update(near[:2])
        if kind in V_TYPES:
            r.mark("V", sect, True, True)
        if kind == FORCE_SHIELD:
            r.mark("X", sect, True, True)
            across(sect, "X", lambda w: walls[w].overpicnum == SHIELD_OVER)
            for q in effectors:
                if q.lotag == 0 and q.hitag == p.hitag:
                    r.mark("X", q.sectnum)
        if kind in E_TYPES:
            r.mark("E", sect)
            if kind in E_FAR_BIT1:
                across(sect, "E", lambda w: walls[w].cstat & WALL_BLOCK_BIT1)
            else:
                across(sect, "E", lambda w: kind in E_FAR_HITAG and walls[w].nextwall >= 0 and
                       walls[walls[w].nextwall].hitag != 1)
        if kind in P_TYPES:
            r.mark("P", sect)
    for i, s in enumerate(sectors):
        if s.lotag & 0x3FFF in S_LOTAGS:
            r.mark("S", i, True, True)
        if s.ceilingpicnum in CEILING_LIGHTS:
            r.mark("K", i)
        if s.ceilingstat & STAT_PARALLAX and s.ceilingpicnum == CLOUDS:
            r.mark("R", i)
    for p in sprites:
        if p.picnum == TOUCH_PLATE:
            r.mark("T", p.sectnum, True, True)
        elif p.picnum == CYCLER:
            r.mark("C", p.sectnum)
            across(p.sectnum, "C", lambda w: walls[w].cstat & WALL_BLOCK_BIT1 and walls[w].hitag != 1)
        elif p.picnum in BOLTS:
            r.mark("L", p.sectnum)
        elif p.picnum == FAN and 0 <= p.sectnum < ns and sectors[p.sectnum].floorpicnum == FAN_SHADOW:
            r.mark("F", p.sectnum)
    for w in sorted(points):
        for v in dragged(walls, sectors, owner, w):
            r.mark("D", owner[v], True)
    for w, wall in enumerate(walls):
        if (wall.picnum in SWITCHES and wall.lotag != 0) or wall.picnum in BREAKABLE or wall.overpicnum in BREAKABLE_OVER:
            r.mark("W", owner[w])
        if wall.overpicnum in FAR_OVER and wall.nextsector >= 0:
            r.mark("W", wall.nextsector)
    return r


def rule_bits(m):
    """(listed, heights-still) per sector of a map as duke/cart.map_view
    gives it: rule B's two bits (n64_lists.ruleb_header)."""
    c = m.cooked
    rows = rule_d(c.sectors, c.walls, c.sprites).rows()
    return [r[0] for r in rows], [r[2] for r in rows]
