#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Re-read the fixture tree from its manifests: every listed file exists with
the recorded size and hash, every snapshot is structurally sound, every trace
hash recomputes from the reconstructed state, every probe file has its
records, every picture decodes. Also the negative control: a trace with one
flipped byte must fail. Usage: check.py [<fixture root>]"""
import hashlib
import json
import os
import pathlib
import struct
import sys
import zlib

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import b64fix  # noqa: E402


def png_info(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    off, idat, plte, w, h = 8, b"", None, 0, 0
    while off < len(data):
        n, tag = struct.unpack(">I4s", data[off:off + 8])
        body = data[off + 8:off + 8 + n]
        if zlib.crc32(tag + body) != struct.unpack(">I", data[off + 8 + n:off + 12 + n])[0]:
            raise ValueError("PNG chunk CRC")
        if tag == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            if (depth, ctype) != (8, 3):
                raise ValueError("PNG is not 8-bit indexed")
        elif tag == b"PLTE":
            plte = body
        elif tag == b"IDAT":
            idat += body
        off += 12 + n
    raw = zlib.decompress(idat)
    if len(raw) != (w + 1) * h or plte is None or len(plte) != 768:
        raise ValueError("PNG size")
    colours = set()
    for y in range(h):
        if raw[y * (w + 1)] != 0:
            raise ValueError("PNG filter")
        colours.update(raw[y * (w + 1) + 1:(y + 1) * (w + 1)])
    return w, h, len(colours), plte


def main(argv):
    work = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work" / "build64"))
    root = pathlib.Path(argv[0]) if argv else work / "fixtures"
    manifests = sorted((root / "manifest").glob("*.json"))
    if not manifests:
        print("check: no manifests under %s" % root)
        return 1
    bad = 0
    control = None
    kcontrol = None
    for mpath in manifests:
        m = json.loads(mpath.read_text())
        counts = {}
        for cap in m["captures"]:
            entries = list(cap["files"]) + ([cap["input"]] if cap.get("input") else [])
            for e in entries:
                path = root / e["path"]
                try:
                    data = path.read_bytes()
                    if len(data) != e["bytes"] or hashlib.sha256(data).hexdigest() != e["sha256"]:
                        raise ValueError("size or hash differs from the manifest")
                    kind = path.suffix
                    if kind == ".snap":
                        problems = b64fix.Snapshot(data).check()
                        if problems:
                            raise ValueError("; ".join(problems[:3]))
                    elif kind == ".probe":
                        if b64fix.Probe(data).count < m["settings"]["probe_calls"]:
                            raise ValueError("too few records")
                    elif kind == ".trace":
                        t = b64fix.Trace(data, keep=False)
                        if t.hash_errors or t.count != cap["ticks"] + 1:
                            raise ValueError("hash errors at records %s" % t.hash_errors[:5])
                        control = control or data
                    elif kind == ".hashes":
                        if len(b64fix.read_hashes(data.decode("ascii"))) != cap["ticks"] + 1:
                            raise ValueError("hash file does not cover every tick")
                    elif kind.startswith(".k") and kind[2:].isdigit():
                        k = b64fix.Keyframes(data)
                        hashes = dict(b64fix.read_hashes(path.with_suffix(".hashes").read_text()))
                        if (k.hash_errors or k.interval != int(kind[2:]) or k.count != cap["ticks"] // k.interval + 1
                                or any(hashes[r["tick"]] != r["hash"] for r in k.records)):
                            raise ValueError("key records do not verify against their hashes")
                        kcontrol = kcontrol or data
                    elif kind == ".mplog":
                        ticks = [int(line.split()[1]) for line in data.decode("ascii").splitlines()
                                 if line.startswith("s ")]
                        if ticks != list(range(cap["ticks"] + 1)):
                            raise ValueError("event log does not have one state line per tick")
                    elif kind == ".png":
                        w, h, colours, _ = png_info(data)
                        # posed pictures must show a scene; start pictures may be dark by
                        # nature (a capture states its own floor, never below 2)
                        if colours < max(2, cap.get("min_colours", 8)):
                            raise ValueError("flat picture")
                    counts[kind] = counts.get(kind, 0) + 1
                except (OSError, ValueError, struct.error, KeyError) as err:
                    bad += 1
                    print("check: %s: %s" % (e["path"], err))
        print("check: %s: %s" % (mpath.name, ", ".join("%d %s" % (n, k) for k, n in sorted(counts.items()))))
    if control is not None:
        # negative control: one changed byte in the player block of the last record
        broken = bytearray(control)
        broken[-200] ^= 1
        try:
            caught = bool(b64fix.Trace(bytes(broken), keep=False).hash_errors)
        except (ValueError, struct.error, KeyError):
            caught = True
        print("check: negative control (one flipped trace byte) %s" % ("rejected" if caught else "NOT DETECTED"))
        bad += not caught
    if kcontrol is not None:
        broken = bytearray(kcontrol)
        broken[-200] ^= 1
        try:
            caught = bool(b64fix.Keyframes(bytes(broken)).hash_errors)
        except (ValueError, struct.error, KeyError):
            caught = True
        print("check: negative control (one flipped key-record byte) %s" % ("rejected" if caught else "NOT DETECTED"))
        bad += not caught
    print("check: %s" % ("PASS" if not bad else "FAIL (%d)" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
