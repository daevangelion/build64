#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Write the M1 posed-camera scenes from the oracle's pose records.

    m1-routes.py [--fixtures DIR] [--hold TICKS] [--out test/scenes]

One scene per captured map (fixtures/pic/<map>/poses.txt, layout in
docs/specs/oracle-fixtures.md section 6): every pose is held for --hold
ticks and its picture is taken on the last one, so the tile cache has to
bring each view in from the cart within the read budget while the frame
counts are recorded.
"""
import argparse
import os
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))


def poses(path):
    rows, columns = [], None
    for line in path.read_text(encoding="ascii").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        words = line.split(" ")
        if columns is None:
            columns = words
            continue
        row = dict(zip(columns, words))
        if row["width"] == "320":
            rows.append(row)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fixtures", type=pathlib.Path, default=B64_WORK / "fixtures")
    ap.add_argument("--hold", type=int, default=40)
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "test/scenes")
    ns = ap.parse_args()
    for directory in sorted((ns.fixtures / "pic").iterdir()):
        rows = poses(directory / "poses.txt")
        name = directory.name
        lines = [
            "# SPDX-License-Identifier: MIT",
            f"# M1 gate: the oracle's posed cameras on {name} (test/run/m1-routes.py from the",
            "# pose records of docs/specs/oracle-fixtures.md section 6). Each pose is held",
            f"# {ns.hold} ticks; its picture is taken on the last.",
            f"scene m1-{name}", "start boot", f"map {name}", f"ticks {ns.hold * len(rows)}", "seed 1",
            "observe pools", "observe m1-poses", "observe m1-frame",
        ]
        for index, row in enumerate(rows):
            pose = row["file"].rsplit("-", 1)[0]
            lines.append(f"at {index * ns.hold} pose {row['x']} {row['y']} {row['z']} {row['ang_q16']} "
                         f"{row['horiz_q16']} {row['sect']} shot {pose}")
        (ns.out / f"m1-{name}.route").write_text("\n".join(lines) + "\n", encoding="ascii")
        print(f"m1-{name}.route: {len(rows)} poses, {ns.hold * len(rows)} ticks")


if __name__ == "__main__":
    main()
