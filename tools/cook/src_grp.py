# SPDX-License-Identifier: MIT
"""Build group files (GRP) and layered file lookup. Generic Build container.

A GRP file is a 12-byte signature "KenSilverman", a u32 little-endian entry
count N, then N directory rows of a 12-byte name (8.3, upper case, zero
padded when shorter) and a u32 little-endian size, then the entries' bytes
back to back in directory order, ending exactly at the end of the file
(public format; checked on SW.GRP and WT.GRP: 693 and 698 entries, no gap,
no trailing bytes, no repeated name).

`Layers` looks a name up case-insensitively through an ordered list of
GRP files and directories (files directly in it, not below): a later layer
replaces an earlier layer's file of the same name whole, the way an add-on
directory overlays its base game's GRP."""
import dataclasses
import pathlib

from .strict import need

SIGNATURE = b"KenSilverman"
ROW = 16            # name 12, size 4


@dataclasses.dataclass(frozen=True)
class Entry:
    name: str       # upper case as stored
    offset: int     # of the entry's first byte in the file
    size: int


class Grp:
    def __init__(self, data, label="grp"):
        data = memoryview(bytes(data))
        need(len(data) >= 16 and bytes(data[:12]) == SIGNATURE, f"{label}: not a GRP file")
        count = int.from_bytes(data[12:16], "little")
        need(16 + ROW * count <= len(data), f"{label}: directory of {count} rows past the end")
        at, entries = 16 + ROW * count, {}
        for i in range(count):
            row = bytes(data[16 + ROW * i:16 + ROW * (i + 1)])
            raw = row[:12].split(b"\0", 1)[0]
            need(raw and all(32 < c < 127 for c in raw), f"{label}: row {i}: bad name", raw)
            name, size = raw.decode("ascii").upper(), int.from_bytes(row[12:], "little")
            need(name not in entries, f"{label}: name repeated", name)
            need(at + size <= len(data), f"{label}: {name} ends past the end of the file")
            entries[name] = Entry(name, at, size)
            at += size
        need(at == len(data), f"{label}: entries end at {at} of {len(data)} bytes")
        self.label = label
        self.data = data
        self.entries = entries

    def names(self):
        return list(self.entries)

    def has(self, name):
        return name.upper() in self.entries

    def file(self, name):
        e = self.entries.get(name.upper())
        need(e is not None, f"{self.label}: no entry", name)
        return bytes(self.data[e.offset:e.offset + e.size])


def build(files):
    """A GRP file of {name: bytes} in the dict's order (tests and tools)."""
    rows, body = bytearray(SIGNATURE + len(files).to_bytes(4, "little")), bytearray()
    for name, data in files.items():
        raw = name.upper().encode("ascii")
        need(0 < len(raw) <= 12, "GRP name of 1..12 characters", name)
        rows += raw.ljust(12, b"\0") + len(data).to_bytes(4, "little")
        body += data
    return bytes(rows + body)


class Directory:
    """The regular files directly in a directory, by upper-case name."""

    def __init__(self, path):
        self.path = pathlib.Path(path)
        need(self.path.is_dir(), "not a directory", self.path)
        self.label = str(self.path)
        self.entries = {}
        for p in sorted(self.path.iterdir()):
            if p.is_file():
                need(p.name.upper() not in self.entries, f"{self.label}: names differing only in case", p.name)
                self.entries[p.name.upper()] = p

    def names(self):
        return list(self.entries)

    def has(self, name):
        return name.upper() in self.entries

    def file(self, name):
        p = self.entries.get(name.upper())
        need(p is not None, f"{self.label}: no file", name)
        return p.read_bytes()


def open_layer(path):
    """A GRP file or a directory as a layer."""
    path = pathlib.Path(path)
    return Directory(path) if path.is_dir() else Grp(path.read_bytes(), str(path))


class Layers:
    """Ordered layers (Grp, Directory, or anything with names/has/file); a
    later layer's file replaces an earlier one's of the same name."""

    def __init__(self, layers):
        self.layers = list(layers)
        need(self.layers, "no layers")

    def owner(self, name):
        for layer in reversed(self.layers):
            if layer.has(name):
                return layer
        return None

    def has(self, name):
        return self.owner(name) is not None

    def file(self, name):
        layer = self.owner(name)
        need(layer is not None, "no layer has the file", name)
        return layer.file(name)

    def names(self):
        """Every name (upper case) any layer has, sorted."""
        return sorted({n.upper() for layer in self.layers for n in layer.names()})

    def source(self, name):
        """The label of the layer the file comes from."""
        layer = self.owner(name)
        return None if layer is None else layer.label
