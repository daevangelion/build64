# SPDX-License-Identifier: MIT
import os
import pathlib
import struct
import tempfile
import unittest

from tools.cook import blood_seq
from tools.cook.blood import rff
from tools.cook.blood.source import Extract
from tools.cook.mapcensus import markdown_tables
from tools.cook.strict import SourceError

SPEC = pathlib.Path(__file__).resolve().parents[3] / 'docs' / 'formats' / 'src-seq.md'
FRAME = blood_seq.FRAME


def sequence(frames=3, slack=b'', version=0x0300, flags=1):
    rows = [FRAME.make(tile=249 + i, xrepeat=40 + i, yrepeat=64, shade=-128 + i, pal=13, trigger=i & 1,
                       blocking=1, hitscan=1, yflip=i == 2) for i in range(frames)]
    return blood_seq.Seq(version, 12, 302, flags, rows, slack)


def header(count, signature=b'SEQ\x1a', version=0x0300, ticks=12, sound=0, flags=0):
    return struct.pack('<4sHhhhi', signature, version, count, ticks, sound, flags)


class SeqTest(unittest.TestCase):
    def test_frame_layout_is_the_specification_table(self):
        head = ('bit', 'byte.bit', 'width', 'sign', 'field', 'observed', 'nonzero', 'meaning')
        tables = [rows for h, rows in markdown_tables(SPEC.read_text()) if h == head]
        self.assertEqual(len(tables), 1)
        self.assertEqual(FRAME.rows, tuple((int(r[0]), int(r[2]), r[3], r[4].strip('`')) for r in tables[0]))

    def test_round_trip(self):
        seq = sequence()
        data = blood_seq.encode(seq)
        self.assertEqual(len(data), 16 + 8 * 3)
        self.assertEqual(data[:16], header(3, sound=302, flags=1))
        # Frame 0: tile 249 in bits 0..11, blocking bit 14, hitscan bit 15.
        self.assertEqual(data[16:18], (249 | 0x4000 | 0x8000).to_bytes(2, 'little'))
        self.assertEqual(data[16 + 4], 0x80)           # shade -128
        self.assertEqual(blood_seq.read(data), seq)
        self.assertEqual(blood_seq.tiles(seq), [249, 250, 251])

    def test_slack_record_is_kept_and_no_frame_reaches_it(self):
        seq = sequence(slack=b'leftover')
        data = blood_seq.encode(seq)
        got = blood_seq.read(data)
        self.assertEqual((len(got.frames), got.slack), (3, b'leftover'))
        self.assertEqual(blood_seq.encode(got), data)

    def test_no_frames(self):
        got = blood_seq.read(header(0))
        self.assertEqual((got.frames, got.slack, blood_seq.tiles(got)), ([], b'', []))
        self.assertEqual(blood_seq.read(header(0) + bytes(8)).slack, bytes(8))

    def test_tile_high_extends_the_tile_number_outside_minor_0(self):
        seq = blood_seq.Seq(0x0301, 5, 0, 0, [FRAME.make(tile=4095, tile_high=2), FRAME.make(tile=7),
                                              FRAME.make(tile=4095, tile_high=2)], b'')
        got = blood_seq.read(blood_seq.encode(seq))
        self.assertEqual(blood_seq.tiles(got), [4095 + 2 * 4096, 7])
        with self.assertRaisesRegex(SourceError, 'frame 0: tile_high 2'):
            blood_seq.read(blood_seq.encode(seq._replace(version=0x0300)))

    def test_rejects_what_the_specification_does_not_explain(self):
        frame = FRAME.pack(FRAME.make(tile=300))
        cases = [
            ('too short', header(0)[:15]),
            ('signature', header(0, signature=b'SEQ\x00')),
            ('major must be 3', header(0, version=0x0200)),
            ('major must be 3', header(0, version=0x0400)),
            ('frame_count -1', header(-1)),
            ('ticks_per_frame 0', header(1, ticks=0) + frame),
            ('undefined flags 0x4', header(1, flags=4) + frame),
            ('28 bytes for 1 frames', header(1) + frame + b'\0' * 4),
            ('40 bytes for 1 frames', header(1) + frame * 3),
            ('16 bytes for 1 frames', header(1)),
            (r"frame 1: SeqFrame: non-zero padding \['reserved'\]", header(2) + frame + frame[:7] + b'\x02'),
        ]
        for message, data in cases:
            with self.assertRaisesRegex(SourceError, message):
                blood_seq.read(data, 'probe')
        with self.assertRaises(ValueError):
            blood_seq.encode(sequence(slack=b'abc'))

    def test_all_seqs_reads_the_archive_in_order_with_ids(self):
        first, second = blood_seq.encode(sequence(1)), blood_seq.encode(sequence(2))
        with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as root:
            pathlib.Path(root, 'BLOOD.RFF').write_bytes(rff.build([
                ('SEQ', 'SAME', 4615, rff.FLAG_CRYPT, second),
                ('QAV', 'OTHER', 1, rff.FLAG_CRYPT, b'QAV\x1a' + bytes(32)),
                ('SEQ', 'SAME', 7, rff.FLAG_CRYPT, first),
            ]))
            got = list(blood_seq.all_seqs(Extract(root)))
        self.assertEqual(got, [(4615, 'SAME', second), (7, 'SAME', first)])


if __name__ == '__main__':
    unittest.main()
