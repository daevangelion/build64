# SPDX-License-Identifier: MIT
"""The colour transparent texels take under the RDP's filter (n64-tiles.md
3), on synthetic palettes and tiles made here."""
import struct
import unittest

import numpy as np

from tools.cook import n64_tiles, rdp, tilefmt
from tools.cook.tests.test_tilefmt import LOOKS


def block(index, size=16, at=4, side=8):
    """A transparent tile with one opaque square of one index."""
    pixels = np.full((size, size), 255, np.uint8)
    pixels[at:at + side, at:at + side] = index
    return pixels


class BleedTest(unittest.TestCase):
    def test_ci4_takes_its_outline_colour(self):
        pixels = block(100)
        pixels[6:10, 6:10] = 30                      # an inner colour that touches no transparent texel
        cooked = n64_tiles.cook_tile(pixels, LOOKS, (0, 1))
        self.assertEqual(cooked.fmt, n64_tiles.FMT_CI4)
        self.assertEqual(cooked.flags, n64_tiles.FLAG_MASKED)
        self.assertEqual(cooked.pieces[0][0], 100)   # index map entry 0: the transparent code's colour
        self.assertAlmostEqual(cooked.fringe, 0.0)

    def test_outline_of_two_far_colours_stays_point_sampled(self):
        pixels = block(3)
        pixels[4:12, 4] = 63                         # white left edge, black elsewhere
        cooked = n64_tiles.cook_tile(pixels, LOOKS)
        self.assertGreater(cooked.fringe, n64_tiles.FRINGE_LIMIT)
        self.assertTrue(cooked.flags & n64_tiles.FLAG_POINT)

    def test_ci8_head(self):
        pixels = np.full((24, 40), 255, np.uint8)
        pixels[2:22, 2:38] = np.random.default_rng(5).choice(np.arange(192, 255, dtype=np.uint8), (20, 36))
        cooked = n64_tiles.cook_tile(pixels, LOOKS)
        self.assertEqual(cooked.fmt, n64_tiles.FMT_CI8)
        head, rows = cooked.pieces[0][:n64_tiles.HEAD], cooked.pieces[0][n64_tiles.HEAD:]
        self.assertLess(head[0], 255)
        self.assertEqual(head[1:8], bytes(7))
        self.assertEqual(n64_tiles.RECT.unpack(head[8:16]), (1, 1, 39, 23))   # opaque 2..37 x 2..21, one texel more
        self.assertEqual(rows[:rdp.pitch("CI8", 40) * 24], rdp.pack("CI8", pixels))
        self.assertEqual(cooked.rows, n64_tiles.piece_rows(n64_tiles.FMT_CI8, 40))

    def test_ci4_piece_rectangles(self):
        # 200 x 40 CI4: pitch 104, 19 rows a piece, 3 pieces; opaque texels only in rows 5..8 and 30..31
        pixels = np.full((40, 200), 255, np.uint8)
        pixels[5:9, 10:20] = 100
        pixels[30:32, 150:199] = 30
        cooked = n64_tiles.cook_tile(pixels, LOOKS)
        self.assertEqual(cooked.fmt, n64_tiles.FMT_CI4)
        self.assertEqual(cooked.rows, 19)
        rects = [n64_tiles.RECT.unpack(p[16:24]) for p in cooked.pieces]
        self.assertEqual(rects, [(9, 4, 21, 10),          # rows 0..18: opaque 10..19 x 5..8, one texel more each side
                                 (149, 29, 200, 33),      # rows 19..37: opaque 150..198 x 30..31, clipped to the width
                                 (0, 0, 0, 0)])           # rows 38..39: nothing to draw
        for p in cooked.pieces:
            self.assertEqual(p[24:32], bytes(8))
        codes, _ = rdp.unpack("CI4", cooked.pieces[0][n64_tiles.RECT_HEAD:n64_tiles.RECT_HEAD + 19 * 104], 200, 19)
        self.assertEqual(int(codes[0, 0]), 0)                   # texels start after the 32-byte head
        self.assertNotEqual(int(codes[5, 10]), 0)
        self.assertEqual(int(codes[5, 10]), int(codes[8, 19]))

    def test_piece_rectangles_hold_every_opaque_texel(self):
        rng = np.random.default_rng(9)
        opaque = rng.random((70, 33)) < 0.02
        for k, rect in enumerate(n64_tiles.piece_rects(opaque, 16)):
            x0, y0, x1, y1 = n64_tiles.RECT.unpack(rect)
            band = np.zeros_like(opaque)
            band[16 * k:16 * k + 16] = True
            inside = np.zeros_like(opaque)
            inside[y0:y1, x0:x1] = True
            self.assertFalse(np.any(opaque & band & ~inside))
            self.assertTrue(y0 >= 16 * k and y1 <= min(70, 16 * k + 16) or (x0, y0, x1, y1) == (0, 0, 0, 0))

    def test_surface_neighbours_wrap(self):
        # Column 0 is transparent between red (column 1) and, wrapping, grey (column 7).
        pixels = np.full((16, 8), 255, np.uint8)
        pixels[:, 1], pixels[:, 7] = 100, 30
        opaque = pixels != 255
        shown = {0: LOOKS[0].shown_lab[pixels]}
        _, sprite = n64_tiles._bleed(opaque, shown, LOOKS, (0,), False)
        _, surface = n64_tiles._bleed(opaque, shown, LOOKS, (0,), True)
        self.assertNotAlmostEqual(sprite, surface)
        cooked = n64_tiles.cook_surface(pixels, LOOKS, intensity=False)
        self.assertTrue(cooked.flags & n64_tiles.FLAG_MASKED)
        self.assertAlmostEqual(cooked.fringe, surface)

    def test_opaque_tiles_have_no_head(self):
        pixels = np.random.default_rng(2).choice(np.arange(192, 255, dtype=np.uint8), (16, 16))
        cooked = n64_tiles.cook_tile(pixels, LOOKS)
        self.assertEqual(cooked.flags & (n64_tiles.FLAG_MASKED | n64_tiles.FLAG_POINT), 0)
        if cooked.fmt == n64_tiles.FMT_CI8:
            self.assertEqual(cooked.pieces[0][:256], rdp.pack("CI8", pixels)[:256])

    def test_animation_shares_point_in_directory(self):
        item = (0, n64_tiles.cook_tile(block(100), LOOKS))
        out = n64_tiles.directory(3, {0: item, 1: item, 2: item}, 0, point={1, 2})
        flags = [out[16 + 8 * k] & 15 for k in range(3)]
        self.assertEqual(flags, [n64_tiles.FLAG_MASKED, n64_tiles.FLAG_MASKED | n64_tiles.FLAG_POINT,
                                 n64_tiles.FLAG_MASKED | n64_tiles.FLAG_POINT])

    def test_half_directory_names_its_halved_entries(self):
        """n64-tiles.md 6: the HALF bitmap after the second-entry table, bit 1
        of a halved second entry's row; a full directory has neither."""
        item = (0, n64_tiles.cook_tile(block(100), LOOKS))
        entries = {k: item for k in range(10)}
        full = n64_tiles.directory(10, entries, 0, {3: item})
        half = n64_tiles.directory(10, entries, 0, {3: item}, halved=({0, 9}, {3}))
        table = 16 + 8 * 10
        self.assertEqual(full[:table + 8 + 12], half[:table + 8 + 2] + full[table + 8 + 2:table + 8 + 12])
        self.assertEqual(struct.unpack_from(">H", half, table + 8 + 2)[0], n64_tiles.SECOND_HALF)
        self.assertEqual(struct.unpack_from(">H", full, table + 8 + 2)[0], 0)
        self.assertEqual(half[table + 8 + 12:table + 8 + 14], bytes([1, 2]))
        self.assertEqual(len(full) % 16, 0)
        self.assertEqual(len(half) % 16, 0)


class BrightnessTest(unittest.TestCase):
    """TPAL's per-level vertex colours (n64-tiles.md 3) on a synthetic lookup."""

    class Colours:
        def __init__(self):
            rng = np.random.default_rng(4)
            self.base = rng.integers(0, 256, (256, 3)).astype(np.uint8)
            # row s: every index darkened by 1 - s/64, except that blue keeps half of what it loses
            shown = self.base.astype(np.float64)
            rows = []
            for s in range(64):
                want = shown * (1 - s / 64)
                want[:, 2] = shown[:, 2] * (1 - s / 128)
                rows.append(np.argmin(((want[:, None, :] - shown[None, :, :]) ** 2).sum(axis=2), axis=1))
            rows[63] = np.argmin(shown.sum(axis=1)).repeat(256)
            self.lookups = {0: rows}

    def test_levels_follow_the_table_per_channel(self):
        colours = self.Colours()
        weights = np.ones(256)
        rgb = n64_tiles.brightness(colours, 0, weights).astype(np.float64)
        self.assertEqual(rgb.shape, (64, 3))
        np.testing.assert_array_equal(rgb[0], [248, 248, 248])
        self.assertLess(abs(rgb[32, 0] / 248 - 0.5), 0.06)
        self.assertLess(abs(rgb[32, 2] / 248 - 0.75), 0.06)
        self.assertTrue(np.all(np.diff(rgb[:, 0]) <= 6))

    def test_section_layout(self):
        colours = self.Colours()
        water = colours.base // 2
        bases = {0: colours.base, 3: water, 4: colours.base.copy(), 2: np.minimum(colours.base + 40, 255)}
        colours.base_of = bases.__getitem__
        colours.palette_ids = {k: str(k) for k in bases}
        out = n64_tiles.palettes(colours, np.ones(256), count=2, bases=(0, 3))
        self.assertEqual(len(out), 16 + 80 + 4 * 2 + 256 * 2 + 512 * 2 * 2)
        self.assertEqual(out[4:8], n64_tiles.VERSION.to_bytes(4, "big"))
        self.assertEqual(out[12:16], (2).to_bytes(4, "big"))
        self.assertEqual(list(out[16:32]), [0, 0, 0, 1] + [0] * 12)   # unlisted base palettes draw variant 0
        rect = np.frombuffer(out[32:96], np.uint8).reshape(16, 4)
        self.assertEqual(rect[[0, 1, 3, 4, 5]].tolist(), [[0] * 4] * 5)   # cooked, absent, or equal to 0: none
        self.assertGreater(rect[2, 3], 0)                                 # 2 differs: a fitted rectangle
        levels = np.frombuffer(out[96 + 8:96 + 8 + 512], np.uint8).reshape(2, 64, 4)
        np.testing.assert_array_equal(levels[0], levels[1])     # a lookup the game lacks repeats lookup 0
        np.testing.assert_array_equal(levels[0, :, 3], 255)   # the vertex alpha
        tluts = np.frombuffer(out[96 + 8 + 512:], ">u2").reshape(2, 2, 256)
        rows0 = colours.lookups[0][0]
        for variant, base in enumerate((colours.base, water)):
            want = n64_tiles.colour.rgba5551(n64_tiles.colour.to5(base[rows0])).astype(np.uint16)
            want[255] &= 0xFFFE
            np.testing.assert_array_equal(tluts[variant, 0], want)   # entry = base[lookup row 0[index]]
            np.testing.assert_array_equal(tluts[variant, 1], want)
        self.assertFalse(np.array_equal(tluts[0, 0], tluts[1, 0]))


if __name__ == "__main__":
    unittest.main()
