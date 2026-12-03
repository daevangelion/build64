# SPDX-License-Identifier: MIT
"""Blood sequence (`SEQ`): a 16-byte header and 8-byte bit-field frames.
Source: docs/formats/src-seq.md. `read` accounts for every byte; `encode`
is its exact inverse."""
import struct
from collections import namedtuple

from .bitrec import BitRecord
from .strict import SourceError

SIGNATURE = b'SEQ\x1a'
HEADER = struct.Struct('<4sHhhhi')      # signature, version, frame_count, ticks_per_frame, sound, flags
FLAG_LOOP, FLAG_REMOVE = 1, 2

# Section 2.2: (bit, width, sign, field).
FRAME = BitRecord('SeqFrame', 8, (
    (0, 12, 'u', 'tile'), (12, 1, 'u', 'translucent'), (13, 1, 'u', 'translucent_rev'),
    (14, 1, 'u', 'blocking'), (15, 1, 'u', 'hitscan'), (16, 8, 'u', 'xrepeat'), (24, 8, 'u', 'yrepeat'),
    (32, 8, 's', 'shade'), (40, 5, 'u', 'pal'), (45, 1, 'u', 'trigger'), (46, 1, 'u', 'smoke'),
    (47, 1, 'u', 'autoaim'), (48, 1, 'u', 'pushable'), (49, 1, 'u', 'play_sound'),
    (50, 1, 'u', 'invisible'), (51, 1, 'u', 'xflip'), (52, 1, 'u', 'yflip'),
    (53, 4, 'u', 'tile_high'), (57, 7, 'u', 'reserved'),
), zero=('reserved',))

Seq = namedtuple('Seq', 'version ticks_per_frame sound flags frames slack')


def read(data, label='seq'):
    """Decode a sequence. `slack` is the unused record some resources carry
    after the last frame (section 2.3): b'' or 8 bytes, kept so that
    `encode` reproduces the resource."""
    def bad(what):
        raise SourceError(f'{label}: {what}')

    if len(data) < HEADER.size:
        bad(f'{len(data)} bytes is too short for a sequence')
    signature, version, count, ticks, sound, flags = HEADER.unpack_from(data)
    if signature != SIGNATURE:
        bad(f'signature {signature.hex()}, expected {SIGNATURE.hex()}')
    if version >> 8 != 3:
        bad(f'version {version >> 8}.{version & 255:02d} (major must be 3)')
    if count < 0:
        bad(f'frame_count {count}')
    if ticks <= 0:
        bad(f'ticks_per_frame {ticks}')
    if flags & ~(FLAG_LOOP | FLAG_REMOVE):
        bad(f'undefined flags {flags:#x}')
    end = HEADER.size + FRAME.size * count
    if len(data) not in (end, end + FRAME.size):
        bad(f'{len(data)} bytes for {count} frames (expected {end} or {end + FRAME.size})')
    frames = [FRAME.unpack(data, HEADER.size + FRAME.size * i, f'{label}: frame {i}: ') for i in range(count)]
    if not version & 255:
        # Minor 0: the game ignores tile_high, so a non-zero value would make
        # the tile number ambiguous.
        for i, frame in enumerate(frames):
            if frame.tile_high:
                bad(f'frame {i}: tile_high {frame.tile_high} in a version-3.00 sequence')
    return Seq(version, ticks, sound, flags, frames, bytes(data[end:]))


def encode(seq):
    if len(seq.slack) not in (0, FRAME.size):
        raise ValueError('slack must be empty or one record')
    return (HEADER.pack(SIGNATURE, seq.version, len(seq.frames), seq.ticks_per_frame, seq.sound, seq.flags)
            + b''.join(FRAME.pack(frame) for frame in seq.frames) + seq.slack)


def tile(frame):
    """The frame's tile number (section 2.2)."""
    return frame.tile + (frame.tile_high << 12)


def tiles(seq):
    """Distinct tile numbers in first-use order: the sequence's static tile
    set, in the adjacency order of the tile pack (section 4)."""
    return list(dict.fromkeys(tile(frame) for frame in seq.frames))


def all_seqs(extract):
    """Every SEQ resource of a data extract (blood.source.Extract) as (id,
    name, bytes), in archive order. Sequences are addressed by id; names
    repeat."""
    archive = extract.rff('BLOOD.RFF')
    for entry in archive.of_type('SEQ'):
        yield entry.id, entry.name, archive.body(entry)
