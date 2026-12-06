/* SPDX-License-Identifier: MIT */
/* Host unit tests of engine/world that need no game data: the vectors of
 * docs/specs/build-math.md, build-world.md (slopes, synthetic map) and
 * build-sprites.md (worked example), hand-checked collision cases, and a
 * synthetic collision world (synth.h). Ends with negative controls: the
 * same checks must fail on a perturbed world. */
#include <stdarg.h>
#include <string.h>
#include "b64/build.h"
#include "engine/world/wintern.h"
#include "engine/world/test/support.h"
#include "engine/world/test/synth.h"
#ifndef TW_LOG
#include <stdio.h>
#define TW_LOG(...) printf(__VA_ARGS__)
#endif

static long checks, failures;
static int quiet;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; if (!quiet) TW_LOG("world-unit FAIL line %d: %s\n", __LINE__, #x); } } while (0)
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define CANARY 0x55555555

/* ---- build-math.md ---- */
static void test_math(void)
{
 static const int16_t sines[][2] = {
  {0, 0}, {1, 50}, {2, 100}, {3, 150}, {100, 4948}, {255, 11549}, {256, 11585}, {257, 11620}, {511, 16383},
  {512, 16384}, {513, 16383}, {767, 11620}, {768, 11585}, {1023, 50}, {1024, 0}, {1025, -50}, {1279, -11549},
  {1280, -11585}, {1535, -16383}, {1536, -16384}, {1537, -16383}, {1792, -11585}, {2046, -100}, {2047, -50}
 };
 static const int32_t angles[][3] = {
  {0, 0, 0}, {1, 0, 0}, {0, 1, 512}, {-1, 0, 1024}, {0, -1, 1536}, {1, 1, 256}, {-1, 1, 768}, {-1, -1, 1280},
  {1, -1, 1792}, {2, 1, 151}, {1, 2, 361}, {-1, 2, 663}, {-2, 1, 873}, {-2, -1, 1175}, {-1, -2, 1385},
  {1, -2, 1687}, {2, -1, 1897}, {100, 1, 3}, {100, -1, 2046}, {1, 100, 510}, {-1, 100, 515}, {1000, 1, 1},
  {1024, 1023, 255}, {1023, 1024, 257}, {3, 5, 336}, {-3, 5, 688}, {5, -3, 1872}, {7, 16, 378}, {-16, 7, 890},
  {127, 128, 258}, {65536, 1000, 5}, {1000, -65536, 1541}, {1000000, -1, 1}, {-1000000, 3, 1025},
  {13421773, 1000000, 23}, {2147483647, 1, 1}, {1, 2147483647, 513}, {-2147483647, 2147483647, 768},
  {2147483647, -1000000, 1}, {40, 39, 252}, {39, 40, 260}, {-40, 39, 772}, {-39, -40, 1284}, {16, 4096, 513},
  {4096, -16, 1}
 };
 static const uint32_t roots[][2] = {
  {0, 0}, {1, 1}, {2, 1}, {3, 1}, {4, 2}, {15, 3}, {16, 4}, {17, 4}, {99, 9}, {100, 10}, {1023, 31}, {1024, 32},
  {4095, 63}, {4096, 64}, {4097, 64}, {4224, 65}, {10000, 100}, {16383, 127}, {16384, 128}, {17152, 130},
  {65535, 255}, {65536, 256}, {65537, 256}, {1048575, 1023}, {1048576, 1024}, {1048577, 1024}, {16777215, 4095},
  {16777216, 4096}, {16777217, 4096}, {268435455, 16382}, {268435456, 16387}, {1073741823, 32765},
  {1073741824, 32774}, {2147483647, 46334}, {2147483648u, 46346}, {4294967294u, 65530}, {4294967295u, 65530}
 };
 /* a, b, then mulscale 2, 8, 14, 16, 28, 30, 32 */
 static const int32_t muls[][9] = {
  {-1, 1, -1, -1, -1, -1, -1, -1, -1},
  {7, -7, -13, -1, -1, -1, -1, -1, -1},
  {255, 256, 16320, 255, 3, 0, 0, 0, 0},
  {-256, 255, -16320, -255, -4, -1, -1, -1, -1},
  {65536, 65536, 1073741824, 16777216, 262144, 65536, 16, 4, 1},
  {100000, -123456, 1208567296, -48225000, -753516, -188379, -46, -12, -3},
  {16777216, 16777215, -4194304, -65536, -1024, -256, 1048575, 262143, 65535},
  {123456789, -987654321, -1056953570, -352059220, 1001132034, -823458816, -454234448, -113558612, -28389653},
  {2147483647, 2147483647, -1073741824, -16777216, -262144, -65536, -16, -4, 1073741823},
  {-2147483647, 2147483647, 1073741823, 16777215, 262143, 65535, 15, 3, -1073741824},
  {1073741824, 1073741824, 0, 0, 0, 0, 0, 1073741824, 268435456},
  {-987654321, 16384, 427094016, 1214632896, -987654321, -246913581, -60282, -15071, -3768}
 };
 /* a, b, c, d, then dmulscale 3, 4, 14, 16, 30, 32 */
 static const int32_t dmuls[][10] = {
  {1303112292, 947027496, 346048160, -1553768878, -188946724, 2053010286, -2145478756, 537372135, 648577054, 162144263},
  {-986282553, -20564588, -27303231, 340892, 1693869397, -1300548950, 426548940, 106637235, 18880876, 4720219},
  {-144799760, 218642, 34365, 22099, -1653832108, 1320567594, -1932284528, -483071132, -29485, -7372},
  {-32768, -1000, 2147483647, 2, 540966911, 270483455, 264143, 66035, 4, 1},
  {65536, -1000, 0, 256, -8192000, -4096000, -4000, -1000, -1, -1},
  {-65536, -1000, 1, -1000, 8191875, 4095937, 3999, 999, 0, 0},
  {-2147483647, -1000, 1000, 256, -2147451773, 1073757761, 131072015, 32768003, 2000, 500}
 };
 static const int32_t tmuls[][7] = {
  {1303112292, 947027496, 346048160, -1553768878, 895013428, -1156030677, 1133003443},
  {-986282553, -20564588, -27303231, 340892, 774918700, -714308584, 2093329705},
  {-1117753, 70842, 4792, -6055725, 763187, -250898, -4572830},
  {26546893, 205337286, 19670, 30377, 965924, 26391722, 1961294525}
 };
 /* a, b, then divscale 8, 10, 12, 16, 30 */
 static const int32_t divs[][7] = {
  {1, -1, -256, -1024, -4096, -65536, -1073741824},
  {7, 2, 896, 3584, 14336, 229376, -536870912},
  {-7, 2, -896, -3584, -14336, -229376, 536870912},
  {1, 3, 85, 341, 1365, 21845, 357913941},
  {-1, 3, -85, -341, -1365, -21845, -357913941},
  {1000, -7, -36571, -146285, -585142, -9362285, 1227133514},
  {-123456, 1000, -31604, -126418, -505675, -8090812, 584115553},
  {-987654321, 1048576, -241126, -964506, -3858024, -61728395, -2040710144},
  {-2147483647, 65535, -8388735, -33554943, -134219775, 2147450881, -536862719},
  {2147483647, 1, -256, -1024, -4096, -65536, -1073741824}
 };
 static const int32_t scales[][5] = {
  {0, 1, 1, 0, 0}, {7, 3, 2, 10, 11}, {-7, 3, 2, -10, -10}, {7, 3, -2, -10, -10}, {1, 1, 2, 0, 1}, {-1, 1, 2, 0, 0},
  {2, 1, 3, 0, 1}, {-2, 1, 3, 0, 0}, {255, 256, 7, 9325, 9326}, {-1000, 1000, 7, -142857, -142856},
  {65536, -65536, 65535, -65537, -65536}, {100000, -123456, 1000, -12345600, -12345599},
  {123456789, 1000, -7, -456814958, -456814958}, {2147483647, 2, 3, 1431655764, 1431655765},
  {-2147483647, 2147483647, 1073741824, 4, 5}, {16777216, 16777216, 65536, 0, 0},
  {32767, -32768, 3, -357903018, -357903018}, {2147483647, 2147483647, 1, 1, 1}, {3, 1, 2, 1, 2}, {3, 1, -2, -1, -1}
 };
 static const int32_t krands[3][6] = {
  {0, 3, 50085, 15424, 7989, 523574924}, {17, 435, 20067, 57370, 49229, -1068662995}, {-1, 65513, 44140, 36087, 5563, 364590843}
 };
 static const uint32_t wrands[3][6] = {
  {1, 16838, 5758, 10113, 17515, 3295386429u}, {0, 0, 21468, 9988, 22117, 3596950572u},
  {123456789, 3536, 17195, 26824, 12985, 850994577}
 };
 static const int32_t rotations[][7] = {
  {0, 0, 100, 0, 0, 100, 0}, {0, 0, 100, 0, 512, 0, 100}, {0, 0, 100, 0, 1024, -100, 0}, {0, 0, 100, 0, 1536, 0, -100},
  {0, 0, 100, 0, 256, 70, 70}, {0, 0, 0, 100, 256, -71, 70}, {0, 0, -100, -100, 768, 141, 0}, {10, 20, 110, 20, 512, 10, 120},
  {10, 20, 110, 20, -512, 10, -80}, {-500, 300, 1234, -5678, 100, 2958, -4875}, {1000, 1000, 1000, 1000, 777, 1000, 1000},
  {0, 0, 1, 0, 1, 0, 0}, {0, 0, 1, 1, 1, 0, 1}, {0, 0, 32767, 32767, 333, -10844, 45050}, {0, 0, -32768, 32767, 1999, -27493, 37303},
  {65536, -65536, 0, 0, 2047, 204, 196}, {0, 0, 100000, -100000, 2048, 100000, -100000}, {0, 0, 100000, -100000, 4095, 99688, -100300},
  {0, 0, 100000, -100000, -1, 99688, -100300}, {123, 456, 789, 1011, 1213, -131, -374}, {0, 0, 3, 4, 128, 1, 4},
  {0, 0, -3, 4, 640, -3, -5}, {5, 5, 5, 6, 1024, 5, 4}, {0, 0, 1000000, 1000000, 1, 996887, 1002990}, {0, 0, 7, 0, 170, 6, 3},
  {42298, 280900, -854500, -1302491, 3158, 495203, 2043327}, {-218027, -510570, -864702, 6275, 29841, 588090, -698837},
  {513109, 403265, 40170, 150892, 2211, 219114, -44964}, {-435370, 151323, 252454, -98605, -10204, 275790, -21304},
  {-6643, 461624, 38037, 35871, -17202, -294210, 778736}, {-30632, -509500, -33821, -6674, -30677, -99931, -11483},
  {-250261, 477380, 21721, -15750, 32080, -813058, 497611}, {-132139, 97643, 3954, 996270, 16540, -425166, 957967}
 };
 static const int32_t to_int[][2] = {
  {0, 0}, {1, 0}, {-1, 0}, {32767, 0}, {32768, 1}, {32769, 1}, {-32767, 0}, {-32768, -1}, {-32769, -1}, {65535, 1},
  {65536, 1}, {-65536, -1}, {98303, 1}, {98304, 2}, {-98304, -2}, {-98305, -2}, {2147483647, -32767},
  {-2147483647, 32767}, {6553600, 100}, {-6553601, -100}, {163840, 3}, {-163839, -2}
 };
 static const int32_t fix[][5] = {
  {0, 65536, 65536, -65536, 0}, {65536, 65536, 131072, 0, 65536}, {2147483647, 1, 2147483647, 2147483646, 2147483647},
  {2147483647, 2147483647, 2147483647, 0, 65536}, {INT32_MIN, -1, INT32_MIN, -2147483647, 2147483647},
  {INT32_MIN, INT32_MIN, INT32_MIN, 0, 65536}, {-65536, 65536, 0, -131072, -65536},
  {1073741824, 1073741824, 2147483647, 0, 65536}, {-1073741824, -1073741825, INT32_MIN, 1, 65536},
  {123456, -654321, -530865, 777777, -12365}, {2147483647, -1, 2147483646, 2147483647, INT32_MIN},
  {1, INT32_MIN, -2147483647, 2147483647, 0}, {6553600, 131072, 6684672, 6422528, 3276800},
  {6553600, -196608, 6356992, 6750208, -2184533}, {65536, 1, 65537, 65535, 2147483647},
  {INT32_MIN, 32768, -2147450880, INT32_MIN, INT32_MIN}, {100, 7, 107, 93, 936229}, {-100, 7, -93, -107, -936229},
  {65536, 3, 65539, 65533, 1431655765}
 };
 uint32_t accumulator;
 int i, k;
 for (i = 0; i < COUNT(sines); ++i) CHECK(sintable[sines[i][0]] == sines[i][1]);
 for (i = 0; i < COUNT(angles); ++i) CHECK(getangle(angles[i][0], angles[i][1]) == angles[i][2]);
 for (i = 0; i < COUNT(roots); ++i) CHECK((uint32_t)ksqrt(roots[i][0]) == roots[i][1]);
 for (i = 0; i < COUNT(muls); ++i) {
  const int32_t *m = muls[i];
  CHECK(mulscale2(m[0], m[1]) == m[2] && mulscale8(m[0], m[1]) == m[3] && mulscale14(m[0], m[1]) == m[4]);
  CHECK(mulscale16(m[0], m[1]) == m[5] && mulscale28(m[0], m[1]) == m[6] && mulscale30(m[0], m[1]) == m[7]);
  CHECK(mulscale32(m[0], m[1]) == m[8] && mulscale(m[0], m[1], 16) == m[5] && mulscale(m[0], m[1], 256 + 30) == m[7]);
 }
 for (i = 0; i < COUNT(dmuls); ++i) {
  const int32_t *m = dmuls[i];
  CHECK(dmulscale3(m[0], m[1], m[2], m[3]) == m[4] && dmulscale4(m[0], m[1], m[2], m[3]) == m[5]);
  CHECK(dmulscale14(m[0], m[1], m[2], m[3]) == m[6] && dmulscale16(m[0], m[1], m[2], m[3]) == m[7]);
  CHECK(dmulscale30(m[0], m[1], m[2], m[3]) == m[8] && dmulscale32(m[0], m[1], m[2], m[3]) == m[9]);
  CHECK(dmulscale(m[0], m[1], m[2], m[3], 14) == m[6]);
 }
 for (i = 0; i < COUNT(tmuls); ++i)
  CHECK(tmulscale16(tmuls[i][0], tmuls[i][1], tmuls[i][2], tmuls[i][3], tmuls[i][4], tmuls[i][5]) == tmuls[i][6]);
 for (i = 0; i < COUNT(divs); ++i) {
  const int32_t *m = divs[i];
  CHECK(divscale8(m[0], m[1]) == m[2] && divscale10(m[0], m[1]) == m[3] && divscale12(m[0], m[1]) == m[4]);
  CHECK(divscale16(m[0], m[1]) == m[5] && divscale30(m[0], m[1]) == m[6] && divscale(m[0], m[1], 12) == m[4]);
 }
 for (i = 0; i < COUNT(scales); ++i)
  CHECK(scale(scales[i][0], scales[i][1], scales[i][2]) == scales[i][3] && roundscale(scales[i][0], scales[i][1], scales[i][2]) == scales[i][4]);
 CHECK(tabledivide32(-7, 2) == -3 && tabledivide32(7, -2) == -3 && tabledivide32(-65536, 255) == -257);
 CHECK(tabledivide64(-987654321, 4096) == -241126 && tabledivide32(2147483647, -1) == -2147483647);
 CHECK(klabs(-32768) == 32768 && klabs(-2147483647) == 2147483647 && ksgn(-7) == -1 && ksgn(0) == 0 && ksgn(4096) == 1);
 for (i = 0; i < 3; ++i) {
  randomseed = krands[i][0];
  for (k = 1; k <= 4; ++k) CHECK(krand() == krands[i][k]);
  CHECK(randomseed == krands[i][5]);
  wsrand((int)wrands[i][0]);
  for (k = 1; k <= 4; ++k) CHECK((uint32_t)wrand() == wrands[i][k]);
  CHECK(build_wrandstate == wrands[i][5]);
 }
 randomseed = 17;
 for (accumulator = 0, i = 0; i < 1000000; ++i) accumulator = accumulator * 31u + (uint32_t)krand();
 CHECK(accumulator == 148614177u && randomseed == 1403605457);
 /* The 3D Realms distance approximations: duke-sim.md 6.1's values, then
  * the swaps (every order of the arguments and signs gives the same). */
 CHECK(build_dist2d(1000, 0) == 962 && build_dist2d(1000, 1000) == 1360 && build_dist2d(-300, 400) == 504);
 CHECK(build_dist2d(400, -300) == 504 && build_dist2d(0, -1000) == 962 && build_dist2d(0, 0) == 0);
 CHECK(build_dist3d(1000, 1000, 1000) == 1688 && build_dist3d(0, 0, 500) == 469 && build_dist3d(300, -400, 1200) == 1387);
 CHECK(build_dist3d(1200, 300, -400) == 1387 && build_dist3d(-400, 1200, 300) == 1387 && build_dist3d(500, 0, 0) == 469);
 CHECK(build_dist2d(INT32_MIN, 0) == 2063597568 && build_dist3d(INT32_MIN, 0, 0) == 2013265920);
 wsrand(1);
 for (accumulator = 0, i = 0; i < 1000000; ++i) accumulator = accumulator * 31u + (uint32_t)wrand();
 CHECK(accumulator == 4224037194u && build_wrandstate == 2493285313u);
 for (i = 0; i < COUNT(rotations); ++i) {
  vec2_t pivot, p, r;
  pivot.x = rotations[i][0]; pivot.y = rotations[i][1]; p.x = rotations[i][2]; p.y = rotations[i][3];
  rotatepoint(pivot, p, (int16_t)rotations[i][4], &r);
  CHECK(r.x == rotations[i][5] && r.y == rotations[i][6]);
  rotatepoint(pivot, p, (int16_t)rotations[i][4], &p); /* the output may alias the input */
  CHECK(p.x == rotations[i][5] && p.y == rotations[i][6]);
 }
 CHECK(Bcrc32("", 0, 0) == 0 && Bcrc32("a", 1, 0) == 0xe8b7be43u && Bcrc32("abc", 3, 0) == 0x352441c2u);
 CHECK(Bcrc32("123456789", 9, 0) == 0xcbf43926u && Bcrc32("6789", 4, Bcrc32("12345", 5, 0)) == 0xcbf43926u);
 CHECK(Bcrc32("The quick brown fox jumps over the lazy dog", 43, 0) == 0x414fa339u);
 CHECK(Bcrc32("\x00\x80", 2, 0) == 0xac6191dfu && Bcrc32("\x33\x90", 2, 0) == 0x45bde48bu && Bcrc32("\x18\x00", 2, 0) == 0xc3c28aa6u);
 for (i = 0; i < COUNT(to_int); ++i) CHECK(fix16_to_int(to_int[i][0]) == to_int[i][1]);
 for (i = 0; i < COUNT(fix); ++i)
  CHECK(fix16_sadd(fix[i][0], fix[i][1]) == fix[i][2] && fix16_ssub(fix[i][0], fix[i][1]) == fix[i][3] &&
   (fix[i][1] == 0 || i == 0 || fix16_sdiv(fix[i][0], fix[i][1]) == fix[i][4]));
 CHECK(fix16_from_int(-3) == -196608 && fix16_clamp(5, 7, 9) == 7 && fix16_min(3, -3) == -3 && fix16_max(3, -3) == 3 && F16(1.5) == 98304);
}

/* ---- build-world.md, Slopes: a four-wall sector hinged on (wx,wy)-(px,py) ---- */
static void test_slopes(void)
{
 static const int32_t rows[][14] = {
  /* wx wy px py ceilingz floorz ceilingheinum floorheinum ceilingstat floorstat x y ceilz florz */
  {0, 0, 1024, 0, -16384, 8192, 0, 1, 0, 0, 0, 0, -16384, 8192},
  {0, 0, 0, 1024, -18176, 9192, 9999, 32767, 2, 0, 512, 512, -38174, 9192},
  {0, 0, -1024, 0, -16896, 10192, -1, 4096, 2, 0, 612, 712, -16894, 10192},
  {0, 0, -1024, 0, -18432, 10192, -32768, 0, 2, 0, 65536, 65536, 8370176, 10192},
  {0, 0, 0, -1024, -17152, 11192, 512, 9999, 0, 2, 512, -512, -17152, 31190},
  {0, 0, 0, -1024, -18688, 11192, 32767, -1, 0, 2, -2500, 4500, -18688, 11201},
  {100, 200, 612, 712, -17408, 12192, -512, 32767, 0, 2, -70000, 61000, -17408, 11860811},
  {100, 200, 612, 712, -18944, 12192, 300, -512, 2, 2, -512, 512, -18179, 10886},
  {-3000, 5000, -2000, 4000, -17664, 13192, 4096, 0, 2, 2, 7, 9, -40113, 13192},
  {0, 0, 1, 0, -16384, 14192, 0, 9999, 2, 2, 5, 6, -16384, 14192},
  {5, 5, 5, 5, -17152, 16192, 512, 1, 2, 0, 1024, 0, -17152, 16192},
  {5, 5, 5, 5, -18688, 16192, 32767, 9999, 2, 0, -131072, 131072, -18688, 16192},
  {-70000, 60000, -69000, 60000, -17408, 17192, -512, 512, 2, 0, 250000, 250000, -397408, 17192},
  {-70000, 60000, -69000, 60000, -18944, 17192, 300, 32767, 0, 2, 0, 1024, -18944, -7531505},
  {0, 0, 30000, 40000, -17664, 18192, 4096, 4096, 0, 2, 1, 1, -17664, 18189},
  {0, 0, 46340, 46340, -17920, 19192, -4096, 9999, 2, 2, 100, 200, -19051, 21954},
  {0, 0, 65536, 0, -16640, 20192, 1, 512, 2, 2, 3, -4, -16640, 20192},
  {0, 0, 65535, 1, -18688, 21192, 32767, 1, 0, 0, 65536, 65536, -18688, 21192},
  {180449, 309230, 83977, 369341, -682855, -1708666, -446, 428, 2, 2, 256881, 531884, -3113368, 623755},
  {-26904, -126887, -26590, -139438, -1844285, 1731132, 24113, -958, 2, 2, -26731, -64668, -1681425, 1724662},
  {-7820, 11128, 22461, -17099, -227496, 1788048, 4701, -4197, 2, 2, -13120, -27331, -810438, 2308492},
  {207867, 2817, 208086, -9007, -822175, 133428, -22889, -14352, 2, 2, 237400, 5713, -3466849, -1524852},
  {2146, 84332, 2491, 79631, 1318311, 662199, 1679, -23106, 2, 2, 36170, 68808, 1533393, -2297718},
  {-1926, 59712, -1917, 63516, -1241816, -257536, -814, -11784, 2, 2, -1802, 57147, -1241403, -251548},
  {-42508, 4252, -43483, 4435, 1250296, -373045, 21543, -14103, 2, 2, -42609, 7611, 974041, -192196},
  {261, 121464, 34101, 122169, 2023128, -884453, 14133, -18241, 2, 2, -15065, 120965, 2013209, -871651}
 };
 int i;
 tw_world_new(1, 4, 0, 4, 4, TW_MINLINES);
 sector[0].wallptr = 0; sector[0].wallnum = 4;
 for (i = 0; i < 4; ++i) { wall[i].point2 = (int16_t)((i + 1) & 3); wall[i].nextwall = wall[i].nextsector = -1; }
 for (i = 0; i < COUNT(rows); ++i) {
  const int32_t *r = rows[i];
  int32_t cz, fz;
  wall[0].x = r[0]; wall[0].y = r[1]; wall[1].x = r[2]; wall[1].y = r[3];
  wall[2].x = r[2] + 512; wall[2].y = r[3] + 512; wall[3].x = r[0] + 512; wall[3].y = r[1] + 512;
  sector[0].ceilingz = r[4]; sector[0].floorz = r[5];
  sector[0].ceilingheinum = (int16_t)r[6]; sector[0].floorheinum = (int16_t)r[7];
  sector[0].ceilingstat = (uint16_t)r[8]; sector[0].floorstat = (uint16_t)r[9];
  getzsofslope(0, r[10], r[11], &cz, &fz);
  CHECK(cz == r[12] && fz == r[13]);
  CHECK(getceilzofslope(0, r[10], r[11]) == r[12] && getflorzofslope(0, r[10], r[11]) == r[13]);
 }
 /* alignflorslope then the height at the aligned point: a 45 degree floor. */
 wall[0].x = 0; wall[0].y = 0; wall[1].x = 1024; wall[1].y = 0; wall[2].x = 1024; wall[2].y = 1024; wall[3].x = 0; wall[3].y = 1024;
 sector[0].floorz = 0; sector[0].floorstat = 0; sector[0].floorheinum = 0;
 alignflorslope(0, 512, 1024, 16384);
 CHECK(sector[0].floorheinum == 4096 && sector[0].floorstat == 2 && getflorzofslope(0, 512, 1024) == 16384);
 alignflorslope(0, 512, 1024, 0);
 CHECK(sector[0].floorheinum == 0 && sector[0].floorstat == 0);
 alignflorslope(0, 300, 0, 999); /* a point on the hinge changes nothing */
 CHECK(sector[0].floorheinum == 0 && sector[0].floorstat == 0);
}

/* ---- build-sprites.md section 7 ---- */
static int list_is(const int16_t *head, const int16_t *next, const int16_t *prev, int tail_lists, ...)
{
 va_list expected;
 int32_t i = *head, want, last = -1, ok = 1;
 va_start(expected, tail_lists);
 for (;;) {
  want = va_arg(expected, int);
  if (want < 0) break;
  if (i != want) { ok = 0; break; }
  last = i; i = next[i];
 }
 va_end(expected);
 if (!ok || i != -1) return 0;
 if (*head >= 0 && prev[*head] != (tail_lists ? last : -1)) return 0;
 return 1;
}
#define SECT(n, ...) list_is(&headspritesect[n], nextspritesect, prevspritesect, tail, __VA_ARGS__, -1)
#define STAT(n, ...) list_is(&headspritestat[n], nextspritestat, prevspritestat, tail, __VA_ARGS__, -1)
#define EMPTY_SECT(n) (headspritesect[n] == -1)

static void test_lists(int tail, int32_t pool)
{
 int32_t i, last = pool - 1;
 tw_discipline = tail ? BUILD_LISTS_TAIL : BUILD_LISTS_HEAD;
 tw_world_new(8, 4, 0, pool, 4, TW_MINLINES);
 tw_discipline = BUILD_LISTS_TAIL;
 initspritelists();
 CHECK(Numsprites == 0 && headspritestat[MAXSTATUS] == 0 && nextspritestat[0] == 1 && nextspritestat[last] == -1);
 CHECK(sprite[7].statnum == MAXSTATUS && sprite[7].sectnum == (tail ? -1 : numsectors));
 CHECK(insertsprite(3, 1) == 0 && insertsprite(3, 1) == 1 && insertsprite(3, 6) == 2 && insertsprite(5, 1) == 3 && insertsprite(3, 1) == 4);
 if (tail) CHECK(SECT(3, 0, 1, 2, 4) && SECT(5, 3) && STAT(1, 0, 1, 3, 4) && STAT(6, 2));
 else CHECK(SECT(3, 4, 2, 1, 0) && SECT(5, 3) && STAT(1, 4, 3, 1, 0) && STAT(6, 2));
 CHECK(sprite[4].sectnum == 3 && sprite[4].statnum == 1 && Numsprites == 5);
 CHECK(deletesprite(1) == (tail ? 1 : 0));
 if (tail) CHECK(SECT(3, 0, 2, 4) && STAT(1, 0, 3, 4) && sprite[1].sectnum == -1 && sprite[1].statnum == MAXSTATUS && headspritestat[MAXSTATUS] == 5);
 else CHECK(SECT(3, 4, 2, 0) && STAT(1, 4, 3, 0) && headspritestat[MAXSTATUS] == 1 && deletesprite(1) == -1);
 CHECK(insertsprite(5, 6) == (tail ? 5 : 1));
 if (tail) CHECK(SECT(5, 3, 5) && STAT(6, 2, 5));
 else CHECK(SECT(5, 1, 3) && STAT(6, 1, 2));
 CHECK(changespritesect(0, 5) == 0);
 if (tail) CHECK(SECT(3, 2, 4) && SECT(5, 3, 5, 0));
 else CHECK(SECT(3, 4, 2) && SECT(5, 0, 1, 3));
 CHECK(changespritestat(4, 6) == 0);
 if (tail) CHECK(STAT(1, 0, 3) && STAT(6, 2, 5, 4));
 else CHECK(STAT(1, 3, 0) && STAT(6, 4, 1, 2));
 CHECK(changespritesect(3, 5) == 0); /* the sector it is in */
 if (tail) CHECK(SECT(5, 5, 0, 3));
 else CHECK(SECT(5, 0, 1, 3));
 CHECK(changespritestat(2, 6) == 0); /* the status it has */
 if (tail) CHECK(STAT(6, 5, 4, 2));
 else CHECK(STAT(6, 4, 1, 2));
 CHECK(deletesprite(2) == (tail ? 2 : 0) && deletesprite(0) == 0);
 if (tail) CHECK(SECT(3, 4) && SECT(5, 5, 3) && STAT(1, 3) && STAT(6, 5, 4));
 else CHECK(SECT(3, 4) && SECT(5, 1, 3) && STAT(1, 3) && STAT(6, 4, 1));
 CHECK(insertsprite(3, 1) == (tail ? 6 : 0));
 if (tail) {
  CHECK(SECT(3, 4, 6) && SECT(5, 5, 3) && STAT(1, 3, 6) && STAT(6, 5, 4) && Numsprites == 4);
  CHECK(sprite[6].cstat == 0 && sprite[6].x == 0 && sprite[6].extra == 0);
  for (i = 7; i <= last; ++i) CHECK(insertsprite(5, 1) == i);
  CHECK(STAT(MAXSTATUS, 1, 2, 0));
  CHECK(insertsprite(3, 6) == 1 && insertsprite(3, 6) == 2 && insertsprite(3, 6) == 0 && insertsprite(3, 6) == -1 && insertsprite(3, 6) == -1);
  CHECK(Numsprites == pool && headspritestat[MAXSTATUS] == -1 && SECT(3, 4, 6, 1, 2, 0) && STAT(6, 5, 4, 1, 2, 0));
 } else {
  CHECK(SECT(3, 0, 4) && SECT(5, 1, 3) && STAT(1, 0, 3) && STAT(6, 4, 1) && headspritestat[MAXSTATUS] == 2 && nextspritestat[2] == 5);
  CHECK(insertsprite(3, 6) == 2 && insertsprite(3, 6) == 5 && insertsprite(3, 6) == 6 && insertsprite(3, 6) == 7 && insertsprite(3, 6) == 8);
  CHECK(SECT(3, 8, 7, 6, 5, 2, 0, 4) && STAT(6, 8, 7, 6, 5, 2, 4, 1) && insertsprite(3, MAXSTATUS) == -1);
  CHECK(changespritesect((int16_t)last, 3) == -1 && changespritestat((int16_t)last, 3) == -1);
 }
 CHECK(EMPTY_SECT(0) && EMPTY_SECT(7));
}

/* ---- build-world.md section 12: the synthetic three-sector map ---- */
static void world_a(void)
{
 static const int16_t walls[15][5] = {
  {0, 0, 1, -1, -1}, {4096, 0, 2, -1, -1}, {4096, 4096, 3, -1, -1}, {0, 4096, 0, -1, -1},
  {1024, 1024, 5, 11, 1}, {1024, 3072, 6, 10, 1}, {3072, 3072, 7, 9, 1}, {3072, 1024, 4, 8, 1},
  {1024, 1024, 9, 7, 0}, {3072, 1024, 10, 6, 0}, {3072, 3072, 11, 5, 0}, {1024, 3072, 8, 4, 0},
  {8192, 0, 13, -1, -1}, {9216, 0, 14, -1, -1}, {8192, 1024, 12, -1, -1}
 };
 int i;
 tw_world_new(3, 15, 0, 64, 4, TW_MINLINES);
 sector[0].wallptr = 0; sector[0].wallnum = 8; sector[1].wallptr = 8; sector[1].wallnum = 4;
 sector[2].wallptr = 12; sector[2].wallnum = 3;
 for (i = 0; i < 3; ++i) { sector[i].ceilingz = -32768; sector[i].floorz = 0; }
 for (i = 0; i < 15; ++i) {
  wall[i].x = walls[i][0]; wall[i].y = walls[i][1]; wall[i].point2 = walls[i][2];
  wall[i].nextwall = walls[i][3]; wall[i].nextsector = walls[i][4];
 }
}

static void test_world_a(void)
{
 static const int16_t previous[15] = {3, 0, 1, 2, 7, 4, 5, 6, 11, 8, 9, 10, 14, 12, 13};
 vec3_t to;
 hitdata_t hit;
 int32_t x, y, z, cz, ch, fz, fh, a, b;
 int16_t s;
 int i;
 world_a();
 for (i = 0; i < 15; ++i) CHECK(sectorofwall((int16_t)i) == (i < 8 ? 0 : i < 12 ? 1 : 2) && lastwall((int16_t)i) == previous[i]);
 CHECK(sectorofwall(-1) == -1 && sectorofwall(15) == -1 && sectorofwall(16) == -1);
 CHECK(wall[15].x == 0 && wall[15].point2 == 0 && wall[15].nextsector == 0 && wall[15].cstat == 0);
 /* inside: of a rectangle's corners only the one with maximum x and y. */
 CHECK(inside(0, 0, 0) == 0 && inside(4096, 0, 0) == 0 && inside(4096, 4096, 0) == 1 && inside(0, 4096, 0) == 0);
 CHECK(inside(2048, 2048, 0) == 0 && inside(2048, 2048, 1) == 1 && inside(500, 500, 0) == 1 && inside(500, 500, 3) == -1 && inside(500, 500, -1) == -1);
 CHECK(inside(0, 2048, 0) == 0 && inside(4096, 2048, 0) == 1 && inside(2048, 0, 0) == 0 && inside(2048, 4096, 0) == 1);
 s = 0; updatesector(8300, 100, &s); CHECK(s == 2);
 s = -1; updatesector(2048, 2048, &s); CHECK(s == 1);
 s = 2; updatesector(50000, 50000, &s); CHECK(s == -1);
 s = 0; updatesectorz(2048, 2048, -100, &s); CHECK(s == 1);
 s = 0; updatesectorz(2048, 2048, 1, &s); CHECK(s == -1);
 s = 1; updatesectorz(2048, 2048, 0, &s); CHECK(s == 1);
 /* setsprite (build-sprites.md section 6). */
 a = insertsprite(0, 0); b = insertsprite(1, 0);
 to.x = 2048; to.y = 2048; to.z = 0;
 CHECK(setsprite((int16_t)a, &to) == 0 && sprite[a].sectnum == 1 && sprite[a].x == 2048 && headspritesect[1] == b && nextspritesect[b] == a);
 to.x = 8300; to.y = 100; to.z = -5;
 CHECK(setsprite((int16_t)a, &to) == 0 && sprite[a].sectnum == 2 && sprite[a].z == -5 && headspritesect[2] == a);
 changespritesect((int16_t)a, 0);
 to.x = 50000; to.y = 50000; to.z = 7;
 CHECK(setsprite((int16_t)a, &to) == -1 && sprite[a].sectnum == 0 && sprite[a].x == 50000 && sprite[a].z == 7);
 to.x = 100; to.y = 100; to.z = 9;
 CHECK(setsprite((int16_t)b, &to) == 0 && sprite[b].sectnum == 0);
 changespritesect((int16_t)b, 1);
 to.x = 3072; to.y = 2048; to.z = 3; /* on the shared wall */
 CHECK(setsprite((int16_t)b, &to) == 0 && sprite[b].sectnum == 1);
 to.x = 4096; to.y = 4096; to.z = 4;
 CHECK(setsprite((int16_t)a, &to) == 0 && sprite[a].sectnum == 0);
 sprite[a].x = 2000; sprite[a].y = 2000; /* its own position: only the sector follows */
 CHECK(setsprite((int16_t)a, &sprite[a].xyz) == 0 && sprite[a].sectnum == 1 && sprite[a].x == 2000);
 deletesprite((int16_t)a); deletesprite((int16_t)b);

 /* Hand-checked collision cases (all sectors: ceiling -32768, floor 0). */
 getzrange(500, 500, -1000, 0, &cz, &ch, &fz, &fh, 64, CLIPMASK0);
 CHECK(cz == -32768 && ch == 16384 && fz == 0 && fh == 16384);
 getzrange(500, 500, -1000, -1, &cz, &ch, &fz, &fh, 64, CLIPMASK0);
 CHECK(cz == INT32_MIN && ch == -1 && fz == INT32_MAX && fh == -1);
 /* A ray straight toward the wall y = 0: t = 400/65536, hit at (100, 0). */
 to.x = 100; to.y = 100; to.z = -1000;
 hit.x = hit.y = hit.z = CANARY;
 CHECK(hitscan(&to, 0, 0, -16384, 0, &hit, CLIPMASK1) == 0 && hit.sect == 0 && hit.wall == 0 && hit.sprite == -1);
 CHECK(hit.x == 100 && hit.y == 0 && hit.z == -1000);
 hit.x = hit.y = hit.z = CANARY;
 CHECK(hitscan(&to, -1, 0, -16384, 0, &hit, CLIPMASK1) == -1 && hit.sect == -1 && hit.wall == -1 && hit.sprite == -1 && hit.x == CANARY && hit.z == CANARY);
 CHECK(hitscan(&to, 0, 0, 0, 0, &hit, CLIPMASK1) == 0 && hit.sect == -1 && hit.x == 536870911 && hit.y == 536870911 && hit.z == CANARY);
 /* Straight down: the floor, at t = 1000/16384. */
 CHECK(hitscan(&to, 0, 0, 0, 16384, &hit, CLIPMASK1) == 0 && hit.sect == 0 && hit.wall == -1 && hit.x == 100 && hit.y == 100 && hit.z == 0);
 CHECK(cansee(500, 500, -1000, 0, 2048, 2500, -1000, 1) == 1 && cansee(500, 500, -1000, 0, 8500, 300, -1000, 2) == 0);
 CHECK(cansee(500, 500, -1000, 0, 500, 500, -9000, 0) == 1 && cansee(500, 500, -1000, 0, 500, 500, -1000, 1) == 0);
 CHECK(cansee(500, 500, -1000, -1, 600, 600, -1000, 0) == 0);
 /* A free move, then a move into the wall y = 0 with a body of half-size
  * 128: the clip line is y = 128 and the stop is the first point strictly
  * in front of it. */
 x = 500; y = 500; z = -1000; s = 0;
 CHECK(clipmove(&x, &y, &z, &s, 100 << 14, 0, 64, 1024, 1024, CLIPMASK0) == 0 && x == 600 && y == 500 && z == -1000 && s == 0);
 x = 500; y = 300; s = 0;
 CHECK(clipmove(&x, &y, &z, &s, 0, -(400 << 14), 128, 1024, 1024, CLIPMASK0) == 32768 && x == 500 && y == 129 && s == 0);
 x = 500; y = 300; s = -1;
 CHECK(clipmove(&x, &y, &z, &s, 0, -(400 << 14), 128, 1024, 1024, CLIPMASK0) == 0 && x == 500 && y == 300 && s == -1);
 /* Pushed out of the wall y = 0 by steps of 8 until the half-open box of
  * half-size 124 no longer holds it: at y = 124. */
 x = 500; y = 60; s = 0;
 CHECK(pushmove(&x, &y, &z, &s, 128, 1024, 1024, CLIPMASK0) == 0 && x == 500 && y == 124 && s == 0);
 s = -1;
 CHECK(pushmove(&x, &y, &z, &s, 128, 1024, 1024, CLIPMASK0) == -1 && y == 124);
 CHECK(nextsectorneighborz(0, -100, 1, 1) == 1 && nextsectorneighborz(0, 0, 1, 1) == -1 && nextsectorneighborz(2, 0, 1, -1) == -1);
 /* dragpoint: the vertex shared by walls 4 and 8 (and no other). */
 dragpoint(4, 1000, 1000, 0);
 CHECK(wall[4].x == 1000 && wall[8].x == 1000 && wall[8].y == 1000 && wall[5].x == 1024 && wall[11].x == 1024 && wall[0].x == 0);
 CHECK(build_clipline_peak() >= 5);
}

/* ---- the synthetic collision world of synth.h ---- */
static void world_b(void)
{
 int i;
 tw_world_new(COUNT(synth_sectors), COUNT(synth_walls), 0, 64, 8, TW_MINLINES);
 for (i = 0; i < COUNT(synth_sectors); ++i) {
  const int32_t *r = synth_sectors[i];
  sectortype *s = &sector[i];
  s->wallptr = (int16_t)r[0]; s->wallnum = (int16_t)r[1]; s->ceilingz = r[2]; s->floorz = r[3];
  s->ceilingstat = (uint16_t)r[4]; s->floorstat = (uint16_t)r[5]; s->ceilingheinum = (int16_t)r[6];
  s->floorheinum = (int16_t)r[7]; s->lotag = (int16_t)r[8]; s->hitag = (int16_t)r[9];
 }
 for (i = 0; i < COUNT(synth_walls); ++i) {
  const int32_t *r = synth_walls[i];
  walltype *w = &wall[i];
  w->x = r[0]; w->y = r[1]; w->point2 = (int16_t)r[2]; w->nextwall = (int16_t)r[3]; w->nextsector = (int16_t)r[4];
  w->cstat = (uint16_t)r[5]; w->lotag = (int16_t)r[6]; w->hitag = (int16_t)r[7];
 }
 for (i = 0; i < COUNT(synth_sprites); ++i) {
  const int32_t *r = synth_sprites[i];
  spritetype *p = &sprite[i];
  p->x = r[0]; p->y = r[1]; p->z = r[2]; p->cstat = (uint16_t)r[3]; p->picnum = (int16_t)r[4];
  p->clipdist = (uint8_t)r[5]; p->xrepeat = (uint8_t)r[6]; p->yrepeat = (uint8_t)r[7];
  p->xoffset = (int8_t)r[8]; p->yoffset = (int8_t)r[9]; p->sectnum = (int16_t)r[10]; p->statnum = (int16_t)r[11];
  p->ang = (int16_t)r[12]; p->lotag = (int16_t)r[13]; p->hitag = (int16_t)r[14];
 }
 tw_world_rebind(COUNT(synth_sprites)); /* the lists, in index order */
 for (i = 0; i < COUNT(synth_tiles); ++i) {
  const int32_t *r = synth_tiles[i];
  tilesiz[r[0]].x = (int16_t)r[1]; tilesiz[r[0]].y = (int16_t)r[2];
  picanm[r[0]].xofs = (int8_t)r[3]; picanm[r[0]].yofs = (int8_t)r[4];
  tileUpdatePicSiz(r[0]);
 }
 clipmoveboxtracenum = 3; hitscangoal.x = hitscangoal.y = 536870911;
}

#define ROWS(table, body) for (i = 0; i < COUNT(table); ++i) { const int32_t *r = table[i]; body }

static void test_world_b(void)
{
 int32_t o[8];
 int16_t s, t, u;
 vec2_t p, c;
 vec3_t from;
 hitdata_t hit;
 int i;
 ROWS(v_inside, CHECK(inside(r[0], r[1], (int16_t)r[2]) == r[3]);)
 ROWS(v_updatesector, s = (int16_t)r[2]; updatesector(r[0], r[1], &s); CHECK(s == r[3]);)
 ROWS(v_updatesectorz, s = (int16_t)r[3]; updatesectorz(r[0], r[1], r[2], &s); CHECK(s == r[4]);)
 ROWS(v_getzsofslope, getzsofslope((int16_t)r[0], r[1], r[2], &o[0], &o[1]); CHECK(o[0] == r[3] && o[1] == r[4]);)
 ROWS(v_nextsectorneighborz, CHECK(nextsectorneighborz((int16_t)r[0], r[1], (int16_t)r[2], (int16_t)r[3]) == r[4]);)
 ROWS(v_getwalldist, p.x = r[0]; p.y = r[1]; CHECK(getwalldistpoint(p, r[2], &c) == r[3] && c.x == r[4] && c.y == r[5] && getwalldist(p, r[2]) == r[3]);)
 ROWS(v_getsectordist, p.x = r[0]; p.y = r[1]; CHECK(getsectordist(p, r[2], &c) == r[3] && c.x == r[4] && c.y == r[5] && getsectordist(p, r[2], NULL) == r[3]);)
 ROWS(v_clipinsidebox, p.x = r[0]; p.y = r[1]; CHECK(clipinsidebox(p, r[2], r[3]) == r[4]);)
 ROWS(v_getzrange, getzrange(r[0], r[1], r[2], (int16_t)r[3], &o[0], &o[1], &o[2], &o[3], r[4], (uint32_t)r[5]);
  CHECK(o[0] == r[6] && o[1] == r[7] && o[2] == r[8] && o[3] == r[9]);)
 ROWS(v_hitscan, from.x = r[0]; from.y = r[1]; from.z = r[2]; hit.x = hit.y = hit.z = CANARY;
  hitscangoal.x = r[8]; hitscangoal.y = r[9];
  CHECK(hitscan(&from, (int16_t)r[3], r[4], r[5], r[6], &hit, (uint32_t)r[7]) == r[10] && hit.sect == r[11] && hit.wall == r[12] && hit.sprite == r[13]);
  CHECK(hit.x == r[14] && hit.y == r[15] && hit.z == r[16]);)
 hitscangoal.x = hitscangoal.y = 536870911;
 ROWS(v_cansee, CHECK(world_cansee(r[0], r[1], r[2], (int16_t)r[3], r[4], r[5], r[6], (int16_t)r[7], (uint32_t)r[8]) == r[9]);
  if (r[8] == 32) CHECK(cansee(r[0], r[1], r[2], (int16_t)r[3], r[4], r[5], r[6], (int16_t)r[7]) == r[9]);)
 ROWS(v_neartag, neartag(r[0], r[1], r[2], (int16_t)r[3], (int16_t)r[4], &s, &t, &u, &o[0], r[5], (uint8_t)r[6], NULL);
  CHECK(s == r[7] && t == r[8] && u == r[9] && o[0] == r[10]);)
 ROWS(v_clipmove, o[0] = r[0]; o[1] = r[1]; o[2] = r[2]; s = (int16_t)r[3]; clipmoveboxtracenum = r[10];
  CHECK(clipmove(&o[0], &o[1], &o[2], &s, r[4], r[5], r[6], r[7], r[8], (uint32_t)r[9]) == r[11]);
  CHECK(o[0] == r[12] && o[1] == r[13] && o[2] == r[14] && s == r[15]);)
 clipmoveboxtracenum = 3;
 ROWS(v_pushmove, o[0] = r[0]; o[1] = r[1]; o[2] = r[2]; s = (int16_t)r[3];
  CHECK(pushmove(&o[0], &o[1], &o[2], &s, r[4], r[5], r[6], (uint32_t)r[7]) == r[8]);
  CHECK(o[0] == r[9] && o[1] == r[10] && o[2] == r[11] && s == r[12]);)
}

static int32_t skip_all(int32_t spritenum) { (void)spritenum; return 1; }
static int32_t checker_texel(int32_t tilenum, int32_t x, int32_t y) { return (tilenum + x + y) & 1; }

static void test_misc(void)
{
 build_counts_t counts = { 100, 800, 300, 2048 };
 int16_t s, w, p;
 int32_t d;
 /* Side storage: six list arrays and four bit arrays, rounded to 16, then
  * the geometry caches: six grid slots (with their cells), a box and one
  * bit per sector. */
 CHECK(world_cache_bytes(100) == 6u * (32u + 192u * 4u + 64u) + 8u * 100 + 13);
 CHECK(build_world_side_bytes(&counts) == ((2u * 101 + 2u * 1025 + 8u * 2048 + 13 + 100 + 256 + 13 + 15) & ~15u) +
  ((world_cache_bytes(100) + 15u) & ~15u));
 world_b();
 CHECK(Numsprites == 6 && headspritesect[0] == 0 && nextspritesect[0] == 1 && nextspritesect[1] == 4 && nextspritesect[4] == -1);
 CHECK(prevspritesect[0] == 4 && headspritestat[0] == 0 && headspritestat[MAXSTATUS] == 6 && sprite[6].statnum == MAXSTATUS);
 tileUpdatePicSiz(0);
 CHECK(picsiz[1] == (6 | (6 << 4)) && picsiz[2] == (5 | (5 << 4)) && picsiz[3] == (4 | (6 << 4)) && picsiz[0] == (1 | (1 << 4)));
 /* neartag: the tagged sector behind the hole wall at 924, then the tagged
  * sprite in front of it at 412; and the sprite filter. */
 neartag(100, 2048, -1024, 0, 0, &s, &w, &p, &d, 4096, 1, NULL);
 CHECK(s == 1 && w == -1 && p == 0 && d == 412);
 neartag(100, 2048, -1024, 0, 0, &s, &w, &p, &d, 4096, 1, skip_all);
 CHECK(s == 1 && p == -1 && d == 924);
 /* The texel query goes to the bound function. */
 build_bind_texel(checker_texel);
 CHECK(build_texel_transparent(1, 3, 4) == 0 && build_texel_transparent(2, 3, 4) == 1 && build_texel_transparent(3, 19, 69) == 1);
 CHECK(MAXUSERTILES == 30464 && MAXTILES == 8 && F16(-0.5) == -32768 && F16(90) == 5898240);
}

/* ---- binding: the bound state does not depend on what the storage held ---- */
static void test_bind(void)
{
 enum { POOL = 16, WORDS = 4096 };
 static sectortype sectors[3];
 static walltype walls[5];
 static uint32_t sprites[POOL * 11], side[WORDS], first_sprites[POOL * 11], first_side[WORDS];
 build_counts_t counts = { 3, 4, 2, POOL };
 uint32_t bytes = build_world_side_bytes(&counts);
 int round;
 CHECK(bytes <= sizeof side && sizeof(spritetype) == 44);
 build_unbind_world();
 CHECK(sector == NULL && sprite == NULL && headspritesect == NULL && numsectors == 0 && build_spritepool == 0);
 for (round = 0; round < 2; ++round) {
  spritetype *records = (spritetype *)(void *)sprites;
  memset(sprites, round ? 0x5A : 0xA5, sizeof sprites);
  memset(side, round ? 0x5A : 0xA5, sizeof side);
  memset(walls, round ? 0x5A : 0xA5, sizeof walls);
  memset(&records[0], 0, 2 * sizeof(spritetype));
  records[0].sectnum = 2; records[0].statnum = 5; records[1].sectnum = 0; records[1].statnum = 5;
  build_bind_world(&counts, sectors, walls, records, side);
  CHECK(Numsprites == 2 && headspritesect[2] == 0 && headspritesect[0] == 1 && headspritestat[5] == 0 && nextspritestat[0] == 1);
  CHECK(headspritestat[MAXSTATUS] == 2 && sprite[2].statnum == MAXSTATUS && sprite[2].sectnum == -1 && sprite[2].xvel == -1);
  CHECK(sprite[2].x == 0 && sprite[2].cstat == 0 && sprite[15].extra == 0 && sprite[15].picnum == 0);
  CHECK(prevspritesect[7] == 0 && nextspritesect[7] == 0 && show2dsprite[1] == 0 && gotsector[0] == 0);
  CHECK(wall[4].x == 0 && wall[4].point2 == 0 && wall[4].nextsector == 0 && wall[4].extra == 0);
  if (!round) { memcpy(first_sprites, sprites, sizeof sprites); memcpy(first_side, side, bytes); }
 }
 CHECK(!memcmp(first_sprites, sprites, sizeof sprites) && !memcmp(first_side, side, bytes));
}

/* ---- without the strict stop: failure results, nothing outside the tables ---- */
#define FAULTED(n) (build_domain_faults() == (faults += (n)))
static void test_lenient(void)
{
 uint32_t faults, outside, overflows;
 int32_t x, y, z, cz, ch, fz, fh, d, r, o[8];
 int16_t s, w, p;
 vec2_t point, near;
 vec3_t from;
 hitdata_t hit;
 int i, a;
 world_b();
 faults = build_domain_faults();
 CHECK(getceilzofslope(4, 0, 0) == 0 && getflorzofslope(-1, 0, 0) == 0 && FAULTED(2));
 getzsofslope(99, 0, 0, &cz, &fz);
 CHECK(cz == 0 && fz == 0 && FAULTED(1));
 getzrange(500, 500, -1000, 4, &cz, &ch, &fz, &fh, 64, CLIPMASK0);
 CHECK(cz == INT32_MIN && ch == -1 && fz == INT32_MAX && fh == -1 && FAULTED(1));
 from.x = 500; from.y = 500; from.z = -1000; hit.x = hit.y = hit.z = CANARY;
 CHECK(hitscan(&from, 4, 100, 0, 0, &hit, CLIPMASK1) == -1 && hit.sect == -1 && hit.wall == -1 && hit.x == CANARY && FAULTED(1));
 x = 500; y = 500; z = -1000; s = 4;
 CHECK(clipmove(&x, &y, &z, &s, 1 << 20, 0, 64, 0, 0, CLIPMASK0) == 0 && x == 500 && s == 4 && FAULTED(1));
 CHECK(pushmove(&x, &y, &z, &s, 64, 0, 0, CLIPMASK0) == -1 && x == 500 && s == 4 && FAULTED(1));
 neartag(500, 500, -1000, 4, 0, &s, &w, &p, &d, 1024, 3, NULL);
 CHECK(s == -1 && w == -1 && p == -1 && d == 0 && FAULTED(1));
 CHECK(cansee(500, 500, -1000, 0, 600, 600, -1000, 4) == 0 && cansee(500, 500, -1000, 4, 600, 600, -1000, 0) == 0 && FAULTED(2));
 CHECK(nextsectorneighborz(4, 0, 1, 1) == -1 && nextsectorneighborz(-1, 0, 1, 1) == -1 && FAULTED(2));
 point.x = 5; point.y = 6; near.x = near.y = 0;
 CHECK(getsectordist(point, 4, &near) == INT32_MAX && near.x == 5 && near.y == 6 && FAULTED(1));
 CHECK(getwalldistpoint(point, 20, &near) == INT32_MAX && getwalldist(point, -1) == INT32_MAX && clipinsidebox(point, 20, 64) == 0 && FAULTED(3));
 alignflorslope(4, 1, 2, 3); alignceilslope(-1, 1, 2, 3); dragpoint(19, 1, 1, 0); dragpoint(-1, 1, 1, 0);
 CHECK(FAULTED(4) && wall[0].x == 0 && wall[18].x == 4096 && sector[3].ceilingheinum == -256);
 CHECK(klabs(INT32_MIN) == INT32_MAX && getangle(INT32_MIN, 0) == 1024 && getangle(0, INT32_MIN) == 1536 && getangle(INT32_MIN, INT32_MIN) == 1280 && FAULTED(4));
 CHECK(fix16_sdiv(5, 0) == INT32_MAX && fix16_sdiv(-5, 0) == INT32_MIN && fix16_sdiv(0, 0) == 0 && FAULTED(2));
 tileUpdatePicSiz(-1); tileUpdatePicSiz(numtiles);
 CHECK(FAULTED(2));
 /* Sprite lists, tail discipline: bad arguments and overwritten list fields. */
 CHECK(insertsprite(4, 0) == -1 && insertsprite(0, -1) == -1 && insertsprite(0, MAXSTATUS + 1) == -1 && FAULTED(3));
 CHECK(deletesprite(-1) == -1 && deletesprite(64) == -1 && deletesprite(10) == -1 && FAULTED(3));
 CHECK(changespritesect(0, 4) == -1 && changespritesect(-1, 0) == -1 && changespritestat(0, MAXSTATUS) == -1 && changespritestat(10, 0) == -1 && FAULTED(4));
 CHECK(setsprite(-1, &from) == -1 && FAULTED(1));
 sprite[0].sectnum = 99;
 CHECK(changespritesect(0, 1) == -1 && deletesprite(0) == -1 && FAULTED(2));
 sprite[0].sectnum = 0;
 CHECK(Numsprites == 6 && headspritesect[0] == 0 && nextspritesect[0] == 1 && headspritestat[MAXSTATUS] == 6);
 /* Sprite alignment 48 is not specified: such a sprite takes no part. */
 sprite[0].cstat = 0;
 getzrange(512, 2048, -20000, 0, &o[0], &o[1], &o[2], &o[3], 64, CLIPMASK0);
 sprite[0].cstat = (uint16_t)synth_sprites[0][3] | CSTAT_SPRITE_ALIGNMENT;
 getzrange(512, 2048, -20000, 0, &cz, &ch, &fz, &fh, 64, CLIPMASK0);
 CHECK(cz == o[0] && ch == o[1] && fz == o[2] && fh == o[3] && build_domain_faults() > faults);
 faults = build_domain_faults();
 from.x = 100; from.y = 2048; from.z = -1024;
 CHECK(hitscan(&from, 0, 16384, 0, 0, &hit, CLIPMASK1) == 0 && hit.sprite != 0 && build_domain_faults() > faults);
 faults = build_domain_faults();
 x = 100; y = 2048; z = -1024; s = 0;
 (void)clipmove(&x, &y, &z, &s, 300 << 14, 0, 64, 0, 0, CLIPMASK0);
 CHECK(x == 400 && y == 2048 && build_domain_faults() > faults);
 sprite[0].cstat = (uint16_t)synth_sprites[0][3];
 faults = build_domain_faults();
 /* clipmoveboxtracenum outside 1..3 is taken as the nearest of them. */
 clipmoveboxtracenum = 7; x = 500; y = 500; s = 0;
 CHECK(clipmove(&x, &y, &z, &s, 100 << 14, 0, 64, 1024, 1024, CLIPMASK0) == 0 && x == 600 && s == 0 && FAULTED(1));
 clipmoveboxtracenum = 3;
 /* A texel outside the tile is opaque and counted; a tile outside the tables is a fault. */
 build_bind_texel(checker_texel);
 outside = build_texel_outside();
 CHECK(build_texel_transparent(2, 3, 4) == 1 && build_texel_transparent(2, 32, 4) == 0 && build_texel_transparent(2, -1, 5) == 0 && build_texel_transparent(2, 3, 48) == 0);
 CHECK(build_texel_outside() == outside + 3 && build_texel_transparent(99, 0, 0) == 0 && FAULTED(1));
 build_bind_texel(NULL);
 CHECK(build_texel_transparent(2, 3, 4) == 0 && FAULTED(1));
 build_bind_texel(checker_texel);
 /* Head discipline: list fields the game overwrote are not followed. */
 tw_discipline = BUILD_LISTS_HEAD;
 tw_world_new(4, 4, 0, 32, 4, TW_MINLINES);
 tw_discipline = BUILD_LISTS_TAIL;
 a = insertsprite(1, 2);
 sprite[a].statnum = 2000;
 CHECK(a == 0 && deletesprite((int16_t)a) == -1 && changespritestat((int16_t)a, 3) == -1 && FAULTED(2));
 sprite[a].statnum = 2; sprite[a].sectnum = 77;
 CHECK(changespritesect((int16_t)a, 2) == -1 && deletesprite((int16_t)a) == -1 && FAULTED(2));
 sprite[a].sectnum = 1;
 CHECK(insertsprite(9, 2) == -1 && insertsprite(1, -3) == -1 && changespritesect(-1, 0) == -1 && changespritestat(32, 0) == -1 && FAULTED(4));
 CHECK(deletesprite((int16_t)a) == 0 && Numsprites == 0 && headspritestat[MAXSTATUS] == a);
 /* A round room of 200 walls asks for 1000 clip lines; the scratch holds
  * 768 (the walls 0..153), the rest are ignored and the call is counted.
  * One trace, no slide: the first contact is a wall whose lines are held. */
 tw_world_new(1, 200, 0, 8, 4, TW_MINLINES);
 sector[0].wallnum = 200; sector[0].ceilingz = -32768;
 for (i = 0; i < 200; ++i) {
  int32_t angle = i * 2048 / 200;
  wall[i].x = (sintable[(angle + 512) & 2047] * 500) >> 14; wall[i].y = (sintable[angle] * 500) >> 14;
  wall[i].point2 = (int16_t)((i + 1) % 200); wall[i].nextwall = wall[i].nextsector = -1;
 }
 overflows = build_clipline_overflows();
 x = 0; y = 0; z = -1000; s = 0; clipmoveboxtracenum = 1;
 r = clipmove(&x, &y, &z, &s, 2000 << 14, 0, 64, 0, 0, CLIPMASK0);
 clipmoveboxtracenum = 3;
 CHECK(build_clipline_overflows() == overflows + 1 && build_clipline_peak() == 1000);
 CHECK(r >= 32768 && r < 32768 + 154 && x > 300 && x < 500 && s == 0);
 x = 0; y = 0; s = 0;
 CHECK(clipmove(&x, &y, &z, &s, 100 << 14, 0, 64, 0, 0, CLIPMASK0) == 0 && x == 100 && build_clipline_overflows() == overflows + 2);
}

/* ---- the 3D Realms engine-call variant (sw-sim.md 3.3, 3.4 c) ----
 * The rules no probe record decides, each checked against Blood's
 * variant, which must give the other answer (the negative control). */
static int32_t room_move(int variant, int32_t walls, int32_t target, int32_t *ox, int32_t *oy, int16_t *os)
{
 int32_t i, x = 0, y = 0, z = -1000, a, r;
 int16_t s = 0;
 tw_variant = variant;
 tw_world_new(1, walls, 0, 8, 4, 4096);
 tw_variant = BUILD_VARIANT_BLOOD;
 sector[0].wallnum = (int16_t)walls; sector[0].ceilingz = -32768;
 for (i = 0; i < walls; ++i) {
  int32_t angle = i * 2048 / walls;
  wall[i].x = (sintable[(angle + 512) & 2047] * 500) >> 14; wall[i].y = (sintable[angle] * 500) >> 14;
  wall[i].point2 = (int16_t)((i + 1) % walls); wall[i].nextwall = wall[i].nextsector = -1;
 }
 build_walls_moved();
 /* Toward the middle of wall `target`. */
 a = (2 * target + 1) * 1024 / walls;
 clipmoveboxtracenum = 1;
 r = clipmove(&x, &y, &z, &s, ((sintable[(a + 512) & 2047] * 2000) >> 14) * 16384, ((sintable[a & 2047] * 2000) >> 14) * 16384,
              64, 0, 0, CLIPMASK0);
 clipmoveboxtracenum = 3;
 *ox = x; *oy = y; *os = s;
 return r;
}

static int32_t strip_scan(int variant, int32_t sectors, hitdata_t *hit)
{
 int32_t k;
 vec3_t from;
 tw_variant = variant;
 tw_world_new(sectors, 4 * sectors, 0, 8, 4, TW_MINLINES);
 tw_variant = BUILD_VARIANT_BLOOD;
 /* A row of 64-unit squares, each open to the next. */
 for (k = 0; k < sectors; ++k) {
  walltype *w = &wall[4 * k];
  int32_t x0 = 64 * k, x1 = x0 + 64, i;
  sector[k].wallptr = (int16_t)(4 * k); sector[k].wallnum = 4; sector[k].ceilingz = -8192; sector[k].floorz = 8192;
  w[0].x = x0; w[0].y = 0; w[1].x = x1; w[1].y = 0; w[2].x = x1; w[2].y = 64; w[3].x = x0; w[3].y = 64;
  for (i = 0; i < 4; ++i) { w[i].point2 = (int16_t)(4 * k + (i + 1) % 4); w[i].nextwall = w[i].nextsector = -1; }
  if (k + 1 < sectors) { w[1].nextsector = (int16_t)(k + 1); w[1].nextwall = (int16_t)(4 * (k + 1) + 3); }
  if (k > 0) { w[3].nextsector = (int16_t)(k - 1); w[3].nextwall = (int16_t)(4 * (k - 1) + 1); }
 }
 build_walls_moved();
 from.x = 32; from.y = 32; from.z = 0;
 return hitscan(&from, 0, 16384, 0, 0, hit, CLIPMASK1);
}

static void test_3dr_variant(void)
{
 uint32_t faults;
 int32_t o[4], cz, ch, fz, fh, x, y, z, r;
 int16_t s;
 vec3_t from;
 hitdata_t hit;
 /* Alignment 48: no part in getzrange, hitscan, clipmove, and no fault. */
 tw_variant = BUILD_VARIANT_3DR; world_b(); tw_variant = BUILD_VARIANT_BLOOD;
 {
  /* krand: duke-sim.md 3.1's vectors, from randomseed 17 and 0. */
  static const int32_t from17[8][2] = {
   {7155, 468938558}, {1326, 86936935}, {25075, 1643351260}, {34122, -2058724947},
   {16832, 1103165098}, {36251, -1919216029}, {37310, -1849802712}, {47557, -1178234615}
  };
  static const int32_t from0[3][2] = { {0, 1}, {420, 27584622}, {31314, 2052237015} };
  int k;
  randomseed = 17;
  for (k = 0; k < 8; ++k) CHECK(krand() == from17[k][0] && randomseed == from17[k][1]);
  randomseed = 0;
  for (k = 0; k < 3; ++k) CHECK(krand() == from0[k][0] && randomseed == from0[k][1]);
 }
 getzrange(512, 2048, -20000, 0, &o[0], &o[1], &o[2], &o[3], 64, CLIPMASK0);
 sprite[0].cstat = 0;
 getzrange(512, 2048, -20000, 0, &cz, &ch, &fz, &fh, 64, CLIPMASK0);
 sprite[0].cstat = (uint16_t)synth_sprites[0][3] | CSTAT_SPRITE_ALIGNMENT;
 faults = build_domain_faults();
 getzrange(512, 2048, -20000, 0, &o[0], &o[1], &o[2], &o[3], 64, CLIPMASK0);
 CHECK(cz == o[0] && ch == o[1] && fz == o[2] && fh == o[3]);
 from.x = 100; from.y = 2048; from.z = -1024;
 CHECK(hitscan(&from, 0, 16384, 0, 0, &hit, CLIPMASK1) == 0 && hit.sprite != 0);
 x = 100; y = 2048; z = -1024; s = 0;
 (void)clipmove(&x, &y, &z, &s, 300 << 14, 0, 64, 0, 0, CLIPMASK0);
 CHECK(x == 400 && y == 2048 && build_domain_faults() == faults);
 /* Its clipmove codes are signed 16-bit: wall w gives w - 32768. */
 x = 100; y = 2048; z = -1024; s = 0;
 r = clipmove(&x, &y, &z, &s, -4000 * 16384, 0, 64, 0, 0, CLIPMASK0);
 CHECK(r == 3 - 32768);
 /* 1,024 clip lines: a round room of 300 walls asks for 1,500 (five per
  * wall, walls 205 on beyond the first 1,024). Toward wall 250 the 3D Realms
  * variant holds no line of the walls there and leaves the room; Blood's
  * holds them and stops at one of them. */
 r = room_move(BUILD_VARIANT_3DR, 300, 250, &x, &y, &s);
 CHECK(build_clipline_peak() >= 1024 && (int64_t)x * x + (int64_t)y * y > 1500 * 1500 && s == -1);
 r = room_move(BUILD_VARIANT_BLOOD, 300, 250, &x, &y, &s);
 CHECK(r >= 32768 + 205 && r < 32768 + 300 && (int64_t)x * x + (int64_t)y * y < 500 * 500 && s == 0);
 /* No 512-sector cap: a row of 600 sectors open end to end. hitscan's
  * flood reaches the far wall in the 3D Realms variant; Blood's list fills at
  * 512 sectors and the ray meets nothing. */
 CHECK(strip_scan(BUILD_VARIANT_3DR, 600, &hit) == 0 && hit.sect == 599 && hit.wall == 4 * 599 + 1 && hit.x == 600 * 64);
 CHECK(strip_scan(BUILD_VARIANT_BLOOD, 600, &hit) == 0 && hit.sect == -1 && hit.wall == -1);
 /* The control: Blood's variant (bound last) keeps build-math.md's krand. */
 randomseed = 17;
 CHECK(krand() == 435);
}

/* ---- inside() from the grid's wall-free cells (cache.c) ---- */
static void test_cells(void)
{
#if WORLD_VERIFY
 /* A round room of 76 walls has a grid of 16 x 16 cells; inside() checks
  * every answer against the walk over all walls in this build. */
 uint32_t before;
 int32_t i, x, y, round, n = 76, ones[2] = { 0, 0 };
 tw_world_new(1, n, 0, 8, 4, TW_MINLINES);
 sector[0].wallnum = (int16_t)n; sector[0].ceilingz = -32768;
 for (i = 0; i < n; ++i) {
  int32_t angle = i * 2048 / n;
  wall[i].x = (sintable[(angle + 512) & 2047] * 4096) >> 14; wall[i].y = (sintable[angle] * 4096) >> 14;
  wall[i].point2 = (int16_t)((i + 1) % n); wall[i].nextwall = wall[i].nextsector = -1;
 }
 build_walls_moved();
 before = world_cell_answers;
 for (round = 0; round < 2; ++round)
  for (y = -4200; y <= 4200; y += 300)
   for (x = -4200; x <= 4200; x += 300) ones[round] += inside(x, y, 0);
 CHECK(ones[0] == ones[1] && ones[0] > 500 && world_cell_answers > before + 400);
 CHECK(inside(0, 0, 0) == 1 && inside(4000, 4000, 0) == 0 && inside(-1, 1, 0) == 1);
#endif
}

/* ---- passive statuses (include/b64/build.h, engine/world/sprites.c) ---- */
/* The per-sector list of sector n is exactly the given sprites. */
static int side_is(int32_t n, ...)
{
 va_list expected;
 int32_t i = world_side_head[n], want, ok = 1;
 va_start(expected, n);
 for (;;) {
  want = va_arg(expected, int);
  if (want < 0) break;
  if (i != want) { ok = 0; break; }
  i = world_side_next[i];
 }
 va_end(expected);
 return ok && i == -1;
}
#define SIDE(n, ...) side_is(n, __VA_ARGS__, -1)
#define SIDE_EMPTY(n) (world_side_head[n] == -1)
static void test_passive(void)
{
 build_counts_t counts = { 100, 800, 300, 2048 };
 int32_t before = (int32_t)build_world_side_bytes(&counts), i, n;
 int tail;
 /* Declared once per status before a map is bound: the side storage grows
  * by a head per sector and a link per sprite slot. */
 build_unbind_world();
 build_sprite_passive_status(77);
 build_sprite_passive_status(77);
 CHECK(build_world_side_bytes(&counts) == (uint32_t)before + ((2u * 100 + 2u * 2048 + 15u) & ~15u));
 /* The per-sector list is the sector list's sprites of other statuses, in
  * its order, through every list function, in both disciplines. */
 for (tail = 1; tail >= 0; --tail) {
  tw_discipline = tail ? BUILD_LISTS_TAIL : BUILD_LISTS_HEAD;
  tw_world_new(8, 4, 0, 64, 4, TW_MINLINES);
  tw_discipline = BUILD_LISTS_TAIL;
  initspritelists();
  CHECK(world_side_next != NULL && SIDE_EMPTY(3) && SIDE_EMPTY(5));
  CHECK(insertsprite(3, 77) == 0 && insertsprite(3, 1) == 1 && insertsprite(3, 77) == 2 && insertsprite(3, 2) == 3 && insertsprite(5, 1) == 4);
  if (tail) CHECK(SECT(3, 0, 1, 2, 3) && SIDE(3, 1, 3) && SIDE(5, 4));
  else CHECK(SECT(3, 3, 2, 1, 0) && SIDE(3, 3, 1) && SIDE(5, 4));
  CHECK(changespritestat(2, 1) == 0);   /* passive -> listed, in place */
  CHECK(tail ? SIDE(3, 1, 2, 3) : SIDE(3, 3, 2, 1));
  CHECK(changespritestat(0, 0) == 0);   /* before every listed one */
  CHECK(tail ? SIDE(3, 0, 1, 2, 3) : SIDE(3, 3, 2, 1, 0));
  CHECK(changespritestat(1, 77) == 0 && changespritestat(2, 2) == 0);
  CHECK(tail ? SIDE(3, 0, 2, 3) : SIDE(3, 3, 2, 0));
  CHECK(changespritesect(3, 5) == 0);
  CHECK(tail ? SECT(5, 4, 3) && SIDE(5, 4, 3) && SIDE(3, 0, 2) : SECT(5, 3, 4) && SIDE(5, 3, 4) && SIDE(3, 2, 0));
  CHECK(changespritesect(1, 5) == 0);   /* a passive one moves alone */
  CHECK(tail ? SIDE(5, 4, 3) : SIDE(5, 3, 4));
  CHECK(deletesprite(2) >= 0 && deletesprite(4) >= 0);
  CHECK(SIDE(3, 0) && SIDE(5, 3));
  CHECK(insertsprite(5, 6) >= 0);
  n = tail ? 5 : 4;                     /* the free list's order */
  CHECK(tail ? SIDE(5, 3, n) : SIDE(5, n, 3));
  /* Status written directly, then announced. */
  sprite[3].statnum = 77;
  build_sprites_restored();
  CHECK(SIDE(5, n) && SIDE(3, 0));
#if WORLD_VERIFY
  for (i = 0; i < 8; ++i) world_side_check(i, CSTAT_SPRITE_BLOCK, "unit");
#endif
 }
 /* The collision vectors with passive sprites added next to every one:
  * the walks leave them out and give the same results. */
 world_b();
 n = Numsprites;
 for (i = 0; i < n; ++i) {
  int32_t j = insertsprite(sprite[i].sectnum, 77);
  CHECK(j >= 0);
  if (j < 0) break;
  sprite[j].x = sprite[i].x; sprite[j].y = sprite[i].y; sprite[j].z = sprite[i].z;
  sprite[j].cstat = (uint16_t)(sprite[i].cstat & ~(uint32_t)WORLD_PASSIVE_BITS); sprite[j].picnum = sprite[i].picnum;
  sprite[j].clipdist = sprite[i].clipdist; sprite[j].xrepeat = sprite[i].xrepeat; sprite[j].yrepeat = sprite[i].yrepeat;
 }
 CHECK(Numsprites == 2 * n && world_side_head[sprite[0].sectnum] == 0);
 test_world_b();
}

/* The online client's reserved slots (build_net_*, net-qw.md 4.2.3-4.2.5):
 * chains in entry-key order through set, move, clear and relink, the
 * per-sector lists of non-passive sprites kept (status 77 is passive since
 * test_passive), insertsprite handing out client slots only. */
static void test_net(void)
{
 static uint32_t keys[12];
 static uint8_t present[2];
 int tail = 1, i;
 tw_discipline = BUILD_LISTS_TAIL;
 tw_world_new(8, 4, 0, 16, 4, TW_MINLINES);
 initspritelists();
 CHECK(insertsprite(3, 1) == 0 && insertsprite(3, 77) == 1 && insertsprite(3, 1) == 2 && insertsprite(5, 1) == 3 && insertsprite(3, 2) == 4);
 for (i = 0; i < 12; ++i) keys[i] = (uint32_t)i;
 build_net_reserve(12, keys);
 CHECK(STAT(MAXSTATUS, 12, 13, 14, 15) && sprite[5].sectnum == -1 && sprite[5].statnum == MAXSTATUS);
 CHECK(build_net_present(0) && build_net_present(4) && !build_net_present(5) && !build_net_present(12) && !build_net_present(-1));
 CHECK(insertsprite(5, 1) == 12 && Numsprites == 6);
 /* A key between members; a key above every member; one below the head. */
 keys[7] = 1;
 build_net_sprite_set(7, 3, 1);
 CHECK(SECT(3, 0, 1, 7, 2, 4) && SIDE(3, 0, 7, 2, 4) && STAT(1, 0, 2, 3, 12, 7) && Numsprites == 7 && build_net_present(7));
 keys[0] = 10;
 build_net_sprite_set(0, 3, 1);
 CHECK(SECT(3, 1, 7, 2, 4, 0) && SIDE(3, 7, 2, 4, 0) && STAT(1, 2, 3, 12, 7, 0) && Numsprites == 7);
 keys[9] = 0;
 build_net_sprite_set(9, 3, 2);
 CHECK(SECT(3, 9, 1, 7, 2, 4, 0) && SIDE(3, 9, 7, 2, 4, 0) && STAT(2, 4, 9) && sprite[9].sectnum == 3 && sprite[9].statnum == 2);
 /* A sector change: after the client slot, which counts as older. */
 keys[9] = 20;
 build_net_sprite_set(9, 5, 2);
 CHECK(SECT(5, 3, 12, 9) && SIDE(5, 3, 12, 9) && SECT(3, 1, 7, 2, 4, 0) && SIDE(3, 7, 2, 4, 0));
 /* A status change to a passive one, in place. */
 build_net_sprite_set(2, 3, 77);
 CHECK(SECT(3, 1, 7, 2, 4, 0) && SIDE(3, 7, 4, 0) && STAT(77, 1, 2));
 build_net_sprite_set(2, 3, 1);
 CHECK(SECT(3, 1, 7, 2, 4, 0) && SIDE(3, 7, 2, 4, 0));
 build_net_sprite_clear(7);
 CHECK(SECT(3, 1, 2, 4, 0) && SIDE(3, 2, 4, 0) && sprite[7].statnum == MAXSTATUS && sprite[7].sectnum == -1 && !build_net_present(7));
 CHECK(Numsprites == 7);
 build_net_sprite_clear(7);   /* absent already: nothing */
 CHECK(Numsprites == 7 && STAT(MAXSTATUS, 13, 14, 15));
 /* A join image: tables, present bits and keys written, then relinked. */
 present[0] = 1u << 0 | 1u << 2 | 1u << 4; present[1] = 1u << (9 - 8);
 keys[0] = 3; keys[2] = 1; keys[4] = 2; keys[9] = 0;
 sprite[0].sectnum = 3; sprite[0].statnum = 1; sprite[2].sectnum = 5; sprite[2].statnum = 1;
 sprite[4].sectnum = 3; sprite[4].statnum = 2; sprite[9].sectnum = 5; sprite[9].statnum = 2;
 sprite[1].sectnum = 6; sprite[1].statnum = 4;   /* the server's values of an absent slot */
 build_net_relink(present);
 CHECK(SECT(3, 4, 0) && SECT(5, 9, 2) && STAT(1, 0, 2) && STAT(2, 4, 9) && SIDE(3, 4, 0) && SIDE(5, 9, 2));
 CHECK(Numsprites == 4 && STAT(MAXSTATUS, 12, 13, 14, 15) && EMPTY_SECT(6) && headspritestat[4] == -1);
 CHECK(sprite[1].statnum == MAXSTATUS && sprite[1].sectnum == -1 && sprite[12].statnum == MAXSTATUS && !build_net_present(1));
 CHECK(insertsprite(6, 3) == 12 && SECT(6, 12) && Numsprites == 5);
#if WORLD_VERIFY
 for (i = 0; i < 8; ++i) world_side_check(i, CSTAT_SPRITE_BLOCK, "unit");
#endif
}

int tw_unit_run(int32_t pool)
{
 long real_checks, real_failures, detected;
 if (tw_tables_generate()) { TW_LOG("world-unit: generated math tables fail their CRC values\n"); return 1; }
 test_math();
 test_slopes();
 test_lists(1, pool);
 test_lists(0, pool);
 test_world_a();
 world_b();
 test_world_b();
 test_misc();
 test_bind();
 if (!WORLD_STRICT) test_lenient();
 if (!WORLD_STRICT) test_3dr_variant();
 test_cells();
 test_passive();
 test_net();
 real_checks = checks; real_failures = failures;

 /* Negative controls through the same checks: a wall moved by 64 units, a
  * sprite made non-blocking and a wrong sine table must each be noticed. */
 quiet = 1;
 world_b(); wall[1].x += 64; wall[18].x += 64; failures = 0; test_world_b(); detected = failures != 0;
 world_b(); sprite[1].cstat = 16; sprite[5].cstat = 0; failures = 0; test_world_b(); detected += failures != 0;
 {
  static int16_t wrong[2048];
  const int16_t *right = sintable;
  int i;
  for (i = 0; i < 2048; ++i) wrong[i] = right[(i + 64) & 2047];
  world_b();
  sintable = wrong; failures = 0; test_world_b(); detected += failures != 0;
  sintable = right;
 }
 world_b(); failures = 0; test_world_b();
 if (failures) { TW_LOG("world-unit: the unperturbed world fails after the controls\n"); return 1; }
 TW_LOG("world-unit: checks=%ld failed=%ld controls=%ld/3\n", real_checks, real_failures, detected);
 return real_failures || detected != 3;
}

#ifndef TW_ENGINE_LINKED
int main(void) { return tw_unit_run(4096); }
#endif
