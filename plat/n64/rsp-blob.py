#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Pack an rspq overlay's text and data images as one ROM file (plat/n64/snd.c
loads it into the audio pool at boot): "B64R", u32 text bytes, u32 data
bytes, u32 0 (big endian), the text padded to 16, the data padded to 16.

    rsp-blob.py TEXT.bin DATA.bin OUT
"""
import struct
import sys


def pad16(b):
    return b + bytes(-len(b) % 16)


def main():
    if len(sys.argv) != 4:
        sys.exit("usage: rsp-blob.py TEXT.bin DATA.bin OUT")
    text = open(sys.argv[1], "rb").read()
    data = open(sys.argv[2], "rb").read()
    if not text or not data or len(text) > 4096 or len(data) > 4096:
        sys.exit(f"rsp-blob: text {len(text)} / data {len(data)} bytes outside 1..4096")
    with open(sys.argv[3], "wb") as f:
        f.write(struct.pack(">4sIII", b"B64R", len(text), len(data), 0) + pad16(text) + pad16(data))
    print(f"rsp-blob: {sys.argv[3]} text={len(text)} data={len(data)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
