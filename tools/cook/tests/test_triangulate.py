# SPDX-License-Identifier: MIT
import contextlib
import io
import math
import os
import pathlib
import random
import tempfile
import unittest
from fractions import Fraction

from tools.cook import triangulate as tri
from tools.cook.tests import mapsynth


def outline(*rings):
    """(points, point2) of a sector made of closed loops stored one after
    another."""
    points, point2 = [], []
    for ring in rings:
        first = len(points)
        points += ring
        point2 += [first + (i + 1) % len(ring) for i in range(len(ring))]
    return points, point2


def square(x, y, side, hole=False):
    corners = [(x, y), (x + side, y), (x + side, y + side), (x, y + side)]
    return corners[::-1] if hole else corners


class Case(unittest.TestCase):
    def exact(self, points, point2, flags=frozenset()):
        """Triangulate and require an exact, verified cover."""
        result = tri.triangulate(points, point2)
        problems, area2, signed2 = tri.verify(points, point2, result.triangles)
        self.assertEqual(problems, [])
        self.assertEqual(area2, tri.evenodd_area2(points, point2))
        self.assertEqual(result.flags, set(flags))
        self.assertEqual(result.triangles, sorted(result.triangles))
        for t in result.triangles:
            self.assertEqual(t[0], min(t))
        return result.triangles, area2, signed2


class ShapeTest(Case):
    def test_square(self):
        triangles, area2, signed2 = self.exact(*outline(square(0, 0, 64)))
        self.assertEqual((len(triangles), area2, signed2), (2, 2 * 64 * 64, 2 * 64 * 64))

    def test_concave(self):
        ell = [(0, 0), (200, 0), (200, 100), (100, 100), (100, 200), (0, 200)]
        triangles, area2, signed2 = self.exact(*outline(ell))
        self.assertEqual((len(triangles), area2, signed2), (4, 2 * 30000, 2 * 30000))

    def test_hole(self):
        triangles, area2, signed2 = self.exact(*outline(mapsynth.OUTER, mapsynth.HOLE))
        self.assertEqual(len(triangles), 8)
        self.assertEqual(area2, signed2)
        self.assertEqual(area2, 2 * (1024 * 1024 - 256 * 256))

    def test_several_holes_and_points_on_one_circle(self):
        # A regular grid: many points share a circle, the Delaunay choice is not unique.
        holes = [square(100 + 200 * i, 100 + 200 * j, 100, hole=True) for i in range(3) for j in range(3)]
        triangles, area2, signed2 = self.exact(*outline(square(0, 0, 700), *holes))
        self.assertEqual(len(triangles), 40 - 2 + 2 * 9)
        self.assertEqual(area2, signed2)

    def test_several_outer_loops(self):
        triangles, area2, signed2 = self.exact(*outline(square(0, 0, 10), square(100, 0, 20), square(0, 100, 30)))
        self.assertEqual((len(triangles), area2), (6, 2 * (100 + 400 + 900)))
        self.assertEqual(area2, signed2)

    def test_island_inside_a_hole(self):
        triangles, area2, signed2 = self.exact(*outline(square(0, 0, 90), square(30, 30, 30, hole=True),
                                                        square(40, 40, 10)))
        self.assertEqual((len(triangles), area2), (10, 2 * (8100 - 900 + 100)))
        self.assertEqual(area2, signed2)

    def test_loop_stored_inside_another_loops_index_run(self):
        # Outer square on walls 0, 1, 2, 7; the hole on walls 3..6.
        points = mapsynth.OUTER[:3] + mapsynth.HOLE + mapsynth.OUTER[3:]
        point2 = [1, 2, 7, 4, 5, 6, 3, 0]
        triangles, area2, signed2 = self.exact(points, point2)
        self.assertEqual((len(triangles), area2), (8, 2 * (1024 * 1024 - 256 * 256)))
        used = {i for t in triangles for i in t}
        self.assertEqual(used, set(range(8)))

    def test_hole_touching_the_outer_loop_at_a_shared_point(self):
        hole = [(0, 0), (20, 40), (40, 20)]                    # A < 0, shares the corner (0, 0)
        points, point2 = outline(square(0, 0, 100), hole)
        triangles, area2, signed2 = self.exact(points, point2)
        self.assertEqual(area2, signed2)
        # The shared point is named by its lowest wall.
        self.assertNotIn(4, {i for t in triangles for i in t})

    def test_hole_point_lying_on_an_outer_wall(self):
        hole = [(50, 0), (30, 30), (70, 30)]                   # (50, 0) is inside wall (0,0)-(100,0)
        triangles, area2, signed2 = self.exact(*outline(square(0, 0, 100), hole))
        self.assertEqual(area2, signed2)
        self.assertEqual(area2, 2 * 10000 - 40 * 30)

    def test_slit(self):
        # The loop walks into the square and back along the same wall.
        loop = [(0, 0), (100, 0), (100, 50), (40, 50), (100, 50), (100, 100), (0, 100)]
        triangles, area2, signed2 = self.exact(*outline(loop))
        self.assertEqual((area2, signed2), (20000, 20000))

    def test_backwards_outline_is_still_covered_with_positive_triangles(self):
        points, point2 = outline(square(0, 0, 10, hole=True))
        triangles, area2, signed2 = self.exact(points, point2)
        self.assertEqual((len(triangles), area2, signed2), (2, 200, -200))


class DegenerateTest(Case):
    def test_no_area(self):
        for points, point2 in (outline([(0, 0), (10, 0)]), outline([(0, 0), (10, 10), (20, 20)]),
                               outline([(0, 0), (10, 0), (10, 5), (10, 0)]), outline([(3, 3), (3, 3), (3, 3)])):
            result = tri.triangulate(points, point2)
            self.assertEqual((result.triangles, result.flags), ([], {tri.EMPTY}))
            self.assertEqual(tri.verify(points, point2, []), ([], 0, 0))
            self.assertEqual(tri.evenodd_area2(points, point2), 0)

    def test_zero_length_wall(self):
        triangles, area2, _ = self.exact(*outline([(0, 0), (10, 0), (10, 0), (10, 10), (0, 10)]))
        self.assertEqual((len(triangles), area2), (2, 200))

    def test_crossing_walls_need_a_new_vertex(self):
        bow = [(0, 0), (10, 10), (10, 0), (0, 10)]             # the two diagonals cross at (5, 5)
        points, point2 = outline(bow)
        result = tri.triangulate(points, point2)
        self.assertIn(tri.CROSSING, result.flags)
        problems, area2, signed2 = tri.verify(points, point2, result.triangles)
        self.assertTrue(problems or area2 != tri.evenodd_area2(points, point2))
        self.assertEqual(tri.evenodd_area2(points, point2), 100)
        self.assertEqual(signed2, 0)

    def test_evenodd_area_with_a_crossing_off_the_grid(self):
        points, point2 = outline([(0, 0), (3, 0), (0, 2), (3, 3)])
        area = tri.evenodd_area2(points, point2)
        self.assertIsInstance(area, Fraction)
        # Walls (3,0)-(0,2) and (3,3)-(0,0) cross at (6/5, 6/5). The interior is
        # the triangles (0,0)(3,0)(6/5,6/5) and (0,2)(6/5,6/5)(3,3), each of
        # doubled area 18/5.
        self.assertEqual(area, Fraction(36, 5))


class RandomTest(Case):
    def star(self, rng, cx, cy, low, high, count):
        """A simple polygon around (cx, cy): one point in each of `count`
        equal sectors (count >= 5, so no two neighbours are 180 degrees
        apart and the centre sees every wall)."""
        step = 360 / count
        ring = []
        for i in range(count):
            a = (i + rng.random() * 0.9) * step
            r = rng.randint(low, high)
            ring.append((cx + round(r * math.cos(math.radians(a))), cy + round(r * math.sin(math.radians(a)))))
        return ring

    def test_random_polygons_with_a_hole(self):
        rng = random.Random(64)
        tested = 0
        for _ in range(60):
            # Points 600..1000 away, neighbours under 144 degrees apart: the
            # outline contains the disc of radius 600 * cos(72 degrees) = 185.
            rings = [self.star(rng, 0, 0, 600, 1000, rng.randint(5, 40))]
            if rng.random() < 0.7:
                rings.append(self.star(rng, rng.randint(-40, 40), rng.randint(-40, 40), 20, 90, rng.randint(5, 9))[::-1])
            points, point2 = outline(*rings)
            if len(set(points)) != len(points):
                continue
            tested += 1
            result = tri.triangulate(points, point2)
            self.assertEqual(result.flags, set(), points)
            problems, area2, _ = tri.verify(points, point2, result.triangles)
            self.assertEqual(problems, [], points)
            self.assertEqual(area2, tri.evenodd_area2(points, point2), points)
            self.assertEqual(len(result.triangles), len(points) - 2 + 2 * (len(rings) - 1))
        self.assertGreater(tested, 50)

    def test_result_does_not_depend_on_where_the_sector_is(self):
        points, point2 = outline(mapsynth.OUTER, mapsynth.HOLE)
        base = tri.triangulate(points, point2).triangles
        for dx, dy in ((-130816, 130560), (65536, -65536), (7, 11)):
            moved = [(x + dx, y + dy) for x, y in points]
            self.assertEqual(tri.triangulate(moved, point2).triangles, base)


class MotionTest(Case):
    def test_rigid_motion_keeps_a_triangulation_valid_and_reshaping_does_not(self):
        ell = [(0, 0), (200, 0), (200, 100), (100, 100), (100, 200), (0, 200)]
        points, point2 = outline(ell, square(20, 20, 30, hole=True))
        triangles = tri.triangulate(points, point2).triangles
        self.assertEqual(tri.verify(points, point2, triangles)[0], [])
        quarter_turn = [(5000 - y, -700 + x) for x, y in points]       # rotate, then translate
        problems, area2, signed2 = tri.verify(quarter_turn, point2, triangles)
        self.assertEqual((problems, area2), ([], signed2))
        sheared = [(x + 3 * y, y) for x, y in points]                  # affine, keeps orientation
        self.assertEqual(tri.verify(sheared, point2, triangles)[0], [])
        # Dragging the inner corner (100, 100) across the outline breaks it.
        reshaped = list(points)
        reshaped[3] = (300, 300)
        problems, area2, signed2 = tri.verify(reshaped, point2, triangles)
        self.assertTrue(problems or area2 != signed2)
        # Moving the hole alone (a neighbour sliding) breaks it as well.
        slid = points[:6] + [(x + 150, y) for x, y in points[6:]]
        problems, area2, signed2 = tri.verify(slid, point2, triangles)
        self.assertTrue(problems or area2 != signed2)
        self.assertEqual(tri.verify(slid, point2, tri.triangulate(slid, point2).triangles)[0], [])

    def test_thin(self):
        points = [(0, 0), (1000, 0), (500, 1), (500, 400)]
        self.assertTrue(tri.thin(points, (0, 1, 2)))
        self.assertFalse(tri.thin(points, (0, 1, 3)))


class VerifyTest(Case):
    def setUp(self):
        self.points, self.point2 = outline(mapsynth.OUTER, mapsynth.HOLE)
        self.good = tri.triangulate(self.points, self.point2).triangles

    def check(self, triangles):
        return tri.verify(self.points, self.point2, triangles)

    def test_a_missing_triangle_shows_in_the_area(self):
        problems, area2, signed2 = self.check(self.good[1:])
        self.assertEqual(problems, [])
        self.assertLess(area2, signed2)

    def test_a_turned_over_triangle(self):
        a, b, c = self.good[0]
        problems, _, _ = self.check([(a, c, b)] + self.good[1:])
        self.assertRegex(problems[0], 'is not positive')

    def test_a_triangle_over_the_hole(self):
        problems, _, _ = self.check(self.good + [(4, 7, 6)])
        self.assertTrue(any('centroid outside' in p for p in problems))

    def test_a_triangle_across_a_wall(self):
        points, point2 = outline(square(0, 0, 100), square(20, 30, 20, hole=True))
        problems, _, _ = tri.verify(points, point2, [(0, 1, 2), (0, 2, 3)])
        self.assertTrue(any('inside it or on its edge' in p for p in problems))
        self.assertTrue(any('crosses wall' in p for p in problems))

    def test_overlapping_triangles(self):
        problems, _, _ = self.check(self.good + [self.good[0]])
        self.assertTrue(any('already used in that direction' in p for p in problems))
        points, point2 = outline([(0, 0), (10, 0), (10, 10), (0, 10)])
        problems, _, _ = tri.verify(points, point2, [(0, 1, 2), (1, 2, 3)])
        self.assertTrue(any('cross' in p for p in problems))


class FanTest(Case):
    def test_convex_sector_fans_from_its_first_wall(self):
        points, point2 = outline(square(0, 0, 10))
        self.assertEqual(tri.fan_apex(points, point2), 0)
        self.assertEqual(tri.fan(point2, 0), [(0, 1, 2), (0, 2, 3)])

    def test_concave_sector_fans_from_the_first_wall_that_sees_all(self):
        dart = [(0, 0), (100, 50), (0, 100), (40, 50)]         # the tip (0, 0) does not see the far side
        points, point2 = outline(dart)
        apex = tri.fan_apex(points, point2)
        self.assertEqual(apex, 1)
        fan = tri.fan(point2, apex)
        self.assertEqual(fan, [(1, 2, 3), (1, 3, 0)])
        problems, area2, signed2 = tri.verify(points, point2, fan)
        self.assertEqual((problems, area2), ([], signed2))

    def test_no_fan(self):
        zigzag = [(0, 0), (100, 0), (100, 100), (60, 100), (60, 20), (40, 20), (40, 100), (0, 100)]
        self.assertIsNone(tri.fan_apex(*outline(zigzag)))
        self.assertIsNone(tri.fan_apex(*outline(mapsynth.OUTER, mapsynth.HOLE)))
        self.assertIsNone(tri.fan_apex(*outline([(0, 0), (10, 0), (10, 0), (10, 10), (0, 10)])))
        self.assertIsNone(tri.fan_apex(*outline([(0, 0), (10, 0)])))
        self.assertIsNone(tri.fan_apex(*outline(square(0, 0, 10, hole=True))))


class MapTest(Case):
    def test_outline_of_a_map_sector_is_relative_to_its_first_wall(self):
        bmap = mapsynth.two_rooms().map
        points, point2 = tri.outline(bmap, 1)
        self.assertEqual(points, mapsynth.INNER)
        self.assertEqual(point2, [1, 2, 3, 0])
        self.assertEqual(tri.loops(tri.outline(bmap, 0)[1]), [[0, 1, 2, 3], [4, 5, 6, 7]])
        self.assertEqual(len(self.exact(*tri.outline(bmap, 0))[0]), 8)

    def test_inside(self):
        points, point2 = outline(mapsynth.OUTER, mapsynth.HOLE)
        self.assertTrue(tri.inside(points, point2, 100, 100))
        self.assertFalse(tri.inside(points, point2, 500, 500))
        self.assertFalse(tri.inside(points, point2, -1, 100))
        self.assertTrue(tri.inside(points, point2, 1, 3070, 3))        # (1/3, 1023 + 1/3)
        self.assertFalse(tri.inside(points, point2, 1, 3073, 3))

    def test_command_runs_every_sector_of_an_extract(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as root:
            mapsynth.write_extract(root)
            out = pathlib.Path(root, 'out')
            text = io.StringIO()
            with contextlib.redirect_stdout(text):
                status = tri.main(['--root', root, '--out', str(out), '--draw', 'TWO:0'])
            rows = (out / 'triangulation-sectors.tsv').read_text().splitlines()
            picture = (out / 'sector-TWO-0.png').stat().st_size
        self.assertEqual(status, 0)
        self.assertIn('sectors 5, walls 28, loops 7, triangles 22', text.getvalue())
        self.assertIn('verified exact cover: 5 sectors; approximate because walls cross (an exact cover needs '
                      'a new vertex): 0; failures: 0', text.getvalue())
        self.assertIn('one-loop sectors that a fan from one wall covers: 3 (6 triangles)', text.getvalue())
        self.assertEqual(len(rows), 6)
        self.assertEqual(rows[1].split('\t')[:5], ['TWO', '0', '8', '2', '8'])
        self.assertGreater(picture, 100)


def _area2(poly):
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(poly, poly[1:] + poly[:1]))


def _clip(poly, a, b):
    """The part of convex polygon `poly` left of (or on) line a-b, exact."""
    out = []
    for p, q in zip(poly, poly[1:] + poly[:1]):
        sp, sq = tri.orient(a, b, p), tri.orient(a, b, q)
        if sp >= 0:
            out.append(p)
        if (sp > 0 > sq) or (sp < 0 < sq):
            t = Fraction(sp, sp - sq)
            out.append((p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1])))
    return out


class ConvexTest(unittest.TestCase):
    """convex_polygons, checked without its own reasoning: every polygon is
    convex and within the corner cap, and the exact area each polygon shares
    with each triangle shows that the polygons cover the triangles' cover
    and nothing else, once."""

    def merge(self, points, point2, most=10):
        triangles = tri.triangulate(points, point2).triangles
        polygons = tri.convex_polygons(points, triangles, most)
        corners = {i for t in triangles for i in t}
        for poly in polygons:
            at = [points[i] for i in poly]
            n = len(poly)
            self.assertTrue(3 <= n <= most, poly)
            self.assertEqual(len(set(at)), n, poly)
            self.assertLessEqual(set(poly), corners)
            turns = [tri.orient(at[k - 1], at[k], at[(k + 1) % n]) for k in range(n)]
            self.assertGreaterEqual(min(turns), 0, poly)
            self.assertGreater(turns[0], 0, poly)
            self.assertGreater(_area2(at), 0, poly)
        shared = [[0] * len(triangles) for _ in polygons]
        for p, poly in enumerate(polygons):
            for t, (a, b, c) in enumerate(triangles):
                piece = [points[i] for i in poly]
                for s, e in ((a, b), (b, c), (c, a)):
                    piece = _clip(piece, points[s], points[e])
                shared[p][t] = _area2(piece) if len(piece) >= 3 else 0
        for p, poly in enumerate(polygons):
            self.assertEqual(sum(shared[p]), _area2([points[i] for i in poly]), poly)
        for t, (a, b, c) in enumerate(triangles):
            self.assertEqual(sum(row[t] for row in shared), tri.orient(points[a], points[b], points[c]), (a, b, c))
        self.assertEqual(polygons, sorted(polygons))
        return triangles, polygons

    def test_l_shape(self):
        ell = [(0, 0), (200, 0), (200, 100), (100, 100), (100, 200), (0, 200)]
        triangles, polygons = self.merge(*outline(ell))
        self.assertEqual((len(triangles), len(polygons)), (4, 2))

    def test_square_with_a_hole(self):
        triangles, polygons = self.merge(*outline(mapsynth.OUTER, mapsynth.HOLE))
        self.assertEqual((len(triangles), len(polygons)), (8, 4))

    def test_nine_holes(self):
        holes = [square(100 + 200 * i, 100 + 200 * j, 100, hole=True) for i in range(3) for j in range(3)]
        triangles, polygons = self.merge(*outline(square(0, 0, 700), *holes))
        self.assertLess(len(polygons), len(triangles) // 2)

    def test_corners_on_a_straight_edge_stay(self):
        # A rectangle with four more points along its long sides: one polygon of 8 corners.
        ring = [(0, 0), (100, 0), (200, 0), (300, 0), (300, 50), (200, 50), (100, 50), (0, 50)]
        triangles, polygons = self.merge(*outline(ring))
        self.assertEqual((len(triangles), polygons), (6, [(0, 1, 2, 3, 4, 5, 6, 7)]))

    def test_the_corner_cap(self):
        ring = [(round(1000 * math.cos(2 * math.pi * k / 30)), round(1000 * math.sin(2 * math.pi * k / 30)))
                for k in range(30)]
        for most in (3, 4, 10):
            triangles, polygons = self.merge(*outline(ring), most=most)
            self.assertEqual(sum(len(p) - 2 for p in polygons), len(triangles))
            self.assertEqual(max(len(p) for p in polygons), most)
        self.assertLessEqual(len(polygons), 5)

    def test_synthetic_map_sectors(self):
        m = mapsynth.two_rooms()
        for sectnum in range(len(m.map.sectors)):
            self.merge(*tri.outline(m.map, sectnum))


if __name__ == '__main__':
    unittest.main()
