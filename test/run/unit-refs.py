#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Code-unit reference gate (docs/architecture.md section 6): resident code
reaches an engine unit (engine/code/units.def) only through
engine/code's dispatch table, and no unit's code references another unit.
Reads the linked cart ELF (built with --emit-relocs). Game units are the
D18 exception: resident game data may point into them. A game unit's
read-only data may name another game unit's function addresses (data
words, R_MIPS_32, outside every function of the unit: compared, never
called, e.g. Shadow Warrior's save registry in unit gsave); nothing
references an engine unit from another unit.

After the ELF passes, two planted references must fail (controls): code of
a game unit naming another game unit, and a game unit's data word naming
an engine unit. A build with fewer than two game units has no code
control; one with no game unit has neither.

  unit-refs.py ELF UNITS_DEF
"""
import pathlib
import struct
import sys

R_MIPS_32 = 2
R_MIPS_26 = 4
STT_FUNC = 2


def classify(refs, engine, table):
    """The gate's failures for references (at, type, target_unit, source,
    source_unit, symbol name, inside a function of the source unit)."""
    bad = []
    for at, rtype, target_unit, source, source_unit, name, in_code in refs:
        if source_unit:
            if target_unit in engine or source_unit in engine:
                bad.append(f"unit {source_unit} references unit {target_unit} ({name}) at 0x{at:08x}")
            elif rtype != R_MIPS_32 or in_code:
                bad.append(f"unit {source_unit} code references unit {target_unit} ({name}) at 0x{at:08x}")
        elif target_unit in engine and not table[0] <= at < table[1]:
            bad.append(f"resident {source}@0x{at:08x} references engine unit {target_unit} "
                       f"({name}) outside the dispatch table")
    return bad


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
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
    # Every unit's functions, sorted, for "is this word inside code".
    funcs = sorted((v, v + size) for n, v, size, t, ndx in symbols if t == STT_FUNC and size and unit_of(v))

    def in_code(address):
        lo, hi = 0, len(funcs)
        while lo < hi:
            mid = (lo + hi) // 2
            if funcs[mid][1] <= address:
                lo = mid + 1
            else:
                hi = mid
        return lo < len(funcs) and funcs[lo][0] <= address

    refs = []
    for i, s in enumerate(sh):
        if s[1] != 9 or not sh[s[7]][2] & 2:
            continue
        source = names[s[7]]
        source_unit = source[9:] if source.startswith(".tlbcode.") else None
        for off in range(s[4], s[4] + s[5], 8):
            at, info = struct.unpack_from(">II", data, off)
            symbol = symbols[info >> 8]
            if symbol[3] == 3:  # a section symbol: the section's own unit
                if symbol[4] >= len(sh):
                    continue
                section = names[symbol[4]]
                target_unit = section[9:] if section.startswith(".tlbcode.") else None
            else:
                target_unit = unit_of(symbol[1])
            if not target_unit or target_unit == source_unit:
                continue
            refs.append((at, info & 0xff, target_unit, source, source_unit, symbol[0] or "<section>",
                         bool(source_unit) and in_code(at)))
    bad = classify(refs, engine, table[0])
    if bad:
        print("unit_refs FAIL:\n  " + "\n  ".join(sorted(set(bad))[:40]))
        sys.exit(1)
    allowed = sum(1 for r in refs if r[4] and r[4] not in engine)

    # Planted controls: each added reference alone must fail the gate.
    game = [(name, lo, hi) for name, lo, hi in units if name not in engine]
    engine_units = [(name, lo, hi) for name, lo, hi in units if name in engine]
    controls = []
    if len(game) >= 2:
        x, y = game[0], game[1]
        f = next((lo for lo, hi in funcs if x[1] <= lo < x[2]), None)
        if f is not None:
            controls.append(("code-to-code between game units",
                             (f, R_MIPS_26, y[0], ".tlbcode." + x[0], x[0], "planted", True)))
    if game and engine_units:
        x = game[0]
        word = next((r[0] for r in refs if r[4] == x[0] and r[1] == R_MIPS_32 and not r[6]), None)
        if word is None:
            word = next((a for a in range(x[1], x[2], 4) if not in_code(a)), None)
        if word is not None:
            controls.append(("game unit data naming an engine unit",
                             (word, R_MIPS_32, engine_units[0][0], ".tlbcode." + x[0], x[0], "planted", False)))
    for what, plant in controls:
        if not classify(refs + [plant], engine, table[0]):
            sys.exit(f"unit_refs control FAIL: planted {what} passed")
        print(f"unit_refs control: planted {what}: caught")
    print(f"unit_refs PASS: {len(units)} units, {len(refs)} references into units, engine units only through the "
          f"dispatch table, {allowed} game-unit data words naming game units, {len(controls)} controls")


if __name__ == "__main__":
    main()
