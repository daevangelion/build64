# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""Fail an ELF (test or shipping) retaining a libc printf or decimal-FP formatter
engine, newlib's FILE stream machinery or abort's signal path (plat/n64/fmt-sdk.c
has no FILE streams but stdout and stderr), or, with --size-json, the SDK
crash-inspector cluster."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("elf", type=Path)
p.add_argument("--nm", default=str(Path(os.environ.get("N64_GCCPREFIX", Path.home() / "sdks/mips64-toolchain")) / "bin/mips64-elf-nm"))
p.add_argument("--size-json", type=Path, help="size_gate report: also fail if the SDK inspector cluster is linked")
a = p.parse_args()
result = subprocess.run([a.nm, "--defined-only", "--format=posix", str(a.elf)],
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
if result.returncode:
    sys.exit("formatter_link ERROR: " + result.stderr.strip())
stdio = {"printf", "iprintf", "fprintf", "fiprintf", "sprintf", "siprintf", "snprintf", "sniprintf",
         "asprintf", "asiprintf", "vprintf", "viprintf", "vfprintf", "vfiprintf", "vsprintf", "vsiprintf",
         "vsnprintf", "vsniprintf", "vasprintf", "vasiprintf", "svfprintf", "svfiprintf",
         "printf_i", "printf_float", "dtoa", "ldtoa", "ftoa"}
files = {"__sfvwrite_r", "__sinit", "_fflush_r", "fflush", "setvbuf", "_fwrite_r", "__swsetup_r", "__smakebuf_r",
         "_fclose_r", "raise", "_raise_r", "signal", "_signal_r"}
bad = []
streams = []
for line in result.stdout.splitlines():
    fields = line.split()
    if not fields:
        continue
    name = fields[0]
    if name in files:
        streams.append(name)
    base = name.lstrip("_")
    if base.endswith("_r"):
        base = base[:-2]
    if base in stdio:
        bad.append(name)
if bad:
    print("formatter_link OVER: retained libc printf/float engines: " + ",".join(sorted(bad)))
    sys.exit(1)
if streams:
    print("formatter_link OVER: retained newlib FILE stream or signal code: " + ",".join(sorted(streams)))
    sys.exit(1)
if a.size_json:
    cluster = {"libdragon.a(inspector.o)", "libdragon.a(console.o)", "libdragon.a(graphics.o)", "libdragon.a(symtable.o)"}
    retained = cluster.intersection(json.loads(a.size_json.read_text())["objects"])
    if retained:
        print("formatter_link OVER: SDK crash inspector cluster linked: " + ",".join(sorted(retained)))
        sys.exit(1)
print("formatter_link PASS: no libc printf/decimal-FP engines" + (" or SDK inspector cluster" if a.size_json else "") + " in the ELF")
