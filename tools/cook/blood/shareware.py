# SPDX-License-Identifier: MIT
"""Blood shareware v1.11 from its public installer (docs/formats/src-sw-installer.md).

    python3 -m tools.cook.blood.shareware [--installer FILE | --fetch FILE] [-o DIR]

--installer FILE  a local copy of the installer
--fetch FILE      download the installer from the pinned URL to FILE first
                  (kept: the release ships it unmodified); neither option:
                  download into memory
-o DIR            write the 17 data files to DIR (created)

The installer is checked by size and SHA-256 before it is opened; its
SHARE.SHR records are walked, the executables skipped by their compressed
size without being decoded, the other 17 decoded and each checked by size
and SHA-256 against the table of src-sw-installer.md 3. Nothing is written
unless every check passes.

The decoder follows the public description of the PKWARE Data Compression
Library format (Ben Rudiak-Gould, comp.compression, 2001), with Mark Adler's
blast.c (zlib contrib/blast, version 1.3, zlib licence, Copyright (C) 2003,
2012, 2013 Mark Adler) as the reference for its code-length tables.
"""
import argparse
import hashlib
import io
import os
import pathlib
import sys
import tempfile
import urllib.request
import zipfile

URL = "https://www.classicdosgames.com/files/games/monolith/blood.exe"
SIZE = 17_349_441
SHA256 = "b0b07c03dd86b9776dc98b3df7d08d97b904bd8763ce3b34dc22a4219314a485"
MEMBER = "SHARE.SHR"
MEMBER_SIZE = 17_410_851
HEADER = 58                       # SHARE.SHR's header, not needed
NAME, CSIZE, DATA = 0, 136, 168   # record offsets: name (13 bytes), compressed size, stream
FILES = {   # name: (bytes, SHA-256), src-sw-installer.md 3
    "BLOOD.INI": (3945, "9ea502e2407df1384a5207b806b72b4a70ab161e3aab9636b6f9aeece9344937"),
    "BLOOD.RFF": (3536782, "a5f46ec0a2dc8472195de3364f22681cada2a65d8eaebf645021cf6cab8c1e32"),
    "BLOOD000.DEM": (28043, "902ada6a2c667e4cbf3ce9859c7fb99230704c9f6781ab623d3abb579d7e904b"),
    "BLOOD001.DEM": (58381, "ddb7f272c24cabe576cbfaf3f01f0b88a37e57a809468f46d4c6f587768ee7b6"),
    "BLOOD002.DEM": (23335, "1b67d326d137fa3aeedb16b8bea2f4ef26ecae45b8668cfcf11b9a48876b9203"),
    "BLOODHLP.TXT": (35412, "bb7ad0f8f2ab7444bd2a9d162a140978c1aa81134dba9d8366df11fab5724adb"),
    "COMMIT.DAT": (735, "59c8d6b324e79deba0f365aca198cc025684d9312161ed51c333f6bb3a8bb274"),
    "GUI.RFF": (7145, "57f24594f528bbfc34350075fb1f6a5373d5b31835e5f04deb6b2110f14df46d"),
    "MODEM.PCK": (3847, "75ebb5ebc930751f2a282f620d3219329764fa9a8aab4da54091e25df3c7fc30"),
    "MONOLITH.TXT": (4594, "54415ffaceee2981a9a8ab44080cf3e326c65dfb57a778b7e7d40828bbcfdd6d"),
    "README.TXT": (16434, "2630196d69c3bac78083752464fe681f17c47c22046fb0e37b86c3d9a607fe57"),
    "SHARE000.ART": (16097641, "781a07e9af212c27e10a4b30f6344e3403a39675565cbd78b63f68f285270bba"),
    "SOUNDS.RFF": (12830764, "2745f8043d4bb4a06ea104ffa89eee21b878114f318d7fe8552bfc9c1df2b721"),
    "SURFACE.DAT": (4096, "345dda8e493e754ed42d35d6c724a91f8241b1ba41073c8588c63e0c09dfba57"),
    "TABLES.DAT": (8448, "1737d2a42f9f163894577be0ef6a49dcdf4f4fd4fed7d0df2b610c6a2920a91f"),
    "TENGAME.INI": (119, "6f77970a59218e164d4f7f736bae73696d66e18a4228691a960c8715d1995ce0"),
    "VOXEL.DAT": (8192, "c9cb3b14d0b6459d7f502e6e6859fc988d4a3f73f9652567148a05bae11235a6"),
}

# Code lengths of the three fixed Huffman codes, run-length packed: each
# byte is (count - 1) << 4 | length.
LITERAL_LENGTHS = bytes((
    11, 124, 8, 7, 28, 7, 188, 13, 76, 4, 10, 8, 12, 10, 12, 10, 8, 23, 8,
    9, 7, 6, 7, 8, 7, 6, 55, 8, 23, 24, 12, 11, 7, 9, 11, 12, 6, 7, 22, 5,
    7, 24, 6, 11, 9, 6, 7, 22, 7, 11, 38, 7, 9, 8, 25, 11, 8, 11, 9, 12,
    8, 12, 5, 38, 5, 38, 5, 11, 7, 5, 6, 21, 6, 10, 53, 8, 7, 24, 10, 27,
    44, 253, 253, 253, 252, 252, 252, 13, 12, 45, 12, 45, 12, 61, 12, 45,
    44, 173))
LENGTH_LENGTHS = bytes((2, 35, 36, 53, 38, 23))
DISTANCE_LENGTHS = bytes((2, 20, 53, 230, 247, 151, 248))
LENGTH_BASE = (3, 2, 4, 5, 6, 7, 8, 9, 10, 12, 16, 24, 40, 72, 136, 264)
LENGTH_EXTRA = (0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8)
END_LENGTH = 519


def _code(packed):
    """A lookup table over the next `width` stream bits: entry = symbol << 4 |
    code length. Codes are canonical (shorter first, then by symbol), sent
    first bit first from each byte's least significant bit, every bit
    inverted."""
    lengths = [b & 15 for b in packed for _ in range((b >> 4) + 1)]
    width = max(lengths)
    table = [-1] * (1 << width)
    code = 0
    for length in range(1, width + 1):
        for symbol, n in enumerate(lengths):
            if n != length:
                continue
            index = 0
            for bit in range(length):     # the code's bits, first sent first, inverted
                index |= (1 - ((code >> (length - 1 - bit)) & 1)) << bit
            for high in range(1 << (width - length)):
                table[index | high << length] = symbol << 4 | length
            code += 1
        code <<= 1
    if -1 in table:
        raise AssertionError("incomplete code table")
    return table, (1 << width) - 1


LITERALS, LITERAL_MASK = _code(LITERAL_LENGTHS)
LENGTHS, LENGTH_MASK = _code(LENGTH_LENGTHS)
DISTANCES, DISTANCE_MASK = _code(DISTANCE_LENGTHS)


def explode(stream):
    """Decode one PKWARE DCL stream that must end with its end code in its
    last byte; ValueError on anything else."""
    if len(stream) < 2 or stream[0] > 1 or not 4 <= stream[1] <= 6:
        raise ValueError("DCL header: literal mode 0 or 1, dictionary 4..6")
    coded, dictionary = stream[0], stream[1]
    data = bytes(stream[2:]) + bytes(8)     # zeros so that the refill may run past the end
    end = len(stream) - 2
    out = bytearray()
    pos = buf = count = 0
    literals, lengths, distances = LITERALS, LENGTHS, DISTANCES
    while True:
        if count < 32:      # an item takes at most 1 + 7 + 8 + 8 + 6 bits
            if pos * 8 - count > end * 8:
                raise ValueError("DCL stream truncated")
            buf |= int.from_bytes(data[pos:pos + 4], "little") << count
            pos += 4
            count += 32
        flag = buf & 1
        buf >>= 1
        if not flag:
            if coded:
                entry = literals[buf & LITERAL_MASK]
                n = entry & 15
                out.append(entry >> 4)
                buf >>= n
                count -= 1 + n
            else:
                out.append(buf & 255)
                buf >>= 8
                count -= 9
            continue
        entry = lengths[buf & LENGTH_MASK]
        n = entry & 15
        symbol = entry >> 4
        buf >>= n
        extra = LENGTH_EXTRA[symbol]
        length = LENGTH_BASE[symbol] + (buf & ((1 << extra) - 1))
        buf >>= extra
        count -= 1 + n + extra
        if length == END_LENGTH:
            break
        low = 2 if length == 2 else dictionary
        entry = distances[buf & DISTANCE_MASK]
        n = entry & 15
        buf >>= n
        distance = ((entry >> 4) << low | (buf & ((1 << low) - 1))) + 1
        buf >>= low
        count -= n + low
        start = len(out) - distance
        if start < 0:
            raise ValueError("DCL distance before the first byte")
        if distance >= length:
            out += out[start:start + length]
        else:
            out += (out[start:] * (length // distance + 1))[:length]
    used = pos * 8 - count       # bits taken from data
    if (used + 7) // 8 != end:
        raise ValueError(f"DCL end code at byte {(used + 7) // 8 + 2} of {len(stream)}")
    return bytes(out)


def records(shr):
    """(name, stream) of every SHARE.SHR record; ValueError unless the
    records end exactly at the end of the member."""
    at = HEADER
    while at < len(shr):
        if at + DATA > len(shr):
            raise ValueError(f"SHARE.SHR: record header past the end at {at}")
        name = shr[at + NAME:at + NAME + 13].split(b"\0", 1)[0].decode("ascii")
        csize = int.from_bytes(shr[at + CSIZE:at + CSIZE + 4], "little")
        stop = at + DATA + csize
        if stop > len(shr):
            raise ValueError(f"SHARE.SHR: {name} ends past the end")
        yield name, shr[at + DATA:stop]
        at = stop


def check(name, blob):
    """ValueError unless blob is the shareware file `name`."""
    want = FILES.get(name)
    if want is None:
        raise ValueError(f"{name}: not a Blood shareware v1.11 data file")
    digest = hashlib.sha256(blob).hexdigest()
    if (len(blob), digest) != want:
        raise ValueError(f"{name}: {len(blob)} bytes sha256 {digest}, expected {want[0]} bytes sha256 {want[1]}")


def unpack(installer):
    """{name: bytes} of the 17 data files of the installer's bytes."""
    digest = hashlib.sha256(installer).hexdigest()
    if (len(installer), digest) != (SIZE, SHA256):
        raise ValueError(f"installer: {len(installer)} bytes sha256 {digest}, expected {SIZE} bytes sha256 {SHA256}")
    with zipfile.ZipFile(io.BytesIO(installer)) as archive:
        shr = archive.read(MEMBER)
    if len(shr) != MEMBER_SIZE:
        raise ValueError(f"{MEMBER}: {len(shr)} bytes, expected {MEMBER_SIZE}")
    files = {}
    for name, stream in records(shr):
        if name.endswith(".EXE"):
            continue                    # skipped by size, never decoded
        if name in files:
            raise ValueError(f"{MEMBER}: {name} twice")
        blob = explode(stream)
        check(name, blob)
        files[name] = blob
    missing = sorted(set(FILES) - set(files))
    if missing:
        raise ValueError(f"{MEMBER}: missing {', '.join(missing)}")
    return files


def fetch(path=None):
    """The installer's bytes from the pinned URL, checked; also written to
    path (atomically) when given."""
    request = urllib.request.Request(URL, headers={"User-Agent": "build64-shareware/1"})
    with urllib.request.urlopen(request, timeout=120) as response:
        blob = response.read(SIZE + 1)
    digest = hashlib.sha256(blob).hexdigest()
    if (len(blob), digest) != (SIZE, SHA256):
        raise ValueError(f"{URL}: {len(blob)} bytes sha256 {digest}, expected {SIZE} bytes sha256 {SHA256}")
    if path is not None:
        write(pathlib.Path(path), blob)
    return blob


def write(path, blob):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}.", delete=False) as f:
        f.write(blob)
    os.replace(f.name, path)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = ap.add_mutually_exclusive_group()
    source.add_argument("--installer", type=pathlib.Path, help="a local copy of the installer")
    source.add_argument("--fetch", type=pathlib.Path, metavar="FILE", help="download the installer to FILE")
    ap.add_argument("-o", "--output", type=pathlib.Path, help="directory for the 17 data files")
    ns = ap.parse_args(argv)
    if ns.output is None and ns.fetch is None:
        ap.error("nothing to do: give -o DIR and/or --fetch FILE")
    try:
        installer = ns.installer.read_bytes() if ns.installer else fetch(ns.fetch)
        files = unpack(installer)
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        print(f"shareware: {error}", file=sys.stderr)
        return 1
    if ns.output is not None:
        for name, blob in sorted(files.items()):
            write(ns.output / name, blob)
        print(f"shareware: {len(files)} files, {sum(map(len, files.values()))} bytes in {ns.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
