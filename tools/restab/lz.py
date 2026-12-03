# SPDX-License-Identifier: MIT
"""The pack's section compression (docs/formats/n64-pack.md section 4): the
encoder of the stream engine/res/lz.c decodes forward in place, and a
reference decoder with the engine's rules.

Stream: header 16 bytes, big endian: "B64Z", raw bytes, margin, CRC-32 of
the raw bytes; then sequences. A sequence is a token byte (high nibble:
literal count, low nibble: match length - 4; 15 continues in following
bytes, each added, until one below 255), the literals, then, unless the
stream ends after the literals, a big-endian 16-bit distance (1..65535)
back from the next raw byte and the match length's continuation bytes.
The stream ends with a sequence of literals only (token low nibble 0).

In place: the stored bytes are read to the end of a buffer of `room` =
pad16(raw) + margin bytes, at room - pad16(stored), and decoded to the
buffer's start. The decoder checks, for each sequence, that the last raw
byte it writes lies before the first stored byte still unread; the margin
is the smallest multiple of 16 for which every sequence of this stream
passes.

The encoder is greedy over hash chains of 4-byte prefixes with one step of
lazy evaluation; it is deterministic, so a cooked pack is reproducible.
"""
import struct
import zlib

MAGIC, HEADER, MIN_MATCH, WINDOW = b"B64Z", 16, 4, 65535
CHAIN = 48         # earlier positions tried per prefix
GOOD = 64          # a match this long is taken without lazy evaluation


def _pad16(n):
    return (n + 15) & ~15


def _common(data, a, b, limit):
    """Length of the common prefix of data[a:] and data[b:], at most limit."""
    n, step = 0, 16
    while n < limit:
        k = min(step, limit - n)
        if data[a + n:a + n + k] == data[b + n:b + n + k]:
            n += k
            step = min(step * 2, 4096)
        elif k == 1:
            return n
        else:
            step = k // 2
    return n


def _count(out, value):
    """Continuation bytes of a nibble that reached 15."""
    while value >= 255:
        out.append(255)
        value -= 255
    out.append(value)


class _Matcher:
    def __init__(self, data):
        self.data, self.head, self.prev, self.next = data, {}, [-1] * len(data), 0

    def insert_to(self, end):
        data, head, prev = self.data, self.head, self.prev
        last = min(end, len(data) - MIN_MATCH + 1)
        for i in range(self.next, last):
            key = data[i:i + 4]
            prev[i] = head.get(key, -1)
            head[key] = i
        if last > self.next:
            self.next = last

    def best(self, i):
        """(length, distance) of the longest earlier match at i, or (0, 0)."""
        data, n = self.data, len(self.data)
        limit = n - i
        if limit < MIN_MATCH:
            return 0, 0
        self.insert_to(i)
        cand = self.head.get(data[i:i + 4], -1)
        best_len, best_dist, tries = 0, 0, CHAIN
        while cand >= 0 and i - cand <= WINDOW and tries:
            tries -= 1
            if best_len < limit and data[cand + best_len] == data[i + best_len]:
                length = _common(data, cand, i, limit)
                if length > best_len:
                    best_len, best_dist = length, i - cand
                    if length == limit:
                        break
            cand = self.prev[cand]
        return (best_len, best_dist) if best_len >= MIN_MATCH else (0, 0)


def encode(raw):
    """The stored stream of raw (bytes). Returns (stream, room)."""
    raw = bytes(raw)
    n, body, matcher = len(raw), bytearray(), _Matcher(raw)
    worst, out, anchor, i = 0, 0, 0, 0

    def sequence(literals_end, length, distance):
        nonlocal worst, out
        lit = literals_end - anchor
        token = (min(lit, 15) << 4) | (min(length - MIN_MATCH, 15) if length else 0)
        body.append(token)
        if lit >= 15:
            _count(body, lit - 15)
        body.extend(raw[anchor:literals_end])
        if length:
            body.extend(struct.pack(">H", distance))
            if length - MIN_MATCH >= 15:
                _count(body, length - MIN_MATCH - 15)
        out = literals_end + length
        # The decoder's rule: this sequence's last write before its first unread byte.
        worst = max(worst, out - (HEADER + len(body)))

    while i < n:
        length, distance = matcher.best(i)
        if not length:
            i += 1
            continue
        if length < GOOD and i + 1 < n:
            later, later_distance = matcher.best(i + 1)
            if later > length + 1:
                i += 1
                length, distance = later, later_distance
        sequence(i, length, distance)
        i += length
        anchor = i
    sequence(n, 0, 0)
    stored = HEADER + len(body)
    room = max(_pad16(max(worst, 0)), _pad16(n) - _pad16(stored), 0) + _pad16(stored)
    head = struct.pack(">4sIII", MAGIC, n, room - _pad16(n), zlib.crc32(raw))
    return head + bytes(body), room


def decode(stream, room):
    """The engine's decoder in Python (the same checks, in place). Returns the
    raw bytes; raises ValueError where engine/res/lz.c refuses."""
    stored, padded = len(stream), _pad16(len(stream))
    if room & 15 or stored <= HEADER or padded > room:
        raise ValueError("lz: layout")
    magic, raw, margin, crc = struct.unpack_from(">4sIII", stream)
    if magic != MAGIC or raw > room or margin != room - _pad16(raw):
        raise ValueError("lz: header")
    base = room - padded
    buf = bytearray(room)
    buf[base:base + stored] = stream
    at, end, out = base + HEADER, base + stored, 0
    while True:
        token = buf[at]
        at += 1
        lit, length = token >> 4, token & 15
        if lit == 15:
            while True:
                if at >= end:
                    raise ValueError("lz: short")
                b = buf[at]
                at += 1
                lit += b
                if b != 255:
                    break
        if lit > end - at:
            raise ValueError("lz: short")
        if lit > raw - out:
            raise ValueError("lz: long")
        start = at
        at += lit
        if at == end:
            if length:
                raise ValueError("lz: end")
            buf[out:out + lit] = buf[start:start + lit]
            out += lit
            break
        if end - at < 2:
            raise ValueError("lz: short")
        distance = buf[at] << 8 | buf[at + 1]
        at += 2
        length += MIN_MATCH
        if length == 19:
            while True:
                if at >= end:
                    raise ValueError("lz: short")
                b = buf[at]
                at += 1
                length += b
                if b != 255:
                    break
        if length > raw - out - lit:
            raise ValueError("lz: long")
        if not distance or distance > out + lit:
            raise ValueError("lz: offset")
        if out + lit + length > at:
            raise ValueError("lz: overrun")
        if at >= end:
            raise ValueError("lz: short")
        buf[out:out + lit] = buf[start:start + lit]
        out += lit
        if distance >= length:
            buf[out:out + length] = buf[out - distance:out - distance + length]
        else:
            for k in range(length):
                buf[out + k] = buf[out + k - distance]
        out += length
    if out != raw:
        raise ValueError("lz: size")
    data = bytes(buf[:raw])
    if zlib.crc32(data) != crc:
        raise ValueError("lz: raw check word")
    return data
