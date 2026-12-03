# SPDX-License-Identifier: MIT
"""File-table builder against the engine's reader (the host build), with
synthetic sections only."""
import argparse
import importlib.util
import os
import pathlib
import random
import re
import struct
import subprocess
import sys
import tempfile
import zlib
sys.dont_write_bytecode = True
HERE = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("restab", HERE / "restab.py")
restab = importlib.util.module_from_spec(spec)
spec.loader.exec_module(restab)
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("--host", required=True, type=pathlib.Path, help="the built b64-host")
ns = ap.parse_args()


def rejected(call):
    try:
        call()
    except ValueError:
        return True
    return False


sections = [(0x20001, bytes(range(256)) * 17), (7, b"\x5a"), (0xfffffff0, b"tail" * 4), (900, b"x" * 4096),
            (901, bytes(range(200)) + b"abcd" * 300), (902, random.Random(902).randbytes(600)), (903, b"q" * 33)]
# 7 entries: the table (32 + 7 * 24 bytes) is padded to 16 before the first section.
packed = {0x20001, 900, 901, 902}   # 902 does not compress: stored as it is
with tempfile.TemporaryDirectory(prefix="restab-", dir=os.environ["TMPDIR"]) as temporary:
    root = pathlib.Path(temporary)
    lines = []
    for ident, data in sections:
        (root / f"s{ident}").write_bytes(data)
        lines.append(f"{ident:#x} s{ident}{' lz' if ident in packed else ''}  # synthetic")
    (root / "manifest").write_text("# id path\n" + "\n".join(lines) + "\n")
    subprocess.run([sys.executable, HERE / "restab.py", root / "manifest", "-o", root / "pack", "--table", root / "table"],
                   check=True, stdout=subprocess.DEVNULL)
    table, pack = (root / "table").read_bytes(), (root / "pack").read_bytes()
    assert (table, pack) == restab.build(sections, packed) and pack.startswith(table) and len(pack) % 16 == 0
    end, rows = restab.parse(table)
    assert end == len(pack) and [row[0] for row in rows] == sorted(ident for ident, _ in sections)
    for row in rows:
        ident, offset, size, check, stored, room = row
        data = dict(sections)[ident]
        assert offset % 16 == 0 and size == len(data) and restab.section(pack, row) == data
        assert zlib.crc32(pack[offset:offset + stored]) == check and room >= (size + 15) & ~15
        assert (stored < size) == (ident in packed and ident != 902), (ident, stored, size)
        assert not any(pack[offset + stored:offset + stored + (-stored % 16)])
    # The engine's reader must agree entry for entry.
    report = subprocess.run([ns.host, "--filetable", root / "table"], capture_output=True, text=True)
    assert report.returncode == 0, report.stderr
    seen = [tuple(int(v, 16 if i == 3 else 10) for i, v in enumerate(m)) for m in
            re.findall(r"^file: id=(\d+) offset=(\d+) size=(\d+) crc=([0-9a-f]{8}) stored=(\d+) room=(\d+)$",
                       report.stdout, re.M)]
    assert seen == rows and f"filetable: count={len(rows)} end={end}" in report.stdout, report.stdout
    # Every single-bit header/entry corruption the reader can see is refused by both.
    refused = 0
    for at in range(len(table)):
        bad = bytearray(table)
        bad[at] ^= 1
        (root / "bad").write_bytes(bad)
        host = subprocess.run([ns.host, "--filetable", root / "bad"], capture_output=True, text=True)
        assert host.returncode == 1 and "filetable: invalid" in host.stderr, (at, host.stderr)
        assert rejected(lambda: restab.parse(bytes(bad)))
        refused += 1
    assert rejected(lambda: restab.build([(0, b"x")])) and rejected(lambda: restab.build([(5, b"x"), (5, b"y")]))
    assert rejected(lambda: restab.build([(5, b"")])) and rejected(lambda: restab.build([(1 << 32, b"x")]))
    assert rejected(lambda: restab.build([(i + 1, b"x") for i in range(restab.MAX_ENTRIES + 1)]))
    full = restab.build([(i + 1, struct.pack(">I", i)) for i in range(restab.MAX_ENTRIES)])[0]
    (root / "full").write_bytes(full)
    assert subprocess.run([ns.host, "--filetable", root / "full"], capture_output=True).returncode == 0
    empty = restab.build([])[0]
    assert restab.parse(empty) == (32, []) and len(empty) == 32
print(f"restab PASS ({len(rows)} sections round trip through the engine reader, {refused} corrupted tables refused, limits)")
