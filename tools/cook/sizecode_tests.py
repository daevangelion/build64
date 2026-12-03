# SPDX-License-Identifier: MIT
"""The tile directory's size codes, cook against engine (`make
tilesize-unit`): every cooked size the cook can store for a source size
(n64_tiles.size_code: the source size, a power of two, the source size
halved one to seven times) must decode in the engine (engine/res/
tilesize.h through engine/res/test/tilesize-test.c) to that size. Controls:
one case with a wrong cooked size must fail at its line; a code past the
16-bit sizes must decode to 0 (no tile).

    python3 tools/cook/sizecode_tests.py --decoder BUILD/res-test/tilesize-test
"""
import argparse
import os
import pathlib
import subprocess
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from tools.cook import n64_tiles  # noqa: E402

MAX_SOURCE = 1024             # past any tile of the game data; sizes are 16 bits


def cases():
    out = []
    for source in range(1, MAX_SOURCE + 1):
        cooked = {source} | {1 << k for k in range(11)}
        size = source
        for _ in range(7):
            size = max(1, (size + 1) // 2)
            cooked.add(size)
        out += [(n64_tiles.size_code(c, source), source, c) for c in sorted(cooked)]
    return out


def run(decoder, rows, directory):
    path = pathlib.Path(directory) / "cases.txt"
    path.write_text("".join(f"{code} {source} {cooked}\n" for code, source, cooked in rows))
    result = subprocess.run([decoder, str(path)], capture_output=True, text=True)
    return result.returncode, result.stdout.strip()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--decoder", required=True)
    ns = ap.parse_args(argv)
    rows = cases()
    kinds = {"source size": sum(code == 0 for code, _, _ in rows),
             "power of two": sum(0 < code < 0x80 for code, _, _ in rows),
             "halved": sum(code >= 0x80 for code, _, _ in rows)}
    failures = []
    with tempfile.TemporaryDirectory(prefix="sizecode-", dir=os.environ.get("TMPDIR")) as directory:
        code, text = run(ns.decoder, rows, directory)
        if code != 0 or f"{len(rows)} codes" not in text:
            failures.append(f"cook codes: exit {code}: {text}")
        at = next(i for i, row in enumerate(rows) if row[0] >= 0x80 and row[1] == 47)
        wrong = list(rows)
        wrong[at] = (rows[at][0], rows[at][1], rows[at][2] + 1)
        code, text = run(ns.decoder, wrong, directory)
        if code != 1 or f"FAIL line {at + 1}:" not in text:
            failures.append(f"control (one wrong cooked size at line {at + 1}): exit {code}: {text}")
        code, text = run(ns.decoder, [(17, 64, 0), (0x7f, 64, 0)], directory)
        if code != 0:
            failures.append(f"control (codes past 16 bits decode to 0): exit {code}: {text}")
    for failure in failures:
        print(f"sizecode_tests: FAIL {failure}")
    if not failures:
        print(f"sizecode_tests: OK {len(rows)} codes of source sizes 1..{MAX_SOURCE} "
              f"({kinds['source size']} source size, {kinds['power of two']} power of two, {kinds['halved']} halved); "
              "2 controls")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
