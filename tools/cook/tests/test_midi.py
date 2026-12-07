# SPDX-License-Identifier: MIT
"""tools/cook/n64_midi.py on synthetic Standard MIDI Files: the song row
bound (a song whose set cannot fit fails the cook naming it) and the
extended-controller rules of docs/specs/duke-data.md 9.3 (track selection
110/111, program 112, volume 113)."""
import struct
import unittest

from tools.cook import n64_midi, smf
from tools.cook.strict import SourceError


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


def track(events):
    """[(delta, bytes)] -> an MTrk chunk ending with End of Track."""
    body = b"".join(vlq(d) + e for d, e in events) + b"\x00\xff\x2f\x00"
    return b"MTrk" + struct.pack(">I", len(body)) + body


def song(*tracks):
    return b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), 96) + b"".join(track(t) for t in tracks)


class RowTest(unittest.TestCase):
    def test_song_over_the_row_fails_naming_it(self):
        # 25,000 kept controller events (3 B each with running status) and no
        # note: no sample to cut, the SMF alone exceeds the 64 KiB row at
        # every level
        events = [(1, bytes([0xB0, 7, i & 0x7F])) for i in range(25000)]
        data = song([(0, b"\xff\x51\x03\x07\xa1\x20")], events)
        with self.assertRaisesRegex(SourceError, "song BIGSONG needs [0-9]+ bytes of the 65536-byte song row"):
            n64_midi.Cook(None).song("BIGSONG", data)


class ExtendedControllerTest(unittest.TestCase):
    def notes(self, data):
        return [(ch, key, prog) for _, ch, key, _, prog, _ in
                smf.Song(n64_midi.strip_smf(smf.Song(data), extended=True)).notes()]

    def test_track_selection(self):
        note = [(0, b"\x90\x3c\x40"), (10, b"\x80\x3c\x40")]
        other = [(0, b"\xb0\x6e\x05")] + note                       # 110 names device 5: out
        gm = [(0, b"\xb1\x6e\x05"), (0, b"\xb1\x6e\x00"), (0, b"\x91\x3d\x40"), (10, b"\x81\x3d\x40")]  # then GM: in
        every = [(0, b"\xb2\x6e\x7f"), (0, b"\x92\x3e\x40"), (10, b"\x82\x3e\x40")]  # 127: every device
        out111 = [(0, b"\xb3\x6f\x00"), (0, b"\x93\x3f\x40"), (10, b"\x83\x3f\x40")]  # 111 names GM: out
        plain = [(0, b"\x94\x40\x40"), (10, b"\x84\x40\x40")]       # neither: plays
        kept = self.notes(song([(0, b"\xff\x51\x03\x07\xa1\x20")], other, gm, every, out111, plain))
        self.assertEqual(sorted(k for _, k, _ in kept), [0x3d, 0x3e, 0x40])
        # without `extended` (Blood, Shadow Warrior) every track plays
        plain_all = smf.Song(n64_midi.strip_smf(smf.Song(song([(0, b"\xff\x51\x03\x07\xa1\x20")], other, gm,
                                                                  every, out111, plain))))
        self.assertEqual(sorted(e[2] for e in plain_all.notes()), [0x3c, 0x3d, 0x3e, 0x3f, 0x40])

    def test_program_and_volume_controllers(self):
        events = [(0, b"\xc0\x05"), (0, b"\xb0\x70\x30"), (0, b"\xb0\x07\x10"), (0, b"\xb0\x71\x64"),
                  (0, b"\x90\x3c\x40"), (10, b"\x80\x3c\x40"), (0, b"\xc0\x06"), (0, b"\x90\x3c\x40"),
                  (10, b"\x80\x3c\x40")]
        stripped = smf.Song(n64_midi.strip_smf(smf.Song(song(events)), extended=True))
        progs = [e.data[0] for e in stripped.events if e.status >> 4 == 0xC]
        vols = [e.data[1] for e in stripped.events if e.status >> 4 == 0xB and e.data[0] == 7]
        self.assertEqual(progs, [0x30])          # 112 replaces the track's program changes
        self.assertEqual(vols, [0x64])           # 113 replaces controller 7
        self.assertEqual({p for *_, p in self.notes(song(events))}, {0x30})


if __name__ == "__main__":
    unittest.main()
