# SPDX-License-Identifier: MIT
"""Deluxe Paint Animation (ANM, "LPF ") reader: palette and frames.
Public format: Electronic Arts' DeluxePaint Animation programmer's kit
(ANIMFILE.TXT for the layout, the RunSkipDump player in ANIMA.ASM for the
record coding).

    0     header 128 bytes: "LPF ", u16 maxLps, u16 nLps, u32 nRecords,
          u16 maxRecsPerLp, u16 lpfTableOffset, "ANIM", u16 width,
          u16 height, u8 variant, version, hasLastDelta, lastDeltaValid,
          pixelType, compressionType (1 RunSkipDump), otherRecsPerFrm,
          bitmapType, u8 recordTypes[32], u32 nFrames, u16 framesPerSecond,
          58 bytes of padding
    128   16 colour cycling ranges of 8 bytes
    256   palette: 256 x 4 bytes, blue, green, red, unused (8-bit levels)
    1280  large page table: maxLps x (u16 baseRecord, u16 nRecords, u16 nBytes)
    2816  large page i at 2816 + 65536 i: the same three fields, u16
          bytesContinued (0), u16 sizes[nRecords], then the records
    record: u8 66, u8 flags, u16 extra; flags non zero: `extra` more bytes
          skipped, rounded up to an even address; then the RunSkipDump
          stream, drawn over the previous frame:
          n = s8 > 0  dump n bytes;  n = 0: u8 count, u8 value: run;
          n < 0, n & 127 > 0: skip n & 127;  n = -128: u16 w:
          w = 0 stop, 0 < w < 0x8000 skip w, w & 0x4000 run of w & 0x3FFF
          times the next byte, else dump w & 0x3FFF bytes

Frame 0 is drawn over a picture of index 0. With hasLastDelta the last
record is the delta from the last frame back to the first (a loop) and is
not a frame of its own: `frames` then has nRecords - 1 pictures, and
`loop_delta` says whether the record is present."""
import dataclasses

import numpy as np

from .strict import need

LP_TABLE = 1280
FIRST_LP = 2816
LP_BYTES = 65536
RECORD_ID = 66


@dataclasses.dataclass(frozen=True, eq=False)
class Anim:
    width: int
    height: int
    rate: int            # frames per second as stored
    version: int         # 0: rate is a multiple of 18 Hz, 1: of 70 Hz
    palette: np.ndarray  # (256, 3) uint8 RGB
    frames: tuple        # (height, width) uint8 pictures
    records: tuple       # bytes of each record's RunSkipDump stream (after its header)
    loop_delta: bool


def run_skip_dump(stream, picture, label="anm"):
    """Draw a RunSkipDump stream over `picture` (a flat uint8 array, changed
    in place); the stream must end in its stop code."""
    src, dst, n, size = 0, 0, len(stream), len(picture)

    def byte():
        nonlocal src
        need(src < n, f"{label}: stream ends without its stop code")
        src += 1
        return stream[src - 1]

    def put(data):
        nonlocal dst
        need(dst + len(data) <= size, f"{label}: draws past the picture")
        picture[dst:dst + len(data)] = data
        dst += len(data)

    while True:
        op = byte()
        if op == 0:                        # run
            count, value = byte(), byte()
            put(np.full(count, value, np.uint8))
        elif op < 0x80:                    # dump
            need(src + op <= n, f"{label}: dump past the stream")
            put(np.frombuffer(stream, np.uint8, op, src))
            src += op
        elif op > 0x80:                    # short skip
            dst += op & 0x7F
        else:
            word = byte() | byte() << 8
            if word == 0:
                break
            if word < 0x8000:              # long skip
                dst += word
            elif word & 0x4000:            # long run
                value = byte()
                put(np.full(word & 0x3FFF, value, np.uint8))
            else:                          # long dump
                count = word & 0x3FFF
                need(src + count <= n, f"{label}: dump past the stream")
                put(np.frombuffer(stream, np.uint8, count, src))
                src += count
        need(dst <= size, f"{label}: skips past the picture")
    return src


def parse(data, label="anm"):
    data = bytes(data)
    need(len(data) >= FIRST_LP and data[:4] == b"LPF " and data[16:20] == b"ANIM", f"{label}: not an LPF ANIM file")
    u16 = lambda at: int.from_bytes(data[at:at + 2], "little")
    u32 = lambda at: int.from_bytes(data[at:at + 4], "little")
    max_lps, lps, records, table = u16(4), u16(6), u32(8), u16(14)
    width, height = u16(20), u16(22)
    version, last_delta, pixel_type, compression = data[25], data[26], data[28], data[29]
    frames_field, rate = u32(64), u16(68)
    need(table == LP_TABLE and max_lps == 256 and lps <= max_lps, f"{label}: large page table {table}, {lps}/{max_lps}")
    need(pixel_type == 0 and compression == 1, f"{label}: pixel type {pixel_type}, compression {compression}")
    need(width > 0 and height > 0 and records > 0, f"{label}: {width}x{height}, {records} records")
    need(frames_field == records, f"{label}: nFrames {frames_field} for {records} records")
    palette = np.frombuffer(data, np.uint8, 1024, 256).reshape(256, 4)[:, 2::-1].copy()
    pages = [(u16(LP_TABLE + 6 * i), u16(LP_TABLE + 6 * i + 2), u16(LP_TABLE + 6 * i + 4)) for i in range(lps)]
    streams = [None] * records
    for i, (base, count, size) in enumerate(pages):
        at = FIRST_LP + LP_BYTES * i
        need(at + 8 + 2 * count <= len(data), f"{label}: large page {i} past the end")
        need((u16(at), u16(at + 2), u16(at + 4), u16(at + 6)) == (base, count, size, 0),
             f"{label}: large page {i} header differs from its table row")
        need(count & 0xC000 == 0, f"{label}: large page {i}: continued records")
        sizes = [u16(at + 8 + 2 * k) for k in range(count)]
        need(sum(sizes) == size, f"{label}: large page {i}: record sizes {sum(sizes)} of {size}")
        body = at + 8 + 2 * count
        need(body + size <= min(len(data), at + LP_BYTES), f"{label}: large page {i} contents past its end")
        for k, length in enumerate(sizes):
            r = base + k
            need(r < records and streams[r] is None, f"{label}: record {r} out of range or repeated")
            raw = data[body:body + length]
            body += length
            if length == 0:
                streams[r] = b""
                continue
            need(length >= 4 and raw[0] == RECORD_ID, f"{label}: record {r}: header")
            start = 4
            if raw[1]:
                start = 4 + int.from_bytes(raw[2:4], "little")
                start += start & 1
            streams[r] = raw[start:]
    need(all(s is not None for s in streams), f"{label}: records missing from the large pages")
    picture = np.zeros(width * height, np.uint8)
    frames = []
    shown = records - 1 if last_delta else records
    for r in range(shown):
        if streams[r]:
            run_skip_dump(streams[r], picture, f"{label} record {r}")
        frame = picture.reshape(height, width).copy()
        frame.setflags(write=False)
        frames.append(frame)
    return Anim(width, height, rate, version, palette, tuple(frames), tuple(streams), bool(last_delta))


def encode_dump(picture):
    """The RunSkipDump stream that draws `picture` (flat uint8) whole with
    long dumps (tests)."""
    out, at = bytearray(), 0
    picture = bytes(picture)
    while at < len(picture):
        n = min(0x3FFF, len(picture) - at)
        out += bytes([0x80]) + (0x8000 | n).to_bytes(2, "little") + picture[at:at + n]
        at += n
    return bytes(out + b"\x80\x00\x00")


def build(width, height, palette, streams, rate=10, last_delta=False):
    """An ANM file of one large page holding `streams` (RunSkipDump streams,
    record headers added) (tests)."""
    records = [bytes([RECORD_ID, 0, 0, 0]) + s if s else b"" for s in streams]
    head = bytearray(128)
    head[0:4], head[16:20] = b"LPF ", b"ANIM"
    for at, value in ((4, 256), (6, 1), (12, 256), (14, LP_TABLE), (20, width), (22, height), (68, rate)):
        head[at:at + 2] = value.to_bytes(2, "little")
    head[8:12] = len(streams).to_bytes(4, "little")
    head[64:68] = len(streams).to_bytes(4, "little")
    head[26], head[29], head[31] = int(last_delta), 1, 1
    pal = np.zeros((256, 4), np.uint8)
    pal[:, :3] = np.asarray(palette, np.uint8)[:, ::-1]
    size = sum(len(r) for r in records)
    row = (0).to_bytes(2, "little") + len(records).to_bytes(2, "little") + size.to_bytes(2, "little")
    table = row + bytes(6 * 255)
    page = row + bytes(2) + b"".join(len(r).to_bytes(2, "little") for r in records) + b"".join(records)
    return bytes(head) + bytes(128) + pal.tobytes() + table + page
