#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (test/run/pc-rank.py).
"""Rank functions and directories by the samples plat/n64/pc-profile.c logs.

usage: pc-rank.py ENGINE_LOG CART_ELF [TOP [GROUP_TOP]]
Statistical occupancy (a timer samples the interrupted PC), not cycle or
cache-miss counts. A PC is named by the ELF's function symbols (nm; code
units' functions sit at their fixed VAs) and owned by the input section of
the link map (CART_ELF's directory/build64.map) that holds it, which gives
its source file and group: game/, engine/<dir>, plat/n64, libdragon or libc.
Prints the groups' shares, the TOP (40) functions overall, then each
group's GROUP_TOP (8) functions.
A sample with bit 0 of its PC set was taken inside game_tick (pc-profile.c):
the phase line gives that share; PCRANK_PHASE=tick ranks those samples only,
PCRANK_PHASE=rest the others (the loop, the hash if logged, the render).
Each row also gives milliseconds per window tick (period x stride per sample).
NM selects the nm binary (default $N64_GCCPREFIX/bin/mips64-elf-nm).
"""
import bisect
import collections
import os
import pathlib
import re
import subprocess
import sys

if len(sys.argv) not in (3, 4, 5):
    raise SystemExit(__doc__)
log, elf = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
top = int(sys.argv[3]) if len(sys.argv) > 3 else 40
group_top = int(sys.argv[4]) if len(sys.argv) > 4 else 8
nm = os.environ.get("NM") or str(pathlib.Path(os.environ.get("N64_GCCPREFIX", pathlib.Path.home() / "sdks/mips64-toolchain")) / "bin/mips64-elf-nm")
mapfile = elf.with_suffix(".map")
if not mapfile.is_file():
    raise SystemExit(f"pc-rank: no link map {mapfile}")

funcs = []
for line in subprocess.run([nm, "-S", "-n", "--defined-only", str(elf)], capture_output=True, text=True, check=True).stdout.splitlines():
    fields = line.split()
    if len(fields) == 4 and fields[2] in "tTwW":
        funcs.append((int(fields[0], 16), int(fields[1], 16), fields[3]))
funcs.sort()
starts = [f[0] for f in funcs]

# Input sections: " .text.name 0xADDR 0xSIZE owner", the name alone on its
# line when it is long.
build = str(elf.parent.resolve()) + "/cart/"
sections, pending = [], None
for line in mapfile.read_text(errors="replace").splitlines():
    m = re.match(r"^ (\.\S+)?\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$", line)
    if m and (m[1] or pending) and int(m[3], 16):
        name = m[1] or pending
        if not name.startswith((".rodata", ".data", ".sdata", ".bss", ".sbss", ".debug", ".comment", ".eh_frame", ".MIPS", ".pdr", ".gnu")):
            sections.append((int(m[2], 16), int(m[3], 16), m[4].strip()))
    pending = line[1:].strip() if re.fullmatch(r" \.\S+", line) else None
sections.sort()
section_starts = [s[0] for s in sections]


def owner(pc):
    i = bisect.bisect_right(section_starts, pc) - 1
    if i >= 0 and pc < sections[i][0] + sections[i][1]:
        path = sections[i][2]
        if path.startswith(build):
            return path[len(build):]
        # an ELF and map copied out of their build directory
        cart = path.rfind("/cart/")
        return path[cart + len("/cart/"):] if cart >= 0 and "(" not in path else path
    return "?"


def group(path):
    archive = re.search(r"([^/]+)\.a\(", path)
    if archive:
        return "libdragon" if archive[1].startswith("libdragon") else "libc"
    if path.startswith("game/"):
        return "game/"
    if path.startswith("engine/"):
        return "/".join(path.split("/")[:2])
    if path.startswith("plat/"):
        return "/".join(path.split("/")[:2])
    if path.endswith(("crti.o", "crtn.o", "crtbegin.o", "crtend.o")):
        return "libc"
    return "?"


text = log.read_text(errors="replace")
header = re.findall(r"^pc-profile: .*$", text, re.M)
phase = os.environ.get("PCRANK_PHASE", "all")
if phase not in ("all", "tick", "rest"):
    raise SystemExit("pc-rank: PCRANK_PHASE is all, tick or rest")
ms_per_sample = 0.0
if header:
    h = dict(re.findall(r"(\w+)=(\S+)", header[-1]))
    window = int(h["last"]) - int(h["first"]) + 1
    ms_per_sample = int(h["period_us"]) * int(h["stride"]) / 1000 / window
counts, sizes = collections.Counter(), {}
groups, members = collections.Counter(), collections.defaultdict(collections.Counter)
total, phases = 0, collections.Counter()
for line in re.findall(r"^pc-sample:((?: [0-9a-f]{8})+)$", text, re.M):
    for word in line.split():
        pc, ticked = int(word, 16) & ~3, int(word, 16) & 1
        phases[ticked] += 1
        if phase != "all" and ticked != (phase == "tick"):
            continue
        i = bisect.bisect_right(starts, pc) - 1
        hit = i >= 0 and pc < funcs[i][0] + max(funcs[i][1], 4)
        name = funcs[i][2] if hit else f"?{pc:08x}"
        path = owner(pc)
        key = (name, path)
        sizes[key] = funcs[i][1] if hit else 0
        counts[key] += 1
        groups[group(path)] += 1
        members[group(path)][key] += 1
        total += 1
if not total:
    raise SystemExit("pc-rank: no pc-sample lines")


def row(key, n):
    name, path = key
    return f"{n:6d} {100 * n / total:5.1f}% {n * ms_per_sample:6.2f}ms size={sizes[key]:6d} {group(path):14s} {name} ({pathlib.PurePath(path).name})"


for line in header:
    print(line)
for line in re.findall(r"^pcprof-ticks: .*$", text, re.M):
    print(line)
print(f"samples {total} (phase {phase}; in game_tick {phases[1]}, rest {phases[0]}); ms per window tick: "
      f"game_tick {phases[1] * ms_per_sample:.2f}, rest {phases[0] * ms_per_sample:.2f}")
print("groups:")
for name, n in groups.most_common():
    print(f"{n:6d} {100 * n / total:5.1f}% {n * ms_per_sample:6.2f}ms {name}")
print(f"top {top} functions:")
for key, n in counts.most_common(top):
    print(row(key, n))
for name, n in groups.most_common():
    print(f"group {name} {100 * n / total:.1f}%:")
    for key, m in members[name].most_common(group_top):
        print(row(key, m))
