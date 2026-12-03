# SPDX-License-Identifier: MIT
"""Texel mask sections (docs/formats/n64-masks.md) on synthetic tiles."""
import struct
import unittest
from types import SimpleNamespace

import numpy as np

from tools.cook import n64_masks


def tile(pixels):
    p = np.asarray(pixels, np.uint8)
    return SimpleNamespace(width=p.shape[1], height=p.shape[0], pixels=p)


class MasksTest(unittest.TestCase):
    def test_sections(self):
        holes = np.zeros((3, 5), np.uint8)
        holes[1, 2] = 255           # texel x=2, y=1 of a 5x3 tile: bit 2*3+1 = 7
        holes[2, 4] = 255           # x=4, y=2: bit 14
        tiles = {0: tile(np.zeros((2, 2))), 2: tile(np.full((4, 4), 255)), 3: tile(holes), 5: tile(holes)}
        other = np.zeros((2, 4), np.uint8)
        other[0, 0] = 255           # x=0, y=0: bit 0, a bitmap only the second set has
        made, stats = n64_masks.sections([{1: tile(holes)}, tiles | {6: tile(other)}])
        self.assertEqual(sorted(made), [20, 21, 22])
        first, directory, bits = made[20], made[22], made[21]
        self.assertEqual(struct.unpack_from(">4sIII", first), (b"B64K", 2, 2, 16 + 3))
        self.assertEqual(struct.unpack_from(">2I", first, 16), (0, 16))
        self.assertEqual(struct.unpack_from(">4sIII", directory), (b"B64K", 2, 7, 16 + 3))
        # The first set's bitmap serves both of the second set's holed tiles.
        self.assertEqual(struct.unpack_from(">7I", directory, 16), (0, 0, 1, 16, 0, 16, 18))
        self.assertEqual(struct.unpack_from(">4sIII", bits), (b"B64B", 2, 19, 2))
        self.assertEqual(bits[16:19], bytes([0x80, 0x40, 0x01]))
        self.assertEqual(len(directory) % 16, 0)
        self.assertEqual(len(bits) % 16, 0)
        self.assertEqual((stats[0]["bitmaps"], stats[0]["shared"]), (1, 0))
        s = stats[1]
        self.assertEqual((s["opaque"], s["transparent"], s["bitmaps"], s["shared"]), (1, 1, 1, 2))
        self.assertEqual(stats["bits"], {"bitmaps": 2, "bits_bytes": 32})

    def test_column_order(self):
        rng = np.random.default_rng(7)
        pixels = np.where(rng.random((13, 9)) < 0.4, 255, 3).astype(np.uint8)
        packed = n64_masks.mask_bits(pixels)
        for x in range(9):
            for y in range(13):
                bit = x * 13 + y
                self.assertEqual((packed[bit >> 3] >> (bit & 7)) & 1, int(pixels[y, x] == 255))


if __name__ == "__main__":
    unittest.main()
