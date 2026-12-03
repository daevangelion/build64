# SPDX-License-Identifier: MIT
"""Blood screen animation (`QAV`): a 36-byte header and 204-byte frames of
8 tile layers. Source: docs/formats/src-qav.md. `read` accounts for every
byte; `encode` is its exact inverse."""
import struct
from collections import namedtuple

from .strict import SourceError

SIGNATURE = b'QAV\x1a'
VERSION = 0x0200
HEADER = struct.Struct('<4sH2siiiii8s')
FRAME_HEAD = struct.Struct('<iiB3s')    # trigger, sound, sound_priority, three zero bytes
LAYER = struct.Struct('<iiiiibBH')      # picnum, x, y, zoom, stat, shade, pal, angle
LAYERS = 8
FRAME_SIZE = FRAME_HEAD.size + LAYERS * LAYER.size
assert HEADER.size == 36 and LAYER.size == 24 and FRAME_SIZE == 204

# Section 2.4: the layer flag bits that occur and whose drawing is specified.
STAT_TRANSLUCENT, STAT_YFLIP, STAT_TRANSLUCENT_REV, STAT_MIRROR = 0x001, 0x004, 0x020, 0x100
STAT_BITS = STAT_TRANSLUCENT | STAT_YFLIP | STAT_TRANSLUCENT_REV | STAT_MIRROR

Layer = namedtuple('Layer', 'picnum x y zoom stat shade pal angle')
Frame = namedtuple('Frame', 'trigger sound sound_priority layers')
# `undefined6` and `undefined28` are the header bytes the specification
# says to ignore (left-over memory); they are kept only for `encode`.
Qav = namedtuple('Qav', 'ticks_per_frame duration origin_x origin_y frames undefined6 undefined28')


def read(data, label='qav'):
    """Decode a QAV. Every frame keeps its 8 layer slots as stored; a slot
    with picnum <= 0 is empty and its other fields mean nothing."""
    def bad(what):
        raise SourceError(f'{label}: {what}')

    if len(data) < HEADER.size:
        bad(f'{len(data)} bytes is too short for a QAV')
    signature, version, undefined6, count, ticks, duration, origin_x, origin_y, undefined28 = HEADER.unpack_from(data)
    if signature != SIGNATURE:
        bad(f'signature {signature.hex()}, expected {SIGNATURE.hex()}')
    if version != VERSION:
        bad(f'version {version:#06x}, expected {VERSION:#06x}')
    if count < 0:
        bad(f'frame_count {count}')
    if ticks <= 0:
        bad(f'ticks_per_frame {ticks}')
    if duration != count * ticks:
        bad(f'duration {duration}, expected {count} * {ticks}')
    if len(data) != HEADER.size + FRAME_SIZE * count:
        bad(f'{len(data)} bytes for {count} frames (expected {HEADER.size + FRAME_SIZE * count})')
    frames = []
    for index in range(count):
        at = HEADER.size + FRAME_SIZE * index
        trigger, sound, priority, zero = FRAME_HEAD.unpack_from(data, at)
        if zero != b'\0\0\0':
            bad(f'frame {index}: bytes 9..11 are {zero.hex()}, expected zero')
        layers = tuple(Layer._make(LAYER.unpack_from(data, at + FRAME_HEAD.size + LAYER.size * slot))
                       for slot in range(LAYERS))
        for slot, layer in enumerate(layers):
            if layer.picnum <= 0:
                continue
            if layer.stat & ~STAT_BITS:
                bad(f'frame {index} layer {slot}: stat {layer.stat:#x} has bits whose drawing is not specified')
            if layer.angle > 2047:
                bad(f'frame {index} layer {slot}: angle {layer.angle} outside 0..2047')
        frames.append(Frame(trigger, sound, priority, layers))
    return Qav(ticks, duration, origin_x, origin_y, frames, undefined6, undefined28)


def encode(qav):
    out = [HEADER.pack(SIGNATURE, VERSION, qav.undefined6, len(qav.frames), qav.ticks_per_frame, qav.duration,
                       qav.origin_x, qav.origin_y, qav.undefined28)]
    for frame in qav.frames:
        if len(frame.layers) != LAYERS:
            raise ValueError(f'{len(frame.layers)} layer slots, expected {LAYERS}')
        out.append(FRAME_HEAD.pack(frame.trigger, frame.sound, frame.sound_priority, b'\0\0\0'))
        out.extend(LAYER.pack(*layer) for layer in frame.layers)
    return b''.join(out)


def used_layers(frame):
    """The frame's used layers as (slot, layer), in drawing order."""
    return [(slot, layer) for slot, layer in enumerate(frame.layers) if layer.picnum > 0]


def tiles(qav):
    """Distinct tile numbers of the used layers in first-use order (the
    adjacency order of the tile pack, section 4)."""
    return list(dict.fromkeys(layer.picnum for frame in qav.frames for _, layer in used_layers(frame)))


def all_qavs(extract):
    """Every QAV resource of a data extract (blood.source.Extract) as (id,
    name, bytes), in archive order."""
    archive = extract.rff('BLOOD.RFF')
    for entry in archive.of_type('QAV'):
        yield entry.id, entry.name, archive.body(entry)
