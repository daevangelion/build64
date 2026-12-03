# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""Generate SDK selectors and a shared dispatch list from base + fragments.
Usage: units.py base.def output.json output.h [fragment.def ...].
Repeated unit names append selectors; input order and first occurrence win.
The base file's units are the engine's (B64_UNITS_ENGINE, listed first);
fragments add the game's and may not name an engine unit. libdragon's
tlbcode takes at most 32 units (B64_UNITS_MAX).
"""
import json
import pathlib
import re
import sys
MAX_UNITS = 32            # libdragon dde6197 tools/tlbcode.py and src/tlbcode.c MAX_UNITS
rows = {}
engine = 0
for index, source in enumerate([sys.argv[1], *sys.argv[4:]]):
    for number, line in enumerate(pathlib.Path(source).read_text().splitlines(), 1):
        words = line.split("#", 1)[0].split()
        if not words:
            continue
        name, *patterns = words
        if not patterns or not re.fullmatch(r"[a-z][a-z0-9_]*", name):
            raise SystemExit(f"{source}:{number}: invalid code-unit row")
        if index and name in list(rows)[:engine]:
            raise SystemExit(f"{source}:{number}: unit {name} is the engine's; a fragment adds game units only")
        selectors = rows.setdefault(name, [])
        selectors.extend(pattern for pattern in patterns if pattern not in selectors)
    if index == 0:
        engine = len(rows)
if len(rows) > MAX_UNITS:
    raise SystemExit(f"{len(rows)} code units; libdragon's tlbcode takes at most {MAX_UNITS} ({engine} are the engine's)")
for path, text in [(pathlib.Path(sys.argv[2]), json.dumps(rows, indent=2) + "\n"),
                   (pathlib.Path(sys.argv[3]), "/* generated */\n#define B64_UNITS(X) " + " ".join(f"X({n})" for n in rows) +
                    f"\n#define B64_UNITS_ENGINE {engine}u\n#define B64_UNITS_MAX {MAX_UNITS}u\n")]:
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)
