#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Derived from NBlood source/blood/src at 497385d6 (the port's code units, gameunit.h); see game/blood/LICENSE.
"""The game's transient code units on the linked cart ELF (gameunit.h).

Usage: unitcheck.py [--control] ELF   (the ELF of `make rom` with
B64_GAME=blood: linked with --emit-relocs, units packed)

Fails (exit 1) when
- a transient unit is larger than the frames the engine gives its call
  (eng_code_run, include/b64/eng.h): ginit and gstart 8 pages, gsave 4;
- resident code or data refers to a transient unit's code or data, other
  than the engine's dispatch table (`units`, engine/code/code.c) naming its
  entry b64_unit_<unit>: everything else would run, or read, the unit while
  it is not loaded;
- a transient unit refers to another code unit (families, mp, the engine's),
  or another unit refers to a transient one.
Controls: the scan must see the resident references into the family units
the AI state tables hold (D18) and each transient unit's references to
resident code; without them it proves nothing and fails.
--control (negative control): family unit ai_garg is checked as if it were
transient too; the resident AI state tables that point into it must make
the check fail.
Prints one line per unit: pages, budget, bytes, references out.
"""
import struct
import sys

BUDGET = {"ginit": 8, "gstart": 8, "gsave": 4}
PAGE = 4096


def main(path, control):
    if control:
        BUDGET["ai_garg"] = 8
    data = open(path, "rb").read()
    if data[:6] != b"\x7fELF\x01\x02":
        raise SystemExit(f"{path}: not a 32-bit big-endian ELF")
    h = struct.unpack_from(">16sHHIIIIIHHHHHH", data)
    sh = [struct.unpack_from(">10I", data, h[6] + i * 40) for i in range(h[12])]
    names_sh = sh[h[13]]
    strtab = data[names_sh[4]:names_sh[4] + names_sh[5]]

    def name_at(table, offset):
        return table[offset:table.index(b"\0", offset)].decode()

    names = [name_at(strtab, s[0]) for s in sh]
    units = {names[i][9:]: (s[3], s[3] + s[5], s[5]) for i, s in enumerate(sh) if names[i].startswith(".tlbcode.")}
    for unit in BUDGET:
        if unit not in units:
            raise SystemExit(f"unitcheck: FAIL: no code unit {unit} in {path}")

    def unit_of(address):
        for unit, (lo, hi, _) in units.items():
            if lo <= address < hi:
                return unit
        return None

    errors, resident_family_refs = [], 0
    out_refs = {unit: 0 for unit in BUDGET}
    relocations = [s for s in sh if s[1] == 9]
    if not relocations:
        raise SystemExit("unitcheck: FAIL: the ELF has no relocations (link with --emit-relocs)")
    symtabs = {}
    for rel in relocations:
        target = rel[7]
        if not sh[target][2] & 2:
            continue
        source = names[target][9:] if names[target].startswith(".tlbcode.") else None
        if rel[6] not in symtabs:
            st = sh[rel[6]]
            strings = data[sh[st[6]][4]:sh[st[6]][4] + sh[st[6]][5]]
            symtabs[rel[6]] = [(name_at(strings, n), v) for n, v, _, _, _, _ in
                               struct.iter_unpack(">IIIBBH", data[st[4]:st[4] + st[5]])]
        symbols = symtabs[rel[6]]
        for offset, info in struct.iter_unpack(">II", data[rel[4]:rel[4] + rel[5]]):
            name, value = symbols[info >> 8]
            unit = unit_of(value)
            if source is None:
                if unit and unit.startswith("ai_") and unit not in BUDGET:
                    resident_family_refs += 1
                if unit in BUDGET and name != f"b64_unit_{unit}":
                    errors.append(f"resident {names[target]}@{offset:08x} refers to {unit}:{name or '<section>'}")
            elif source in BUDGET:
                if unit is None:
                    out_refs[source] += 1
                elif unit != source:
                    errors.append(f"unit {source} @{offset:08x} refers to unit {unit}:{name or '<section>'}")
            elif unit in BUDGET:
                errors.append(f"unit {source} @{offset:08x} refers to unit {unit}:{name or '<section>'}")
    if not resident_family_refs:
        errors.append("control: no resident reference into a family unit seen (the scan sees nothing)")
    for unit, budget in BUDGET.items():
        pages = units[unit][2] // PAGE
        print(f"unitcheck: {unit} pages={pages} budget={budget} bytes={units[unit][2]} refs_out={out_refs[unit]}")
        if pages > budget:
            errors.append(f"unit {unit}: {pages} pages, its calls have {budget} frames")
        if not out_refs[unit]:
            errors.append(f"control: unit {unit} has no reference to resident code (the scan sees nothing)")
    print(f"unitcheck: resident references into family units: {resident_family_refs}")
    for e in errors:
        print(f"unitcheck: {e}")
    print("unitcheck: " + ("FAIL" if errors else "PASS"))
    return 1 if errors else 0


if __name__ == "__main__":
    args = sys.argv[1:]
    flag = args[:1] == ["--control"]
    if flag:
        args = args[1:]
    if len(args) != 1:
        raise SystemExit(__doc__)
    sys.exit(main(args[0], flag))
