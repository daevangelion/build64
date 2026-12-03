#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Code-unit reference gate (docs/architecture.md section 6): resident code
reaches an engine unit (engine/code/units.def) only through engine/code's
dispatch table, and no unit references another unit. Reads the linked cart
ELF (built with --emit-relocs). Game units are the D18 exception: resident
game data may point into them.

  unit-refs.py ELF UNITS_DEF
"""
import pathlib
import struct
import sys


def main():
    elf_path, units_def = sys.argv[1], sys.argv[2]
    engine = set()
    for line in pathlib.Path(units_def).read_text().splitlines():
        words = line.split("#", 1)[0].split()
        if words:
            engine.add(words[0])
    data = pathlib.Path(elf_path).read_bytes()
    h = struct.unpack_from(">16sHHIIIIIHHHHHH", data)
    sh = [struct.unpack_from(">10I", data, h[6] + i * 40) for i in range(h[12])]
    names_at = sh[h[13]][4]
    names = []
    for s in sh:
        end = data.index(b"\0", names_at + s[0])
        names.append(data[names_at + s[0]:end].decode())
    units = [(names[i][9:], s[3], s[3] + s[5]) for i, s in enumerate(sh) if names[i].startswith(".tlbcode.")]
    if not units:
        sys.exit("unit_refs ERROR: no code units in " + elf_path)

    def unit_of(address):
        for name, lo, hi in units:
            if lo <= address < hi:
                return name
        return None

    symtab = next(i for i, s in enumerate(sh) if s[1] == 2)
    strings = sh[sh[symtab][6]]
    symbols = []
    for off in range(sh[symtab][4], sh[symtab][4] + sh[symtab][5], 16):
        n, value, size, info, _, ndx = struct.unpack_from(">IIIBBH", data, off)
        end = data.index(b"\0", strings[4] + n)
        symbols.append((data[strings[4] + n:end].decode(), value, size, info & 15, ndx))
    # The dispatch table: engine/code/code.c's `units`.
    table = [(v, v + size) for n, v, size, t, ndx in symbols if n == "units" and t == 1]
    if len(table) != 1:
        sys.exit("unit_refs ERROR: engine/code's dispatch table `units` not found once")
    bad = []
    count = 0
    for i, s in enumerate(sh):
        if s[1] != 9 or not sh[s[7]][2] & 2:
            continue
        source = names[s[7]]
        source_unit = source[9:] if source.startswith(".tlbcode.") else None
        for off in range(s[4], s[4] + s[5], 8):
            at, info = struct.unpack_from(">II", data, off)
            symbol = symbols[info >> 8]
            target = symbol[1]
            if symbol[3] == 3:  # a section symbol: the section's own unit
                if symbol[4] >= len(sh):
                    continue
                section = names[symbol[4]]
                target_unit = section[9:] if section.startswith(".tlbcode.") else None
            else:
                target_unit = unit_of(target)
            if not target_unit or target_unit == source_unit:
                continue
            count += 1
            if source_unit:
                bad.append(f"unit {source_unit} references unit {target_unit} ({symbol[0] or '<section>'}) at 0x{at:08x}")
            elif target_unit in engine and not table[0][0] <= at < table[0][1]:
                bad.append(f"resident {source}@0x{at:08x} references engine unit {target_unit} "
                           f"({symbol[0] or '<section>'}) outside the dispatch table")
    if bad:
        print("unit_refs FAIL:\n  " + "\n  ".join(sorted(set(bad))[:40]))
        sys.exit(1)
    print(f"unit_refs PASS: {len(units)} units, {count} references into units, engine units only through the dispatch table")


if __name__ == "__main__":
    main()
