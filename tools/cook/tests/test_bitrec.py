# SPDX-License-Identifier: MIT
import unittest

from tools.cook.bitrec import BitRecord
from tools.cook.strict import SourceError

ROWS = ((0, 3, 'u', 'low'), (3, 5, 's', 'signed'), (8, 1, 'u', 'pad'), (9, 17, 'u', 'wide'), (26, 6, 's', 'top'))


class BitRecordTest(unittest.TestCase):
    def setUp(self):
        self.record = BitRecord('Probe', 4, ROWS, zero=('pad',))

    def test_field_is_shift_and_mask_of_the_little_endian_integer(self):
        value = 5 | (0b10011 << 3) | (0x1ABCD << 9) | (0b100000 << 26)
        got = self.record.unpack(value.to_bytes(4, 'little'))
        self.assertEqual(tuple(got), (5, 0b10011 - 32, 0, 0x1ABCD, -32))
        # bit n is bit (n AND 7) of byte (n >> 3): bit 9 alone is 0x02 in byte 1.
        self.assertEqual(self.record.unpack(bytes([0, 2, 0, 0])).wide, 1)

    def test_round_trip_at_the_extremes(self):
        for values in ((0, 0, 0, 0, 0), (7, 15, 0, (1 << 17) - 1, 31), (7, -16, 0, 1, -32)):
            record = self.record.tuple(*values)
            self.assertEqual(self.record.unpack(self.record.pack(record)), record)

    def test_unpack_at_an_offset(self):
        data = b'\xff' * 3 + self.record.pack(self.record.make(low=6, top=-1))
        self.assertEqual(self.record.unpack(data, 3).low, 6)

    def test_padding_must_be_zero(self):
        with self.assertRaisesRegex(SourceError, r"non-zero padding \['pad'\]"):
            self.record.unpack(bytes([0, 1, 0, 0]), 0, 'probe: ')

    def test_short_input_fails(self):
        with self.assertRaises(SourceError):
            self.record.unpack(b'\0\0\0')

    def test_pack_rejects_a_value_that_does_not_fit(self):
        for field, value in (('low', 8), ('signed', 16), ('signed', -17), ('wide', -1)):
            with self.assertRaises(ValueError):
                self.record.pack(self.record.make(**{field: value}))

    def test_rows_must_tile_the_record(self):
        with self.assertRaises(AssertionError):
            BitRecord('Gap', 1, ((0, 3, 'u', 'a'), (4, 4, 'u', 'b')))
        with self.assertRaises(AssertionError):
            BitRecord('Short', 2, ((0, 8, 'u', 'a'),))
        with self.assertRaises(AssertionError):
            BitRecord('NoField', 1, ((0, 8, 'u', 'a'),), zero=('b',))

    def test_unpacked_size_leaves_padding_out(self):
        # low 1 + signed 1 + wide 4 + top 1 = 7, rounded up to the 4-byte field.
        self.assertEqual(self.record.unpacked_size(), 8)
        self.assertEqual(BitRecord('Bytes', 2, ((0, 8, 'u', 'a'), (8, 8, 'u', 'b'))).unpacked_size(), 2)


if __name__ == '__main__':
    unittest.main()
