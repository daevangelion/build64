# SPDX-License-Identifier: MIT
"""Per-sector floor and ceiling triangulation over the sector's wall points
(docs/architecture.md sections 5 and 7).

A sector's outline is its walls: wall i runs from point i to point
point2[i]. Its interior is the set of points the even-odd rule calls inside
(a ray from the point crosses an odd number of walls). `triangulate`
covers that set with triangles whose corners are wall points, named by the
index of a wall inside the sector; it adds no vertex. All arithmetic is
exact (integers), so the result does not depend on the machine.

Method: a constrained Delaunay triangulation of the distinct wall points
with the walls as constraints (walls are first cut at every wall point
that lies on them), then each triangle is kept when its centroid is
inside by the even-odd rule. Holes, several outer loops, loops that touch,
slits and point2 chains that are not index runs need no special case: only
the set of walls matters.

    python3 -m tools.cook.triangulate [--root DIR] [--out DIR]

runs every sector of every map of a Blood data extract through
`triangulate` and `verify` and prints the distribution and every sector
that needed special handling. `--out` (outside the repository) receives
the per-sector list.
"""
import argparse
import sys
from collections import Counter, namedtuple
from fractions import Fraction

# Flags a result can carry.
EMPTY = 'empty'             # no triangle: the outline encloses no area
CROSSING = 'crossing'       # two walls cross away from a wall point: an exact cover needs a new vertex
Result = namedtuple('Result', 'triangles flags')
EXTENTS = (4096, 8192, 16384, 32768)   # report triangles larger than these (map units)


def orient(a, b, c):
    """Twice the signed area of (a, b, c): positive in the sense of an
    outer loop (docs/formats/src-map.md section 8.6)."""
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def _incircle(a, b, c, d):
    """> 0 when d is strictly inside the circle through the positively
    oriented triangle (a, b, c)."""
    ax, ay = a[0] - d[0], a[1] - d[1]
    bx, by = b[0] - d[0], b[1] - d[1]
    cx, cy = c[0] - d[0], c[1] - d[1]
    return ((ax * ax + ay * ay) * (bx * cy - cx * by)
            - (bx * bx + by * by) * (ax * cy - cx * ay)
            + (cx * cx + cy * cy) * (ax * by - bx * ay))


def _between(a, b, p):
    """p, known to be on the line a-b, lies strictly inside segment a-b."""
    if a[0] != b[0]:
        return min(a[0], b[0]) < p[0] < max(a[0], b[0])
    return min(a[1], b[1]) < p[1] < max(a[1], b[1])


def _cross(a, b, c, d):
    """Segments a-b and c-d cross at a point interior to both."""
    o1, o2 = orient(a, b, c), orient(a, b, d)
    if (o1 > 0 and o2 < 0) or (o1 < 0 and o2 > 0):
        o3, o4 = orient(c, d, a), orient(c, d, b)
        return (o3 > 0 and o4 < 0) or (o3 < 0 and o4 > 0)
    return False


def inside(points, point2, px, py, scale=1):
    """Even-odd rule for the point (px / scale, py / scale), which must not
    lie on a wall."""
    odd = False
    for i, (ax, ay) in enumerate(points):
        bx, by = points[point2[i]]
        ax, ay, bx, by = ax * scale, ay * scale, bx * scale, by * scale
        if (ay > py) != (by > py):
            # x of the wall at height py, compared with px without dividing.
            side = (bx - ax) * (py - ay) - (px - ax) * (by - ay)
            if (side > 0) == (by > ay):
                odd = not odd
    return odd


def _nodes(points):
    """Distinct points. Returns (coordinates per node, node of each wall,
    representative wall of each node: its lowest wall)."""
    index, coords, rep = {}, [], []
    node = []
    for wall, point in enumerate(points):
        if point not in index:
            index[point] = len(coords)
            coords.append(point)
            rep.append(wall)
        node.append(index[point])
    return coords, node, rep


def _constraints(coords, node, point2):
    """The walls as node pairs, cut at every node lying on them. Returns the
    undirected pairs in wall order, without repeats."""
    out = {}
    for wall, u in enumerate(node):
        v = node[point2[wall]]
        if u == v:
            continue
        a, b = coords[u], coords[v]
        on = [w for w, p in enumerate(coords) if w != u and w != v and orient(a, b, p) == 0 and _between(a, b, p)]
        on.sort(key=lambda w: (coords[w][0] - a[0]) * (b[0] - a[0]) + (coords[w][1] - a[1]) * (b[1] - a[1]))
        chain = [u] + on + [v]
        for s, t in zip(chain, chain[1:]):
            out[(s, t) if s < t else (t, s)] = True
    return list(out)


class _Mesh:
    """Triangles as a map from directed edge (a, b) to the apex c of the
    positively oriented triangle (a, b, c)."""

    def __init__(self, coords):
        self.p = coords
        self.apex = {}

    def add(self, a, b, c):
        self.apex[(a, b)] = c
        self.apex[(b, c)] = a
        self.apex[(c, a)] = b

    def remove(self, a, b, c):
        del self.apex[(a, b)], self.apex[(b, c)], self.apex[(c, a)]

    def triangles(self):
        return [(a, b, c) for (a, b), c in self.apex.items() if a < b and a < c]

    def insert(self, d):
        """Bowyer-Watson: replace the triangles whose circle strictly holds
        point d by a fan around d."""
        p = self.p
        pd = p[d]
        bad = [t for t in self.triangles() if _incircle(p[t[0]], p[t[1]], p[t[2]], pd) > 0]
        edges = set()
        for a, b, c in bad:
            edges.update(((a, b), (b, c), (c, a)))
            self.remove(a, b, c)
        for a, b in edges:
            if (b, a) not in edges:
                self.add(a, b, d)

    def fill(self, a, b, chain):
        """Triangulate the region left of a -> b bounded by `chain` (nodes
        from a's end to b's end), Delaunay among the chain."""
        if not chain:
            return
        p = self.p
        best = 0
        for i in range(1, len(chain)):
            if _incircle(p[a], p[b], p[chain[best]], p[chain[i]]) > 0:
                best = i
        c = chain[best]
        self.fill(a, c, chain[:best])
        self.fill(c, b, chain[best + 1:])
        self.add(a, b, c)

    def enforce(self, u, v, fixed):
        """Make u-v an edge by re-triangulating the triangles it crosses.
        Returns False, leaving the mesh as it was, when u-v would cross an
        edge in `fixed` (two walls that cross each other)."""
        apex, p = self.apex, self.p
        if (u, v) in apex or (v, u) in apex:
            return True
        pu, pv = p[u], p[v]
        start = None
        for (a, b), c in apex.items():
            # Triangle (u, b, c) with v strictly inside its corner at u.
            if a == u and orient(pu, p[b], pv) > 0 and orient(pu, p[c], pv) < 0:
                start = (b, c)
                break
        if start is None:
            raise AssertionError('no triangle at the constraint start')
        right, left = start
        crossed = [(u, right, left)]
        lower, upper = [right], [left]
        while True:
            if ((right, left) if right < left else (left, right)) in fixed:
                return False
            c = apex[(left, right)]
            crossed.append((left, right, c))
            if c == v:
                break
            side = orient(pu, pv, p[c])
            if side > 0:
                upper.append(c)
                left = c
            elif side < 0:
                lower.append(c)
                right = c
            else:
                raise AssertionError('node on a constraint')
        for a, b, c in crossed:
            self.remove(a, b, c)
        self.fill(u, v, upper)
        self.fill(v, u, lower[::-1])
        return True


def triangulate(points, point2):
    """points[i]: the (x, y) of wall i of the sector; point2[i]: the wall
    (index inside the sector) that follows wall i in its loop. Returns a
    Result: triangles as (i, j, k) wall indices, positively oriented, in a
    fixed order; flags as a set (EMPTY, CROSSING)."""
    coords, node, rep = _nodes(points)
    flags = set()
    count = len(coords)
    if count < 3 or all(orient(coords[0], coords[1], q) == 0 for q in coords[2:]):
        return Result([], {EMPTY})
    xs, ys = [q[0] for q in coords], [q[1] for q in coords]
    span = max(max(xs) - min(xs), max(ys) - min(ys)) + 1
    # Enclosing triangle, farther away than the radius of any circle through
    # three of the points (at most about 1.42 * span ** 3).
    far = 4 * span ** 3
    mx, my = (max(xs) + min(xs)) // 2, (max(ys) + min(ys)) // 2
    mesh = _Mesh(coords + [(mx - 3 * far, my - far), (mx + 3 * far, my - far), (mx, my + 3 * far)])
    mesh.add(count, count + 1, count + 2)
    for d in range(count):
        mesh.insert(d)
    fixed = set()
    for u, v in _constraints(coords, node, point2):
        if mesh.enforce(u, v, fixed):
            fixed.add((u, v))
        else:
            flags.add(CROSSING)
    triangles = []
    for a, b, c in mesh.triangles():
        if max(a, b, c) >= count:
            continue
        pa, pb, pc = coords[a], coords[b], coords[c]
        if inside(points, point2, pa[0] + pb[0] + pc[0], pa[1] + pb[1] + pc[1], 3):
            tri = (rep[a], rep[b], rep[c])
            low = tri.index(min(tri))
            triangles.append(tri[low:] + tri[:low])
    triangles.sort()
    if not triangles:
        flags.add(EMPTY)
    return Result(triangles, flags)


def loops(point2):
    """The point2 loops as lists of wall indices (each from its lowest
    wall)."""
    seen, out = set(), []
    for first in range(len(point2)):
        if first in seen:
            continue
        loop, w = [], first
        while w not in seen:
            seen.add(w)
            loop.append(w)
            w = point2[w]
        out.append(loop)
    return out


def loop_area2(points, point2, loop):
    return sum(points[w][0] * points[point2[w]][1] - points[point2[w]][0] * points[w][1] for w in loop)


def evenodd_area2(points, point2):
    """Twice the area of the even-odd interior, exact (a Fraction when two
    walls cross between wall points). Independent of `triangulate`: the
    plane is cut into horizontal slabs at every wall point and wall
    crossing; inside a slab the walls are ordered left to right and the
    interior lies between the 1st and 2nd, the 3rd and 4th, and so on."""
    walls = []
    for i, a in enumerate(points):
        b = points[point2[i]]
        if a[1] != b[1]:
            walls.append((a, b) if a[1] < b[1] else (b, a))
    levels = {p[1] for wall in walls for p in wall}
    for i, (a, b) in enumerate(walls):
        for c, d in walls[i + 1:]:
            if _cross(a, b, c, d):
                o1, o2 = orient(c, d, a), orient(c, d, b)
                levels.add(a[1] + Fraction(o1 * (b[1] - a[1]), o1 - o2))
    levels = sorted(levels)

    def x_at(wall, y):
        (ax, ay), (bx, by) = wall
        return ax + Fraction((bx - ax) * (y - ay), by - ay)

    total = 0
    for low, high in zip(levels, levels[1:]):
        spans = sorted((x_at(wall, low) + x_at(wall, high), wall) for wall in walls
                       if wall[0][1] <= low and wall[1][1] >= high)
        if len(spans) % 2:
            raise AssertionError('an open outline')
        for (left, _), (right, _) in zip(spans[0::2], spans[1::2]):
            total += (right - left) * (high - low)
    return total if isinstance(total, int) or total.denominator != 1 else total.numerator


def thin(points, triangle):
    """The triangle's smallest height is under 2 units: moving its corners
    by one unit each (rounding after a rotation) can turn it over."""
    a, b, c = (points[i] for i in triangle)
    longest = max((p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 for p, q in ((a, b), (b, c), (c, a)))
    return orient(a, b, c) ** 2 < 4 * longest


def verify(points, point2, triangles):
    """Independent check of a triangulation. Returns (problems, area2,
    signed2): `problems` lists what is wrong (empty when every triangle is
    positively oriented, lies inside the sector and overlaps no other);
    `area2` is twice the triangles' total area and `signed2` the sum of
    section 8.6's A over the sector's loops. Triangles that pass and whose
    area2 equals the interior's (`evenodd_area2`; it is `signed2` when the
    loops are wound and nested as usual) cover the interior exactly."""
    problems = []
    walls = [(points[i], points[point2[i]]) for i in range(len(points)) if points[i] != points[point2[i]]]
    distinct = set(points)
    area2 = 0
    edges = {}
    for t, tri in enumerate(triangles):
        a, b, c = (points[i] for i in tri)
        area = orient(a, b, c)
        if area <= 0:
            problems.append(f'triangle {t} {tri}: area2 {area} is not positive')
            continue
        area2 += area
        if not inside(points, point2, a[0] + b[0] + c[0], a[1] + b[1] + c[1], 3):
            problems.append(f'triangle {t} {tri}: centroid outside the sector')
        for q in distinct:
            if q in (a, b, c):
                continue
            sides = (orient(a, b, q), orient(b, c, q), orient(c, a, q))
            if min(sides) >= 0 and sides.count(0) < 2:
                problems.append(f'triangle {t} {tri}: wall point {q} inside it or on its edge')
        for s, e in ((a, b), (b, c), (c, a)):
            if (s, e) in edges:
                problems.append(f'triangle {t} {tri}: edge {s}-{e} already used in that direction')
            edges[(s, e)] = t
    undirected = list({(s, e) if s < e else (e, s) for s, e in edges})
    for s, e in undirected:
        for wa, wb in walls:
            if _cross(s, e, wa, wb):
                problems.append(f'edge {s}-{e} crosses wall {wa}-{wb}')
    undirected.sort()
    for i, (s, e) in enumerate(undirected):
        for s2, e2 in undirected[i + 1:]:
            if s2[0] > max(s[0], e[0]):
                break
            if _cross(s, e, s2, e2):
                problems.append(f'edges {s}-{e} and {s2}-{e2} cross')
    signed2 = sum(loop_area2(points, point2, loop) for loop in loops(point2))
    return problems, area2, signed2


def fan_apex(points, point2):
    """For a one-loop sector: the lowest wall whose fan (apex, i, i + 1 along
    the loop) is a valid triangulation, or None. A convex sector fans from
    every wall."""
    loop = loops(point2)
    if len(loop) != 1 or len(set(points)) != len(points) or len(points) < 3:
        return None
    order = loop[0]
    n = len(order)
    for start in range(n):
        apex = points[order[start]]
        if all(orient(apex, points[order[(start + k) % n]], points[order[(start + k + 1) % n]]) > 0
               for k in range(1, n - 1)):
            return order[start]
    return None


def fan(point2, apex):
    """The triangles of the fan from wall `apex` of a one-loop sector."""
    out = []
    w = point2[apex]
    while point2[w] != apex:
        out.append((apex, w, point2[w]))
        w = point2[w]
    return out


def convex_polygons(points, triangles, most=10):
    """Merge a sector's triangles into convex polygons of at most `most`
    corners (docs/formats/n64-map.md section 1): the triangles' diagonals
    are removed one by one wherever the two polygons on either side make a
    convex polygon (Hertel-Mehlhorn; every angle at most 180 degrees, so
    corners on a straight edge stay) with no corner twice. The order
    decides the result: diagonals in wall order, longest first and shortest
    first, each with and without the merges that leave a straight corner
    put last (`_merge`), are tried and the fewest polygons kept (the first
    on a tie). The polygons cover exactly what the triangles cover and use
    their corners only. Returns tuples of wall indices, positively
    oriented, each starting at its lowest corner that turns, sorted."""
    def length2(edge):
        (ax, ay), (bx, by) = points[edge[0]], points[edge[1]]
        return (bx - ax) ** 2 + (by - ay) ** 2

    edges = sorted({(a, b) if a < b else (b, a) for t in triangles for a, b in zip(t, t[1:] + t[:1])})
    best = None
    for order in (edges, sorted(edges, key=lambda e: -length2(e)), sorted(edges, key=length2)):
        for straight_last in (True, False):
            polygons = _merge(points, triangles, most, order, straight_last)
            if best is None or len(polygons) < len(best):
                best = polygons
    out = []
    for poly in best:
        n = len(poly)
        turns = [k for k in range(n) if orient(points[poly[k - 1]], points[poly[k]], points[poly[(k + 1) % n]]) > 0]
        start = min(turns, key=lambda k: poly[k])
        out.append(tuple(poly[start:] + poly[:start]))
    return sorted(out)


def _merge(points, triangles, most, order, straight_last):
    """convex_polygons with the diagonals taken in `order` (edges (a, b),
    a < b; those with a triangle on one side only are skipped). With
    `straight_last`, first the merges whose new corners turn, then those
    that leave a corner on a straight line (taken first, one of those can
    block two better ones: an L's diagonal from its inner corner to the far
    corner)."""
    polygons = {t: list(tri) for t, tri in enumerate(triangles)}
    owner = {}
    for t, tri in enumerate(triangles):
        for k in range(3):
            owner[(tri[k], tri[(k + 1) % 3])] = t
    # One pass of each kind is enough: a merge refused (an angle over the
    # limit, a repeated corner, too many corners) stays refused as polygons
    # grow.
    passes = [(a, b, 0) for a, b in order] + [(a, b, 1) for a, b in order] if straight_last else \
        [(a, b, 1) for a, b in order]
    for a, b, straight in passes:
        if (a, b) not in owner or (b, a) not in owner:
            continue
        p, q = owner[(a, b)], owner[(b, a)]
        first, second = polygons[p], polygons[q]
        if p == q or len(first) + len(second) - 2 > most:
            continue
        i, j = first.index(b), second.index(a)
        if first[i - 1] != a or second[j - 1] != b:
            continue                          # the edge is not first's a-b and second's b-a
        left = first[i:] + first[:i]          # b ... a
        right = second[j:] + second[:j]       # a ... b
        merged = left + right[1:-1]
        if len({points[w] for w in merged}) != len(merged):
            continue
        at = len(left) - 1
        if (orient(points[merged[at - 1]], points[a], points[merged[at + 1]]) < 1 - straight or
                orient(points[merged[-1]], points[b], points[merged[1]]) < 1 - straight):
            continue
        polygons[p] = merged
        del polygons[q], owner[(a, b)], owner[(b, a)]
        for k in range(len(merged)):
            owner[(merged[k], merged[(k + 1) % len(merged)])] = p
    return list(polygons.values())


def outline(bmap, sectnum):
    """(points, point2) of a sector of a build_map.BuildMap, with wall
    indices made relative to the sector's first wall."""
    sector = bmap.sectors[sectnum]
    walls = bmap.walls[sector.wallptr:sector.wallptr + sector.wallnum]
    return [(w.x, w.y) for w in walls], [w.point2 - sector.wallptr for w in walls]


def _percentile(sorted_values, fraction):
    return sorted_values[min(len(sorted_values) - 1, int(fraction * len(sorted_values)))]


def _draw(path, points, point2, triangles):
    """A picture of one sector's outline and triangles (review aid; game
    data, so it is written outside the repository only)."""
    from PIL import Image, ImageDraw
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    size, margin = 1024, 16
    scale = (size - 2 * margin) / max(max(xs) - min(xs), max(ys) - min(ys), 1)

    def at(p):
        return margin + (p[0] - min(xs)) * scale, margin + (p[1] - min(ys)) * scale

    image = Image.new('RGB', (size, size), (16, 16, 24))
    draw = ImageDraw.Draw(image)
    for i, tri in enumerate(triangles):
        shade = 70 + (i * 37) % 90
        draw.polygon([at(points[k]) for k in tri], fill=(shade // 2, shade, shade // 2), outline=(150, 190, 150))
    for i, p in enumerate(points):
        draw.line([at(p), at(points[point2[i]])], fill=(255, 230, 80), width=2)
    image.save(path)


def main(argv=None):
    import pathlib

    from . import DATA, blood_map
    from .blood.source import Extract

    parser = argparse.ArgumentParser(description='Triangulate and verify every sector of a Blood data extract.')
    parser.add_argument('--root', default=str(DATA))
    parser.add_argument('--out', help='directory (outside the repository) for the per-sector list and pictures')
    parser.add_argument('--draw', action='append', default=[], metavar='MAP:SECTOR',
                        help='also write a picture of this sector to --out (repeatable)')
    args = parser.parse_args(argv)
    out = pathlib.Path(args.out) if args.out else None
    if out:
        out.mkdir(parents=True, exist_ok=True)

    counts = []                 # triangles per sector
    special = []                # (map, sector, walls, reason)
    failed = []                 # (map, sector, what)
    tally = Counter()
    carried = Counter()         # (sector type, marker types, carried walls) -> sectors
    rows = []
    for name, _source, data in blood_map.all_maps(Extract(args.root)):
        m = blood_map.read(data, name)
        bmap = m.map
        moving = blood_map.moving_points(m)
        links, _ = blood_map.marker_links(m)
        whole = set()           # points of sectors that own markers and carry no wall
        for sectnum in links:
            sector = bmap.sectors[sectnum]
            walls = bmap.walls[sector.wallptr:sector.wallptr + sector.wallnum]
            if not any(w.cstat & (blood_map.WALL_MOVE_FORWARD | blood_map.WALL_MOVE_REVERSE) for w in walls):
                whole.update((w.x, w.y) for w in walls)
        for sectnum, sector in enumerate(bmap.sectors):
            points, point2 = outline(bmap, sectnum)
            result = triangulate(points, point2)
            problems, area2, signed2 = verify(points, point2, result.triangles)
            sector_loops = loops(point2)
            areas = [loop_area2(points, point2, loop) for loop in sector_loops]
            reasons = sorted(result.flags)
            exact = evenodd_area2(points, point2)
            if area2 != exact:
                reasons.append(f'triangles cover {area2 / 2:.1f}, the interior is {float(exact) / 2:.1f}; '
                               f'verify reports {len(problems)} problems')
            elif area2 != signed2:
                reasons.append(f'signed loop area {signed2 / 2:g} is not the interior\'s {area2 / 2:g} '
                               '(outline wound backwards or loops overlap)')
            if CROSSING in result.flags:
                tally['approximate'] += 1
            elif problems or area2 != exact:
                failed.append((name, sectnum, f'{len(problems)} problems' + (f', first: {problems[0]}' if problems else '')
                               + ('' if area2 == exact else f'; area off by {float(area2 - exact) / 2:.1f}')))
            else:
                tally['exact'] += 1
            tally['several outer loops'] += sum(a > 0 for a in areas) > 1
            tally['no positive-area loop'] += not any(a > 0 for a in areas)
            tally['repeated wall point'] += len(set(points)) != len(points)
            coords, node, _ = _nodes(points)
            pairs = [(min(u, node[point2[i]]), max(u, node[point2[i]])) for i, u in enumerate(node)
                     if u != node[point2[i]]]
            tally['zero-length wall'] += len(pairs) != len(points)
            tally['two walls on one segment'] += len(set(pairs)) != len(pairs)
            tally['wall point inside another wall'] += set(_constraints(coords, node, point2)) != set(pairs)
            tally['more than one loop'] += len(sector_loops) > 1
            tally['triangles'] += len(result.triangles)
            tally['walls'] += sector.wallnum
            tally['loops'] += len(sector_loops)
            apex = fan_apex(points, point2)
            if apex is not None:
                tally['fan sectors'] += 1
                tally['fan triangles'] += len(result.triangles)
                check, fan_area, _ = verify(points, point2, fan(point2, apex))
                if check or fan_area != signed2 or len(fan(point2, apex)) != len(result.triangles):
                    failed.append((name, sectnum, 'fan: ' + '; '.join(check[:2])))
            motion = blood_map.motion_class(points, moving)
            thin_count = sum(thin(points, tri) for tri in result.triangles)
            for tri in result.triangles:
                xs, ys = [points[i][0] for i in tri], [points[i][1] for i in tri]
                side = max(max(xs) - min(xs), max(ys) - min(ys))
                tally['largest triangle side'] = max(tally['largest triangle side'], side)
                for limit in EXTENTS:
                    tally[f'triangles wider than {limit} units'] += side > limit
            touches = motion == 'static' and sectnum not in links and any(p in whole for p in points)
            tally['motion ' + motion] += 1
            tally['thin triangles'] += thin_count
            tally['sectors with a thin triangle'] += thin_count > 0
            tally['thin triangles outside static sectors'] += thin_count if motion != 'static' else 0
            tally['owns markers, carries no wall'] += sectnum in links and motion == 'static'
            tally['static, touches a sector that owns markers and carries no wall'] += touches
            walls = bmap.walls[sector.wallptr:sector.wallptr + sector.wallnum]
            bits = sum(bool(w.cstat & (blood_map.WALL_MOVE_FORWARD | blood_map.WALL_MOVE_REVERSE)) for w in walls)
            if sectnum in links or bits:
                types = sorted({bmap.sprites[i].lotag for slot in links.get(sectnum, ((), ())) for i in slot})
                carried[(sector.lotag, ','.join(map(str, types)) or '-',
                         'none' if not bits else 'all' if bits == sector.wallnum else 'some')] += 1
            counts.append(len(result.triangles))
            if reasons:
                special.append((name, sectnum, sector.wallnum, '; '.join(reasons)))
            rows.append(f'{name}\t{sectnum}\t{sector.wallnum}\t{len(sector_loops)}\t{len(result.triangles)}'
                        f'\t{area2}\t{signed2}\t{apex if apex is not None else "-"}\t{motion}\t{thin_count}'
                        f'\t{"; ".join(reasons) or "-"}\t{len(problems)}')
            if out and f'{name}:{sectnum}' in args.draw:
                _draw(out / f'sector-{name}-{sectnum}.png', points, point2, result.triangles)

    counts.sort()
    total = len(counts)
    print(f'sectors {total}, walls {tally["walls"]}, loops {tally["loops"]}, triangles {tally["triangles"]}')
    print(f'triangles per sector: min {counts[0]}, median {_percentile(counts, 0.5)}, '
          f'mean {tally["triangles"] / total:.2f}, p90 {_percentile(counts, 0.9)}, '
          f'p99 {_percentile(counts, 0.99)}, max {counts[-1]}')
    histogram = Counter(counts)
    edges = (0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 1 << 30)
    for low, high in zip(edges, edges[1:]):
        bucket = sum(n for value, n in histogram.items() if low <= value < high)
        if bucket:
            label = str(low) if high == low + 1 else f'{low}..{high - 1}' if high < 1 << 30 else f'{low}+'
            print(f'  {label:>9} triangles: {bucket} sectors')
    for key in ('more than one loop', 'several outer loops', 'no positive-area loop', 'repeated wall point',
                'zero-length wall', 'two walls on one segment', 'wall point inside another wall'):
        print(f'{key}: {tally[key]} sectors')
    for limit in EXTENTS:
        print(f'triangles wider than {limit} units (larger side of the bounding box): '
              f'{tally[f"triangles wider than {limit} units"]}')
    print(f'largest triangle side: {tally["largest triangle side"]} units')
    print(f'one-loop sectors that a fan from one wall covers: {tally["fan sectors"]} '
          f'({tally["fan triangles"]} triangles)')
    print('motion in the map plane, by the walls\' carry bits (cstat bits 14 and 15):')
    for key in ('static', 'rigid', 'mixed', 'partial'):
        print(f'  {key}: {tally["motion " + key]} sectors')
    for key in ('owns markers, carries no wall', 'static, touches a sector that owns markers and carries no wall',
                'thin triangles', 'sectors with a thin triangle', 'thin triangles outside static sectors'):
        print(f'  {key}: {tally[key]}')
    print('sectors that own markers or carry walls, as (sector type, marker types, carried walls): sectors')
    for key in sorted(carried):
        print(f'  {key}: {carried[key]}')
    print(f'special handling: {len(special)} sectors')
    for name, sectnum, wallnum, reason in special:
        print(f'  {name} sector {sectnum} ({wallnum} walls): {reason}')
    print(f'verified exact cover: {tally["exact"]} sectors; approximate because walls cross (an exact cover needs '
          f'a new vertex): {tally["approximate"]}; failures: {len(failed)}')
    for name, sectnum, what in failed:
        print(f'  {name} sector {sectnum}: {what}')
    if out:
        header = 'map\tsector\twalls\tloops\ttriangles\tarea2\tsigned2\tfan wall\tmotion\tthin\tspecial\tproblems'
        (out / 'triangulation-sectors.tsv').write_text(header + '\n' + '\n'.join(rows) + '\n')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
