# SPDX-License-Identifier: MIT
"""The fire generator of blood-view.md 3.5 on synthetic colour tables: the
heat buffer depends only on the two generators, so the spec's heat facts and
test vectors are checked without game data."""
import unittest
from types import SimpleNamespace

import numpy as np

from tools.cook.blood import fire
from tools.cook.strict import SourceError

IDENTITY = np.arange(256, dtype=np.uint8)


def fake_extract(clu):
    return SimpleNamespace(colours=lambda: SimpleNamespace(clu={} if clu is None else {"RFIRE": clu}))


def in_place_step(heat, seed_row):
    """The step rule written literally: seed rows 132..134, then update cells
    in increasing linear index in place."""
    h = [int(v) for v in heat]
    for row in range(132, 135):
        h[128 * row:128 * row + 128] = [int(v) for v in seed_row]
    cool = fire.cooling()
    for p in range(132 * 128):
        a = h[p + 127] + h[p + 128] + h[p + 129] + h[p + 256]
        if h[p + 256] > 96:
            a = (a + h[p + 255] + h[p + 256] + h[p + 257] + h[p + 384]) >> 1
        h[p] = int(cool[a])
    return np.array(h, np.uint8)


def heat(cells):
    out = np.zeros(fire.ROWS * fire.SIZE, np.uint8)
    for (row, col), value in cells.items():
        out[128 * row + col] = value
    return out


def grid(buffer):
    return buffer.reshape(fire.ROWS, fire.SIZE)


class FireTest(unittest.TestCase):
    def test_view_picks(self):
        view = fire.ViewRandom()
        picks = [view.pick() for _ in range(132)]
        self.assertEqual(picks[:35], [2, 4, 8] + [0] * 28 + [5, 10, 4, 13])
        self.assertEqual(picks[100:], [11, 6, 12, 13, 10, 1, 2, 1, 2, 4, 13, 15, 11, 6, 12, 13, 10, 1, 2, 1, 2, 1,
                                       7, 14, 9, 7, 14, 12, 8, 5, 10, 1])

    def test_seed_table(self):
        seeds = fire.seed_table()
        self.assertEqual((seeds.shape, seeds.dtype), ((16, 128), np.uint8))
        self.assertEqual(seeds[0, :8].tolist(), [218, 218, 2, 2, 121, 121, 152, 152])
        self.assertEqual(seeds[15, 124:].tolist(), [13, 13, 44, 44])
        self.assertTrue(np.array_equal(seeds[:, 0::2], seeds[:, 1::2]))

    def test_cooling_table(self):
        cool = fire.cooling()
        self.assertEqual(len(cool), 1024)
        self.assertEqual(cool[:10].tolist(), [0] * 10)
        self.assertEqual(cool[10:15].tolist(), [1, 1, 1, 1, 2])
        self.assertEqual(int(cool[1023]), 254)

    def test_step_equals_in_place_rule(self):
        rng = np.random.default_rng(2342)
        buffer = rng.integers(0, 256, fire.ROWS * fire.SIZE).astype(np.uint8)
        seed_row = rng.integers(0, 256, 128).astype(np.uint8)
        self.assertTrue(np.array_equal(fire.step(buffer, seed_row), in_place_step(buffer, seed_row)))

    def test_neighbours_wrap_by_linear_index(self):
        zero = np.zeros(128, np.uint8)
        got = grid(fire.step(heat({(20, 127): 40}), zero))
        # Read as the left cell of column 0 in its own row, the middle cell of
        # row 19, the right cell of row 19 column 126, the cell two rows below.
        lit = {(20, 0), (19, 127), (19, 126), (18, 127)}
        self.assertEqual({(int(r), int(c)) for r, c in zip(*np.nonzero(got[:132]))}, lit)
        self.assertTrue(all(got[r, c] == fire.cooling()[40] for r, c in lit))
        got = grid(fire.step(heat({(20, 0): 40}), zero))
        self.assertEqual(got[18, 127], fire.cooling()[40])   # right cell of column 127: column 0 two rows below

    def test_hot_cell_two_rows_below_adds_the_next_row(self):
        zero = np.zeros(128, np.uint8)
        cool = fire.cooling()
        self.assertEqual(grid(fire.step(heat({(22, 5): 96, (23, 5): 100}), zero))[20, 5], cool[96])
        self.assertEqual(grid(fire.step(heat({(22, 5): 97, (23, 5): 100}), zero))[20, 5], cool[(97 + 97 + 100) >> 1])

    def test_step_seeds_the_bottom_rows(self):
        row = np.arange(128, dtype=np.uint8)
        got = grid(fire.step(np.zeros(fire.ROWS * fire.SIZE, np.uint8), row))
        self.assertTrue(all(np.array_equal(got[r], row) for r in (132, 133, 134)))

    def test_heat_statistics_after_start_up(self):
        # blood-view.md 3.5: mean heat by row over 4000 steps after start-up,
        # hottest cell 208.
        gen = fire.Fire()
        for _ in range(fire.STARTUP_STEPS):
            gen.step()
        total, hottest = np.zeros(128 * 128), 0
        for _ in range(4000):
            gen.step()
            shown = gen.heat[:128 * 128]
            total += shown
            hottest = max(hottest, int(shown.max()))
        rows = (total / 4000).reshape(128, 128).mean(axis=1)
        self.assertEqual([round(float(rows[r]), 1) for r in (32, 56, 80, 104, 127)], [0.7, 30.6, 66.6, 99.4, 124.2])
        self.assertEqual(hottest, 208)

    def test_frames(self):
        got = fire.frames_with(IDENTITY, 3)
        self.assertEqual(len(got), 3)
        self.assertTrue(all(f.shape == (128, 128) and f.dtype == np.uint8 for f in got))
        self.assertTrue(all(np.array_equal(a, b) for a, b in zip(got, fire.frames_with(IDENTITY, 3))))
        manual, view, seeds = np.zeros(fire.ROWS * fire.SIZE, np.uint8), fire.ViewRandom(), fire.seed_table()
        for _ in range(100):
            manual = fire.step(manual, seeds[view.pick()])
        self.assertTrue(np.array_equal(got[0], manual[:128 * 128].reshape(128, 128)))     # [row, column]
        self.assertTrue(np.array_equal(got[1], fire.frames_with(IDENTITY, 1, start=101)[0]))
        self.assertTrue(np.array_equal(got[0], fire.frames_with(IDENTITY, 1, start=100)[0]))
        self.assertFalse(np.array_equal(got[0], fire.frames_with(IDENTITY, 1, start=99)[0]))
        inverse = (255 - IDENTITY).astype(np.uint8)
        self.assertTrue(np.array_equal(fire.frames_with(inverse, 1)[0], 255 - got[0]))
        self.assertEqual(fire.frames_with(IDENTITY, 0), [])

    def test_colour_table_is_checked(self):
        with self.assertRaises(SourceError):
            fire.frames(fake_extract(IDENTITY), 1)
        with self.assertRaises(SourceError):
            fire.frames(fake_extract(None), 1)


if __name__ == "__main__":
    unittest.main()
