# SPDX-License-Identifier: MIT
"""Strict little-endian byte cursor: every reader consumes its whole input.

A reader takes fields in order and calls end(); any byte left over, any read
past the end and any failed expectation raises SourceError naming the input.
"""
import struct


class SourceError(ValueError):
    """Source data that the format specification does not explain."""


def need(condition, what, *detail):
    if not condition:
        raise SourceError(what if not detail else what + ": " + ", ".join(str(d) for d in detail))


class Cursor:
    def __init__(self, data, label):
        self.data = memoryview(data)
        self.label = label
        self.pos = 0

    def fail(self, message):
        raise SourceError(f"{self.label}: {message} (at byte {self.pos} of {len(self.data)})")

    def need(self, condition, message):
        if not condition:
            self.fail(message)

    def take(self, count):
        if count < 0 or self.pos + count > len(self.data):
            self.fail(f"need {count} bytes, {len(self.data) - self.pos} left")
        out = self.data[self.pos:self.pos + count]
        self.pos += count
        return out

    def unpack(self, fmt):
        s = struct.Struct("<" + fmt)
        return s.unpack(self.take(s.size))

    def u8(self):
        return self.unpack("B")[0]

    def u16(self):
        return self.unpack("H")[0]

    def i16(self):
        return self.unpack("h")[0]

    def u32(self):
        return self.unpack("I")[0]

    def i32(self):
        return self.unpack("i")[0]

    def left(self):
        return len(self.data) - self.pos

    def end(self):
        if self.pos != len(self.data):
            self.fail(f"{len(self.data) - self.pos} unexplained trailing bytes")
