# Build API: sector queries and collision (Blood level)

Owner: ApiCollision (dirty side). Parts:

| File | Content |
|---|---|
| `build-collision.md` (this file) | scope, conventions, shared geometry, primitive helpers, `inside`, `updatesector`, `updatesectorz`, slope heights, `alignceilslope`/`alignflorslope`, `nextsectorneighborz`, `dragpoint`, `rotatepoint`, unknowns, fixture format |
| `build-collision-zrange.md` | `getzrange` |
| `build-collision-hitscan.md` | `hitscan`, `cansee`, `neartag` |
| `build-collision-clipmove.md` | `clipmove`, `pushmove` |

Tags: `[data]`, `[oracle harness]`, `[doc ...]`, `[static]`, `[n64]` as in
`docs/PROVENANCE.md` section 6. `[oracle harness]` means: measured by calling
the real functions of the oracle (NBlood 497385d, built for the host) on maps
loaded from the player's `BLOOD.RFF`, with a test program that lives in the
vault. On a **rule** (as opposed to a single number) the tag means more: the
rule was re-implemented from the text of these files as a checking program
(vault), and that program's results were compared with the oracle's over the
call sets of section 13, with no difference. Every rule in these four files
has been confirmed that way unless it is marked `[static]`; the tag is
written once per function rather than on every sentence.

## 1. Scope

These files specify, for the engine side of build64, the behaviour of the
Build API's sector-query and collision functions exactly as the oracle
performs them for Blood. The simulation is deterministic only if these
functions return the same integers as the oracle for the same world state and
arguments, so every rule below is an exact integer rule: which products wrap
at 32 bits, which divisions truncate, which comparisons are strict, and in
which order candidates are visited.

### 1.1 The compatibility level

The oracle's engine implements several behaviour levels of the Build engine
and the game chooses one at start-up. For Blood the oracle selects the level
that reproduces the Build engine revision of 25 September 1996 (the revision
Blood 1.21 was built on) `[static]`. Everything in these files describes that
level, called **the Blood level** here. The harness sets the same level before
any call `[oracle harness]`. For orientation only, the Blood level differs
from the oracle's default (modern) level in these ways `[static]`; none of the
default-level behaviour is to be implemented:

| Area | Blood level (specified here) | Default level (not used) |
|---|---|---|
| `inside` | one crossing-parity test; points on vertices or edges get whatever the parity rule gives | two shifted parity tests and a special case for points on a vertex |
| `updatesector`, `updatesectorz` | current sector, then its neighbours in wall order, then every sector from the highest index down | breadth-first search by distance from the current sector |
| slope heights | quotient computed directly | an extra halving and doubling step |
| ray and segment intersection | 32-bit wrapping products; parallel lines never intersect | 64-bit products; collinear overlap reported |
| squared lengths in `clipmove` and slope `hitscan` | reduced to 32 bits | kept in 64 bits |
| `clipmove` curb rule | fixed 256-unit step threshold, heights of both sectors taken at one point | several extra conditions on sector heights |
| `clipmove` offsets and passes | full wall distance always; no extra pass that nudges the start position out of clip lines | half distance in some cases; an extra nudging pass |
| `clipmove` final sector | searched once at the end (section 4 of the clipmove part); not searched at all on the early exit | distance-limited search after every step |
| `pushmove` | plain `updatesector` after each push; returns 0 when the sector is lost | distance-limited search; restores the position and returns -1 |
| `getzrange` | heights sampled at the query point | heights sampled at the point of each sector nearest to the query point |
| `hitscan` walls | a wall hit does not require the hit height to lie inside the scanning sector | it does |
| `hitscan` floor sprites | plain scaled division | overflow-safe variant |

### 1.2 Functions and who calls them

"Game" = called by Blood's game code outside its map editor at the pinned
commit `[static]`. Functions not called by the game are specified because the
brief asks for the complete family and a later game may need them; they are
lower priority for the first implementation.

| Function | Game | Section |
|---|---|---|
| `inside` | yes | 5 |
| `updatesector` | yes (also through `setsprite`) | 6 |
| `updatesectorz` | no | 6 |
| `getzsofslope`, `getceilzofslope`, `getflorzofslope` | yes | 7 |
| `alignceilslope`, `alignflorslope` | yes | 8 |
| `nextsectorneighborz` | no | 9 |
| `dragpoint` | no (the game moves vertices itself) | 10 |
| `rotatepoint` | no (the game has its own) | 11 |
| `getwalldist` | yes | 4.4 |
| `getsectordist` | no | 4.4 |
| `clipinsidebox`, `clipinsideboxline` | no (used inside `pushmove`, `clipmove`, `getzrange`) | 4.1 |
| `rintersect`, `rayintersect` | no (used inside `clipmove`, `hitscan`) | 4.2 |
| `lintersect` | no (used inside `neartag`) | 4.3 |
| `getzrange` | yes | zrange part |
| `hitscan` and the global `hitscangoal` | yes | hitscan part |
| `cansee` | yes | hitscan part |
| `neartag` | no | hitscan part |
| `clipmove` and the global `clipmoveboxtracenum` | yes | clipmove part |
| `pushmove` | yes | clipmove part |

The game reaches `clipmove`, `pushmove` and `getzrange` through thin
argument-converting wrappers (`clipmove_old`, `pushmove_old`,
`getzrange_old`) that pass the position as three separate integers instead of
one record and are otherwise identical `[static]`.

## 2. Conventions

### 2.1 World tables

Public names as in the map format specification: `sector[]` (`wallptr`,
`wallnum`, `ceilingz`, `floorz`, `ceilingstat`, `floorstat`, `ceilingheinum`,
`floorheinum`, `lotag`, `hitag`), `wall[]` (`x`, `y`, `point2`, `nextwall`,
`nextsector`, `cstat`, `lotag`, `hitag`), `sprite[]` (`x`, `y`, `z`, `cstat`,
`picnum`, `clipdist`, `xrepeat`, `yrepeat`, `xoffset`, `yoffset`, `sectnum`,
`ang`, `lotag`, `hitag`), `numsectors`, `numwalls`, `headspritesect[]`,
`nextspritesect[]`, tile sizes `tilesiz[]` and tile offsets `picanm[].xofs`,
`picanm[].yofs` (`build-tiles.md`). In Blood's maps the sprite and sector
field at the position of `lotag` is used as the object type; the functions
here only test it against zero.

- **Walls of sector s, in order**: wall indices `wallptr`, `wallptr+1`, ...,
  `wallptr+wallnum-1`. "The first wall" of a sector is `wall[wallptr]`.
- **End point of wall w**: the `x`, `y` of `wall[wall[w].point2]`. A wall is
  the directed segment from its own `x`, `y` (start, P1) to its end point
  (P2). Sector interiors lie in front of their walls ("in front of" is
  defined in 2.4).
- **Sprites of sector s, in order**: `headspritesect[s]`, then
  `nextspritesect[...]` repeatedly until -1. The chain order is part of the
  results (hit ties, clip line order). It is defined by `build-sprites.md`;
  for Blood the chains are in insertion order (a sprite inserted into a
  sector goes to the end of that sector's chain) `[static]` `[oracle harness:
  after map load every chain is in ascending sprite index order, 55 maps]`.
- Units: x, y in map units; z in map units times 16, **larger z is lower**
  (floor z > ceiling z). Angles 0..2047, `sintable` as in `build-math.md`
  (`sintable[a & 2047]` is sin scaled by 16384, `sintable[(a + 512) & 2047]`
  is cos).

### 2.2 Integer arithmetic

All values are signed 32-bit two's complement integers unless stated.

- **Wrapping.** Every `+`, `-`, `*` written in a formula is computed modulo
  2^32 and the result read as signed, unless the expression is enclosed in
  double brackets `[[ ... ]]`. A bracketed expression is computed exactly (all
  bracketed expressions fit in a signed 64-bit integer for arguments within
  the limits of 2.6). `lo32(v)` reduces an exact value modulo 2^32 to a signed
  32-bit value.
- `a >> n` is the arithmetic shift (floor of a / 2^n). `a << n` is
  multiplication by 2^n with wrapping.
- `tdiv(a, b)` is exact division rounded toward zero, `b != 0`.
- `abs(a)`, `sgn(a)` (-1, 0, 1) as usual. "a and b have different signs" means
  exactly one of them is negative (zero counts as non-negative).
- Comparisons compare signed 32-bit values unless "unsigned" is written.
- Helper functions, identical to those of `build-math.md` and restated here
  because results depend on them:

| Name | Value |
|---|---|
| `mulscale(a, b, n)` | `lo32([[a*b]] >> n)` |
| `dmulscale(a, b, c, d, n)` | `lo32([[a*b + c*d]] >> n)` |
| `divscale(a, b, n)` | `lo32(tdiv([[a * 2^n]], b))` |
| `scale(a, b, c)` | `lo32(tdiv([[a*b]], c))` |
| `hyp2(dx, dy)` | `dx*dx + dy*dy` modulo 2^32, read as **unsigned** 32-bit |
| `ksqrt(u)` | the engine's table square root of an unsigned 32-bit value (`build-math.md#ksqrt`, Blood-level variant) |
| `getangle(dx, dy)` | `build-math.md#getangle` |

`[oracle harness]` for all rows.

Where a rule divides, the divisor cannot be zero when the stated
preconditions hold; each function lists its guards.

**Overflow.** The oracle is compiled C in which signed overflow is formally
undefined. On the oracle build measured here (x86-64, GCC 16.2, `-O2`) every
call of section 13 agrees with the wrapping rules as written, including
query points with coordinates up to 140,000 in magnitude, far from the
sector queried `[oracle harness]`; 13.3 says which wraps those calls
actually distinguish from exact arithmetic. One overflow
is known to crash the oracle instead of wrapping: a `hitscan` or `neartag`
direction with `vx*vx + vy*vy >= 2^31` `[oracle harness]`; the game never
passes one (its direction components are at most 16384 in magnitude)
`[static]`.

### 2.3 Clip masks

`cliptype` is an unsigned 32-bit argument. **wallmask** = its low 16 bits;
**sprmask** = its high 16 bits shifted down (`cliptype >> 16`, 0..65535).

- A wall is *masked* when `wall.cstat & wallmask` is not zero.
- A sprite is *eligible* when `sprite.cstat & sprmask` is not zero. With
  `sprmask == 0` no sprite is ever considered.

| Name | Value | wallmask | sprmask |
|---|---|---|---|
| `CLIPMASK0` | 0x00010001 | 1 (blocking wall) | 1 (blocking sprite) |
| `CLIPMASK1` | 0x01000040 | 64 (hitscan wall) | 256 (hitscan sprite) |

The game also passes other values (for example 0x10000040) `[static]`; the
rules above apply to any value.

### 2.4 Side of a line

For a directed segment from (x1, y1) to (x2, y2) and a point (x, y) let
`side = (x2-x1)*(y-y1) - (x-x1)*(y2-y1)` (wrapping). The oracle never forms
this difference; it compares the two products. Wherever a rule below says
"`A*B < C*D`" the two products are wrapped separately and then compared as
signed values. A point is **in front of** a wall when
`(x2-x1)*(y-y1) >= (x-x1)*(y2-y1)`; sector interiors are in front of their
own walls.

### 2.5 Object codes

Several functions report what was touched as one integer:

| Object | Code |
|---|---|
| sector s | 16384 + s |
| wall w | 32768 + w |
| sprite i | 49152 + i |

### 2.6 Limits and preconditions

- Sector, wall and sprite index arguments must be valid for the loaded map
  unless a rule gives the result for an invalid index (several functions
  accept a negative sector). An index beyond the tables makes the oracle read
  unrelated memory; such calls are outside this specification.
- Coordinates in Blood's maps do not exceed 130,496 in magnitude `[data:
  55 maps of BLOOD.RFF, 124,494 walls]`. Products of two coordinate
  differences can exceed 32 bits; the wrapping rules above then apply.
- **Sector work list.** `getzrange`, `hitscan`, `clipmove`, `pushmove` each
  build an ordered list of sectors without duplicates, starting with the
  start sector, processed in list order while it grows. The list holds at most
  512 sectors: an attempt to append to a full list is ignored `[static]`. No
  call in section 13 reached 512. `cansee` and `neartag` use lists without
  that check; a list longer than 512 is outside this specification.
- No Blood map has a zero-length wall `[data: 124,494 walls]`, a sector whose
  first wall has zero length, or a sector without walls (the smallest
  `wallnum` is 2) `[data: 15,381 sectors]`; the rules give the oracle's
  result for a zero-length first wall where one would exist.
- No sprite in Blood's maps has both alignment bits set (`cstat & 48 == 48`)
  `[data: 27,391 sprites]` and the game never sets them `[static]`. The
  oracle treats that value as a "sloped floor sprite" (slope taken from
  `xoffset`/`yoffset`). **That alignment is not specified**; an implementation
  should treat it as a fatal error in test builds.
- No sector in Blood's maps has bit 9, 10 or 11 (values 512, 1024, 2048) set
  in `ceilingstat` or `floorstat` `[data: 15,381 sectors]` and the game does
  not set them `[static]`. The oracle gives bit 10 a meaning in `hitscan`
  (stacked sectors). **Not specified**; treat as never set.
- No tile carries the "texel-exact hitscan" property: the two tile-flag bits
  the oracle keeps for it are zero for all 4,417 non-empty tiles after the
  oracle has loaded Blood's art `[oracle harness]`, because they are not read
  from the art files `[static]`. `hitscan` therefore never inspects pixels.

## 3. Sprite geometry

Used by `getzrange`, `hitscan`, `clipmove` and `neartag`. For a sprite p let
`t = p.picnum`, `(sx, sy) = tilesiz[t]`, `(tx, ty) = (picanm[t].xofs,
picanm[t].yofs)` (signed 8-bit), `xr = p.xrepeat`, `yr = p.yrepeat` (unsigned
8-bit), `xo = p.xoffset`, `yo = p.yoffset` (signed 8-bit), `a = p.ang`. The
**alignment** of a sprite is `p.cstat & 48`: 0 face, 16 wall, 32 floor.
`[oracle harness]` for the whole section.

### 3.1 Vertical extent (face and wall sprites)

```
H     = (sy * yr) << 2
zbot  = p.z + (H >> 1 if p.cstat & 128 else 0) - ((ty * yr) << 2)
ztop  = zbot - H
```

The tile's y offset is used; the sprite's own `yoffset` is **not**. A tile of
zero size gives `H = 0` (1,188 sprites in Blood's maps use such tiles
`[data]`).

### 3.2 Wall sprite end points E1, E2

```
off = tx + xo;  if p.cstat & 4: off = -off
ux  = sintable[a & 2047] * xr
uy  = sintable[(a + 1536) & 2047] * xr
k   = (sx >> 1) + off
E1  = (p.x - mulscale(ux, k, 16),      p.y - mulscale(uy, k, 16))
E2  = (E1.x + mulscale(ux, sx, 16),    E1.y + mulscale(uy, sx, 16))
```

The sprite's visible face is in front of the directed segment E1 to E2 in the
sense of 2.4. `a` is used through `& 2047` only; 1,407 sprites in Blood's
maps store an angle outside 0..2047 `[data]`.

### 3.3 Floor sprite corners Q0..Q3

```
c  = sintable[(a + 512) & 2047];  s = sintable[a & 2047]
ax = tx + xo;  if p.cstat & 4: ax = -ax
ay = ty + yo;  if p.cstat & 8: ay = -ay
cx = ((sx >> 1) + ax) * xr;       cy = ((sy >> 1) + ay) * yr
rx = sx * xr;                     ry = sy * yr
Q0 = (p.x + dmulscale(s, cx, c, cy, 16),   p.y + dmulscale(s, cy, -c, cx, 16))
Q1 = (Q0.x - mulscale(s, rx, 16),          Q0.y + mulscale(c, rx, 16))
D  = (-mulscale(c, ry, 16),                -mulscale(s, ry, 16))
Q2 = Q1 + D;   Q3 = Q0 + D
```

Here both the tile's offsets and the sprite's own offsets are used.

### 3.4 Quadrilateral-contains-point test

`quad(V0, V1, V2, V3)` takes four corners **relative to the tested point**
(corner minus point) and returns 0 or 1. Start with 0. For each edge (A, B)
in the order (V0,V1), (V1,V2), (V2,V3), (V3,V0): if `A.y` and `B.y` have
different signs, then

- if `A.x` and `B.x` have different signs: toggle the result when
  `(A.x*B.y < B.x*A.y)` differs from `(A.y < B.y)`;
- otherwise: toggle the result when `A.x >= 0`.

## 4. Primitive helpers

### 4.1 `clipinsideboxline` and `clipinsidebox`

```
int clipinsideboxline(int x, int y, int x1, int y1, int x2, int y2, int walldist)
int clipinsidebox(vec2 xy, int wallnum, int walldist)
```

Tests the segment (x1, y1)-(x2, y2) against the square of half-size
`walldist` centred on (x, y). Returns 0 (no contact), 1 (contact, centre in
front of or on the line) or 2 (contact, centre behind the line). Nothing is
modified. `clipinsidebox` is the same test with the segment P1-P2 of wall
`wallnum`. `[oracle harness]`

```
r  = walldist << 1
X1 = x1 + walldist - x;   X2 = x2 + walldist - x
if (X1 < 0 and X2 < 0) or (X1 >= r and X2 >= r): return 0
Y1 = y1 + walldist - y;   Y2 = y2 + walldist - y
if (Y1 < 0 and Y2 < 0) or (Y1 >= r and Y2 >= r): return 0
DX = X2 - X1;   DY = Y2 - Y1
if DX*(walldist - Y1) >= DY*(walldist - X1):          (centre in front)
    A = DX * (-Y1 if DX > 0 else r - Y1)
    B = DY * (r - X1 if DY > 0 else -X1)
    return 1 if A < B else 0
else:                                                 (centre behind)
    A = DX * (r - Y1 if DX > 0 else -Y1)
    B = DY * (-X1 if DY > 0 else r - X1)
    return 2 if A >= B else 0
```

The square is half-open: a coordinate equal to `x - walldist` is inside, one
equal to `x + walldist` is outside. With `walldist <= 0` the first two tests
reject everything except a segment straddling the centre line. Inside the
engine the last argument is `walldist - 4` (`pushmove`), `walldist + 1`
(`getzrange`) or the path radius `rad` (`clipmove`), so small negative
values occur and follow the formula as written.

| x | y | x1 | y1 | x2 | y2 | walldist | result |
|---|---|---|---|---|---|---|---|
| -959 | -254 | -999 | -250 | -1010 | -226 | 28 | 0 |
| 542 | -387 | 569 | -371 | 527 | -372 | 128 | 1 |
| 1850 | -608 | 1851 | -609 | 1847 | -611 | 1 | 2 |
| 603 | 662 | 605 | 662 | 602 | 665 | 1 | 0 |
| -1570 | 1060 | -1562 | 1066 | -1585 | 1077 | 28 | 1 |
| 1140 | 682 | 1112 | 659 | 787 | 710 | 28 | 2 |
| -35 | 359 | -1761 | -1016 | -2213 | 168 | 28 | 0 |
| 667 | 1844 | 607 | 1799 | 725 | 1872 | 28 | 1 |
| 1500 | 1769 | 1530 | 1757 | 1489 | 1751 | 28 | 2 |
| -1711 | 589 | -2230 | 437 | -1124 | 571 | 1 | 0 |
| 1044 | 1483 | 1106 | 1388 | 1034 | 1607 | 124 | 1 |
| -1639 | -137 | -1798 | 83 | -1771 | 65 | 252 | 2 |
| -206 | -147 | -206 | -143 | -202 | -146 | 0 | 0 |
| 1714 | -1705 | 1728 | -1687 | 1693 | -1725 | 28 | 1 |
| -1048 | 404 | -1130 | 476 | -932 | 418 | 128 | 2 |
| -421 | -1614 | -361 | -1425 | 138 | -1312 | 1 | 0 |
| 1829 | -1183 | 1955 | -1124 | 1793 | -1124 | 124 | 1 |
| -654 | 446 | -484 | 395 | -821 | 236 | 124 | 2 |
| -1580 | -453 | -1651 | -701 | -1968 | -92 | 28 | 0 |
| 688 | -1856 | -1978 | -3299 | 801 | -2054 | 252 | 1 |
| 1643 | 1194 | 1292 | 715 | 771 | 1055 | 1200 | 2 |
| -251 | -560 | -379 | -2670 | 602 | 827 | 128 | 0 |
| 1613 | 1012 | 2384 | 895 | 581 | 1264 | 252 | 1 |
| 1286 | 650 | 1436 | 767 | 1261 | 590 | 128 | 2 |
| -1815 | -105 | -1875 | 1651 | -4304 | -2487 | 60 | 0 |
| -137 | 899 | -180 | 945 | -141 | 841 | 60 | 1 |
| 1669 | -407 | 1737 | -287 | 1710 | -342 | 124 | 2 |
| -131 | -904 | -702 | -1157 | -405 | -1018 | 128 | 0 |
| 265 | -1082 | 837 | -1797 | 1015 | -1203 | 1200 | 1 |
| 860 | 689 | 800 | 726 | 877 | 710 | 60 | 2 |
| 1404 | 1726 | -1139 | -197 | 1257 | 113 | 0 | 0 |
| 714 | 744 | 721 | 786 | 710 | 868 | 124 | 1 |
| 1527 | -17 | 1597 | -7 | 1644 | -101 | 128 | 2 |
| 452 | 820 | 332 | 276 | 930 | 494 | 124 | 0 |
| -1319 | 936 | -1315 | 934 | -1320 | 954 | 28 | 1 |
| -944 | -584 | -722 | -590 | -798 | -1070 | 252 | 2 |
| 1220 | 642 | 890 | 939 | 757 | 642 | 0 | 0 |
| 1813 | -966 | 1822 | -983 | 1819 | -956 | 28 | 1 |
| 1629 | -257 | 1501 | -446 | 1718 | -14 | 128 | 2 |
| 365 | 781 | 364 | 704 | 556 | 300 | 1 | 0 |
| -1391 | -779 | -1451 | -812 | -1426 | -818 | 60 | 1 |
| 1202 | 1058 | 1201 | 1060 | 1205 | 1057 | 1 | 2 |
| 1815 | -938 | 4750 | -1392 | 1207 | -910 | 28 | 0 |
| -1626 | 1917 | -1576 | 1953 | -1637 | 1915 | 60 | 1 |
| 303 | 1650 | 295 | 1658 | 419 | 1589 | 124 | 2 |
| -1774 | 680 | 711 | 2621 | -1247 | 3625 | 28 | 0 |
| -1876 | 163 | -1936 | 178 | -1907 | 54 | 60 | 1 |
| -502 | -1045 | -17 | -1067 | -891 | -1258 | 1200 | 2 |

| map | x | y | wallnum | walldist | result |
|---|---|---|---|---|---|
| E1M1 | -4887 | 44608 | 858 | 0 | 0 |
| E1M1 | 21529 | 25344 | 837 | 124 | 1 |
| E1M1 | -3839 | 31755 | 2 | 124 | 2 |
| E1M1 | 20074 | 26482 | 628 | 0 | 0 |
| E1M1 | 11729 | 36672 | 414 | 124 | 1 |
| E1M1 | 15480 | 33294 | 654 | 28 | 2 |
| E2M5 | -26576 | -3328 | 954 | 0 | 0 |
| E2M5 | -16302 | -15172 | 6377 | 252 | 1 |
| E2M5 | 1390 | -6675 | 6023 | 252 | 2 |
| E1M1 | 62864 | 65028 | 942 | 60 | 0 |
| E1M1 | -5387 | 36712 | 47 | 60 | 1 |
| E1M1 | 20220 | 28519 | 649 | 28 | 2 |
| E3M3 | 97525 | -85170 | 1659 | 160 | 0 |
| E3M3 | 78336 | -53760 | 1274 | 124 | 1 |
| E3M3 | 71679 | -50945 | 2059 | 252 | 2 |
| E1M1 | 8729 | 33825 | 729 | 0 | 0 |
| E1M1 | 14335 | 47485 | 1399 | 252 | 1 |
| E1M1 | 11645 | 36586 | 362 | 28 | 2 |
| E6M4 | 50316 | 43968 | 2166 | 124 | 0 |
| E6M4 | -1013 | 16339 | 597 | 60 | 1 |
| E6M4 | 7937 | 18945 | 91 | 28 | 2 |
| E1M1 | 63538 | 64446 | 920 | 60 | 0 |
| E1M1 | 7615 | 10152 | 1492 | 252 | 1 |
| E1M1 | 17387 | 23036 | 281 | 252 | 2 |
| E1M1 | -15401 | 33655 | 229 | 0 | 0 |
| E1M1 | 21962 | 36989 | 805 | 160 | 1 |
| E1M1 | 20167 | 26928 | 626 | 60 | 2 |
| E2M5 | -44575 | -2254 | 5541 | 60 | 0 |
| E2M5 | 11325 | -1371 | 2967 | 124 | 1 |
| E2M5 | 2301 | 3926 | 2542 | 28 | 2 |
| E1M1 | 8435 | 33804 | 702 | 124 | 0 |
| E1M1 | 2304 | 49408 | 121 | 28 | 1 |
| E1M1 | -8358 | 28473 | 268 | 124 | 2 |
| E3M3 | 70625 | -45918 | 1967 | 0 | 0 |
| E3M3 | 79870 | -80924 | 1380 | 160 | 1 |
| E3M3 | 80874 | -55899 | 1741 | 60 | 2 |
| E1M1 | 6153 | 26034 | 451 | 28 | 0 |
| E1M1 | -384 | 39567 | 24 | 252 | 1 |
| E1M1 | 8287 | 30746 | 384 | 124 | 2 |
| E6M4 | 18476 | 6683 | 1069 | 28 | 0 |
| E6M4 | 6912 | 11366 | 136 | 28 | 1 |
| E6M4 | 24147 | 6498 | 1115 | 28 | 2 |
| E1M1 | 9116 | 32978 | 726 | 0 | 0 |
| E1M1 | 65160 | 64668 | 933 | 124 | 1 |
| E1M1 | 64639 | 65153 | 908 | 252 | 2 |
| E1M1 | 64000 | 63789 | 902 | 0 | 0 |
| E1M1 | 347 | 40791 | 161 | 252 | 1 |
| E1M1 | 8577 | 11007 | 1022 | 28 | 2 |

### 4.2 `rintersect` and `rayintersect`: ray against segment

```
int32 rintersect(x1, y1, z1, vx, vy, vz, x3, y3, x4, y4, *intx, *inty, *intz)
int32 rayintersect(same arguments)
```

Intersects the ray from (x1, y1, z1) with direction (vx, vy, vz) with the
segment from (x3, y3) to (x4, y4). `[oracle harness]`

```
bot  = vx*(y3 - y4) - vy*(x3 - x4)
topt = (x3 - x1)*(y3 - y4) - (y3 - y1)*(x3 - x4)
topu = vx*(y3 - y1) - vy*(x3 - x1)
```

- No intersection when `bot == 0`; when `bot > 0` and (`topt < 0` or
  `topu < 0` or `topu >= bot`); when `bot < 0` and (`topt > 0` or `topu > 0`
  or `topu <= bot`).
- Otherwise `t = divscale(topt, bot, 16)` and the intersection point is
  `(x1 + mulscale(vx, t, 16), y1 + mulscale(vy, t, 16), z1 + mulscale(vz, t,
  16))`. The function value is `divscale(topu, bot, 16)`, the position along
  the segment from (x3, y3) in 1/65536, in 0..65535.

`rintersect` returns that value, or -1 for no intersection. `rayintersect`
returns 1 or 0. The three outputs are written only on intersection. The
segment includes its start (x3, y3) and excludes its end (x4, y4). The ray is
unbounded forward: `t` is not limited to the length of (vx, vy); when the hit
is more than 32,767 direction lengths away `t` no longer fits and the wrapped
value is used. All products are 32-bit wrapping.

| function | x1 | y1 | z1 | vx | vy | vz | x3 | y3 | x4 | y4 | result | intx | inty | intz |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rayintersect | -1505 | -2411 | -2153 | 74 | 4936 | -5075 | -1468 | 57 | -745 | -2828 | 1 | -1468 | 57 | -4691 |
| rayintersect | 1004 | -1393 | -6968 | -998 | -740 | 3257 | -1077 | -240 | -2677 | -962 | 0 | - | - | - |
| rintersect | -17182 | 33811 | -2519 | 83661 | 17230 | -773 | 44214 | 35329 | -39604 | -19057 | 51300 | 59017 | 49504 | -3224 |
| rintersect | -30 | -40 | 5983 | 38 | 21 | -3511 | 38 | 10 | -39 | -39 | -1 | - | - | - |
| rayintersect | 40 | -11 | 8495 | -70 | 34 | 2034 | 5 | 6 | 38 | -17 | 1 | 5 | 6 | 9512 |
| rayintersect | 17 | 28 | 4265 | -5 | -33 | 3671 | 11 | -1 | -7 | -20 | 0 | - | - | - |
| rintersect | -15320 | 65981 | -630 | 55779 | 825 | -6136 | 40459 | 66806 | 43990 | -617 | 0 | 40459 | 66806 | -6766 |
| rintersect | -1786 | -1142 | 8614 | 1479 | 4123 | 3596 | 1590 | 2363 | -801 | -1383 | -1 | - | - | - |
| rayintersect | 19 | 38 | 1136 | -34 | -6 | 6923 | 19 | 38 | -31 | 4 | 1 | 19 | 38 | 1136 |
| rayintersect | 2152 | 643 | -6432 | 521 | -2969 | 8334 | -2845 | 724 | -2324 | -2245 | 0 | - | - | - |
| rintersect | 30041 | 64454 | -6161 | -14225 | -21026 | -2410 | 22928 | 53941 | 13215 | 20011 | 2 | 22927 | 53940 | -7367 |
| rintersect | 1220 | 1205 | 8690 | -1700 | -216 | -6399 | 2243 | 2303 | -1260 | 1915 | -1 | - | - | - |
| rayintersect | 45693 | 49251 | -4722 | -42180 | -32358 | 2001 | 45693 | 49251 | -55822 | 43750 | 1 | 45693 | 49251 | -4722 |
| rayintersect | -20 | -24 | 1886 | 56 | 56 | -4430 | 21 | 39 | -28 | -16 | 0 | - | - | - |
| rintersect | 18 | -27 | -6188 | 8 | 48 | -3932 | 26 | 21 | 27 | 8 | 0 | 26 | 21 | -10120 |
| rintersect | -8 | -22 | 2100 | -24 | 5 | 4450 | 6 | -39 | 23 | 6 | -1 | - | - | - |
| rayintersect | 22 | -20 | -3603 | -31 | -11 | 6174 | -16 | -19 | 31 | -31 | 1 | 7 | -26 | -763 |
| rayintersect | -5 | -3 | 7703 | -11 | 32 | -6738 | 18 | -7 | -4 | 31 | 0 | - | - | - |
| rintersect | -1741 | -1539 | 752 | 482 | 2390 | -2639 | -1621 | -942 | 1689 | -2351 | 7 | -1621 | -943 | 93 |
| rintersect | 26 | -29 | 207 | -11 | -5 | -3717 | 32 | -2 | -22 | -21 | -1 | - | - | - |
| rayintersect | 2381 | 1304 | -6208 | -4711 | -1094 | 1929 | 2539 | 2073 | 408 | -468 | 1 | 1776 | 1163 | -5961 |
| rayintersect | 12 | -34 | -271 | 13 | 31 | 2312 | -32 | -39 | -19 | -8 | 0 | - | - | - |
| rintersect | -24 | 5 | 7038 | 5 | 30 | -8789 | -24 | 5 | -1 | 24 | 0 | -24 | 5 | 7038 |
| rintersect | 692 | 662 | -1211 | -3509 | 1692 | 3141 | 2530 | 2137 | -979 | 3829 | -1 | - | - | - |
| rayintersect | -33 | 3 | 4234 | 67 | -24 | -4916 | -35 | -11 | 38 | -1 | 1 | -6 | -7 | 2200 |
| rayintersect | 76 | 1772 | 5713 | -126 | -1745 | -7341 | -2951 | 711 | -1663 | 2728 | 0 | - | - | - |
| rintersect | -862 | -1202 | 3534 | 3214 | 1145 | -1078 | -77 | 1778 | -383 | -1097 | 63980 | -376 | -1029 | 3370 |
| rintersect | 58146 | 11312 | -1256 | -38494 | 51007 | 3520 | 48522 | 24063 | 61081 | -26758 | -1 | - | - | - |
| rayintersect | 1792 | 634 | -8222 | -730 | -2599 | -3688 | 1792 | 634 | -2461 | -259 | 1 | 1792 | 634 | -8222 |
| rayintersect | 2463 | -215 | 5519 | -206 | -2528 | 5314 | -924 | -2947 | -1323 | 851 | 0 | - | - | - |
| rintersect | -37 | -26 | -5007 | 74 | 7 | 5409 | -19 | -25 | 39 | 9 | 1615 | -18 | -25 | -3587 |
| rintersect | 15 | -35 | -2434 | -22 | 8 | 3093 | 19 | -14 | -27 | 27 | -1 | - | - | - |
| rayintersect | -1332 | -283 | 5321 | 1485 | 482 | -6894 | -14 | -328 | 941 | 2039 | 1 | 205 | 216 | -1817 |
| rayintersect | -39 | 11 | -1565 | 68 | -23 | -4922 | 35 | -31 | -32 | 2 | 0 | - | - | - |
| rintersect | 39 | 24 | 1509 | -77 | -52 | -8117 | 15 | -23 | -37 | 33 | 22147 | -3 | -5 | -2874 |
| rintersect | 1023 | 2419 | -3659 | 1498 | -2303 | 3959 | 427 | 1831 | 1818 | -2943 | -1 | - | - | - |
| rayintersect | 4526 | 46751 | 618 | -47521 | 3253 | 4744 | -50049 | -43919 | -39948 | -7502 | 1 | -24351 | 48727 | 3500 |
| rayintersect | 13 | -17 | -8177 | -42 | -10 | -2345 | 30 | 38 | -12 | 28 | 0 | - | - | - |
| rintersect | -16 | 23 | -827 | 43 | -18 | 5629 | -24 | 5 | -11 | 21 | 65251 | -12 | 20 | -180 |
| rintersect | 19 | -10 | -678 | -55 | 38 | 1121 | 39 | -7 | -14 | 30 | -1 | - | - | - |
| rayintersect | -19 | 26 | 1277 | 43 | -59 | 4440 | -9 | 11 | -14 | 30 | 1 | -10 | 13 | 2255 |
| rayintersect | -16 | -32 | 2898 | 25 | 21 | -7444 | -14 | -31 | 34 | 5 | 0 | - | - | - |
| rintersect | -9 | 7 | 4379 | -4 | -42 | -4047 | -11 | -14 | 28 | 9 | 0 | -11 | -14 | 2355 |
| rintersect | 31 | -23 | 1709 | -66 | 50 | -5079 | 8 | -35 | -32 | -18 | -1 | - | - | - |
| rayintersect | 24 | 4 | -6681 | 8 | -7 | -7800 | 28 | 0 | 34 | 13 | 1 | 28 | 0 | -10742 |
| rayintersect | -4 | -20 | -464 | 12 | 5 | -1992 | -5 | -2 | 13 | 22 | 0 | - | - | - |
| rintersect | 30 | 20 | -8260 | -59 | -53 | -4114 | 13 | -8 | -40 | -16 | 21060 | -5 | -11 | -10633 |
| rintersect | -34 | 4 | 2741 | 28 | 31 | 3080 | 3 | -17 | 9 | 16 | -1 | - | - | - |

### 4.3 `lintersect`: segment against segment

```
int32 lintersect(x1, y1, z1, x2, y2, z2, x3, y3, x4, y4, *intx, *inty, *intz)
```

Intersects segment A from (x1, y1, z1) to (x2, y2, z2) with segment B from
(x3, y3) to (x4, y4). Returns 1 and writes the point, or returns 0 and writes
nothing. `[oracle harness]`

```
rx = x2 - x1;  ry = y2 - y1;      lx = x4 - x3;  ly = y4 - y3
qx = x3 - x1;  qy = y3 - y1
den = rx*ly - ry*lx
nu  = qx*ry - qy*rx
nt  = qx*ly - qy*lx
```

- 0 when `den == 0` (parallel or collinear, always).
- 0 when `nt` and `den` have different signs, when `nu` and `den` have
  different signs, when `abs(nt) > abs(den)` or when `abs(nu) > abs(den)`.
- Otherwise `t = lo32(tdiv([[nt * 2^24]], den))` and the point is
  `(x1 + mulscale(rx, t, 24), y1 + mulscale(ry, t, 24), z1 + mulscale(z2 - z1,
  t, 24))`.

Both segments include both of their end points. ("Different signs" as in
2.2: a zero numerator with a negative `den` counts as different and gives 0;
with a positive `den` it intersects.)

| x1 | y1 | z1 | x2 | y2 | z2 | x3 | y3 | x4 | y4 | result | intx | inty | intz |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1332 | 1552 | -863 | -2871 | -941 | -2032 | -2925 | -268 | 1880 | 1587 | 1 | 479 | 1046 | -1101 |
| -12860 | -49123 | 6230 | -25134 | 30437 | 8003 | -20025 | -16543 | -45724 | 24880 | 0 | - | - | - |
| 1262 | -1720 | 5222 | -1364 | -2778 | 4976 | 605 | -1985 | 498 | 1997 | 1 | 604 | -1985 | 5160 |
| 8 | -4 | -3799 | -40 | 9 | -8089 | 4 | 33 | 39 | -37 | 0 | - | - | - |
| -26 | -16 | 6576 | -18 | 40 | 3292 | 40 | -20 | -40 | -3 | 1 | -25 | -7 | 6005 |
| 27 | 18 | -8818 | 29 | -13 | -1158 | 29 | -13 | 21 | 40 | 0 | - | - | - |
| 7 | -37 | 476 | 34 | -34 | 1866 | 27 | -35 | -12 | 14 | 1 | 26 | -35 | 1497 |
| 1435 | -1697 | 822 | -611 | -2609 | 5942 | 1462 | 2314 | -182 | 1959 | 0 | - | - | - |
| 2893 | 1041 | 4847 | -2932 | -963 | 5624 | -2172 | -1472 | -1005 | 1552 | 1 | -1830 | -584 | 5476 |
| -2 | -1 | 8721 | 13 | -8 | -5323 | 14 | 33 | -21 | -19 | 0 | - | - | - |
| 40 | 33 | 8121 | 0 | -39 | 6134 | 12 | -27 | -35 | 5 | 1 | 8 | -25 | 6537 |
| 21 | 8 | 2843 | 13 | -27 | -3495 | -19 | 40 | 14 | -21 | 0 | - | - | - |
| 13 | -33 | 3388 | 33 | -6 | 3227 | -20 | 3 | 38 | -18 | 1 | 27 | -15 | 3274 |
| 1855 | -1971 | 2028 | 63 | -943 | 1316 | 1855 | -1971 | -1150 | -57 | 0 | - | - | - |
| -5 | -26 | -1985 | -2 | 25 | -2121 | -34 | -9 | 39 | -22 | 1 | -5 | -15 | -2017 |
| 57966 | 43214 | -8134 | -11236 | 16235 | 3818 | 43758 | 64431 | -1931 | 45772 | 0 | - | - | - |
| 895 | 2984 | 1078 | -308 | -939 | 1759 | 1829 | -23 | -2175 | 1604 | 1 | 178 | 647 | 1483 |
| 37 | -21 | 8242 | -16 | 11 | -1127 | 35 | 39 | 35 | 23 | 0 | - | - | - |
| 62515 | -42310 | 7876 | -54578 | 7170 | 8805 | -35240 | 13765 | -8367 | -49551 | 1 | 37150 | -31592 | 8077 |
| 14 | -11 | 8035 | 40 | 26 | 3131 | -37 | 20 | 4 | -14 | 0 | - | - | - |
| 32 | 25 | -8681 | 24 | -4 | 5782 | 28 | 10 | -32 | 0 | 1 | 27 | 9 | -1189 |
| 1 | 22 | -4937 | -4 | 14 | 8204 | -7 | -26 | -33 | -17 | 0 | - | - | - |
| 28 | -18 | 7730 | -38 | 31 | 4416 | 11 | -6 | -3 | 40 | 1 | 10 | -6 | 6864 |
| 7 | 3 | 3254 | 16 | -37 | -3664 | 7 | 3 | 16 | -37 | 0 | - | - | - |
| 34146 | 66602 | -3338 | -69051 | -64125 | -3564 | -69051 | -64125 | -21076 | 33013 | 1 | -69051 | -64125 | -3564 |
| -36 | 33 | -4868 | -12 | 26 | 8437 | -30 | 31 | 22 | -32 | 0 | - | - | - |
| 2031 | 713 | 1218 | -1793 | -259 | 2336 | 1789 | -1120 | -1539 | 194 | 1 | -941 | -43 | 2086 |
| -33 | 25 | -2280 | 1 | -6 | -2037 | 9 | 2 | 14 | 31 | 0 | - | - | - |
| 37 | -30 | 6682 | 1 | -8 | -4679 | 39 | -4 | -21 | -37 | 1 | 15 | -17 | -86 |
| -21 | -21 | 2902 | -35 | 5 | -1478 | -28 | -8 | 36 | -30 | 0 | - | - | - |
| 2546 | -2518 | 7805 | -2496 | -1457 | 7153 | 2670 | -2153 | -512 | -2449 | 1 | 1381 | -2273 | 7654 |
| -2175 | 2125 | 3726 | -1488 | 1843 | -2512 | 17 | 105 | 2769 | -918 | 0 | - | - | - |
| -5 | 38 | 6634 | -6 | -8 | -3217 | -6 | 3 | 25 | -10 | 1 | -6 | 2 | -883 |
| -7 | 19 | -1395 | -31 | 30 | -8958 | 21 | -38 | -14 | -16 | 0 | - | - | - |
| 9 | 25 | -4784 | -36 | -11 | 70 | -2 | -31 | -19 | 22 | 1 | -15 | 6 | -2298 |
| 23 | -14 | 725 | -7 | 22 | 1149 | 14 | -20 | -38 | 3 | 0 | - | - | - |
| -17 | -22 | 3378 | 19 | -16 | 4760 | 19 | -16 | -24 | -6 | 1 | 19 | -16 | 4760 |
| 2757 | -1148 | -1764 | -363 | 2660 | 2758 | 526 | -166 | -393 | 2376 | 0 | - | - | - |
| 1910 | -1678 | 8322 | 1791 | 296 | 3220 | 1910 | -1678 | -2778 | 650 | 1 | 1910 | -1678 | 8322 |
| 24 | 29 | 1288 | 20 | 32 | 6016 | 9 | -2 | 16 | 3 | 0 | - | - | - |
| 17 | 4 | 3595 | -27 | 2 | 5806 | -9 | -35 | -28 | 9 | 1 | -26 | 2 | 5706 |
| -32 | 27 | 3239 | -21 | 20 | 1643 | -26 | 21 | -17 | -9 | 0 | - | - | - |
| -385 | -2358 | -7310 | 1312 | 1649 | 1810 | 1312 | 1649 | -1605 | -2769 | 1 | 1312 | 1649 | 1810 |
| -25 | -33 | 408 | 3 | -32 | 3163 | 11 | -36 | -7 | 10 | 0 | - | - | - |
| -1195 | -238 | 2443 | 2417 | 658 | -4245 | 1814 | 1704 | 1770 | -1785 | 1 | 1798 | 504 | -3101 |
| 37 | -14 | -602 | 5 | 11 | 5433 | 29 | -8 | -19 | 3 | 0 | - | - | - |
| -23 | 27 | 3202 | -3 | 13 | 5332 | -23 | 27 | -28 | 32 | 1 | -23 | 27 | 3202 |
| -27725 | -1201 | -6920 | 39041 | -45232 | 5416 | -27725 | -1201 | 39041 | -45232 | 0 | - | - | - |

### 4.4 Nearest point on a wall: `getwalldist`, `getsectordist`

```
int32 getwalldist(vec2 in, int wallnum)
int32 getwalldist(vec2 in, int wallnum, vec2 *out)
int32 getsectordist(vec2 in, int sectnum, vec2 *out /* optional */)
```

Nearest point C of wall `wallnum` (P1 = (wx, wy), P2) to `in = (px, py)`,
computed exactly in 64 bits `[oracle harness]`:

```
dx = P2.x - wx;  dy = P2.y - wy
i  = [[dx*(px - wx) + dy*(py - wy)]]
if i <= 0:  C = P1
else:
    j = [[dx*dx + dy*dy]]
    if i >= j:  C = P2
    else:
        k = [[tdiv(i * 2^15, j) * 2^15]]
        C = (wx + lo32([[dx*k]] >> 30),  wy + lo32([[dy*k]] >> 30))
```

`getwalldist` returns the Manhattan distance `abs(C.x - px) + abs(C.y - py)`
and, in the three-argument form, writes C.

`getsectordist`: if `inside(px, py, sectnum) == 1` the result is 0 and
`out = in`. Otherwise the result is the smallest `getwalldist` over the walls
of the sector in order, the first wall winning ties, and `out` is that wall's
C.

| map | x | y | wallnum | result | out.x | out.y |
|---|---|---|---|---|---|---|
| E1M1 | 6913 | 34182 | 522 | 7 | 6912 | 34176 |
| E1M1 | 15274 | 38208 | 183 | 86 | 15360 | 38208 |
| E1M1 | 8206 | 19456 | 987 | 0 | 8206 | 19456 |
| E1M1 | -17019 | 35260 | 606 | 3063 | -15360 | 33856 |
| E1M1 | 63218 | 50417 | 279 | 72163 | 18432 | 23040 |
| E1M1 | 11109 | 13773 | 998 | 0 | 11109 | 13773 |
| E2M5 | -14504 | -19678 | 6271 | 970 | -14080 | -20224 |
| E2M5 | -1777 | 391 | 2570 | 1898 | -768 | 1280 |
| E2M5 | -62494 | 256 | 2308 | 0 | -62494 | 256 |
| E1M1 | -9349 | 29698 | 222 | 7 | -9344 | 29696 |
| E1M1 | 23616 | 38080 | 807 | 449 | 24064 | 38079 |
| E1M1 | 63708 | 64608 | 923 | 0 | 63708 | 64608 |
| E3M3 | 81920 | -56832 | 1263 | 0 | 81920 | -56832 |
| E3M3 | 81006 | -25599 | 528 | 1 | 81006 | -25600 |
| E3M3 | 82905 | -55296 | 1746 | 0 | 82905 | -55296 |
| E1M1 | 36723 | 72381 | 221 | 87728 | -9344 | 30720 |
| E1M1 | 6142 | 19255 | 992 | 2 | 6144 | 19255 |
| E1M1 | 18183 | 24064 | 291 | 0 | 18183 | 24064 |
| E6M4 | 11239 | 61479 | 2062 | 64 | 11264 | 61440 |
| E6M4 | -54463 | 29639 | 733 | 1032 | -54205 | 28865 |
| E6M4 | 2501 | 17408 | 232 | 0 | 2501 | 17408 |
| E1M1 | 66552 | 9412 | 290 | 61748 | 18432 | 23040 |
| E1M1 | 18618 | 17547 | 282 | 1583 | 17920 | 18432 |
| E1M1 | 2586 | 28672 | 1098 | 0 | 2586 | 28672 |
| E1M1 | 64697 | 64207 | 906 | 120 | 64768 | 64256 |
| E1M1 | 405 | 40975 | 134 | 1539 | -431 | 40272 |
| E1M1 | 8704 | 33357 | 725 | 0 | 8704 | 33357 |
| E2M5 | -13664 | -20237 | 182 | 109 | -13568 | -20224 |
| E2M5 | -6469 | -15372 | 124 | 18 | -6471 | -15356 |
| E2M5 | -18912 | -16394 | 5686 | 0 | -18912 | -16394 |
| E1M1 | 5888 | 31488 | 732 | 0 | 5888 | 31488 |
| E1M1 | 20392 | 22463 | 508 | 88 | 20480 | 22463 |
| E1M1 | -6141 | 37632 | 49 | 0 | -6141 | 37632 |
| E3M3 | 52423 | -43803 | 228 | 35668 | 79360 | -35072 |
| E3M3 | 66373 | -23530 | 885 | 22 | 66373 | -23552 |
| E3M3 | 60928 | -81166 | 1549 | 0 | 60928 | -81166 |
| E1M1 | 7940 | 15083 | 1058 | 399 | 7936 | 14688 |
| E1M1 | -22707 | 24537 | 1401 | 60826 | 14464 | 48192 |
| E1M1 | 12288 | 34393 | 338 | 0 | 12288 | 34393 |
| E6M4 | 22419 | -7818 | 1898 | 52893 | 14080 | 36736 |
| E6M4 | 6909 | 17736 | 92 | 3 | 6912 | 17736 |
| E6M4 | -5568 | 19289 | 1612 | 0 | -5568 | 19289 |
| E1M1 | -14955 | 82753 | 725 | 72620 | 8704 | 33792 |
| E1M1 | 24317 | 32002 | 593 | 3 | 24320 | 32002 |
| E1M1 | 10067 | 18066 | 1040 | 0 | 10067 | 18066 |
| E1M1 | 20466 | 19699 | 1214 | 27 | 20480 | 19712 |
| E1M1 | 17976 | 18859 | 277 | 56 | 17920 | 18859 |
| E1M1 | 20480 | 19865 | 1213 | 0 | 20480 | 19865 |

| map | x | y | sectnum | result | out.x | out.y |
|---|---|---|---|---|---|---|
| E1M1 | 63874 | 65024 | 103 | 0 | 63874 | 65024 |
| E1M1 | 10745 | 20135 | 91 | 26528 | 20992 | 36416 |
| E1M1 | 24433 | 31675 | 137 | 0 | 24433 | 31675 |
| E1M1 | 9216 | 19458 | 108 | 2 | 9216 | 19456 |
| E2M5 | -7037 | -19475 | 771 | 0 | -7037 | -19475 |
| E2M5 | 15500 | 3763 | 397 | 396 | 15104 | 3763 |
| E1M1 | -5899 | 47448 | 14 | 0 | -5899 | 47448 |
| E1M1 | 7374 | 28669 | 52 | 4 | 7373 | 28672 |
| E3M3 | 80704 | -9296 | 306 | 0 | 80704 | -9296 |
| E3M3 | 77779 | -46350 | 18 | 8507 | 78848 | -38912 |
| E1M1 | -4404 | 45582 | 100 | 0 | -4404 | 45582 |
| E1M1 | 10811 | 22510 | 122 | 19 | 10810 | 22528 |
| E6M4 | 18179 | 8247 | 167 | 0 | 18179 | 8247 |
| E6M4 | 13642 | 16035 | 34 | 349 | 13642 | 16384 |
| E1M1 | 10165 | 37971 | 90 | 0 | 10165 | 37971 |
| E1M1 | 21760 | 24576 | 62 | 256 | 21504 | 24576 |
| E1M1 | -506 | 28241 | 149 | 0 | -506 | 28241 |
| E1M1 | 1932 | 36844 | 81 | 18784 | 17152 | 33280 |
| E2M5 | -13604 | 6562 | 257 | 0 | -13604 | 6562 |
| E2M5 | 90308 | -44414 | 491 | 128578 | -11776 | -17920 |
| E1M1 | 20608 | 22272 | 43 | 0 | 20608 | 22272 |
| E1M1 | 24322 | 31558 | 138 | 254 | 24576 | 31558 |
| E3M3 | 89099 | -36111 | 41 | 0 | 89099 | -36111 |
| E3M3 | 95231 | -84481 | 240 | 2 | 95230 | -84480 |
| E1M1 | 17237 | 33240 | 81 | 0 | 17237 | 33240 |
| E1M1 | -4248 | 29101 | 150 | 83 | -4248 | 29184 |
| E6M4 | 13058 | 33281 | 296 | 0 | 13058 | 33281 |
| E6M4 | 11520 | 40416 | 290 | 1634 | 10331 | 40861 |
| E1M1 | 9069 | 24896 | 47 | 0 | 9069 | 24896 |
| E1M1 | 16305 | 23040 | 60 | 4175 | 16384 | 27136 |
| E1M1 | 20159 | 32695 | 128 | 0 | 20159 | 32695 |
| E1M1 | 17738 | 21908 | 77 | 8640 | 20044 | 28242 |
| E2M5 | 9716 | -3768 | 384 | 0 | 9716 | -3768 |
| E2M5 | -16170 | 3650 | 314 | 37012 | -52992 | 3840 |
| E1M1 | 16897 | 27245 | 131 | 0 | 16897 | 27245 |
| E1M1 | -2817 | 46883 | 15 | 94 | -2816 | 46976 |
| E3M3 | 77700 | -35848 | 29 | 0 | 77700 | -35848 |
| E3M3 | 90958 | -41984 | 296 | 334 | 90624 | -41984 |
| E1M1 | -18837 | 43230 | 153 | 0 | -18837 | 43230 |
| E1M1 | 2559 | 35975 | 67 | 17990 | -13312 | 33856 |
| E6M4 | -30210 | 28358 | 65 | 0 | -30210 | 28358 |
| E6M4 | -3929 | 136 | 220 | 4984 | -3929 | 5120 |
| E1M1 | -16631 | 45355 | 153 | 0 | -16631 | 45355 |
| E1M1 | 1969 | 46745 | 5 | 360 | 2048 | 46464 |
| E1M1 | -1014 | 39228 | 32 | 0 | -1014 | 39228 |
| E1M1 | 10933 | 13026 | 21 | 42707 | -1536 | 43264 |
| E2M5 | -26240 | -11136 | 66 | 0 | -26240 | -11136 |
| E2M5 | -13640 | -25669 | 499 | 443 | -13640 | -26112 |

## 5. `inside`

```
int32 inside(int32 x, int32 y, int16 sectnum)
```

Returns 1 when (x, y) is inside sector `sectnum`, 0 when it is not, -1 when
`sectnum < 0` or `sectnum >= numsectors`. Nothing is modified.
`[oracle harness]`

Rule: a crossing-parity count over the walls of the sector (order does not
matter). For each wall let `(ax, ay) = (P1.x - x, P1.y - y)` and
`(bx, by) = (P2.x - x, P2.y - y)`. The wall **counts** when `ay` and `by`
have different signs (2.2) and

- `ax` and `bx` have the same sign: it counts when `ax < 0` (both end points
  strictly left of the point);
- `ax` and `bx` have different signs: it counts when the sign bit of
  `ax*by - bx*ay` (wrapping) differs from the sign bit of `by` (that is:
  `ax*by - bx*ay < 0` exclusive-or `by < 0`).

The result is 1 when an odd number of walls count.

Consequences `[oracle harness]`:

- The rule is a ray cast toward negative x. A wall counts only when one of
  its end points has a y strictly smaller than the point's y and the other
  does not; a horizontal wall never counts, and an end point level with the
  point belongs to the "not smaller" side.
- There is no special case for a point exactly on a wall or a vertex. For an
  axis-aligned rectangular sector the points on its maximum-x and maximum-y
  edges are inside and those on its minimum-x and minimum-y edges are
  outside; of the four corners only the one with maximum x and maximum y is
  inside (first rows of the table below).
- For a point exactly on a slanted wall `ax*by - bx*ay` is 0 and the wall
  counts exactly when `by < 0`, that is when the wall's end point P2 is the
  one with the smaller y. With sectors wound the usual way (interior in
  front of every wall) a point on a slanted two-sided wall is therefore
  inside **both** sectors sharing it, a point on a vertical two-sided wall is
  inside only the sector on the smaller-x side, and a point on a horizontal
  one only the sector on the smaller-y side.
- The two products are 32-bit. The difference is formed only for a wall that
  straddles the point on both axes, so its magnitude is bounded by the
  wall's own `abs(dx)*abs(dy)`, which is at most 865,665,024 over all walls
  of Blood's maps `[data: 124,494 walls]`: on Blood data this expression
  never wraps, however far the point is. (Other maps with walls longer than
  about 46,000 units in both axes would wrap, and the wrapped sign is then
  what the oracle uses `[static]`.)

A sector with `wallnum == 0` is outside this specification.

| map | x | y | sectnum | result | case |
|---|---|---|---|---|---|
| E1M1 | -5120 | 38400 | 6 | 0 | rect corner min-x min-y |
| E1M1 | -3584 | 38400 | 6 | 0 | rect corner max-x min-y |
| E1M1 | -3584 | 38912 | 6 | 1 | rect corner max-x max-y |
| E1M1 | -5120 | 38912 | 6 | 0 | rect corner min-x max-y |
| E1M1 | -5120 | 38656 | 6 | 0 | rect edge min-x |
| E1M1 | -3584 | 38656 | 6 | 1 | rect edge max-x |
| E1M1 | -4352 | 38400 | 6 | 0 | rect edge min-y |
| E1M1 | -4352 | 38912 | 6 | 1 | rect edge max-y |
| E1M1 | -5119 | 38656 | 6 | 1 | rect 1 inside min-x |
| E1M1 | -5121 | 38656 | 6 | 0 | rect 1 outside min-x |
| E1M1 | -3585 | 38656 | 6 | 1 | rect 1 inside max-x |
| E1M1 | -3583 | 38656 | 6 | 0 | rect 1 outside max-x |
| E1M1 | -4352 | 38401 | 6 | 1 | rect 1 inside min-y |
| E1M1 | -4352 | 38399 | 6 | 0 | rect 1 outside min-y |
| E1M1 | -4352 | 38911 | 6 | 1 | rect 1 inside max-y |
| E1M1 | -4352 | 38913 | 6 | 0 | rect 1 outside max-y |
| E1M1 | -4352 | 38656 | 6 | 1 | rect centre |
| E1M1 | -7169 | 29441 | 1 | 1 | on slanted wall, own sector |
| E1M1 | -7169 | 29441 | 3 | 1 | on slanted wall, neighbour |
| E1M1 | -7423 | 30721 | 2 | 1 | on slanted wall, own sector |
| E1M1 | -7423 | 30721 | 3 | 1 | on slanted wall, neighbour |
| E1M1 | -7169 | 30975 | 3 | 1 | on slanted wall, own sector |
| E1M1 | -7169 | 30975 | 2 | 1 | on slanted wall, neighbour |
| E1M1 | -7423 | 29695 | 3 | 1 | on slanted wall, own sector |
| E1M1 | -7423 | 29695 | 1 | 1 | on slanted wall, neighbour |
| E1M1 | 3073 | 45057 | 5 | 1 | on slanted wall, own sector |
| E1M1 | 3073 | 45057 | 65 | 1 | on slanted wall, neighbour |
| E1M1 | 4080 | 48115 | 5 | 1 | on slanted wall, own sector |
| E1M1 | 4080 | 48115 | 16 | 1 | on slanted wall, neighbour |
| E1M1 | 25051 | 37832 | -1 | -1 | invalid sector -1 |
| E1M1 | 25051 | 37832 | 155 | -1 | invalid sector numsectors |
| E1M1 | 71965 | -125644 | -1 | -1 |  |
| E1M1 | 43154 | -2331 | 77 | 0 |  |
| E1M1 | 14848 | 21504 | 125 | 0 | 0, on vertex |
| E1M1 | 11762 | 35597 | 51 | 0 | 0, on wall |
| E1M1 | 7294 | 16003 | 118 | 1 |  |
| E1M1 | -9344 | 30720 | 27 | 1 | 1, on vertex |
| E1M1 | -2695 | 39424 | 32 | 1 | 1, on wall |
| E1M1 | 9019 | 33663 | -1 | -1 |  |
| E1M1 | 19607 | 26606 | 73 | 0 |  |
| E1M1 | -9472 | 29696 | 27 | 0 | 0, on vertex |
| E1M1 | 18628 | 31872 | 88 | 0 | 0, on wall |
| E1M1 | 14635 | 38218 | 23 | 1 |  |
| E1M1 | 8192 | 19456 | 118 | 1 | 1, on vertex |
| E1M1 | 768 | 39349 | 32 | 1 | 1, on wall |
| E2M5 | -31878 | -35972 | -1 | -1 |  |
| E2M5 | -10027 | -70858 | 585 | 0 |  |
| E2M5 | -15104 | -35840 | 121 | 0 | 0, on vertex |

## 6. `updatesector` and `updatesectorz`

```
void updatesector(int32 x, int32 y, int16 *sectnum)
void updatesectorz(int32 x, int32 y, int32 z, int16 *sectnum)
```

Find the sector containing a point, starting from a guess. `[oracle harness]`

`updatesector`: the result is the first sector of the following sequence for
which `inside(x, y, s) == 1`; `*sectnum` is set to it (left as it is when the
guess itself matches). If none matches, `*sectnum = -1`.

1. the guess `*sectnum` (skipped when negative);
2. when the guess is a valid sector: the `nextsector` of each of its walls in
   order (walls with `nextsector < 0` skipped; the same neighbour may be
   tested more than once);
3. every sector from `numsectors - 1` down to 0.

`updatesectorz`: the same sequence, but a sector matches only when the point
is inside it **and** `cz <= z <= fz`, where `(cz, fz) = getzsofslope(s, x,
y)` (both bounds inclusive). A negative guess goes straight to step 3.

Because step 3 runs downward, where sectors overlap in plan the
highest-numbered one wins unless the guess or one of its neighbours matches
first.

The oracle's `updatesectorz` also accepts a guess to which the size of its
sector table has been added, meaning "skip the height test for the guess".
Not used by the game; not specified.

| map | x | y | sectnum in | sectnum out | case |
|---|---|---|---|---|---|
| E1M1 | -5120 | 38400 | 6 | 12 | rect corner min-x min-y |
| E1M1 | -5120 | 38400 | -1 | 12 | rect corner min-x min-y |
| E1M1 | -3584 | 38400 | 6 | 12 | rect corner max-x min-y |
| E1M1 | -3584 | 38400 | -1 | 12 | rect corner max-x min-y |
| E1M1 | -3584 | 38912 | 6 | 6 | rect corner max-x max-y |
| E1M1 | -3584 | 38912 | -1 | 6 | rect corner max-x max-y |
| E1M1 | -5120 | 38912 | 6 | -1 | rect corner min-x max-y |
| E1M1 | -5120 | 38912 | -1 | -1 | rect corner min-x max-y |
| E1M1 | -5120 | 38656 | 6 | -1 | rect edge min-x |
| E1M1 | -5120 | 38656 | -1 | -1 | rect edge min-x |
| E1M1 | -3584 | 38656 | 6 | 6 | rect edge max-x |
| E1M1 | -3584 | 38656 | -1 | 6 | rect edge max-x |
| E1M1 | -4352 | 38400 | 6 | 12 | rect edge min-y |
| E1M1 | -4352 | 38400 | -1 | 12 | rect edge min-y |
| E1M1 | -4352 | 38912 | 6 | 6 | rect edge max-y |
| E1M1 | -4352 | 38912 | -1 | 6 | rect edge max-y |
| E1M1 | -5119 | 38656 | 6 | 6 | rect 1 inside min-x |
| E1M1 | -5119 | 38656 | -1 | 6 | rect 1 inside min-x |
| E1M1 | -5121 | 38656 | 6 | -1 | rect 1 outside min-x |
| E1M1 | -5121 | 38656 | -1 | -1 | rect 1 outside min-x |
| E1M1 | -3585 | 38656 | 6 | 6 | rect 1 inside max-x |
| E1M1 | -3585 | 38656 | -1 | 6 | rect 1 inside max-x |
| E1M1 | -3583 | 38656 | 6 | -1 | rect 1 outside max-x |
| E1M1 | -3583 | 38656 | -1 | -1 | rect 1 outside max-x |
| E1M1 | -4352 | 38401 | 6 | 6 | rect 1 inside min-y |
| E1M1 | -4352 | 38401 | -1 | 6 | rect 1 inside min-y |
| E1M1 | -4352 | 38399 | 6 | 12 | rect 1 outside min-y |
| E1M1 | -4352 | 38399 | -1 | 12 | rect 1 outside min-y |
| E1M1 | -4352 | 38911 | 6 | 6 | rect 1 inside max-y |
| E1M1 | -4352 | 38911 | -1 | 6 | rect 1 inside max-y |
| E1M1 | -4352 | 38913 | 6 | 100 | rect 1 outside max-y |
| E1M1 | -4352 | 38913 | -1 | 100 | rect 1 outside max-y |
| E1M1 | -18126 | 39888 | 38 | 31 | changed |
| E1M1 | 11264 | 30976 | 80 | 54 | changed, on vertex |
| E1M1 | 17937 | 31872 | 88 | 89 | changed, on wall |
| E1M1 | 1536 | 46848 | 100 | -1 | lost |
| E1M1 | -20480 | 37888 | 31 | -1 | lost, on vertex |
| E1M1 | 3072 | 38453 | 65 | -1 | lost, on wall |
| E1M1 | 10159 | 37375 | 24 | 24 | same |
| E1M1 | 11264 | 13696 | 110 | 110 | same, on vertex |
| E1M1 | -2560 | 44208 | 100 | 100 | same, on wall |
| E1M1 | 14038 | 23898 | 131 | 122 | changed |
| E1M1 | 9728 | 36608 | 50 | 59 | changed, on vertex |
| E1M1 | 9322 | 33664 | 86 | 139 | changed, on wall |
| E1M1 | 133211 | -28801 | -1 | -1 | lost |
| E1M1 | 12288 | 28928 | 82 | -1 | lost, on vertex |
| E1M1 | 9216 | 34139 | 44 | -1 | lost, on wall |
| E1M1 | 10220 | 29660 | 54 | 54 | same |

| map | x | y | z | sectnum in | sectnum out |
|---|---|---|---|---|---|
| E1M1 | -2903 | 40927 | -33207 | 17 | 18 |
| E1M1 | 3584 | 39657 | -36550 | 90 | -1 |
| E1M1 | 18292 | 24757 | -11328 | 98 | 98 |
| E1M1 | 9458 | 19452 | -29440 | 115 | 118 |
| E1M1 | 20788 | 20740 | -48668 | 43 | -1 |
| E1M1 | -8445 | 38002 | -27147 | 12 | 12 |
| E2M5 | -45879 | -3074 | 28202 | 112 | 627 |
| E2M5 | 9593 | -38316 | -40960 | 636 | -1 |
| E2M5 | 30656 | 30593 | 4064 | 787 | 787 |
| E1M1 | 22298 | 27686 | -38656 | 25 | 77 |
| E1M1 | 9728 | 19812 | 22272 | -1 | -1 |
| E1M1 | 9609 | 35033 | -3645 | 44 | 44 |
| E3M3 | 81476 | -65915 | 77718 | 146 | 160 |
| E3M3 | 65534 | -45454 | 1840 | 272 | -1 |
| E3M3 | 60188 | -44466 | 10289 | 8 | 8 |
| E1M1 | 15444 | 49002 | 27904 | 44 | 65 |
| E1M1 | 97649 | 118584 | -44800 | 136 | -1 |
| E1M1 | -7728 | 30272 | -35960 | 28 | 28 |
| E6M4 | 48129 | 41302 | -18432 | -1 | 294 |
| E6M4 | -914 | 10529 | -53204 | 217 | -1 |
| E6M4 | 48490 | 40193 | 23134 | 308 | 308 |
| E1M1 | 17280 | 33280 | -26682 | 88 | 81 |
| E1M1 | 35932 | 97742 | -9291 | 71 | -1 |
| E1M1 | 2998 | 34429 | -44287 | 120 | 120 |
| E1M1 | 6144 | 19968 | -20480 | 58 | 94 |
| E1M1 | -104841 | -133702 | -17152 | 129 | -1 |
| E1M1 | -6580 | 46475 | -44908 | 13 | 13 |
| E2M5 | -37632 | 14337 | -1911 | 174 | 173 |
| E2M5 | -24035 | -10282 | 69376 | 667 | -1 |
| E2M5 | -45881 | -27220 | 24817 | 579 | 579 |
| E1M1 | 13950 | 48372 | -45056 | 147 | 148 |
| E1M1 | 17584 | 27596 | -9301 | -1 | -1 |
| E1M1 | -3881 | 28795 | -15774 | 9 | 9 |
| E3M3 | 72014 | -40124 | -8191 | 268 | 261 |
| E3M3 | -98766 | -34475 | 424681 | 200 | -1 |
| E3M3 | 66778 | -27545 | 103424 | 107 | 107 |
| E1M1 | 2478 | 31595 | -34582 | 120 | 134 |
| E1M1 | -82810 | 115464 | -9643 | 141 | -1 |
| E1M1 | 8576 | 11712 | -1024 | 141 | 141 |
| E6M4 | 24617 | 18325 | -24832 | 46 | 176 |
| E6M4 | -28732 | 24831 | 6331 | 231 | -1 |
| E6M4 | 9014 | 19416 | 8191 | 105 | 105 |
| E1M1 | -1122 | 29151 | -2817 | 26 | 150 |
| E1M1 | 16523 | 28165 | -35988 | -1 | -1 |
| E1M1 | -19400 | 41960 | -2792 | 31 | 31 |
| E1M1 | 12800 | 24320 | -32265 | 46 | 122 |
| E1M1 | 768 | 28160 | -10240 | 149 | -1 |
| E1M1 | -1441 | 34072 | -35641 | 150 | 150 |

## 7. Slope heights: `getzsofslope`, `getceilzofslope`, `getflorzofslope`

```
int32 getceilzofslope(int16 sectnum, int32 x, int32 y)
int32 getflorzofslope(int16 sectnum, int32 x, int32 y)
void  getzsofslope(int16 sectnum, int32 x, int32 y, int32 *ceilz, int32 *florz)
```

The formula is owned by `build-world.md#slopes`; it is restated because every
collision function depends on it and the vectors below pin it.
`[oracle harness]`

For one surface (ceiling: `ceilingstat`, `ceilingheinum`, `ceilingz`; floor:
the floor fields):

- If bit 1 (value 2) of the surface's stat is clear: the height is the flat
  `ceilingz` / `floorz`. `heinum` is ignored (325 surfaces in Blood's maps
  have a non-zero `heinum` with the bit clear `[data]`).
- Otherwise let P1 = (wx, wy) and P2 be the first wall of the sector,
  `dx = P2.x - wx`, `dy = P2.y - wy`:

```
L = ksqrt(hyp2(dx, dy)) << 5
if L == 0: height = flat z
j = dmulscale(dx, y - wy, -dy, x - wx, 3)
height = flat z + scale(heinum, j, L)
```

`y - wy` and `x - wx` wrap to 32 bits before the 64-bit product. `heinum` is
signed 16-bit; a set bit with `heinum == 0` gives the flat height (1,371
surfaces `[data]`). The point need not be inside the sector; the plane is
extended without limit.

`getzsofslope` writes both heights; it is equal to calling the two single
functions `[oracle harness: 22,000 calls of each on 55 maps]`.

| map | sectnum | x | y | ceilingstat & 2 | ceilingheinum | floorstat & 2 | floorheinum | ceilz | florz |
|---|---|---|---|---|---|---|---|---|---|
| E1M1 | 54 | 11158 | 29691 | 0 | 0 | 0 | 0 | -6144 | 26624 |
| E1M1 | 1 | -8181 | 29635 | 0 | 0 | 2 | -2048 | -40960 | -9752 |
| E1M1 | 11 | 23805 | 48586 | 2 | 0 | 0 | 0 | -45056 | -12288 |
| E1M1 | 15 | 333 | 48472 | 2 | 0 | 2 | 512 | -45056 | 16123 |
| E1M1 | 16 | 1917 | 46890 | 0 | 0 | 0 | 0 | -8192 | 22528 |
| E1M1 | 42 | 18159 | 23237 | 0 | 0 | 2 | -1365 | -43008 | 4689 |
| E1M1 | 142 | 8633 | 12081 | 2 | 0 | 0 | 0 | -61440 | -2048 |
| E1M1 | 119 | 7822 | 15747 | 2 | 0 | 2 | -256 | -41984 | -13037 |
| E2M5 | 713 | -24049 | -32618 | 0 | 0 | 0 | 0 | -6144 | 99328 |
| E2M5 | 758 | -56576 | -12800 | 0 | 0 | 2 | -1024 | 28672 | 54272 |
| E2M5 | 777 | 20992 | 23040 | 2 | 2048 | 0 | 0 | -238592 | -185344 |
| E2M5 | 659 | -25568 | -16320 | 2 | 1280 | 2 | -512 | 44352 | 66432 |
| E1M1 | 134 | 2232 | 32067 | 0 | 0 | 0 | 0 | -43008 | -30720 |
| E1M1 | 123 | 16158 | 23859 | 0 | 0 | 2 | 0 | -43008 | -2048 |
| E1M1 | 121 | -13480 | 46914 | 2 | 0 | 0 | 0 | -45056 | -12288 |
| E1M1 | 137 | 24465 | 31990 | 2 | 0 | 2 | 0 | -32768 | -20480 |
| E3M3 | 25 | 76305 | -47703 | 0 | 0 | 0 | 0 | -73728 | 57344 |
| E3M3 | 262 | 66832 | -59982 | 0 | 0 | 2 | 0 | -8192 | 24576 |
| E3M3 | 144 | 73326 | -59322 | 2 | 4096 | 0 | 0 | 63200 | 90112 |
| E3M3 | 88 | 67555 | -17452 | 2 | 4096 | 2 | -4096 | 101936 | 111056 |
| E1M1 | 95 | 21510 | 25258 | 0 | 0 | 0 | 0 | -26624 | 6144 |
| E1M1 | 42 | 16928 | 23157 | 0 | 0 | 2 | -1365 | -43008 | -1875 |
| E1M1 | 136 | 31744 | 40448 | 2 | 0 | 0 | 0 | 20480 | 20480 |
| E1M1 | 25 | 11974 | 37319 | 2 | 1536 | 2 | 1024 | -16663 | -17936 |
| E6M4 | 340 | 1497 | 39598 | 0 | 0 | 0 | 0 | -57344 | -40960 |
| E6M4 | 297 | 14906 | 38338 | 0 | 0 | 2 | 0 | 6144 | 6144 |
| E6M4 | 132 | -43008 | 32768 | 2 | 0 | 0 | 0 | 28672 | 61440 |
| E6M4 | 372 | 12280 | 25048 | 2 | 768 | 2 | -1280 | -21963 | -28932 |
| E1M1 | 152 | 9369 | 9821 | 0 | 0 | 0 | 0 | -8192 | 8192 |
| E1M1 | 3 | -7358 | 30250 | 0 | 0 | 2 | -2048 | -40960 | -9712 |
| E1M1 | 108 | 9159 | 18013 | 2 | 0 | 0 | 0 | -41984 | -18432 |
| E1M1 | 7 | -19294 | 23177 | 2 | 0 | 2 | -1536 | -45056 | 74804 |
| E1M1 | 104 | 63709 | 64555 | 0 | 0 | 0 | 0 | -8192 | 8192 |
| E1M1 | 3 | -7355 | 29725 | 0 | 0 | 2 | -2048 | -40960 | -9688 |
| E1M1 | 121 | 3355 | 26832 | 2 | 0 | 0 | 0 | -45056 | -12288 |
| E1M1 | 116 | 9312 | 15232 | 2 | 2304 | 2 | -1536 | -31118 | -18167 |
| E2M5 | 568 | -30691 | -22502 | 0 | 0 | 0 | 0 | 0 | 24576 |
| E2M5 | 699 | 3451 | -15687 | 0 | 0 | 2 | 2048 | -45056 | -17864 |
| E2M5 | 170 | -38918 | 14645 | 2 | 4352 | 0 | 0 | 102 | 38912 |
| E2M5 | 659 | -25687 | -17030 | 2 | 1280 | 2 | -512 | 40802 | 67852 |
| E1M1 | 83 | 14885 | 33411 | 0 | 0 | 0 | 0 | -45056 | -12288 |
| E1M1 | 5 | 3023 | 46014 | 0 | 0 | 2 | -1024 | -8192 | 25824 |
| E1M1 | 111 | 18390 | -6661 | 2 | 0 | 0 | 0 | -61440 | 5120 |
| E1M1 | 24 | 10325 | 37220 | 2 | 1280 | 2 | -1024 | -9600 | -16281 |
| E3M3 | 129 | 73055 | -56194 | 0 | 0 | 0 | 0 | 61440 | 92160 |
| E3M3 | 292 | 90368 | -52224 | 0 | 0 | 2 | -1024 | 90112 | 90112 |
| E3M3 | 200 | 48640 | -80384 | 2 | 4096 | 0 | 0 | 104447 | 112640 |
| E3M3 | 248 | 74385 | -78261 | 2 | 4096 | 2 | -4096 | 123728 | 134320 |

## 8. `alignceilslope`, `alignflorslope`

```
void alignceilslope(int16 sectnum, int32 x, int32 y, int32 z)
void alignflorslope(int16 sectnum, int32 x, int32 y, int32 z)
```

Set the slope of a sector's ceiling or floor so that the surface passes
through (x, y, z), keeping the hinge on the first wall. `[oracle harness]`

With P1 = (wx, wy), `dx`, `dy` of the first wall as in section 7:

```
i = (y - wy)*dx - (x - wx)*dy
if i == 0: nothing changes
heinum = low 16 bits (signed) of  scale((z - flat z) << 8, ksqrt(hyp2(dx, dy)), i)
stat bit 1 (value 2) = set when heinum != 0, cleared when heinum == 0
```

Only `ceilingheinum` and bit 1 of `ceilingstat` (or the floor fields) change.
The flat z is not changed.

| map | function | sectnum | x | y | z | heinum after | stat after |
|---|---|---|---|---|---|---|---|
| E1M1 | alignceilslope | 122 | 13591 | 23950 | -75777 | 0 | 0 |
| E1M1 | alignceilslope | 59 | 8278 | 35600 | -83974 | -4140 | 2 |
| E1M1 | alignflorslope | 53 | 13706 | 28925 | 24577 | 0 | 64 |
| E1M1 | alignflorslope | 21 | -1911 | 43462 | -12032 | 100 | 2 |
| E1M1 | alignceilslope | 72 | 21380 | 26494 | -30719 | 0 | 64 |
| E1M1 | alignceilslope | 133 | 15280 | 26900 | -38912 | 110 | 2 |
| E1M1 | alignflorslope | 69 | 6485 | 29504 | -12289 | 0 | 0 |
| E1M1 | alignflorslope | 99 | 11861 | 22262 | 22528 | 877 | 98 |
| E2M5 | alignceilslope | 145 | -5050 | 14498 | 2047 | 0 | 0 |
| E2M5 | alignceilslope | 207 | -44237 | 14396 | 9216 | -1774 | 2 |
| E2M5 | alignflorslope | 130 | -34142 | -14912 | 32768 | 0 | 0 |
| E2M5 | alignflorslope | 56 | -13002 | -7531 | -7936 | 180 | 2 |
| E1M1 | alignceilslope | 65 | 17294 | 43287 | -8193 | 0 | 0 |
| E1M1 | alignceilslope | 84 | 16459 | 32173 | -36864 | 2673 | 2 |
| E1M1 | alignflorslope | 39 | 19210 | 29800 | 10239 | 0 | 0 |
| E1M1 | alignflorslope | 49 | -70688 | -126880 | 19065 | 1 | 6 |
| E3M3 | alignceilslope | 305 | 82396 | -9873 | -8193 | 0 | 0 |
| E3M3 | alignceilslope | 92 | 78174 | -81770 | 67643 | 101 | 2 |
| E3M3 | alignflorslope | 22 | 78274 | -58249 | -15872 | 0 | 0 |
| E3M3 | alignflorslope | 258 | 81749 | -52580 | 123136 | 20 | 2 |
| E1M1 | alignceilslope | 67 | 6780 | 10947 | -40961 | 0 | 0 |
| E1M1 | alignceilslope | 126 | 20483 | 21458 | -34816 | 16777 | 2 |
| E1M1 | alignflorslope | 110 | 11103 | 13581 | -2049 | 0 | 0 |
| E1M1 | alignflorslope | 72 | 20798 | 26477 | -2048 | -2805 | 66 |
| E6M4 | alignceilslope | 193 | -33792 | 32762 | -55297 | 0 | 8 |
| E6M4 | alignceilslope | 119 | -51692 | 33260 | 6837 | -1389 | 66 |
| E6M4 | alignflorslope | 98 | -32597 | 20734 | 69631 | 0 | 184 |
| E6M4 | alignflorslope | 18 | 1757 | 30166 | -32769 | -8 | 186 |
| E1M1 | alignceilslope | 84 | 15427 | 31471 | -45056 | 0 | 0 |
| E1M1 | alignceilslope | 112 | -4829 | 38402 | -44125 | 129 | 3 |
| E1M1 | alignflorslope | 153 | -16890 | 44962 | 8192 | 0 | 0 |
| E1M1 | alignflorslope | 44 | 9524 | 33849 | 18432 | -4764 | 2 |
| E1M1 | alignceilslope | 35 | -2816 | 37376 | -34560 | 0 | 0 |
| E1M1 | alignceilslope | 7 | -3790 | 38465 | -49152 | -445 | 3 |
| E1M1 | alignflorslope | 121 | 3891 | 30181 | -12287 | 0 | 0 |
| E1M1 | alignflorslope | 125 | 14900 | 22466 | 4860 | 6023 | 2 |
| E2M5 | alignceilslope | 283 | -21854 | 14889 | 51201 | 0 | 0 |
| E2M5 | alignceilslope | 449 | 7759 | -28531 | -2722 | 1968 | 3 |
| E2M5 | alignflorslope | 700 | -26273 | -17656 | -24575 | 0 | 0 |
| E2M5 | alignflorslope | 262 | -14518 | 8169 | 26880 | 2849 | 2 |
| E1M1 | alignceilslope | 51 | 11748 | 35632 | -6144 | 0 | 0 |
| E1M1 | alignceilslope | 78 | 20474 | 27796 | -40960 | -3433 | 66 |
| E1M1 | alignflorslope | 18 | -1792 | 41844 | -12289 | 0 | 0 |
| E1M1 | alignflorslope | 39 | -73485 | -22551 | 6144 | 11 | 2 |
| E3M3 | alignceilslope | 132 | 90342 | -52852 | 61440 | 0 | 0 |
| E3M3 | alignceilslope | 176 | 73160 | -88046 | 79872 | -294 | 2 |
| E3M3 | alignflorslope | 96 | 72781 | -41420 | 110592 | 0 | 64 |
| E3M3 | alignflorslope | 124 | 74720 | -41095 | 110431 | 201 | 66 |

## 9. `nextsectorneighborz`

```
int32 nextsectorneighborz(int16 sectnum, int32 refz, int16 topbottom, int16 direction)
```

Among the sectors adjoining `sectnum`, find the one whose floor or ceiling
height is nearest to `refz` on one side of it. Returns the sector number or
-1. Nothing is modified. `[oracle harness]`

- The tested height of a neighbour n is its flat `floorz` when
  `topbottom == 1`, otherwise its flat `ceilingz` (slopes ignored).
- `direction == 1` (downward, larger z): candidates are neighbours with
  `height > refz`; the result is the one with the smallest height.
- any other `direction` (upward): candidates have `height < refz`; the result
  is the one with the largest height.
- Neighbours are the `nextsector` of each wall of `sectnum` in order (walls
  with `nextsector < 0` skipped). On equal heights the neighbour met first in
  wall order wins (a later candidate replaces the current one only when it is
  strictly nearer).
- A candidate with height equal to 2147483647 (downward) or -2147483648
  (upward) is never chosen.

| map | sectnum | refz | topbottom | direction | result |
|---|---|---|---|---|---|
| E1M1 | 135 | 20224 | -1 | 1 | 136 |
| E1M1 | 39 | 114336 | 1 | 1 | -1 |
| E1M1 | 69 | -45056 | 1 | 1 | 87 |
| E1M1 | 128 | -45057 | -1 | -1 | -1 |
| E2M5 | 636 | 3073 | 1 | 1 | 623 |
| E2M5 | 523 | 24320 | 1 | -1 | -1 |
| E1M1 | 141 | -61439 | -1 | -1 | 142 |
| E1M1 | 102 | 8193 | -1 | 1 | -1 |
| E3M3 | 40 | -54944 | 1 | 1 | 38 |
| E3M3 | 281 | 124576 | 1 | 1 | -1 |
| E1M1 | 16 | 9472 | -1 | -1 | 5 |
| E1M1 | 8 | -45056 | -1 | -1 | -1 |
| E6M4 | 48 | -22528 | 1 | 1 | 49 |
| E6M4 | 9 | -57344 | 1 | -1 | -1 |
| E1M1 | 7 | -45056 | 1 | 1 | 12 |
| E1M1 | 83 | 87712 | -1 | 1 | -1 |
| E1M1 | 115 | -28672 | -1 | -1 | 118 |
| E1M1 | 7 | 87712 | 1 | 1 | -1 |
| E2M5 | 239 | 42752 | 1 | -1 | 234 |
| E2M5 | 720 | 66559 | -1 | -1 | -1 |
| E1M1 | 53 | 24575 | 1 | -1 | 122 |
| E1M1 | 21 | -45056 | -1 | 1 | -1 |
| E3M3 | 260 | 57343 | -1 | 1 | 259 |
| E3M3 | 115 | 91904 | -1 | -1 | -1 |
| E1M1 | 62 | -126624 | -1 | 1 | 61 |
| E1M1 | 112 | -7168 | -1 | 1 | -1 |
| E6M4 | 171 | 8191 | 1 | 1 | 173 |
| E6M4 | 290 | -84991 | 1 | -1 | -1 |
| E1M1 | 19 | -45312 | -1 | 1 | 18 |
| E1M1 | 75 | -108192 | 1 | -1 | -1 |
| E1M1 | 0 | -40960 | -1 | 1 | 144 |
| E1M1 | 86 | -45057 | 1 | -1 | -1 |
| E2M5 | 146 | 34816 | -1 | -1 | 145 |
| E2M5 | 427 | 4095 | -1 | -1 | -1 |
| E1M1 | 11 | -112288 | 1 | 1 | 92 |
| E1M1 | 62 | 6144 | -1 | 1 | -1 |
| E3M3 | 137 | 61439 | -1 | 1 | 147 |
| E3M3 | 97 | 22880 | 1 | -1 | -1 |
| E1M1 | 38 | -2304 | -1 | -1 | 150 |
| E1M1 | 120 | 69280 | 1 | 1 | -1 |
| E6M4 | 298 | 8448 | 1 | -1 | 260 |
| E6M4 | 106 | -24577 | -1 | 1 | -1 |
| E1M1 | 101 | -44800 | 1 | 1 | 100 |
| E1M1 | 152 | -7936 | 1 | -1 | -1 |
| E1M1 | 146 | -8193 | -1 | 1 | 65 |
| E1M1 | 122 | -75776 | -1 | -1 | -1 |
| E2M5 | 500 | -26368 | 1 | 1 | 499 |
| E2M5 | 513 | 24575 | -1 | 1 | -1 |

## 10. `dragpoint`

```
void dragpoint(int16 wallnum, int32 x, int32 y, uint8 flags)
```

Moves a vertex: sets the start point of wall `wallnum` to (x, y) and does the
same for every other wall that starts at the same vertex in the adjoining
sectors, so that the sectors stay closed. Only `wall[].x` and `wall[].y`
change. `flags` matters only to the map editor; the game-side rule is for
`flags == 0`. `[oracle harness]`

The set of walls moved is found by walking around the vertex through
`nextwall` links. Two steps are used, with `prev(w)` = the wall of the same
loop whose `point2` is w (`build-world.md#lastwall`):

- step F from w: defined when `wall[w].nextwall >= 0`; goes to
  `wall[wall[w].nextwall].point2`;
- step B from w: defined when `wall[prev(w)].nextwall >= 0`; goes to
  `wall[prev(w)].nextwall`.

The moved set is: `wallnum`; then the walls reached by repeating step F from
`wallnum` until F is undefined or reaches a wall already in the set; then the
walls reached by repeating step B from `wallnum` until B is undefined or
reaches a wall already in the set. (When the F walk closes the full circle the
B walk stops at its first step.) Every wall of the set gets the same new
(x, y). A safety limit ends the walk after 16384 steps counted over the F
and B walks together `[static]`; no map approaches it.

| map | wallnum | x | y | walls whose point changed |
|---|---|---|---|---|
| E1M1 | 689 | 15632 | 29986 | 689 |
| E1M1 | 1442 | -5870 | 29229 | 56 1442 |
| E1M1 | 703 | 7968 | 33833 | 519 703 739 |
| E1M1 | 855 | -2777 | 47007 | 110 114 855 889 |
| E3M3 | 1263 | 81945 | -56830 | 1100 1156 1160 1263 1268 1294 1301 |
| E1M1 | 335 | 12307 | 33568 | 335 |
| E1M1 | 1183 | 14984 | 18507 | 1183 1199 |
| E1M1 | 1148 | 8719 | 27141 | 352 355 1148 |
| E2M5 | 1837 | -19667 | 17192 | 1830 1837 1888 1930 |
| E2M5 | 4869 | -22778 | -18901 | 4869 |
| E2M5 | 3169 | 16647 | 2828 | 3169 3185 |
| E2M5 | 3684 | -4845 | -34026 | 3684 3686 3697 |
| E3M3 | 1259 | 85539 | -56792 | 1081 1176 1256 1259 |
| E1M1 | 1027 | 11289 | 14853 | 1027 |
| E1M1 | 564 | 11813 | 36873 | 415 564 |
| E1M1 | 354 | 12811 | 27145 | 349 354 1145 |
| E6M4 | 1470 | -39397 | 33841 | 1462 1470 1485 1499 |
| E3M3 | 1831 | 56602 | -42362 | 1831 |
| E3M3 | 887 | 65569 | -23510 | 604 887 |
| E3M3 | 1649 | 96280 | -82400 | 1629 1649 1652 |
| E2M5 | 1891 | -23276 | 17177 | 1827 1834 1891 1927 |
| E1M1 | 1156 | 16773 | 25628 | 1156 |
| E1M1 | 619 | 7830 | 30887 | 619 743 |
| E1M1 | 656 | 14112 | 32266 | 656 668 697 |
| E3M3 | 1074 | 86049 | -52686 | 1028 1074 1201 1252 |
| E6M4 | 1145 | 21426 | 9382 | 1145 |
| E6M4 | 50 | 14897 | 23811 | 41 50 |
| E6M4 | 141 | 6956 | 9766 | 141 176 352 |
| E6M4 | 2018 | 14874 | 60448 | 1861 2018 2027 2059 |
| E1M1 | 482 | 6675 | 36901 | 482 |
| E1M1 | 1271 | 2561 | 31398 | 1096 1271 |
| E1M1 | 655 | 14100 | 33286 | 655 669 692 |
| E2M5 | 655 | -30677 | -36826 | 655 667 686 692 |
| E1M1 | 775 | 3589 | 39438 | 775 |
| E1M1 | 1338 | 7344 | 11394 | 1007 1338 |
| E1M1 | 357 | 9757 | 36624 | 357 417 421 |
| E3M3 | 1030 | 90137 | -53753 | 975 1022 1030 1185 |
| E2M5 | 2407 | -61140 | 1065 | 2407 |
| E2M5 | 1676 | -16886 | 6926 | 1676 1696 |
| E2M5 | 1450 | -54478 | -7154 | 1450 1508 1520 |
| E6M4 | 85 | 6950 | 18952 | 85 92 306 367 |
| E1M1 | 1059 | 7947 | 14600 | 1059 |
| E1M1 | 757 | 17811 | 31917 | 751 757 |
| E1M1 | 303 | 20527 | 19713 | 303 507 1214 |
| E2M5 | 2505 | -52211 | -4592 | 1455 1472 1515 2505 |
| E3M3 | 399 | 87046 | -45685 | 399 |
| E3M3 | 245 | 87041 | -35833 | 245 250 |
| E3M3 | 1834 | 56844 | -42459 | 26 71 1834 |

## 11. `rotatepoint`

```
void rotatepoint(vec2 pivot, vec2 p, int16 ang, vec2 *out)
```

Owned by `build-math.md#rotatepoint`; restated with vectors.
`[oracle harness]`

```
c = sintable[(ang + 512) & 2047];   s = sintable[ang & 2047]
px = p.x - pivot.x;   py = p.y - pivot.y
out = (dmulscale(px, c, -py, s, 14) + pivot.x,  dmulscale(py, c, px, s, 14) + pivot.y)
```

| pivot.x | pivot.y | p.x | p.y | ang | out.x | out.y |
|---|---|---|---|---|---|---|
| -18273 | -3588 | -11795 | -31882 | -1736 | 8589 | -14584 |
| 44253 | 41568 | 30770 | 40875 | -1514 | 45853 | 28163 |
| -48341 | 42489 | -29917 | 29765 | -779 | -70489 | 39204 |
| -56269 | 59526 | 59477 | 35529 | -478 | -68090 | -58082 |
| -21072 | 1783 | -45945 | 17166 | 3636 | -9836 | 28781 |
| -13375 | -40976 | -38753 | 9423 | -147 | -14248 | 15442 |
| 47006 | -46583 | -26392 | 13459 | -767 | 141327 | -36851 |
| 30044 | 56800 | 38174 | -26715 | 1750 | -31143 | -613 |
| 28547 | 36416 | 18117 | -25716 | 3182 | 17819 | 98493 |
| -34536 | -53720 | -26652 | -14167 | 3174 | -29863 | -93779 |
| -23262 | -6707 | 28567 | 58928 | -1508 | -93098 | 39300 |
| 21740 | 24802 | 53191 | -53045 | 471 | 102914 | 46239 |
| 17668 | 43383 | -18417 | -20144 | -394 | -54520 | 54632 |
| -14046 | -44273 | -1783 | -21463 | 1412 | 2579 | -64128 |
| 43076 | 16848 | 1706 | 27961 | 322 | 11027 | -11573 |
| -46957 | 14658 | 52755 | 30111 | -1611 | -39266 | 115264 |
| -150 | 1914 | 32886 | 7418 | -1783 | 18556 | 29691 |
| -49580 | -36772 | 59428 | 13983 | 218 | 4470 | 70638 |
| -14483 | -10795 | -44420 | -32023 | 1314 | -12127 | 25826 |
| 39983 | 39264 | -23389 | -32383 | 1839 | -53655 | 19756 |
| -3776 | -36246 | 8099 | -54107 | -1342 | 4355 | -16401 |
| -51846 | -33528 | 58538 | 30442 | -1778 | -24352 | 91053 |
| 25278 | 29877 | 40893 | -12669 | 1785 | 5356 | -10829 |
| -14319 | 58632 | -12071 | 31164 | 617 | 11024 | 69460 |
| -45302 | 44630 | -24993 | -32558 | 864 | -26828 | 122275 |
| -33170 | 7466 | 10333 | 7370 | 895 | -73272 | 24324 |
| 2946 | 559 | 26925 | -40951 | 2316 | 49675 | -10124 |
| -45604 | 23069 | -17185 | 40257 | 1622 | -21601 | 115 |
| -7806 | -21817 | -18618 | -50279 | -1842 | 284 | -51169 |
| -2959 | -28594 | -33509 | 6388 | 3897 | -7937 | 17580 |
| -35284 | 47962 | 44485 | -27369 | 2506 | 52162 | 114216 |
| -836 | 39211 | 36910 | -50769 | 1806 | -33859 | -52608 |
| -38932 | 28826 | -44719 | -38467 | 184 | -7822 | -31123 |
| 32088 | -14908 | 16101 | 40395 | 244 | -17261 | 14727 |
| 39904 | -31588 | 37770 | -37063 | -446 | 34111 | -30599 |
| 20085 | 32942 | -53896 | -50196 | -1858 | 4083 | -77186 |
| 45638 | 26058 | -44970 | -11539 | -775 | 85060 | 115881 |
| -50859 | 24597 | -55068 | -29310 | 2083 | -49270 | -29449 |
| 18924 | 55968 | 3927 | 582 | 2479 | 68918 | 27812 |
| -48642 | -23458 | -55191 | 29484 | 1592 | 2398 | -7955 |
| -54894 | -38009 | 1475 | 58292 | 1776 | 54308 | -15107 |
| -29831 | -2543 | 49168 | 515 | 1477 | -41043 | -80801 |
| 41856 | 33477 | 28511 | 30830 | 3868 | 29941 | 40043 |
| -44362 | 21844 | 46079 | -20374 | 2268 | 52623 | 45393 |
| -7651 | 58426 | 45840 | 26012 | -632 | -57143 | 20184 |
| 53813 | 48021 | -40336 | 51907 | -1189 | 134268 | -1027 |
| 44433 | 28950 | 33753 | -41746 | -798 | 7464 | 90143 |
| 40858 | 25087 | -2007 | 17316 | 3718 | 16606 | 61272 |

## 12. Unknowns and hazards

Stated so that nobody mistakes silence for a rule.

1. **Overflow outside the measured ranges.** Wrapping is measured, not
   guaranteed (2.2). The call sets keep |x|, |y| below about 140,000 and z
   within the maps' height ranges plus margins.
2. **Capacities never reached**: 512 sectors in a work list, 4096 clip lines
   in `clipmove` (attempts beyond are ignored `[static]`).
3. **Sprite alignment 48** and **stat bit 10**: not specified (2.6).
4. **`pushmove` reads one wall past a sector on its reverse passes** (clipmove
   part, section 6.3). For the last sector that is the unused table entry
   `wall[numwalls]`. In a freshly started oracle that entry is all zero bits
   (so `x = y = 0`, `point2 = 0`, `nextsector = 0`, `cstat = 0`) `[oracle
   harness]`; after a larger map has been loaded earlier in the same process
   it holds that map's stale wall. build64 should keep the entry after the
   last wall zeroed; an oracle trace recorded after a map change can differ
   here `[static]`.
5. **World state coverage.** The harness calls run against maps as loaded
   (before any game initialisation: no doors moved, no spawned sprites).
   States reached during play are covered by the oracle operator's recorded
   calls, not by this harness.
6. **`cansee` reachability pre-check.** The oracle first consults a table of
   which sectors are connected through `nextsector` links and returns 0 when
   the two sectors are not connected `[static]`. Because the visibility flood
   itself only travels along those links, the pre-check cannot change a
   result while the table matches the map; it is rebuilt when a map is loaded
   `[static]`. Not to be implemented.
7. **Invalid arguments** (sector or wall index beyond the tables, negative
   wall distance beyond the cases stated): unspecified.
8. `clipmoveboxtracenum` greater than 3 overruns a 4-entry record in the
   oracle; the game uses 1 and 3 only `[static]`.

## 13. Vectors, call sets and what they exercise

### 13.1 Harness state

Every vector is `[oracle harness]`: the real function was called in a fresh
oracle process, Blood level, after loading the named map from `BLOOD.RFF`
with the oracle's own map loader and nothing else (no game initialisation).
In that state the world tables hold the map's stored values: the loader
changes no field that these functions read `[static]`, and every sector's
sprite chain is in ascending sprite index order `[oracle harness]`. The
exact state is recorded with the call sets (appendix A).
`clipmoveboxtracenum` is 3 and `hitscangoal` is (536870911, 536870911) unless
a vector says otherwise.

### 13.2 Call sets

Generated calls (random with a fixed seed, biased toward walls, vertices,
sprites and sector boundaries) were run through the oracle and through the
independent checking program written from this text. "Exported" is the
number of distinct calls in the fixture files of appendix A (repeated calls
are written once; the generators of the map-independent helpers produce the
same calls for every map). `lastwall` belongs to `build-world.md`; it was
checked here because `dragpoint` uses it and is not exported.

| Function | Calls | Exported | Maps | Differences between the checking program and the oracle |
|---|---:|---:|---:|---:|
| `inside` | 51531 | 51439 | 55 | 0 |
| `updatesector` | 51546 | 51481 | 55 | 0 |
| `updatesectorz` | 51500 | 51499 | 55 | 0 |
| `getzsofslope` | 51500 | 48344 | 55 | 0 |
| `getceilzofslope` | 51500 | 48148 | 55 | 0 |
| `getflorzofslope` | 51500 | 48467 | 55 | 0 |
| `alignceilslope`, `alignflorslope` | 51500 | 51487 | 55 | 0 |
| `nextsectorneighborz` | 51500 | 49231 | 55 | 0 |
| `dragpoint` | 51500 | 51495 | 55 | 0 |
| `rotatepoint` | 51500 | 7074 | - | 0 |
| `lastwall` | 51500 | 0 | 55 | 0 |
| `getwalldist` | 51500 | 51457 | 55 | 0 |
| `getsectordist` | 51500 | 51435 | 55 | 0 |
| `clipinsideboxline` | 51500 | 4451 | - | 0 |
| `clipinsidebox` | 51500 | 51497 | 55 | 0 |
| `rintersect`, `rayintersect` | 51500 | 4169 | - | 0 |
| `lintersect` | 51500 | 4221 | - | 0 |
| `getzrange` | 80501 | 80298 | 55 | 0 |
| `hitscan` | 109504 | 109504 | 55 | 0 |
| `cansee` | 80502 | 80502 | 55 | 0 |
| `neartag` | 51503 | 51503 | 55 | 0 |
| `clipmove` | 109504 | 109504 | 55 | 0 |
| `pushmove` | 51501 | 51476 | 55 | 0 |
| total | 1358592 | 1108682 | | 0 |

### 13.3 Behaviours exercised

Two views of what the call sets (and the vector tables, which are drawn from
them by outcome class, edge cases first) exercise. First, calls by outcome:

| Function | Outcome class | Calls |
|---|---|---:|
| `inside` | 1 | 26086 |
| `inside` | 0 | 22817 |
| `inside` | -1 | 2597 |
| `updatesector` | changed | 26349 |
| `updatesector` | same sector | 15886 |
| `updatesector` | sector lost | 9265 |
| `updatesectorz` | changed | 22249 |
| `updatesectorz` | same sector | 16696 |
| `updatesectorz` | sector lost | 12555 |
| `nextsectorneighborz` | found | 25800 |
| `nextsectorneighborz` | none | 25700 |
| `dragpoint` | 2 walls moved | 27384 |
| `dragpoint` | 1 wall moved | 14932 |
| `dragpoint` | 3 walls moved | 8069 |
| `dragpoint` | 4 walls moved | 1067 |
| `dragpoint` | 5 walls moved | 37 |
| `dragpoint` | 6 or more walls moved | 11 |
| `getsectordist` | outside | 29416 |
| `getsectordist` | inside | 22084 |
| `clipinsideboxline` | 0 | 28267 |
| `clipinsideboxline` | 2 | 12781 |
| `clipinsideboxline` | 1 | 10452 |
| `clipinsidebox` | 1 | 18320 |
| `clipinsidebox` | 0 | 18103 |
| `clipinsidebox` | 2 | 15077 |
| `rintersect` | rayintersect, none | 17384 |
| `rintersect` | rintersect, none | 16790 |
| `rintersect` | rintersect, intersection | 9202 |
| `rintersect` | rayintersect, intersection | 8124 |
| `lintersect` | none | 39531 |
| `lintersect` | intersection | 11969 |
| `getzrange` | ceiling: start sector, floor: start sector | 62089 |
| `getzrange` | ceiling: start sector, floor: floor sprite | 3019 |
| `getzrange` | ceiling: start sector, floor: face sprite | 2837 |
| `getzrange` | ceiling: floor sprite, floor: start sector | 2731 |
| `getzrange` | ceiling: face sprite, floor: start sector | 2694 |
| `getzrange` | sectnum < 0 | 1576 |
| `getzrange` | ceiling: start sector, floor: neighbour sector | 1570 |
| `getzrange` | ceiling: neighbour sector, floor: start sector | 1167 |
| `getzrange` | ceiling: start sector, floor: wall sprite | 938 |
| `getzrange` | ceiling: wall sprite, floor: start sector | 905 |
| `getzrange` | ceiling: neighbour sector, floor: neighbour sector | 598 |
| `getzrange` | ceiling: floor sprite, floor: face sprite | 63 |
| `getzrange` | ceiling: floor sprite, floor: floor sprite | 55 |
| `getzrange` | ceiling: neighbour sector, floor: face sprite | 41 |
| `getzrange` | ceiling: face sprite, floor: face sprite | 38 |
| `getzrange` | ceiling: wall sprite, floor: wall sprite | 36 |
| `getzrange` | ceiling: wall sprite, floor: neighbour sector | 34 |
| `getzrange` | ceiling: floor sprite, floor: neighbour sector | 26 |
| `getzrange` | ceiling: wall sprite, floor: floor sprite | 24 |
| `getzrange` | ceiling: neighbour sector, floor: wall sprite | 21 |
| `getzrange` | ceiling: face sprite, floor: floor sprite | 14 |
| `getzrange` | ceiling: face sprite, floor: neighbour sector | 12 |
| `getzrange` | ceiling: neighbour sector, floor: floor sprite | 6 |
| `getzrange` | ceiling: wall sprite, floor: face sprite | 4 |
| `getzrange` | ceiling: face sprite, floor: wall sprite | 1 |
| `getzrange` | ceiling: floor sprite, floor: wall sprite | 1 |
| `hitscan` | one-sided wall | 45930 |
| `hitscan` | two-sided wall | 16880 |
| `hitscan` | flat floor or ceiling | 13048 |
| `hitscan` | nothing hit | 9664 |
| `hitscan` | face sprite | 9095 |
| `hitscan` | floor sprite | 5732 |
| `hitscan` | wall sprite | 4259 |
| `hitscan` | floor or ceiling of a sloped sector | 3460 |
| `hitscan` | sectnum < 0 | 1432 |
| `cansee` | 0 | 61615 |
| `cansee` | 1 | 18885 |
| `neartag` | sector no, wall no, sprite no | 47047 |
| `neartag` | sector yes, wall no, sprite no | 2264 |
| `neartag` | sector no, wall no, sprite yes | 1997 |
| `neartag` | sector yes, wall no, sprite yes | 91 |
| `neartag` | sector no, wall yes, sprite no | 68 |
| `neartag` | sector yes, wall yes, sprite no | 29 |
| `neartag` | sector no, wall yes, sprite yes | 3 |
| `neartag` | sector yes, wall yes, sprite yes | 1 |
| `clipmove` | no hit, same sector, goal reached | 41073 |
| `clipmove` | no hit, same sector, goal reached, tracenum 1 | 22391 |
| `clipmove` | hit wall, same sector, stopped short | 9101 |
| `clipmove` | no hit, new sector, goal reached | 8791 |
| `clipmove` | hit wall, same sector, stopped short, tracenum 1 | 5274 |
| `clipmove` | no hit, new sector, goal reached, tracenum 1 | 4737 |
| `clipmove` | no hit, sector lost, goal reached | 3270 |
| `clipmove` | hit wall, new sector, stopped short | 3202 |
| `clipmove` | hit face sprite, same sector, stopped short | 2461 |
| `clipmove` | no hit, sector lost, goal reached, tracenum 1 | 1701 |
| `clipmove` | hit wall, new sector, stopped short, tracenum 1 | 1367 |
| `clipmove` | hit face sprite, same sector, stopped short, tracenum 1 | 1319 |
| `clipmove` | hit wall sprite, same sector, stopped short | 872 |
| `clipmove` | no hit, sector lost, not moved | 864 |
| `clipmove` | hit wall, sector lost, stopped short | 537 |
| `clipmove` | no hit, sector lost, not moved, tracenum 1 | 517 |
| `clipmove` | hit wall sprite, same sector, stopped short, tracenum 1 | 399 |
| `clipmove` | hit face sprite, new sector, stopped short | 338 |
| `clipmove` | hit wall, sector lost, stopped short, tracenum 1 | 248 |
| `clipmove` | hit floor sprite, same sector, stopped short | 226 |
| `clipmove` | hit face sprite, new sector, stopped short, tracenum 1 | 155 |
| `clipmove` | hit floor sprite, same sector, stopped short, tracenum 1 | 121 |
| `clipmove` | hit wall sprite, new sector, stopped short | 120 |
| `clipmove` | hit wall, same sector, not moved, tracenum 1 | 102 |
| `clipmove` | hit face sprite, sector lost, stopped short | 65 |
| `clipmove` | hit face sprite, sector lost, stopped short, tracenum 1 | 46 |
| `clipmove` | hit wall sprite, sector lost, stopped short | 38 |
| `clipmove` | hit wall sprite, new sector, stopped short, tracenum 1 | 38 |
| `clipmove` | hit wall, same sector, not moved | 33 |
| `clipmove` | hit floor sprite, new sector, stopped short | 29 |
| `clipmove` | hit floor sprite, new sector, stopped short, tracenum 1 | 12 |
| `clipmove` | hit floor sprite, sector lost, stopped short | 11 |
| `clipmove` | hit wall sprite, same sector, not moved, tracenum 1 | 11 |
| `clipmove` | hit wall sprite, sector lost, stopped short, tracenum 1 | 9 |
| `clipmove` | hit floor sprite, sector lost, stopped short, tracenum 1 | 5 |
| `clipmove` | hit face sprite, same sector, not moved, tracenum 1 | 4 |
| `clipmove` | hit floor sprite, same sector, not moved, tracenum 1 | 3 |
| `clipmove` | hit wall, new sector, not moved, tracenum 1 | 3 |
| `clipmove` | hit wall, sector lost, not moved, tracenum 1 | 2 |
| `clipmove` | hit floor sprite, same sector, not moved | 2 |
| `clipmove` | hit wall sprite, sector lost, not moved, tracenum 1 | 1 |
| `clipmove` | hit wall sprite, same sector, not moved | 1 |
| `clipmove` | hit wall, sector lost, not moved | 1 |
| `pushmove` | returns 0, not moved, same sector | 36336 |
| `pushmove` | returns 0, position moved, same sector | 11286 |
| `pushmove` | returns 0, position moved, new sector | 1963 |
| `pushmove` | returns -1, not moved, sector lost | 957 |
| `pushmove` | returns 0, position moved, sector lost | 564 |
| `pushmove` | returns -1, position moved, same sector | 300 |
| `pushmove` | returns -1, position moved, new sector | 59 |
| `pushmove` | returns -1, not moved, same sector | 24 |
| `pushmove` | returns 0, not moved, sector lost | 5 |
| `pushmove` | returns -1, not moved, new sector | 4 |
| `pushmove` | returns -1, position moved, sector lost | 2 |

Second, how often individual rules and branches of the four files were taken,
counted by the checking program on 797,500 of those calls (one run over all
55 maps) in which it agreed with the oracle on every call:

| Function | Rule or branch | Times taken |
|---|---|---:|
| `cansee` | blocked by a masked two-sided wall | 299 |
| `cansee` | blocked by a one-sided wall | 26812 |
| `cansee` | blocked by the height of the sector being entered | 5727 |
| `cansee` | blocked by the height of the sector being left | 4675 |
| `cansee` | flood completed, target sector not reached | 1262 |
| `cansee` | flood completed, target sector reached | 10499 |
| `clipmove` | curb point is the path/wall intersection | 61744 |
| `clipmove` | curb point is the start position | 441290 |
| `clipmove` | final sector found in the work list | 73040 |
| `clipmove` | final sector from the all-sector search: height inside | 1172 |
| `clipmove` | final sector from the all-sector search: nearest by height | 1073 |
| `clipmove` | final sector from the all-sector search: none | 4344 |
| `clipmove` | floor sprite adds 0 line(s) | 3271 |
| `clipmove` | floor sprite adds 1 line(s) | 1984 |
| `clipmove` | floor sprite adds 2 line(s) | 919 |
| `clipmove` | keep-away moved the goal | 700 |
| `clipmove` | line hit in round 1 | 20447 |
| `clipmove` | line hit in round 2 | 1851 |
| `clipmove` | line hit in round 3 | 98 |
| `clipmove` | one-sided floor sprite excluded | 3018 |
| `clipmove` | one-sided wall sprite seen from behind adds nothing | 10364 |
| `clipmove` | reversal exit in round 2 (sector not updated) | 1369 |
| `clipmove` | reversal exit in round 3 (sector not updated) | 39 |
| `clipmove` | trace gives up after 256 back-off steps | 179 |
| `clipmove` | trace stopping point needed back-off steps | 22767 |
| `clipmove` | two-sided wall blocks by the curb rule | 99887 |
| `clipmove` | two-sided wall blocks by wall mask | 9882 |
| `clipmove` | two-sided wall is open by the curb rule | 403147 |
| `clipmove` | wall sprite, back line | 2610 |
| `clipmove` | wall sprite, end line | 9108 |
| `clipmove` | wall sprite, front line | 12317 |
| `getzrange` | neighbour excluded by ceiling height gate | 16363 |
| `getzrange` | neighbour excluded by floor height gate | 34079 |
| `getzrange` | neighbour heights considered | 14015 |
| `getzrange` | neighbour listed through the outer box only | 109710 |
| `getzrange` | one-sided floor sprite excluded | 14138 |
| `getzrange` | sprite candidate at equal height loses the tie | 3454 |
| `getzrange` | sprite candidate, alignment 0 | 11693 |
| `getzrange` | sprite candidate, alignment 16 | 4899 |
| `getzrange` | sprite candidate, alignment 32 | 8992 |
| `getzrange` | two-sided wall excluded by wall mask | 3636 |
| `hitscan` | face sprite accepted | 8514 |
| `hitscan` | face sprite accepted at equal distance | 129 |
| `hitscan` | flat ceiling accepted | 4714 |
| `hitscan` | flat floor accepted | 8090 |
| `hitscan` | floor sprite accepted | 4393 |
| `hitscan` | floor sprite accepted at equal distance | 1115 |
| `hitscan` | one-sided floor sprite excluded | 9005 |
| `hitscan` | one-sided wall hit | 40455 |
| `hitscan` | one-sided wall sprite seen from behind skipped | 27398 |
| `hitscan` | ray passes through an opening | 52125 |
| `hitscan` | sloped ceiling accepted | 1010 |
| `hitscan` | sloped floor accepted | 886 |
| `hitscan` | surface point rejected, not inside the sector | 15281 |
| `hitscan` | two-sided wall hit above or below the opening | 15620 |
| `hitscan` | two-sided wall hit by wall mask | 606 |
| `hitscan` | wall at equal distance does not replace | 226 |
| `hitscan` | wall sprite accepted | 3534 |
| `hitscan` | wall sprite accepted at equal distance | 144 |
| `hitscan` | wall sprite missed by height | 3829 |
| `neartag` | tagged sprite found, alignment 0 | 1030 |
| `neartag` | tagged sprite found, alignment 16 | 166 |
| `neartag` | tagged sprite found, alignment 32 | 38 |
| `neartag` | tagged wall or sector boundary found | 1276 |
| `pushmove` | 32 pushes exhausted, returns -1 | 203 |
| `pushmove` | pass 1 | 26900 |
| `pushmove` | pass 2 | 7332 |
| `pushmove` | pass 3 | 3092 |
| `pushmove` | pass 4 or later | 5428 |
| `pushmove` | push | 23986 |
| `pushmove` | push by the wall one past the sector (reverse pass) | 134 |
| `pushmove` | push used all 16 steps | 12950 |
| `pushmove` | reverse pass visits the spare wall entry | 140 |
| `pushmove` | sector lost, returns 0 | 296 |
| `pushmove` | two-sided wall is open by the curb rule | 25728 |
| `pushmove` | two-sided wall pushes by the curb rule | 5540 |

Not exercised by any call: a sector work list reaching 512 entries; a clip
line list reaching 4096; a sloped surface whose first wall has zero length;
sprite alignment 48; in the
`clipmove` slide projection the two guards `len2 <= 0` and
`(abs(dot) >> 11) >= len2` (they need a clip line longer than about 46,000
units or a remainder of more than 2,000 line lengths). Those rules are
`[static]`. `clipmoveboxtracenum == 2` was checked separately (12,000 calls
on E1M1 and E3M3, no difference); those calls are not in the exported sets.

**Independent replay.** A second implementation was written from these four
files and `build-math.md` alone, by a reader with no access to the oracle's
source or to the checking program, and replayed against the exported call
sets: 1,108,682 of 1,108,682 calls and all vector rows printed in these
files were reproduced by its first version, without correction. Its probes
(swapping in an alternative reading and replaying) also showed what the
exported calls cannot distinguish; these rules are stated as the oracle's
source has them and remain `[static]` in that respect:

- `cansee` with a negative sector number (confirmed separately: two harness
  calls return 0, not exported);
- `neartag`: the `hitag` half of "tagged" (wall and sprite `hitag` are zero
  in every map as loaded; sectors have a few) and the 64-bit facing products
  (32-bit wrapping products give the same results on all calls);
- the face test's `bot == 0` exit (unreachable after `topt <= 0` unless the
  products wrap) and the trace's `bot == 0` skip (never taken);
- `pushmove` on a zero-length wall (`getangle(0, 0)`);
- wrapping versus exact arithmetic inside `clipinsideboxline`, the
  quadrilateral test, `getzrange`, `cansee`, `clipmove` and `pushmove`: on
  Blood's coordinate range both give the same results for every call. The
  wraps that calls do pin are those of the ray intersection, `lintersect`,
  the two align functions and single `hitscan` and face-test calls.

### 13.4 Reproduction difficulty

For planning the implementation and its replay tests, from hardest to
easiest to reproduce exactly:

1. `clipmove`: the result depends on the exact order of the clip line list
   (sector flood order, wall order, five lines per wall, sprite chain order),
   on the trace scanning that list backwards with strict and non-strict
   comparisons mixed, on the back-off search for the stopping point, on the
   32-bit reduction in the slide projection, on the unit-step keep-away, on
   the reversal exit that skips the sector update, and on a final sector
   search with its own ordering. Any one wrong detail changes positions by a
   unit and the simulation diverges.
2. `pushmove`: the alternating pass direction with the off-by-one reverse
   sequence, `getangle` and `sintable` rounding in the push step, the 15
   tested steps plus one untested, and the interplay with `updatesector`.
3. `hitscan`: candidate order (ceiling, floor, walls, sprites per sector,
   sectors in discovery order), three different tie rules, the `t < 2` limit
   on surfaces, the fixed-point chain for sloped surfaces, and wrapping
   products in the facing tests.
4. `getzrange`: the two-stage box test (sector listed but not contributing),
   flat heights in the gate versus sloped heights in the contribution, and
   the floor sprite corner growth.
5. `cansee`, `neartag`: short rules, but half-open intervals and the
   accumulation of `neartag` outputs are easy to get subtly wrong.
6. `inside`, `updatesector`, slope heights and the helpers: one formula each;
   the risk is only in wrapping and in the order of the fallback search.

## Appendix A. Harness fixture format

The call sets are exported for replay tests to
`$B64_WORK/fixtures/api-harness/` (never committed), each distinct call
once. They contain integers, map names and public API and field names only.

### A.1 World snapshot `world/<MAP>.txt`

One file per map, the state every call of that map ran against. Text, one
record per line, fields separated by single spaces, decimal integers. Lines
beginning with `#` are comments. Each field is printed as the value of its
type in the map format: `cstat`, `ceilingstat`, `floorstat` unsigned 16-bit;
`clipdist`, `xrepeat`, `yrepeat` unsigned 8-bit; `xoffset`, `yoffset` and the
tile offsets `xofs`, `yofs` signed 8-bit; `lotag`, `hitag`, `ang`, `picnum`,
the slope values and all indices signed 16-bit; coordinates and heights
signed 32-bit.

| Line | Fields |
|---|---|
| `counts` | `numsectors numwalls numsprites` (`numsprites` = number of sprites in the world) |
| `global` | `clipmoveboxtracenum hitscangoal.x hitscangoal.y` (defaults for calls that do not override them) |
| `sector` | `index wallptr wallnum ceilingz floorz ceilingstat floorstat ceilingheinum floorheinum lotag hitag headspritesect` |
| `wall` | `index x y point2 nextwall nextsector cstat lotag hitag` |
| `sparewall` | `x y point2 nextwall nextsector cstat` of the table entry at index `numwalls` (section 12 item 4); its `lotag` and `hitag` are 0 |
| `sprite` | `index x y z cstat picnum clipdist xrepeat yrepeat xoffset yoffset sectnum statnum ang lotag hitag nextspritesect` |
| `tile` | `picnum sizx sizy xofs yofs` for every tile with a non-zero size or offset; all other tiles are 0 0 0 0 |

Sprites not listed are not in the world. `headspritesect` and
`nextspritesect` give each sector's chain (-1 ends it). Sector, wall and
sprite fields not listed are not read by any function specified here.

### A.2 Call files `<function>/<MAP>.txt`

One call per line: the integer inputs, the token `=>`, the integer outputs.
The first line is a comment naming the columns. Map-independent helpers
(`clipinsideboxline`, `rintersect`, `rayintersect`, `lintersect`,
`rotatepoint`) are in `<function>/NOMAP.txt`. A call never changes the
snapshot: functions that modify the world (`dragpoint`, `alignceilslope`,
`alignflorslope`) were followed by a restore. An output printed as
`1431655765` (0x55555555) is a canary: the function did not write it.

| Function directory | Inputs | Outputs |
|---|---|---|
| `inside` | `x y sectnum` | result |
| `updatesector` | `x y sectnum` | `sectnum` |
| `updatesectorz` | `x y z sectnum` | `sectnum` |
| `getzsofslope` | `sectnum x y` | `ceilz florz` |
| `getceilzofslope`, `getflorzofslope` | `sectnum x y` | z |
| `alignceilslope`, `alignflorslope` | `sectnum x y z` | `heinum stat` of that surface afterwards |
| `nextsectorneighborz` | `sectnum refz topbottom direction` | result |
| `dragpoint` | `wallnum x y` | count, then the indices (ascending) of every wall whose x or y changed |
| `rotatepoint` | `pivot.x pivot.y p.x p.y ang` | `out.x out.y` |
| `getwalldist` | `x y wallnum` | `dist out.x out.y` |
| `getsectordist` | `x y sectnum` | `dist out.x out.y` |
| `clipinsideboxline` | `x y x1 y1 x2 y2 walldist` | result |
| `clipinsidebox` | `x y wallnum walldist` | result |
| `rintersect`, `rayintersect` | `x1 y1 z1 vx vy vz x3 y3 x4 y4` | `result intx inty intz` |
| `lintersect` | `x1 y1 z1 x2 y2 z2 x3 y3 x4 y4` | `result intx inty intz` |
| `getzrange` | `x y z sectnum walldist cliptype` | `ceilz ceilhit florz florhit` |
| `hitscan` | `x y z sectnum vx vy vz cliptype hitscangoal.x hitscangoal.y` | `result hit.sect hit.wall hit.sprite hit.x hit.y hit.z` |
| `cansee` | `x1 y1 z1 sect1 x2 y2 z2 sect2 wallmask` | result |
| `neartag` | `x y z sectnum ang neartagrange tagsearch` | `neartagsector neartagwall neartagsprite neartaghitdist` |
| `clipmove` | `x y z sectnum xvect yvect walldist ceildist flordist cliptype clipmoveboxtracenum` | `result x y z sectnum` |
| `pushmove` | `x y z sectnum walldist ceildist flordist cliptype` | `result x y z sectnum` |
