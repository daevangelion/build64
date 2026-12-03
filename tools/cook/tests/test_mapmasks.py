# SPDX-License-Identifier: MIT
import unittest

import numpy as np

from tools.cook import mapmasks, src_art, tilemask
from tools.cook.tests import mapsynth


def tile(num, anim=0, hole=True):
    """An 8 x 8 tile; `hole` makes one texel transparent. `anim` is the
    animation word (frames in bits 0..5, view type in bits 28..30)."""
    pixels = np.full((8, 8), 7, np.uint8)
    if hole:
        pixels[0, 0] = tilemask.TRANSPARENT
    return src_art.Tile(num, 8, 8, src_art.picanm(anim), pixels)


class Tiles:
    def __init__(self, *tiles):
        self.tiles = {t.num: t for t in tiles}

    def get(self, num):
        return self.tiles.get(num)


class MapMasksTest(unittest.TestCase):
    def setUp(self):
        # two_rooms: sprite tiles 31, 32, 0, 30; wall 9 is masked and two-sided with overpicnum 40.
        self.map = mapsynth.two_rooms().map
        self.tiles = Tiles(
            tile(30, hole=False),                               # opaque: no mask
            tile(31, anim=1 | (1 << 28)),                       # 2 frames, 5 views: 31, 32, 33, ..., 40
            *[tile(n) for n in range(32, 40)],
            tile(40, anim=2 | (2 << 28)),                       # masked wall: 3 frames, views not followed
            tile(41), tile(42), tile(43),
        )                                                       # tile 0 is not defined

    def test_set_follows_frames_and_views_of_sprites_and_frames_of_walls(self):
        self.assertEqual(mapmasks.mask_tiles(self.map, self.tiles), set(range(30, 43)))

    def test_one_way_and_one_sided_walls(self):
        walls = self.map.walls
        walls[9] = walls[9]._replace(cstat=0x0020)              # one-way counts like masked
        walls[0] = walls[0]._replace(cstat=0x0010, overpicnum=43)   # one-sided: nothing is drawn
        self.assertEqual(mapmasks.mask_tiles(self.map, self.tiles), set(range(30, 43)))
        walls[9] = walls[9]._replace(cstat=0)
        self.assertEqual(mapmasks.mask_tiles(self.map, self.tiles), set(range(30, 41)))

    def test_bytes_are_the_sum_over_tiles_with_a_transparent_texel(self):
        row = mapmasks.measure(self.map, self.tiles)
        one = tilemask.sizes(tile(1).pixels)
        self.assertEqual((row['tiles'], row['masked']), (13, 12))
        self.assertEqual(row['bitmap'], 12 * 8)
        for name in tilemask.ENCODINGS:
            self.assertEqual(row[name], 12 * one[name])

    def test_summary(self):
        rows = [('A', {'best': 5}), ('B', {'best': 9}), ('C', {'best': 1})]
        self.assertEqual(mapmasks.summary(rows), {'best': (1, 5, 9, 'B')})


if __name__ == '__main__':
    unittest.main()
