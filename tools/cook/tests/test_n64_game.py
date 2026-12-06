# SPDX-License-Identifier: MIT
"""Game records header (n64-map.md section 5) and game resource sections
(n64-game.md) on synthetic inputs."""
import struct
import unittest

from tools.cook import blood_map, n64_game, n64_map
from tools.cook.tests import mapsynth


def _pad16(n):
    return n + (-n % 16)


class RecordsTest(unittest.TestCase):
    def test_header(self):
        m = blood_map.read(blood_map.encode(mapsynth.two_rooms()), "synthetic")
        data = n64_map.extension(m, 300)
        head = struct.unpack_from(">4s8IiII", data)
        self.assertEqual(head, (b"B64X", 4, len(data), 1, 1, 2, 300, 0x0700, m.header.mark, 91, m.crc, 0))
        self.assertEqual(len(data), 48 + _pad16(60) + _pad16(24) + _pad16(2 * 56))
        self.assertEqual(data[48:108], blood_map.XSECTOR.pack(m.xsectors[1]))
        self.assertEqual(n64_map.extension(m)[24:28], struct.pack(">I", n64_map.XSPRITE_GROWTH))
        with self.assertRaises(ValueError):
            n64_map.extension(m, 65536)


class ResourceTest(unittest.TestCase):
    def test_section(self):
        data = n64_game.section(n64_game.SEQ, {7: b"abcde", -2: b"xy", 300: b"1234"})
        self.assertEqual(struct.unpack_from(">4sIII", data), (b"B64G", 1, 0, 3))
        entries = [struct.unpack_from(">iII", data, 16 + 12 * i) for i in range(3)]
        self.assertEqual(entries, [(-2, 52, 2), (7, 56, 5), (300, 64, 4)])
        self.assertEqual(len(data), 68)
        self.assertEqual(data[52:54] + data[56:61] + data[64:68], b"xyabcde1234")
        for bad in ({}, {1: b""}, {2 ** 31: b"a"}):
            with self.assertRaises(ValueError):
                n64_game.section(n64_game.COSINE, bad)

    def test_con(self):
        # Duke Nukem 3D's compiled scripts: type 11, section 43 (duke-cook.md 4), the image unchanged.
        image = bytes(range(7))
        data = n64_game.section(n64_game.CON, {0: image})
        self.assertEqual((n64_game.ID_BASE + n64_game.CON, n64_game.NAMES[n64_game.CON]), (43, "CON"))
        self.assertEqual(struct.unpack_from(">4sIIIiII", data), (b"B64G", 1, 11, 1, 0, 28, 7))
        self.assertEqual(data[28:35], image)
        self.assertEqual(len(data), 36)

    def test_qav_sim(self):
        frames = [bytes(range(k, k + 204)) for k in range(3)]
        qav = b"QAV\x1a" + bytes(32) + b"".join(frames)
        sim = n64_game.qav_sim(qav, "synthetic")
        self.assertEqual(sim, qav[:36] + b"".join(f[:12] for f in frames))
        with self.assertRaises(ValueError):
            n64_game.qav_sim(qav + b"x", "synthetic")


if __name__ == "__main__":
    unittest.main()
