#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Index + tracked-working-byte policy check (docs/PROVENANCE.md section 7,
step 4). Ported from MIT tr64 fee7054; licence and name rules are build64's."""
import argparse
import os
import pathlib
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
# Files that must name what is forbidden, or that carry upstream copyright.
NAME_EXEMPT = ("docs/PROVENANCE.md", "AGENTS.md", "NOTICE.md", "README.md", "docs/provenance-incidents.md")
NAME_EXEMPT_DIRS = ("tools/wall/", "tools/provcheck/", "game/", "test/oracle/")
BINARY = {
    ".bin", ".iso", ".img", ".exe", ".dll", ".elf", ".o", ".a", ".z64", ".v64", ".n64", ".rom",
    ".rff", ".art", ".map", ".dat", ".seq", ".qav", ".raw", ".sfx", ".kvx", ".mid", ".dem", ".pal",
    ".plu", ".grp", ".smk", ".ogv", ".kpf", ".pack", ".ftb", ".wav", ".ogg", ".mp3", ".mp4",
    ".png", ".ppm", ".jpg", ".jpeg", ".pcx", ".rbc", ".trace",
}
SOURCE = {".c", ".h", ".def", ".s", ".ld", ".py", ".sh", ".mk"}
CPP = {".cpp", ".cc", ".cxx", ".hpp", ".hh"}
# Engines and ports the engine side must not be derived from (section 3).
FORBIDDEN = (
    "eduke32", "rednukem", "pcexhumed", "voidsw", "notblood", "jfbuild", "jfduke3d", "jfsw",
    "buildgdx", "bloodgdx", "polymost", "transfusion", "zblood", "bloodcm", "kenbuild",
)
NAMES = [re.compile(r"(?<!\w)" + re.escape(s) + r"(?!\w)", re.I) for s in FORBIDDEN]
# Local machine details that must not reach the published tree: home paths,
# plus host and mount names listed one per line in $B64_WORK/provcheck-local.txt
# (kept out of the repository so the names themselves are not published).
LOCAL_EXEMPT = ("docs/provenance-incidents.md", "tools/provcheck/")


def local_patterns():
    pats = [re.compile(r"/home/[a-z_][a-z0-9_-]*/")]
    work = os.environ.get("B64_WORK") or os.path.join(os.path.expanduser("~"), "work", "build64")
    listing = pathlib.Path(work) / "provcheck-local.txt"
    if listing.is_file():
        for word in listing.read_text().split():
            pats.append(re.compile(r"(?<![\w.-])" + re.escape(word) + r"(?![\w-])", re.I))
    return pats


LOCAL = local_patterns()


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args], stderr=subprocess.STDOUT)


def check(path, content):
    p = pathlib.PurePosixPath(path)
    errors = []
    ext = p.suffix.casefold()
    parts = {s.casefold() for s in p.parts}
    if ext in BINARY or parts & {"data", "content", "fixtures", "screenshots", "traces"}:
        errors.append("artifact path/type")
    if ext in CPP:
        errors.append("C++ source (the project is C99)")
    if len(content) > 256 * 1024:
        errors.append("size exceeds 256 KiB")
    if content.startswith((b"MZ", b"\x7fELF", b"RFF\x1a", b"BUILDART", b"OggS", b"RIFF")):
        errors.append("executable/game-data signature")
    try:
        text = content.decode("utf-8")
    except UnicodeDecodeError:
        errors.append("non-UTF-8 binary")
        text = ""
    if b"\0" in content:
        errors.append("binary NUL")
    lines = text.splitlines()
    first = int(bool(lines and lines[0].startswith("#!")))
    source = ext in SOURCE or p.name.casefold() == "makefile" or bool(first)
    spdx = re.search(r"SPDX-License-Identifier:\s*([A-Za-z0-9.-]+)", lines[first] if len(lines) > first else "")
    game = path.startswith("game/")
    expected = "GPL-2.0-only" if game else "MIT"
    if source and (not spdx or spdx[1] != expected):
        errors.append("missing/wrong SPDX")
    if source and game:
        notice = lines[first + 1] if len(lines) > first + 1 else ""
        rev = re.search(r"\b[0-9a-f]{7,40}\b", notice)
        if path.startswith("game/sw/"):
            # derived from the source release at a revision, or written from one of the repository's specs
            derived = "Derived from Shadow Warrior" in notice and bool(rev)
            written = bool(re.search(r"Written from docs/specs/[\w.-]+\.md \d+(\.\d+)*;", notice))
            if "game/sw/LICENSE" not in notice or not (derived or written):
                errors.append("missing Shadow Warrior source/revision notice")
        elif path.startswith("game/duke/"):
            derived = "Derived from Duke Nukem 3D" in notice and bool(rev)
            written = bool(re.search(r"Written from docs/specs/[\w.-]+\.md \d+(\.\d+)*;", notice))
            if "game/duke/LICENSE" not in notice or not (derived or written):
                errors.append("missing Duke Nukem 3D source/revision notice")
        elif "Derived from NBlood" not in notice or "game/blood/LICENSE" not in notice or not re.search(r"\b[0-9a-f]{8,40}\b", notice):
            errors.append("missing NBlood source/revision notice")
    exempt = path in NAME_EXEMPT or path.startswith(NAME_EXEMPT_DIRS)
    if not exempt and any(name.search(path + "\n" + text) for name in NAMES):
        errors.append("forbidden project name")
    if not path.startswith(LOCAL_EXEMPT) and path not in LOCAL_EXEMPT and any(pat.search(text) for pat in LOCAL):
        errors.append("local machine path or host name")
    return errors


def scan(root, quiet=False):
    failures = []
    records = git(root, "ls-files", "--stage", "-z").split(b"\0")
    for record in filter(None, records):
        prefix, raw = record.split(b"\t", 1)
        mode, oid, stage = prefix.decode().split()
        path = raw.decode()
        if mode not in {"100644", "100755"} or stage != "0":
            failures.append((path, "index", "nonregular/unmerged index"))
            continue
        versions = [("index", git(root, "cat-file", "blob", oid))]
        work = root / path
        if work.is_symlink():
            failures.append((path, "worktree", "nonregular worktree"))
        elif work.is_file() and work.read_bytes() != versions[0][1]:
            versions.append(("worktree", work.read_bytes()))
        for version, content in versions:
            failures.extend((path, version, reason) for reason in check(path, content))
    if not quiet:
        for path, version, reason in failures:
            print(f"provcheck: {path} ({version}): {reason}")
        print(f"provcheck: {'FAIL' if failures else 'PASS'} ({len(records)-1} tracked files, index + worktree, {len(failures)} violations)")
    return failures


def selftest():
    good = b"/* SPDX-License-Identifier: MIT */\nint planted;\n"
    gpl = good.replace(b"MIT", b"GPL-2.0-only")
    cases = [
        ("SPDX", "plant.c", b"int plant;\n", "missing/wrong SPDX"),
        ("extensionless script", "plant", b"#!/bin/sh\necho plant\n", "missing/wrong SPDX"),
        ("GPL outside game", "engine/plant.c", gpl, "missing/wrong SPDX"),
        ("MIT inside game", "game/blood/plant.c", good, "missing/wrong SPDX"),
        ("game notice", "game/blood/plant.h", gpl, "missing NBlood source/revision notice"),
        ("sw game notice", "game/sw/plant.h", gpl, "missing Shadow Warrior source/revision notice"),
        ("C++", "engine/plant.cpp", good, "C++ source (the project is C99)"),
        ("file type", "plant.ART", good, "artifact path/type"),
        ("path", "data/plant.c", good, "artifact path/type"),
        ("size", "plant.c", good + b" " * (256 * 1024), "size exceeds 256 KiB"),
        ("name", "plant.c", good + FORBIDDEN[0].encode(), "forbidden project name"),
        ("signature", "plant.c", b"\x7fELF" + good, "executable/game-data signature"),
        ("binary NUL", "plant.c", good + b"\0", "binary NUL"),
        ("binary bytes", "plant.c", good + b"\xff", "non-UTF-8 binary"),
        ("home path", "plant.md", good + b"see /home/someone/work\n", "local machine path or host name"),
    ]
    scratch = pathlib.Path(os.environ.get("TMPDIR") or tempfile.gettempdir())
    scratch.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="provcheck-", dir=scratch) as temp:
        root = pathlib.Path(temp)
        git(root, "init", "-q")
        for label, path, bad, reason in cases:
            if bad == good:
                bad += b"\n"
            target = root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(good)
            git(root, "add", "-f", "--", path)
            target.write_bytes(bad)
            if (path, "worktree", reason) not in scan(root, True):
                raise AssertionError(label + " working reason escaped")
            git(root, "add", "-f", "--", path)
            target.write_bytes(good)
            if (path, "index", reason) not in scan(root, True):
                raise AssertionError(label + " index reason escaped")
            git(root, "rm", "--cached", "-f", "-q", "--", path)
            target.unlink()
            print(f"provcheck selftest rejected {label}: {reason} (index + worktree)")
        ok = b"/* SPDX-License-Identifier: GPL-2.0-only */\n/* Derived from NBlood source/blood/src/actor.cpp at 497385d6; see game/blood/LICENSE. */\n"
        if check("game/blood/actor.c", ok):
            raise AssertionError("permitted game header rejected")
        ok_sw = b"/* SPDX-License-Identifier: GPL-2.0-only */\n/* Derived from Shadow Warrior src/actor.c at befcdd0; see game/sw/LICENSE. */\n"
        if check("game/sw/actor.c", ok_sw):
            raise AssertionError("permitted Shadow Warrior header rejected")
        if check("plant.c", good + b"/* prefix" + FORBIDDEN[0].encode() + b"suffix */"):
            raise AssertionError("project name matched inside a word")
    print(f"provcheck selftest PASS ({2*len(cases)} planted violations; permitted game header and word boundaries pass)")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--root", type=pathlib.Path, default=ROOT)
    ns = ap.parse_args()
    if ns.selftest:
        selftest()
        return 0
    return int(bool(scan(ns.root.resolve())))


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, AssertionError, subprocess.CalledProcessError) as error:
        raise SystemExit(f"provcheck: checker failure: {error}")
