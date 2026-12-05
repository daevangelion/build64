#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Pictures from a console: the receiving end of a diagnostic cart build
(make B64_HWSHOT=1, plat/n64/sys.c hwshot). A scene's `shot` pictures, taken
on a console with a SummerCart64 (no test harness), come through the SC64's
8 KiB buffer, 4 KiB at a time: the cart writes a piece at SC64 0x05000000 and
its control words at 0x05001E00 (magic, seq, picture, offset, bytes, total,
width << 16 | height; seq last), this reads both over USB and acknowledges
the piece by writing seq to 0x05001E40.

    hwshot.py OUTDIR [--usb auto|SERIAL|BUS:DEV | --fifo IN OUT] [--count N] [--idle S]

Start it after `sc64deployer upload` and before the console's RESET (it
owns the SC64's USB while it runs). Writes OUTDIR/hw-NNNN.ppm per whole
picture (NNNN the cart's picture number) and ends after --count pictures,
or --idle seconds (default 120) without a piece. --fifo IN OUT: ares' SC64
USB model (ARES_SC64=1, ARES_HARNESS=0), as tools/net/bridge.py.
"""
import argparse
import pathlib
import struct
import sys
import time

sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import bridge as br  # noqa: E402

CTRL, ACK, DATA, MAGIC = 0x05001E00, 0x05001E40, 0x05000000, 0x48534854


def mem_read(b, addr, n):
    b.command(b"m", addr, n)
    return br.answer(b, b"m", 2.0)


def mem_write(b, addr, data):
    b.command(b"M", addr, len(data), data)
    br.answer(b, b"M", 2.0)


def ppm(path, raw, width, height):
    """RGBA5551 big-endian rows (stride = len / height) as an RGB PPM."""
    stride = len(raw) // height
    out = bytearray()
    for y in range(height):
        row = raw[y * stride:y * stride + 2 * width]
        for (c,) in struct.iter_unpack(">H", row):
            r, g, b = (c >> 11) & 31, (c >> 6) & 31, (c >> 1) & 31
            out += bytes(((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2)))
    path.write_bytes(b"P6\n%d %d\n255\n" % (width, height) + bytes(out))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("outdir", type=pathlib.Path)
    ap.add_argument("--usb")
    ap.add_argument("--fifo", nargs=2)
    ap.add_argument("--count", type=int, default=1 << 30)
    ap.add_argument("--idle", type=float, default=120.0)
    ns = ap.parse_args()
    ns.outdir.mkdir(parents=True, exist_ok=True)
    device = br.Fifo(*ns.fifo) if ns.fifo else br.Usb(ns.usb or "auto")
    try:
        b = br.Bridge(device, ("127.0.0.1", 0), br.Stats())
        if not ns.fifo:
            br.identify(b)
        acked = struct.unpack(">I", mem_read(b, ACK, 4))[0]
        pictures, done, last = {}, 0, time.monotonic()
        br.log(f"hwshot: waiting for pictures (ack word {acked})")
        while done < ns.count and time.monotonic() - last < ns.idle:
            magic, seq, index, off, n, total, size = struct.unpack(">7I", mem_read(b, CTRL, 28))
            if magic != MAGIC or seq == acked or n > 4096 or off + n > total:
                time.sleep(0.001)
                continue
            data = mem_read(b, DATA, n)
            mem_write(b, ACK, struct.pack(">I", seq))
            acked, last = seq, time.monotonic()
            raw = pictures.setdefault(index, bytearray(total))
            raw[off:off + n] = data
            if off + n == total:
                path = ns.outdir / f"hw-{index:04d}.ppm"
                ppm(path, pictures.pop(index), size >> 16, size & 0xFFFF)
                done += 1
                br.log(f"hwshot: {path}")
        br.log(f"hwshot: {done} pictures")
    finally:
        if not ns.fifo:
            device.close()


if __name__ == "__main__":
    main()
