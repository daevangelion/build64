# SPDX-License-Identifier: MIT
"""The Shadow Warrior front end's rules (docs/specs/sw-data.md) and the
name-keyed sample directory, against synthetic inputs made here."""
import struct
import tempfile
import unittest

import numpy as np

from tools.cook import build_map, n64_snd
from tools.cook.shadow import cart, source
from tools.cook.strict import SourceError


class MapViewTest(unittest.TestCase):
    def plain(self, extra):
        walls = [build_map.WALL.make(x=x, y=y, point2=(i + 1) % 4, nextwall=-1, nextsector=-1)
                 for i, (x, y) in enumerate(((0, 0), (64, 0), (64, 64), (0, 64)))]
        data = build_map.write_plain((7, 1, 2, 3, 4, 0), [build_map.SECTOR.make(wallnum=4, extra=extra)], walls, [])
        return build_map.read_plain(data)

    def test_sky_and_visibility(self):
        for extra, visibility in ((-1, 512), (300, 300), (0, 0)):
            m = cart.map_view(self.plain(extra))
            self.assertEqual((m.header.visibility, m.header.parallaxtype, m.header.pskybits, m.sky),
                             (visibility, 1, 0, [0]))
            self.assertEqual(m.map.sectors[0].extra, extra)      # the tables stay as stored


class ColoursTest(unittest.TestCase):
    def test_rows_clamp_at_the_last(self):
        shades = np.arange(32 * 256, dtype=np.uint32).reshape(32, 256).astype(np.uint8)
        swap = np.full((32, 256), 7, np.uint8)
        c = source.Colours(np.zeros((256, 3), np.uint8), shades, np.zeros((256, 256), np.uint8), {3: swap})
        self.assertEqual(sorted(c.lookups), [0, 3])
        self.assertEqual(c.lookups[0].shape, (64, 256))
        self.assertTrue(np.array_equal(c.lookups[0][31], shades[31]) and np.array_equal(c.lookups[0][63], shades[31]))
        self.assertTrue(np.array_equal(c.lookups[0][5], shades[5]))

    def test_palookup_layout(self):
        rows = [np.full((32, 256), p, np.uint8) for p in (1, 32)]
        data = b"SWPL" + struct.pack("<HH", 32, 2) + b"".join(struct.pack("<H", p) + r.tobytes()
                                                               for p, r in zip((1, 32), rows))
        tables = source.palookup(data)
        self.assertEqual(sorted(tables), [1, 32])
        self.assertEqual(int(tables[32][31, 255]), 32)
        with self.assertRaisesRegex(SourceError, "size"):
            source.palookup(data + b"\0")


class NamedSamplesTest(unittest.TestCase):
    def test_directory(self):
        a = (np.arange(40, dtype=np.int16) * 300, 11111)
        b = (np.arange(33, dtype=np.int16) * 200, 22222)
        with tempfile.TemporaryDirectory() as cache:
            parts, report = n64_snd.named({"C.VOC": a, "B.VOC": b, "A.VOC": a}, 4, cache, 2)
        head, names, samples = n64_snd.read_sndn(parts[n64_snd.ID_SFXT])
        self.assertEqual((head["samples"], head["names"]), (2, 3))
        self.assertEqual(names, [("A.VOC", 0), ("B.VOC", 1), ("C.VOC", 0)])
        self.assertEqual(len(parts[n64_snd.ID_SFXT]), 32 + 3 * 16 + 2 * 16)
        # 11,111 Hz kept; 22,222 Hz halved: ceil(33 / 2) stored samples
        self.assertEqual([(s[1], s[2], s[3], s[4]) for s in samples], [(40, 11111, 0, 40), (17, 22222, 1, 33)])
        self.assertEqual(samples[1][0], 32)          # sample 0: 3 frames of 9 bytes, padded to 32
        self.assertEqual(len(parts[n64_snd.ID_SFXB]), 64)  # sample 1: 2 frames, padded to 32
        self.assertEqual(report["half_rate_samples"], 1)
        with self.assertRaisesRegex(SourceError, "upper-case"):
            n64_snd.named({"a.voc": a}, 4)


if __name__ == "__main__":
    unittest.main()
