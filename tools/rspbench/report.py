#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Gate 1 of the static/dynamic split (architecture D25): the numbers of a
plat/n64/rspbench.c run (its `rspbench:` log lines) against StaticSplit's
model. RSP clock cycles (62.5 MHz) as the bench's overlay counted them.

    tools/rspbench/report.py LOG [--cpu-left MS] [--existing MS]

--cpu-left: the CPU time the baked path would leave (StaticSplit: cp03 t1
19.2 ms, cp05 @1270 19.4); --existing: the existing RSP work added to the
baked path (StaticSplit's model: 3.1 and 4.3 ms). Derived costs:
  vertex      from the vertices-only lists of 32 and of 8 vertices a chunk
              (per chunk and per vertex);
  drawn, culled, rejected, clipped (writing the clip list): the list's
              cycles less its vertex pass, per triangle;
  clip        rsp_bakeclip.S's cycles per clipped triangle, plus the
              pieces' projection by rsp_gpu.S (its check command: per
              polygon and per vertex from the quads and 16-gons runs) and a
              triangle setup per front piece triangle (drawn less culled);
  existing    rsp_gpu.S's cost of the frame's own polygons (projection per
              polygon and vertex, a setup per triangle; the check command's
              vertex DMA stands in for the setups' DMA);
  switch      an rspq overlay switch, from wall times of alternating
              commands (this overlay's empty stamp, rsp_gpu.S's check of a
              triangle, rdpq's set-prim-colour)."""
import argparse
import re
import sys

MHZ = 62.5
MODEL = {'vertex': 45, 'drawn': 180, 'rejected': 30, 'clipped': 1500}


def fields(line):
    return {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', line)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--cpu-left', type=float)
    ap.add_argument('--existing', type=float)
    a = ap.parse_args()
    runs, clips, other = {}, {}, {}
    for line in open(a.log, errors='replace'):
        if not line.startswith('rspbench: '):
            continue
        body = line[len('rspbench: '):].strip()
        m = re.match(r'((?:real|synth)[\w -]*?) (chunks=.*)', body)
        if m and 'clip triangles' not in body:
            runs[m.group(1)] = fields(m.group(2))
            continue
        m = re.match(r'((?:real|synth)[\w -]*?) clip (triangles=.*)', body)
        if m:
            clips[m.group(1)] = fields(m.group(2))
            continue
        key = body.split()[0]
        other[key] = (body, fields(body))
    if 'synth vertices32' not in runs:
        sys.exit('report: no synthetic runs in the log')
    v32, v8 = runs['synth vertices32'], runs['synth vertices8']
    per_vertex = (v32['cyc_vert'] - v8['cyc_vert']) / (v32['chunks'] * 24)
    per_chunk = v8['cyc_vert'] / v8['chunks'] - 8 * per_vertex

    def per_tri(name):
        r = runs[name]
        return (r['cyc_total'] - r['cyc_vert']) / r['tris']
    drawn, culled, rejected = per_tri('synth drawn'), per_tri('synth culled'), per_tri('synth rejected')
    setup = drawn - culled
    m = re.search(r'440 quads cycles=(\d+), 120 polygons of 16 cycles=(\d+)', other['existing'][0])
    cq, c16 = int(m.group(1)), int(m.group(2))
    g_vertex = (c16 / 120 - cq / 440) / 12
    g_poly = cq / 440 - 4 * g_vertex
    sw = {k: int(v) for k, v in re.findall(r' (s|g|r)=(\d+)', other['switches'][0].split('alternating')[0])}
    switch_us = []
    for alt, x, y in (('s/g', 's', 'g'), ('s/r', 's', 'r'), ('g/r', 'g', 'r')):
        mm = re.search(r'alternating .*?' + re.escape(alt) + r'=(\d+)', other['switches'][0])
        tot = int(mm.group(1))
        switch_us.append((tot - (sw[x] + sw[y]) / 2) / 1000 / 1000)   # ns per 1000 commands -> us per switch
    switch_cyc = sum(switch_us) / len(switch_us) * MHZ

    def clip_cost(name):
        r, c = runs[name], clips[name]
        s_side = (r['cyc_total'] - r['cyc_vert']) / r['tris']
        return s_side + c['clip_cycles'] / c['triangles'] + c['g_check_cycles'] / c['triangles'] + setup * c['front_piece_tris'] / c['triangles']
    near, band = clip_cost('synth near-clip'), clip_cost('synth band-cut')
    print('| per | model | measured | ratio |')
    print('|---|---:|---:|---:|')
    for k, val in (('vertex', per_vertex), ('drawn', drawn), ('rejected', rejected), ('clipped', near)):
        print(f'| {k} | {MODEL[k]} | {val:.0f} | {val / MODEL[k]:.2f} |')
    print(f'| culled (back face, own test) | (30) | {culled:.0f} | {culled / 30:.2f} |')
    print(f'| clipped across a band edge | (1500) | {band:.0f} | {band / 1500:.2f} |')
    print(f'per chunk {per_chunk:.0f}; triangle setup {setup:.0f}; existing projection {g_vertex:.0f}/vertex + {g_poly:.0f}/polygon; '
          f'overlay switch {switch_cyc:.0f} cycles ({", ".join(f"{u:.1f}" for u in switch_us)} us: s/g, s/r, g/r)')
    if 'real' in runs:
        r, c = runs['real'], clips['real']
        g_ms = (c['g_check_cycles'] - 2 * switch_cyc + setup * c['front_piece_tris']) / MHZ / 1000
        s_ms, c_ms = r['cyc_total'] / MHZ / 1000, c['clip_cycles'] / MHZ / 1000
        today = re.search(r'today polys=(\d+) verts=(\d+) px=(\d+)', other.get('baked', ('', {}))[0])
        print(f'real list: {r["verts"]} vertices, {r["tris"]} triangles in {r["chunks"]} chunks: drawn {r["drawn"]}, culled {r["culled"]}, '
              f'rejected {r["rejected"]}, clipped {r["clipped"]} ({c["triangles"]} listed, {c["pieces"]} pieces, {c["front_piece_tris"]} front triangles)')
        print(f'  per vertex in the real list (chunk overhead included) {r["cyc_vert"] / r["verts"]:.0f}; '
              f'per clipped triangle {(c["clip_cycles"] + c["g_check_cycles"] + setup * c["front_piece_tris"]) / max(1, c["triangles"]):.0f} (+ the list write)')
        print(f'  RSP: draw overlay {s_ms:.2f} ms, clip overlay {c_ms:.2f} ms, pieces projected and set up {g_ms:.2f} ms: '
              f'baked total {s_ms + c_ms + g_ms:.2f} ms')
        print(f'  clock check: draw overlay {r["cyc_total"]} cycles = {s_ms * 1000:.0f} us against {r["wall_us"]} us of CPU wall time')
        if today:
            tp, tv = int(today.group(1)), int(today.group(2))
            tt = tv - 2 * tp
            today_ms = (g_poly * tp + g_vertex * tv + setup * tt) / MHZ / 1000
            print(f'  today\'s frame through rsp_gpu.S: {tp} polygons, {tv} vertices, {tt} triangles: about {today_ms:.2f} ms '
                  f'(projection and setup only; the StaticSplit model said {a.existing if a.existing else "-"} ms)')
        if 'precision' in other:
            print('  precision: ' + other['precision'][0])
        if 'expected' in other:
            print('  ' + other['expected'][0])
        total = s_ms + c_ms + g_ms + (a.existing or 0)
        if a.cpu_left:
            print(f'GATE time: {s_ms + c_ms + g_ms:.2f} + {a.existing or 0:.2f} existing = {total:.2f} ms against {a.cpu_left:.1f} ms: '
                  f'{"PASS" if total < a.cpu_left else "FAIL"}')
        ratios = [per_vertex / MODEL['vertex'], drawn / MODEL['drawn'], rejected / MODEL['rejected'], near / MODEL['clipped']]
        print(f'GATE model: worst ratio {max(ratios):.2f}: {"PASS" if max(ratios) <= 2 else "FAIL"}')


if __name__ == '__main__':
    main()
