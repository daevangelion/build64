# Build API: `clipmove`, `pushmove` (Blood level)

Part of `build-collision.md`; its conventions (sections 2 to 4: wrapping
arithmetic, "in front of", clip masks, object codes, sector work list, sprite
geometry, `clipinsideboxline`, the ray intersection helper) apply here. Every
rule in this file is `[oracle harness]` in the sense of that file's
introduction unless marked otherwise.

## 1. `clipmove`: signature and summary

```
int32 clipmove(vec3 *pos, int16 *sectnum, int32 xvect, int32 yvect,
               int32 walldist, int32 ceildist, int32 flordist, uint32 cliptype)

extern int32 clipmoveboxtracenum;     /* default 3 */
```

Moves `pos` horizontally by the vector (`xvect >> 14`, `yvect >> 14`)
(`xvect`, `yvect` are map units times 16384) as far as the surroundings allow
for a square body of half-size `walldist`, sliding along what it meets, and
updates `*sectnum`. `pos.z` is never changed; it and `ceildist`, `flordist`
only decide what blocks. The game's wrapper `clipmove_old` passes x, y, z
separately.

The function works in three stages:

1. collect **clip lines** around the path from walls and sprites (section 2);
2. trace the path against the clip lines, sliding up to
   `clipmoveboxtracenum` times (section 3);
3. find the sector of the final position (section 4).

Return value: 0 when the first trace met nothing; otherwise the object code
of the clip line met by the **first** trace: `32768 + wallnum` or
`49152 + spritenum` (always in 32768..65535).

No-op: if `xvect | yvect == 0` or `*sectnum < 0` the function returns 0 and
changes nothing. A vector smaller than one unit in both components (for
example 16383, 16383) is not a no-op: the goal equals the start but stages 1
to 3 run and `*sectnum` can change.

`clipmoveboxtracenum` must be 1, 2 or 3. The game sets it to 1 around one
kind of call (a move with no sliding) and restores 3 `[static]`.

## 2. Clip line collection

### 2.1 Quantities

```
G    = (pos.x + (xvect >> 14),  pos.y + (yvect >> 14))        goal
C    = ((pos.x + G.x) >> 1,  (pos.y + G.y) >> 1)              centre of the path
path = G - pos                                                the whole-unit move
rad  = ksqrt(hyp2(path.x, path.y)) + 1024 + walldist + 8
box  = xmin = C.x - rad, xmax = C.x + rad, ymin = C.y - rad, ymax = C.y + rad
```

`pos` here and in all of section 2 is the position at entry.

### 2.2 The list

Clip lines are kept in an ordered list, in the order they are added. Each is
a directed segment A to B with an object code. A clip line stops movement
that crosses it from its front (2.4 of `build-collision.md`, with A, B as the
segment). The list holds at most 4096 lines; further additions are ignored
`[static]`.

A sector work list (`build-collision.md` 2.6) starts with `*sectnum`. For
each listed sector S, in list order: first its walls in order (2.3), then, if
`sprmask != 0`, its sprites in chain order (2.5).

### 2.3 Walls

For each wall w of S with points P1, P2 and wall direction
`dx = P2.x - P1.x`, `dy = P2.y - P1.y` (not to be confused with `path`),
the first failing test ends the wall:

| # | Test (the wall continues when it holds) |
|---|---|
| a | not (both x < `xmin`), not (both x > `xmax`), not (both y < `ymin`), not (both y > `ymax`) |
| b | `pos` in front of the wall: not `dx*(pos.y - P1.y) < (pos.x - P1.x)*dy` |
| c | `A < B` with `A = dx*((ymin if dx > 0 else ymax) - P1.y)`, `B = dy*((xmax if dy > 0 else xmin) - P1.x)` |

A wall that passes is either **blocking** or **open**:

- blocking when `nextsector < 0` or the wall is masked
  (`cstat & wallmask != 0`);
- otherwise blocking exactly when
  `curb(S, nextsector, T, pos.z, flordist, ceildist)` holds (the curb rule,
  2.4; S is the listed sector being processed, not the start sector), with
  the point T = the x, y of the ray intersection
  (`build-collision.md` 4.2) of the ray from (`pos.x`, `pos.y`, 0) with
  direction (`path.x`, `path.y`, 0) with the segment P1 to P2 when there is
  one, else T = (`pos.x`, `pos.y`).

An open wall appends `nextsector` to the work list (if not already in it) and
adds no line. A blocking wall adds five lines, all with code `32768 + w`, in
this order:

```
ba = walldist, negated when path.x < 0
bb = walldist, negated when path.y < 0
L1: (P1.x - ba, P1.y - ba)  to  (P1.x - ba, P1.y + ba)
L2: (P2.x - ba, P2.y - ba)  to  (P2.x - ba, P2.y + ba)
L3: (P1.x + bb, P1.y - bb)  to  (P1.x - bb, P1.y - bb)
L4: (P2.x + bb, P2.y - bb)  to  (P2.x - bb, P2.y - bb)
ox = walldist, negated when dy > 0
oy = walldist, negated when dx < 0
L5: (P1.x + ox, P1.y + oy)  to  (P2.x + ox, P2.y + oy)
```

L1 to L4 are the sides, facing the mover, of the squares of half-size
`walldist` around the wall's two end points; L5 is the wall displaced by
`walldist` along both axes toward its front. (L1 and L2 use only `ba`, in
both coordinates; L3 and L4 only `bb`. That is not a misprint: `ba` is the
signed size chosen by the x direction of the move and it gives a vertical
segment; `bb` is chosen by the y direction and gives a horizontal one.)

### 2.4 The curb rule

`curb(S, N, T, z, flordist, ceildist)` decides whether the opening from
sector S into its neighbour N blocks a body at height z, with all four
heights taken at the one point T:

```
f1 = getflorzofslope(S, T.x, T.y);   f2 = getflorzofslope(N, T.x, T.y)
c1 = getceilzofslope(S, T.x, T.y);   c2 = getceilzofslope(N, T.x, T.y)
blocks when   f2 < f1 - 256  and  N's floor is not parallaxed  and  z >= f2 - (flordist - 1)
or when       c2 > c1 + 256  and  N's ceiling is not parallaxed  and  z <= c2 + (ceildist - 1)
```

("Parallaxed" = bit 0 of `floorstat` / `ceilingstat`.) In words: a step up of
more than 256 z units blocks unless the body's reference height is more than
`flordist - 1` above the neighbour's floor; a ceiling drop of more than 256
blocks unless the reference height is more than `ceildist - 1` below the
neighbour's ceiling. Steps of 256 or less never block, and a neighbour whose
floor is lower than S's never blocks by its floor.

### 2.5 Sprites

Each eligible sprite i (`cstat & sprmask != 0`) of S in chain order, by
alignment; all lines get code `49152 + i`. `ztop`, `zbot`, E1, E2, Q0..Q3 as
in `build-collision.md` section 3.

**Face sprite (0).** Requires `xmin <= p.x <= xmax` and
`ymin <= p.y <= ymax` and `ztop - flordist < pos.z < zbot + ceildist`
(strict). Adds two lines:

```
b  = (p.clipdist << 2) + walldist
ba = b, negated when path.x < 0;   bb = b, negated when path.y < 0
(p.x - ba, p.y - ba)  to  (p.x - ba, p.y + ba)
(p.x + bb, p.y - bb)  to  (p.x - bb, p.y - bb)
```

**Wall sprite (16).** Requires the same height condition and
`clipinsideboxline(C.x, C.y, E1.x, E1.y, E2.x, E2.y, rad) != 0`. Let

```
v = (mulscale(sintable[(a + 768) & 2047], walldist, 14),
     mulscale(sintable[(a + 256) & 2047], walldist, 14))
```

- Face line. If `(E1.x - pos.x)*(E2.y - pos.y) >= (E2.x - pos.x)*(E1.y - pos.y)`
  (the mover is in front): add `(E1.x + v.x, E1.y + v.y)` to
  `(E2.x + v.y, E2.y - v.x)`. Otherwise, if the sprite is one-sided
  (`cstat & 64`) it adds **nothing at all** (no end line either); if not, add
  `(E2.x - v.x, E2.y - v.y)` to `(E1.x - v.y, E1.y + v.x)`.
- End line, after the face line. If
  `(E2.x - E1.x)*(pos.x - E1.x) + (E2.y - E1.y)*(pos.y - E1.y) < 0` (the mover
  is beyond the E1 end): add `(E1.x - v.y, E1.y + v.x)` to
  `(E1.x + v.x, E1.y + v.y)`. Otherwise, if
  `(E1.x - E2.x)*(pos.x - E2.x) + (E1.y - E2.y)*(pos.y - E2.y) < 0` (beyond
  the E2 end): add `(E2.x + v.y, E2.y - v.x)` to `(E2.x - v.x, E2.y - v.y)`.

**Floor sprite (32).** Requires `p.z - flordist < pos.z < p.z + ceildist`
(strict). One-sided (`cstat & 64`): skipped when `(pos.z > p.z)` equals
`(cstat & 8 == 0)`. Let

```
v = (mulscale(sintable[(a + 256) & 2047], walldist, 14),
     mulscale(sintable[(a - 256) & 2047], walldist, 14))
behind(i, k)  =  (Qi.x - pos.x)*(Qk.y - pos.y) < (Qk.x - pos.x)*(Qi.y - pos.y)
near(i, k)    =  clipinsideboxline(C.x, C.y, Qi.x, Qi.y, Qk.x, Qk.y, rad) != 0
```

At most two of the four edges give a line, one from each pair of opposite
edges:

| Pair | Condition | Line |
|---|---|---|
| 1 | `behind(0, 1)`: if `near(1, 0)` | `(Q1.x - v.y, Q1.y + v.x)` to `(Q0.x + v.x, Q0.y + v.y)` |
| 1 | else, when `behind(2, 3)`: if `near(3, 2)` | `(Q3.x + v.y, Q3.y - v.x)` to `(Q2.x - v.x, Q2.y - v.y)` |
| 2 | `behind(1, 2)`: if `near(2, 1)` | `(Q2.x - v.x, Q2.y - v.y)` to `(Q1.x - v.y, Q1.y + v.x)` |
| 2 | else, when `behind(3, 0)`: if `near(0, 3)` | `(Q0.x + v.x, Q0.y + v.y)` to `(Q3.x + v.y, Q3.y - v.x)` |

"Else" refers to the `behind` test of the row above being false; when it is
true and its `near` test fails, the second row of the pair is not tried.
Pair 1 is handled before pair 2.

All products in this section are 32-bit wrapping.

## 3. Trace and slide

### 3.1 The trace

`trace(P, G)` finds the first clip line met when moving straight from P
toward G. It returns the index of a clip line or "none", and a point G' (the
farthest point reached). The clip lines are examined **from the last added to
the first**; G' starts as G and is pulled in each time a nearer line is
found; each line is tested against the current G' (so `g` in step 3 is
recomputed for every line and is not a constant of the trace). For a line
from A to B with `a = B - A`:

1. `topu = a.x*(P.y - A.y) - (P.x - A.x)*a.y`. Skip the line when
   `topu <= 0` (P is not strictly in front of it).
2. Skip when `a.x*(G'.y - A.y) > (G'.x - A.x)*a.y` (G' is still strictly in
   front).
3. With `g = G' - P`: skip when `g.x*(A.y - P.y) > (A.x - P.x)*g.y` or
   `g.x*(B.y - P.y) <= (B.x - P.x)*g.y` (the path does not pass between A and
   B; A's side is inclusive, B's exclusive).
4. `bot = g.x*a.y - a.x*g.y`. Skip when `bot == 0`.
5. Stopping point N: for n = 0, 1, 2, ... let
   `N = (P.x + scale(g.x, topu - n, bot), P.y + scale(g.y, topu - n, bot))`.
   Take the first n for which N is strictly in front of the line:
   `a.x*(N.y - A.y) > (N.x - A.x)*a.y`. If n = 0..255 all fail, the whole
   trace ends at once with result (this line, G' = P); lines not yet examined
   are not looked at.
6. If `abs(P.x - N.x) + abs(P.y - N.y) < abs(P.x - G'.x) + abs(P.y - G'.y)`
   (strictly nearer): `G' = N` and this line becomes the result.

When no line becomes the result the trace returns (none, G).

### 3.2 Keeping away

`away(X, line)` moves a point X to the front of a clip line A to B by unit
steps, alternating between the axes. With `a = B - A`: the x step is
`sgn(-a.y)`, the y step is `sgn(a.x)`. Repeat: if
`a.x*(X.y - A.y) > (X.x - A.x)*a.y` stop; otherwise apply one step and
alternate. The first step is a y step when `abs(a.x) <= abs(a.y)`, else an x
step. (For a zero-length line this would never end; such a line cannot be the
result of a trace because step 1 of 3.1 rejects it.)

### 3.3 The slide loop

State: the current position P (starts as `pos`), the goal G (2.1), the
entry vector `m = (xvect, yvect)` which **never changes**, the remaining
vector `rem` (starts as `m`; used only to decide whether another round
follows), the return value R = 0, a counter `cnt = clipmoveboxtracenum`, and
the lines hit in earlier rounds. Each round:

1. `(h, V) = trace(P, G)`.
2. If a line h was hit, with `a = B - A` of that line:
   1. **Project the remainder onto the line.**
      `len2 = lo32([[a.x*a.x + a.y*a.y]])`. If `len2 > 0`:
      `dot = lo32([[(G.x - V.x)*a.x + (G.y - V.y)*a.y]])`;
      `k = lo32(tdiv([[dot * 2^20]], len2))` when `(abs(dot) >> 11) < len2`,
      else `k = 0`;
      `G = (V.x + mulscale(a.x, k, 20), V.y + mulscale(a.y, k, 20))`.
      If `len2 <= 0`, G is left as it is.
   2. **Reversal check.** `s = dmulscale(a.x, m.x, a.y, m.y, 6)`. For every
      line e hit in an earlier round of this call,
      `se = dmulscale(e.a.x, m.x, e.a.y, m.y, 6)`. If `s` and any `se` have
      different signs (`build-collision.md` 2.2): **the function returns R
      immediately.** `pos` keeps the value written at the end of the previous
      round, the move to V of this round is not made, and `*sectnum` is **not
      updated** (stage 3 is skipped).
   3. `G = away(G, h)`.
   4. `rem = ((G.x - V.x) << 14, (G.y - V.y) << 14)`. (`m`, used by the
      reversal check of later rounds, stays the entry vector.)
   5. In the first round only: `R = 32768 + wallnum` or `49152 + spritenum`
      of line h.
   6. Line h is remembered for later reversal checks.
3. `pos.x = V.x`, `pos.y = V.y`, P = V, `cnt = cnt - 1`.
4. Another round follows only when a line was hit in this round, `rem` is
   not (0, 0), and `cnt > 0`.

So with `clipmoveboxtracenum == 3` there are at most three traces: the direct
move and two slides; with 1 the body stops at the first contact (after the
projection and keep-away have been computed but not travelled).

## 4. Final sector

Only when the slide loop ended normally (not on the reversal exit). With P
the final position:

1. The first sector of the work list of section 2, in list order, with
   `inside(P.x, P.y, s) == 1` becomes `*sectnum`.
2. If there is none: `*sectnum = -1`, then every sector j from
   `numsectors - 1` down to 0 with `inside(P.x, P.y, j) == 1` is considered.
   Let `cz` = `getceilzofslope(j, P.x, P.y)` when bit 1 of `ceilingstat` is
   set, else the flat `ceilingz`; `fz` likewise for the floor.
   - If `cz - pos.z > 0` (the position is above the ceiling): the sector is a
     candidate with distance `cz - pos.z`.
   - Otherwise, if `pos.z - fz <= 0` (the position is between ceiling and
     floor, bounds included): `*sectnum = j` and the search ends.
   - Otherwise it is a candidate with distance `pos.z - fz`.
   The candidate with the smallest distance wins; a later candidate replaces
   an earlier one only when strictly nearer. With no containing sector
   `*sectnum` stays -1.

The game's wrapper treats a resulting -1 as "move refused" and restores the
old position itself `[static]`; the engine function leaves `pos` moved.

## 5. `clipmove` vectors

Map state: `build-collision.md` 13.1. `z` is never changed and is not
repeated in the outputs. The "kind" column is a reading aid: what the first
trace hit, what happened to the sector, and whether the goal was reached
(`full`), the position did not change (`still`) or something in between
(`partial`).

| map | x | y | z | sectnum | xvect | yvect | walldist | ceildist | flordist | cliptype | tracenum | result | x out | y out | sectnum out | kind |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| E1M1 | 25051 | 37832 | -28672 | 135 | 0 | 0 | 128 | 1024 | 1024 | 0x00010001 | 3 | 0 | 25051 | 37832 | 135 | zero vector |
| E1M1 | 25051 | 37832 | -28672 | -1 | 16384 | 16384 | 128 | 1024 | 1024 | 0x00010001 | 3 | 0 | 25051 | 37832 | -1 | sector -1 |
| E1M1 | 25051 | 37832 | -28672 | 135 | 16383 | 16383 | 128 | 1024 | 1024 | 0x00010001 | 3 | 0 | 25051 | 37832 | 135 | sub-unit vector |
| E1M1 | 25051 | 37832 | -28672 | 135 | -1 | -1 | 128 | 1024 | 1024 | 0x00010001 | 3 | 0 | 25050 | 37831 | 135 | sub-unit negative vector |
| E1M1 | -4068 | 33964 | -18405 | 150 | 126694 | 76096 | 96 | 256 | 4096 | 0x00000000 | 3 | 0 | -4061 | 33968 | -1 | no hit, sector lost, goal reached |
| E1M1 | 7827 | 20429 | 9472 | 122 | -255760 | 57424 | 164 | 8192 | 1024 | 0x00010001 | 1 | 0 | 7811 | 20432 | -1 | no hit, sector lost, goal reached |
| E1M1 | 15167 | 34283 | -32998 | -1 | 12974625 | 5280480 | 64 | 2048 | 256 | 0x00000001 | 3 | 0 | 15167 | 34283 | -1 | no hit, sector lost, not moved |
| E1M1 | -7571 | 37638 | -20480 | -1 | -6392 | 32138 | 128 | 8192 | 1024 | 0x01000040 | 1 | 0 | -7571 | 37638 | -1 | no hit, sector lost, not moved |
| E1M1 | 16409 | 27885 | -12028 | 60 | -17783700 | 2917200 | 64 | 256 | 0 | 0x01000001 | 3 | 0 | 15323 | 28063 | 123 | no hit, new sector, goal reached |
| E1M1 | 17575 | 28634 | -45056 | 132 | -4254500 | -7000500 | 164 | 4096 | 8192 | 0x01000040 | 1 | 0 | 17315 | 28206 | 131 | no hit, new sector, goal reached |
| E1M1 | 2664 | 33910 | -45055 | 120 | 14455680 | 6196800 | 0 | 0 | 256 | 0x00010001 | 3 | 0 | 3546 | 34288 | 120 | no hit, same sector, goal reached |
| E1M1 | 17207 | 32516 | -21248 | 81 | 2810 | -32646 | 320 | 256 | 0 | 0x00000001 | 1 | 0 | 17207 | 32514 | 81 | no hit, same sector, goal reached |
| E1M1 | 5577 | 30192 | -25088 | 70 | 15156000 | 6223000 | 64 | 0 | 256 | 0x00010001 | 3 | 49269 | 6501 | 30463 | -1 | hit face sprite, sector lost, stopped short |
| E1M1 | -9209 | 27703 | -27519 | 38 | 2534400 | 17843100 | 64 | 4096 | 4096 | 0x01000001 | 1 | 49209 | -9154 | 28095 | -1 | hit face sprite, sector lost, stopped short |
| E1M1 | 21257 | 21784 | 385 | 43 | -1754300 | 17278000 | 64 | 256 | 1024 | 0x01000001 | 3 | 49708 | 21149 | 22591 | 61 | hit face sprite, new sector, stopped short |
| E1M1 | 5261 | 29931 | -25344 | 69 | -96911360 | 46841856 | 64 | 1024 | 8192 | 0x01000040 | 1 | 49376 | 4026 | 30527 | 120 | hit face sprite, new sector, stopped short |
| E1M1 | -13782 | 40816 | 8193 | 31 | 1451850 | 1982850 | 0 | 4096 | 256 | 0x01000001 | 3 | 49694 | -13694 | 40831 | 31 | hit face sprite, same sector, stopped short |
| E1M1 | 18572 | 24811 | -15436 | 98 | -6564800 | 11344000 | 128 | 0 | 4096 | 0x01000001 | 1 | 49365 | 18560 | 24831 | 98 | hit face sprite, same sector, stopped short |
| E1M1 | 5044 | 47524 | 12287 | 65 | 12976800 | 1843200 | 32 | 4096 | 1024 | 0x01000001 | 3 | 49189 | 5495 | 47975 | -1 | hit wall sprite, sector lost, stopped short |
| E1M1 | 2507 | 44546 | 12289 | 65 | 8892800 | 2256240 | 32 | 0 | 1024 | 0x00010001 | 1 | 49190 | 2507 | 44546 | -1 | hit wall sprite, sector lost, not moved |
| E1M1 | 12197 | 37453 | -46176 | 90 | -19390800 | -3241200 | 164 | 256 | 256 | 0x01000001 | 3 | 49608 | 11863 | 37259 | 25 | hit wall sprite, new sector, stopped short |
| E6M4 | 5572 | 24438 | -40236 | 147 | 10346050 | 2523950 | 32 | 1024 | 1024 | 0x01000001 | 1 | 49278 | 5609 | 24447 | 148 | hit wall sprite, new sector, stopped short |
| E1M1 | 5545 | 28553 | -22640 | 58 | 2477160 | 2387700 | 128 | 256 | 1024 | 0x01000001 | 3 | 49576 | 5695 | 28575 | 58 | hit wall sprite, same sector, stopped short |
| E1M1 | 9061 | 47985 | 10599 | 65 | 5324200 | -2129050 | 164 | 1024 | 0 | 0x01000001 | 1 | 49587 | 9094 | 47972 | 65 | hit wall sprite, same sector, stopped short |
| E2M5 | 1936 | -2576 | -4002 | 119 | 731533 | 0 | 164 | 2048 | 0 | 0x01000040 | 1 | 49820 | 1936 | -2576 | 119 | hit wall sprite, same sector, not moved |
| E2M5 | -32316 | -10166 | 25300 | 528 | 12494400 | 3958400 | 128 | 4096 | 1024 | 0x01000001 | 3 | 49611 | -32091 | -9925 | -1 | hit floor sprite, sector lost, stopped short |
| E2M5 | -32593 | -10223 | 21505 | 528 | 12516480 | -9523200 | 128 | 1024 | 4096 | 0x01000001 | 1 | 49609 | -32091 | -10606 | -1 | hit floor sprite, sector lost, stopped short |
| E1M1 | 6766 | 30745 | -25087 | 70 | 4713600 | -8626200 | 128 | 0 | 4096 | 0x00010001 | 3 | 49268 | 6821 | 30642 | 70 | hit floor sprite, same sector, stopped short |
| E1M1 | 9461 | 16900 | -14336 | 118 | 9041340 | 10288652 | 256 | 256 | 4096 | 0x00010001 | 1 | 49408 | 9831 | 17321 | 118 | hit floor sprite, same sector, stopped short |
| E1M1 | 1917 | 32123 | -43008 | 134 | 17056800 | 8002850 | 256 | 8192 | 256 | 0x01000040 | 3 | 34036 | 2303 | 32611 | -1 | hit wall, sector lost, stopped short |
| E1M1 | 7957 | 30681 | -14080 | 54 | -47010600 | 149992596 | 64 | 0 | 2048 | 0x00010001 | 1 | 33153 | 7937 | 30747 | -1 | hit wall, sector lost, stopped short |
| E1M1 | 11144 | 37148 | -13404 | 24 | -17719135 | -1415925 | 164 | 256 | 1024 | 0x00000000 | 3 | 32957 | 10173 | 37005 | 59 | hit wall, new sector, stopped short |
| E1M1 | 8448 | 11904 | -2048 | 142 | 40583168 | 50708480 | 32 | 0 | 0 | 0x00010001 | 1 | 33782 | 10471 | 14431 | 111 | hit wall, new sector, stopped short |
| E1M1 | 19775 | 31578 | -16988 | 128 | -7350000 | 23451000 | 64 | 256 | 4096 | 0x01000001 | 3 | 33988 | 19521 | 33009 | 128 | hit wall, same sector, stopped short |
| E1M1 | 9472 | 16896 | -12288 | 118 | 177522828 | -61065011 | 128 | 4096 | 1024 | 0x00010001 | 1 | 33831 | 10111 | 16676 | 118 | hit wall, same sector, stopped short |
| E1M1 | 8019 | 40401 | -14326 | 90 | 80806525 | -149073079 | 32 | 2048 | 1024 | 0x00000000 | 3 | 33554 | 8019 | 40401 | 90 | hit wall, same sector, not moved |
| E1M1 | 8737 | 12202 | -20276 | 141 | -2013725 | -21120155 | 128 | 0 | 8192 | 0x00000001 | 1 | 33790 | 8737 | 12202 | 141 | hit wall, same sector, not moved |
| E1M1 | 19809 | 34366 | -23033 | 66 | 395280 | -1925880 | 164 | 0 | 4096 | 0x01000001 | 3 | 0 | 19833 | 34248 | -1 | no hit, sector lost, goal reached |
| E1M1 | 256 | 39940 | -25600 | 19 | 49000 | -65645 | 32 | 8192 | 1024 | 0x00000000 | 1 | 0 | 258 | 39935 | -1 | no hit, sector lost, goal reached |
| E1M1 | 11520 | 23040 | 14048 | -1 | 766800 | -2817073 | 256 | 256 | 0 | 0x00000000 | 3 | 0 | 11520 | 23040 | -1 | no hit, sector lost, not moved |
| E1M1 | 16322 | 18437 | 22527 | -1 | 10492392 | 12238992 | 256 | 1024 | 4096 | 0x00010001 | 1 | 0 | 16322 | 18437 | -1 | no hit, sector lost, not moved |
| E1M1 | 1651 | 32214 | -26817 | 120 | 5537469 | -7661406 | 128 | 1024 | 256 | 0x00000001 | 3 | 0 | 1988 | 31746 | 134 | no hit, new sector, goal reached |
| E1M1 | 18432 | 22640 | -18386 | 39 | -8434811 | -2615228 | 256 | 256 | 2048 | 0x00000000 | 1 | 0 | 17917 | 22480 | 40 | no hit, new sector, goal reached |
| E1M1 | 13184 | 29184 | -25600 | 82 | -3201400 | -698200 | 96 | 1024 | 1024 | 0x00000001 | 3 | 0 | 12988 | 29141 | 82 | no hit, same sector, goal reached |
| E1M1 | -17462 | 40308 | -10096 | 31 | 648560 | 1681460 | 32 | 4096 | 4096 | 0x01000001 | 1 | 0 | -17423 | 40410 | 31 | no hit, same sector, goal reached |
| E1M1 | -2953 | 39877 | -20479 | 17 | 3132360 | 1423170 | 128 | 4096 | 1024 | 0x01000001 | 3 | 49185 | -2762 | 39935 | -1 | hit face sprite, sector lost, stopped short |
| E1M1 | 221 | 39891 | -24100 | 19 | 570960 | 800220 | 164 | 1024 | 1024 | 0x01000001 | 1 | 49184 | 227 | 39899 | -1 | hit face sprite, sector lost, stopped short |
| E1M1 | 11996 | 22161 | 14348 | 99 | -7746000 | 18069600 | 164 | 1024 | 1024 | 0x01000001 | 3 | 49552 | 11523 | 22747 | 122 | hit face sprite, new sector, stopped short |
| E1M1 | 21501 | 24571 | 5376 | 62 | 15429906 | 4320804 | 164 | 0 | 2048 | 0x01000040 | 1 | 49364 | 22306 | 24795 | 96 | hit face sprite, new sector, stopped short |
| E1M1 | 211 | 40538 | -30719 | 19 | 795300 | -10783740 | 32 | 1024 | 256 | 0x01000001 | 3 | 49184 | 259 | 40353 | 19 | hit face sprite, same sector, stopped short |
| E1M1 | -17036 | 38134 | 14192 | 31 | 2748240 | 5218560 | 0 | 4096 | 0 | 0x01000001 | 1 | 49327 | -16964 | 38271 | 31 | hit face sprite, same sector, stopped short |
| E6M4 | 6119 | 12689 | -47103 | 83 | 7661000 | 2901000 | 128 | 0 | 1024 | 0x01000001 | 3 | 49248 | 6181 | 12868 | -1 | hit wall sprite, sector lost, stopped short |
| E2M5 | 4416 | -11074 | -33680 | 710 | 13858800 | 13944000 | 64 | 256 | 4096 | 0x01000001 | 3 | 49821 | 5261 | -10410 | 705 | hit wall sprite, new sector, stopped short |
| E1M1 | 5697 | 47594 | 28673 | 65 | -9105600 | -1122800 | 64 | 1024 | 0 | 0x01000001 | 3 | 49189 | 5384 | 47281 | 65 | hit wall sprite, same sector, stopped short |
| E1M1 | 13056 | 45056 | 27392 | 65 | 26058418 | 37027125 | 128 | 0 | 8192 | 0x00010001 | 1 | 49255 | 14245 | 46746 | 65 | hit wall sprite, same sector, stopped short |
| E6M4 | 21297 | 9495 | -24276 | 171 | 9035040 | 1596000 | 128 | 1024 | 1024 | 0x00010001 | 3 | 49297 | 21541 | 9592 | -1 | hit floor sprite, sector lost, stopped short |
| E1M1 | 2604 | 34505 | -45055 | 120 | 19540800 | -2166000 | 256 | 256 | 256 | 0x00010001 | 3 | 49448 | 2889 | 34372 | 120 | hit floor sprite, same sector, stopped short |
| E1M1 | 8472 | 16896 | -12588 | 118 | 19576800 | 1806000 | 164 | 256 | 4096 | 0x00010001 | 1 | 49409 | 9102 | 16954 | 118 | hit floor sprite, same sector, stopped short |
| E1M1 | 62571 | 63757 | 4019 | 107 | 8749056 | 22708224 | 32 | 0 | 1024 | 0x00010001 | 3 | 33718 | 63557 | 63839 | -1 | hit wall, sector lost, stopped short |
| E1M1 | 10559 | 17805 | -12287 | 118 | -118559520 | -140904640 | 320 | 8192 | 0 | 0x00000000 | 1 | 33833 | 10497 | 17731 | -1 | hit wall, sector lost, stopped short |
| E1M1 | 12032 | 36868 | 13312 | 65 | -9170922 | -9341109 | 320 | 1024 | 2048 | 0x00010001 | 3 | 33181 | 11969 | 36297 | 59 | hit wall, new sector, stopped short |
| E1M1 | 7366 | 31655 | -52080 | 87 | 15572400 | -12000000 | 164 | 4096 | 0 | 0x00010001 | 1 | 33473 | 8033 | 31141 | 85 | hit wall, new sector, stopped short |
| E1M1 | -1178 | 28171 | -41729 | 26 | 0 | 51987546 | 128 | 1024 | 8192 | 0x00010001 | 3 | 34241 | -1178 | 28383 | 26 | hit wall, same sector, stopped short |
| E1M1 | 256 | 39940 | -25600 | 19 | 0 | -374040 | 128 | 0 | 256 | 0x00010001 | 1 | 32793 | 256 | 39937 | 19 | hit wall, same sector, stopped short |
| E1M1 | 9727 | 35438 | -8774 | 44 | 95966676 | 33342777 | 0 | 256 | 256 | 0x00000000 | 3 | 33085 | 9727 | 35438 | 44 | hit wall, same sector, not moved |
| E1M1 | 9984 | 19072 | -12288 | 114 | 1752615 | -21932533 | 96 | 256 | 8192 | 0x00000001 | 1 | 33802 | 9984 | 19072 | 114 | hit wall, same sector, not moved |
| E2M5 | -32270 | -26799 | 24575 | 577 | -7667712 | 9748480 | 164 | 4096 | 256 | 0x00010001 | 3 | 0 | -32738 | -26204 | -1 | no hit, sector lost, goal reached |
| E2M5 | 26188 | 2580 | 3328 | 347 | 3751431 | 8605314 | 96 | 8192 | 4096 | 0x00010001 | 1 | 0 | 26416 | 3105 | -1 | no hit, sector lost, goal reached |
| E2M5 | -1876 | -10481 | -12288 | -1 | -1179200 | -3057200 | 320 | 8192 | 1024 | 0x00000000 | 3 | 0 | -1876 | -10481 | -1 | no hit, sector lost, not moved |
| E2M5 | -9344 | -25216 | 16384 | -1 | -1008600 | 3117600 | 32 | 1024 | 4096 | 0x00010001 | 1 | 0 | -9344 | -25216 | -1 | no hit, sector lost, not moved |
| E2M5 | -11355 | -14615 | 6144 | 489 | -7743200 | 10575200 | 32 | 1024 | 256 | 0x01000001 | 3 | 0 | -11828 | -13970 | 492 | no hit, new sector, goal reached |
| E2M5 | 1430 | -3915 | 10040 | 38 | -71291572 | -77695392 | 320 | 0 | 4096 | 0x00000001 | 1 | 0 | -2922 | -8658 | 118 | no hit, new sector, goal reached |

## 6. `pushmove`

```
int32 pushmove(vec3 *pos, int16 *sectnum, int32 walldist,
               int32 ceildist, int32 flordist, uint32 cliptype)
```

Pushes a position out of walls that are closer than the wall distance (for
example after a sector has moved onto the body). Only walls push; sprites are
ignored (`sprmask` is unused). `pos.x`, `pos.y` and `*sectnum` may change;
`pos.z` never does. The oracle's function has an optional seventh argument
that the game never passes `[static]`; not specified. The game's wrapper
`pushmove_old` passes x, y, z separately.

### 6.1 Results

| Situation | Return | State |
|---|---|---|
| `*sectnum < 0` at entry | -1 | nothing changed |
| a pass (6.2) completes without any push | 0 | as left by earlier passes |
| `*sectnum` is negative at the start of a pass (the previous pass lost the sector) | 0 | position as pushed, `*sectnum = -1` |
| the 32nd push of the call has just been made | -1 | position as pushed; `*sectnum` not updated for that last push |

A return of 0 therefore does not mean "inside a sector": the caller must test
`*sectnum`.

### 6.2 Passes

The function makes passes until one completes without a push. Passes
alternate direction: the first is **forward**, the second **reverse**, and so
on. A counter of pushes starts at 32 for the whole call.

At the start of each pass a sector work list (`build-collision.md` 2.6) is
started with the current `*sectnum`. For each listed sector S, in list order,
a sequence of wall indices is visited (6.3). For each visited index w, with
P1, P2 of `wall[w]`, `dx = P2.x - P1.x`, `dy = P2.y - P1.y`:

1. The wall matters only when
   `clipinsidebox(pos.x, pos.y, w, walldist - 4) == 1` (contact with the
   centre in front; a result of 2 does not count).
2. It is **blocking** when `nextsector < 0` or it is masked
   (`cstat & wallmask != 0`); otherwise exactly when the curb rule (2.4)
   holds at the point K of the wall nearest to `pos`, computed with 32-bit
   wrapping arithmetic:

```
i = dx*(pos.x - P1.x) + dy*(pos.y - P1.y)
if i <= 0:  t = 0
else:       j = dx*dx + dy*dy;   t = 2^30 if i >= j else divscale(i, j, 30)
K = (P1.x + mulscale(dx, t, 30),  P1.y + mulscale(dy, t, 30))
blocking = curb(S, nextsector, K, pos.z, flordist, ceildist)
```

   (S is the listed sector being processed, also when w is not one of its
   own walls, see 6.3.)
3. A wall that matters and is not blocking appends its `nextsector` to the
   work list (if not already in it).
4. A blocking wall **pushes**:

```
ang  = getangle(dx, dy)
step = (sintable[(ang + 1024) & 2047] >> 11,  sintable[(ang + 512) & 2047] >> 11)
```

   The step is the wall's front-pointing normal scaled to about 8 units; the
   arithmetic shift rounds toward minus infinity, so components range over
   -8..8 and are not symmetric: a table value of -50 gives -1 while +50 gives
   0. The step is added
   to `pos.x`, `pos.y` repeatedly: after each of the first 15 additions
   `clipinsidebox(pos.x, pos.y, w, walldist - 4)` is evaluated and the
   pushing stops when it returns 0 (1 and 2 both continue); a 16th addition,
   if reached, is not followed by a test. Then the push counter is
   decremented: if it reaches 0 the function returns -1 at once. Otherwise
   `updatesector(pos.x, pos.y, sectnum)` is called and the pass continues
   with the next wall index, **with the same work list** (the list is not
   rebuilt when `*sectnum` changes, even to -1).

After a pass in which at least one push happened, another pass follows in
the opposite direction.

### 6.3 Wall indices visited per sector

| Pass | Indices, in this order |
|---|---|
| forward | `wallptr`, `wallptr + 1`, ..., `wallptr + wallnum - 1` |
| reverse | `wallptr + wallnum`, `wallptr + wallnum - 1`, ..., `wallptr + 1` |

The reverse sequence is shifted by one: it does **not** visit the sector's
first wall and it **does** visit index `wallptr + wallnum`, which is the
first wall of the next sector in the wall table, or, for the sector whose
walls are last in the table, the unused entry `wall[numwalls]`
(`build-collision.md` section 12 item 4). That entry is treated like any
wall: its points, `point2`, `nextsector` and `cstat` are read as stored. This
is what the oracle does and it is reproduced here because it changes results
in reverse passes.

## 7. `pushmove` vectors

Map state: `build-collision.md` 13.1.

| map | x | y | z | sectnum | walldist | ceildist | flordist | cliptype | result | x out | y out | sectnum out |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| E1M1 | 25051 | 37832 | -28672 | -1 | 128 | 1024 | 1024 | 0x00010001 | -1 | 25051 | 37832 | -1 |
| E1M1 | 7487 | 30650 | -23051 | 70 | 512 | 256 | 0 | 0x00010001 | -1 | 7295 | 30650 | 70 |
| E1M1 | 5120 | 20096 | -12288 | -1 | 320 | 256 | 256 | 0x01000040 | -1 | 5120 | 20096 | -1 |
| E1M1 | -4351 | 32767 | -768 | 144 | 32 | 0 | 256 | 0x00010001 | 0 | -4351 | 32735 | -1 |
| E1M1 | 21197 | 26560 | -2339 | 72 | 512 | 0 | 4096 | 0x01000040 | 0 | 20979 | 26263 | 71 |
| E1M1 | 13184 | 29184 | -25600 | 82 | 512 | 256 | 256 | 0x00000000 | 0 | 13184 | 29440 | 82 |
| E1M1 | 3584 | 38400 | 28672 | 65 | 128 | 4096 | 4096 | 0x00010001 | 0 | 3584 | 38400 | 65 |
| E1M1 | 9638 | 9821 | -2995 | 152 | 512 | 1024 | 0 | 0x00000000 | -1 | 9598 | 9469 | 152 |
| E1M1 | 24065 | 45220 | -12544 | -1 | 128 | 1024 | 1024 | 0x00000000 | -1 | 24065 | 45220 | -1 |
| E1M1 | 3300 | 37424 | 27903 | 65 | 512 | 256 | 4096 | 0x01000040 | 0 | 3428 | 37424 | -1 |
| E1M1 | 9808 | 36519 | -7168 | 50 | 256 | 256 | 0 | 0x00000000 | 0 | 9984 | 36519 | 55 |
| E1M1 | -3776 | 38541 | -45056 | 6 | 320 | 1024 | 0 | 0x01000040 | 0 | -3904 | 38541 | 6 |
| E1M1 | 14912 | 20608 | 7936 | 125 | 320 | 0 | 4096 | 0x01000040 | 0 | 14912 | 20608 | 125 |
| E3M3 | 60299 | -47995 | -1901 | 289 | 512 | 4096 | 256 | 0x00010001 | -1 | 60291 | -47747 | 289 |
| E2M5 | 4875 | -27839 | 36448 | -1 | 128 | 256 | 4096 | 0x00000000 | -1 | 4875 | -27839 | -1 |
| E2M5 | -27396 | -18962 | 8192 | 672 | 128 | 256 | 4096 | 0x01000040 | 0 | -27396 | -19074 | -1 |
| E2M5 | -11022 | 2830 | 2798 | 473 | 256 | 256 | 4096 | 0x00010001 | 0 | -11136 | 2749 | 488 |
| E2M5 | -6672 | -5748 | 88137 | 741 | 512 | 4096 | 4096 | 0x00010001 | 0 | -6672 | -5380 | 741 |
| E2M5 | -23034 | -6531 | 90524 | 724 | 256 | 256 | 0 | 0x00010001 | 0 | -23034 | -6531 | 724 |
| E6M4 | 14336 | 36352 | 7936 | 269 | 512 | 1024 | 256 | 0x00010001 | -1 | 14336 | 36288 | 269 |
| E1M1 | -896 | 33728 | -40960 | -1 | 128 | 0 | 4096 | 0x00000000 | -1 | -896 | 33728 | -1 |
| E1M1 | 63693 | 64554 | -624 | 104 | 128 | 4096 | 4096 | 0x00010001 | 0 | 63725 | 64702 | -1 |
| E1M1 | 9792 | 36096 | -6144 | 50 | 512 | 0 | 256 | 0x00000000 | 0 | 10368 | 36096 | 55 |
| E1M1 | 7851 | 20616 | 11461 | 122 | 164 | 4096 | 4096 | 0x00000000 | 0 | 7851 | 20640 | 122 |
| E1M1 | 2048 | 46976 | 12768 | 16 | 32 | 4096 | 256 | 0x00000000 | 0 | 2048 | 46976 | 16 |
| E3M3 | 60232 | -47302 | 14080 | 289 | 512 | 256 | 1024 | 0x00000000 | -1 | 60232 | -47614 | 289 |
| E3M3 | 63235 | -54137 | 80704 | -1 | 256 | 1024 | 256 | 0x00000000 | -1 | 63235 | -54137 | -1 |
| E3M3 | 71080 | -52220 | 73787 | 117 | 128 | 0 | 0 | 0x00010001 | 0 | 71040 | -52220 | -1 |
| E3M3 | 78745 | -76657 | 135424 | 189 | 512 | 1024 | 0 | 0x00000000 | 0 | 78745 | -76801 | 191 |
| E3M3 | 64630 | -47326 | 90112 | 118 | 164 | 4096 | 1024 | 0x00010001 | 0 | 64678 | -47326 | 118 |
| E3M3 | 81422 | -56616 | 96301 | 148 | 164 | 4096 | 0 | 0x01000040 | 0 | 81422 | -56616 | 148 |
| E6M4 | 52480 | 37376 | 31232 | 315 | 320 | 0 | 1024 | 0x01000040 | -1 | 52416 | 37376 | 315 |
| E1M1 | 33027 | 27399 | 20480 | -1 | 256 | 1024 | 256 | 0x00000000 | -1 | 33027 | 27399 | -1 |
| E1M1 | 62843 | 64626 | -3695 | 106 | 512 | 256 | 1024 | 0x00010001 | 0 | 62467 | 64724 | -1 |
| E1M1 | 12727 | 37158 | -14929 | 25 | 512 | 1024 | 256 | 0x00010001 | 0 | 12503 | 36934 | 59 |
| E1M1 | -7020 | 36667 | -2816 | 8 | 128 | 256 | 4096 | 0x00010001 | 0 | -7020 | 36739 | 8 |
| E1M1 | -2044 | 37894 | -6144 | 34 | 164 | 0 | 1024 | 0x00010001 | 0 | -2044 | 37894 | 34 |
| E3M3 | 91020 | -41588 | 34177 | 297 | 320 | 1024 | 4096 | 0x00010001 | -1 | 90820 | -41788 | 297 |
| E6M4 | -1024 | 34112 | -25088 | -1 | 32 | 256 | 4096 | 0x00000000 | -1 | -1024 | 34112 | -1 |
| E6M4 | -5119 | 33128 | -25903 | 111 | 164 | 4096 | 0 | 0x00010001 | 0 | -5119 | 33120 | -1 |
| E6M4 | 1536 | 17409 | -37148 | 53 | 128 | 1024 | 256 | 0x00010001 | 0 | 1536 | 17537 | 52 |
| E6M4 | 54319 | 40710 | 7838 | 311 | 256 | 1024 | 1024 | 0x01000040 | 0 | 54271 | 40702 | 311 |
| E6M4 | 61072 | 42156 | 28671 | 249 | 256 | 1024 | 256 | 0x00000000 | 0 | 61072 | 42156 | 249 |
| E3M3 | 60066 | -47807 | 5888 | 289 | 512 | 0 | 256 | 0x01000040 | -1 | 60066 | -47743 | 289 |
| E1M1 | 24752 | 32011 | -26368 | -1 | 64 | 1024 | 0 | 0x00010001 | -1 | 24752 | 32011 | -1 |
| E1M1 | -8615 | 38474 | -10240 | 12 | 128 | 1024 | 1024 | 0x00010001 | 0 | -8575 | 38474 | -1 |
| E1M1 | 8429 | 10826 | -51557 | 154 | 320 | 0 | 0 | 0x00010001 | 0 | 8253 | 10760 | 111 |
| E1M1 | -3197 | 38049 | -17798 | 34 | 320 | 1024 | 256 | 0x00000000 | 0 | -3005 | 38049 | 34 |
