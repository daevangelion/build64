# Build API: integer math helpers

Status: revision 1 (ApiWorld, dirty side, 2026-11-18). Part of the Build API
specification: `build-api.md` (inventory), `build-world.md`,
`build-sprites.md`, `build-tiles.md`, `build-collision.md`,
`build-render.md`.

Every function here is pure integer arithmetic (the two `fix16` float
conversions excepted) and must give bit-identical results on host and
cart. None may use floating point at run time.

## 0. Evidence and conventions

| Tag | What it is |
|---|---|
| `[oracle math]` | Harness `notes/ApiWorld/hmath.cpp` in the vault, linked against the oracle's engine objects (NBlood 497385d, generic C paths, no assembly), calling the real functions in the compatibility mode Blood selects. Output `math_blood.txt` (151,624 lines, sha256 `251e3f14d07bab2a...`). `chkmath.py` re-implements **the formulas written in this document** and compares every line: 0 mismatches in 11,585 `getangle`, 90,144 `ksqrt`, 1,089 x 12 `mulscale`, 1,056 x 6 `divscale`, 34,848 `scale`/`roundscale`, 3,363 x 6 `dmulscale`, 3,000 `tmulscale16`, 2 x 1,000,120 random numbers, 2,026 `rotatepoint`, 1,056 divisions, 23 CRCs and 53 `fix16` calls. The same run in the port's default mode is identical line for line, so nothing in this file depends on the mode. |
| `[oracle tab]` | Harness `htab.cpp`: dump of the square-root tables, fitted by `chktab.py`. |
| `[data]` | Checked against `tables.dat` of the data extract (8448 bytes, sha256 `1737d2a42f9f1638...`). |
| `[doc BUILD.H]`, `[doc BUILDINF.TXT]` | Ken Silverman's header and notes for game programmers. |
| `[static]` | Read from source; not measured. |

All test vectors in this file were printed by `[oracle math]`; they are
outputs of pure functions and contain no game data.

Conventions used in the formulas:

- `int32`, `int64`, `uint32`: two's complement integers. "wrap32(v)" is
  the value of the low 32 bits of v read as `int32`.
- `a >> n` on a signed value is an arithmetic shift: floor(a / 2^n).
- `trunc(a / b)` is division rounding toward zero (C division).
- `rem(a, b)` = a - b * trunc(a / b) (C `%`, sign of the dividend).
- Products and sums written without a type are exact mathematical
  integers; they fit in `int64` unless a formula says otherwise.

How many game files use each function is in `build-api.md`.

## sintable

`int16_t sintable[2048];` `[doc BUILD.H]`

- Index: an angle in Build units, 2048 to the full turn, masked with 2047
  by the caller. `sintable[a & 2047]` is the sine and
  `sintable[(a + 512) & 2047]` the cosine, both scaled by 16384. `[doc BUILD.H]`
- Values: for 0 <= i <= 512, `sintable[i]` = trunc(16384 * sin(i * pi /
  1024) + 0.0001) evaluated in IEEE double; for 513 <= i <= 1023,
  `sintable[i]` = `sintable[1024 - i]`; for 1024 <= i <= 2047,
  `sintable[i]` = -`sintable[i - 1024]`. `[data: all 2048 entries equal the file; the nearest any 16384*sin value comes to an integer for 1 <= i <= 511 is 0.0012, so the double evaluation is safe]`
- Range -16384..16384 inclusive: `sintable[512]` = 16384, `sintable[1536]`
  = -16384 (the author's notes say 16383; the table says 16384). `[data]`
- Check value: CRC-32 of the table stored as 2048 little-endian `int16`
  is `0xEE1E7ABA`. `[data]` `[oracle math]`
- The oracle does not read `tables.dat`; it computes the table and it is
  byte-identical to the file. `[oracle math]` `[data]`

Source file layout, `tables.dat` (all little endian): `[data: sizes; contents of the first two tables]`
`[static: the meaning of the last three]`

| Offset | Size | Content |
|---:|---:|---|
| 0 | 4096 | `sintable`: 2048 x `int16` |
| 4096 | 1280 | arctangent table (section getangle): 640 x `int16` |
| 5376 | 1024 | text font bitmap |
| 6400 | 1024 | small text font bitmap |
| 7424 | 1024 | brightness (gamma) table |

The engine must not depend on `tables.dat` at run time: the two math
tables are generated at build time from the formulas here and checked
against the CRC values. The fonts and the brightness table are not needed.

Test vectors, **sintable** `[oracle math]`:

| i | sintable[i] |
|---:|---:|
| 0 | 0 |
| 1 | 50 |
| 2 | 100 |
| 3 | 150 |
| 100 | 4948 |
| 255 | 11549 |
| 256 | 11585 |
| 257 | 11620 |
| 511 | 16383 |
| 512 | 16384 |
| 513 | 16383 |
| 767 | 11620 |
| 768 | 11585 |
| 1023 | 50 |
| 1024 | 0 |
| 1025 | -50 |
| 1279 | -11549 |
| 1280 | -11585 |
| 1535 | -16383 |
| 1536 | -16384 |
| 1537 | -16383 |
| 1792 | -11585 |
| 2046 | -100 |
| 2047 | -50 |

Blood's game code does not use `sintable` for its own trigonometry (two
files reference it). It has its own 30-bit table, loaded from the resource
`COSINE.DAT` of the game archive (2048 bytes: 512 little-endian `int32`),
and its own rounding multiply helpers; all of that is game code and is
ported with the game. The engine's part is to deliver that resource.
`[static]`

## getangle

`int32_t getangle(int32_t xvect, int32_t yvect);`

Returns the direction of the vector as an angle 0..2047: 0 points along
+x, 512 along +y, angles grow clockwise as seen on a map with +y down.
`[doc BUILDINF.TXT]` `[oracle math]`

It uses a 1280-entry table `R`:

- `R[i]` for 0 <= i <= 639 is the arctangent table of `tables.dat`
  (offset 4096). The same values are given by trunc(atan((640 - i - 0.5)
  / 160) * (-65536 / pi)) in IEEE double (-65536/pi = -64 * 1024 / pi; the
  nearest any value comes to an integer is 0.0017). `[data: 640 of 640 equal]`
- `R[1279 - i]` = -`R[i]` for 0 <= i <= 639. `[static]` `[oracle math]`
- `R[0]` = -27653, `R[320]` = -23082, `R[639]` = -65, `R[640]` = 65. CRC-32
  of the first 640 entries as little-endian `int16`: `0xEE893D92`. `[data]`

Rules, applied in this order: `[static]` `[oracle math: 11,585 vectors]`

| Case | Result |
|---|---|
| x = 0 and y = 0 | 0 |
| x = 0 | 512 if y > 0, else 1536 |
| y = 0 | 0 if x > 0, else 1024 |
| x = y | 256 if x > 0, else 1280 |
| x = -y | 1792 if x > 0, else 768 |
| abs(x) > abs(y) | ((`R[640 + scale(160, y, x)]` >> 6) + (1024 if x < 0 else 0)) & 2047 |
| otherwise | ((`R[640 - scale(160, x, y)]` >> 6) + 512 + (1024 if y < 0 else 0)) & 2047 |

`scale` is section scale (truncating); `>> 6` is the arithmetic shift of a
negative or positive table entry (floor).

Consequences that an implementation built from `atan2` would get wrong:

- The result is quantised by the table index: the ratio of the smaller
  to the larger component is reduced to one of 161 table entries per
  octant.
- A vector that is almost, but not exactly, on an axis does not return
  the axis angle: `getangle(1000, 1)` = 1, `getangle(1000000, -1)` = 1
  (not 2047), `getangle(1, 2147483647)` = 513, `getangle(4096, -16)` = 1.
  The ratio truncates to table index 640, whose entry 65 gives 1.
- Inputs equal to -2147483648 are outside the domain (the absolute value
  overflows). `[static]`

Test vectors, **getangle** `[oracle math]`:

| xvect | yvect | getangle |
|---:|---:|---:|
| 0 | 0 | 0 |
| 1 | 0 | 0 |
| 0 | 1 | 512 |
| -1 | 0 | 1024 |
| 0 | -1 | 1536 |
| 1 | 1 | 256 |
| -1 | 1 | 768 |
| -1 | -1 | 1280 |
| 1 | -1 | 1792 |
| 2 | 1 | 151 |
| 1 | 2 | 361 |
| -1 | 2 | 663 |
| -2 | 1 | 873 |
| -2 | -1 | 1175 |
| -1 | -2 | 1385 |
| 1 | -2 | 1687 |
| 2 | -1 | 1897 |
| 100 | 1 | 3 |
| 100 | -1 | 2046 |
| 1 | 100 | 510 |
| -1 | 100 | 515 |
| 1000 | 1 | 1 |
| 1024 | 1023 | 255 |
| 1023 | 1024 | 257 |
| 3 | 5 | 336 |
| -3 | 5 | 688 |
| 5 | -3 | 1872 |
| 7 | 16 | 378 |
| -16 | 7 | 890 |
| 127 | 128 | 258 |
| 65536 | 1000 | 5 |
| 1000 | -65536 | 1541 |
| 1000000 | -1 | 1 |
| -1000000 | 3 | 1025 |
| 13421773 | 1000000 | 23 |
| 2147483647 | 1 | 1 |
| 1 | 2147483647 | 513 |
| -2147483647 | 2147483647 | 768 |
| 2147483647 | -1000000 | 1 |
| 40 | 39 | 252 |
| 39 | 40 | 260 |
| -40 | 39 | 772 |
| -39 | -40 | 1284 |
| 16 | 4096 | 513 |
| 4096 | -16 | 1 |

## ksqrt

`int32_t ksqrt(uint32_t num);`

An approximate integer square root. It is **not** floor(sqrt(num)) and
not the nearest integer; callers' results depend on its exact values. The
argument is unsigned 32-bit: game code passes sums of squares that have
wrapped, and the wrapped value is what is used. `[static]` `[oracle math]`

Definition, valid in the mode Blood selects and in the port's default
mode: `[oracle tab: table and shift fit, 0 mismatches]` `[oracle math: 90,144 values]`

1. k = the smallest integer >= 0 with num < 4096 * 4^k. (k = 0 for num <
   4096; k = 1 up to 16383; k = 2 up to 65535; ...; k = 10 for num >=
   2^30.)
2. i = num >> (2k). (0 <= i <= 4095.)
3. T(i) = 2 * floor(sqrt(i * 2^18 + 2^17)), the exact integer square
   root. (724 <= T <= 65530.)
4. ksqrt(num) = T(i) >> (10 - k).

T is a 4096-entry `uint16` table; CRC-32 of it stored little endian is
`0x165E575E`; T(0) = 724, T(1) = 1254, T(2) = 1618, T(3) = 1914, T(100) =
10264, T(1072) = 33534, T(4095) = 65530. `[oracle tab]`

Properties measured on the 90,144 sampled arguments: the result differs
from floor(sqrt(num)) for 5,837 of them and from the nearest integer for
46,341; the largest absolute error is 9.4 (at the top of the range:
`ksqrt(268435456)` = 16387 where the true root is 16384). For num < 4096
the result equals floor(sqrt(num)) only by coincidence of the table.
`[oracle math]`

A third mode of the port (for an older game) uses a different function;
it is not used by Blood and is not specified here. `[static]`

Test vectors, **ksqrt** `[oracle math]`:

| num | ksqrt |
|---:|---:|
| 0 | 0 |
| 1 | 1 |
| 2 | 1 |
| 3 | 1 |
| 4 | 2 |
| 15 | 3 |
| 16 | 4 |
| 17 | 4 |
| 99 | 9 |
| 100 | 10 |
| 1023 | 31 |
| 1024 | 32 |
| 4095 | 63 |
| 4096 | 64 |
| 4097 | 64 |
| 4224 | 65 |
| 10000 | 100 |
| 16383 | 127 |
| 16384 | 128 |
| 17152 | 130 |
| 65535 | 255 |
| 65536 | 256 |
| 65537 | 256 |
| 1048575 | 1023 |
| 1048576 | 1024 |
| 1048577 | 1024 |
| 16777215 | 4095 |
| 16777216 | 4096 |
| 16777217 | 4096 |
| 268435455 | 16382 |
| 268435456 | 16387 |
| 1073741823 | 32765 |
| 1073741824 | 32774 |
| 2147483647 | 46334 |
| 2147483648 | 46346 |
| 4294967294 | 65530 |
| 4294967295 | 65530 |

## mulscale

`int32_t mulscaleN(int32_t a, int32_t b);` for N = 1..32, and
`int32_t mulscale(int32_t a, int32_t b, int32_t n);`

mulscaleN(a, b) = wrap32((a * b) >> N).

The product is exact (64-bit); the shift is arithmetic, so the result is
floor(a * b / 2^N), not rounded toward zero: `mulscale16(-1, 1)` = -1. If
the shifted value does not fit 32 bits the low 32 bits are returned. The
three-argument form takes the shift count from the low 8 bits of `n`.
`[static]` `[oracle math: N = 1, 2, 3, 8, 10, 14, 15, 16, 24, 28, 30, 32]`

Blood's game code uses N = 2, 3, 8, 10, 14, 15, 16, 24, 28, 30. `[static: inventory script]`

Test vectors, **mulscaleN (a, b; one column per N)** `[oracle math]`:

| a | b | N=2 | N=8 | N=14 | N=16 | N=28 | N=30 | N=32 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| 1 | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| -1 | 1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 |
| 7 | -7 | -13 | -1 | -1 | -1 | -1 | -1 | -1 |
| 255 | 256 | 16320 | 255 | 3 | 0 | 0 | 0 | 0 |
| -256 | 255 | -16320 | -255 | -4 | -1 | -1 | -1 | -1 |
| 1000 | -1000 | -250000 | -3907 | -62 | -16 | -1 | -1 | -1 |
| 65536 | 65536 | 1073741824 | 16777216 | 262144 | 65536 | 16 | 4 | 1 |
| -65536 | 65535 | -1073725440 | -16776960 | -262140 | -65535 | -16 | -4 | -1 |
| 16384 | 16384 | 67108864 | 1048576 | 16384 | 4096 | 1 | 0 | 0 |
| -16384 | 16383 | -67104768 | -1048512 | -16383 | -4096 | -1 | -1 | -1 |
| 32767 | -32768 | -268427264 | -4194176 | -65534 | -16384 | -4 | -1 | -1 |
| 100000 | -123456 | 1208567296 | -48225000 | -753516 | -188379 | -46 | -12 | -3 |
| 1048576 | 4096 | 1073741824 | 16777216 | 262144 | 65536 | 16 | 4 | 1 |
| 16777216 | 16777215 | -4194304 | -65536 | -1024 | -256 | 1048575 | 262143 | 65535 |
| 123456789 | -987654321 | -1056953570 | -352059220 | 1001132034 | -823458816 | -454234448 | -113558612 | -28389653 |
| 1073741824 | 2 | 536870912 | 8388608 | 131072 | 32768 | 8 | 2 | 0 |
| 2147483647 | 2147483647 | -1073741824 | -16777216 | -262144 | -65536 | -16 | -4 | 1073741823 |
| -2147483647 | 2147483647 | 1073741823 | 16777215 | 262143 | 65535 | 15 | 3 | -1073741824 |
| 2147483647 | 1 | 536870911 | 8388607 | 131071 | 32767 | 7 | 1 | 0 |
| -2147483647 | -1 | 536870911 | 8388607 | 131071 | 32767 | 7 | 1 | 0 |
| 1073741824 | 1073741824 | 0 | 0 | 0 | 0 | 0 | 1073741824 | 268435456 |
| 123456789 | 65536 | -213565440 | 1540166912 | 493827156 | 123456789 | 30140 | 7535 | 1883 |
| -987654321 | 16384 | 427094016 | 1214632896 | -987654321 | -246913581 | -60282 | -15071 | -3768 |
| 3 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 |
| -7 | 3 | -6 | -1 | -1 | -1 | -1 | -1 | -1 |

## dmulscale

`int32_t dmulscaleN(int32_t a, int32_t b, int32_t c, int32_t d);`
`int32_t tmulscaleN(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f);`

dmulscaleN(a, b, c, d) = wrap32((a * b + c * d) >> N).
tmulscaleN(a, b, c, d, e, f) = wrap32((a * b + c * d + e * f) >> N).

The sum is formed in 64 bits before the shift (the sum of two products
overflows 64 bits only when all four arguments are -2147483648; treat
that as outside the domain). The shift is arithmetic. `[static]`
`[oracle math: dmulscale N = 3, 4, 14, 16, 30, 32; tmulscale16]`

Blood's game code uses `dmulscale4`, `dmulscale16`, `dmulscale30`,
`dmulscale32` and `tmulscale16`; the engine itself needs `dmulscale3`
(slopes) and `dmulscale14` (rotatepoint). `[static: inventory script]`

Test vectors, **dmulscaleN (a, b, c, d; one column per N)** `[oracle math]`:

| a | b | c | d | N=3 | N=4 | N=14 | N=16 | N=30 | N=32 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1303112292 | 947027496 | 346048160 | -1553768878 | -188946724 | 2053010286 | -2145478756 | 537372135 | 648577054 | 162144263 |
| -986282553 | -20564588 | -27303231 | 340892 | 1693869397 | -1300548950 | 426548940 | 106637235 | 18880876 | 4720219 |
| -362911510 | -14894492 | 1410568 | 16174051 | 1419257360 | -1437854968 | 598381316 | 1223337153 | 5055402 | 1263850 |
| -144799760 | 218642 | 34365 | 22099 | -1653832108 | 1320567594 | -1932284528 | -483071132 | -29485 | -7372 |
| 89971502 | -484231 | -255886205 | 720844 | -1225266492 | -612633246 | -1032397059 | 815642559 | -212362 | -53091 |
| 11761349 | 23445 | 4887111 | -565188 | -1561312759 | -780656380 | -151757304 | -37939326 | -2316 | -579 |
| -2727606 | 559694169 | -224169 | -58425 | -1112595669 | -556297835 | 1312273892 | -1819415175 | -1421769 | -355443 |
| -1272237 | 23501136 | -848056597 | -1103818 | -327211440 | -163605720 | -524447772 | 942629881 | 843965 | 210991 |
| -57107 | -9952932 | -32163703 | 179742386 | 165728493 | 82864246 | -633258982 | 1989168902 | -5383615 | -1345904 |
| -2794998 | 1182494 | 895508 | 8154 | 96061318 | 48030659 | -201279688 | -50319922 | -3072 | -768 |
| -1117753 | 70842 | 4792 | -6055725 | -640459641 | 1827253827 | -6604181 | -1651046 | -101 | -26 |
| -65003 | 50 | -128069215 | 113829198 | -459921019 | -229960510 | -713256251 | 895427761 | -13576836 | -3394209 |
| 342522 | 470066910 | 413466 | 228592 | -1255005083 | 1519981106 | 1242998340 | -1836734063 | 150038 | 37509 |
| -147695 | -13290649 | 64016 | -12356316 | 466171810 | 233085905 | 71530790 | 17882697 | 1091 | 272 |
| -32768 | -1000 | 2147483647 | 2 | 540966911 | 270483455 | 264143 | 66035 | 4 | 1 |
| 65535 | -1000 | -2147483647 | 7 | -1887240067 | -943620034 | -921504 | -230376 | -15 | -4 |
| 65536 | -1000 | 0 | 256 | -8192000 | -4096000 | -4000 | -1000 | -1 | -1 |
| -65536 | -1000 | 1 | -1000 | 8191875 | 4095937 | 3999 | 999 | 0 | 0 |
| 100000 | -1000 | -1 | 16383 | -12502048 | -6251024 | -6105 | -1527 | -1 | -1 |
| -123456 | -1000 | 2 | 32767 | 15440191 | 7720095 | 7539 | 1884 | 0 | 0 |
| 1048576 | -1000 | -2 | 65536 | -131088384 | -65544192 | -64008 | -16002 | -1 | -1 |
| 16777215 | -1000 | 3 | -123456 | -2097198171 | -1048599086 | -1024023 | -256006 | -16 | -4 |
| 16777216 | -1000 | 7 | 16777216 | -2082471936 | -1041235968 | -1016832 | -254208 | -16 | -4 |
| 123456789 | -1000 | -7 | 1073741824 | 808246463 | 404123231 | -7993957 | -1998490 | -122 | -31 |
| -987654321 | -1000 | 255 | 0 | -1097261459 | 1598852918 | 60281635 | 15070408 | 919 | 229 |
| 1073741824 | -1000 | 256 | 2 | -1073741760 | 1610612768 | -65536000 | -16384000 | -1000 | -250 |
| 2147483647 | -1000 | -256 | 7 | 2147483549 | -1073741874 | -131072001 | -32768001 | -2001 | -501 |
| -2147483647 | -1000 | 1000 | 256 | -2147451773 | 1073757761 | 131072015 | 32768003 | 2000 | 500 |

Test vectors, **tmulscale16** `[oracle math]`:

| a | b | c | d | e | f | result |
|---:|---:|---:|---:|---:|---:|---:|
| 1303112292 | 947027496 | 346048160 | -1553768878 | 895013428 | -1156030677 | 1133003443 |
| -986282553 | -20564588 | -27303231 | 340892 | 774918700 | -714308584 | 2093329705 |
| -362911510 | -14894492 | 1410568 | 16174051 | 397017874 | -398134713 | -1204876137 |
| -144799760 | 218642 | 34365 | 22099 | -170030053 | -260828761 | 1914950004 |
| 89971502 | -484231 | -255886205 | 720844 | 17219069 | -113552914 | 1045277808 |
| 11761349 | 23445 | 4887111 | -565188 | 16408944 | 56208827 | 1150759471 |
| -2727606 | 559694169 | -224169 | -58425 | 7669341 | 15882492 | 39231173 |
| -1272237 | 23501136 | -848056597 | -1103818 | -9454755 | 16334362 | -1413897689 |
| -57107 | -9952932 | -32163703 | 179742386 | 7126925 | -7397816 | 1184669393 |
| -2794998 | 1182494 | 895508 | 8154 | 2786202 | 2489338 | 55511964 |
| -1117753 | 70842 | 4792 | -6055725 | 763187 | -250898 | -4572830 |
| -65003 | 50 | -128069215 | 113829198 | 356640 | -1543055983 | 1088214437 |
| 342522 | 470066910 | 413466 | 228592 | -319054 | -834668711 | -2068218832 |
| -147695 | -13290649 | 64016 | -12356316 | 978537598 | 476255563 | -1333844303 |
| -36134 | 8283002 | 50311143 | 741173910 | -841162814 | -116664023 | 503255574 |
| 32282 | -292771 | 16508804 | 270196 | -11135813 | 102492070 | -167563738 |
| 25144 | 104330 | -184684 | 28353562 | -106636528 | 9822262 | 1117769837 |
| -62756437 | -756123512 | -687686899 | 376350431 | -51100527 | -16492626 | 403155107 |
| -275207270 | -111711745 | -811650 | -238467 | -63556573 | -10885845 | -1361884599 |
| 33506143 | 28399183 | 2029722 | -8051495 | 32655941 | 4220671 | -806657922 |
| 163014666 | 1119010 | 51516 | -2825 | 10317499 | -2443534 | -1896228645 |
| -125535576 | -10061 | 177301332 | -1572737 | -2447330 | -1063405 | 99062013 |
| -35242129 | -4421 | -4424249 | -106671449 | 538903 | 1968415046 | 1915080978 |
| 26546893 | 205337286 | 19670 | 30377 | 965924 | 26391722 | 1961294525 |

## divscale

`int32_t divscaleN(int32_t a, int32_t b);` for N = 1..32, and
`int32_t divscale(int32_t a, int32_t b, int32_t n);`

divscaleN(a, b) = wrap32(trunc((a * 2^N) / b)).

The dividend is formed in 64 bits; the division rounds **toward zero**
(unlike `mulscale`): `divscale16(-1, 3)` = -21845, `divscale16(1, 3)` =
21845. A quotient that does not fit 32 bits is truncated to its low 32
bits, silently: `divscale16(2147483647, 1)` = -65536. `b` = 0 is outside
the domain (the oracle traps); build64 makes it a fatal error in test
builds. `[static]` `[oracle math: N = 1, 8, 10, 12, 16, 30]`

Blood's game code uses N = 8, 10, 12, 16. `[static: inventory script]`

Test vectors, **divscaleN (a, b; one column per N)** `[oracle math]`:

| a | b | N=8 | N=10 | N=12 | N=16 | N=30 |
|---:|---:|---:|---:|---:|---:|---:|
| 0 | 1 | 0 | 0 | 0 | 0 | 0 |
| 1 | 1 | 256 | 1024 | 4096 | 65536 | 1073741824 |
| 1 | -1 | -256 | -1024 | -4096 | -65536 | -1073741824 |
| -1 | 1 | -256 | -1024 | -4096 | -65536 | -1073741824 |
| 7 | 2 | 896 | 3584 | 14336 | 229376 | -536870912 |
| -7 | 2 | -896 | -3584 | -14336 | -229376 | 536870912 |
| 7 | -2 | -896 | -3584 | -14336 | -229376 | 536870912 |
| -7 | -2 | 896 | 3584 | 14336 | 229376 | -536870912 |
| 1 | 3 | 85 | 341 | 1365 | 21845 | 357913941 |
| -1 | 3 | -85 | -341 | -1365 | -21845 | -357913941 |
| 255 | 256 | 255 | 1020 | 4080 | 65280 | 1069547520 |
| 1000 | -7 | -36571 | -146285 | -585142 | -9362285 | 1227133514 |
| -1000 | 7 | -36571 | -146285 | -585142 | -9362285 | 1227133514 |
| 65536 | 3 | 5592405 | 22369621 | 89478485 | 1431655765 | 1431655765 |
| -65536 | 3 | -5592405 | -22369621 | -89478485 | -1431655765 | -1431655765 |
| 100000 | 4096 | 6250 | 25000 | 100000 | 1600000 | 444596224 |
| -123456 | 1000 | -31604 | -126418 | -505675 | -8090812 | 584115553 |
| 16384 | 16383 | 256 | 1024 | 4096 | 65540 | 1073807364 |
| 32767 | -32768 | -255 | -1023 | -4095 | -65534 | -1073709056 |
| 123456789 | 65536 | 482253 | 1929012 | 7716049 | 123456789 | -213565440 |
| -987654321 | 1048576 | -241126 | -964506 | -3858024 | -61728395 | -2040710144 |
| 2147483647 | 65536 | 8388607 | 33554431 | 134217727 | 2147483647 | -16384 |
| -2147483647 | 65535 | -8388735 | -33554943 | -134219775 | 2147450881 | -536862719 |
| 2147483647 | 2147483647 | 256 | 1024 | 4096 | 65536 | 1073741824 |
| 1 | 2147483647 | 0 | 0 | 0 | 0 | 0 |
| 1048576 | 7 | 38347922 | 153391689 | 613566756 | 1227133513 | 613566756 |
| 2147483647 | 1 | -256 | -1024 | -4096 | -65536 | -1073741824 |

## scale

`int32_t scale(int32_t a, int32_t b, int32_t c);`
`int32_t roundscale(int32_t a, int32_t b, int32_t c);`

scale(a, b, c) = wrap32(trunc((a * b) / c)).
roundscale(a, b, c) = wrap32(trunc((a * b + trunc(c / 2)) / c)).

Exact 64-bit product, division toward zero, low 32 bits of the quotient
(`scale(2147483647, 2147483647, 1)` = 1). `c` = 0 is outside the domain.
`roundscale` adds half the divisor before dividing, which rounds to
nearest only when the product and the divisor have the same sign:
`roundscale(-7, 3, 2)` = -10. `[static]` `[oracle math: 34,848 triples]`

Test vectors, **scale and roundscale** `[oracle math]`:

| a | b | c | scale(a,b,c) | roundscale(a,b,c) |
|---:|---:|---:|---:|---:|
| 0 | 1 | 1 | 0 | 0 |
| 1 | 1 | 1 | 1 | 1 |
| 7 | 3 | 2 | 10 | 11 |
| -7 | 3 | 2 | -10 | -10 |
| 7 | 3 | -2 | -10 | -10 |
| 1 | 1 | 2 | 0 | 1 |
| -1 | 1 | 2 | 0 | 0 |
| 1 | 1 | 3 | 0 | 0 |
| 2 | 1 | 3 | 0 | 1 |
| -2 | 1 | 3 | 0 | 0 |
| 255 | 256 | 7 | 9325 | 9326 |
| 1000 | 1000 | 7 | 142857 | 142857 |
| -1000 | 1000 | 7 | -142857 | -142856 |
| 65536 | 65536 | 3 | 1431655765 | 1431655765 |
| 65536 | -65536 | 65535 | -65537 | -65536 |
| 100000 | -123456 | 1000 | -12345600 | -12345599 |
| 123456789 | 1000 | -7 | -456814958 | -456814958 |
| 2147483647 | 2147483647 | 2147483647 | 2147483647 | 2147483647 |
| 2147483647 | 2 | 3 | 1431655764 | 1431655765 |
| -2147483647 | 2147483647 | 1073741824 | 4 | 5 |
| 16777216 | 16777216 | 65536 | 0 | 0 |
| 1073741824 | 4096 | 255 | 67372036 | 67372036 |
| 32767 | -32768 | 3 | -357903018 | -357903018 |
| 2147483647 | 2147483647 | 1 | 1 | 1 |
| 1 | 1 | -2 | 0 | 0 |
| 3 | 1 | 2 | 1 | 2 |
| 3 | 1 | -2 | -1 | -1 |

## Divide

`int32_t tabledivide32(int32_t n, int32_t d);`
`int64_t tabledivide64(int64_t n, int64_t d);`
`tabledivide32_noinline`: the same function as `tabledivide32`.

Both are trunc(n / d). The names come from a host optimisation that has no
effect on results. `d` = 0 and (`n` = -2147483648, `d` = -1) are outside
the domain. `[static]` `[oracle math: 1,056 pairs]`

Test vectors, **tabledivide32 and tabledivide64** `[oracle math]`:

| n | d | tabledivide32 | tabledivide64 |
|---:|---:|---:|---:|
| 7 | 2 | 3 | 3 |
| -7 | 2 | -3 | -3 |
| 7 | -2 | -3 | -3 |
| -7 | -2 | 3 | 3 |
| 1 | 3 | 0 | 0 |
| -1 | 3 | 0 | 0 |
| 0 | -1 | 0 | 0 |
| 1000 | 7 | 142 | 142 |
| -1000 | 7 | -142 | -142 |
| 65535 | 256 | 255 | 255 |
| -65536 | 255 | -257 | -257 |
| 2147483647 | 2 | 1073741823 | 1073741823 |
| -2147483647 | 2 | -1073741823 | -1073741823 |
| 2147483647 | -1 | -2147483647 | -2147483647 |
| 123456789 | 1000 | 123456 | 123456 |
| -987654321 | 4096 | -241126 | -241126 |
| 1 | 2147483647 | 0 | 0 |
| -1 | 2147483647 | 0 | 0 |
| 100000 | -123456 | 0 | 0 |
| 16777216 | 16777215 | 1 | 1 |
| 3 | 7 | 0 | 0 |

`int32_t klabs(int32_t a);` is the absolute value; -2147483648 is outside
the domain. `int ksgn(int32_t a);` is 1, 0 or -1. `[oracle math]`

Test vectors, **klabs and ksgn** `[oracle math]`:

| a | klabs(a) | ksgn(a) |
|---:|---:|---:|
| 0 | 0 | 0 |
| 1 | 1 | 1 |
| -1 | 1 | -1 |
| 2 | 2 | 1 |
| -2 | 2 | -1 |
| 3 | 3 | 1 |
| 7 | 7 | 1 |
| -7 | 7 | -1 |
| 255 | 255 | 1 |
| 256 | 256 | 1 |
| -256 | 256 | -1 |
| 1000 | 1000 | 1 |
| -1000 | 1000 | -1 |
| 4095 | 4095 | 1 |
| 4096 | 4096 | 1 |
| 16383 | 16383 | 1 |
| 16384 | 16384 | 1 |
| -16384 | 16384 | -1 |
| 32767 | 32767 | 1 |
| -32768 | 32768 | -1 |
| -2147483647 | 2147483647 | -1 |

## krand

`int32_t krand(void);` with the state `int32_t randomseed;` `[doc BUILD.H]`

- State: `randomseed`, 32 bits. Not reset by the engine after start-up;
  initial value 0. `[static]`
- Each call: `randomseed` = wrap32(`randomseed` * 1664525 + 221297); the
  return value is the new state read as unsigned, shifted right by 16:
  0..65535. `[static]` `[oracle math]` `[doc BUILDINF.TXT: range]`

Blood's game code never calls `krand` (no file). It saves and restores
`randomseed` in saved games, so the variable must exist. `[static: inventory script]`

Test vectors, **krand, randomseed set to 0 before the first call** `[oracle math]`:

| call | returns | randomseed after |
|---:|---:|---:|
| 1 | 3 | 221297 |
| 2 | 50085 | -1012577234 |
| 3 | 15424 | 1010864839 |
| 4 | 7989 | 523574924 |
| 5 | 48013 | -1148340851 |
| 6 | 46928 | -1219443046 |
| 7 | 58184 | -481766845 |
| 8 | 5895 | 386383832 |
| 9 | 65008 | -34591127 |
| 10 | 8180 | 536121798 |
| 11 | 19929 | 1306110847 |
| 12 | 28108 | 1842130916 |
| 13 | 20161 | 1321281285 |
| 14 | 50395 | -992257614 |
| 15 | 10053 | 658889339 |
| 16 | 10655 | 698317488 |
| 17 | 41774 | -1557218463 |
| 18 | 13444 | 881101406 |
| 19 | 64781 | -49423561 |
| 20 | 51054 | -949064644 |
| 21 | 45466 | -1315256451 |
| 22 | 11152 | 730877898 |
| 23 | 32987 | -2133071437 |
| 24 | 64710 | -54095736 |

Test vectors, **krand, randomseed set to 17 before the first call** `[oracle math]`:

| call | returns | randomseed after |
|---:|---:|---:|
| 1 | 435 | 28518222 |
| 2 | 20067 | 1315140455 |
| 3 | 57370 | -535148884 |
| 4 | 49229 | -1068662995 |
| 5 | 4099 | 268682170 |
| 6 | 27994 | 1834642659 |
| 7 | 14120 | 925391352 |
| 8 | 43552 | -1440693751 |
| 9 | 41949 | -1545744154 |
| 10 | 6648 | 435724319 |
| 11 | 1142 | 74898436 |
| 12 | 4634 | 303703205 |
| 13 | 59917 | -368182574 |
| 14 | 62250 | -215299813 |
| 15 | 2291 | 150165712 |
| 16 | 5649 | 370262785 |
| 17 | 15797 | 1035316606 |
| 18 | 30379 | 1990943703 |
| 19 | 4222 | 276700252 |
| 20 | 55987 | -625772259 |
| 21 | 28983 | 1899435242 |
| 22 | 48382 | -1124160429 |
| 23 | 58806 | -441044312 |
| 24 | 13530 | 886760185 |

Test vectors, **krand, randomseed set to -1 before the first call** `[oracle math]`:

| call | returns | randomseed after |
|---:|---:|---:|
| 1 | 65513 | -1443228 |
| 2 | 44140 | -1402146939 |
| 3 | 36087 | -1929934798 |
| 4 | 5563 | 364590843 |
| 5 | 4336 | 284175664 |
| 6 | 63462 | -135869471 |
| 7 | 29936 | 1961910494 |
| 8 | 11390 | 746504119 |
| 9 | 31669 | 2075461308 |
| 10 | 4415 | 289382397 |
| 11 | 55730 | -642625974 |
| 12 | 48764 | -1099114957 |
| 13 | 21677 | 1420661512 |
| 14 | 53553 | -785315879 |
| 15 | 60626 | -321766282 |
| 16 | 45645 | -1303546257 |
| 17 | 31737 | 2079956500 |
| 18 | 12448 | 815816565 |
| 19 | 45213 | -1331832990 |
| 20 | 58474 | -462791573 |
| 21 | 175 | 11514848 |
| 22 | 39802 | -1686453551 |
| 23 | 54599 | -716731634 |
| 24 | 60011 | -362085337 |

One million calls starting from randomseed = 17: acc = acc*31 + krand() (mod 2^32, acc starting at 0) gives acc = 148614177, final randomseed = 1403605457.

## wrand

`int32_t wrand(void);`
`void wsrand(int seed);`

This is the generator Blood's simulation uses (four simulation files call
`wrand` directly, and the game's own `Random`, `Chance` and related
helpers are built on it). `[static: inventory script]`

- State: one `uint32`, initial value 1. `[static]`
- `wsrand(seed)` sets the state to `seed`.
- Each `wrand` call: state = (state * 1103515245 + 12345) mod 2^32; the
  return value is (state >> 16) & 0x7FFF: 0..32767. `[static]`
  `[oracle math]`

Blood seeds it once per level start with `wsrand(map CRC)`, where the map
CRC is the 32-bit value stored in the last four bytes of the map file
(section Bcrc32). The cook must therefore carry each map's CRC in the map
pack. `[static]`

The state is not a public variable in the original interface and Blood's
save code does not store it. For build64 it is simulation state: it must
be part of the state hash and of the save buffer (a deliberate difference
from the oracle, which resumes a loaded game with whatever state the
generator had). `[static]`

The game has a second generator of its own (`qrand`), in game code.

Test vectors, **wrand after wsrand(1)** `[oracle math]`:

| call | returns | state after |
|---:|---:|---:|
| 1 | 16838 | 1103527590 |
| 2 | 5758 | 2524885223 |
| 3 | 10113 | 662824084 |
| 4 | 17515 | 3295386429 |
| 5 | 31051 | 4182499122 |
| 6 | 5627 | 2516284547 |
| 7 | 23010 | 3655513600 |
| 8 | 7419 | 2633739833 |
| 9 | 16212 | 3210001534 |
| 10 | 4086 | 267834847 |
| 11 | 2749 | 180171308 |
| 12 | 12767 | 836760821 |
| 13 | 9084 | 595337866 |
| 14 | 12060 | 2937909499 |
| 15 | 32225 | 2111915288 |
| 16 | 17543 | 3297241969 |
| 17 | 25089 | 3791773014 |
| 18 | 21183 | 3535774167 |
| 19 | 25137 | 3794901700 |
| 20 | 25566 | 3823029677 |
| 21 | 26966 | 3914758370 |
| 22 | 4978 | 2473755763 |
| 23 | 20495 | 1343201072 |
| 24 | 10311 | 675780521 |

Test vectors, **wrand after wsrand(0)** `[oracle math]`:

| call | returns | state after |
|---:|---:|---:|
| 1 | 0 | 12345 |
| 2 | 21468 | 3554416254 |
| 3 | 9988 | 2802067423 |
| 4 | 22117 | 3596950572 |
| 5 | 3498 | 229283573 |
| 6 | 16927 | 3256818826 |
| 7 | 16045 | 1051550459 |
| 8 | 19741 | 3441282840 |
| 9 | 12122 | 2941955441 |
| 10 | 8410 | 551188310 |
| 11 | 12261 | 2951033815 |
| 12 | 27052 | 1772930244 |
| 13 | 5659 | 2518396845 |
| 14 | 9758 | 639546082 |
| 15 | 21087 | 1381971571 |
| 16 | 25875 | 1695770928 |
| 17 | 32368 | 2121308585 |
| 18 | 26233 | 3866696494 |
| 19 | 15212 | 3144468175 |
| 20 | 17661 | 1157490780 |
| 21 | 20496 | 3490719589 |
| 22 | 8191 | 2684337210 |
| 23 | 23065 | 1511588075 |
| 24 | 23471 | 1538207304 |

Test vectors, **wrand after wsrand(123456789)** `[oracle math]`:

| call | returns | state after |
|---:|---:|---:|
| 1 | 3536 | 231794730 |
| 2 | 17195 | 3274429979 |
| 3 | 26824 | 3905459128 |
| 4 | 12985 | 850994577 |
| 5 | 24941 | 3782040822 |
| 6 | 10791 | 2854729975 |
| 7 | 21327 | 1397699428 |
| 8 | 15801 | 3183053261 |
| 9 | 29066 | 4052374146 |
| 10 | 20372 | 3482643859 |
| 11 | 21886 | 3581813200 |
| 12 | 19425 | 1273099721 |
| 13 | 19087 | 1250890958 |
| 14 | 15510 | 3164000239 |
| 15 | 16747 | 3245050620 |
| 16 | 6667 | 2584421765 |
| 17 | 17931 | 3322654682 |
| 18 | 16170 | 1059748875 |
| 19 | 4708 | 2456050408 |
| 20 | 8157 | 534615297 |
| 21 | 5252 | 2491740070 |
| 22 | 15874 | 1040371175 |
| 23 | 10648 | 697843092 |
| 24 | 19725 | 1292730429 |

One million calls after wsrand(1): acc = acc*31 + wrand() (mod 2^32, acc starting at 0) gives acc = 4224037194, final state = 2493285313.

## rotatepoint

Original interface `[doc BUILDINF.TXT]`:
`void rotatepoint(int32_t xpivot, int32_t ypivot, int32_t x, int32_t y, int16_t daang, int32_t *x2, int32_t *y2);`
The oracle's port passes the two points as `vec2_t` values:
`void rotatepoint(vec2_t pivot, vec2_t p, int16_t daang, vec2_t *p2);`

With c = `sintable[(daang + 512) & 2047]`, s = `sintable[daang & 2047]`,
dx = x - xpivot, dy = y - ypivot (32-bit differences):

- x2 = wrap32(dmulscale14(dx, c, -dy, s) + xpivot)
- y2 = wrap32(dmulscale14(dy, c, dx, s) + ypivot)

A positive angle turns the point clockwise on a map with +y down:
(100, 0) about the origin by 512 gives (0, 100). Because `dmulscale14`
floors, rotation is not exactly symmetric: (100, 0) by 256 gives (70, 70)
but (0, 100) by 256 gives (-71, 70). The output may alias the input.
`[static]` `[oracle math: 2,026 vectors]`

Blood's game code does not call it (it has its own 30-bit rotation
helpers); it is specified for the engine's collision code and for other
games. `[static: inventory script]`

Test vectors, **rotatepoint** `[oracle math]`:

| pivot x | pivot y | x | y | daang | x2 | y2 |
|---:|---:|---:|---:|---:|---:|---:|
| 0 | 0 | 100 | 0 | 0 | 100 | 0 |
| 0 | 0 | 100 | 0 | 512 | 0 | 100 |
| 0 | 0 | 100 | 0 | 1024 | -100 | 0 |
| 0 | 0 | 100 | 0 | 1536 | 0 | -100 |
| 0 | 0 | 100 | 0 | 256 | 70 | 70 |
| 0 | 0 | 0 | 100 | 256 | -71 | 70 |
| 0 | 0 | -100 | -100 | 768 | 141 | 0 |
| 10 | 20 | 110 | 20 | 512 | 10 | 120 |
| 10 | 20 | 110 | 20 | -512 | 10 | -80 |
| -500 | 300 | 1234 | -5678 | 100 | 2958 | -4875 |
| 1000 | 1000 | 1000 | 1000 | 777 | 1000 | 1000 |
| 0 | 0 | 1 | 0 | 1 | 0 | 0 |
| 0 | 0 | 1 | 1 | 1 | 0 | 1 |
| 0 | 0 | 32767 | 32767 | 333 | -10844 | 45050 |
| 0 | 0 | -32768 | 32767 | 1999 | -27493 | 37303 |
| 65536 | -65536 | 0 | 0 | 2047 | 204 | 196 |
| 0 | 0 | 100000 | -100000 | 2048 | 100000 | -100000 |
| 0 | 0 | 100000 | -100000 | 4095 | 99688 | -100300 |
| 0 | 0 | 100000 | -100000 | -1 | 99688 | -100300 |
| 123 | 456 | 789 | 1011 | 1213 | -131 | -374 |
| 0 | 0 | 3 | 4 | 128 | 1 | 4 |
| 0 | 0 | -3 | 4 | 640 | -3 | -5 |
| 5 | 5 | 5 | 6 | 1024 | 5 | 4 |
| 0 | 0 | 1000000 | 1000000 | 1 | 996887 | 1002990 |
| 0 | 0 | 7 | 0 | 170 | 6 | 3 |
| 0 | 0 | 7 | 0 | 171 | 6 | 3 |
| 42298 | 280900 | -854500 | -1302491 | 3158 | 495203 | 2043327 |
| -218027 | -510570 | -864702 | 6275 | 29841 | 588090 | -698837 |
| 513109 | 403265 | 40170 | 150892 | 2211 | 219114 | -44964 |
| -435370 | 151323 | 252454 | -98605 | -10204 | 275790 | -21304 |
| -6643 | 461624 | 38037 | 35871 | -17202 | -294210 | 778736 |
| -30632 | -509500 | -33821 | -6674 | -30677 | -99931 | -11483 |
| -250261 | 477380 | 21721 | -15750 | 32080 | -813058 | 497611 |
| -403248 | -309284 | -1795 | 12640 | 13812 | -96335 | -722292 |
| -243030 | -200948 | -6332 | -304 | -2875 | -323776 | -500542 |
| -132139 | 97643 | 3954 | 996270 | 16540 | -425166 | 957967 |

## Distance helpers

The engine's distance helpers (`ldist`, `dist`, `FindDistance2D`,
`FindDistance3D` and the like) are **not used by Blood's game code** (no
file references any of them). `[static: inventory script]` Blood measures
distance with `ksqrt` of a sum of squares and with its own approximate
distance helper, which is game code. Nothing needs to be provided here
for the first game. The distance functions that the engine's own
collision code uses internally are specified in `build-collision.md`
(`getwalldist` and friends).

## Bcrc32

`uint32_t Bcrc32(const void *data, int length, uint32_t crc);`

The standard CRC-32 (reflected polynomial `0xEDB88320`, initial value and
final complement `0xFFFFFFFF`), as used by zlib, PNG and Ethernet; `crc`
is the running value of a previous call and 0 for a fresh sum. The game
always passes 0. `[static]` `[oracle math: 23 values equal zlib's crc32]`

It matters for the simulation in three places: `[static]`

- the map checksum: `Bcrc32` of the whole map file except its last four
  bytes equals the little-endian `uint32` stored in those four bytes; the
  value seeds `wrand` (section wrand);
- the per-sprite animation phase (`build-tiles.md#animateoffs`): `Bcrc32`
  of two bytes;
- saved-game validation (not simulation).

Test vectors, **Bcrc32** `[oracle math]`:

| bytes | crc (hex) |
|---|---|
| (empty) | 00000000 |
| "a" | e8b7be43 |
| "abc" | 352441c2 |
| "123456789" | cbf43926 |
| "The quick brown fox jumps over the lazy dog" | 414fa339 |
| bytes 00 80 | ac6191df |
| bytes 03 90 | 9afbd278 |
| bytes 06 a0 | c1551691 |
| bytes 09 b0 | 5b7a1a3a |
| bytes 0c c0 | 76089f43 |
| bytes 0f d0 | 4092dce4 |
| bytes 12 e0 | 99278054 |
| bytes 15 f0 | cbd106f7 |
| bytes 18 00 | c3c28aa6 |
| bytes 1b 10 | f558c901 |
| bytes 1e 20 | aef60de8 |
| bytes 21 30 | eb9f37b0 |
| bytes 24 40 | c6edb2c9 |
| bytes 27 50 | f077f16e |
| bytes 2a 60 | 6300bf8f |
| bytes 2d 70 | 31f6392c |
| bytes 30 80 | 7327a72c |
| bytes 33 90 | 45bde48b |

## fix16

`typedef int32_t fix16_t;` a signed 16.16 fixed-point number;
`fix16_one` = 65536. Blood's port uses it for the view angle, the look
angle and their per-tick input. `[static]`

| Function | Definition |
|---|---|
| `fix16_t fix16_from_int(int a)` | wrap32(a * 65536) |
| `int fix16_to_int(fix16_t a)` | trunc(wrap32(a + 32768) / 65536) for a >= 0; trunc(wrap32(a - 32768) / 65536) for a < 0. Rounds to nearest, halves away from zero; the addition wraps, so `fix16_to_int(2147483647)` = -32767 |
| `fix16_min`, `fix16_max`, `fix16_clamp(x, lo, hi)` | the usual integer minimum, maximum and clamp |
| `fix16_t fix16_sadd(a, b)`, `fix16_ssub(a, b)` | a + b and a - b, saturated to -2147483648..2147483647 |
| `fix16_t fix16_sdiv(a, b)` | q = (floor(abs(a) * 2^17 / abs(b)) + 1) >> 1 (rounded to nearest), negated when the signs differ; if q exceeds 2147483647 the result is 2147483647 when the signs agree and -2147483648 when they differ. `b` = 0 was not measured |
| `F16(x)` | compile-time constant: x * 65536 rounded to nearest |
| `fix16_from_float`, `fix16_to_float` | float conversions; see below |

`[static]` `[oracle math: 24 fix16_to_int, 7 fix16_from_int, 22 sadd/ssub/sdiv]`

The float conversions are used by view and input code and in exactly one
simulation statement: the player's view pitch is 100 * tan(look angle *
pi / 1024) computed in single precision and converted back to `fix16_t`.
`architecture.md` forbids floating point in the simulation, so the game
port must replace that statement with an integer table; the engine is not
asked to provide float conversions. This is listed as a risk in
`build-api.md`. `[static]`

Test vectors, **fix16_to_int** `[oracle math]`:

| a | fix16_to_int(a) |
|---:|---:|
| 0 | 0 |
| 1 | 0 |
| -1 | 0 |
| 32767 | 0 |
| 32768 | 1 |
| 32769 | 1 |
| -32767 | 0 |
| -32768 | -1 |
| -32769 | -1 |
| 65535 | 1 |
| 65536 | 1 |
| 65537 | 1 |
| -65536 | -1 |
| -65537 | -1 |
| 98303 | 1 |
| 98304 | 2 |
| -98304 | -2 |
| -98305 | -2 |
| 2147483647 | -32767 |
| -2147483647 | 32767 |
| 6553600 | 100 |
| -6553601 | -100 |
| 163840 | 3 |
| -163839 | -2 |

Test vectors, **fix16_sadd, fix16_ssub, fix16_sdiv** `[oracle math]`:

| a | b | sadd | ssub | sdiv |
|---:|---:|---:|---:|---:|
| 0 | 0 | 0 | 0 | 0 |
| 65536 | 65536 | 131072 | 0 | 65536 |
| 2147483647 | 1 | 2147483647 | 2147483646 | 2147483647 |
| 2147483647 | 2147483647 | 2147483647 | 0 | 65536 |
| -2147483648 | -1 | -2147483648 | -2147483647 | 2147483647 |
| -2147483648 | -2147483648 | -2147483648 | 0 | 65536 |
| -65536 | 65536 | 0 | -131072 | -65536 |
| 1073741824 | 1073741824 | 2147483647 | 0 | 65536 |
| -1073741824 | -1073741825 | -2147483648 | 1 | 65536 |
| 123456 | -654321 | -530865 | 777777 | -12365 |
| 2147483647 | -1 | 2147483646 | 2147483647 | -2147483648 |
| 1 | -2147483648 | -2147483647 | 2147483647 | 0 |
| 6553600 | 131072 | 6684672 | 6422528 | 3276800 |
| -6553600 | 131072 | -6422528 | -6684672 | -3276800 |
| 6553600 | -196608 | 6356992 | 6750208 | -2184533 |
| 1 | 65536 | 65537 | -65535 | 1 |
| 65536 | 1 | 65537 | 65535 | 2147483647 |
| 2147483647 | 32768 | 2147483647 | 2147450879 | 2147483647 |
| -2147483648 | 32768 | -2147450880 | -2147483648 | -2147483648 |
| 100 | 7 | 107 | 93 | 936229 |
| -100 | 7 | -93 | -107 | -936229 |
| 65536 | 3 | 65539 | 65533 | 1431655765 |

## Not verified

- The original 1997 executable's assembly helpers were not run. The
  oracle's generic C paths are what build64 is measured against.
- `ksqrt` was sampled (90,144 arguments including all of 0..69,999 and
  every power of two with its neighbours), not enumerated over 2^32
  arguments; the table and shift fit of `[oracle tab]` is exhaustive.
- Divisor 0, `klabs(-2147483648)` and `fix16_sdiv(x, 0)` were not
  measured; they are outside the domain.
- The text-font and brightness sections of `tables.dat` were identified by
  size only.
