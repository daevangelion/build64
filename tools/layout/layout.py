#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""plat/n64/hot.ld from traced frames: the steps around place.c and dsplit.c
(tools/layout/README.md; hotld.sh runs them in order).

  layout.py prep2 HOT_LD OUTDIR MAP... -- BUILD[*WEIGHT]:TRACE...
      -> OUTDIR/{entries.txt,build<k>.txt,lists.txt,trace.bin} (place.c's input)
  layout.py emit2 OUTDIR ORDER HOT_LD         -> HOT_LD's render window from place's order
  layout.py blocks MAP game|test|pads         -> "hex hex": game: .data's end and the
      .sdata+.sbss bytes after the .sdata pad; test: the .sdata block's first
      byte after its pad and its length up to .bss (physical addresses);
      pads: the .sdata pad and the .bss pad (decimal bytes)
  layout.py objects MAP ELF HOT_LD [OBJ:SYMBOL...] -> dsplit's OBJECTS (after an
      "sdata" line from `blocks MAP test`): each hot .bss object (those of
      HOT_LD's .bss block, plus any named) as its hot.ld entry, physical
      address and size, in the order of the symbol names
  layout.py demit DSPLIT_OUT HOT_LD           -> HOT_LD's .sdata pad and .bss block
  layout.py rest MAP OBJECTS                  -> dsplit's "rest" lines: the .bss input
      sections of MAP that hold none of OBJECTS' objects, in link order
  layout.py dtrace XTRACE OUT                 -> OUT: XTRACE's data records as dsplit's
      TRACE (line | 1 for a write; repeats of one line merged)
  layout.py lists PACK...                     -> exit 0 when every PACK holds a static
      lists section (n64-pack.md 7, cooked with --lists), else name the ones that
      do not and exit 1: a frame traced without lists trains the window on code
      the cart's maps do not run (static sectors drawn today's way)

Traces: the cache-trace ares's B64_XTRACE (or B64_ITRACE) streams,
0xffffffff starts a frame.
"""
import bisect
import importlib.util
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("hotcheck", os.path.join(HERE, "../../test/run/hot-check.py"))
hc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(hc)
_spec = importlib.util.spec_from_file_location("restab", os.path.join(HERE, "../restab/restab.py"))
restab = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(restab)
LISTS = range(0x4000, 0x4100)   # map m's static lists: section 0x4000 + m (tools/cook/n64_pack.py)
GCCPREFIX = os.environ.get("N64_GCCPREFIX", os.path.join(os.path.expanduser("~"), "sdks/mips64-toolchain"))
NM = os.environ.get("NM", os.path.join(GCCPREFIX, "bin/mips64-elf-nm"))
OBJDUMP = os.environ.get("OBJDUMP", os.path.join(GCCPREFIX, "bin/mips64-elf-objdump"))
_aligns = {}


def _headers(path):
    """{section name: (alignment, header index)} of an object or archive member."""
    m = re.match(r"(.*\.a)\(([^)]+)\)$", path)
    file, member = (m[1], m[2]) if m else (path, None)
    if file not in _aligns:
        table, cur = {}, None
        out = subprocess.run([OBJDUMP, "-h", file], capture_output=True, text=True).stdout
        for line in out.splitlines():
            h = re.match(r"^(\S+):\s+file format", line)
            if h:
                cur = table.setdefault(h[1] if file.endswith(".a") else None, {})
                continue
            f = line.split()
            if len(f) >= 7 and f[0].isdigit() and f[-1].startswith("2**") and cur is not None:
                cur[f[1]] = (1 << int(f[-1][3:]), int(f[0]))
        _aligns[file] = table
    return _aligns[file].get(member, {})


def align_of(name, path):
    """The input section's alignment from its object (or archive member)."""
    h = _headers(path).get(name)
    return h[0] if h else None


def natural(map_text, secs):
    """SECS (a map's .text input sections) in the order the link script gives
    them without hot.ld: every input file's .text, then every file's .text.*
    in section-header order (`*(.text) *(.text.*)`), then keep.text.*, then
    the rest (crti's .init and .fini, which the script puts last: modelled
    among the .text.* they moved every later section 32 bytes off the
    link); files in link order (the map's LOAD lines, an archive's members
    in the order they were pulled)."""
    pulled, order = {}, []
    m = re.search(r"^Archive member included.*?\n\n(.*?)\n\n", map_text, re.S | re.M)
    for line in (m[1].splitlines() if m else []):
        a = re.match(r"^(\S+\.a)\(([^)]+)\)", line)
        if a:
            pulled.setdefault(os.path.basename(a[1]), []).append(a[0])
    for line in map_text.splitlines():
        l = re.match(r"^LOAD (\S+)$", line)
        if l:
            p = l[1]
            order += pulled.get(os.path.basename(p), []) if p.endswith(".a") else [p]
    rank = {}
    for p in order:
        rank.setdefault(p, len(rank))
        rank.setdefault(os.path.basename(p), rank[p])

    def file_rank(path):
        a = re.match(r"^(.*\.a)\(([^)]+)\)$", path)
        key = "%s(%s)" % (os.path.basename(a[1]), a[2]) if a else path
        for k in (path, key, os.path.basename(path)):
            if k in rank:
                return rank[k]
        return len(rank)

    def key(s):
        h = _headers(s[3]).get(s[0])
        group = 0 if s[0] == ".text" else 1 if s[0].startswith(".text.") else 2 if s[0].startswith("keep.text.") else 3
        return (group, file_rank(s[3]), h[1] if h else 1 << 30)
    return sorted(secs, key=key)


def entry_of(name, path):
    """hot.ld's entry for input section NAME of the object at PATH."""
    m = re.match(r".*/([^/]+\.a)\(([^)]+)\)$", path)
    if m:
        return "*%s:%s(%s)" % (m[1], m[2], name)
    m = re.match(r".*/(?:cart|n64)/((?:engine|plat|game|tools)/.*\.o)$", path)
    if m:
        return "*%s(%s)" % (m[1], name)
    return "*%s(%s)" % (path.rsplit("/", 1)[-1], name)


def prep2(hotf, out, maps, traces):
    """place.c's inputs: the .text sections of several builds (the first is
    the one the window is for; the others may lack some of its sections) on
    one index by hot.ld entry, the hot.ld's prefix and window as indices, and
    the traces as (index, offset) records; a trace is BUILD:FILE or
    BUILD*WEIGHT:FILE (BUILD the 0-based position of its build's map; each
    of its frames' misses count WEIGHT times) of I-lines or of B64_XTRACE
    (data records are skipped)."""
    hot_entries, window = hc.hot_entries(open(hotf).read())
    uid, names = {}, []
    builds = []
    for k, mapf in enumerate(maps):
        map_text = open(mapf).read()
        base, secs = hc.text_sections(map_text)
        secs = natural(map_text, secs)   # the rest's order once out of the window
        rows = []
        for s in secs:
            e = entry_of(s[0], s[3])
            if e not in uid:
                uid[e] = len(names)
                names.append(e)
            align = align_of(s[0], s[3])
            if not align:
                a, align = s[1], 1
                while align < 32 and a % (align * 2) == 0:
                    align *= 2
            rows.append((uid[e], s[2], align, s))
        builds.append((base, rows))
    present = [set(r[0] for r in rows) for _, rows in builds]
    lists = {"prefix": [], "window": []}
    seen = set()
    for i, e in enumerate(hot_entries):
        for _, rows in builds:
            for u, _, _, s in rows:
                if u not in seen and hc.matches(e, s):
                    seen.add(u)
                    lists["prefix" if i < window else "window"].append(u)
    # The model must place every section where the traced link has it (place.c's
    # place(): prefix, window, then the rest in natural order): a section off the
    # link puts its traced lines on other cache sets than the frames ran them on.
    ordered = set(lists["prefix"]) | set(lists["window"])
    for k, (base, rows) in enumerate(builds):
        by_uid = {r[0]: r for r in rows}
        at, off = base & 0xffffffff, []
        for u in lists["prefix"] + lists["window"] + [r[0] for r in rows if r[0] not in ordered]:
            if u not in by_uid:
                continue
            _, size, align, s = by_uid[u]
            at = (at + align - 1) & ~(align - 1)
            if at != s[1] & 0xffffffff:
                off.append("%s at %x, linked at %x" % (names[u], at, s[1] & 0xffffffff))
            at += size
        if off:
            raise SystemExit("layout: the model places %d of %d sections of %s off its link, first %s" %
                             (len(off), len(rows), maps[k], off[0]))
    hits = [0] * len(names)
    nrec = 0
    with open(os.path.join(out, "trace.bin"), "wb") as f:
        for t in traces:
            k, path = t.split(":", 1)
            k, _, w = k.partition("*")
            k, w = int(k), int(w or 1)
            rows = sorted(builds[k][1], key=lambda r: r[3][1])
            starts = [r[3][1] for r in rows]
            data = open(path, "rb").read()
            out_recs = bytearray()
            for (a,) in struct.iter_unpack("<I", data[:len(data) // 4 * 4]):
                if a == 0xffffffff:
                    out_recs += struct.pack("<II", 0xffffffff, k | w << 8)
                    continue
                if a & 31:
                    continue  # a data record of B64_XTRACE
                j = bisect.bisect_right(starts, a) - 1
                if j < 0 or a >= rows[j][3][1] + rows[j][1] + 32:
                    continue
                hits[rows[j][0]] += 1
                out_recs += struct.pack("<II", rows[j][0], a - rows[j][3][1])
                nrec += 1
            f.write(out_recs)
    with open(os.path.join(out, "entries.txt"), "w") as f:
        for u, e in enumerate(names):
            f.write("%d %d %s %s\n" % (u, hits[u], "".join("1" if u in p else "0" for p in present), e))
    for k, (base, rows) in enumerate(builds):
        with open(os.path.join(out, "build%d.txt" % k), "w") as f:
            f.write("%x %d\n" % (base, len(rows)))
            for u, size, align, _ in rows:
                f.write("%d %d %d\n" % (u, size, align))
    with open(os.path.join(out, "lists.txt"), "w") as f:
        for n in ("prefix", "window"):
            f.write("%s %d %s\n" % (n, len(lists[n]), " ".join(map(str, lists[n]))))
    print("entries", len(names), "builds", len(builds), "prefix", len(lists["prefix"]), "window", len(lists["window"]),
          "records", nrec, "hot entries", sum(1 for h in hits if h))


def emit2(out, order, hotf):
    names = {}
    for line in open(os.path.join(out, "entries.txt")):
        f = line.split()
        names[int(f[0])] = f[3]
    emit_names([names[int(x)] for x in open(order).read().split()], hotf)


def emit_names(entries, hotf):
    text = open(hotf).read()
    m = re.search(r"(/\* @window[^\n]*\*/\n)(.*?)(\n\}\n)", text, re.S)
    if not m:
        raise SystemExit("layout: %s has no @window comment line in its .text block" % hotf)
    body = "".join("  %s\n" % e for e in entries).rstrip("\n")
    open(hotf, "w").write(text[:m.start(2)] + body + text[m.end(2):])
    print("window entries", len(entries))


def blocks(mapf, which):
    text = open(mapf).read()

    def out(name):
        m = re.search(r"^%s\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)" % re.escape(name), text, re.M)
        if not m:
            raise SystemExit("layout: %s has no %s output section" % (mapf, name))
        return int(m[1], 16), int(m[2], 16)
    sd, _ = out(".sdata")
    bss, _ = out(".bss")

    def pad(name, at):
        # the pad: the first *fill* right after the output section header, at its start
        m = re.search(r"^%s\s+0x[0-9a-f]+\s+0x[0-9a-f]+\n(?:.*\n)*? \*fill\*\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)" % re.escape(name),
                      text, re.M)
        return int(m[2], 16) if m and int(m[1], 16) == at else 0
    fill = pad(".sdata", sd)
    first = sd + fill
    if which == "pads":
        print("%d %d" % (fill, pad(".bss", bss)))
        return
    print("%x %x" % ((sd if which == "game" else first) & 0x1fffffff, bss - first))


def objects(mapf, elf, hotf, extra):
    wanted = list(extra)
    for output, body in hc.hot_blocks(open(hotf).read()):
        if output == ".bss":
            for pattern, name, _ in hc.block_entries(body)[0]:
                if pattern.startswith("*") and name.startswith(".bss."):
                    wanted.append("%s:%s" % (pattern[1:], name[5:]))
    wanted = list(dict.fromkeys(wanted))  # an extra object may already be in hot.ld's block
    _, bss = hc.output_section(open(mapf).read(), ".bss")
    nm = subprocess.run([NM, "-S", elf], capture_output=True, text=True, check=True).stdout
    want = {}
    for w in wanted:
        obj, sym = w.rsplit(":", 1)
        # OBJ is a path suffix (engine/res/map.o) or ARCHIVE:MEMBER (libdragon.a:rspq.o)
        want.setdefault(sym, []).append("/%s(%s)" % tuple(obj.split(":")) if ":" in obj else "/" + obj)
    found = {}
    for line in nm.splitlines():  # nm's order: by symbol name
        f = line.split()
        if len(f) < 4 or f[3] not in want or f[2] not in "bB":
            continue
        a, size = int(f[0], 16) & 0xffffffff, int(f[1], 16)
        sec = next((s for s in bss if s[0] == ".bss." + f[3] and s[1] & 0xffffffff == a), None)
        if not sec or not any(sec[3].endswith(o) for o in want[f[3]]):
            continue
        e = entry_of(sec[0], sec[3])
        found[e] = 1
        print("%s %08x %x" % (e, a & 0x1fffffff, size))
    if len(found) != len(wanted):
        raise SystemExit("layout: hot .bss objects not found in %s: %d of %d (%s)" % (elf, len(found), len(wanted), " ".join(wanted)))


def pad(s, op="="):
    k = (0x2000 - s) % 0x2000 or 0x2000
    return "  . %s ALIGN(ABSOLUTE(.) + %#x, 0x2000) - %#x - ABSOLUTE(.);" % (op, k, k)


def rest(mapf, objs):
    moved = []
    for line in open(objs):
        f = line.split()
        if len(f) >= 3 and f[0] not in ("sdata", "rest"):
            moved.append((int(f[1], 16), int(f[2], 16)))
    _, bss = hc.output_section(open(mapf).read(), ".bss")
    for name, addr, size, path in bss:
        a = addr & 0x1fffffff
        if any(m < a + size and a < m + z for m, z in moved):
            continue
        align = 1
        while align < 16 and a % (align * 2) == 0:
            align *= 2
        print("rest %08x %x %d" % (a, size, align))


def demit(dsplit_out, hotf):
    lines = open(dsplit_out).read().split("\n")
    s1 = int(re.search(r"sdata_set (0x[0-9a-f]+)", lines[0])[1], 16)
    s2 = int(re.search(r"bss_set (0x[0-9a-f]+)", lines[0])[1], 16)
    names = [l.strip() for l in lines[1:] if l.strip()]
    hot = open(hotf).read()
    m = re.search(r"\.sdata : \{\n(.*?)\n\}", hot, re.S)
    hot = hot[:m.start(1)] + pad(s1) + hot[m.end(1):]
    body = [pad(s2)]
    for i, n in enumerate(names):
        if i:
            body.append("  . = ALIGN(16);")
        body.append("  " + n)
    m = re.search(r"\.bss : \{\n(.*?)\n\}", hot, re.S)
    hot = hot[:m.start(1)] + "\n".join(body) + hot[m.end(1):]
    open(hotf, "w").write(hot)
    print(".sdata set %#x, .bss set %#x, %d objects" % (s1, s2, len(names)))


def dtrace(xtrace, out):
    data = open(xtrace, "rb").read()
    recs = []
    last = None
    for (r,) in struct.iter_unpack("<I", data[:len(data) // 4 * 4]):
        if r == 0xffffffff:
            recs.append(r)
            last = None
        elif r & 2:
            line = r & ~3
            if last is not None and recs[last] & ~1 == line:
                recs[last] |= r & 1
            else:
                last = len(recs)
                recs.append(line | (r & 1))
    open(out, "wb").write(struct.pack("<%dI" % len(recs), *recs))
    print("%s: %d records, %d frames" % (out, len(recs), recs.count(0xffffffff)))


def lists(packs):
    """1 (and the packs named) when a pack holds no static lists section."""
    bad = []
    for path in packs:
        with open(path, "rb") as f:
            head = f.read(restab.HEADER)
            if len(head) < restab.HEADER:
                raise SystemExit(f"layout: {path}: not a pack")
            size = struct.unpack_from(">I", head, 12)[0]
            table = head + f.read(size - len(head))
        _, rows = restab.parse(table)
        if not any(r[0] in LISTS for r in rows):
            bad.append(path)
    for path in bad:
        print(f"layout: {path} has no static lists (cook it with --lists): its frames would draw every static "
              "sector today's way and train the window on code the cart's maps do not run", file=sys.stderr)
    return 1 if bad else 0


def main(argv):
    cmd = argv[1] if len(argv) > 1 else ""
    if cmd == "prep2" and "--" in argv[4:]:
        k = argv.index("--")
        prep2(argv[2], argv[3], argv[4:k], argv[k + 1:])
    elif cmd == "emit2" and len(argv) == 5:
        emit2(argv[2], argv[3], argv[4])
    elif cmd == "blocks" and len(argv) == 4 and argv[3] in ("game", "test", "pads"):
        blocks(argv[2], argv[3])
    elif cmd == "objects" and len(argv) >= 5:
        objects(argv[2], argv[3], argv[4], argv[5:])
    elif cmd == "demit" and len(argv) == 4:
        demit(argv[2], argv[3])
    elif cmd == "rest" and len(argv) == 4:
        rest(argv[2], argv[3])
    elif cmd == "dtrace" and len(argv) == 4:
        dtrace(argv[2], argv[3])
    elif cmd == "lists" and len(argv) >= 3:
        sys.exit(lists(argv[2:]))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
