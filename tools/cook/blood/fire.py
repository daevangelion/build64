# SPDX-License-Identifier: MIT
"""Blood's generated fire tile (tile 2342), computed offline
(docs/specs/blood-view.md section 3.5, build-render.md 8.4).

The game rewrites the tile at run time from a cellular heat buffer; the
cart plays cooked frames of it instead. frames() gives the tile as the
generator leaves it after its start-up steps and after each further step."""
import hashlib

import numpy as np

from ..strict import need

TILE = 2342
SIZE = 128                    # the tile is SIZE x SIZE
ROWS = 135                    # heat buffer rows: 0..131 simulated, 132..134 the seed row
SIMULATED = 132
SEEDS = 16
STARTUP_STEPS = 100
SKIPPED_SIM_DRAWS = 48        # simulation draws made by the view initialisation before the seed table
CLU_NAME = "RFIRE"
CLU_SHA1 = "a20e9aa53cc8986b1b6e87cfa51498a78957105f"
MASK32 = 0xFFFFFFFF


def sim_draws(count, skip=0):
    """Values of the simulation generator (state 1 at program start) after `skip` draws."""
    g, out = 1, []
    for i in range(skip + count):
        g = (1103515245 * g + 12345) & MASK32
        if i >= skip:
            out.append((g >> 16) & 0x7FFF)
    return out


class ViewRandom:
    """The view generator (blood-view.md section 0), state 1 at program start."""

    def __init__(self, state=1):
        self.state = state

    def output(self):
        s = self.state
        s = (((s << 1) ^ 0x20000004) | 1) & MASK32 if s & 0x80000000 else (s << 1) & MASK32
        self.state = s
        return s & 0x7FFF

    def pick(self):
        return self.output() & 15


def seed_table():
    """S: 16 rows of 128 bytes, each drawn byte filling two neighbouring columns."""
    draws = np.array(sim_draws(SEEDS * SIZE // 2, SKIPPED_SIM_DRAWS), np.int64) & 255
    return np.repeat(draws.reshape(SEEDS, SIZE // 2), 2, axis=1).astype(np.uint8)


def cooling():
    """C: 1024 entries, 0 up to 9, then floor((i - 6) / 4)."""
    i = np.arange(1024)
    return np.where(i <= 9, 0, (i - 6) // 4).astype(np.uint8)


_COOL = cooling()
_P = np.arange(SIMULATED * SIZE)


def step(heat, seed_row):
    """One step on a flat (ROWS * SIZE) heat buffer: seed rows 132..134 with
    `seed_row`, then every simulated cell from the old contents by linear
    index (no edge handling). Returns the new buffer."""
    h = np.array(heat, np.int32)
    h[SIMULATED * SIZE:] = np.tile(np.asarray(seed_row, np.int32), ROWS - SIMULATED)
    near = h[_P + 127] + h[_P + 128] + h[_P + 129] + h[_P + 256]
    far = h[_P + 255] + h[_P + 256] + h[_P + 257] + h[_P + 384]
    a = np.where(h[_P + 256] > 96, (near + far) >> 1, near)
    out = h.astype(np.uint8)
    out[:SIMULATED * SIZE] = _COOL[a]
    return out


class Fire:
    """The generator's state: heat buffer, seed table and the view generator
    that picks the seed row (nothing else draws from it here)."""

    def __init__(self):
        self.heat = np.zeros(ROWS * SIZE, np.uint8)
        self.seeds = seed_table()
        self.view = ViewRandom()

    def step(self):
        self.heat = step(self.heat, self.seeds[self.view.pick()])

    def tile(self, clu):
        """Pixels [row v, column u] = clu[H[128 v + u]], rows 0..127."""
        return np.asarray(clu, np.uint8)[self.heat[:SIZE * SIZE].reshape(SIZE, SIZE)]


def frames_with(clu, count, start=None):
    """`count` tiles: frame 0 after `start` steps from program start (default
    the 100 start-up steps), frame k after k more steps."""
    start = STARTUP_STEPS if start is None else start
    need(len(clu) == 256, "fire colour table is not 256 entries", len(clu))
    need(start >= 0 and count >= 0, "negative step count", (start, count))
    fire = Fire()
    for _ in range(start):
        fire.step()
    out = []
    for k in range(count):
        if k:
            fire.step()
        out.append(fire.tile(clu))
    return out


def colour_table(extract):
    """RFIRE.CLU of BLOOD.RFF, checked against the specified table."""
    clu = extract.colours().clu.get(CLU_NAME)
    need(clu is not None, "BLOOD.RFF has no CLU", CLU_NAME)
    need(hashlib.sha1(np.asarray(clu, np.uint8).tobytes()).hexdigest() == CLU_SHA1,
         "RFIRE.CLU is not the table of blood-view.md 3.5", CLU_SHA1)
    return clu


def frames(extract, count, start=None):
    """Tile 2342 as (128, 128) uint8 palette indices, oriented like
    src_art.Tile.pixels; see frames_with."""
    return frames_with(colour_table(extract), count, start)
