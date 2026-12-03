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
