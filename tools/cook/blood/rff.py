# SPDX-License-Identifier: MIT
"""Blood RFF resource archive reader (docs/formats/src-rff.md).

Every byte of a file is one of: header (32), a resource body, the directory
(48 per entry at the tail), or a gap. Gaps are returned, not hidden: the
caller must explain each one (src-rff.md section 7) or fail.
"""
from dataclasses import dataclass

import numpy as np

from ..strict import Cursor, SourceError, need

SIGNATURE = b"RFF\x1a"
HEADER_BYTES = 32
ENTRY_BYTES = 48
FLAG_ID, FLAG_EXTERNAL, FLAG_LOAD, FLAG_LOCK, FLAG_CRYPT, FLAG_BUFFER = 1, 2, 4, 8, 16, 32
FILE_FLAGS = FLAG_ID | FLAG_LOAD | FLAG_LOCK | FLAG_CRYPT
CRYPT_BYTES = 256


def crypt(data, key):
    """out[i] = in[i] ^ (((key + i) mod 65536) >> 1) & 0xff; its own inverse."""
    raw = np.frombuffer(bytes(data), np.uint8)
    stream = (((key + np.arange(len(raw), dtype=np.int64)) & 0xFFFF) >> 1) & 0xFF
    return (raw ^ stream.astype(np.uint8)).tobytes()


@dataclass(frozen=True)
class Entry:
    index: int
    offset: int
    size: int
    time: int
    flags: int
    type: str
    name: str
    id: int

    @property
    def has_id(self):
        return bool(self.flags & FLAG_ID)


def _text(raw, what, label):
    raw = bytes(raw)
    body = raw.rstrip(b"\0")
    need(b"\0" not in body, f"{label}: {what} has an embedded NUL", raw)
    need(all(0x21 <= c <= 0x7E for c in body), f"{label}: {what} is not printable ASCII", raw)
    text = body.decode("ascii")
    need(text == text.upper(), f"{label}: {what} has lower-case letters", text)
    return text


class Rff:
    def __init__(self, data, label="rff"):
        self.label = label
        self.data = bytes(data)
        c = Cursor(self.data[:HEADER_BYTES], label + " header")
        c.need(bytes(c.take(4)) == SIGNATURE, "signature is not RFF\\x1a")
        self.version = c.u16()
        c.need(c.u16() == 0, "header pad word is not zero")
        self.dir_offset = c.u32()
        count = c.u32()
        c.take(16)  # reserved: stale words, not validated (src-rff.md 1.1)
        c.end()
        major = self.version >> 8
        need(major in (2, 3), f"{label}: unsupported version", hex(self.version))
        need(self.dir_offset >= HEADER_BYTES and self.dir_offset + ENTRY_BYTES * count == len(self.data),
             f"{label}: directory is not the tail of the file",
             self.dir_offset, count, len(self.data))
        directory = self.data[self.dir_offset:]
        if major == 3:
            directory = crypt(directory, (self.dir_offset * (1 + (self.version & 0xFF))) & 0xFFFF)
        self.entries = []
        self.by_id = {}
        self.by_name = {}
        for index in range(count):
            e = Cursor(directory[index * ENTRY_BYTES:(index + 1) * ENTRY_BYTES], f"{label} entry {index}")
            e.need(not any(e.take(16)), "reserved bytes 0-15 are not zero")
            offset, size = e.u32(), e.u32()
            e.need(e.u32() == 0, "reserved word at 24 is not zero")
            time = e.u32()
            flags = e.u8()
            kind = _text(e.take(3), "type", e.label)
            name = _text(e.take(8), "name", e.label)
            ident = e.i32()
            e.end()
            e.need(len(kind) == 3 and name, "empty type or name")
            e.need(not flags & ~FILE_FLAGS, f"flag bits {flags:#x} that never occur in a file")
            e.need(size > 0, "empty resource")
            e.need(offset >= HEADER_BYTES and offset + size <= self.dir_offset, "body outside the body region")
            e.need(flags & FLAG_ID or ident == 0, "id without the ID flag")
            entry = Entry(index, offset, size, time, flags, kind, name, ident)
            self.entries.append(entry)
            if entry.has_id:
                e.need((kind, ident) not in self.by_id, f"duplicate ({kind}, {ident})")
                self.by_id[kind, ident] = entry
            self.by_name.setdefault((kind, name), []).append(entry)
        self.gaps = self._account()

    def _account(self):
        """Bodies must not overlap; return the uncovered (offset, size) runs."""
        gaps, pos = [], HEADER_BYTES
        for entry in sorted(self.entries, key=lambda e: e.offset):
            need(entry.offset >= pos, f"{self.label}: bodies overlap", entry.type, entry.name)
            if entry.offset > pos:
                gaps.append((pos, entry.offset - pos))
            pos = entry.offset + entry.size
        if pos < self.dir_offset:
            gaps.append((pos, self.dir_offset - pos))
        return gaps

    def raw(self, offset, size):
        return self.data[offset:offset + size]

    def body(self, entry):
        raw = self.data[entry.offset:entry.offset + entry.size]
        if entry.flags & FLAG_CRYPT:
            head = min(len(raw), CRYPT_BYTES)
            raw = crypt(raw[:head], 0) + raw[head:]
        return raw

    def of_type(self, kind):
        return [e for e in self.entries if e.type == kind]

    def find_id(self, kind, ident):
        return self.by_id.get((kind.upper(), ident))

    def find_name(self, kind, name):
        """None when absent. Repeated (type, name) pairs must be fetched by id."""
        found = self.by_name.get((kind.upper(), name.upper()))
        if not found:
            return None
        if len(found) > 1:
            raise SourceError(f"{self.label}: ({kind}, {name}) names {len(found)} entries; look it up by id")
        return found[0]

    def get_id(self, kind, ident):
        entry = self.find_id(kind, ident)
        need(entry is not None, f"{self.label}: no ({kind}, {ident})")
        return self.body(entry)

    def get_name(self, kind, name):
        entry = self.find_name(kind, name)
        need(entry is not None, f"{self.label}: no ({kind}, {name})")
        return self.body(entry)


def build(entries, version=0x0301, reserved=bytes(16)):
    """Write an archive (tests and tools). entries: (type, name, id or None,
    flags, body); the ID flag is added when an id is given."""
    bodies, rows, pos = [], [], HEADER_BYTES
    for kind, name, ident, flags, body in entries:
        if ident is not None:
            flags |= FLAG_ID
        stored = bytes(body)
        if flags & FLAG_CRYPT:
            head = min(len(stored), CRYPT_BYTES)
            stored = crypt(stored[:head], 0) + stored[head:]
        rows.append(bytes(16) + pos.to_bytes(4, "little") + len(stored).to_bytes(4, "little")
                    + bytes(8) + bytes([flags]) + kind.encode().ljust(3, b"\0")
                    + name.encode().ljust(8, b"\0") + (ident or 0).to_bytes(4, "little", signed=True))
        bodies.append(stored)
        pos += len(stored)
    directory = b"".join(rows)
    if version >> 8 == 3:
        directory = crypt(directory, (pos * (1 + (version & 0xFF))) & 0xFFFF)
    header = (SIGNATURE + version.to_bytes(2, "little") + bytes(2) + pos.to_bytes(4, "little")
              + len(rows).to_bytes(4, "little") + reserved)
    return header + b"".join(bodies) + directory
