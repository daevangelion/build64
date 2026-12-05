# SPDX-License-Identifier: MIT
"""The code-frame fit proof (docs/design/codefit.md): every map of a cart
ROM's pack started by the engine's host build of the same ROM, in single
player and in a local match, and the online client's rows, against the
code pool's frames.

    python3 -m tools.cook.codefit --host B64HOST --rom ROM [--maps A,B] [--jobs N] [--report JSON] [--no-control]
    python3 -m tools.cook.codefit --host B64HOST --rom ROM --control MAP

A map start is the engine's own (b64-host --cart ROM, a `game blood play`
scene of 3 ticks): its `code: map NAME start used=U peak=P of N pause=K`
line is the frames the map keeps (U: the game's closure, its AI families
and in a match unit mp, beside the engine's units bake and split), the most
in use while it loaded and started (P: mapload, the closure, the game's
transient units; split and bake step aside), and the frames the front end
loads on top while the map is loaded (K: front and save in single player;
in a match the larger of front and save, the settings swap). The engine
itself refuses U + K > N at the map start, fatal, so a row fits when the
run ends without a fatal and U + K <= N and P <= N. Every local match
names the same closure (measured over coop, bloodbath and teams, 2-4
players, monsters 0-2: docs/design/codefit.md), so one match row (coop of
4, monsters on) stands for them.

The online client (docs/design/net-qw.md) starts every map thin, with no
AI families: its rows come from the unit pages alone (b64-host --units)
and do not depend on the map: the start net + front + mp + gstart (bake
steps aside), the join image's decode net + front + bake + mp + save, the
online menu net + bake + mp + front.

The negative control (after the proof, on the map with the largest need,
unless --no-control; --control MAP alone runs it on MAP): the map's single
player and match rows proved again with the host's pool holding planted
frames (b64-host --plant-frames F: F frames taken at boot), first the
rows' own slack (must fit), then one more (must fail).

Exit 0: every row fits; 1: a row fails (each printed `codefit: ... FAILS`);
2: bad input (no pack in the ROM, a host that does not run).
"""
import argparse
import concurrent.futures
import importlib.util
import json
import os
import pathlib
import re
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
ROM_PACK_OFFSET = 2 * 1024 * 1024   # engine/res/module.mk B64_PACK_OFFSET
ID_MAPS = 4                         # tools/cook/n64_pack.py: the map directory
MAP_ROW = struct.Struct(">12sHBB")
MODES = {"sp": None, "match": "coop 4 skill 2 monsters 1 weapons 0 items 0 respawn 0 ff 1 keys 0"}
START = re.compile(r"^code: map (\S+) start used=(\d+) peak=(\d+) of (\d+) pause=(\d+)", re.M)
FATAL = re.compile(r"^b64 fatal: .*$", re.M)
UNIT = re.compile(r"^code: unit (\S+) pages=(\d+)$", re.M)
POOL = re.compile(r"^code: pool frames=(\d+)$", re.M)


def map_names(rom):
    """The maps of the pack bound in ROM, in its directory's order."""
    spec = importlib.util.spec_from_file_location("restab", ROOT / "tools/restab/restab.py")
    restab = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(restab)
    with open(rom, "rb") as f:
        f.seek(ROM_PACK_OFFSET)
        head = f.read(32)
        if len(head) < 32 or head[:4] != b"B64F":
            raise ValueError(f"{rom}: no pack at ROM offset {ROM_PACK_OFFSET}")
        table_bytes = struct.unpack_from(">I", head, 12)[0]
        if table_bytes > 32 + 24 * 1024:
            raise ValueError(f"{rom}: file table of {table_bytes} bytes")
        f.seek(ROM_PACK_OFFSET)
        _, rows = restab.parse(f.read(table_bytes))
        row = next((r for r in rows if r[0] == ID_MAPS), None)
        if row is None:
            raise ValueError(f"{rom}: the pack has no map directory")
        f.seek(ROM_PACK_OFFSET + row[1])
        stored = f.read(row[4])
    data = restab.section(stored, (row[0], 0) + tuple(row[2:]))
    magic, _, count, _ = struct.unpack_from(">4sIII", data, 0)
    if magic != b"B64D" or 16 + count * MAP_ROW.size > len(data):
        raise ValueError(f"{rom}: bad map directory")
    return [MAP_ROW.unpack_from(data, 16 + k * MAP_ROW.size)[0].rstrip(b"\0").decode("ascii") for k in range(count)]


def unit_pages(host):
    """Every code unit's pages, as the host build has them (the cart ELF's),
    and the code pool's frames."""
    run = subprocess.run([str(host), "--units"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         errors="replace", timeout=60)
    pages = {m.group(1): int(m.group(2)) for m in UNIT.finditer(run.stdout)}
    pool = POOL.search(run.stdout)
    if run.returncode or not pages or not pool:
        raise ValueError(f"{host} --units: exit {run.returncode}: {run.stdout.strip()[-200:]}")
    return pages, int(pool.group(1))


def start_row(host, rom, name, mode, work, plant=0, env=None):
    """One map start on the host: the row (map, mode, used, peak, pause,
    frames, ok, line)."""
    work = pathlib.Path(work)
    route, rbc = work / f"{name}-{mode}-{plant}.route", work / f"{name}-{mode}-{plant}.rbc"
    match = MODES[mode]
    route.write_text("# SPDX-License-Identifier: MIT\n" f"scene codefit-{name}\nstart boot\nmap {name}\nticks 3\nseed 0\n"
                     "game blood play\n" + (f"match {match}\n" if match else "") + "observe pools\n")
    subprocess.run([sys.executable, str(ROOT / "tools/routec/routec.py"), str(route), "-o", str(rbc)], check=True,
                   stdout=subprocess.DEVNULL)
    argv = [str(host), "--cart", str(rom), "--route", str(rbc)] + (["--plant-frames", str(plant)] if plant else [])
    run = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace",
                         timeout=600, cwd=work, env=env)
    route.unlink()
    rbc.unlink()
    row = {"map": name, "mode": mode, "plant": plant}
    m = next((x for x in START.finditer(run.stdout) if x.group(1) == name), None)
    fatal = FATAL.search(run.stdout)
    if m:
        row.update(used=int(m.group(2)), peak=int(m.group(3)), frames=int(m.group(4)), pause=int(m.group(5)))
    row["ok"] = bool(m) and not fatal and run.returncode == 0 and row["used"] + row["pause"] <= row["frames"] \
        and row["peak"] <= row["frames"]
    row["line"] = fatal.group(0) if fatal else (m.group(0) if m else f"exit {run.returncode}, no map start line")
    return row


def online_rows(host):
    """The online client's rows (map-independent: a thin start names no AI
    family)."""
    pages, frames = unit_pages(host)
    p = pages.get
    rows = [("online start", p("net") + p("front") + p("mp") + max(p("gstart"), p("mapload"))),
            ("online join decode", p("net") + p("front") + p("bake") + p("mp") + p("save")),
            ("online menu", p("net") + p("bake") + p("mp") + p("front"))]
    return [{"map": "*", "mode": mode, "need": need, "frames": frames, "ok": need <= frames,
             "line": f"from unit pages {', '.join(f'{u} {p(u)}' for u in ('net', 'front', 'save', 'bake', 'mp', 'gstart', 'mapload'))}"}
            for mode, need in rows]


def show(row):
    if "need" in row:
        what = f"need={row['need']} of {row['frames']}"
    elif "used" in row:
        what = (f"used={row['used']} pause={row['pause']} need={row['used'] + row['pause']} peak={row['peak']} "
                f"of {row['frames']}" + (f" planted={row['plant']}" if row["plant"] else ""))
    else:
        what = row["line"]
    return f"codefit: {row['map']} {row['mode']} {what} {'ok' if row['ok'] else 'FAILS'}" + \
        ("" if row["ok"] or "need" in row else f" ({row['line']})")


def prove(host, rom, maps, jobs, work, env=None):
    """Every map's start in each mode, then the online rows."""
    jobs_list = [(m, mode) for m in maps for mode in MODES]
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        rows = list(ex.map(lambda j: start_row(host, rom, j[0], j[1], work, env=env), jobs_list))
    return rows + online_rows(host)


def control(host, rom, name, work):
    """The negative control on one map: planted frames up to its slack fit,
    one more fails."""
    out = []
    for mode in MODES:
        base = start_row(host, rom, name, mode, work)
        if not base["ok"]:
            raise ValueError(f"control: {name} {mode} does not fit unplanted: {base['line']}")
        slack = base["frames"] - max(base["used"] + base["pause"], base["peak"])
        at = start_row(host, rom, name, mode, work, slack) if slack else base
        over = start_row(host, rom, name, mode, work, slack + 1)
        out += [at, over]
        print(show(at))
        print(show(over))
        if not at["ok"] or over["ok"]:
            print(f"codefit: control {name} {mode}: FAIL (planted {slack} {'fits' if at['ok'] else 'fails'}, "
                  f"planted {slack + 1} {'fits' if over['ok'] else 'fails'})")
            return 1, out
    print(f"codefit: control {name}: PASS (each mode fits with its slack planted and fails with one frame more)")
    return 0, out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", required=True, type=pathlib.Path, help="b64-host of the ROM's build")
    ap.add_argument("--rom", required=True, type=pathlib.Path)
    ap.add_argument("--maps", help="comma-separated subset (default: every map of the ROM's pack)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--report", type=pathlib.Path)
    ap.add_argument("--control", metavar="MAP", help="the negative control on MAP instead of the proof")
    ap.add_argument("--no-control", action="store_true", help="the proof without its negative control")
    ns = ap.parse_args(argv)
    try:
        maps = map_names(ns.rom)
        if ns.maps:
            want = ns.maps.split(",")
            missing = [m for m in want if m not in maps]
            if missing:
                raise ValueError(f"not in the ROM's pack: {', '.join(missing)}")
            maps = want
        work = tempfile.mkdtemp(prefix="codefit-", dir=os.environ.get("TMPDIR"))
        try:
            if ns.control:
                code, rows = control(ns.host, ns.rom, ns.control, work)
            else:
                rows = prove(ns.host, ns.rom, maps, max(1, ns.jobs), work)
                for row in rows:
                    print(show(row))
                failed = [r for r in rows if not r["ok"]]
                starts = [r for r in rows if "used" in r]
                worst = max(starts, key=lambda r: (r["used"] + r["pause"], r["peak"]), default=None)
                print(f"codefit: {len(maps)} maps, {len(rows)} rows, worst need "
                      f"{worst['used'] + worst['pause'] if worst else 0} ({worst['map'] if worst else '-'}): "
                      + ("PASS" if not failed else f"FAIL ({len(failed)} rows)"))
                code = 1 if failed else 0
                if not failed and not ns.no_control and worst:
                    code, more = control(ns.host, ns.rom, worst["map"], work)
                    rows += more
        finally:
            subprocess.run(["rm", "-rf", work])
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"codefit: {error}", file=sys.stderr)
        return 2
    if ns.report:
        ns.report.write_text(json.dumps(rows, indent=1))
    return code


if __name__ == "__main__":
    sys.exit(main())
