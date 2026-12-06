# SPDX-License-Identifier: MIT
"""Palette, shade/lookup table and translucency table readers
(docs/formats/src-palette.md sections 2-4). Generic Build: the containers
(archive resources, file names) belong to the game front end."""
import numpy as np

from .strict import need

TRANSPARENT = 255


def _array(data, shape, label):
    size = int(np.prod(shape))
    need(len(data) == size, f"{label}: expected {size} bytes", len(data))
    out = np.frombuffer(bytes(data), np.uint8).reshape(shape).copy()
    out.setflags(write=False)
    return out


def palette(data, label="palette"):
    """256 x (R, G, B), 8-bit."""
    return _array(data, (256, 3), label)


def display_palette(pal):
    """The palette as displayed: entry 255 is forced to black after loading."""
    out = np.array(pal, np.uint8)
    out[TRANSPARENT] = 0
    out.setflags(write=False)
    return out


def shade_table(data, label="shade table", rows=64):
    """rows x 256 palette indices: table[shade][index]; row 0 is brightest."""
    return _array(data, (rows, 256), label)


def translucency(data, label="translucency"):
    """256 x 256 palette indices, table[i][j] is about 2/3 i + 1/3 j."""
    table = _array(data, (256, 256), label)
    diag = np.arange(255)
    need(np.array_equal(table[diag, diag], diag), f"{label}: blend of a colour with itself is not that colour")
    return table


def lookup(data, label="lookup"):
    """One 256-entry palette index remap."""
    return _array(data, (256,), label)


def palette_dat(data, label="palette.dat"):
    """The plain Build palette file (public format): 256 x RGB at 6 bits a
    level, u16 numshades, numshades x 256 shade table (row 0 brightest),
    256 x 256 translucency table, nothing after. Returns (palette as stored,
    shade table, translucency table). Shadow Warrior's has 32 shades, and
    three entries of its translucency diagonal are not the colour itself
    (so `translucency`'s check does not apply)."""
    data = bytes(data)
    need(len(data) >= 770, f"{label}: too short", len(data))
    shades = int.from_bytes(data[768:770], "little")
    need(0 < shades <= 256 and len(data) == 770 + 256 * shades + 65536,
         f"{label}: {len(data)} bytes for {shades} shades")
    pal = _array(data[:768], (256, 3), label)
    need(int(pal.max()) < 64, f"{label}: palette is not 6-bit")
    return (pal, _array(data[770:770 + 256 * shades], (shades, 256), label),
            _array(data[770 + 256 * shades:], (256, 256), label))


def widen6(pal):
    """A 6-bit palette at 8 bits a level: (v << 2) | (v >> 4), 63 -> 255."""
    pal = np.asarray(pal, np.uint8)
    out = (pal << 2) | (pal >> 4)
    out.setflags(write=False)
    return out
