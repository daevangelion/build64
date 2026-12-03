# SPDX-License-Identifier: MIT
"""Tile format stage against synthetic palettes and tiles made here."""
import unittest

import numpy as np

from tools.cook import colour, rdp, src_art, tilefmt, tilemask, tilescale
from tools.cook.blood import tiles as blood_tiles


def palette():
    """0-63 greys, 64-127 black-to-red, 128-191 green-to-yellow, 192-254 scattered colours."""
    rgb = np.zeros((256, 3), np.uint8)
    step = np.arange(64) * 4 + 3
    rgb[0:64] = step[:, None]
    rgb[64:128, 0] = step
    rgb[128:192, 0] = step
    rgb[128:192, 1] = 200
    rgb[192:255] = np.random.default_rng(7).integers(0, 256, (63, 3))
    return rgb


def swapped(rgb):
    """A palette swap: the red ramp becomes a blue ramp, everything else stays."""
    out = rgb.copy()
    out[64:128] = rgb[64:128][:, ::-1]
    return out


LOOKS = {0: tilefmt.Lookup(palette()), 1: tilefmt.Lookup(swapped(palette()))}


def tile(indices, shape, transparent=0.0, seed=3):
    rng = np.random.default_rng(seed)
    pixels = rng.choice(np.asarray(indices, np.uint8), size=shape)
    if transparent:
        pixels[rng.random(shape) < transparent] = 255
    return pixels


def fits_for(pixels, **kw):
    return tilefmt.analyse(np.bincount(pixels.ravel(), minlength=256), LOOKS, **kw)


class ColourTest(unittest.TestCase):
    def test_lab_and_five_bit(self):
        lab = colour.srgb_to_lab(np.array([[255, 255, 255], [0, 0, 0], [255, 0, 0]]))
        self.assertTrue(np.allclose(lab[0], (100, 0, 0), atol=0.02))
        self.assertTrue(np.allclose(lab[1], (0, 0, 0), atol=1e-9))
        self.assertTrue(np.allclose(lab[2], (53.24, 80.09, 67.20), atol=0.05))
        rgb = np.array([[12, 200, 77], [255, 255, 255], [3, 3, 3]])
        self.assertTrue(np.allclose(colour.lab_to_srgb(colour.srgb_to_lab(rgb)), rgb, atol=1e-6))
        self.assertEqual(colour.to5(np.array([0, 3, 4, 255, 131])).tolist(), [0, 0, 0, 31, 16])
        self.assertEqual(colour.from5(np.array([0, 1, 16, 31])).tolist(), [0, 8, 132, 255])
        self.assertEqual(int(colour.rgba5551(np.array([31, 0, 1]))), 0xF803)

    def test_weighted_stats(self):
        mean, p95, p99, top = colour.weighted_stats([1.0, 10.0, 50.0], [95, 4, 1])
        self.assertAlmostEqual(mean, (95 + 40 + 50) / 100)
        self.assertEqual((p95, p99, top), (1.0, 10.0, 50.0))
        self.assertEqual(colour.weighted_stats([], []), (0.0, 0.0, 0.0, 0.0))


class RdpTest(unittest.TestCase):
    def test_pitch_and_pieces(self):
        self.assertEqual([rdp.pitch(f, 64) for f in ("I4", "CI4", "I8", "CI8")], [32, 32, 64, 64])
        self.assertEqual([rdp.pitch("CI4", w) for w in (1, 16, 17, 320)], [8, 8, 16, 160])
        self.assertEqual(rdp.pieces("CI8", 64, 64), 2)       # 4,096 texel bytes, 2,048 per load
        self.assertEqual(rdp.pieces("I8", 64, 64), 1)
        self.assertEqual(rdp.pieces("CI4", 64, 64), 1)
        self.assertEqual(rdp.pieces("I4", 128, 128), 2)
        self.assertEqual(rdp.pieces("CI4", 128, 128), 4)
        self.assertEqual(rdp.pieces("CI4", 320, 200), 17)    # 12 rows of 160 bytes per load
        self.assertEqual(rdp.pieces("CI4", 320, 200, overlap=1), 19)
        self.assertEqual(rdp.texel_bytes("CI4", 320, 200), 32000)
        self.assertEqual(rdp.texel_bytes("CI4", 320, 200, overlap=1), 160 * 218)
        self.assertEqual((rdp.pad(1), rdp.pad(16), rdp.pad(17)), (16, 16, 32))

    def test_intensity_expansion_and_ramp(self):
        self.assertEqual(rdp.intensity8("I4").tolist()[:3] + [int(rdp.intensity8("I4")[15])], [0, 17, 34, 255])
        self.assertEqual(rdp.intensity8("IA4").tolist(), [0, 36, 73, 109, 146, 182, 219, 255])
        self.assertEqual(len(rdp.intensity8("I8")), 256)
        out = rdp.ramp8([10, 0, 200], [110, 0, 100], np.array([0, 128, 255]))
        self.assertEqual(out.tolist(), [[10, 0, 200], [60, 0, 150], [110, 0, 100]])
        self.assertEqual(rdp.framebuffer5(np.array([255, 8, 7])).tolist(), [31, 1, 0])

    def test_pack_round_trip(self):
        rng = np.random.default_rng(1)
        for fmt, width in (("I4", 5), ("IA4", 7), ("I8", 9), ("IA8", 3), ("CI4", 17), ("CI8", 8)):
            f = rdp.FORMATS[fmt]
            codes = rng.integers(0, f.levels, (6, width)).astype(np.uint8)
            opaque = rng.random((6, width)) < 0.5 if fmt in ("IA4", "IA8") else np.ones((6, width), bool)
            data = rdp.pack(fmt, codes, opaque)
            self.assertEqual(len(data), 6 * rdp.pitch(fmt, width))
            back, mask = rdp.unpack(fmt, data, width, 6)
            self.assertTrue(np.array_equal(back, codes) and np.array_equal(mask, opaque), fmt)
        self.assertEqual(rdp.pack("I4", [[1, 2, 3]]), bytes([0x12, 0x30, 0, 0, 0, 0, 0, 0]))
        self.assertEqual(rdp.pack("IA4", [[7, 1]], [[True, False]]), bytes([0xF2, 0, 0, 0, 0, 0, 0, 0]))
        self.assertEqual(rdp.pack("IA8", [[9]], [[True]]), bytes([0x9F, 0, 0, 0, 0, 0, 0, 0]))
        with self.assertRaises(ValueError):
            rdp.pack("IA4", [[8]])


class ChooseTest(unittest.TestCase):
    def test_grey_gradient_is_i4_with_a_one_colour_ramp(self):
        pixels = tile(range(3, 64, 4), (16, 16))                 # 16 greys, opaque
        fit = tilefmt.choose(fits_for(pixels), 3.0)
        self.assertEqual((fit.fmt, fit.variant), ("I4", "ramp1"))
        self.assertLess(fit.error(), 3.0)
        lo, hi = fit.params[0]
        self.assertEqual(lo.tolist(), [0, 0, 0])
        self.assertTrue(hi[0] == hi[1] == hi[2] and hi[0] > 240)

    def test_ramp_between_two_colours_needs_ramp2(self):
        pixels = tile(range(128, 192, 4), (16, 16))              # green to yellow: lo is not black
        fit = tilefmt.choose(fits_for(pixels), 3.0)
        self.assertEqual((fit.fmt, fit.variant), ("I4", "ramp2"))
        one = next(f for f in fits_for(pixels) if f.fmt == "I4" and f.variant == "ramp1")
        self.assertGreater(one.error(), 10.0)

    def test_transparency_selects_ia4(self):
        pixels = tile(range(3, 64, 8), (16, 16), transparent=0.3)   # 8 greys and holes
        fits = fits_for(pixels)
        self.assertEqual({f.fmt for f in fits}, {"IA4", "IA8", "CI4", "CI8"})
        fit = tilefmt.choose(fits, 3.0)
        self.assertEqual(fit.fmt, "IA4")
        codes, opaque = tilefmt.encode(pixels, fit)
        self.assertTrue(np.array_equal(opaque, pixels != 255))

    def test_few_unrelated_colours_are_exact_in_ci4(self):
        pixels = tile([200, 205, 210, 215, 220, 225, 230, 235, 240, 245, 250, 254], (16, 16))
        fits = fits_for(pixels)
        fit = tilefmt.choose(fits, 3.0)
        ci8 = next(f for f in fits if f.variant == "palette")
        self.assertEqual((fit.fmt, fit.variant), ("CI4", "kmeans"))
        self.assertEqual(fit.stats[0], ci8.stats[0])
        self.assertEqual((fit.entries, ci8.entries), (16, 12))
        index = tilefmt.choose(fits, 3.0, variants=tilefmt.GLOBAL_PALETTE)
        self.assertEqual((index.fmt, index.variant, index.stats[0]), ("CI4", "index", ci8.stats[0]))

    def test_many_unrelated_colours_need_ci8_until_the_limit_is_loose(self):
        pixels = tile(range(192, 255), (32, 32))
        fits = fits_for(pixels)
        ramp = min(f.error() for f in fits if f.fmt == "I4")
        ci4 = min(f.error() for f in fits if f.fmt == "CI4")
        self.assertTrue(3.0 < ci4 < ramp)
        self.assertEqual(tilefmt.choose(fits, 3.0).fmt, "CI8")
        self.assertEqual(tilefmt.choose(fits, (ci4 + ramp) / 2).fmt, "CI4")
        self.assertEqual(tilefmt.choose(fits, ramp + 1).fmt, "I4")
        self.assertEqual(tilefmt.choose(fits, ramp + 1, ramp_limit=3.0).fmt, "CI4")
        self.assertEqual(tilefmt.choose(fits, 0.0).fmt, "CI8")      # nothing beats the 5-bit floor

    def test_cost_order_and_bytes(self):
        pixels = tile(range(3, 64, 4), (64, 64))
        by = {(f.fmt, f.variant): f for f in fits_for(pixels)}
        self.assertEqual([tilefmt.cart_bytes(by[key], 64, 64) for key in (
            ("I4", "ramp2"), ("CI4", "kmeans"), ("CI4", "index"), ("I8", "ramp1"), ("CI8", "palette"), ("CI8", "raw"))],
            [2048 + 16, 2048 + 32, 2048 + 16, 4096 + 16, 4096 + 32, 4096])
        self.assertEqual(tilefmt.cart_bytes(by["I4", "ramp2"], 64, 64, lookups=15), 2048 + 128)   # 15 ramps, padded
        self.assertEqual(tilefmt.cart_bytes(by["CI4", "index"], 64, 64, lookups=15), 2048 + 16)
        self.assertEqual(rdp.ORDER, ("I4", "IA4", "CI4", "I8", "IA8", "CI8"))

    def test_empty_and_deterministic(self):
        self.assertEqual(fits_for(np.full((4, 4), 255, np.uint8)), [])
        pixels = tile(range(192, 255), (32, 32), transparent=0.2)
        a, b = fits_for(pixels), fits_for(pixels)
        self.assertEqual([(f.fmt, f.variant, f.stats, f.codes.tolist()) for f in a],
                         [(f.fmt, f.variant, f.stats, f.codes.tolist()) for f in b])


class EncodeTest(unittest.TestCase):
    def test_packed_texels_decode_to_the_fitted_colours(self):
        pixels = tile(list(range(64, 128, 2)) + [200, 210], (9, 13), transparent=0.25)
        for fit in fits_for(pixels):
            data = tilefmt.texels(pixels, fit)
            self.assertEqual(len(data), rdp.texel_bytes(fit.fmt, 13, 9))
            codes, opaque = rdp.unpack(fit.fmt, data, 13, 9)
            shown = tilefmt.decode(fit, 0, codes, opaque)
            solid = pixels != 255
            self.assertTrue(np.array_equal(shown[..., 3] > 0, solid), fit.fmt)
            self.assertTrue(np.array_equal(shown[solid][:, :3], fit.shown(0)[pixels[solid]]), fit.fmt)
            # the measured error is the error of exactly these texels
            err = colour.delta_e(LOOKS[0].lab[pixels[solid]], colour.srgb_to_lab(shown[solid][:, :3]))
            self.assertAlmostEqual(float(err.mean()), fit.stats[0][0], places=9)
            self.assertAlmostEqual(float(err.max()), fit.stats[0][3], places=9)
        source = tilefmt.picture(pixels, LOOKS[0])
        self.assertTrue(np.array_equal(source[..., 3] > 0, pixels != 255))

    def test_ia_transparent_neighbours_take_the_edge_intensity(self):
        pixels = np.full((3, 3), 255, np.uint8)
        pixels[1, 1] = 63
        fit = next(f for f in fits_for(pixels) if f.fmt == "IA4" and f.variant == "ramp2")
        codes, opaque = tilefmt.encode(pixels, fit)
        level = int(codes[1, 1])
        self.assertEqual(codes.tolist(), [[0, level, 0], [level, level, level], [0, level, 0]])
        self.assertEqual(int(opaque.sum()), 1)


class SwapTest(unittest.TestCase):
    def test_index_and_raw_variants_use_the_lookup_itself(self):
        pixels = tile(list(range(64, 128)) + list(range(192, 240)), (40, 40), transparent=0.2)
        fits = fits_for(pixels)
        index = [f for f in fits if f.variant == "index"]
        self.assertEqual(len(index), 2)
        for fit in index:
            self.assertEqual((fit.entries, len(fit.sources), int(fit.sources[0])), (16, 16, 255))
            used = set(np.unique(pixels).tolist()) - {255}
            self.assertTrue(set(fit.sources[1:].tolist()) <= used)             # entries are colours of the tile
            for key in (0, 1):                                                 # any lookup: read it through the map
                want = LOOKS[key].rgb5[fit.sources].copy()
                want[0] = 0
                self.assertTrue(np.array_equal(fit.params[key], want))
            entries = sorted(set(fit.sources[1:].tolist()))
            self.assertEqual(sorted(fit.sources[fit.codes[entries]].tolist()), entries)     # an entry codes itself
        raw = next(f for f in fits if f.variant == "raw")
        codes, opaque = tilefmt.encode(pixels, raw)
        self.assertTrue(np.array_equal(codes, pixels))
        self.assertEqual((raw.side_bytes(15), raw.clear, raw.stats), (0, 255, next(f for f in fits if f.variant == "palette").stats))
        self.assertGreater(min(f.error((0, 1)) for f in index), raw.error((0, 1)))   # 16 entries for 112 colours

    def test_a_swap_refits_only_the_ramp(self):
        pixels = tile(range(64, 128, 4), (16, 16))               # red ramp; blue under lookup 1
        fit = tilefmt.choose(fits_for(pixels), 3.0, lookups=(0, 1))
        self.assertEqual(fit.fmt, "I4")
        self.assertLess(fit.error((1,)), 3.0)
        self.assertGreater(fit.params[0][1][0], 200)             # hi is red under the base lookup
        self.assertGreater(fit.params[1][1][2], 200)             # and blue under the swap
        same = np.abs(fit.shown(1)[pixels][..., 2].astype(int) - fit.shown(0)[pixels][..., 0])
        self.assertLessEqual(int(same.max()), 8)                 # same texels, mirrored colours

    def test_joint_fit_is_no_worse_under_the_swap(self):
        # reds and greys mixed: under the base lookup dark reds and dark greys may share entries
        pixels = tile(list(range(64, 128)) + list(range(0, 64)) + list(range(192, 230)), (48, 48))
        alone = min((f for f in fits_for(pixels) if f.fmt == "CI4"), key=lambda f: f.error((0, 1)))
        joint = min((f for f in fits_for(pixels, fit_with=(0, 1)) if f.fmt == "CI4"), key=lambda f: f.error((0, 1)))
        self.assertLessEqual(joint.error((0, 1)), alone.error((0, 1)) + 1e-9)
        ci8 = next(f for f in fits_for(pixels) if f.fmt == "CI8")
        self.assertLess(ci8.error((1,)), 3.0)                    # CI8 swaps exactly: a palette per lookup


class ScaleTest(unittest.TestCase):
    def test_resample_keeps_indices_and_coverage(self):
        small = np.array([[3, 63, 255], [100, 255, 255]], np.uint8)
        big = np.repeat(np.repeat(small, 2, axis=0), 2, axis=1)
        self.assertTrue(np.array_equal(tilescale.resample(big, LOOKS[0], 3, 2), small))
        self.assertTrue(np.array_equal(tilescale.resample(small, LOOKS[0], 6, 4), big))    # enlarging repeats texels
        mixed = np.array([[3, 63], [3, 63]], np.uint8)            # averages to a grey both greys are far from
        out = tilescale.resample(mixed, LOOKS[0], 1, 1)
        self.assertIn(int(out[0, 0]), (3, 63))                    # only colours the tile already uses
        flat = np.full((8, 8), 40, np.uint8)
        stats, flips = tilescale.enlarge_error(flat, tilescale.resample(flat, LOOKS[0], 4, 4), LOOKS[0])
        self.assertEqual((stats, flips), ((0.0, 0.0, 0.0, 0.0), 0.0))
        stats, flips = tilescale.enlarge_error(big, tilescale.resample(big, LOOKS[0], 3, 2), LOOKS[0])
        self.assertGreater(stats[3], 1.0)                         # hard edges blur when enlarged


class MaskTest(unittest.TestCase):
    def test_sizes_of_exact_encodings(self):
        pixels = np.full((6, 20), 255, np.uint8)
        pixels[1:5, 4:12] = 7                    # one solid 8 x 4 block
        pixels[2, 6] = 255                       # with one hole: row 2 has two runs, column 6 has two runs
        s = tilemask.sizes(pixels)
        self.assertEqual(s["bitmap"], 6 * 3)
        self.assertEqual(s["box"], 8 + 4 * 1)
        self.assertEqual(s["rowspan"], 2 * 6 + 2 * 5)
        self.assertEqual(s["rowrun"], 6 + 2 * 5)
        self.assertEqual(s["colspan"], 2 * 20 + 2 * 9)
        self.assertEqual(s["colrun"], 20 + 2 * 9)
        self.assertEqual(s["best"], 1 + 12)
        opaque = tilemask.opaque_of(pixels)
        self.assertEqual([[tilemask.lookup_rowspan(opaque, x, y) for x in (3, 4, 6, 11, 12)] for y in (0, 1, 2)],
                         [[False] * 5, [False, True, True, True, False], [False, True, False, True, False]])
        self.assertEqual(set(tilemask.sizes(np.zeros((4, 4), np.uint8)).values()), {0})      # no transparent texel
        wide = np.full((2, 300), 255, np.uint8)
        wide[:, 10:290] = 1
        self.assertEqual(tilemask.sizes(wide)["rowspan"], 2 * 2 + 4 * 2)                     # 16-bit coordinates
        self.assertEqual(tilemask.sizes(np.full((3, 9), 255, np.uint8))["box"], 8)

    def test_totals_and_tile_families(self):
        one = np.zeros((2, 2), np.uint8)
        hole = np.array([[1, 255], [255, 1]], np.uint8)
        anim = 2 | (src_art.ANIM_FORWARD << 6) | (1 << 28)        # 3 frames, 5 views
        back = 1 | (src_art.ANIM_BACKWARD << 6)
        data = {n: (hole, 0) for n in range(10, 25)}
        data[10] = (hole, anim)
        data[30], data[31], data[40] = (one, 0), (one, back), (one, 3)   # 40: three frames claimed, only one defined
        tiles = src_art.TileSet([src_art.parse(src_art.build(0, data, count=64))])
        self.assertEqual(blood_tiles.family(tiles, 10), set(range(10, 25)))
        self.assertEqual(blood_tiles.family(tiles, 10, views=False), {10, 11, 12})
        self.assertEqual(blood_tiles.family(tiles, 31), {30, 31})
        self.assertEqual(blood_tiles.family(tiles, 30), {30})
        self.assertEqual(blood_tiles.family(tiles, 40), {40})
        self.assertEqual(blood_tiles.family(tiles, 50), set())
        count, texels, total = tilemask.totals(tiles)
        self.assertEqual((count, texels, total["bitmap"], total["rowrun"]), (15, 60, 30, 15 * 6))


if __name__ == "__main__":
    unittest.main()
