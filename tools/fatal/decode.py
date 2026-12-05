#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Decode a build64 fatal screen's QR code.

    tools/fatal/decode.py [--image PHOTO] [TEXT] [crashqr-decode options]

TEXT is what a phone's QR reader shows (LDCR.1.<base45>.), as an argument or
on standard input; --image reads the symbol from a photograph or screenshot
(needs the Python modules zxing-cpp or opencv-python, with Pillow). The
record is libdragon's crash record (crashqr.h); this runs the SDK's
crashqr-decode ($N64_INST/bin, default the Makefile's prefix) with the ELF
archive $B64_WORK/elf (tools/fatal/archive.py, written by every delivery
tool), so the ELF is found by the record's build id. It prints the kind and
cause, the function and source line of the PC, the RA's call site and each
frame, the code unit of any address in one (from the ELF's .tlbcode
sections), the registers, the CP0 values and the TLB entries. --elf FILE
names the ELF instead.
"""
import os
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]


def main():
    if any(a in ("-h", "--help") for a in sys.argv[1:]):
        print(__doc__)
    work = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
    inst = pathlib.Path(os.environ.get("N64_INST", pathlib.Path.home() / "sdks/n64-sdk-build64"))
    tool = inst / "bin/crashqr-decode"
    if not tool.is_file():
        raise SystemExit(f"decode: {tool} missing: an SDK prefix with crashqr (plat/n64/build_sdk.py; set N64_INST)")
    os.environ.setdefault("N64_GCCPREFIX", str(pathlib.Path.home() / "sdks/mips64-toolchain"))
    os.environ.setdefault("CRASHQR_ELF_DIR", str(work / "elf"))
    os.execv(sys.executable, [sys.executable, str(tool), *sys.argv[1:]])


if __name__ == "__main__":
    main()
