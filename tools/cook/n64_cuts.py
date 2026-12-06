# SPDX-License-Identifier: MIT
"""Cutscene frame sequences for the cart (reader: engine/cut/cut.c):
ANM animations (src_anm) re-coded as RunSkipDump deltas, the source's own
coding, which the CPU plays with copies and fills into one 8-bit frame
buffer converted through the animation's palette.

Section "B64V" (big endian):
    header 16    "B64V", version 2, animations A, 0
    A rows 16    u16 width, u16 height, u16 period (a frame's time in
                 1/120 s; 0: none whole), u16 frames F, u32 offset of the
                 animation's block from the section start (a multiple of
                 16), u32 its bytes
    block        256 x u16 RGBA5551 palette (index 255 included), then
                 (F + 1) x u32 offsets of each frame's stream from the
                 block start (the last: the end), then the streams, the
                 block padded to 16

A frame's stream draws it over the previous frame (frame 0 over zeros);
the player reads a frame's stream by its offsets with one cart read
(pieces of 4 KiB at most) and decodes it at the frame's time.

Version 2 (docs/specs/duke-cook.md 7, Main 2026-12-06) replaced version 1's
rate (frames per second as stored) by the period, which the engine gives
the game (eng_cut_period): a game whose call sites choose their own frame
times (Duke Nukem 3D: 9, 10, 14 or 18) passes them as `periods`; otherwise
a row's period is 120 / the file's rate where that is whole, else 0 (Shadow
Warrior's SWEND.ANM, 7 frames a second: its game gives its own frame times).

`scale` 2 decimates each frame to every second pixel of every second row
(the cut proposed for an over-budget cart) before coding."""
import struct

import numpy as np

from . import colour, src_anm
from .strict import need

MAGIC, VERSION = b"B64V", 2
HEADER = struct.Struct(">4sIII")
ROW = struct.Struct(">HHHHII")
MIN_RUN = 4          # a run of this many equal changed pixels is coded as a run


def _pad(data):
    return bytes(data) + bytes(-len(data) % 16)


def _skip(out, k):
    while k:
        if k < 128:
            out += bytes([0x80 | k])
            return
        n = min(k, 0x7FFF)
        out += b"\x80" + n.to_bytes(2, "little")
        k -= n


def _run(out, count, value):
    while count:
        if count <= 255:
            out += bytes([0, count, value])
            return
        n = min(count, 0x3FFF)
        out += b"\x80" + (0xC000 | n).to_bytes(2, "little") + bytes([value])
        count -= n


def _dump(out, data):
    at = 0
    while at < len(data):
        n = min(len(data) - at, 127 if len(data) - at < 128 else 0x3FFF)
        if n < 128:
            out += bytes([n])
        else:
            out += b"\x80" + (0x8000 | n).to_bytes(2, "little")
        out += data[at:at + n]
        at += n


def encode(previous, current):
    """The RunSkipDump stream (src_anm.run_skip_dump) that turns `previous`
    into `current` (flat uint8 arrays of one size): unchanged pixels are
    skipped (a final skip is left out), runs of MIN_RUN or more equal
    changed pixels are runs, the rest dumps; then the stop code."""
    previous = np.asarray(previous, np.uint8).ravel()
    current = np.asarray(current, np.uint8).ravel()
    need(previous.shape == current.shape, "frames of different sizes")
    changed = np.flatnonzero(previous != current)
    out, at = bytearray(), 0
    if len(changed):
        # spans of changed pixels, joined across gaps of one unchanged pixel
        # (a one-byte skip between two dumps costs more than dumping it)
        breaks = np.flatnonzero(np.diff(changed) > 2)
        starts = np.concatenate(([changed[0]], changed[breaks + 1]))
        ends = np.concatenate((changed[breaks] + 1, [changed[-1] + 1]))
        cur = current.tobytes()
        for s, e in zip(starts.tolist(), ends.tolist()):
            _skip(out, s - at)
            span = current[s:e]
            edges = np.flatnonzero(np.diff(span)) + 1
            bounds = np.concatenate(([0], edges, [len(span)]))
            pending = s
            for a, b in zip(bounds[:-1].tolist(), bounds[1:].tolist()):
                if b - a >= MIN_RUN:
                    _dump(out, cur[pending:s + a])
                    _run(out, b - a, cur[s + a])
                    pending = s + b
            _dump(out, cur[pending:e])
            at = e
    return bytes(out + b"\x80\x00\x00")


def frames_at(anim, scale):
    need(scale in (1, 2), "scale 1 or 2", scale)
    return [np.ascontiguousarray(f[::scale, ::scale]) for f in anim.frames]


def block(anim, scale=1):
    """(the animation's block, width, height) at `scale`."""
    frames = frames_at(anim, scale)
    height, width = frames[0].shape
    rgb = colour.to5(anim.palette)
    words = colour.rgba5551(rgb).astype(">u2")
    streams, previous = [], np.zeros(width * height, np.uint8)
    for f in frames:
        streams.append(encode(previous, f))
        check = previous.copy()
        src_anm.run_skip_dump(streams[-1], check)
        need(np.array_equal(check, f.ravel()), "cutscene stream does not decode to its frame")
        previous = f.ravel()
    head = len(words) * 2 + 4 * (len(streams) + 1)
    offsets, at = [], head
    for s in streams:
        offsets.append(at)
        at += len(s)
    offsets.append(at)
    body = words.tobytes() + struct.pack(f">{len(offsets)}I", *offsets) + b"".join(streams)
    return _pad(body), width, height


def period_of(anim):
    """120 / the file's rate in 1/120 s where that is whole, else 0: the
    row's period when the game gives none."""
    return 120 // anim.rate if anim.rate > 0 and 120 % anim.rate == 0 else 0


def section(anims, scale=1, periods=None):
    """(section bytes, report) of [(name, src_anm.Anim)]. periods: one u16
    per row, the frame period in 1/120 s; None: period_of each file."""
    need(periods is None or len(periods) == len(anims), "one period per animation", len(anims))
    rows, blocks, report = [], [], {}
    at = HEADER.size + ROW.size * len(anims)
    at += -at % 16
    for k, (name, anim) in enumerate(anims):
        data, width, height = block(anim, scale)
        period = period_of(anim) if periods is None else periods[k]
        need(len(anim.frames) <= 0xFFFF, "too many frames", name)
        need(0 <= period <= 0xFFFF, "period outside 0..65535", name)
        rows.append(ROW.pack(width, height, period, len(anim.frames), at, len(data)))
        blocks.append(data)
        report[name] = {"width": width, "height": height, "rate": anim.rate, "period": period, "frames": len(anim.frames),
                        "seconds": round(len(anim.frames) * period / 120, 1) if period else None,
                        "bytes": len(data)}
        at += len(data)
    out = HEADER.pack(MAGIC, VERSION, len(anims), 0) + b"".join(rows)
    return _pad(out) + b"".join(blocks), report
