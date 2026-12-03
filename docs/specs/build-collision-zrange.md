# Build API: `getzrange` (Blood level)

Part of `build-collision.md`; its conventions (sections 2 and 3: wrapping
arithmetic, clip masks, object codes, sector work list, sprite geometry) apply
here. Every rule in this file is `[oracle harness]` in the sense of that
file's introduction (re-implemented from this text and compared with the
oracle, section 13 there) unless marked otherwise.

## 1. Signature and purpose

```
void getzrange(const vec3 *pos, int16 sectnum,
               int32 *ceilz, int32 *ceilhit, int32 *florz, int32 *florhit,
               int32 walldist, uint32 cliptype)
```

For a square of half-size `walldist` centred on `pos` (x, y) at height
`pos.z`, find the lowest thing above (`ceilz`, the largest z among ceilings
and sprite undersides that count) and the highest thing below (`florz`, the
smallest z among floors and sprite tops that count), and report what each is
as an object code (`build-collision.md` 2.5): a sector or a sprite. Walls are
never reported; they only decide which neighbouring sectors take part.
Nothing in the world is modified. The game's wrapper `getzrange_old` passes
x, y, z separately.

Inputs: `pos` is not required to be inside `sectnum`; no test is made.

## 2. Result when `sectnum < 0`

`ceilz = -2147483648`, `ceilhit = -1`, `florz = 2147483647`, `florhit = -1`.

## 3. Start values

```
(ceilz, florz) = getzsofslope(sectnum, pos.x, pos.y)
ceilhit = florhit = 16384 + sectnum
```

## 4. Neighbouring sectors

Let `e = walldist + 1025` and the **outer box** be
`xmin = pos.x - e`, `xmax = pos.x + e`, `ymin = pos.y - e`, `ymax = pos.y + e`.

A sector work list (`build-collision.md` 2.6) starts with `sectnum`. For each
listed sector, in list order, each of its walls in order is examined; walls
with `nextsector < 0` are ignored. With P1, P2 the wall's points,
`dx = P2.x - P1.x`, `dy = P2.y - P1.y` and `k = nextsector`, the wall goes
through the following tests **in this order**; the first that fails ends the
examination of that wall.

| # | Test (the wall continues when it holds) |
|---|---|
| a | not (both `P1.x`, `P2.x` < `xmin`), not (both > `xmax`), not (both `P1.y`, `P2.y` < `ymin`), not (both > `ymax`) |
| b | `pos` is in front of the wall: not `dx*(pos.y - P1.y) < (pos.x - P1.x)*dy` |
| c | `A < B`, where `A = dx*((ymin if dx > 0 else ymax) - P1.y)` and `B = dy*((xmax if dy > 0 else xmin) - P1.x)` |
| d | the wall is not masked (`wall.cstat & wallmask == 0`) |
| e | height gate, using the **flat** `ceilingz` and `floorz` of sector k. The wall is dropped when k's ceiling is an ordinary (not parallaxed) one and `pos.z <= ceilingz + 768`; it is also dropped when k's floor is an ordinary one and `pos.z >= floorz - 768`. Otherwise it continues. "Parallaxed" = bit 0 of `ceilingstat` / `floorstat` set |
| f | (no test) sector k is appended to the work list if it is not in it |
| g | inner box, 1024 smaller on every side: not (both x < `xmin + 1024`), not (both x > `xmax - 1024`), not (both y < `ymin + 1024`), not (both y > `ymax - 1024`) |
| h | `A' < B'`, where `A' = A + abs(dx)*1024` and `B' = B - abs(dy)*1024` (formed as: add `dx*1024` to A when `dx > 0`, else subtract it; subtract `dy*1024` from B when `dy > 0`, else add it; wrapping) |

A wall that passes a to h contributes sector k's heights at the query point:

```
(cz, fz) = getzsofslope(k, pos.x, pos.y)
if cz > ceilz:  ceilz = cz;  ceilhit = 16384 + k
if fz < florz:  florz = fz;  florhit = 16384 + k
```

Notes:

- Tests a to c say that the wall's line reaches the outer box; g and h repeat
  the test for the inner box of half-size `walldist + 1`. A neighbour reached
  only through the outer box joins the work list (its own walls and its
  sprites are examined) but does not contribute its own floor and ceiling.
- Test e uses flat heights, the contribution uses sloped heights.
- Test e means: a neighbour is ignored entirely when the query height is not
  more than 768 below its ceiling or not more than 768 above its floor
  (3 x 256, three "steps"), unless that surface is parallaxed.
- Both comparisons are strict: equal heights keep the earlier object, the
  start sector first.

## 5. Sprites

Only when `sprmask != 0`. After the neighbour scan is complete, for each
sector of the final work list in list order, each sprite of the sector in
chain order that is eligible (`sprite.cstat & sprmask != 0`) is tested
according to its alignment (`build-collision.md` section 3 for `ztop`,
`zbot`, E1, E2, Q0..Q3 and `quad`). A sprite that passes its test is a
**candidate** with an underside `u` and a top `v`:

| Alignment | Candidate when | `u` (underside) | `v` (top) |
|---|---|---|---|
| face (0) | `abs(p.x - pos.x) <= r` and `abs(p.y - pos.y) <= r`, with `r = walldist + (p.clipdist << 2) + 1` | `zbot` | `ztop` |
| wall (16) | `clipinsideboxline(pos.x, pos.y, E1.x, E1.y, E2.x, E2.y, walldist + 1) != 0` | `zbot` | `ztop` |
| floor (32) | not excluded by the one-sided rule, and `quad(V0, V1, V2, V3) == 1` (below) | `p.z` | `p.z` |

Floor sprites:

- One-sided rule: when `p.cstat & 64` is set the sprite is excluded if
  `(pos.z > p.z)` equals `(p.cstat & 8 == 0)`. So an ordinary one-sided floor
  sprite is seen only from above or level (`pos.z <= p.z`) and a y-flipped one
  only from strictly below.
- Corners relative to the query point and grown by the wall distance:

```
m  = walldist + 4
gx = mulscale(sintable[(a + 256) & 2047], m, 14)
gy = mulscale(sintable[(a - 256) & 2047], m, 14)
V0 = (Q0.x - pos.x + gx,  Q0.y - pos.y + gy)
V1 = (Q1.x - pos.x - gy,  Q1.y - pos.y + gx)
V2 = (Q2.x - pos.x - gx,  Q2.y - pos.y - gy)
V3 = (Q3.x - pos.x + gy,  Q3.y - pos.y - gx)
```

A candidate is applied like this:

```
if pos.z > u and u > ceilz:  ceilz = u;  ceilhit = 49152 + spritenum
if pos.z < v and v < florz:  florz = v;  florhit = 49152 + spritenum
```

So a sprite acts as a ceiling when its underside is strictly above the query
height and as a floor when its top is strictly below it; a query height inside
the sprite's own extent (`ztop <= pos.z <= zbot`) gets nothing from it. All
comparisons are strict: on equal heights a sector wins over a sprite and an
earlier sprite over a later one.

The calling game clears the blocking bits of the moving sprite itself before
the call and restores them afterwards `[static]`; the engine has no notion of
"self".

## 6. Order summary

1. start sector heights;
2. neighbours: sectors in work-list order, walls in order;
3. sprites: sectors in final work-list order, chain order.

## 7. Vectors

Map state and conventions: `build-collision.md` 13.1. `cliptype` is printed
in hexadecimal. Object codes: 16384 + sector, 49152 + sprite.

| map | x | y | z | sectnum | walldist | cliptype | ceilz | ceilhit | florz | florhit |
|---|---|---|---|---|---|---|---|---|---|---|
| E1M1 | 25051 | 37832 | -28672 | -1 | 128 | 0x00010001 | -2147483648 | -1 | 2147483647 | -1 |
| E1M1 | -6400 | 30208 | -2048 | -1 | 128 | 0x00010001 | -2147483648 | -1 | 2147483647 | -1 |
| E1M1 | 6800 | 31052 | -24296 | 87 | 256 | 0x01000001 | -45056 | 16471 | -12288 | 16471 |
| E1M1 | -9471 | 30947 | -15024 | 2 | 256 | 0x00010001 | -40960 | 16386 | -11264 | 16411 |
| E1M1 | 20166 | 32731 | -26623 | 128 | 512 | 0x01000040 | -26624 | 16512 | -16544 | 49466 |
| E1M1 | -3392 | 32708 | -26897 | 150 | 256 | 0x01000001 | -40960 | 16534 | -26597 | 49601 |
| E1M1 | 11806 | 29569 | -49153 | 80 | 256 | 0x01000001 | -40960 | 16464 | -40960 | 49480 |
| E1M1 | 21642 | 26632 | 2047 | 72 | 256 | 0x00010001 | -28672 | 16455 | 2048 | 16456 |
| E1M1 | 21035 | 26990 | -7077 | 73 | 320 | 0x00000000 | -30720 | 16456 | -2048 | 16458 |
| E1M1 | 7049 | 28607 | 9428 | 122 | 128 | 0x01000001 | -6144 | 16436 | 9728 | 49459 |
| E3M3 | 56744 | -43128 | -11168 | 263 | 256 | 0x01000001 | -17408 | 16396 | 3456 | 49164 |
| E1M1 | 3002 | 31904 | -3168 | 120 | 64 | 0x01000001 | -12368 | 49375 | -12288 | 16504 |
| E1M1 | 7187 | 30856 | -20480 | 87 | 64 | 0x01000040 | -22608 | 49272 | -14336 | 16454 |
| E1M1 | 6784 | 30656 | -22528 | 70 | 64 | 0x00010001 | -22624 | 49270 | -21296 | 49274 |
| E1M1 | 7329 | 30649 | -22529 | 70 | 32 | 0x00010001 | -22608 | 49272 | -22528 | 49268 |
| E1M1 | 2553 | 28628 | -22600 | 121 | 256 | 0x01000001 | -23040 | 49427 | -12288 | 16505 |
| E2M5 | -5184 | -12876 | 16684 | 16 | 128 | 0x01000001 | 16256 | 49171 | 18432 | 16386 |
| E1M1 | 11060 | 28909 | -31788 | 122 | 256 | 0x01000001 | -51788 | 49572 | -6054 | 49611 |
| E1M1 | 13997 | 30697 | -12287 | 82 | 0 | 0x00010001 | -12288 | 49280 | -12288 | 16466 |
| E1M1 | 7304 | 30501 | -19936 | 70 | 32 | 0x00010001 | -22528 | 49268 | -17856 | 49275 |
| E3M3 | 78991 | -44002 | 41032 | 15 | 128 | 0x01000001 | 27648 | 49210 | 59392 | 49220 |
| E1M1 | 9455 | 16896 | -12544 | -1 | 256 | 0x01000040 | -2147483648 | -1 | 2147483647 | -1 |
| E1M1 | 3072 | 35328 | -26624 | 120 | 128 | 0x00000001 | -45056 | 16504 | -12288 | 16504 |
| E1M1 | -5502 | 36881 | -40370 | 7 | 256 | 0x00010001 | -45056 | 16391 | -12288 | 16396 |
| E1M1 | 8218 | 16284 | -16364 | 118 | 256 | 0x01000001 | -41984 | 16502 | -16064 | 49414 |
| E1M1 | 9186 | 33827 | 3560 | 44 | 96 | 0x01000040 | 2791 | 16428 | 4096 | 49583 |
| E1M1 | 11371 | 29732 | -59980 | 80 | 32 | 0x00010001 | -40960 | 16464 | -40960 | 49480 |
| E1M1 | 21248 | 24060 | -10240 | 61 | 164 | 0x00010001 | -26624 | 16446 | 6144 | 16445 |
| E1M1 | 384 | 35584 | -8192 | 150 | 512 | 0x00000001 | -32599 | 16448 | -9317 | 16448 |
| E1M1 | 2564 | 35183 | -27648 | 120 | 320 | 0x00010001 | -38889 | 16448 | -24192 | 49240 |
| E1M1 | 9024 | 15680 | -12601 | 119 | 32 | 0x00010001 | -12697 | 49412 | -12600 | 16503 |
| E2M5 | -25542 | -16683 | 65068 | 664 | 256 | 0x00010001 | 64768 | 49752 | 67158 | 17043 |
| E1M1 | 7360 | 30656 | -22528 | 70 | 64 | 0x00010001 | -22608 | 49272 | -17856 | 49275 |
| E1M1 | 11265 | 37380 | -23552 | 90 | 164 | 0x01000040 | -31792 | 49608 | -12288 | 16474 |
| E6M4 | 53717 | 40917 | 29057 | 311 | 128 | 0x00010001 | 29056 | 49697 | 34816 | 16697 |
| E1M1 | 13927 | 30584 | -4097 | 82 | 32 | 0x00010001 | -12288 | 49280 | -12288 | 16466 |
| E1M1 | 7463 | 30573 | -22228 | 70 | 32 | 0x00010001 | -22528 | 49268 | -17856 | 49275 |
| E3M3 | 78862 | -44049 | 24032 | 15 | 32 | 0x00010001 | -30720 | 49215 | 27648 | 49210 |
| E2M5 | 2970 | -41630 | 28672 | -1 | 164 | 0x00000001 | -2147483648 | -1 | 2147483647 | -1 |
| E2M5 | -6215 | -5643 | 91136 | 738 | 32 | 0x00000000 | 66560 | 17122 | 99328 | 17122 |
| E2M5 | -53504 | -5888 | 29696 | 233 | 512 | 0x00010001 | -6144 | 16617 | 51200 | 16616 |
| E2M5 | -42623 | -13543 | 20912 | 560 | 256 | 0x01000001 | -6144 | 16944 | 40912 | 50242 |
| E2M5 | -6464 | -13022 | -23968 | 16 | 128 | 0x00010001 | -40960 | 16400 | -6016 | 49164 |
| E2M5 | -26404 | -10147 | 300 | 64 | 256 | 0x01000001 | 8192 | 16448 | 8192 | 49603 |
| E2M5 | -10198 | -19716 | 8192 | 498 | 32 | 0x00010001 | -8192 | 16807 | 24576 | 16882 |
| E2M5 | -22036 | 18965 | 11013 | 280 | 320 | 0x00000000 | -47104 | 16660 | 26624 | 16660 |
| E2M5 | -40646 | -25285 | 59628 | 561 | 128 | 0x01000001 | 59328 | 49658 | 59392 | 16945 |
| E1M1 | 7168 | 30720 | -22528 | 70 | 164 | 0x01000040 | -22608 | 49272 | -21296 | 49274 |
| E2M5 | 5130 | -17134 | 15424 | 466 | 256 | 0x01000001 | 14432 | 49550 | 24576 | 16850 |
| E6M4 | 53709 | 40848 | 32056 | 311 | 128 | 0x00010001 | 29056 | 49697 | 34816 | 16697 |
| E2M5 | -8600 | -11665 | -1352 | 19 | 32 | 0x00010001 | -4352 | 49158 | 24576 | 16403 |
| E1M1 | 7104 | 30592 | -20736 | 70 | 256 | 0x00010001 | -22528 | 49268 | -17856 | 49275 |
| E3M3 | 78841 | -44103 | 31264 | 15 | 32 | 0x00010001 | 27648 | 49210 | 59392 | 49220 |
| E1M1 | 2859 | 33787 | -20480 | -1 | 96 | 0x00010001 | -2147483648 | -1 | 2147483647 | -1 |
| E1M1 | 5541 | 47766 | 11988 | 65 | 128 | 0x00010001 | -8192 | 16449 | 28672 | 16449 |
| E1M1 | 17079 | 18658 | -42239 | 41 | 512 | 0x00010001 | -43008 | 16425 | 14336 | 16424 |
