# SPDX-License-Identifier: MIT
"""Regenerate engine/world/test/synth.h: the synthetic collision world of
unit.c and a fixed list of synthetic calls with their expected outputs.

    gen_synth.py SPEC-IMPL-DIR OUTPUT.h

SPEC-IMPL-DIR holds the spec-only reference implementation of
docs/specs/build-collision*.md (impl.py, kept in the work tree under
ref/spec-impl/collision and not part of the repository). It computes the
expected outputs; engine/world must reproduce them. No game data is read:
the world below is hand-built."""
import os
import sys
import tempfile
if len(sys.argv) != 3:
    sys.exit(__doc__)
sys.path.insert(0, sys.argv[1])
import impl

SECTORS = [
    # wallptr wallnum ceilingz floorz ceilingstat floorstat ceilingheinum floorheinum lotag hitag
    (0, 8, -32768, 0, 0, 0, 0, 0, 0, 0),
    (8, 4, -24576, -2048, 0, 2, 0, 512, 7, 0),
    (12, 3, -16384, 0, 0, 0, 0, 0, 0, 0),
    (15, 4, -20480, -128, 2, 0, -256, 0, 0, 0),
]
WALLS = [
    # x y point2 nextwall nextsector cstat lotag hitag
    (0, 0, 1, -1, -1, 0, 0, 0),
    (4096, 0, 2, 18, 3, 0, 0, 0),
    (4096, 4096, 3, -1, -1, 0, 5, 0),
    (0, 4096, 0, -1, -1, 0, 0, 0),
    (1024, 1024, 5, 11, 1, 0, 0, 0),
    (1024, 3072, 6, 10, 1, 1, 0, 0),
    (3072, 3072, 7, 9, 1, 0, 0, 0),
    (3072, 1024, 4, 8, 1, 0, 0, 0),
    (1024, 1024, 9, 7, 0, 0, 0, 0),
    (3072, 1024, 10, 6, 0, 64, 0, 0),
    (3072, 3072, 11, 5, 0, 0, 0, 0),
    (1024, 3072, 8, 4, 0, 0, 0, 0),
    (8192, 0, 13, -1, -1, 0, 0, 0),
    (9216, 0, 14, -1, -1, 0, 0, 0),
    (8192, 1024, 12, -1, -1, 0, 0, 0),
    (4096, 0, 16, -1, -1, 0, 0, 0),
    (6144, 0, 17, -1, -1, 0, 0, 0),
    (6144, 4096, 18, -1, -1, 0, 0, 0),
    (4096, 4096, 15, 1, 0, 0, 0, 0),
]
SPRITES = [
    # x y z cstat picnum clipdist xrepeat yrepeat xoffset yoffset sectnum statnum ang lotag hitag
    (512, 2048, -1024, 1 | 256 | 128, 1, 32, 64, 64, 0, 0, 0, 0, 0, 3, 0),
    (2048, 512, -4096, 16 | 1 | 256 | 128, 1, 32, 64, 64, 0, 0, 0, 0, 512, 0, 0),
    (2048, 2048, -8192, 32 | 1 | 256, 2, 32, 32, 32, 0, 0, 1, 0, 256, 0, 0),
    (5120, 2048, -2048, 16 | 64 | 1 | 256 | 128, 1, 32, 64, 64, 3, -2, 3, 0, 1024, 0, 0),
    (3584, 512, -6144, 32 | 64 | 1 | 256 | 8, 2, 32, 48, 40, 0, 0, 0, 0, 0, 0, 0),
    (2000, 2100, -3000, 1 | 256, 3, 20, 40, 36, 0, 0, 1, 0, 100, 0, 9),
]
TILES = [(1, 64, 64, 0, 0), (2, 32, 48, 4, -3), (3, 20, 70, -5, 10)]

def chains():
    head = [-1] * len(SECTORS); nxt = [-1] * len(SPRITES); last = {}
    for i, s in enumerate(SPRITES):
        sect = s[10]
        if sect in last: nxt[last[sect]] = i
        else: head[sect] = i
        last[sect] = i
    return head, nxt

def world_text():
    head, nxt = chains()
    out = ['counts %d %d %d' % (len(SECTORS), len(WALLS), len(SPRITES)), 'global 3 536870911 536870911']
    for i, s in enumerate(SECTORS): out.append('sector %d %s %d' % (i, ' '.join(map(str, s)), head[i]))
    for i, w in enumerate(WALLS): out.append('wall %d %s' % (i, ' '.join(map(str, w))))
    out.append('sparewall 0 0 0 0 0 0')
    for i, s in enumerate(SPRITES): out.append('sprite %d %s %d' % (i, ' '.join(map(str, s)), nxt[i]))
    for t in TILES: out.append('tile %s' % ' '.join(map(str, t)))
    return '\n'.join(out) + '\n'

with tempfile.TemporaryDirectory() as directory:
    path = os.path.join(directory, 'synth.txt')
    with open(path, 'w') as handle:
        handle.write(world_text())
    w = impl.World(path)

seed = 12345
def rnd(n):
    global seed
    seed = (seed * 1103515245 + 12345) & 0xffffffff
    return (seed >> 8) % n
def pick(seq): return seq[rnd(len(seq))]
def point():
    k = rnd(10)
    if k < 3: return rnd(4400) - 150, rnd(4400) - 150
    if k < 6:
        p = SPRITES[rnd(len(SPRITES))]
        return p[0] + rnd(601) - 300, p[1] + rnd(601) - 300
    if k < 8: return 4000 + rnd(2300), rnd(4300) - 100
    if k < 9: return pick([0, 1024, 3072, 4096, 6144]), pick([0, 1024, 2048, 3072, 4096])
    return 8100 + rnd(1200), rnd(1200) - 100
def sect(x, y):
    if rnd(8) == 0: return rnd(4)
    if rnd(40) == 0: return -1
    s = impl.updatesector(w, x, y, -1)
    if s < 0 and rnd(2): return rnd(4)
    return s
def height():
    if rnd(3) == 0:
        p = SPRITES[rnd(len(SPRITES))]
        return p[2] + pick([-9000, -5000, -2500, -1100, -300, -1, 0, 1, 300, 1100, 2500, 5000])
    return pick([-30000, -22000, -9000, -8192, -6144, -5000, -3000, -2048, -1500, -1024, -600, -129, -128, -10]) + rnd(3) - 1
CLIP = [65537, 65537, 16777280, 0x01000001, 0]
WD = [0, 32, 64, 128, 164, 256]
DIST = [0, 256, 1024, 4096]
rows = []
def emit(name, ins, outs):
    rows.append((name, tuple(ins), tuple(outs)))

for i in range(24):
    x, y = point(); s = rnd(5) - 1
    if i % 2: s = sect(x, y)
    emit('inside', (x, y, s), (impl.inside(w, x, y, s),))
for i in range(20):
    x, y = point(); s = rnd(5) - 1
    emit('updatesector', (x, y, s), (impl.updatesector(w, x, y, s),))
for i in range(16):
    x, y = point(); s = rnd(5) - 1; z = height()
    emit('updatesectorz', (x, y, z, s), (impl.updatesectorz(w, x, y, z, s),))
for i in range(16):
    x, y = point(); s = rnd(4)
    emit('getzsofslope', (s, x, y), impl.getzsofslope(w, s, x, y))
for i in range(12):
    s = rnd(4); z = height(); tb = pick([1, -1]); d = pick([1, -1])
    emit('nextsectorneighborz', (s, z, tb, d), (impl.nextsectorneighborz(w, s, z, tb, d),))
for i in range(12):
    x, y = point(); wl = rnd(len(WALLS))
    emit('getwalldist', (x, y, wl), impl.getwalldist(w, x, y, wl))
for i in range(10):
    x, y = point(); s = rnd(4)
    emit('getsectordist', (x, y, s), impl.getsectordist(w, x, y, s))
for i in range(12):
    x, y = point(); wl = rnd(len(WALLS)); wd = pick(WD + [512])
    emit('clipinsidebox', (x, y, wl, wd), (impl.clipinsidebox(w, x, y, wl, wd),))
for i in range(40):
    x, y = point(); z = height(); s = sect(x, y); wd = pick(WD); ct = pick(CLIP)
    emit('getzrange', (x, y, z, s, wd, ct), impl.getzrange(w, x, y, z, s, wd, ct))
for i in range(60):
    x, y = point(); z = height(); s = sect(x, y)
    k = rnd(4)
    if k == 0:
        p = SPRITES[rnd(len(SPRITES))]; vx, vy, vz = p[0] - x, p[1] - y, (p[2] - z) + rnd(600) - 300
    elif k == 1: vx, vy, vz = rnd(2001) - 1000, rnd(2001) - 1000, pick([0, 0, 500, -500, 4000, -4000, 16000, -16000])
    elif k == 2: vx, vy, vz = pick([16384, -16384, 0]), pick([16384, -16384, 0]), pick([0, 16, -16, 20000, -20000])
    else: vx, vy, vz = rnd(33) - 16, rnd(33) - 16, pick([8000, -8000, 128000, -128000])
    ct = pick(CLIP)
    goal = (536870911, 536870911) if rnd(4) else (x + vx // 2, y + vy // 2)
    emit('hitscan', (x, y, z, s, vx, vy, vz, ct, goal[0], goal[1]),
         impl.hitscan(w, x, y, z, s, vx, vy, vz, ct, goal[0], goal[1]))
for i in range(30):
    x1, y1 = point(); z1 = height(); s1 = sect(x1, y1)
    x2, y2 = point(); z2 = height(); s2 = sect(x2, y2)
    if rnd(6) == 0: x2, y2 = x1, y1
    m = pick([32, 32, 32, 64, 1, 0])
    emit('cansee', (x1, y1, z1, s1, x2, y2, z2, s2, m), (impl.cansee(w, x1, y1, z1, s1, x2, y2, z2, s2, m),))
for i in range(30):
    x, y = point(); z = height(); s = sect(x, y); a = rnd(4096) - 1024; r = pick([128, 512, 1024, 2048, 4096]); t = pick([1, 3, 3, 7, 5, 0, 2])
    if i % 3 == 0:
        p = SPRITES[pick([0, 5])]
        a = impl.getangle(p[0] - x, p[1] - y) + rnd(41) - 20; z = p[2] - rnd(1500); r = 4096
    elif i % 3 == 1:
        a = impl.getangle(pick([2048, 4096]) - x, pick([2048, 4096]) - y); r = 8192
    emit('neartag', (x, y, z, s, a, r, t), impl.neartag(w, x, y, z, s, a, r, t))
for i in range(90):
    x, y = point(); z = height(); s = sect(x, y)
    k = rnd(4)
    if k == 0: xv, yv = (rnd(1201) - 600) << 14, (rnd(1201) - 600) << 14
    elif k == 1: xv, yv = (rnd(3001) - 1500) * 7001, (rnd(3001) - 1500) * 7001
    elif k == 2: xv, yv = pick([0, 1 << 20, -(1 << 20), 9 << 20]), pick([0, 1 << 21, -(1 << 21), -(7 << 20)])
    else:
        p = SPRITES[rnd(len(SPRITES))]; xv, yv = (p[0] - x) << 14, (p[1] - y) << 14
    wd = pick(WD); cd = pick(DIST); fd = pick(DIST); ct = pick(CLIP); tr = pick([3, 3, 3, 1, 2])
    emit('clipmove', (x, y, z, s, xv, yv, wd, cd, fd, ct, tr), impl.clipmove(w, x, y, z, s, xv, yv, wd, cd, fd, ct, tr))
for i in range(50):
    x, y = point(); z = height(); s = sect(x, y); wd = pick(WD + [512, 320]); cd = pick(DIST); fd = pick(DIST); ct = pick(CLIP)
    if rnd(3) == 0:
        wl = WALLS[rnd(len(WALLS))]; x, y = wl[0] + rnd(41) - 20, wl[1] + rnd(41) - 20; s = sect(x, y)
    emit('pushmove', (x, y, z, s, wd, cd, fd, ct), impl.pushmove(w, x, y, z, s, wd, cd, fd, ct))

def flat(v):
    out = []
    for e in v:
        if isinstance(e, (tuple, list)): out.extend(flat(e))
        elif e is None: out.append(0x55555555)
        else: out.append(int(e))
    return out
def table(out, name, data, width):
    out.write('static const int32_t %s[][%d] = {\n' % (name, width))
    for row in data:
        out.write(' {' + ', '.join(str(v) for v in row) + '},\n')
    out.write('};\n')

with open(sys.argv[2], 'w') as out:
    out.write("""/* SPDX-License-Identifier: MIT */
/* A synthetic world (four sectors, nineteen walls, six sprites, three tiles)
 * and calls against it, for engine/world/test/unit.c. No game data: the
 * world is hand-built and the expected outputs were computed with the
 * spec-only reference implementation of docs/specs/build-collision*.md kept
 * in the work tree; they are not oracle measurements. Each row is the inputs
 * followed by the outputs, in the order of build-collision.md appendix A.2.
 * Generated by gen_synth.py. */
#ifndef B64_WORLD_TEST_SYNTH_H
#define B64_WORLD_TEST_SYNTH_H
#include <stdint.h>
""")
    out.write('/* wallptr wallnum ceilingz floorz ceilingstat floorstat ceilingheinum floorheinum lotag hitag */\n')
    table(out, 'synth_sectors', SECTORS, 10)
    out.write('/* x y point2 nextwall nextsector cstat lotag hitag */\n')
    table(out, 'synth_walls', WALLS, 8)
    out.write('/* x y z cstat picnum clipdist xrepeat yrepeat xoffset yoffset sectnum statnum ang lotag hitag */\n')
    table(out, 'synth_sprites', SPRITES, 15)
    out.write('/* picnum sizx sizy xofs yofs */\n')
    table(out, 'synth_tiles', TILES, 5)
    names = []
    for name, ins, outs in rows:
        if name not in names:
            names.append(name)
    for name in names:
        data = [flat(ins) + flat(outs) for n, ins, outs in rows if n == name]
        table(out, 'v_' + name, data, len(data[0]))
    out.write('#endif\n')
