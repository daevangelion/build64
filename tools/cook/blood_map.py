# SPDX-License-Identifier: MIT
"""Blood map file (`BLM`): signature, header, secondary header, sky tile
offsets, the Build version-7 tables with Blood's extension records, and the
checksum. Source: docs/formats/src-map.md.

`read` reports every field as stored and accounts for every byte; `encode`
is its exact inverse (tests build their inputs with it, and re-encoding a
file must give the same bytes). `load_rules` applies the rules the original
runs once when it loads a map (sections 8.3, 9.3, 9.4, 9.7)."""
import zlib

from . import build_map
from .bitrec import BitRecord
from .build_map import SECTOR, SPRITE, WALL, BuildMap, Record
from .strict import SourceError

SIGNATURE = b'BLM\x1a'
VERSIONS = (0x0700, 0x0603)
MARKS = (0, 0x7474614D, 0x4D617474)
HEADER_KEY = 0x4D
XSECTOR_SIZE, XWALL_SIZE, XSPRITE_SIZE = 60, 24, 56

HEADER = Record('Header', 37, (
    (0, 'i32', 'posx'), (4, 'i32', 'posy'), (8, 'i32', 'posz'), (12, 'i16', 'ang'),
    (14, 'i16', 'cursectnum'), (16, 'i16', 'pskybits'), (18, 'i32', 'visibility'),
    (22, 'u32', 'mark'), (26, 'u8', 'parallaxtype'), (27, 'i32', 'revision'),
    (31, 'i16', 'numsectors'), (33, 'i16', 'numwalls'), (35, 'i16', 'numsprites'),
))

# Section 9.5: (bit, width, sign, field).
XSECTOR = BitRecord('XSector', XSECTOR_SIZE, (
    (0, 14, 's', 'owner_index'), (14, 1, 'u', 'state'), (15, 17, 'u', 'progress'),
    (32, 16, 'u', 'param'), (48, 10, 'u', 'tx_channel'), (58, 3, 'u', 'wave_on'),
    (61, 3, 'u', 'wave_off'), (64, 10, 'u', 'rx_channel'), (74, 8, 'u', 'command'),
    (82, 1, 'u', 'send_on'), (83, 1, 'u', 'send_off'), (84, 12, 'u', 'travel_time_on'),
    (96, 12, 'u', 'hold_time_on'), (108, 1, 'u', 'rest_state'), (109, 1, 'u', 'interruptible'),
    (110, 8, 's', 'light_amplitude'), (118, 8, 'u', 'light_freq'), (126, 1, 'u', 'hold_flag_on'),
    (127, 1, 'u', 'hold_flag_off'), (128, 8, 'u', 'light_phase'), (136, 4, 'u', 'light_wave'),
    (140, 1, 'u', 'light_always'), (141, 1, 'u', 'light_floor'), (142, 1, 'u', 'light_ceiling'),
    (143, 1, 'u', 'light_walls'), (144, 8, 's', 'light_scratch'), (152, 1, 'u', 'pan_always'),
    (153, 1, 'u', 'pan_floor'), (154, 1, 'u', 'pan_ceiling'), (155, 1, 'u', 'pan_drag'),
    (156, 1, 'u', 'underwater'), (157, 3, 'u', 'depth'), (160, 8, 'u', 'pan_speed'),
    (168, 11, 'u', 'pan_angle'), (179, 1, 'u', 'pad0'), (180, 1, 'u', 'decoupled'),
    (181, 1, 'u', 'one_shot'), (182, 1, 'u', 'latched'), (183, 3, 'u', 'key'),
    (186, 1, 'u', 'trig_push'), (187, 1, 'u', 'trig_vector'), (188, 1, 'u', 'trig_reserved'),
    (189, 1, 'u', 'trig_enter'), (190, 1, 'u', 'trig_exit'), (191, 1, 'u', 'trig_wall_push'),
    (192, 1, 'u', 'colored_light'), (193, 1, 'u', 'pad1'), (194, 12, 'u', 'travel_time_off'),
    (206, 12, 'u', 'hold_time_off'), (218, 1, 'u', 'stop_flag_on'), (219, 1, 'u', 'stop_flag_off'),
    (220, 4, 'u', 'ceiling_pal2'), (224, 32, 's', 'off_ceiling_z'), (256, 32, 's', 'on_ceiling_z'),
    (288, 32, 's', 'off_floor_z'), (320, 32, 's', 'on_floor_z'), (352, 16, 'u', 'marker0'),
    (368, 16, 'u', 'marker1'), (384, 1, 'u', 'crush'), (385, 8, 'u', 'ceiling_xpan_frac'),
    (393, 8, 'u', 'ceiling_ypan_frac'), (401, 8, 'u', 'floor_xpan_frac'), (409, 3, 'u', 'damage_type'),
    (412, 4, 'u', 'floor_pal2'), (416, 8, 'u', 'floor_ypan_frac'), (424, 1, 'u', 'locked'),
    (425, 10, 'u', 'wind_speed'), (435, 11, 'u', 'wind_angle'), (446, 1, 'u', 'wind_always'),
    (447, 1, 'u', 'monster_lockout'), (448, 11, 'u', 'bob_theta'), (459, 5, 'u', 'bob_z_range'),
    (464, 12, 's', 'bob_speed'), (476, 1, 'u', 'bob_always'), (477, 1, 'u', 'bob_floor'),
    (478, 1, 'u', 'bob_ceiling'), (479, 1, 'u', 'bob_rotate'),
), zero=('pad0', 'pad1'))

# Section 9.6.
XWALL = BitRecord('XWall', XWALL_SIZE, (
    (0, 14, 's', 'owner_index'), (14, 1, 'u', 'state'), (15, 17, 'u', 'progress'),
    (32, 16, 's', 'param'), (48, 10, 'u', 'tx_channel'), (58, 6, 'u', 'pad0'),
    (64, 10, 'u', 'rx_channel'), (74, 8, 'u', 'command'), (82, 1, 'u', 'send_on'),
    (83, 1, 'u', 'send_off'), (84, 12, 'u', 'travel_time'), (96, 12, 'u', 'hold_time'),
    (108, 1, 'u', 'rest_state'), (109, 1, 'u', 'interruptible'), (110, 1, 'u', 'pan_always'),
    (111, 8, 's', 'pan_x_speed'), (119, 8, 's', 'pan_y_speed'), (127, 1, 'u', 'decoupled'),
    (128, 1, 'u', 'one_shot'), (129, 1, 'u', 'latched'), (130, 3, 'u', 'key'),
    (133, 1, 'u', 'trig_push'), (134, 1, 'u', 'trig_vector'), (135, 1, 'u', 'trig_reserved'),
    (136, 2, 'u', 'pad1'), (138, 8, 'u', 'xpan_frac'), (146, 8, 'u', 'ypan_frac'),
    (154, 1, 'u', 'locked'), (155, 1, 'u', 'monster_lockout'), (156, 4, 'u', 'pad2'),
    (160, 32, 'u', 'pad3'),
), zero=('pad0', 'pad1', 'pad2', 'pad3'))

# Section 9.7.
XSPRITE = BitRecord('XSprite', XSPRITE_SIZE, (
    (0, 14, 's', 'owner_index'), (14, 1, 'u', 'state'), (15, 17, 'u', 'progress'),
    (32, 10, 'u', 'tx_channel'), (42, 10, 'u', 'rx_channel'), (52, 8, 'u', 'command'),
    (60, 1, 'u', 'send_on'), (61, 1, 'u', 'send_off'), (62, 2, 'u', 'wave'),
    (64, 12, 'u', 'travel_time'), (76, 12, 'u', 'hold_time'), (88, 1, 'u', 'rest_state'),
    (89, 1, 'u', 'interruptible'), (90, 2, 'u', 'pad0'), (92, 2, 'u', 'respawn_pending'),
    (94, 1, 'u', 'pad1'), (95, 1, 'u', 'absent_teams'), (96, 8, 'u', 'drop_item'),
    (104, 1, 'u', 'decoupled'), (105, 1, 'u', 'one_shot'), (106, 1, 'u', 'latched'),
    (107, 3, 'u', 'key'), (110, 1, 'u', 'trig_push'), (111, 1, 'u', 'trig_vector'),
    (112, 1, 'u', 'trig_impact'), (113, 1, 'u', 'trig_pickup'), (114, 1, 'u', 'trig_touch'),
    (115, 1, 'u', 'trig_sight'), (116, 1, 'u', 'trig_proximity'), (117, 2, 'u', 'pad2'),
    (119, 5, 'u', 'absent_skill'), (124, 1, 'u', 'absent_single'), (125, 1, 'u', 'absent_bloodbath'),
    (126, 1, 'u', 'absent_coop'), (127, 1, 'u', 'monster_lockout'), (128, 16, 's', 'param1'),
    (144, 16, 's', 'param2'), (160, 16, 's', 'param3'), (176, 11, 'u', 'goal_angle'),
    (187, 2, 's', 'dodge_dir'), (189, 1, 'u', 'locked'), (190, 2, 'u', 'medium'),
    (192, 2, 'u', 'respawn'), (194, 16, 'u', 'param4'), (210, 6, 'u', 'pad3'),
    (216, 8, 'u', 'lock_msg'), (224, 12, 'u', 'health'), (236, 1, 'u', 'deaf'),
    (237, 1, 'u', 'ambush'), (238, 1, 'u', 'guard'), (239, 1, 'u', 'flag4'),
    (240, 16, 's', 'target'), (256, 32, 's', 'target_x'), (288, 32, 's', 'target_y'),
    (320, 32, 's', 'target_z'), (352, 16, 'u', 'burn_time'), (368, 16, 's', 'burn_source'),
    (384, 16, 'u', 'height'), (400, 16, 'u', 'state_timer'), (416, 32, 'u', 'runtime_slot'),
), zero=('pad0', 'pad1', 'pad2', 'pad3'))

# Section 8.4: flag bits that have a meaning in a Blood map. Any other bit
# is data the specification does not explain.
CEILINGSTAT_BITS = 0x00FF
FLOORSTAT_BITS = 0x80FF
WALL_CSTAT_BITS = 0xC3FF
SPRITE_CSTAT_BITS = 0xE3FF
WALL_MOVE_FORWARD, WALL_MOVE_REVERSE = 0x4000, 0x8000
SPRITE_MOVE_FORWARD, SPRITE_MOVE_REVERSE = 0x2000, 0x4000

# Section 9.3: marker sprites live on status list 10; these types set the
# owner sector's marker0, type 4 its marker1.
MARKER_STATNUM = 10
MARKER0_TYPES = (3, 5, 8)
MARKER1_TYPES = (4,)


class BloodMap:
    """One map as stored. `xsectors`, `xwalls`, `xsprites` run parallel to
    the tables of `map` and hold the extension record or None."""

    def __init__(self, version, header, sky, bmap, xsectors, xwalls, xsprites,
                 header_obfuscated=True, notice=None, crc=None, label='map'):
        self.version = version
        self.header = header
        self.header_obfuscated = header_obfuscated
        self.notice = notice            # the 64 text bytes of the secondary header (version 7)
        self.sky = list(sky)
        self.map = bmap
        self.xsectors = list(xsectors)
        self.xwalls = list(xwalls)
        self.xsprites = list(xsprites)
        self.crc = crc
        self.label = label
        self.irregular = []             # set by `read`: the irregular records build_map allows

    @property
    def major(self):
        return self.version >> 8


def _xor(data, key):
    """Section 2: byte i of the range is XORed with (key + i) AND 255."""
    n = len(data)
    stream = int.from_bytes(bytes((key + i) & 255 for i in range(n)), 'little')
    return (int.from_bytes(data, 'little') ^ stream).to_bytes(n, 'little')


def _keys(revision):
    """Record keys of a version-7 file: sector, wall, sprite."""
    return (revision * 40) & 255, ((revision * 40) & 255) | 0x4D, ((revision * 44) & 255) | 0x4D


def expected_size(version, nsky, counts, xcounts):
    """Section 3's file size formula."""
    sectors, walls, sprites = counts
    xsectors, xwalls, xsprites = xcounts
    return (6 + HEADER.size + (128 if version >> 8 == 7 else 0) + 2 * nsky
            + SECTOR.size * sectors + XSECTOR_SIZE * xsectors + WALL.size * walls + XWALL_SIZE * xwalls
            + SPRITE.size * sprites + XSPRITE_SIZE * xsprites + 4)


def read(data, label='map'):
    """Decode a map. Fails on anything docs/formats/src-map.md does not
    explain: every byte of `data` is consumed by a named field."""
    def bad(what):
        raise SourceError(f'{label}: {what}')

    size = len(data)
    if size < 6 + HEADER.size + 4:
        bad(f'{size} bytes is too short for a map')
    if data[:4] != SIGNATURE:
        bad(f'signature {data[:4].hex()}, expected {SIGNATURE.hex()}')
    version = int.from_bytes(data[4:6], 'little')
    if version not in VERSIONS:
        bad(f'version {version >> 8}.{version & 255:02d} (only 7.00 and 6.03 are specified)')
    v7 = version >> 8 == 7
    stored_crc = int.from_bytes(data[-4:], 'little')
    if zlib.crc32(data[:-4]) != stored_crc:
        bad(f'checksum {stored_crc:08x}, computed {zlib.crc32(data[:-4]):08x}')
    body_end = size - 4
    pos = 6

    def take(n, what):
        nonlocal pos
        if pos + n > body_end:
            bad(f'{what} at offset {pos} runs past the checksum at {body_end} (file too short)')
        pos += n
        return data[pos - n:pos]

    raw = take(HEADER.size, 'header')
    obfuscated = int.from_bytes(raw[22:26], 'little') not in MARKS
    header = HEADER.unpack(_xor(raw, HEADER_KEY) if obfuscated else raw)
    if header.mark not in (MARKS if v7 else (0,)):
        bad(f'header mark {header.mark:#010x}')
    if not 0 <= header.pskybits <= 8:
        bad(f'pskybits {header.pskybits} outside 0..8')
    if header.parallaxtype > 2:
        bad(f'parallaxtype {header.parallaxtype} outside 0..2')
    if min(header.numsectors, header.numwalls, header.numsprites) < 0:
        bad(f'negative count {header.numsectors}, {header.numwalls}, {header.numsprites}')

    notice = None
    if v7:
        second = _xor(take(128, 'secondary header'), header.numwalls)
        notice = second[:64]
        if notice.rstrip(b'\0').find(b'\0') >= 0:
            bad('secondary header text is not NUL padded')
        sizes = tuple(int.from_bytes(second[64 + 4 * i:68 + 4 * i], 'little', signed=True) for i in range(3))
        if sizes != (XSPRITE_SIZE, XWALL_SIZE, XSECTOR_SIZE):
            bad(f'extension record sizes {sizes}, expected {(XSPRITE_SIZE, XWALL_SIZE, XSECTOR_SIZE)}')
        if any(second[76:]):
            bad('secondary header padding is not zero')

    nsky = 1 << header.pskybits
    raw = take(2 * nsky, 'sky tile offsets')
    if v7:
        raw = _xor(raw, 2 * nsky)
    sky = [int.from_bytes(raw[2 * i:2 * i + 2], 'little', signed=True) for i in range(nsky)]

    keys = _keys(header.revision) if v7 else (None, None, None)

    def table(count, record, xrecord, key, what):
        stream = int.from_bytes(bytes((key + i) & 255 for i in range(record.size)), 'little') if v7 else 0
        rows, extra = [], []
        for index in range(count):
            raw = take(record.size, f'{what} {index}')
            if stream:
                raw = (int.from_bytes(raw, 'little') ^ stream).to_bytes(record.size, 'little')
            row = record.unpack(raw)
            rows.append(row)
            if row.extra > 0:
                extra.append(xrecord.unpack(take(xrecord.size, f'x{what} of {what} {index}'), 0,
                                            f'{label}: {what} {index}: '))
            else:
                extra.append(None)
        return rows, extra

    sectors, xsectors = table(header.numsectors, SECTOR, XSECTOR, keys[0], 'sector')
    walls, xwalls = table(header.numwalls, WALL, XWALL, keys[1], 'wall')
    sprites, xsprites = table(header.numsprites, SPRITE, XSPRITE, keys[2], 'sprite')
    if pos != body_end:
        bad(f'{body_end - pos} unexplained bytes between the last sprite and the checksum')

    for i, sector in enumerate(sectors):
        if sector.ceilingstat & ~CEILINGSTAT_BITS or sector.floorstat & ~FLOORSTAT_BITS:
            bad(f'sector {i}: undefined stat bits {sector.ceilingstat:#06x} / {sector.floorstat:#06x}')
    for i, wall in enumerate(walls):
        if wall.cstat & ~WALL_CSTAT_BITS:
            bad(f'wall {i}: undefined cstat bits {wall.cstat:#06x}')
    for i, sprite in enumerate(sprites):
        if sprite.cstat & ~SPRITE_CSTAT_BITS or (sprite.cstat >> build_map.SPRITE_ALIGN_SHIFT) & 3 == 3:
            bad(f'sprite {i}: undefined cstat bits {sprite.cstat:#06x}')

    bmap = BuildMap(sectors, walls, sprites, label)
    out = BloodMap(version, header, sky, bmap, xsectors, xwalls, xsprites, obfuscated, notice, stored_crc, label)
    out.irregular = bmap.validate()
    return out


def encode(m):
    """The file bytes of a BloodMap: the exact inverse of `read`. The header
    counts, the extension record order and the checksum come from the
    tables; `m.crc` is ignored."""
    bmap = m.map
    v7 = m.major == 7
    header = m.header._replace(numsectors=len(bmap.sectors), numwalls=len(bmap.walls), numsprites=len(bmap.sprites))
    out = bytearray(SIGNATURE)
    out += m.version.to_bytes(2, 'little')
    raw = HEADER.pack(header)
    out += _xor(raw, HEADER_KEY) if m.header_obfuscated else raw
    if v7:
        notice = (m.notice or b'').ljust(64, b'\0')
        if len(notice) != 64:
            raise ValueError('notice longer than 64 bytes')
        second = notice + b''.join(n.to_bytes(4, 'little') for n in (XSPRITE_SIZE, XWALL_SIZE, XSECTOR_SIZE))
        out += _xor(second.ljust(128, b'\0'), header.numwalls)
    if len(m.sky) != 1 << header.pskybits:
        raise ValueError(f'{len(m.sky)} sky offsets for pskybits {header.pskybits}')
    raw = b''.join(v.to_bytes(2, 'little', signed=True) for v in m.sky)
    out += _xor(raw, 2 * len(m.sky)) if v7 else raw
    keys = _keys(header.revision)
    for rows, extra, record, xrecord, key in ((bmap.sectors, m.xsectors, SECTOR, XSECTOR, keys[0]),
                                               (bmap.walls, m.xwalls, WALL, XWALL, keys[1]),
                                               (bmap.sprites, m.xsprites, SPRITE, XSPRITE, keys[2])):
        if len(rows) != len(extra):
            raise ValueError(f'{record.name}: {len(rows)} records, {len(extra)} extension slots')
        for row, x in zip(rows, extra):
            if (row.extra > 0) != (x is not None):
                raise ValueError(f'{record.name}: extra {row.extra} disagrees with its extension record')
            raw = record.pack(row)
            out += _xor(raw, key) if v7 else raw
            if x is not None:
                out += xrecord.pack(x)
    out += zlib.crc32(bytes(out)).to_bytes(4, 'little')
    return bytes(out)


def marker_links(m):
    """Section 9.3. Returns (links, orphans): links[sector] = [marker0
    candidates, marker1 candidates] as sprite indices in file order;
    orphans are status-10 sprites that match neither rule (the original
    deletes them)."""
    links, orphans = {}, []
    nsect = len(m.map.sectors)
    for index, sprite in enumerate(m.map.sprites):
        if sprite.statnum != MARKER_STATNUM:
            continue
        slot = 0 if sprite.lotag in MARKER0_TYPES else 1 if sprite.lotag in MARKER1_TYPES else None
        if slot is None or not 0 <= sprite.owner < nsect or m.xsectors[sprite.owner] is None:
            orphans.append(index)
            continue
        links.setdefault(sprite.owner, [[], []])[slot].append(index)
    return links, orphans


def load_rules(m):
    """The map with the fields the original recomputes at load: sprite
    `xvel` = its index; `owner_index` = the owner's index; `progress` =
    state * 65536; xsector `marker0`/`marker1` from the marker sprites;
    version 6: `absent_teams` = `absent_bloodbath`.

    The marker rule depends on status-list order when one sector has two
    markers for the same slot; the specification does not give that order,
    so such a map fails here instead of guessing."""
    bmap = m.map
    sprites = [sprite._replace(xvel=index) for index, sprite in enumerate(bmap.sprites)]

    def fix(x, index):
        return None if x is None else x._replace(owner_index=index, progress=x.state << 16)

    xsectors = [fix(x, index) for index, x in enumerate(m.xsectors)]
    xwalls = [fix(x, index) for index, x in enumerate(m.xwalls)]
    xsprites = [fix(x, index) for index, x in enumerate(m.xsprites)]
    if m.major == 6:
        xsprites = [None if x is None else x._replace(absent_teams=x.absent_bloodbath) for x in xsprites]
    links, _orphans = marker_links(m)
    for sector, slots in links.items():
        for slot, field in enumerate(('marker0', 'marker1')):
            if len(slots[slot]) > 1:
                raise SourceError(f'{m.label}: sector {sector} has {len(slots[slot])} {field} sprites '
                                  f'{slots[slot]}; the winner depends on status-list order')
            if slots[slot]:
                xsectors[sector] = xsectors[sector]._replace(**{field: slots[slot][0]})
    return BloodMap(m.version, m.header, m.sky, BuildMap(bmap.sectors, bmap.walls, sprites, m.label),
                    xsectors, xwalls, xsprites, m.header_obfuscated, m.notice, m.crc, m.label)


def moving_points(m):
    """The (x, y) of every wall whose cstat says the wall is carried by its
    sector's motion (section 8.4, bits 14 and 15), mapped to the set of
    (sector, bit) that carry it. This is all the file says about motion
    in the map's plane; what the motion is belongs to the game."""
    out = {}
    owner = m.map.wall_sectors()
    for index, wall in enumerate(m.map.walls):
        for bit in (WALL_MOVE_FORWARD, WALL_MOVE_REVERSE):
            if wall.cstat & bit:
                out.setdefault((wall.x, wall.y), set()).add((owner[index], bit))
    return out


def motion_class(points, moving):
    """How a sector's outline can change when carried walls move, given
    `moving_points`: 'static' (no point of it is carried), 'rigid' (every
    point is carried by one sector in one direction: the outline moves as a
    whole), 'mixed' (every point is carried, but not by one carrier) or
    'partial' (some points are carried and some are not: the shape
    changes)."""
    carriers = [moving.get(point) for point in set(points)]
    if not any(carriers):
        return 'static'
    if not all(carriers):
        return 'partial'
    common = set.intersection(*carriers)
    return 'rigid' if common and all(len(c) == 1 for c in carriers) else 'mixed'


def all_maps(extract):
    """Every map of a data extract (blood.source.Extract) as (name, source,
    bytes): the MAP resources of BLOOD.RFF in archive order (source 'RFF'),
    then the loose cryptic/*.MAP files in file-name order (source 'CP')."""
    archive = extract.rff('BLOOD.RFF')
    for entry in archive.of_type('MAP'):
        yield entry.name, 'RFF', archive.body(entry)
    loose = [name for name in extract.names() if name.startswith('cryptic/') and name.endswith('.map')]
    for name in sorted(loose, key=str.upper):
        yield name[len('cryptic/'):-len('.map')].upper(), 'CP', extract.file(name)


def load(extract, name):
    """The map called `name` (any letter case), decoded: the loose file
    cryptic/NAME.MAP when the extract has one (docs/formats/src-rff.md
    section 5, external files come first), else the MAP resource of
    BLOOD.RFF."""
    loose = f'cryptic/{name}.map'
    data = extract.file(loose) if extract.has(loose) else extract.rff('BLOOD.RFF').get_name('MAP', name.upper())
    return read(data, name.upper())
