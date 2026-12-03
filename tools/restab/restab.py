#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""File-table builder: lays native sections out for cart DMA and writes the
table engine/res/filetable.c reads (docs/architecture.md section 4.4,
docs/formats/n64-pack.md).

    restab.py MANIFEST -o PACK [--table TABLE] [--cache DIR]

MANIFEST: one `ID PATH [lz]` per line (ID decimal or 0x hex, PATH relative
to the manifest; `#` comments); `lz` stores the section compressed
(tools/restab/lz.py) when that saves cart bytes. PACK is the table
followed by every section, in id order. TABLE, if given, is the table alone.

Layout, all words big endian:
  header, 32 bytes
     0  "B64F"      4  version (2)     8  entry count (at most 1024)
    12  table bytes (32 + 24 * count)
    16  pack bytes (multiple of 16, at most 64 MiB)
    20  CRC-32 of bytes 0..19 followed by the entries
    24  0           28  0
  entry, 24 bytes, ids strictly increasing
     0  id (not 0)  4  offset          8  size (not 0): bytes as used
    12  CRC-32 of the stored bytes
    16  stored bytes: the size, or fewer for a compressed section
    20  room: the size rounded up to 16, plus the stream's margin when
        compressed (the bytes a whole-section load needs)
Offsets count from the first byte of the table, are multiples of 16 and
increase with the id; each stored section is padded with zeros to a
multiple of 16, so one DMA of the padded size reads it to a 16-byte
aligned address. The pack itself goes at a ROM offset that is a multiple
of 16.
"""
import argparse
import hashlib
import importlib.util
import pathlib
import struct
import zlib

MAGIC, VERSION, HEADER, ENTRY = b"B64F", 2, 32, 24
MAX_ENTRIES, MAX_BYTES = 1024, 64 * 1024 * 1024
_spec = importlib.util.spec_from_file_location("restab_lz", pathlib.Path(__file__).resolve().with_name("lz.py"))
lz = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lz)
LZ_KEY = "lz-v1"     # cache key of the encoder's output (change with lz.py's format or parser)


def _pad16(n):
    return (n + 15) & ~15


def compressed(data, cache=None):
    """(stored, room) of data: the lz stream when it saves cart bytes, else
    the data itself. Every stream is decoded again by the engine's rules
    before it is used. cache: a directory of earlier streams, by content."""
    stream = None
    path = None
    if cache is not None:
        path = pathlib.Path(cache) / LZ_KEY / f"{hashlib.sha256(data).hexdigest()}.lz"
        if path.is_file():
            stream = path.read_bytes()
    if stream is None:
        stream, _ = lz.encode(data)
        if path is not None:
            path.parent.mkdir(parents=True, exist_ok=True)
            temporary = path.with_suffix(".tmp")
            temporary.write_bytes(stream)
            temporary.replace(path)
    if _pad16(len(stream)) >= _pad16(len(data)):
        return data, _pad16(len(data))
    room = _pad16(len(data)) + struct.unpack_from(">I", stream, 8)[0]
    if lz.decode(stream, room) != data:
        raise ValueError("lz: the stream does not decode to its section")
    return stream, room


def build(sections, compress=(), cache=None):
    """sections: iterable of (id, bytes); the ids in `compress` are stored
    compressed when that is smaller. Returns (table, pack)."""
    rows = sorted(sections, key=lambda row: row[0])
    if len(rows) > MAX_ENTRIES:
        raise ValueError(f"{len(rows)} sections exceed the table's {MAX_ENTRIES} entries")
    table_bytes = HEADER + ENTRY * len(rows)
    first = _pad16(table_bytes)        # the sections start at a multiple of 16
    entries, body, offset, last = b"", bytearray(), first, 0
    for ident, data in rows:
        if not 0 < ident <= 0xffffffff or ident == last:
            raise ValueError(f"section id {ident}: zero, duplicate or out of range")
        if not data:
            raise ValueError(f"section id {ident}: empty")
        data = bytes(data)
        stored, room = compressed(data, cache) if ident in compress else (data, _pad16(len(data)))
        entries += struct.pack(">6I", ident, offset, len(data), zlib.crc32(stored), len(stored), room)
        body += stored + bytes(-len(stored) % 16)
        offset, last = first + len(body), ident
    if offset > MAX_BYTES:
        raise ValueError(f"pack of {offset} bytes exceeds the 64 MiB cart")
    head = struct.pack(">4s4I", MAGIC, VERSION, len(rows), table_bytes, offset)
    table = head + struct.pack(">3I", zlib.crc32(entries, zlib.crc32(head)), 0, 0) + entries
    return table, table + bytes(first - table_bytes) + bytes(body)


def parse(table):
    """The reader's rules (engine/res/filetable.c). Returns (pack bytes, rows
    of (id, offset, size, crc, stored, room))."""
    if len(table) < HEADER:
        raise ValueError("short table")
    magic, version, count, size, end, crc, zero0, zero1 = struct.unpack_from(">4s7I", table)
    if magic != MAGIC or version != VERSION or zero0 or zero1 or size != len(table):
        raise ValueError("table header")
    if count > MAX_ENTRIES or size != HEADER + ENTRY * count or end > MAX_BYTES or end < size or end & 15:
        raise ValueError("table extent")
    if zlib.crc32(table[HEADER:], zlib.crc32(table[:20])) != crc:
        raise ValueError("table check word")
    rows, last, cursor = [], 0, size
    for i in range(count):
        ident, offset, length, check, stored, room = struct.unpack_from(">6I", table, HEADER + ENTRY * i)
        if ident <= last or offset & 15 or not stored or offset < cursor or offset + stored > end:
            raise ValueError(f"table entry {i}")
        if not length or length > 0xfffffff0 or room & 15 or room < _pad16(length) or (
                room != _pad16(length) if stored == length else stored > length or stored <= lz.HEADER or
                room < _pad16(stored)):
            raise ValueError(f"table entry {i} sizes")
        rows.append((ident, offset, length, check, stored, room))
        last, cursor = ident, offset + stored
    return end, rows


def section(pack, row):
    """The bytes of a parsed row as used (decoded when compressed)."""
    ident, offset, size, check, stored, room = row
    data = pack[offset:offset + stored]
    if zlib.crc32(data) != check:
        raise ValueError(f"section {ident}: check word")
    return data if stored == size else lz.decode(data, room)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("manifest", type=pathlib.Path)
    ap.add_argument("-o", "--output", required=True, type=pathlib.Path)
    ap.add_argument("--table", type=pathlib.Path)
    ap.add_argument("--cache", type=pathlib.Path)
    ns = ap.parse_args()
    try:
        sections, packed = [], set()
        for number, line in enumerate(ns.manifest.read_text().splitlines(), 1):
            words = line.split("#", 1)[0].split()
            if not words:
                continue
            if len(words) not in (2, 3) or (len(words) == 3 and words[2] != "lz"):
                raise ValueError(f"{ns.manifest}:{number}: expected ID PATH [lz]")
            sections.append((int(words[0], 0), (ns.manifest.parent / words[1]).read_bytes()))
            if len(words) == 3:
                packed.add(sections[-1][0])
        table, pack = build(sections, packed, ns.cache)
        parse(table)
        ns.output.write_bytes(pack)
        if ns.table:
            ns.table.write_bytes(table)
        print(f"restab: {len(sections)} sections, table {len(table)} bytes, pack {len(pack)} bytes")
    except (OSError, ValueError) as error:
        ap.exit(1, f"restab: {error}\n")


if __name__ == "__main__":
    main()
