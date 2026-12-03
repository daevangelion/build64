# SPDX-License-Identifier: MIT
"""Build tables.dat reader (docs/formats/src-tables.md section 2). Generic Build."""
from dataclasses import dataclass
import math
import zlib

import numpy as np

from .strict import Cursor, need

SIZE = 8448
SINE_CRC = 0xEE1E7ABA
ATAN_CRC = 0xEE893D92


@dataclass(frozen=True, eq=False)
class Tables:
    sine: np.ndarray        # 2048 i16, 16384 * sin(2 pi i / 2048)
    atan: np.ndarray        # 640 i16, first half of the 1280-entry table
    font: np.ndarray        # 128 x 8 rows, bit 7 leftmost
    small_font: np.ndarray  # 128 x 8 rows
    brightness: np.ndarray  # 16 x 64, 6-bit channel -> 6-bit channel
    sine_crc: int
    atan_crc: int


def expected_sine():
    return np.array([math.trunc(16384 * math.sin(2 * math.pi * i / 2048)) for i in range(2048)], np.int16)


def parse(data, label="tables.dat"):
    need(len(data) == SIZE, f"{label}: expected {SIZE} bytes", len(data))
    c = Cursor(data, label)
    sine_raw, atan_raw = bytes(c.take(4096)), bytes(c.take(1280))
    sine = np.frombuffer(sine_raw, "<i2")
    atan = np.frombuffer(atan_raw, "<i2")
    font = np.frombuffer(bytes(c.take(1024)), np.uint8).reshape(128, 8)
    small = np.frombuffer(bytes(c.take(1024)), np.uint8).reshape(128, 8)
    bright = np.frombuffer(bytes(c.take(1024)), np.uint8).reshape(16, 64)
    c.end()
    need(np.array_equal(sine, expected_sine()), f"{label}: sine table is not trunc(16384 sin)")
    ideal = np.arctan((np.arange(640) - 639.5) / 160) * 64 * 2048 / (2 * math.pi)
    need(np.all(np.diff(atan.astype(int)) > 0) and np.max(np.abs(atan - ideal)) <= 1.0,
         f"{label}: arctangent table is off its formula")
    need(np.array_equal(bright[0], np.arange(64)) and np.all(np.diff(bright.astype(int), axis=1) >= 0)
         and np.all(bright[:, 63] == 63), f"{label}: brightness rows are not monotone maps ending at 63")
    return Tables(sine, atan, font, small, bright, zlib.crc32(sine_raw), zlib.crc32(atan_raw))


def build():
    """A valid synthetic tables.dat (tests)."""
    atan = np.round(np.arctan((np.arange(640) - 639.5) / 160) * 64 * 2048 / (2 * math.pi)).astype("<i2")
    bright = np.minimum(63, np.arange(64)[None, :] + np.arange(16)[:, None]).astype(np.uint8)
    return expected_sine().astype("<i2").tobytes() + atan.tobytes() + bytes(2048) + bright.tobytes()
