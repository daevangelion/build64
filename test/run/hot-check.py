#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""Check that the linked cart places plat/n64/hot.ld exactly as written.

usage: hot-check.py LINKER_MAP HOT_LD [--budget BYTES]

Reads the linker map's .text output section. Every input section matching an
entry of HOT_LD's .text block must come first in .text, starting at
__text_start, in the order of the entries, with nothing else between them.
The line `@window` in a comment of HOT_LD marks where the render window
starts: its extent (to the end of the list) is reported against the I-cache
size, as is what precedes it. Also reported: entries that matched nothing (a
renamed or removed function). Fails only when the placement differs from the
file; the extent is a report, not a gate (docs/architecture.md section 6).

Data blocks (any other output section of HOT_LD, e.g. .bss) are checked the
same way against their own output section, and stricter: every entry must
match a linked section (a renamed variable would silently lose its place). A
block holding the pad statement `. = ALIGN(ABSOLUTE(.) + K, A) - K -
ABSOLUTE(.);` must have its first input section at an address congruent to
A - K modulo A: the D-cache set it was placed on.
"""
import argparse
import fnmatch
import pathlib
import re
import sys

ICACHE = 16384
NUMBER = r"(0x[0-9a-fA-F]+|\d+)"
# `. =` at the start of an output section, `. +=` after its first input section
PAD = re.compile(r"\.\s*\+?=\s*ALIGN\s*\(\s*ABSOLUTE\s*\(\s*\.\s*\)\s*\+\s*" + NUMBER + r"\s*,\s*" + NUMBER +
                 r"\s*\)\s*-\s*" + NUMBER + r"\s*-\s*ABSOLUTE\s*\(\s*\.\s*\)\s*;")


def hot_blocks(text):
    """[(output section, body)] of HOT_LD, comments removed except that a
    comment holding `@window` becomes a line `@window`."""
    text = re.sub(r"/\*(.*?)\*/", lambda m: "\n@window\n" if "@window" in m[1] else "", text, flags=re.S)
    return re.findall(r"(\.[\w.]+)\s*:\s*\{(.*?)\}", text, flags=re.S)


def block_entries(body):
    """(entries, index of the first window entry or None) of one block."""
    window = None
    entries = []
    for line in body.splitlines():
        line = line.strip()
        if line == "@window":
            window = len(entries)
            continue
        match = re.fullmatch(r"(\S+?)\((\S+)\)", line)
        if match:
            entries.append((match[1], match[2], line))
    return entries, window


def hot_entries(text):
    """(entries, index of the first window entry or None) of the .text block.
    `@window` in a comment marks the entry after it as the start of the
    render window."""
    for name, body in hot_blocks(text):
        if name == ".text":
            return block_entries(body)
    return [], None


def output_section(map_text, output):
    """(__text_start if assigned there else None, input sections of the output
    section: (name, address, size, path), empty ones left out)."""
    lines = map_text.splitlines()
    start = next((i for i, l in enumerate(lines) if re.match(r"^" + re.escape(output) + r"(\s|$)", l)), None)
    if start is None:
        raise ValueError(f"linker map has no {output} output section")
    text_start = None
    sections = []
    i = start + 1
    pending = None
    while i < len(lines):
        line = lines[i]
        i += 1
        if line and not line[0].isspace():
            break  # next output section
        match = re.match(r"^\s+0x([0-9a-f]+)\s+__text_start = \.$", line)
        if match:
            text_start = int(match[1], 16)
            continue
        match = re.match(r"^ (\S+)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$", line)
        if match and match[1] != "*fill*" and not match[1].startswith("*"):
            sections.append((match[1], int(match[2], 16), int(match[3], 16), match[4]))
            pending = None
            continue
        match = re.match(r"^ (\.\S+)$", line)
        if match:
            pending = match[1]
            continue
        match = re.match(r"^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$", line)
        if match and pending:
            sections.append((pending, int(match[1], 16), int(match[2], 16), match[3]))
            pending = None
    return text_start, [s for s in sections if s[2]]


def text_sections(map_text):
    """Input sections of the .text output section: (name, address, size, path)."""
    text_start, sections = output_section(map_text, ".text")
    if text_start is None:
        raise ValueError("linker map has no __text_start")
    return text_start, sections


def matches(entry, section):
    pattern, names, _ = entry
    name, _, _, path = section
    if ":" in pattern:
        archive, member = pattern.split(":", 1)
        pattern = f"{archive}({member})"
    return fnmatch.fnmatchcase(path, pattern) and any(fnmatch.fnmatchcase(name, n) for n in names.split())


def check_data(map_text, output, body):
    """One data block: its entries first in the output section, in order, and
    the entry after each pad statement on the set of that pad (the first
    input section it matches). Returns the report line."""
    entries, _ = block_entries(body)
    _, sections = output_section(map_text, output)
    expected = []
    for entry in entries:
        found = [s for s in sections if matches(entry, s)]
        if not found:
            raise ValueError(f"hot data entry matches no linked section: {entry[2]} in {output}")
        expected += [s for s in found if s not in expected]
    if sections[:len(expected)] != expected:
        for want, got in zip(expected, sections):
            if want != got:
                raise ValueError(f"hot data order differs in {output} at {want[0]} ({want[3].rsplit('/', 1)[-1]}): "
                                 f"found {got[0]} ({got[3].rsplit('/', 1)[-1]}) at {got[1]:08x}")
        raise ValueError(f"hot data sections are not first in {output}")
    report = f"hot data: {output}" + (f" {len(expected)} sections first" if expected else "")
    pending, pads = None, 0
    for line in body.splitlines():
        pad = PAD.search(line)
        if pad:
            pending = pad
            continue
        match = re.fullmatch(r"(\S+?)\((\S+)\)", line.strip())
        if not match or not pending:
            continue
        pad, pending = pending, None
        k, align = int(pad[1], 0), int(pad[2], 0)
        if int(pad[3], 0) != k or not align or align & (align - 1):
            raise ValueError(f"{output}: the pad statement must subtract its own K and align to a power of two")
        want = (align - k) % align
        first = next(s for s in sections if matches((match[1], match[2], line.strip()), s))
        got = first[1] % align
        if got != want:
            raise ValueError(f"hot data {first[0]} in {output} at {first[1]:08x}, D-cache set {got:#x}, not {want:#x}")
        pads += 1
        if pads == 1:
            report += f", starts at {first[1]:08x} (set {want:#x} of {align:#x})"
    if pending:
        if not sections:
            raise ValueError(f"{output} has no input section to place on D-cache set {(int(pending[2], 0) - int(pending[1], 0)) % int(pending[2], 0):#x}")
        got, align, k = sections[0][1], int(pending[2], 0), int(pending[1], 0)
        if got % align != (align - k) % align:
            raise ValueError(f"hot data {output} starts at {got:08x}, D-cache set {got % align:#x}, not {(align - k) % align:#x}")
        report += f", starts at {got:08x} (set {(align - k) % align:#x} of {align:#x})"
    if pads > 1:
        report += f", {pads} entries placed on their sets"
    return report


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("map", type=pathlib.Path)
    ap.add_argument("hot", type=pathlib.Path)
    ap.add_argument("--budget", type=int, default=ICACHE)
    ns = ap.parse_args()
    hot_text, map_text = ns.hot.read_text(), ns.map.read_text()
    entries, window = hot_entries(hot_text)
    if not entries:
        raise ValueError(f"{ns.hot}: no entries")
    text_start, sections = text_sections(map_text)
    expected, unmatched, window_at = [], [], None
    for i, entry in enumerate(entries):
        if i == window:
            window_at = len(expected)
        found = [s for s in sections if matches(entry, s)]
        if not found:
            unmatched.append(entry[2])
        expected += [s for s in found if s not in expected]
    actual = sections[:len(expected)]
    if actual != expected:
        for want, got in zip(expected, actual):
            if want != got:
                raise ValueError(f"hot order differs at {want[0]} ({want[3].rsplit('/', 1)[-1]}): "
                                 f"found {got[0]} ({got[3].rsplit('/', 1)[-1]}) at {got[1]:08x}")
        raise ValueError("hot sections are not first in .text")
    if expected[0][1] != text_start:
        raise ValueError(f"hot region starts at {expected[0][1]:08x}, not __text_start {text_start:08x}")
    end = expected[-1][1] + expected[-1][2]
    # The budget applies to the render window (from its marker to the end of the
    # list, else the whole list); what precedes it is deliberately placed to be
    # overlaid by the window's tail.
    first = expected[window_at or 0][1]
    extent = end - first
    print(f"hot: {len(expected)} sections {text_start:08x}-{end:08x} ordered={end - text_start}"
          + (f" prefix={first - text_start} window={extent}" if window_at else "")
          + f" icache={ns.budget} {'fits' if extent <= ns.budget else 'EXCEEDS by %d' % (extent - ns.budget)}")
    if unmatched:
        print("hot: entries matching no linked section: " + ", ".join(unmatched), file=sys.stderr)
    for output, body in hot_blocks(hot_text):
        if output != ".text":
            print(check_data(map_text, output, body))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        raise SystemExit(f"hot-check FAIL: {error}")
