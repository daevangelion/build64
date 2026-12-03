# SPDX-License-Identifier: MIT
"""The shareware installer reader: the DCL decoder on the published test
vector of blast.c and its refusals, and the SHARE.SHR record walk."""
import unittest

from tools.cook.blood import shareware

VECTOR = bytes((0x00, 0x04, 0x82, 0x24, 0x25, 0x8f, 0x80, 0x7f))    # blast.c's example stream


def record(name, stream):
    head = bytearray(shareware.DATA)
    head[:len(name)] = name.encode()
    head[shareware.CSIZE:shareware.CSIZE + 4] = len(stream).to_bytes(4, "little")
    return bytes(head) + stream


class ExplodeTest(unittest.TestCase):
    def test_vector(self):
        self.assertEqual(shareware.explode(VECTOR), b"AIAIAIAIAIAIA")

    def test_refusals(self):
        for bad in (VECTOR[:-1], VECTOR + b"\0", b"\x02\x04\0", b"\x00\x07\0"):
            with self.assertRaises(ValueError):
                shareware.explode(bad)


class RecordsTest(unittest.TestCase):
    def test_walk(self):
        shr = bytes(shareware.HEADER) + record("BLOOD.EXE", b"\xff" * 5) + record("A.TXT", VECTOR)
        self.assertEqual(list(shareware.records(shr)), [("BLOOD.EXE", b"\xff" * 5), ("A.TXT", VECTOR)])
        with self.assertRaises(ValueError):
            list(shareware.records(shr[:-1]))

    def test_check(self):
        with self.assertRaises(ValueError):
            shareware.check("TENGAME.INI", b"x")
        with self.assertRaises(ValueError):
            shareware.check("BLOOD.EXE", b"")


if __name__ == "__main__":
    unittest.main()
