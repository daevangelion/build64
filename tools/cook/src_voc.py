# SPDX-License-Identifier: MIT
"""Creative Voice File (VOC) reader: the sample, its rate and its repeat
markers as signed 16-bit mono PCM. Public format (Creative Labs' file
format documentation).

    header   20 bytes "Creative Voice File" 0x1A, u16 header size (offset of
             the first block), u16 version, u16 check (~version + 0x1234)
    block    u8 type, then (type 0 excepted) a u24 size and size bytes:
             0 terminator (no size)
             1 sound data: u8 time constant (rate 1,000,000 / (256 - tc)),
               u8 codec, samples
             2 continuation: samples in the format of the last 1 or 9 block
             3 silence: u16 samples - 1, u8 time constant
             4 marker u16, 5 text, 6 repeat start (u16 count - 1, 0xFFFF
               endless), 7 repeat end
             8 extended (applies to the next type 1 block): u16 time
               constant (rate 256,000,000 / (65536 - tc), divided by the
               channels), u8 codec, u8 mode (0 mono, 1 stereo)
             9 sound data: u32 rate, u8 bits, u8 channels, u16 codec,
               4 bytes reserved, samples

Codecs read: 0 (8-bit unsigned PCM, sample (b - 128) << 8) and 4 (16-bit
signed little-endian PCM); stereo is mixed to mono by the mean of the two
channels. Every sound block of a file must have one rate. Bytes after the
terminator are counted (`trailing`), not read: 4 Shadow Warrior files carry
one."""
import dataclasses

import numpy as np

from .strict import need

SIGNATURE = b"Creative Voice File\x1a"
ENDLESS = 0xFFFF


@dataclasses.dataclass(frozen=True, eq=False)
class Voice:
    rate: int            # samples per second
    pcm: np.ndarray      # int16 mono
    repeats: tuple       # (first sample, end sample, count - 1 or ENDLESS) per repeat start/end pair
    markers: tuple       # (sample, marker)
    text: tuple          # text blocks, bytes
    blocks: tuple        # block types in file order
    trailing: int        # bytes after the terminator


def _pcm(raw, codec, channels, label):
    if codec == 0:
        pcm = (np.frombuffer(raw, np.uint8).astype(np.int32) - 128) << 8
    elif codec == 4:
        need(len(raw) % 2 == 0, f"{label}: 16-bit block of odd size")
        pcm = np.frombuffer(raw, "<i2").astype(np.int32)
    else:
        need(False, f"{label}: codec {codec} is not PCM")
    if channels == 2:
        need(len(pcm) % 2 == 0, f"{label}: stereo block of an odd sample count")
        pcm = (pcm[0::2] + pcm[1::2]) >> 1
    else:
        need(channels == 1, f"{label}: {channels} channels")
    return pcm.astype(np.int16)


def parse(data, label="voc"):
    data = bytes(data)
    need(len(data) >= 26 and data[:20] == SIGNATURE, f"{label}: not a VOC file")
    first, version, check = int.from_bytes(data[20:22], "little"), int.from_bytes(data[22:24], "little"), \
        int.from_bytes(data[24:26], "little")
    need(check == (~version + 0x1234) & 0xFFFF, f"{label}: header check {check:#x} for version {version:#x}")
    need(26 <= first <= len(data), f"{label}: first block at {first}")
    at, parts, length = first, [], 0
    rate, fmt, extended = None, None, None
    repeats, open_repeat, markers, text, blocks = [], None, [], [], []

    def set_rate(r):
        nonlocal rate
        need(r > 0, f"{label}: rate {r}")
        need(rate in (None, r), f"{label}: sound blocks of rates {rate} and {r}")
        rate = r

    while True:
        need(at < len(data), f"{label}: no terminator")
        kind = data[at]
        blocks.append(kind)
        if kind == 0:
            trailing = len(data) - at - 1
            break
        need(at + 4 <= len(data), f"{label}: block header past the end")
        size = int.from_bytes(data[at + 1:at + 4], "little")
        body = data[at + 4:at + 4 + size]
        need(len(body) == size, f"{label}: block {kind} of {size} bytes past the end")
        if kind == 1:
            need(size >= 2, f"{label}: short sound block")
            if extended is not None:
                set_rate(extended[0])
                fmt = (extended[1], extended[2])
                extended = None
            else:
                set_rate(round(1_000_000 / (256 - body[0])))
                fmt = (body[1], 1)
            parts.append(_pcm(body[2:], fmt[0], fmt[1], label))
        elif kind == 2:
            need(fmt is not None, f"{label}: continuation before sound data")
            parts.append(_pcm(body, fmt[0], fmt[1], label))
        elif kind == 3:
            need(size == 3, f"{label}: silence block of {size} bytes")
            set_rate(round(1_000_000 / (256 - body[2])))
            parts.append(np.zeros(int.from_bytes(body[:2], "little") + 1, np.int16))
        elif kind == 4:
            need(size == 2, f"{label}: marker block of {size} bytes")
            markers.append((length, int.from_bytes(body, "little")))
        elif kind == 5:
            text.append(body.rstrip(b"\0"))
        elif kind == 6:
            need(size == 2 and open_repeat is None, f"{label}: repeat start")
            open_repeat = (length, int.from_bytes(body, "little"))
        elif kind == 7:
            need(size == 0 and open_repeat is not None, f"{label}: repeat end without a start")
            repeats.append((open_repeat[0], length, open_repeat[1]))
            open_repeat = None
        elif kind == 8:
            need(size == 4, f"{label}: extended block of {size} bytes")
            tc, codec, mode = int.from_bytes(body[:2], "little"), body[2], body[3]
            need(mode in (0, 1) and tc < 65536, f"{label}: extended block mode {mode}")
            extended = (round(256_000_000 / (65536 - tc) / (mode + 1)), codec, mode + 1)
        elif kind == 9:
            need(size >= 12, f"{label}: short type 9 block")
            r = int.from_bytes(body[:4], "little")
            bits, channels, codec = body[4], body[5], int.from_bytes(body[6:8], "little")
            need((bits, codec) in ((8, 0), (16, 4)), f"{label}: {bits}-bit codec {codec}")
            set_rate(r)
            fmt = (codec, channels)
            parts.append(_pcm(body[12:], codec, channels, label))
        else:
            need(False, f"{label}: block type {kind}")
        length += len(parts[-1]) if kind in (1, 2, 3, 9) else 0
        at += 4 + size
    need(open_repeat is None, f"{label}: repeat start without an end")
    need(rate is not None, f"{label}: no sound data")
    pcm = np.concatenate(parts) if parts else np.zeros(0, np.int16)
    pcm.setflags(write=False)
    return Voice(rate, pcm, tuple(repeats), tuple(markers), tuple(text), tuple(blocks), trailing)


def build(blocks, version=0x010A):
    """A VOC file from [(type, body bytes)] (tests); the terminator is added."""
    out = bytearray(SIGNATURE + (26).to_bytes(2, "little") + version.to_bytes(2, "little")
                    + ((~version + 0x1234) & 0xFFFF).to_bytes(2, "little"))
    for kind, body in blocks:
        out += bytes([kind]) + len(body).to_bytes(3, "little") + body
    return bytes(out + b"\0")
