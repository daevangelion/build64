#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Derived from Shadow Warrior src at befcdd0 (the port's code units, swunit.h); see game/sw/LICENSE.
"""The game's code units on the linked cart ELF (swunit.h, units.def).

Usage: unitcheck.py [--control] ELF   (the ELF of `make elf`/`make rom`
with B64_GAME=sw: linked with --emit-relocs)

Fails (exit 1) when
- a transient unit (gstart, gspawn) is larger than the frames the engine
  gives its call in game_map_start (eng_code_run, include/b64/eng.h: 8);
- resident code or data refers to a transient unit, other than the
  engine's dispatch table (`units`, engine/code/code.c) naming its entry
  b64_unit_<unit>;
- resident code (a text section) refers to a game closure unit: resident
  code reaches one only through data (the entry table swEntry, the state
  tables of its own actors, D18);
- a game unit refers to another code unit (the engine's included), but
  for gsave's registry (saveable.h): 32-bit data words naming functions of
  the closure units, whose addresses a save compares and never calls;
Controls: the scan must see resident data referring to the family units
and each transient unit referring to resident code; without them it proves
nothing and fails.
--control (negative control): family unit ai_bunny is checked as if it were
transient; the resident state tables and swEntry that point into it must
make the check fail.
Prints one line per game unit: pages, bytes, references in and out.
"""
import pathlib
import struct
import sys

PAGE = 4096
R_MIPS_32 = 2
TRANSIENT = {"gstart": 8, "gspawn": 8, "gsave": 4}
GAME_DEF = pathlib.Path(__file__).resolve().parents[1] / "units.def"


def game_units():
    names = set()
    for line in GAME_DEF.read_text().splitlines():
        words = line.split("#", 1)[0].split()
        if words:
            names.add(words[0])
    return names


def main(path, control):
    transient = dict(TRANSIENT)
    if control:
        transient["ai_bunny"] = 8
    data = open(path, "rb").read()
    if data[:6] != b"\x7fELF\x01\x02":
        raise SystemExit(f"{path}: not a 32-bit big-endian ELF")
    h = struct.unpack_from(">16sHHIIIIIHHHHHH", data)
    sh = [struct.unpack_from(">10I", data, h[6] + i * 40) for i in range(h[12])]
    strtab = data[sh[h[13]][4]:sh[h[13]][4] + sh[h[13]][5]]

    def name_at(table, offset):
        return table[offset:table.index(b"\0", offset)].decode()

    names = [name_at(strtab, s[0]) for s in sh]
    units = {names[i][9:]: (s[3], s[3] + s[5], s[5]) for i, s in enumerate(sh) if names[i].startswith(".tlbcode.")}
    game = game_units() & set(units)
    for unit in transient:
        if unit not in units:
            raise SystemExit(f"unitcheck: FAIL: no code unit {unit} in {path}")

    def unit_of(address):
        for unit, (lo, hi, _) in units.items():
            if lo <= address < hi:
                return unit
        return None

    errors = []
    refs_in = {u: 0 for u in game}
    refs_out = {u: 0 for u in game}
    registry_refs = 0
    relocations = [s for s in sh if s[1] == 9]
    if not relocations:
        raise SystemExit("unitcheck: FAIL: the ELF has no relocations (link with --emit-relocs)")
    symtabs = {}
    for rel in relocations:
        target = rel[7]
        if not sh[target][2] & 2:
            continue
        tname = names[target]
        source = tname[9:] if tname.startswith(".tlbcode.") else None
        code = bool(sh[target][2] & 4)
        if rel[6] not in symtabs:
            st = sh[rel[6]]
            strings = data[sh[st[6]][4]:sh[st[6]][4] + sh[st[6]][5]]
            symtabs[rel[6]] = [(name_at(strings, n), v, i & 15, x) for n, v, _, i, _, x in
                               struct.iter_unpack(">IIIBBH", data[st[4]:st[4] + st[5]])]
        symbols = symtabs[rel[6]]
        for offset, info in struct.iter_unpack(">II", data[rel[4]:rel[4] + rel[5]]):
            name, value, kind, ndx = symbols[info >> 8]
            if kind == 3 and ndx < len(sh):
                section = names[ndx]
                unit = section[9:] if section.startswith(".tlbcode.") else None
            else:
                unit = unit_of(value)
            if source is None:
                if unit not in game:
                    continue
                refs_in[unit] += 1
                if unit in transient:
                    if name != f"b64_unit_{unit}":
                        errors.append(f"resident {tname}@{offset:08x} refers to transient {unit}:{name or '<section>'}")
                elif code:
                    errors.append(f"resident code {tname}@{offset:08x} refers to {unit}:{name or '<section>'}")
            elif source in game:
                if unit is None:
                    refs_out[source] += 1
                elif unit == source:
                    pass
                elif source == "gsave" and unit in game and unit not in transient and (info & 0xFF) == R_MIPS_32:
                    registry_refs += 1
                else:
                    errors.append(f"unit {source} @{offset:08x} refers to unit {unit}:{name or '<section>'}")
    family_refs = sum(n for u, n in refs_in.items() if u.startswith("ai_") and u not in transient)
    if not family_refs:
        errors.append("control: no resident reference into a family unit seen (the scan sees nothing)")
    for unit in sorted(game, key=lambda u: units[u][0]):
        pages = units[unit][2] // PAGE
        budget = transient.get(unit)
        print(f"unitcheck: {unit} pages={pages}" + (f" budget={budget}" if budget else "") +
              f" bytes={units[unit][2]} refs_in={refs_in[unit]} refs_out={refs_out[unit]}")
        if budget and pages > budget:
            errors.append(f"unit {unit}: {pages} pages, its call has {budget} frames")
        if unit in transient and not refs_out[unit]:
            errors.append(f"control: unit {unit} has no reference to resident code (the scan sees nothing)")
    print(f"unitcheck: resident references into family units: {family_refs}")
    print(f"unitcheck: gsave registry words naming closure-unit functions: {registry_refs}")
    for e in errors[:60]:
        print(f"unitcheck: {e}")
    if len(errors) > 60:
        print(f"unitcheck: ... {len(errors) - 60} more")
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
