# SPDX-License-Identifier: MIT
import os
import pathlib
import struct
import tempfile
import unittest

from tools.cook import blood_qav
from tools.cook.blood import rff
from tools.cook.blood.source import Extract
from tools.cook.strict import SourceError

Layer, Frame = blood_qav.Layer, blood_qav.Frame
EMPTY = Layer(0, 0, 0, 0, 0, 0, 0, 0)
JUNK = Layer(-1, 77, -5, 123, 0xFFFF, -9, 200, 60000)      # an empty slot with left-over values


def frame(*used, trigger=0, sound=0, priority=0):
    """A frame whose slots 1, 3, 5, ... hold `used`; the others are empty."""
    slots = [EMPTY] * 8
    slots[7] = JUNK
    for i, layer in enumerate(used):
        slots[1 + 2 * i] = layer
    return Frame(trigger, sound, priority, tuple(slots))


def animation():
    frames = [
        frame(Layer(3961, -185, 282, 65536, 0x125, -128, 14, 2044), Layer(334, 197, -302, 4096, 0, 101, 0, 0),
              trigger=14, sound=477, priority=2),
        frame(trigger=-1, sound=-1),
        frame(Layer(334, 1, 2, 102400, 4, 0, 5, 1024), Layer(500, 0, 0, 65536, 1, 0, 0, 0)),
    ]
    return blood_qav.Qav(5, 15, 160, 199, frames, b'\xAA\xBB', b'leftover')


class QavTest(unittest.TestCase):
    def test_round_trip_and_layout(self):
        qav = animation()
        data = blood_qav.encode(qav)
        self.assertEqual(len(data), 36 + 204 * 3)
        self.assertEqual(data[:36], struct.pack('<4sH2siiiii8s', b'QAV\x1a', 0x0200, b'\xAA\xBB', 3, 5, 15, 160, 199,
                                                b'leftover'))
        self.assertEqual(data[36:48], struct.pack('<iiB3x', 14, 477, 2))
        # Slot 1 of frame 0 starts 12 + 24 bytes into the frame.
        self.assertEqual(data[36 + 36:36 + 60], struct.pack('<iiiiibBH', 3961, -185, 282, 65536, 0x125, -128, 14, 2044))
        self.assertEqual(blood_qav.read(data), qav)

    def test_used_layers_keep_their_slots_and_empty_slots_are_ignored(self):
        qav = blood_qav.read(blood_qav.encode(animation()))
        self.assertEqual([slot for slot, _ in blood_qav.used_layers(qav.frames[0])], [1, 3])
        self.assertEqual(blood_qav.used_layers(qav.frames[1]), [])
        self.assertEqual(blood_qav.tiles(qav), [3961, 334, 500])
        self.assertEqual(qav.frames[0].layers[7], JUNK)        # stored as it is, never interpreted

    def test_rejects_what_the_specification_does_not_explain(self):
        good = blood_qav.encode(animation())

        def put(offset, fmt, *values):
            return good[:offset] + struct.pack('<' + fmt, *values) + good[offset + struct.calcsize('<' + fmt):]

        slot1 = 36 + 12 + 24
        cases = [
            ('too short', good[:35]),
            ('signature', put(0, '4s', b'QAW\x1a')),
            ('version 0x0300', put(4, 'H', 0x0300)),
            ('frame_count -1', put(8, 'i', -1)),
            ('ticks_per_frame 0', put(12, 'i', 0)),
            ('duration 16, expected 3 \\* 5', put(16, 'i', 16)),
            ('648 bytes for 2 frames', put(8, 'ii', 2, 5)[:16] + struct.pack('<i', 10) + good[20:]),
            ('652 bytes for 3 frames', good + bytes(4)),
            ('frame 0: bytes 9..11', put(36 + 9, 'B', 1)),
            ('frame 0 layer 1: stat 0x135', put(slot1 + 16, 'i', 0x135)),
            ('frame 0 layer 1: stat 0x325', put(slot1 + 16, 'i', 0x325)),
            ('frame 0 layer 1: angle 2048', put(slot1 + 22, 'H', 2048)),
        ]
        for message, data in cases:
            with self.assertRaisesRegex(SourceError, message):
                blood_qav.read(data, 'probe')
        # The same bits in an empty slot are left-over memory, not an error.
        blood_qav.read(put(36 + 12 + 16, 'i', 0x7FFFFFFF))
        with self.assertRaises(ValueError):
            blood_qav.encode(animation()._replace(frames=[Frame(0, 0, 0, (EMPTY,) * 7)]))

    def test_all_qavs_reads_the_archive_in_order_with_ids(self):
        data = blood_qav.encode(animation())
        with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as root:
            pathlib.Path(root, 'blood.rff').write_bytes(rff.build([
                ('QAV', 'SECOND', 518, rff.FLAG_CRYPT, data),
                ('SEQ', 'OTHER', 1, rff.FLAG_CRYPT, b'SEQ\x1a' + bytes(12)),
                ('QAV', 'FIRST', 0, rff.FLAG_CRYPT, data),
            ]))
            got = list(blood_qav.all_qavs(Extract(root)))
        self.assertEqual(got, [(518, 'SECOND', data), (0, 'FIRST', data)])


if __name__ == '__main__':
    unittest.main()
