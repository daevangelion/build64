#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Derived from Shadow Warrior src at befcdd0 (the port's code units, swunit.h); see game/sw/LICENSE.
"""make sw-units: the code units' guard (test/guard.c) on every map.

Usage: units.py --host SW_HOST --data DIR --fixtures DIR --elf CART_ELF [--jobs N] [--ticks N]

1. Every map of the three editions (28 SW, 16 TD, 32 WT) starts and runs
   --ticks ticks (3,000) with the guard on; its closure (the units of its
   eng_code_units) in frames of the linked cart ELF's unit pages, and the
   engine's map-start and pause rules (docs/design/codefit.md 3): the
   closure keeps ENG_CODE_FRAMES_FREE (8) of the 32 frames free; the map
   start's peak is the closure plus gspawn; the pause loads front and save
   beside the closure and bake, and a save or load (front unloaded) save
   and gsave (a match: split, and the larger of front and save; no saves).
   A map whose run stops, or whose need does not fit, fails.
2. The oracle's four sets (sw-trace) with the guard on.
3. Negative controls: the swbullet set with ai_ninja dropped from its
   closure, and $bullet with each transient unit dropped, must stop
   (exit 4) naming the unit.
"""
import argparse
import concurrent.futures
import os
import re
import statistics
import struct
import subprocess
import sys

FRAMES, KEEP_FREE, PAGE = 32, 8, 4096
SW_MAPS = ['$bullet', '$dozer', '$shrine', '$woods', '$whirl', '$tank', '$boat', '$garden', '$outpost', '$hidtemp',
           '$plax1', '$bath', '$airport', '$refiner', '$newmine', '$subbase', '$rock', '$yamato', '$seabase',
           '$volcano', '$shore', '$auto', 'tank', '$dmwoods', '$dmshrin', '$rush', 'shotgun', '$dmdrop']
WT_EXTRA = ['WDCTF', 'WDDM01', 'WDDM02', 'WDDM03']


def unit_pages(elf):
    data = open(elf, 'rb').read()
    h = struct.unpack_from('>16sHHIIIIIHHHHHH', data)
    sh = [struct.unpack_from('>10I', data, h[6] + i * 40) for i in range(h[12])]
    names = data[sh[h[13]][4]:sh[h[13]][4] + sh[h[13]][5]]
    out = {}
    for s in sh:
        name = names[s[0]:names.index(b'\0', s[0])].decode()
        if name.startswith('.tlbcode.'):
            out[name[9:]] = s[5] // PAGE
    return out


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True)
    return p.returncode, p.stdout, p.stderr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--host', required=True)
    ap.add_argument('--data', required=True)
    ap.add_argument('--fixtures', required=True)
    ap.add_argument('--elf', required=True)
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--ticks', type=int, default=3000)
    a = ap.parse_args()
    pages = unit_pages(a.elf)
    for u in ('front', 'save', 'split', 'gstart', 'gspawn', 'gsave'):
        if u not in pages:
            raise SystemExit(f'sw-units: no unit {u} in {a.elf}')
    base = [a.host, '--data', a.data]
    maps = [('SW', m, []) for m in SW_MAPS]
    maps += [('TD', f[:-4], ['--loose', os.path.join(a.data, 'dragon')])
             for f in sorted(os.listdir(os.path.join(a.data, 'dragon'))) if f.upper().endswith('.MAP')]
    maps += [('WT', m, ['--grp', 'WT.GRP']) for m in SW_MAPS + WT_EXTRA]
    fail = 0
    rows = []
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        jobs = [(g, m, pool.submit(run, base + x + ['--map', m, '--ticks', str(a.ticks), '--every', '0']))
                for g, m, x in maps]
        for g, m, job in jobs:
            code, out, err = job.result()
            closure = [l.split()[2:] for l in out.splitlines() if l.startswith('sw-units: closure')]
            done = re.search(r'sw-host: (\d+) ticks', out)
            if code or not closure or not done:
                print(f'sw-units: {g} {m}: FAIL (exit {code}) {err.strip()[-200:]}')
                fail = 1
                continue
            units = closure[-1]
            match = 'mp' in units
            game = sum(pages[u] for u in units)
            held = game + pages.get('bake', 0) + (pages['split'] if match else 0)
            pause = (max(pages['front'], pages['save']) if match else
                     max(pages['front'] + pages['save'], pages['save'] + pages['gsave']))
            peak = game + pages['gspawn']
            ok = game <= FRAMES - KEEP_FREE and peak <= FRAMES and held + pause <= FRAMES
            fail |= not ok
            rows.append((g, m, game, held, peak, pause, units))
            print(f'sw-units: {g} {m:9s} closure={game:2d} held={held:2d} start_peak={peak:2d} pause={held + pause:2d} '
                  f'of {FRAMES} {"ok" if ok else "FAIL"}: {" ".join(units)}')
    if rows:
        sp = [r for r in rows if 'mp' not in r[6]]
        worst = max(rows, key=lambda r: r[2])
        print(f'sw-units: {len(rows)} maps; closure frames worst {worst[2]} ({worst[0]} {worst[1]}), '
              f'median {statistics.median(r[2] for r in rows)}, single player worst '
              f'{max((r[2] for r in sp), default=0)}; start peak worst {max(r[4] for r in rows)}; '
              f'pause worst {max(r[3] + r[5] for r in rows)} of {FRAMES}')
    sets = [['--map', '$bullet', 'swbullet'], ['--loose', os.path.join(a.data, 'dragon'), '--map', '$whirl', 'tdwhirl'],
            ['--grp', 'WT.GRP', '--map', '$whirl', 'wtwhirl']]
    fx = a.fixtures

    def trace_set(name):
        return ['--input', f'{fx}/input/{name}-walk-p0.txt', '--hashes', f'{fx}/trace/{name}/walk.hashes',
                '--trace', f'{fx}/trace/{name}/walk.trace']
    runs = [x[:-1] + trace_set(x[-1]) for x in sets]
    runs.append(['--map', 'tank', '--input', f'{fx}/input/dmtank-duel-p0.txt', '--input', f'{fx}/input/dmtank-duel-p1.txt',
                 '--hashes', f'{fx}/trace/dmtank/duel.hashes', '--trace', f'{fx}/trace/dmtank/duel.trace'])
    for r in runs:
        code, out, err = run(base + r)
        last = [l for l in out.splitlines() if l.startswith('sw-replay:')][-1:]
        print(f'sw-units: trace {r[r.index("--map") + 1]}: {last[0] if last else ""} (exit {code})')
        fail |= code != 0
    controls = [(['--drop', 'ai_ninja'] + runs[0], 'ai_ninja')]
    controls += [(['--drop', u, '--map', '$bullet', '--ticks', '10'], u) for u in ('gstart', 'gspawn')]
    for cmd, unit in controls:
        code, out, err = run(base + cmd)
        ok = code == 4 and f'code unit {unit} not loaded' in err
        print(f'sw-units: negative control, {unit} dropped: {"PASS" if ok else "FAIL"} (exit {code}) {err.strip()[-120:]}')
        fail |= not ok
    print('sw-units: ' + ('FAIL' if fail else 'PASS'))
    return fail


if __name__ == '__main__':
    sys.exit(main())
