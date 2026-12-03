# SPDX-License-Identifier: MIT
"""RDP texture facts the cook relies on: texel formats, how intensity bits
expand, the colour-combiner ramp, TMEM row pitch and piece splitting, and
texel packing.

TMEM rules as in libdragon rdpq_tex.c (fork revision ef443550): a row
occupies its bytes rounded up to a multiple of 8; a load may fill 4,096
bytes, or 2,048 when the format needs a palette (the upper half of TMEM
holds the TLUT).
"""
from dataclasses import dataclass

import numpy as np

TMEM_BYTES = 4096
TMEM_CI_BYTES = 2048
PIECE_ALIGN = 8
SECTION_ALIGN = 16


@dataclass(frozen=True)
class Format:
    name: str
    bpp: int
    levels: int        # intensity levels or palette entries
    alpha: bool        # can mark a texel transparent
    indexed: bool
    tmem: int

    @property
    def intensity(self):
        return not self.indexed


FORMATS = {f.name: f for f in (
    Format("I4", 4, 16, False, False, TMEM_BYTES),
    Format("IA4", 4, 8, True, False, TMEM_BYTES),      # 3 bits intensity, 1 bit alpha
    Format("I8", 8, 256, False, False, TMEM_BYTES),
    Format("IA8", 8, 16, True, False, TMEM_BYTES),     # 4 bits intensity, 4 bits alpha
    Format("CI4", 4, 16, True, True, TMEM_CI_BYTES),
    Format("CI8", 8, 256, True, True, TMEM_CI_BYTES),
)}
# Cheapest first for equal error: texel bytes, then palette bytes.
ORDER = ("I4", "IA4", "CI4", "I8", "IA8", "CI8")


def intensity8(fmt):
    """8-bit value the RDP makes of each intensity level (bit replication)."""
    f = FORMATS[fmt]
    i = np.arange(f.levels, dtype=np.int32)
    if fmt in ("I4", "IA8"):
        return i * 17
    if fmt == "IA4":
        return (i << 5) | (i << 2) | (i >> 1)
    if fmt == "I8":
        return i
    raise ValueError(fmt)


def ramp8(lo, hi, c):
    """Colour combiner (A - B) * C + D with A = hi, B = D = lo, C = texel
    intensity: per channel lo + (((hi - lo) * c + 128) >> 8), clamped."""
    lo = np.asarray(lo, np.int32)
    hi = np.asarray(hi, np.int32)
    c = np.asarray(c, np.int32)
    return np.clip(lo + (((hi - lo) * c[..., None] + 128) >> 8), 0, 255)


def framebuffer5(rgb8):
    """8-bit combiner output written to a 16-bit framebuffer without dither."""
    return np.asarray(rgb8, np.int32) >> 3


def pitch(fmt, width):
    """Bytes one row occupies in TMEM and in a cooked piece."""
    return ((width * FORMATS[fmt].bpp + 7) // 8 + PIECE_ALIGN - 1) // PIECE_ALIGN * PIECE_ALIGN


def piece_rows(fmt, width):
    rows = FORMATS[fmt].tmem // pitch(fmt, width)
    if rows < 1:
        raise ValueError(f"a {width}-texel {fmt} row does not fit TMEM")
    return rows


def pieces(fmt, width, height, overlap=0):
    """Row strips needed to hold the tile; overlap rows repeat at each seam
    (1 when adjacent strips must filter into each other)."""
    rows = piece_rows(fmt, width)
    if height <= rows:
        return 1
    if rows <= overlap:
        raise ValueError(f"{fmt} {width}: no room for {overlap} shared rows")
    return -(-(height - overlap) // (rows - overlap))


def texel_bytes(fmt, width, height, overlap=0):
    return pitch(fmt, width) * (height + overlap * (pieces(fmt, width, height, overlap) - 1))


def pad(size, align=SECTION_ALIGN):
    return (size + align - 1) // align * align


def pack(fmt, codes, opaque=None):
    """Texel rows as the RDP loads them: big-endian bit order, each row
    padded with zero to the TMEM pitch. codes: (h, w) intensity level or
    palette index; opaque: (h, w) bool for IA formats."""
    f = FORMATS[fmt]
    codes = np.asarray(codes, np.uint8)
    h, w = codes.shape
    if int(codes.max(initial=0)) >= f.levels:
        raise ValueError(f"{fmt} code out of range")
    if fmt in ("IA4", "IA8"):
        a = np.ones((h, w), bool) if opaque is None else np.asarray(opaque, bool)
        codes = (codes << 1) | a if fmt == "IA4" else (codes << 4) | (a * 15)
    codes = codes.astype(np.uint8)
    rows = np.zeros((h, pitch(fmt, w)), np.uint8)
    if f.bpp == 8:
        rows[:, :w] = codes
    else:
        padded = np.zeros((h, w + (w & 1)), np.uint8)
        padded[:, :w] = codes
        rows[:, :(w + 1) // 2] = (padded[:, 0::2] << 4) | padded[:, 1::2]
    return rows.tobytes()


def unpack(fmt, data, width, height):
    """Inverse of pack: (codes, opaque)."""
    f = FORMATS[fmt]
    rows = np.frombuffer(bytes(data), np.uint8).reshape(height, pitch(fmt, width))
    if f.bpp == 8:
        raw = rows[:, :width]
    else:
        half = rows[:, :(width + 1) // 2]
        raw = np.stack((half >> 4, half & 15), axis=-1).reshape(height, -1)[:, :width]
    if fmt == "IA4":
        return raw >> 1, (raw & 1).astype(bool)
    if fmt == "IA8":
        return raw >> 4, (raw & 15) != 0
    return raw.copy(), np.ones((height, width), bool)
