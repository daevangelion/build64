# SPDX-License-Identifier: MIT
"""Core section polygons (n64-map.md section 1) on a synthetic map: the
layout the loader (engine/res/map.c) checks."""
import struct
import unittest

from tools.cook import blood_map, n64_map, triangulate
from tools.cook.tests import mapsynth


def _pad16(n):
    return n + (-n % 16)


class CoreTest(unittest.TestCase):
    def test_polygons(self):
        m = blood_map.read(blood_map.encode(mapsynth.two_rooms()), "synthetic")
        data, sizes = n64_map.core(m, n64_map.Usage())
        head = struct.unpack_from(">4s11I5i8I16h3I", data)
        self.assertEqual(head[:4], (b"B64M", 4, len(data), 0))
        # offsets: sectors, walls, sprites, first polygons, polygons, (entries), tiles, (count)
        sectors, first_at, polygons_at, entries, tiles_at = head[17], head[20], head[21], head[22], head[23]
        polycount = head[-1]
        bm = m.map
        self.assertEqual((polycount, entries), (sizes["polygons"], sizes["polygon_entries"]))
        self.assertEqual(polygons_at, first_at + _pad16(2 * (len(bm.sectors) + 1)))
        self.assertEqual(tiles_at, polygons_at + _pad16(entries))
        self.assertEqual(sectors, 144)
        first = struct.unpack_from(f">{len(bm.sectors) + 1}H", data, first_at)
        stream = data[polygons_at:polygons_at + entries]
        self.assertEqual((first[0], first[-1]), (0, entries))
        count = triangles = 0
        for s, sector in enumerate(bm.sectors):
            at, got = first[s], []
            while at < first[s + 1]:
                n = stream[at]
                self.assertTrue(3 <= n <= n64_map.POLYGON_MOST)
                got.append(tuple(stream[at + 1:at + 1 + n]))
                self.assertLess(max(got[-1]), sector.wallnum)
                at += n + 1
            self.assertEqual(at, first[s + 1])
            points, point2 = triangulate.outline(bm, s)
            tris = triangulate.triangulate(points, point2).triangles
            self.assertEqual(got, triangulate.convex_polygons(points, tris, n64_map.POLYGON_MOST))
            count += len(got)
            triangles += len(tris)
        self.assertEqual((count, triangles), (polycount, sizes["triangles"]))
        self.assertLess(count, triangles)


if __name__ == "__main__":
    unittest.main()
