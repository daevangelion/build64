# Build API: `hitscan`, `cansee`, `neartag` (Blood level)

Part of `build-collision.md`; its conventions (sections 2 to 4: wrapping
arithmetic, clip masks, sector work list, sprite geometry, the ray and
segment intersection helpers) apply here. Every rule in this file is
`[oracle harness]` in the sense of that file's introduction unless marked
otherwise.

## 1. `hitscan`

```
typedef struct { int32 x, y, z; int16 sprite, wall, sect; } hitdata_t;

int32 hitscan(const vec3 *sv, int16 sectnum, int32 vx, int32 vy, int32 vz,
              hitdata_t *hit, uint32 cliptype)

extern vec2 hitscangoal;      /* default (536870911, 536870911) = 2^29 - 1 */
```

Casts a ray from `sv` (which should be in `sectnum`; not checked) in
direction (vx, vy, vz) and reports the nearest wall, floor, ceiling or
eligible sprite. The direction is not normalised and gives no range limit by
itself: points on the ray are `sv + t*(vx, vy, vz)`. Nothing in the world is
modified.

Precondition: `vx*vx + vy*vy < 2^31` (`build-collision.md` 2.2).

### 1.1 Distance and the goal

The **distance** of a point p is its Manhattan distance from `sv` in the
plane: `M(p) = abs(p.x - sv.x) + abs(p.y - sv.y)`. Height plays no part.

The hit record always holds a "best point so far". It starts at the global
`hitscangoal`, so nothing farther from `sv` (in M) than the goal point can be
reported; with the default goal that is no limit in practice. The game sets
`hitscangoal` to a point at its weapon's range before some calls and restores
(536870911, 536870911) afterwards; one of its code paths restores (33554431,
33554431) instead `[static]`, which is why the goal is an input of every
vector.

### 1.2 Results

- Always first: `hit.sect = hit.wall = hit.sprite = -1`.
- `sectnum < 0`: return -1; `hit.x`, `hit.y`, `hit.z` are **not written**.
- Otherwise the function returns 0, whatever was or was not hit, and
  `hit.x`, `hit.y` start as `hitscangoal`. `hit.z` is written only when
  something is hit.
- Nothing hit: `sect = wall = sprite = -1`, `x`, `y` = goal, `z` untouched.
- Each accepted candidate (below) overwrites the whole record at once:

| Hit | `sect` | `wall` | `sprite` | `x, y, z` |
|---|---|---|---|---|
| floor or ceiling of sector S | S | -1 | -1 | point on the surface |
| wall w, reached while scanning sector S | S | w | -1 | intersection point |
| sprite i in sector S's chain | S | -1 | i | intersection point |

### 1.3 Order of examination

A sector work list (`build-collision.md` 2.6) starts with `sectnum`. For each
listed sector S, in list order:

1. the ceiling of S (1.4, `how = -1`);
2. the floor of S (1.4, `how = +1`);
3. the walls of S in order (1.5);
4. if `sprmask != 0`: the sprites of S in chain order (1.6).

Every acceptance test compares against the hit record as it stands at that
moment, so the order is part of the result.

### 1.4 Floor and ceiling of S

Let `stat`, `heinum`, `zf` be the surface's stat, slope and flat height.

**Flat surface** (`stat & 2 == 0`). A candidate exists when

- `how*vz > 0` (the ray goes toward the surface: down for the floor, up for
  the ceiling), and
- `how*sv.z <= how*zf` (the start is not beyond the surface), and
- with `i = zf - sv.z`: `(abs(i) >> 1) < abs(vz)`.

Then `t = divscale(i, vz, 30)` and the point is
`(sv.x + mulscale(vx, t, 30), sv.y + mulscale(vy, t, 30), zf)`.

**Sloped surface** (`stat & 2` set). With P1 = (wx, wy) and (dx, dy) of the
first wall of S:

```
r = ksqrt(hyp2(dx, dy))               (r == 0: see below)
q = divscale(heinum, r, 15)
ex = dx*q;  ey = dy*q                 (wrapping)
j = (vz << 8) - dmulscale(ex, vy, -ey, vx, 15)
i = ((zf - sv.z) << 8) + dmulscale(ex, sv.y - wy, -ey, sv.x - wx, 15)
```

A candidate exists when `j != 0`, `i` and `j` do not have different signs
(`build-collision.md` 2.2), and `(abs(i) >> 1) < abs(j)`. Then
`t = divscale(i, j, 30)` and the point is
`(sv.x + mulscale(vx, t, 30), sv.y + mulscale(vy, t, 30), sv.z + mulscale(vz, t, 30))`.
There is no `how` test for sloped surfaces: a sloped floor can be hit by a
rising ray and from below.

If `r == 0` (first wall of zero length) when a sloped surface is examined,
the rest of sector S is abandoned at that point: for a sloped ceiling nothing
of S is examined (no floor, walls or sprites); for a flat ceiling and a
sloped floor the ceiling has been examined normally and the floor, walls and
sprites are skipped. The work list continues with the next sector. `[static]`
(no such sector exists in Blood's maps).

**Acceptance** (both kinds): the candidate point p is accepted when
`M(p) < M(hit)` (strictly nearer) and `inside(p.x, p.y, S) == 1`.

The condition on `i` limits floor and ceiling hits to `t < 2`: a surface more
than two direction lengths away along the ray is not found. The game scales
its directions so that this is far (`vz` is passed pre-multiplied by 16)
`[static]`.

### 1.5 Walls of S

For each wall w with points P1, P2, in order; the first failing step ends the
wall:

1. Facing: skip when `(P1.x - sv.x)*(P2.y - sv.y) < (P2.x - sv.x)*(P1.y - sv.y)`
   (two wrapping products).
2. Ray intersection (`build-collision.md` 4.2) of `sv`, (vx, vy, vz) with the
   segment P1 to P2; skip when there is none. Let I be the point.
3. Skip when `M(I) >= M(hit)` (not strictly nearer).
4. If `nextsector < 0` or the wall is masked (`cstat & wallmask`): **hit**
   (S, w, -1, I).
5. Otherwise let `(cz, fz) = getzsofslope(nextsector, I.x, I.y)`. If
   `I.z <= cz` or `I.z >= fz`: **hit** (S, w, -1, I).
6. Otherwise the ray passes into the neighbour: `nextsector` is appended to
   the work list if it is not in it.

Notes: a wall hit is not tested against S's own floor and ceiling heights.
Step 3 comes before step 6: a portal crossed beyond the current best point
does not extend the work list.

### 1.6 Sprites of S

Each eligible sprite (`cstat & sprmask != 0`) in chain order, by alignment:

**Face sprite (0).** The face test of section 4 with origin `sv`, direction
(vx, vy, vz), best point (`hit.x`, `hit.y`) and `e = 0`. If it succeeds:
**hit** (S, -1, i, point).

**Wall sprite (16).** With E1, E2 (`build-collision.md` 3.2):

1. If the sprite is one-sided (`cstat & 64`): skip when
   `(E1.x - sv.x)*(E2.y - sv.y) < (E2.x - sv.x)*(E1.y - sv.y)`.
2. Ray intersection with the segment E1 to E2; skip when none. Point I.
3. Skip when `M(I) > M(hit)`. (Equal distance is **not** skipped.)
4. **Hit** (S, -1, i, I) when `ztop < I.z < zbot` (both strict).

**Floor sprite (32).**

1. Skip when `vz == 0`, or when `p.z - sv.z` and `vz` have different signs.
   (`p.z == sv.z` passes with `vz > 0` and fails with `vz < 0`.)
2. One-sided (`cstat & 64`): skip when `(sv.z > p.z)` equals
   `(cstat & 8 == 0)`.
3. `I = (sv.x + scale(p.z - sv.z, vx, vz), sv.y + scale(p.z - sv.z, vy, vz), p.z)`.
4. Skip when `M(I) > M(hit)`.
5. **Hit** (S, -1, i, I) when
   `quad(Q0 - I, Q1 - I, Q2 - I, Q3 - I) == 1` (`build-collision.md` 3.3,
   3.4; corners not enlarged).

Floor sprites have no `t < 2` limit.

### 1.7 Tie-breaking summary

| Candidate | Replaces the current best when |
|---|---|
| floor, ceiling | strictly nearer |
| wall | strictly nearer |
| face sprite | nearer **or equal** |
| wall sprite | nearer **or equal** |
| floor sprite | nearer **or equal** |

With equal M the object examined later wins if it is a sprite; a wall or a
surface never displaces an equal earlier hit. Within one sector sprites come
after walls, so a sprite standing exactly at a wall hit point takes the hit.

### 1.8 Vectors

Map state: `build-collision.md` 13.1. `-` = not written by the call. The
"kind" column is a reading aid: what was hit (walls: `solid` = one-sided,
`portal` = two-sided wall that stopped the ray).

| map | x | y | z | sectnum | vx | vy | vz | cliptype | goal.x | goal.y | result | sect | wall | sprite | hit.x | hit.y | hit.z | kind |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| E1M1 | 25051 | 37832 | -28672 | -1 | 16384 | 0 | 0 | 0x01000040 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sector -1 |
| E1M1 | 25051 | 37832 | -28672 | 135 | 0 | 0 | 0 | 0x01000040 | 536870911 | 536870911 | 0 | -1 | -1 | -1 | 536870911 | 536870911 | - | zero direction |
| E1M1 | 25051 | 37832 | -28672 | 135 | 0 | 0 | 16384 | 0x01000040 | 536870911 | 536870911 | 0 | 135 | -1 | -1 | 25051 | 37832 | -12288 | vertical down |
| E1M1 | 25051 | 37832 | -28672 | 135 | 0 | 0 | -16384 | 0x01000040 | 536870911 | 536870911 | 0 | 135 | -1 | -1 | 25051 | 37832 | -45056 | vertical up |
| E1M1 | -6997 | 37274 | -35625 | -1 | 13868 | -8722 | 16 | 0x01000040 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sectnum < 0 |
| E1M1 | -5754 | 37216 | -43013 | 7 | -8582 | 1696 | 91488 | 0x10000040 | -4757 | 36498 | 0 | -1 | -1 | -1 | -4757 | 36498 | - | nothing hit |
| E1M1 | 18176 | 32768 | -20480 | 88 | -14679 | -7276 | 1048576 | 0x00000000 | 536870911 | 536870911 | 0 | 88 | -1 | -1 | 18176 | 32768 | -20480 | flat floor or ceiling |
| E1M1 | 29307 | 32254 | 18432 | 138 | -13038 | 9920 | 113888 | 0x01000040 | 536870911 | 536870911 | 0 | 138 | -1 | -1 | 29072 | 32432 | 20480 | floor or ceiling of a sloped sector |
| E1M1 | 23836 | 31771 | -12385 | 66 | 400 | -766 | 0 | 0x01000001 | 536870911 | 536870911 | 0 | 66 | -1 | 535 | 23868 | 31709 | -12385 | face sprite |
| E1M1 | 6442 | 31171 | -20597 | 87 | 2493 | -191 | 500 | 0x01000001 | 536870911 | 536870911 | 0 | 85 | -1 | 136 | 8935 | 30980 | -20097 | wall sprite |
| E1M1 | 7417 | 30574 | -24528 | 70 | -65 | 88 | 4000 | 0x00010000 | 536870911 | 536870911 | 0 | 70 | -1 | 116 | 7385 | 30618 | -22528 | floor sprite |
| E1M1 | 8898 | 30886 | -16095 | 85 | 37 | 94 | -4000 | 0x01000000 | 536870911 | 536870911 | 0 | 85 | 699 | -1 | 9739 | 33023 | -107074 | two-sided wall |
| E1M1 | 780 | 39335 | -30219 | 19 | -521 | 602 | -500 | 0x01000000 | 536870911 | 536870911 | 0 | 14 | 112 | -1 | -6068 | 47247 | -36791 | one-sided wall |
| E1M1 | -2048 | 44800 | -22048 | -1 | -16241 | 2155 | 0 | 0x10000040 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sectnum < 0 |
| E1M1 | -3157 | 38905 | -8192 | 33 | 1014 | -138 | -4378 | 0x00000000 | -2650 | 38836 | 0 | -1 | -1 | -1 | -2650 | 38836 | - | nothing hit |
| E1M1 | 763 | 31982 | -26624 | 150 | -16377 | -452 | 187024 | 0x00010001 | 536870911 | 536870911 | 0 | 150 | -1 | -1 | -1390 | 31922 | -2048 | flat floor or ceiling |
| E1M1 | 14841 | 48241 | -25192 | 147 | -156 | 654 | -185600 | 0x01000040 | 536870911 | 536870911 | 0 | 147 | -1 | -1 | 14824 | 48310 | -45056 | floor or ceiling of a sloped sector |
| E1M1 | 32761 | 31644 | 16351 | 138 | 21 | 300 | 12000 | 0x01000000 | 536870911 | 536870911 | 0 | 138 | -1 | 340 | 32768 | 31744 | 20351 | face sprite |
| E1M1 | 3276 | 31383 | -37364 | 120 | -1226 | 524 | 1000 | 0x00010000 | 536870911 | 536870911 | 0 | 120 | -1 | 351 | 2563 | 31687 | -36783 | wall sprite |
| E1M1 | 3584 | 30720 | -43056 | 120 | -41 | -13 | -4000 | 0x01000000 | 536870911 | 536870911 | 0 | 120 | -1 | 297 | 3564 | 30714 | -45056 | floor sprite |
| E1M1 | 6487 | 30558 | -22527 | 70 | -67 | 115 | 1 | 0x00010040 | 536870911 | 536870911 | 0 | 87 | 731 | -1 | 5888 | 31586 | -22519 | two-sided wall |
| E1M1 | 14944 | 22720 | 0 | 125 | -832 | -598 | 1776 | 0x00000000 | 14528 | 22421 | 0 | 125 | 1200 | -1 | 14944 | 22720 | 0 | one-sided wall |
| E2M5 | -39927 | 14802 | 42752 | -1 | 24955 | -16681 | 11856 | 0x01000040 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sectnum < 0 |
| E2M5 | -62608 | 484 | 60673 | 327 | 34666 | -8243 | 0 | 0x01000040 | -62642 | 717 | 0 | -1 | -1 | -1 | -62642 | 717 | - | nothing hit |
| E2M5 | -8193 | -11194 | -31723 | 17 | -13760 | 8892 | -1048576 | 0x00000000 | 536870911 | 536870911 | 0 | 17 | -1 | -1 | -8315 | -11116 | -40960 | flat floor or ceiling |
| E2M5 | -14979 | 6162 | 1018 | 251 | 5519 | -15426 | 91712 | 0x01000040 | 536870911 | 536870911 | 0 | 252 | -1 | -1 | -14860 | 5828 | 3001 | floor or ceiling of a sloped sector |
| E2M5 | -48639 | -16725 | 48812 | 341 | 2 | -302 | 500 | 0x01000040 | 536870911 | 536870911 | 0 | 341 | -1 | 1109 | -48638 | -17023 | 49307 | face sprite |
| E2M5 | -11385 | -14531 | 6144 | 489 | 6639 | -14978 | -16 | 0x01000040 | 536870911 | 536870911 | 0 | 489 | -1 | 408 | -11270 | -14793 | 6143 | wall sprite |
| E2M5 | -9344 | -25216 | 8384 | 126 | 4 | 44 | 128000 | 0x00010000 | 536870911 | 536870911 | 0 | 126 | -1 | 117 | -9344 | -25214 | 16384 | floor sprite |
| E2M5 | -7916 | -10514 | -12800 | 78 | -296 | -730 | 0 | 0x01000040 | 536870911 | 536870911 | 0 | 78 | 451 | -1 | -8221 | -11264 | -12800 | two-sided wall |
| E2M5 | -5829 | -12802 | 14335 | 16 | 4900 | 15634 | 270 | 0x00000000 | 536870911 | 536870911 | 0 | 472 | 4040 | -1 | -5267 | -11009 | 14365 | one-sided wall |
| E1M1 | 2944 | 32256 | -45056 | -1 | 11370 | 11796 | 0 | 0x00000000 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sectnum < 0 |
| E1M1 | 19328 | 25088 | -256 | 97 | 1010 | 165 | 0 | 0x01000040 | 19530 | 25121 | 0 | -1 | -1 | -1 | 19530 | 25121 | - | nothing hit |
| E1M1 | 21824 | 20992 | -16384 | 130 | -4369 | -15790 | 4983 | 0x01000040 | 19640 | 13097 | 0 | 130 | -1 | -1 | 21824 | 20992 | -16384 | flat floor or ceiling |
| E1M1 | 8714 | 30935 | -27167 | 85 | -792 | 290 | 8000 | 0x01000001 | 536870911 | 536870911 | 0 | 87 | -1 | -1 | 7240 | 31474 | -12288 | floor or ceiling of a sloped sector |
| E1M1 | 24055 | 31213 | -14784 | 66 | -116 | 272 | 0 | 0x01000000 | 536870911 | 536870911 | 0 | 66 | -1 | 536 | 23938 | 31488 | -14784 | face sprite |
| E1M1 | 6685 | 48664 | 14336 | 65 | 1795 | 489 | -180768 | 0x01000040 | 536870911 | 536870911 | 0 | 65 | -1 | 436 | 6685 | 48664 | 14336 | wall sprite |
| E1M1 | 11855 | 30344 | -40961 | 80 | -137 | -437 | 16 | 0x01000040 | 536870911 | 536870911 | 0 | 80 | -1 | 328 | 11847 | 30317 | -40960 | floor sprite |
| E1M1 | 12681 | 33746 | 19532 | 82 | -669 | -446 | 500 | 0x01000001 | 536870911 | 536870911 | 0 | 82 | 675 | -1 | 10274 | 32141 | 21330 | two-sided wall |
| E1M1 | -7544 | 29989 | -24397 | 28 | 11640 | 731 | 0 | 0x10000040 | 33554431 | 33554431 | 0 | 150 | 1455 | -1 | 767 | 30510 | -24397 | one-sided wall |
| E3M3 | 81152 | -51456 | -65536 | -1 | -8192 | -9216 | 0 | 0x01000040 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sectnum < 0 |
| E3M3 | 77034 | -20068 | 96770 | 105 | -1152 | 1658 | -11006 | 0x00000000 | 75882 | -18410 | 0 | -1 | -1 | -1 | 75882 | -18410 | - | nothing hit |
| E3M3 | 55956 | -39984 | 16128 | 263 | -15817 | 4272 | -136320 | 0x10000040 | 536870911 | 536870911 | 0 | 277 | -1 | -1 | 53847 | -39415 | -2048 | flat floor or ceiling |
| E3M3 | 71958 | -53751 | 66824 | 120 | 9960 | -13008 | 7418 | 0x01000040 | 91878 | -79767 | 0 | 144 | -1 | -1 | 73630 | -55936 | 68069 | floor or ceiling of a sloped sector |
| E3M3 | 62635 | -52507 | 71041 | 117 | -957 | -2163 | 0 | 0x01000001 | 536870911 | 536870911 | 0 | 120 | -1 | 425 | 62312 | -53237 | 71041 | face sprite |
| E3M3 | 76388 | -76381 | 134608 | 251 | -15842 | -4175 | 0 | 0x00010001 | 44704 | -84731 | 0 | 254 | -1 | 198 | 74624 | -76846 | 134608 | wall sprite |
| E3M3 | 79071 | -44364 | 19648 | 15 | -211 | 360 | -8000 | 0x00010040 | 536870911 | 536870911 | 0 | 15 | -1 | 71 | 77743 | -42098 | -30720 | floor sprite |
| E3M3 | 81503 | -50701 | -55329 | 284 | -198 | 26 | 8000 | 0x01000000 | 536870911 | 536870911 | 0 | 308 | 2219 | -1 | 80160 | -50525 | -1093 | two-sided wall |
| E3M3 | 95232 | -78080 | 126464 | 238 | -14027 | -8466 | 3739 | 0x01000040 | 536870911 | 536870911 | 0 | 232 | 1604 | -1 | 91136 | -80553 | 127555 | one-sided wall |
| E1M1 | 5004 | 34406 | -33792 | -1 | 887 | -511 | 0 | 0x01000040 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sectnum < 0 |
| E1M1 | 7143 | 31295 | -20480 | 87 | -989 | -267 | -8756 | 0x10000040 | 6649 | 31162 | 0 | -1 | -1 | -1 | 6649 | 31162 | - | nothing hit |
| E1M1 | 19493 | 42737 | 28171 | 65 | -162 | 780 | 500 | 0x01000001 | 536870911 | 536870911 | 0 | 65 | -1 | -1 | 19330 | 43518 | 28672 | flat floor or ceiling |
| E1M1 | -256 | 44928 | -22048 | 20 | 28928 | -10624 | -1048576 | 0x01000040 | 536870911 | 536870911 | 0 | 100 | -1 | -1 | 378 | 44694 | -45056 | floor or ceiling of a sloped sector |
| E1M1 | -16131 | 39210 | 15883 | 31 | 768 | 217 | 500 | 0x01000000 | 536870911 | 536870911 | 0 | 31 | -1 | 364 | -15362 | 39427 | 16384 | face sprite |
| E1M1 | 11423 | 28668 | 2138 | 122 | -955 | -156 | 1 | 0x01000040 | 33554431 | 33554431 | 0 | 122 | -1 | 459 | 11423 | 28668 | 2138 | wall sprite |
| E1M1 | 21392 | 34019 | -28307 | 66 | 775 | 668 | -30848 | 0x00010001 | 536870911 | 536870911 | 0 | 66 | -1 | 504 | 21812 | 34381 | -45056 | floor sprite |
| E1M1 | 9848 | 20461 | 19804 | 57 | -251 | 836 | -16 | 0x01000040 | 536870911 | 536870911 | 0 | 122 | 1137 | -1 | 9534 | 21503 | 19784 | two-sided wall |
| E1M1 | -18207 | 39985 | -4096 | 31 | 1604 | -104 | 0 | 0x01000001 | 536870911 | 536870911 | 0 | 31 | 234 | -1 | -12545 | 39617 | -4096 | one-sided wall |
| E6M4 | 7424 | 9216 | -22528 | -1 | -13249 | 9638 | 87552 | 0x01000040 | 536870911 | 536870911 | -1 | -1 | -1 | -1 | - | - | - | sectnum < 0 |
| E6M4 | -51959 | 32701 | 36178 | 120 | 11370 | -11796 | -11275 | 0x10000040 | -49685 | 30342 | 0 | -1 | -1 | -1 | -49685 | 30342 | - | nothing hit |
| E6M4 | 61227 | 42363 | 23584 | 248 | -628 | -810 | 81024 | 0x01000040 | 536870911 | 536870911 | 0 | 248 | -1 | -1 | 61187 | 42312 | 28672 | flat floor or ceiling |
| E6M4 | -53237 | 39279 | 29985 | 126 | 512 | -887 | 177616 | 0x10000040 | 536870911 | 536870911 | 0 | 126 | -1 | -1 | -53147 | 39121 | 61440 | floor or ceiling of a sloped sector |
| E6M4 | -449 | 12250 | -32556 | 214 | -63 | 294 | -500 | 0x01000001 | 536870911 | 536870911 | 0 | 214 | -1 | 234 | -512 | 12544 | -33056 | face sprite |
| E6M4 | 8234 | 8225 | -23552 | 72 | -594 | -399 | 0 | 0x00010040 | 536870911 | 536870911 | 0 | 41 | -1 | 2 | 7936 | 8024 | -23552 | wall sprite |

## 2. `cansee`

```
int32 cansee(int32 x1, int32 y1, int32 z1, int16 sect1,
             int32 x2, int32 y2, int32 z2, int16 sect2)
```

Line of sight between two points through two-sided walls. Returns 1 or 0.
Nothing is modified. The oracle's function has a ninth, optional argument:
`wallmask`, the wall `cstat` mask that blocks sight. Its default is 32 (the
one-way wall bit) and the game never passes another value `[static]`;
build64's function takes eight arguments and uses `wallmask = 32`. The
vectors and call files carry the mask as a ninth input and include other
values to pin the rule; a replay must pass it through.

Rules:

1. A negative sector number for either end gives 0.
2. If `x1 == x2` and `y1 == y2`: the result is 1 when `sect1 == sect2`, else
   0. Heights are ignored.
3. Otherwise a flood from `sect1`: an ordered sector list without duplicates
   starting with `sect1`, processed in list order. Let
   `x21 = x2 - x1`, `y21 = y2 - y1`, `z21 = z2 - z1`. For each listed sector
   S and each of its walls in order, with P1, P2:

```
x31 = P1.x - x1;  y31 = P1.y - y1
x34 = P1.x - P2.x;  y34 = P1.y - P2.y
bot = y21*x34 - x21*y34
ta  = y21*x31 - x21*y31
tb  = y31*x34 - x31*y34
```

   The wall is **crossed** when `bot > 0`, `0 <= ta < bot` and
   `0 <= tb < bot` (wrapping products; the oracle tests `ta` and `tb` as
   unsigned values below `bot`, which is the same thing). Walls that are not
   crossed are ignored. For a crossed wall, in this order:

   - if `nextsector < 0` or `wall.cstat & wallmask != 0`: **return 0**;
   - `t = divscale(tb, bot, 24)`,
     `C = (x1 + mulscale(x21, t, 24), y1 + mulscale(y21, t, 24), z1 + mulscale(z21, t, 24))`;
   - `(cz, fz) = getzsofslope(S, C.x, C.y)`: if `C.z <= cz` or `C.z >= fz`:
     **return 0**;
   - `(cz, fz) = getzsofslope(nextsector, C.x, C.y)`: if `C.z <= cz` or
     `C.z >= fz`: **return 0**;
   - append `nextsector` to the list if it is not in it.
4. When the list is exhausted: 1 if `sect2` is in the list, else 0.

Notes:

- `bot > 0` selects walls the sight line leaves S through (front to back).
  `ta` is the position along the wall (P1 included, P2 excluded), `tb` the
  position along the sight line (point 1 included, point 2 excluded).
- The flood does not stop when `sect2` is reached. Every crossed wall of
  every reached sector must be passable, so a blocked crossing in any reached
  sector gives 0.
- Neither end point is tested against its own sector's floor or ceiling, and
  no `inside` test is made: the caller's sector numbers are trusted.
- Sprites never block sight.

| map | x1 | y1 | z1 | sect1 | x2 | y2 | z2 | sect2 | wallmask | result |
|---|---|---|---|---|---|---|---|---|---|---|
| E1M1 | 25051 | 37832 | -28672 | 135 | 25051 | 37832 | -23672 | 135 | 32 | 1 |
| E1M1 | 25051 | 37832 | -28672 | 135 | 25051 | 37832 | -28672 | 136 | 32 | 0 |
| E1M1 | 7813 | 28573 | -59648 | 122 | 14336 | 46080 | 12288 | 65 | 0 | 0 |
| E1M1 | 13646 | 27101 | -73795 | 122 | 8152 | 28695 | 6873 | 52 | 32 | 1 |
| E1M1 | 17024 | 26496 | -18688 | 132 | 6272 | 11776 | -1024 | 140 | 32 | 0 |
| E1M1 | 15928 | 19433 | 9688 | 124 | 15875 | 19881 | 22623 | 124 | 0 | 1 |
| E2M5 | -22573 | -17034 | 52738 | 69 | -21257 | -19706 | 839 | 551 | 32 | 0 |
| E2M5 | 512 | -12032 | -38752 | 472 | -292 | -12368 | 8793 | 472 | 64 | 1 |
| E1M1 | 20514 | 42612 | -57819 | 90 | 9734 | 35101 | -6144 | 55 | 32 | 0 |
| E1M1 | -1242 | 43350 | -13474 | 100 | -2515 | 45567 | -26325 | 100 | 32 | 1 |
| E3M3 | 91225 | -52350 | 89720 | 126 | 83428 | -33262 | 61391 | 54 | 32 | 0 |
| E3M3 | 58190 | -81341 | 99696 | 210 | 57477 | -82547 | 100282 | 210 | 64 | 1 |
| E1M1 | -8960 | 28928 | -2048 | 38 | -7609 | 27982 | -24232 | 38 | 64 | 0 |
| E1M1 | 15744 | 48640 | 25216 | 65 | 18270 | 45866 | 27648 | 65 | 1 | 1 |
| E6M4 | 14528 | 28161 | -55297 | 331 | 43122 | 38238 | 35308 | 323 | 32 | 0 |
| E6M4 | 9712 | 22616 | -37626 | 150 | 9712 | 22616 | -37646 | 150 | 32 | 1 |
| E1M1 | 15345 | 38242 | -34199 | 23 | 3071 | 38082 | -3662 | 65 | 32 | 0 |
| E1M1 | 16578 | 49016 | 14336 | 65 | 15998 | 47447 | 15130 | 65 | 1 | 1 |
| E1M1 | 2954 | 42561 | 28224 | 65 | 12452 | 36829 | -18175 | 59 | 32 | 0 |
| E1M1 | 24837 | 32144 | 20479 | 138 | 26026 | 31066 | 18219 | 138 | 32 | 1 |
| E2M5 | -20759 | -13302 | 57670 | 643 | 6460 | -6900 | -18762 | 361 | 0 | 0 |
| E2M5 | -22016 | 16128 | 31488 | 282 | -24013 | 18936 | -40461 | 280 | 32 | 1 |
| E1M1 | -19456 | 44032 | 8192 | 153 | -21249 | 45600 | 4195 | 153 | 64 | 0 |
| E1M1 | -2422 | 40059 | -12544 | 17 | -1208 | 40032 | -16482 | 18 | 32 | 1 |
| E3M3 | 81714 | -33337 | 72008 | 57 | 58470 | -48089 | 4096 | 276 | 32 | 0 |
| E3M3 | 76032 | -77184 | 132096 | 252 | 75842 | -78172 | 127743 | 253 | 32 | 1 |
| E1M1 | 764 | 35328 | -22528 | 150 | 12600 | 27058 | -34587 | 49 | 65 | 0 |
| E1M1 | 6685 | 48664 | 14336 | 65 | 7649 | 47827 | 11304 | 65 | 0 | 1 |
| E6M4 | 53816 | 37674 | 13196 | 311 | 55326 | 39147 | 4097 | 370 | 65 | 0 |
| E6M4 | -1262 | 30442 | -18720 | 142 | -2463 | 28184 | -19139 | 143 | 32 | 1 |
| E1M1 | -4074 | 38442 | -45056 | 6 | -2570 | 36431 | -27169 | 133 | 64 | 0 |
| E1M1 | 14414 | 38221 | -31224 | 23 | 12812 | 35917 | -25457 | 59 | 32 | 1 |
| E1M1 | 18434 | 24762 | -22547 | 98 | 21263 | 27214 | -13055 | 74 | 32 | 0 |
| E1M1 | 14144 | 48128 | 26624 | 145 | 14144 | 48128 | 26742 | 145 | 65 | 1 |
| E2M5 | 1625 | -12884 | -32379 | 710 | 3712 | -14332 | 8192 | 469 | 32 | 0 |
| E2M5 | -27008 | -5496 | 30405 | 138 | -31103 | -12904 | 16384 | 530 | 64 | 1 |
| E1M1 | -1292 | 39419 | -40960 | 32 | 16128 | 28416 | -10528 | 123 | 32 | 0 |
| E1M1 | 5892 | 29936 | -25600 | 69 | 5892 | 29936 | -25436 | 69 | 32 | 1 |
| E3M3 | 78844 | -36572 | -72959 | 29 | 65024 | -37888 | 69888 | 76 | 65 | 0 |
| E3M3 | 85951 | -35113 | 63324 | 39 | 84559 | -33334 | 74703 | 51 | 65 | 1 |
| E1M1 | 9340 | 34285 | 12544 | 44 | 17882 | 31745 | -26624 | 89 | 32 | 0 |
| E1M1 | 8418 | 30980 | -26624 | 85 | 11319 | 32055 | -41919 | 82 | 32 | 1 |
| E6M4 | 3873 | 39239 | -28672 | 348 | 18999 | 13667 | -41248 | 93 | 32 | 0 |
| E6M4 | -37666 | 29672 | 24832 | 241 | -38817 | 28287 | 8192 | 241 | 32 | 1 |
| E1M1 | 9578 | 33726 | -20481 | 86 | 15246 | 40997 | 24108 | 65 | 32 | 0 |
| E1M1 | 3571 | 22225 | -18432 | 58 | 5440 | 21968 | -30116 | 58 | 32 | 1 |
| E1M1 | 7296 | 30592 | 11264 | 54 | 6857 | 31624 | -36078 | 87 | 32 | 0 |
| E1M1 | 11226 | 37384 | -43142 | 90 | 11226 | 37384 | -42902 | 90 | 32 | 1 |

## 3. `neartag`

```
void neartag(int32 xs, int32 ys, int32 zs, int16 sectnum, int16 ange,
             int16 *neartagsector, int16 *neartagwall, int16 *neartagsprite,
             int32 *neartaghitdist, int32 neartagrange, uint8 tagsearch,
             int32 (*skip_sprite)(int32 spritenum) /* may be null */)
```

Finds the nearest tagged sector boundary, wall or sprite in front of a
point, for "use" actions. Not called by Blood's game code. Nothing is
modified.

`tagsearch` bits: 1 = a non-zero `lotag` counts as tagged; 2 = a non-zero
`hitag` counts as tagged; 4 = do not look at sprites. An object is **tagged**
when `(tagsearch & 1 and lotag != 0) or (tagsearch & 2 and hitag != 0)`.

```
c  = sintable[(ange + 512) & 2047];    s = sintable[ange & 2047]
vx = mulscale(c, neartagrange, 14);    vy = mulscale(s, neartagrange, 14)
E  = (xs + vx, ys + vy, 0)             (end of the search segment; its z starts at 0)
```

Outputs start as `neartagsector = neartagwall = neartagsprite = -1`,
`neartaghitdist = 0`. If `sectnum < 0` or `tagsearch & 3 == 0` the function
ends with those values.

A flood from `sectnum` (ordered sector list without duplicates, processed in
list order). For each listed sector S:

**Walls** in order, with P1, P2 and `n = nextsector`:

- `gs` = (`n >= 0` and sector n is tagged); `gw` = (the wall is tagged).
- Ignore the wall when neither `gs` nor `gw` holds and `n < 0`.
- Ignore the wall when
  `[[(P1.x - xs)*(P2.y - ys)]] < [[(P2.x - xs)*(P1.y - ys)]]`
  (exact 64-bit products here, unlike `hitscan`).
- Segment intersection (`build-collision.md` 4.3) of (xs, ys, zs)-E with
  P1-P2. If they intersect at I:
  - if `gs` or `gw`: when `gs`, `neartagsector = n`; when `gw`,
    `neartagwall = w`; `neartaghitdist = dmulscale(I.x - xs, c, I.y - ys, s, 14)`;
    and the search segment is shortened: `E = I`;
  - if `n >= 0`: append n to the list if it is not in it.

**Sprites** of S in chain order, unless `tagsearch & 4`: every sprite that is
tagged (any alignment, no `cstat` mask) and for which `skip_sprite` is null
or returns 0 is given the face test of section 4 with origin (xs, ys, zs),
direction (vx, vy, 0), best point E and `e = 1`. If it succeeds at point N:
`E = N`, `neartagsprite = i`,
`neartaghitdist = dmulscale(N.x - xs, c, N.y - ys, s, 14)`.

Notes:

- The outputs accumulate. A nearer find shortens the search and overwrites
  the distance, but does not reset the other outputs: after the call
  `neartagwall` may name a wall farther away than `neartagsprite`, and
  `neartagsector` may come from an earlier, farther wall than `neartagwall`.
- With direction z of 0 the face test requires `ztop <= zs <= zbot`.
- Precondition as for `hitscan`: `vx*vx + vy*vy < 2^31`.

| map | x | y | z | sectnum | ang | range | tagsearch | neartagsector | neartagwall | neartagsprite | neartaghitdist |
|---|---|---|---|---|---|---|---|---|---|---|---|
| E1M1 | 25051 | 37832 | -28672 | 135 | 0 | 1024 | 0 | -1 | -1 | -1 | 0 |
| E1M1 | 25051 | 37832 | -28672 | 135 | 0 | 1024 | 4 | -1 | -1 | -1 | 0 |
| E1M1 | 25051 | 37832 | -28672 | -1 | 0 | 1024 | 3 | -1 | -1 | -1 | 0 |
| E1M1 | 17874 | 43393 | 27266 | 65 | 1958 | 128 | 3 | -1 | -1 | -1 | 0 |
| E1M1 | 12272 | 30754 | -20655 | 80 | 772 | 2048 | 1 | -1 | -1 | 299 | 666 |
| E1M1 | 8960 | 28416 | 16128 | 122 | 2029 | 16384 | 7 | -1 | 1163 | -1 | 7435 |
| E1M1 | 7084 | 34185 | -37159 | 63 | 1548 | 512 | 3 | 87 | -1 | -1 | 393 |
| E1M1 | 14208 | 48320 | 18144 | 145 | 1501 | 1280 | 1 | 146 | -1 | 545 | 197 |
| E6M4 | 16542 | 30650 | 0 | 243 | 256 | 4096 | 7 | 281 | 1775 | -1 | 97 |
| E1M1 | 16384 | 37376 | -12288 | 59 | 1067 | 4096 | 1 | -1 | -1 | -1 | 0 |
| E1M1 | 6140 | 31630 | -21146 | 87 | 1446 | 1024 | 3 | -1 | -1 | 30 | 135 |
| E6M4 | 13697 | 18137 | -22528 | 228 | 1536 | 4096 | 3 | -1 | 146 | -1 | 1753 |
| E1M1 | 12416 | 37760 | -12544 | 90 | 1141 | 4096 | 1 | 25 | -1 | -1 | 1093 |
| E1M1 | 3545 | 34330 | -45055 | 120 | -5 | 16384 | 1 | 59 | -1 | 282 | 38 |
| E6M4 | 15819 | 30660 | -28928 | 243 | 833 | 512 | 7 | 281 | 1775 | -1 | 108 |
| E2M5 | -53504 | -21248 | 65536 | 346 | 2122 | 128 | 4 | -1 | -1 | -1 | 0 |
| E2M5 | 7424 | -34048 | 27104 | 465 | -52 | 4096 | 1 | -1 | -1 | 374 | 171 |
| E2M5 | -13643 | -110 | 23552 | 519 | 576 | 4096 | 1 | 50 | -1 | -1 | 1612 |
| E6M4 | 53748 | 40368 | 27552 | 311 | 140 | 1024 | 1 | 313 | -1 | 534 | 499 |
| E1M1 | 21432 | 20736 | -21062 | 129 | 1387 | 1280 | 3 | -1 | -1 | -1 | 0 |
| E1M1 | 10143 | 20050 | 21089 | 57 | 1734 | 4096 | 3 | -1 | -1 | 210 | 122 |
| E1M1 | -46 | 29728 | -10240 | 150 | 914 | 1280 | 7 | 26 | -1 | -1 | 64 |
| E3M3 | 58880 | -40700 | 6144 | 263 | 590 | 2048 | 7 | -1 | -1 | -1 | 0 |
| E3M3 | 79868 | -42866 | 85350 | 16 | 1446 | 1024 | 3 | -1 | -1 | 30 | 135 |
| E3M3 | 81351 | -54901 | 86996 | 258 | 1696 | 1280 | 7 | 257 | -1 | -1 | 1028 |
| E1M1 | 9784 | 9216 | -6554 | 152 | 96 | 2048 | 4 | -1 | -1 | -1 | 0 |
| E1M1 | 6162 | 21772 | -12555 | 58 | 1692 | 4096 | 3 | -1 | -1 | 399 | 2 |
| E1M1 | 7992 | 38144 | -21248 | 22 | 1668 | 512 | 5 | 59 | -1 | -1 | 0 |
| E6M4 | 24720 | 6748 | 1374 | 169 | 1046 | 512 | 1 | -1 | -1 | -1 | 0 |
| E6M4 | 25171 | 20104 | -42361 | 181 | 626 | 2048 | 3 | -1 | -1 | 745 | 708 |
| E6M4 | 53376 | 41600 | 34305 | 314 | 1501 | 1280 | 1 | 313 | -1 | -1 | 515 |
| E1M1 | 795 | 32542 | -32535 | 134 | 258 | 1280 | 3 | -1 | -1 | -1 | 0 |
| E1M1 | 10752 | 20224 | 21088 | 57 | 1087 | 2048 | 3 | -1 | -1 | 90 | 801 |
| E1M1 | 10291 | 37115 | -20480 | 59 | 644 | 128 | 7 | 24 | -1 | -1 | 4 |
| E1M1 | 18679 | 25074 | -13633 | 98 | 1279 | 512 | 1 | -1 | -1 | -1 | 0 |
| E1M1 | 2969 | 32003 | -14214 | 120 | 838 | 512 | 1 | -1 | -1 | 223 | 18 |
| E1M1 | 3591 | 38083 | 816 | 65 | 257 | 16384 | 5 | 146 | -1 | -1 | 12716 |
| E2M5 | -47983 | 826 | 55866 | 190 | 633 | 1280 | 4 | -1 | -1 | -1 | 0 |
| E2M5 | 448 | -10752 | -45056 | 708 | 1327 | 16384 | 3 | -1 | -1 | 650 | 5540 |
| E2M5 | -19968 | -13824 | 13824 | 512 | 1087 | 2048 | 3 | 510 | -1 | -1 | 521 |
| E1M1 | 9353 | 20061 | 21087 | 57 | 1826 | 4096 | 3 | -1 | -1 | -1 | 0 |
| E1M1 | -19935 | 38878 | 2578 | 31 | 1402 | 4096 | 1 | -1 | -1 | 51 | 450 |
| E1M1 | 10711 | 46319 | 25824 | 65 | 720 | 2048 | 1 | 146 | -1 | -1 | 976 |
| E3M3 | 82338 | -35729 | -21639 | 23 | 1673 | 1024 | 7 | -1 | -1 | -1 | 0 |
| E3M3 | 80454 | -54309 | 114559 | 301 | -47 | 512 | 3 | -1 | -1 | 37 | 177 |
| E3M3 | 67570 | -16756 | 104601 | 89 | 1344 | 4096 | 1 | 90 | -1 | -1 | 168 |
| E1M1 | 19847 | 32601 | -23680 | 128 | 1036 | 4096 | 0 | -1 | -1 | -1 | 0 |
| E1M1 | 3702 | 34351 | -44800 | 120 | 1605 | 16384 | 1 | -1 | -1 | 282 | 20 |

## 4. The face test

Shared by `hitscan` (face sprites) and `neartag` (all sprites). Inputs: an
origin O = (ox, oy, oz), a direction (vx, vy, vz), a sprite p, the current
best point B = (bx, by) and a tie flag `e` (0 or 1). The test fails or
succeeds with a point N. With `ztop`, `zbot` of `build-collision.md` 3.1 and
`sx`, `xr` the tile width and `xrepeat`:

```
topt = vx*(p.x - ox) + vy*(p.y - oy)          fail when topt <= 0
bot  = vx*vx + vy*vy                          fail when bot == 0
nz   = oz + scale(vz, topt, bot)              fail when nz < ztop or nz > zbot
topu = vx*(p.y - oy) - vy*(p.x - ox)
fx   = scale(vx, topu, bot);  fy = scale(vy, topu, bot)
w    = sx * xr
                                              fail when fx*fx + fy*fy > mulscale(w, w, 7)
nx   = ox + scale(vx, topt, bot);  ny = oy + scale(vy, topt, bot)
                                              fail when abs(nx - ox) + abs(ny - oy) + e
                                                        > abs(bx - ox) + abs(by - oy)
N = (nx, ny, nz)
```

The sprite is treated as an upright cylinder around its position: N is the
point of the ray nearest to the sprite's axis, the height test includes both
ends, and the radius test is `(distance of the ray from the axis)^2 <=
w^2/128`. With `e = 0` a point at equal distance replaces the best point;
with `e = 1` it must be strictly nearer.
