# SPDX-License-Identifier: MIT
"""Voxel model impostors (docs/formats/n64-models.md) on synthetic KVX
models made here."""
import math
import struct
import unittest

import numpy as np

from tools.cook import n64_models, n64_tiles, src_kvx
from tools.cook.strict import SourceError
from tools.cook.tests.test_tilefmt import LOOKS

E = src_kvx.EMPTY


def model(voxels, pivot=None):
    """A parsed model of an (x, y, z) grid; pivot in voxels (default the centre)."""
    voxels = np.asarray(voxels, np.int16)
    data = bytearray(src_kvx.build(voxels))
    if pivot is not None:
        struct.pack_into("<3i", data, 4 + 12, *(round(p * 256) for p in pivot))
    return src_kvx.parse(bytes(data), "synthetic")


def marked():
    """4 x 6 x 3: grey everywhere, with colour 10 on the column x = 3, y = 0,
    colour 20 on x = 0, y = 5 and colour 30 on the voxel (1, 2, 0) only
    (the top row of the middle)."""
    v = np.full((4, 6, 3), 40, np.int16)
    v[3, 0, :] = 10
    v[0, 5, :] = 20
    v[1:3, 1:5, 0] = E
    v[1, 2, 0] = 30
    return v


class RenderTest(unittest.TestCase):
    def test_view_0_looks_along_y_with_x_to_the_left(self):
        pixels, anchor = n64_models.render(model(marked()).mips[0], 0)
        self.assertEqual(pixels.shape, (3, 4))           # zsiz rows, xsiz columns
        self.assertEqual(anchor, 2.0)                    # pivot (2, 3): two voxels of X on each side
        self.assertTrue(np.all(pixels[:, 0] == 10))      # left column: largest X; nearest: Y = 0
        self.assertTrue(np.all(pixels[:, 3] == 40))      # X = 0 at Y = 0 is grey (colour 20 is behind)

    def test_view_4_looks_back(self):
        pixels, _ = n64_models.render(model(marked()).mips[0], 4)
        self.assertTrue(np.all(pixels[:, 0] == 20))      # left: X = 0; nearest: Y = 5
        self.assertTrue(np.all(pixels[:, 3] == 40))

    def test_view_2_looks_along_minus_x(self):
        pixels, anchor = n64_models.render(model(marked()).mips[0], 2)
        self.assertEqual(pixels.shape, (3, 6))
        self.assertEqual(anchor, 3.0)
        self.assertTrue(np.all(pixels[:, 5] == 10))      # right: Y = 0; nearest: X = 3
        self.assertTrue(np.all(pixels[:, 0] == 40))      # Y = 5 at X = 3 is grey

    def test_hole_shows_the_voxel_behind(self):
        # The top row looking down the hollow middle along +Y from view 0:
        # the ray at X = 1 meets (1, 0, 0) grey first; with that voxel
        # removed it reaches (1, 2, 0), colour 30.
        v = marked()
        v[1, 0, 0] = E
        pixels, _ = n64_models.render(model(v).mips[0], 0)
        self.assertEqual(pixels[0, 2], 30)               # column of X = 1 (right = -X: X = 3 is column 0)

    def test_empty_texels_are_transparent(self):
        v = np.full((3, 3, 4), E, np.int16)
        v[1, 1, 1:3] = 7
        pixels, _ = n64_models.render(model(v).mips[0], 0)
        self.assertEqual(int(np.count_nonzero(pixels != n64_tiles.TRANSPARENT)), 2)
        self.assertEqual(pixels[1, 1], 7)

    def test_diagonal_width_and_pivot(self):
        m = model(marked(), pivot=(1.0, 4.5, 1.5)).mips[0]
        for k in (1, 3, 5, 7):
            pixels, anchor = n64_models.render(m, k)
            d, r = n64_models.axes(k)
            corners = np.array([(x, y) for x in (0, 4) for y in (0, 6)], float) - (1.0, 4.5)
            u = corners @ r
            self.assertEqual(pixels.shape[1], math.ceil(u.max() - u.min() - 1e-9))
            self.assertAlmostEqual(anchor, -u.min())
            self.assertAlmostEqual(float(np.hypot(*d)), 1.0)
            self.assertAlmostEqual(float(d @ r), 0.0)
        _, anchor = n64_models.render(m, 0)
        self.assertEqual(anchor, 3.0)                    # right = -X: 4 - 1 voxels left of the pivot

    def test_axes_turn_with_k(self):
        # Direction k is the model-relative angle k * 256: +Y at 0, -X at 512, -Y at 1024, +X at 1536
        # (angles grow toward the sprite's right, -L, as Build's with y down).
        for k, want in ((0, (0, 1)), (2, (-1, 0)), (4, (0, -1)), (6, (1, 0))):
            d, _ = n64_models.axes(k)
            self.assertEqual(tuple(d), want)


class SectionTest(unittest.TestCase):
    def cook(self, models, tile_map):
        store = n64_tiles.Store(LOOKS)
        data, report = n64_models.section(models, tile_map, store)
        return data, report, store

    def test_layout(self):
        tile_map = np.full(4096, -1, np.int16)
        tile_map[900] = 2
        tile_map[30] = 0
        data, report, store = self.cook({0: model(marked()), 2: model(marked(), pivot=(1, 1, 0.5))}, tile_map)
        self.assertEqual(len(data) % 16, 0)
        self.assertEqual(len(data), 16 + 16 + 3 * n64_models.RECORD_BYTES)
        count, tiles, records = n64_models.parse(data)
        self.assertEqual((count, tiles), (3, {30: 0, 900: 2}))
        self.assertEqual(records[1]["rows"], 0)                         # no model 1: a zero record
        self.assertTrue(all(v["word"] == 0 for v in records[1]["views"]))
        r = records[2]
        self.assertEqual((r["rows"], r["middle16"], r["middle_foot16"], r["grid"]), (3, 24, 32, (4, 6)))
        self.assertEqual([v["width"] for v in r["views"][::2]], [4, 6, 4, 6])
        self.assertEqual(r["views"][0]["anchor16"], 48)                 # (4 - 1) * 16
        self.assertEqual(report["views"], 16)
        # Each view is the store's sprite version of its picture: the entry names its pieces.
        for k, view in enumerate(records[0]["views"]):
            pixels, _ = n64_models.render(model(marked()).mips[0], k)
            offset, cooked = store.add(pixels)
            self.assertEqual(view["word"] & 0xffffff, offset // 16)
            self.assertEqual(view["word"] >> 28, cooked.fmt)
            self.assertIn(cooked.fmt, (n64_tiles.FMT_CI4, n64_tiles.FMT_CI8))
            self.assertEqual((view["word"] >> 24) & 15, cooked.flags)
            self.assertEqual(view["average"], cooked.average)

    def test_half_section_halves_views_over_32(self):
        """n64-tiles.md 6: a view wider or higher than 32 texels is stored
        halved with its size codes; the width field and rows stay the view's."""
        tile_map = np.full(64, -1, np.int16)
        tile_map[5] = 0
        tall = np.full((6, 6, 40), 40, np.int16)
        tall[0, :, :] = 10
        store = n64_tiles.Store(LOOKS)
        data, _, half = n64_models.section({0: model(tall)}, tile_map, store, half=LOOKS[0])
        self.assertEqual(len(half), len(data))
        _, _, full_records = n64_models.parse(data)
        _, _, half_records = n64_models.parse(half)
        self.assertEqual(full_records[0]["rows"], half_records[0]["rows"])
        for f, h in zip(full_records[0]["views"], half_records[0]["views"]):
            self.assertEqual(f["width"], h["width"])
            self.assertNotEqual(f["word"], h["word"])
        view = half[16 + 16 + n64_models.MODEL.size:]              # model 0's view 0: 6 wide, 40 rows
        self.assertEqual(view[6:8], bytes([n64_tiles.size_code(3, 6), n64_tiles.size_code(20, 40)]))
        self.assertEqual(data[16 + 16 + n64_models.MODEL.size + 6:][:2], bytes(2))

    def test_refusals(self):
        tile_map = np.full(4096, -1, np.int16)
        tile_map[5] = 3
        with self.assertRaises(SourceError):
            self.cook({0: model(marked())}, tile_map)                 # voxel.dat names a missing model
        v = marked()
        v[0, 0, 0] = 255
        with self.assertRaises(SourceError):
            self.cook({0: model(v)}, np.full(4096, -1, np.int16))    # colour 255 would be transparent


if __name__ == "__main__":
    unittest.main()
