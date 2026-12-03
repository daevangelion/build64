#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The cart limit (docs/architecture.md 4.3): the built ROM must fit the
64 MiB cart. Run by the ROM rule on n64tool's output before it is kept;
tools/restab/packbind.py refuses earlier a pack that would end past the cart
at its ROM offset. Negative control: test/run/rom-size-controls.py.

    rom-size-gate.py ROM
"""
import os
import sys

CART_BYTES = 64 * 1024 * 1024


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: rom-size-gate.py ROM")
    size = os.path.getsize(sys.argv[1])
    if size > CART_BYTES:
        sys.exit(f"rom-size FAIL: {size} bytes exceed the 64 MiB cart ({CART_BYTES}) by {size - CART_BYTES}")
    print(f"rom-size: {size} bytes of {CART_BYTES} ({CART_BYTES - size} free)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
