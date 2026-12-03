# SPDX-License-Identifier: MIT
import os
import pathlib
import tempfile
import unittest
import zlib

from tools.cook import blood_map
from tools.cook.blood import rff
from tools.cook.blood.source import Extract
from tools.cook.build_map import SECTOR, WALL, BuildMap
from tools.cook.mapcensus import markdown_tables
from tools.cook.strict import SourceError
from tools.cook.tests import mapsynth

SPEC = pathlib.Path(__file__).resolve().parents[3] / 'docs' / 'formats' / 'src-map.md'


def seal(body):
    """`body` (a file without its checksum) with a correct checksum."""
    return body + zlib.crc32(body).to_bytes(4, 'little')


def patch(data, offset, new, key=None):
    """The file with bytes replaced at `offset` (given in clear; `key` is the
    XOR key of the range that starts at `offset`) and a fresh checksum."""
    stored = blood_map._xor(new, key) if key is not None else new
    return seal(data[:offset] + stored + data[offset + len(new):-4])


class LayoutTest(unittest.TestCase):
    def test_bit_tables_are_the_specification_tables(self):
        head = ('bit', 'byte.bit', 'width', 'sign', 'field', 'observed', 'nonzero', 'meaning')
        tables = [rows for h, rows in markdown_tables(SPEC.read_text()) if h == head]
        self.assertEqual(len(tables), 3)
        for record, rows in zip((blood_map.XSECTOR, blood_map.XWALL, blood_map.XSPRITE), tables):
            self.assertEqual(record.rows, tuple((int(r[0]), int(r[2]), r[3], r[4].strip('`')) for r in rows))
            for row in rows:        # the byte.bit column agrees with the bit column
                byte, bit = row[1].split('.')
                self.assertEqual(int(byte) * 8 + int(bit), int(row[0]))
        self.assertEqual([r.size for r in (blood_map.XSECTOR, blood_map.XWALL, blood_map.XSPRITE)], [60, 24, 56])

    def test_header_is_the_specification_table(self):
        table = next(rows for h, rows in markdown_tables(SPEC.read_text())
                     if h == ('Offset', 'Type', 'Field', 'Meaning') and rows[0][2] == '`posx`')
        self.assertEqual(blood_map.HEADER.rows, tuple((int(r[0]), r[1], r[2].strip('`')) for r in table))
        self.assertEqual(blood_map.HEADER.size, 37)

    def test_xor_restarts_per_range_and_uses_the_low_byte_of_the_key(self):
        self.assertEqual(blood_map._xor(bytes(4), 0x4D), bytes([0x4D, 0x4E, 0x4F, 0x50]))
        self.assertEqual(blood_map._xor(bytes(3), 0x1FF), bytes([0xFF, 0x00, 0x01]))
        self.assertEqual(blood_map._xor(blood_map._xor(b'record', -3), -3), b'record')
        # revision 91: 91 * 40 = 3640 = 0x0E38, 91 * 44 = 4004 = 0x0FA4.
        self.assertEqual(blood_map._keys(91), (0x38, 0x38 | 0x4D, 0xA4 | 0x4D))


class ReadTest(unittest.TestCase):
    def setUp(self):
        self.map = mapsynth.two_rooms()
        self.data = blood_map.encode(self.map)

    def assert_same(self, a, b):
        self.assertEqual((a.version, a.header, a.sky, a.notice, a.header_obfuscated),
                         (b.version, b.header._replace(numsectors=2, numwalls=12, numsprites=5), b.sky,
                          (b.notice or b'').ljust(64, b'\0') if b.major == 7 else None, b.header_obfuscated))
        self.assertEqual((a.map.sectors, a.map.walls, a.map.sprites), (b.map.sectors, b.map.walls, b.map.sprites))
        self.assertEqual((a.xsectors, a.xwalls, a.xsprites), (b.xsectors, b.xwalls, b.xsprites))

    def test_version_7_round_trip_and_byte_accounting(self):
        data = self.data
        self.assertEqual(len(data), blood_map.expected_size(0x0700, 4, (2, 12, 5), (1, 1, 2)))
        self.assertEqual(len(data), 6 + 37 + 128 + 8 + 2 * 40 + 60 + 12 * 32 + 24 + 5 * 44 + 2 * 56 + 4)
        self.assertEqual(data[:6], b'BLM\x1a\x00\x07')
        # An obfuscated mark of 0 is stored as 0x66656463 (section 5).
        self.assertEqual(data[6 + 22:6 + 26], bytes([0x63, 0x64, 0x65, 0x66]))
        self.assertEqual(int.from_bytes(data[-4:], 'little'), zlib.crc32(data[:-4]))
        got = blood_map.read(data, 'synthetic')
        self.assert_same(got, self.map)
        self.assertEqual(got.crc, zlib.crc32(data[:-4]))
        self.assertEqual(got.irregular, [])
        self.assertEqual(blood_map.encode(got), data)
        # Records are obfuscated: the first sector's clear bytes are not in the file.
        self.assertNotIn(SECTOR.pack(self.map.map.sectors[0]), data)
        # Extension records are stored in clear, right after their owner.
        at = 6 + 37 + 128 + 8 + 2 * 40
        self.assertEqual(data[at:at + 60], blood_map.XSECTOR.pack(self.map.xsectors[1]))

    def test_fields_are_reported_as_stored(self):
        got = blood_map.read(self.data)
        self.assertEqual(got.map.sprites[0].xvel, 77)
        self.assertEqual(got.xsectors[1].owner_index, 5)
        self.assertEqual(got.xsectors[1].progress, 123)
        self.assertEqual((got.xsectors[1].light_amplitude, got.xsectors[1].bob_speed, got.xsectors[1].on_floor_z),
                         (-128, -7, -4096))
        self.assertEqual(got.xwalls[9].pan_x_speed, -18)
        self.assertEqual(got.xsprites[0].param1, -3)
        self.assertEqual(got.map.sprites[4].ang, -512)

    def test_version_7_header_in_clear(self):
        self.map.header_obfuscated = False
        self.map.header = self.map.header._replace(mark=0x7474614D)
        data = blood_map.encode(self.map)
        self.assertEqual(data[6 + 22:6 + 26], b'Matt')
        self.assert_same(blood_map.read(data), self.map)

    def test_version_6_03_is_clear_and_has_no_secondary_header(self):
        self.map.version = 0x0603
        self.map.header_obfuscated = False
        self.map.notice = None
        data = blood_map.encode(self.map)
        self.assertEqual(len(data), len(self.data) - 128)
        self.assertIn(SECTOR.pack(self.map.map.sectors[0]), data)
        self.assertEqual(data[6 + 37:6 + 37 + 8], bytes([0, 0, 1, 0, 2, 0, 3, 0]))
        got = blood_map.read(data)
        self.assert_same(got, self.map)
        self.assertEqual(blood_map.encode(got), data)
        with self.assertRaisesRegex(SourceError, 'header mark'):
            blood_map.read(patch(data, 6 + 22, (0x7474614D).to_bytes(4, 'little')))

    def test_sky_list_sizes(self):
        for bits in (0, 3, 8):
            self.map.header = self.map.header._replace(pskybits=bits)
            self.map.sky = list(range(1 << bits))
            data = blood_map.encode(self.map)
            self.assertEqual(len(data), len(self.data) - 8 + 2 * (1 << bits))
            self.assertEqual(blood_map.read(data).sky, list(range(1 << bits)))

    def test_records_without_extension(self):
        m = mapsynth.square_room(sprites=3)
        data = blood_map.encode(m)
        self.assertEqual(len(data), 6 + 37 + 128 + 2 + 40 + 4 * 32 + 3 * 44 + 4)
        got = blood_map.read(data)
        self.assertEqual((got.xsectors, got.xwalls, got.xsprites), ([None], [None] * 4, [None] * 3))
        # extra 0 is "no extension record" like -1 (section 9.1).
        m.map.sprites[1] = m.map.sprites[1]._replace(extra=0)
        self.assertEqual(blood_map.read(blood_map.encode(m)).map.sprites[1].extra, 0)


class RejectTest(unittest.TestCase):
    def setUp(self):
        self.map = mapsynth.two_rooms()
        self.data = blood_map.encode(self.map)
        self.second = 6 + 37
        self.sectors = 6 + 37 + 128 + 8
        self.keys = blood_map._keys(91)

    def rejects(self, message, data):
        with self.assertRaisesRegex(SourceError, message):
            blood_map.read(data, 'probe')

    def test_container(self):
        self.rejects('too short', self.data[:40])
        self.rejects('signature', seal(b'BLN\x1a' + self.data[4:-4]))
        for version in (0x0602, 0x0701, 0x0800, 0x0500):
            self.rejects('version', seal(self.data[:4] + version.to_bytes(2, 'little') + self.data[6:-4]))
        self.rejects('checksum', self.data[:-1] + bytes([self.data[-1] ^ 1]))
        self.rejects('checksum', self.data[:100] + bytes([self.data[100] ^ 0x80]) + self.data[101:])

    def test_every_byte_is_accounted_for(self):
        self.rejects('4 unexplained bytes', seal(self.data[:-4] + bytes(4)))
        self.rejects('1 unexplained bytes', seal(self.data[:-4] + b'\0'))
        self.rejects('runs past the checksum', seal(self.data[:-5]))
        self.rejects('runs past the checksum', seal(self.data[:-4 - 56]))
        self.rejects('runs past the checksum', seal(self.data[:60]))

    def test_header(self):
        header = self.map.header._replace(numsectors=2, numwalls=12, numsprites=5)

        def with_header(**fields):
            return patch(self.data, 6, blood_map.HEADER.pack(header._replace(**fields)), blood_map.HEADER_KEY)

        self.assertEqual(with_header(), self.data)
        self.rejects('header mark', with_header(mark=1))
        self.rejects('pskybits 9', with_header(pskybits=9))
        self.rejects('pskybits -1', with_header(pskybits=-1))
        self.rejects('parallaxtype 3', with_header(parallaxtype=3))
        self.rejects('negative count', with_header(numsprites=-1))
        self.rejects('runs past the checksum', with_header(numsprites=6))
        self.rejects('unexplained bytes', with_header(numsprites=4))

    def test_secondary_header(self):
        def with_second(offset, new):
            clear = bytearray(blood_map._xor(self.data[self.second:self.second + 128], 12))
            clear[offset:offset + len(new)] = new
            return patch(self.data, self.second, bytes(clear), 12)

        self.assertEqual(with_second(0, b'synthetic'), self.data)
        self.rejects('extension record sizes', with_second(64, (52).to_bytes(4, 'little')))
        self.rejects('extension record sizes', with_second(72, (64).to_bytes(4, 'little')))
        self.rejects('padding is not zero', with_second(127, b'\x01'))
        self.rejects('not NUL padded', with_second(40, b'x'))

    def test_padding_bits_of_extension_records(self):
        at = self.sectors + 2 * 40             # the xsector of sector 1
        stored = bytearray(self.data[at:at + 60])
        stored[22] |= 0x08                     # bit 179: pad0
        self.rejects(r"sector 1: XSector: non-zero padding \['pad0'\]", patch(self.data, at, bytes(stored)))

    def test_undefined_flag_bits(self):
        def with_record(table, index, **fields):
            rows = list(getattr(self.map.map, table))
            rows[index] = rows[index]._replace(**fields)
            bmap = BuildMap(**{**dict(sectors=self.map.map.sectors, walls=self.map.map.walls,
                                      sprites=self.map.map.sprites), table: rows})
            return blood_map.encode(blood_map.BloodMap(0x0700, self.map.header, self.map.sky, bmap, self.map.xsectors,
                                                       self.map.xwalls, self.map.xsprites, notice=self.map.notice))

        self.rejects('sector 0: undefined stat bits', with_record('sectors', 0, ceilingstat=0x8000))
        self.rejects('sector 1: undefined stat bits', with_record('sectors', 1, floorstat=0x0100))
        self.rejects('wall 2: undefined cstat bits', with_record('walls', 2, cstat=0x0400))
        self.rejects('sprite 1: undefined cstat bits', with_record('sprites', 1, cstat=0x1000))
        self.rejects('sprite 1: undefined cstat bits', with_record('sprites', 1, cstat=0x0030))
        blood_map.read(with_record('sectors', 1, floorstat=0x80FF))
        blood_map.read(with_record('walls', 2, cstat=0xC3FF))
        # A structural rule of the tables (build_map) fails the read as well.
        self.rejects('point2 0 already used', with_record('walls', 2, point2=0))

    def test_encode_refuses_inconsistent_tables(self):
        self.map.xsprites[1] = blood_map.XSPRITE.make()
        with self.assertRaisesRegex(ValueError, 'disagrees'):
            blood_map.encode(self.map)


class LoadRulesTest(unittest.TestCase):
    def test_stale_fields_are_recomputed(self):
        m = mapsynth.two_rooms()
        loaded = blood_map.load_rules(m)
        self.assertEqual([s.xvel for s in loaded.map.sprites], [0, 1, 2, 3, 4])
        x = loaded.xsectors[1]
        self.assertEqual((x.owner_index, x.progress, x.marker0, x.marker1), (1, 65536, 2, 3))
        self.assertEqual(loaded.xwalls[9].owner_index, 9)
        self.assertEqual((loaded.xsprites[0].owner_index, loaded.xsprites[0].progress), (0, 0))
        self.assertEqual((loaded.xsprites[4].owner_index, loaded.xsprites[4].progress), (4, 65536))
        self.assertEqual(loaded.xsprites[0].absent_teams, 0)
        # The source object keeps the stored values.
        self.assertEqual(m.map.sprites[0].xvel, 77)
        self.assertEqual(m.xsectors[1].marker0, 0xFFFF)

    def test_version_6_copies_absent_bloodbath(self):
        m = mapsynth.two_rooms()
        m.version = 0x0603
        self.assertEqual(blood_map.load_rules(m).xsprites[0].absent_teams, 1)

    def test_marker_links(self):
        m = mapsynth.two_rooms()
        self.assertEqual(blood_map.marker_links(m), ({1: [[2], [3]]}, []))
        sprites = m.map.sprites
        sprites.append(sprites[2]._replace(lotag=8))            # a second marker0 for sector 1
        sprites.append(sprites[2]._replace(owner=0))            # owner without an xsector
        sprites.append(sprites[2]._replace(lotag=6))            # not a marker type
        sprites.append(sprites[2]._replace(owner=99))           # no such sector
        m.xsprites += [None] * 4
        self.assertEqual(blood_map.marker_links(m), ({1: [[2, 5], [3]]}, [6, 7, 8]))
        with self.assertRaisesRegex(SourceError, 'status-list order'):
            blood_map.load_rules(m)


class MotionTest(unittest.TestCase):
    def test_classes_from_the_carry_bits(self):
        m = mapsynth.two_rooms()
        outer = [(w.x, w.y) for w in m.map.walls[0:8]]
        inner = [(w.x, w.y) for w in m.map.walls[8:12]]
        self.assertEqual(blood_map.moving_points(m), {})
        self.assertEqual(blood_map.motion_class(inner, {}), 'static')
        for w in range(8, 12):
            m.map.walls[w] = m.map.walls[w]._replace(cstat=blood_map.WALL_MOVE_FORWARD)
        moving = blood_map.moving_points(m)
        self.assertEqual(moving[(384, 384)], {(1, blood_map.WALL_MOVE_FORWARD)})
        self.assertEqual(blood_map.motion_class(inner, moving), 'rigid')
        self.assertEqual(blood_map.motion_class(outer, moving), 'partial')
        m.map.walls[9] = m.map.walls[9]._replace(cstat=blood_map.WALL_MOVE_REVERSE)
        self.assertEqual(blood_map.motion_class(inner, blood_map.moving_points(m)), 'mixed')


class ExtractTest(unittest.TestCase):
    def test_all_maps_lists_the_archive_then_the_loose_files(self):
        one = blood_map.encode(mapsynth.square_room())
        two = blood_map.encode(mapsynth.two_rooms())
        with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as root:
            root = pathlib.Path(root)
            (root / 'blood.rff').write_bytes(rff.build([
                ('SEQ', 'NOTAMAP', 5, rff.FLAG_ID | rff.FLAG_CRYPT, b'SEQ\x1a' + bytes(12)),
                ('MAP', 'ZZ1', None, rff.FLAG_CRYPT, two),
                ('MAP', 'AA2', None, rff.FLAG_CRYPT, one),
            ]))
            (root / 'cryptic').mkdir()
            (root / 'cryptic' / 'cpb.MAP').write_bytes(one)
            (root / 'cryptic' / 'CPA.map').write_bytes(two)
            (root / 'cryptic' / 'notes.txt').write_bytes(b'x')
            got = list(blood_map.all_maps(Extract(root)))
            by_name = [len(blood_map.load(Extract(root), name).map.walls) for name in ('zz1', 'AA2', 'cpa', 'CPB')]
            with self.assertRaises(SourceError):
                blood_map.load(Extract(root), 'E9M9')
        self.assertEqual([(name, source) for name, source, _ in got],
                         [('ZZ1', 'RFF'), ('AA2', 'RFF'), ('CPA', 'CP'), ('CPB', 'CP')])
        self.assertEqual([data for _, _, data in got], [two, one, two, one])
        self.assertEqual(len(blood_map.read(got[0][2], got[0][0]).map.walls), 12)
        self.assertEqual(by_name, [12, 4, 12, 4])


if __name__ == '__main__':
    unittest.main()
