# SPDX-License-Identifier: MIT
"""The static lists section (n64-pack.md section 7) from a synthetic host
dump: the layout engine/render/bake_unit.c reads, the streams in flood
order and decoding to each sector's prefix and lists."""
import struct
import unittest

from tools.cook import n64_lists
from tools.cook.tests import mapsynth


def dump(bm, sectors):
    """A host dump (bake_unit.c cook_map) of `sectors` {sector: (chunk units, allocation)}."""
    out = bytearray(struct.pack("<Iiiii", 0x314D4B42, len(bm.map.sectors), len(bm.map.walls), 0, 0))
    for s, (cu, alloc) in sectors.items():
        out += struct.pack("<IIII", 0x31534B42, s, len(alloc), cu) + alloc
    return bytes(out)


class ListsTest(unittest.TestCase):
    def test_rule_b(self):
        bake, still = n64_lists.rule_b(mapsynth.two_rooms())
        self.assertEqual(still, [True, False])    # sector 1 has a lotag
        self.assertFalse(bake[1])

    def test_flood_order(self):
        self.assertEqual(n64_lists.flood_order(mapsynth.two_rooms()), [0, 1])

    def test_section(self):
        bm = mapsynth.two_rooms()
        allocs = {1: (2, bytes(range(32)) + b"\x55" * 48), 0: (1, b"\xaa" * 16 + bytes(range(16)) * 2)}
        data, row = n64_lists.section(bm, dump(bm, allocs))
        self.assertEqual(struct.unpack_from(">4sIII", data), (b"B64L", 1, 2, 12))
        directory = struct.unpack_from(">4I", data, 16)
        self.assertEqual(len(data) % 16, 0)
        offsets = []
        for s in (0, 1):
            offset, packed = directory[2 * s], directory[2 * s + 1]
            stored, room = packed >> 16, (packed & 0xFFFF) * 16
            self.assertEqual(offset % 16, 0)
            self.assertLessEqual(offset + stored, len(data))
            cu, alloc = allocs[s]
            raw = n64_lists._lz().decode(data[offset:offset + stored], room)
            self.assertEqual(raw, struct.pack(">II8x", cu, s) + alloc)
            offsets.append(offset)
        self.assertLess(offsets[0], offsets[1])   # flood order: the start sector first
        self.assertEqual(row["sectors"], 2)
        self.assertEqual(row["bytes"], len(data))

    def test_refuses_other_map(self):
        bm = mapsynth.two_rooms()
        bad = bytearray(dump(bm, {0: (1, bytes(32))}))
        struct.pack_into("<i", bad, 4, 3)
        with self.assertRaises(ValueError):
            n64_lists.section(bm, bytes(bad))


if __name__ == "__main__":
    unittest.main()
