#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The frame ring of a B64_FBRING=1 cart (plat/n64/sys.c) out of the
SummerCart64's SDRAM, as PNG pictures in the order they were shown.

    tools/net/fbring.py OUTDIR [--dump FILE]

Without --dump it runs `sc64deployer dump` of SDRAM 0x2000000..0x3FE0000
itself (the SC64 must be free: the bridge stopped); the ring lies above the
cart's content, from a 1 MiB boundary. Each slot (0x28000 bytes) holds a
16-bit RGBA5551 picture and, in its last 32 bytes, the header: magic
"FBRG", seq, time us, width << 16 | height, stride, ring base,
microseconds since the frame before, slots.
OUTDIR gets fNNNNNN.png per slot and frames.txt (one line per picture)."""
import argparse
import pathlib
import struct
import subprocess
import sys
import zlib

START, END, SLOT = 0x2000000, 0x3FE0000, 0x28000


def png(path, width, height, rgb):
    raw = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--dump")
    ns = ap.parse_args()
    out = pathlib.Path(ns.out)
    out.mkdir(parents=True, exist_ok=True)
    dump = pathlib.Path(ns.dump) if ns.dump else out / "ring.bin"
    if not ns.dump:
        subprocess.run(["sc64deployer", "dump", hex(START), hex(END - START), str(dump)], check=True)
    data = dump.read_bytes()
    frames = []
    for at in range(0, len(data) - SLOT + 1, 0x8000):
        slot = data[at:at + SLOT]
        magic, seq, us, wh, stride, base, dt, slots = struct.unpack(">8I", slot[SLOT - 32:])
        if magic != 0x46425247 or base < START or (START + at - base) % SLOT or not slots:
            continue
        width, height = wh >> 16, wh & 0xFFFF
        if not (0 < width <= 640 and 0 < height <= 480 and stride >= 2 * width and stride * height <= SLOT - 32):
            continue
        frames.append((seq, at, us, width, height, stride, dt))
    frames.sort()
    lines = []
    for seq, at, us, width, height, stride, dt in frames:
        slot = data[at:at + SLOT]
        rgb = bytearray(width * height * 3)
        for y in range(height):
            row = slot[y * stride:y * stride + 2 * width]
            for x in range(width):
                p = row[2 * x] << 8 | row[2 * x + 1]
                r, g, b = p >> 11 & 31, p >> 6 & 31, p >> 1 & 31
                i = (y * width + x) * 3
                rgb[i], rgb[i + 1], rgb[i + 2] = r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2
        png(out / f"f{seq:06d}.png", width, height, bytes(rgb))
        lines.append(f"seq={seq} sdram={START + at:#x} us={us} dt_us={dt}")
    (out / "frames.txt").write_text("".join(x + "\n" for x in lines))
    print(f"fbring: {len(frames)} pictures in {out}" + (f", seq {frames[0][0]}..{frames[-1][0]}" if frames else ""))
    return 0 if frames else 1


if __name__ == "__main__":
    sys.exit(main())
