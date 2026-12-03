#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""StaticSplit (m8): classify every sector and wall of the campaign's maps
as STATIC (its render geometry never changed) or MOVABLE from what the
engine observed (engine/test/statlog.c logs: run host play scenes with
B64_STATLOG=LOGDIR/<run>-, every run of a map is unioned) and from the map
data alone (conservative rules A: no xsector and no type; B: no motion
field of src-map.md 8.4, 9.3, 9.5), and compare. A flat is static when its
sector's heights and every point of its outline are; a wall when its two
points and the heights of its sector and of the sector behind it are.

    tools/staticsplit/classify.py LOGDIR OUT.json [map,map,...]

Env: B64_DATA (data extract, default $B64_WORK/data/blood). Prints a
line of percentages per map; OUT.json holds the rows and the sets (sgp,
wgp: static during play, after the map start)."""
import json, os, pathlib, sys, collections
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from tools.cook import blood_map
from tools.cook.blood.source import Extract

MAPS = ("e1m1 e1m2 e1m3 e1m4 e1m5 e1m6 e1m7 e1m8 e2m1 e2m2 e2m3 e2m4 e2m5 e2m6 e2m7 e2m8 e2m9 "
        "e3m1 e3m2 e3m3 e3m4 e3m5 e3m6 e3m7 e3m8 e4m1 e4m2 e4m3 e4m4 e4m5 e4m6 e4m7 e4m8 e4m9 "
        "bb1 bb2 bb3 bb4 bb5 bb6 bb7 bb8 e6m1 e6m2 e6m3 e6m4 e6m5 e6m6 e6m7 e6m8 e6m9 dm1 dm2 dm3 "
        "cp01 cp02 cp03 cp04 cp05 cp06 cp07 cp08 cp09 cpsl cpbb01 cpbb02 cpbb03 cpbb04").split()
SGEOM, STEX = 0x7f, 0xfff00          # statlog.c sector bits
WGEOM, WTEX = 0x1f, 0xff00           # statlog.c wall bits
S_VIS = 1 << 18
SLOPE = 2


def logs(logdir, name):
    """Union over every run of the map: per record [start, play, ngeom, ntex, anim]."""
    s, w, runs, ticks = collections.defaultdict(lambda: [0, 0, 0, 0, 0]), collections.defaultdict(lambda: [0, 0, 0, 0, 0]), 0, 0
    for path in sorted(pathlib.Path(logdir).glob(f'*-{name}.txt')):
        lines = path.read_text().split('\n')
        head = lines[0].split()
        if head[1] != name:
            continue
        runs += 1; ticks += int(head[9])
        for line in lines[1:]:
            if not line:
                continue
            k, i, a, b, g, t, an = line.split()
            d = (s if k == 's' else w)[int(i)]
            d[0] |= int(a, 16); d[1] |= int(b, 16); d[2] += int(g); d[3] += int(t); d[4] |= int(an)
    return s, w, runs, ticks


def triangles(m, sect):
    """Triangles of an exact triangulation over the sector's own points: W + 2 L - 4."""
    sec = m.sectors[sect]
    if sec.wallnum < 3:
        return 0
    loops = sum(1 for w in range(sec.wallptr, sec.wallptr + sec.wallnum) if m.walls[w].point2 <= w)
    return max(0, sec.wallnum + 2 * loops - 4)


def classify(extract, logdir, name):
    bm = blood_map.load(extract, name)
    m = bm.map
    ns, nw = len(m.sectors), len(m.walls)
    owner = m.wall_sectors()
    s_log, w_log, runs, ticks = logs(logdir, name)
    tri = [triangles(m, i) for i in range(ns)]

    def obs(include_start):
        sm = [(s_log[i][0] if include_start else 0) | s_log[i][1] if i in s_log else 0 for i in range(ns)]
        wm = [(w_log[i][0] if include_start else 0) | w_log[i][1] if i in w_log else 0 for i in range(nw)]
        moved_w = [bool(wm[i] & WGEOM) for i in range(nw)]
        # heights: the sector's own height and slope fields, and (sloped) its slope reference (first wall, its point2)
        def heights(i):
            sec = m.sectors[i]
            if sm[i] & SGEOM:
                return False
            if (sec.floorstat | sec.ceilingstat) & SLOPE:
                w0 = sec.wallptr
                return not moved_w[w0] and not moved_w[m.walls[w0].point2]
            return True
        hs = [heights(i) for i in range(ns)]
        # a flat: its heights and every point of its outline
        sg = [hs[i] and not any(moved_w[w] for w in range(m.sectors[i].wallptr, m.sectors[i].wallptr + m.sectors[i].wallnum))
              for i in range(ns)]
        st = [sg[i] and not (sm[i] & STEX) for i in range(ns)]
        wg, wt = [], []
        for i, wl in enumerate(m.walls):
            # a wall: its two points, its sector's heights and the next sector's (its upper and lower parts)
            ok = (not moved_w[i] and not moved_w[wl.point2] and hs[owner[i]] and
                  (wl.nextsector < 0 or hs[wl.nextsector]))
            wg.append(ok)
            tex = not (wm[i] & WTEX) and not (sm[owner[i]] & S_VIS)
            if wl.nextwall >= 0 and wl.cstat & 2:
                tex = tex and not (wm[wl.nextwall] & WTEX)
            wt.append(ok and tex)
        return sg, st, wg, wt

    # Conservative, from the map data the cook reads (src-map.md 8.4, 9.3, 9.5, 9.6).
    links, _ = blood_map.marker_links(bm)
    carried = blood_map.moving_points(bm)
    def x_motion(i):
        x = bm.xsectors[i]
        if x is None:
            return False
        return (x.off_ceiling_z != x.on_ceiling_z or x.off_floor_z != x.on_floor_z or
                (x.bob_z_range and (x.bob_floor or x.bob_ceiling)) or i in links or m.sectors[i].lotag != 0)
    cand = [m.sectors[i].lotag != 0 or x_motion(i) for i in range(ns)]
    pts = collections.defaultdict(set)
    for i, wl in enumerate(m.walls):
        pts[(wl.x, wl.y)].add(owner[i])
    moved_pt = set(p for p, v in carried.items())
    for i in range(ns):
        if i in links:
            # a sector with markers may move or turn in its plane: every point of it, and every sector sharing one
            for w in range(m.sectors[i].wallptr, m.sectors[i].wallptr + m.sectors[i].wallnum):
                moved_pt.add((m.walls[w].x, m.walls[w].y))
    cg_a = [bm.xsectors[i] is None and m.sectors[i].lotag == 0 for i in range(ns)]  # A: no xsector, no type
    cg_b = [not cand[i] for i in range(ns)]                                         # B: no motion field
    for i, wl in enumerate(m.walls):
        if (wl.x, wl.y) in moved_pt:
            cg_a[owner[i]] = False; cg_b[owner[i]] = False
    def lit(i):
        x = bm.xsectors[i]
        return x is not None and (x.light_amplitude != 0 or x.pan_speed != 0 or x.colored_light)
    def cons_walls(cg):
        g, t = [], []
        for i, wl in enumerate(m.walls):
            p2 = m.walls[wl.point2]
            ok = ((wl.x, wl.y) not in moved_pt and (p2.x, p2.y) not in moved_pt and zstill[owner[i]] and
                  (wl.nextsector < 0 or zstill[wl.nextsector]))
            if cg is cg_a:
                ok = ok and cg_a[owner[i]] and (wl.nextsector < 0 or cg_a[wl.nextsector])
            g.append(ok)
            t.append(ok and bm.xwalls[i] is None and not lit(owner[i]) and wl.lotag == 0)
        return g, t
    zstill = [not cand[i] for i in range(ns)]   # heights: no motion field (B)
    ca_wg, ca_wt = cons_walls(cg_a); cb_wg, cb_wt = cons_walls(cg_b)
    ca_st = [cg_a[i] for i in range(ns)]  # A: no xsector at all, so no lighting/panning either
    cb_st = [cg_b[i] and not lit(i) for i in range(ns)]

    sg, st, wg, wt = obs(True)
    sg_p, st_p, wg_p, wt_p = obs(False)
    T = sum(tri)
    def pct(flags, weights=None):
        if weights is None:
            return 100.0 * sum(flags) / max(1, len(flags))
        return 100.0 * sum(w for f, w in zip(flags, weights) if f) / max(1, sum(weights))
    # misses: observed movable (play) that a conservative rule calls static
    miss_b = sum(1 for i in range(ns) if cg_b[i] and not sg_p[i])
    miss_bw = sum(1 for i in range(nw) if cb_wg[i] and not wg_p[i])
    miss_bt = sum(1 for i in range(ns) if cb_st[i] and not st_p[i])
    miss_bwt = sum(1 for i in range(nw) if cb_wt[i] and not wt_p[i])
    anim_s = sum(1 for i in range(ns) if st[i] and i in s_log and s_log[i][4])
    anim_w = sum(1 for i in range(nw) if wt[i] and i in w_log and w_log[i][4])
    per_tick_s = sum(1 for i in s_log if s_log[i][3] > 0.5 * ticks)  # changing texture/shade on over half the checks
    row = dict(map=name, runs=runs, ticks=ticks, sectors=ns, walls=nw, tris=T,
               obs_sg=pct(sg), obs_wg=pct(wg), obs_tg=pct(sg, tri), obs_st=pct(st), obs_wt=pct(wt), obs_tt=pct(st, tri),
               play_sg=pct(sg_p), play_wg=pct(wg_p), play_tg=pct(sg_p, tri), play_st=pct(st_p), play_wt=pct(wt_p),
               ca_sg=pct(cg_a), ca_wg=pct(ca_wg), ca_tg=pct(cg_a, tri), ca_st=pct(ca_st), ca_wt=pct(ca_wt),
               cb_sg=pct(cg_b), cb_wg=pct(cb_wg), cb_tg=pct(cg_b, tri), cb_st=pct(cb_st), cb_wt=pct(cb_wt),
               miss_b_sect=miss_b, miss_b_wall=miss_bw, miss_bt_sect=miss_bt, miss_bt_wall=miss_bwt,
               anim_static_sect=anim_s, anim_static_wall=anim_w, start_only_sect=sum(1 for i in range(ns) if sg_p[i] and not sg[i]),
               xsectors=sum(1 for x in bm.xsectors if x is not None))
    sets = dict(sg=[i for i in range(ns) if sg[i]], st=[i for i in range(ns) if st[i]],
                sgp=[i for i in range(ns) if sg_p[i]], wgp=[i for i in range(nw) if wg_p[i]],
                wg=[i for i in range(nw) if wg[i]], wt=[i for i in range(nw) if wt[i]],
                cbg=[i for i in range(ns) if cg_b[i]], cbwg=[i for i in range(nw) if cb_wg[i]],
                cbt=[i for i in range(ns) if cb_st[i]], cbwt=[i for i in range(nw) if cb_wt[i]], tri=tri)
    return row, sets


def main():
    logdir, out = sys.argv[1], pathlib.Path(sys.argv[2])
    maps = sys.argv[3].split(',') if len(sys.argv) > 3 else MAPS
    work = os.environ.get('B64_WORK', os.path.join(os.path.expanduser('~'), 'work/build64'))
    ex = Extract(os.environ.get('B64_DATA', os.path.join(work, 'data/blood')))
    rows, sets = [], {}
    for name in maps:
        row, st = classify(ex, logdir, name)
        rows.append(row); sets[name] = st
        print(' '.join(f'{k}={v:.1f}' if isinstance(v, float) else f'{k}={v}' for k, v in row.items()), flush=True)
    out.write_text(json.dumps(dict(rows=rows, sets=sets)))


if __name__ == '__main__':
    main()
