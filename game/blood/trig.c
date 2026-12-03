/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/trig.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "trig.h"



int OctantTable[8] = { 5, 6, 2, 1, 4, 7, 3, 0 };

int GetOctant(int x, int y)
{
    int vc = klabs(x)-klabs(y);
    return OctantTable[7-(x<0)-(y<0)*2-(vc<0)*4];
}

void RotateVector(int *dx, int *dy, int nAngle)
{
    int ox = *dx;
    int oy = *dy;
    *dx = dmulscale30r(ox, Cos(nAngle), -oy, Sin(nAngle));
    *dy = dmulscale30r(ox, Sin(nAngle), oy, Cos(nAngle));
}

void RotatePoint(int *x, int *y, int nAngle, int ox, int oy)
{
    int dx = *x-ox;
    int dy = *y-oy;
    *x = ox+dmulscale30r(dx, Cos(nAngle), -dy, Sin(nAngle));
    *y = oy+dmulscale30r(dx, Sin(nAngle), dy, Cos(nAngle));
}

/* The table memory comes from the game state pool (gamemem.c); the first
 * quadrant is the COSINE resource, 512 little-endian 32-bit values. */
UNIT_CODE(ginit) void trigInit(void)
{
    uint32_t nSize;
    const uint8_t *pTable = eng_res(ENG_RES_COSINE, 0, &nSize);
    if (!pTable)
        ThrowError("Cosine table not found");
    if (nSize != 2048)
        ThrowError("Cosine table incorrect size");
    for (int i = 0; i < 512; i++)
    {
        const uint8_t *p = pTable+i*4;
        costable[i] = (int)((uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24));
    }
    costable[512] = 0;
    for (int i = 513; i <= 1024; i++)
    {
        costable[i] = -costable[1024-i];
    }
    for (int i = 1025; i < 2048; i++)
    {
        costable[i] = costable[2048 - i];
    }
}

/* ---- the reference's single-precision statement, in integers ----
 *
 *   q16horiz = fix16_from_float(100.f*tanf(fix16_to_float(q16look)*fPI/1024.f));
 *
 * Every step is an IEEE single-precision operation with round to nearest
 * even: the conversion of the 16.16 look angle to float, the scaling by
 * 1/65536 (exact), the product with the float nearest to pi, the scaling by
 * 1/1024 (exact), the tangent (correctly rounded), the product with 100,
 * the scaling by 65536 (exact), the addition of +-0.5 and the truncation to
 * an integer. A value is held as sign, 24-bit mantissa m (2^23 <= m < 2^24)
 * and exponent e (value m * 2^e). The tangent is computed as x * (sin(x)/x)
 * / cos(x) with the two series in 2.62 fixed point, which leaves more than
 * 30 bits beyond the 24 kept. Checked against the host's float arithmetic
 * for every look angle the game can hold (PORT.md section 7). */
typedef struct SOFTFLOAT { uint32_t m; int e; } SOFTFLOAT;

static void mul64(uint64_t a, uint64_t b, uint64_t *pHi, uint64_t *pLo)
{
    uint64_t al = (uint32_t)a, ah = a>>32, bl = (uint32_t)b, bh = b>>32;
    uint64_t ll = al*bl, lh = al*bh, hl = ah*bl, hh = ah*bh;
    uint64_t mid = (ll>>32)+(uint32_t)lh+(uint32_t)hl;
    *pLo = (mid<<32)|(uint32_t)ll;
    *pHi = hh+(lh>>32)+(hl>>32)+(mid>>32);
}

static uint64_t mulQ62(uint64_t a, uint64_t b)
{
    uint64_t hi, lo;
    mul64(a, b, &hi, &lo);
    return (hi<<2)|(lo>>62);
}

/* Round the non-zero value (hi:lo) * 2^e to 24 bits, to nearest even. */
static SOFTFLOAT softRound(uint64_t hi, uint64_t lo, int e)
{
    SOFTFLOAT f;
    int p = 127;
    while (!((p >= 64 ? hi>>(p-64) : lo>>p)&1))
        p--;
    if (p <= 23)
    {
        f.m = (uint32_t)(lo<<(23-p));
        f.e = e-(23-p);
        return f;
    }
    int shift = p-23;
    uint64_t m, round, sticky;
    if (shift >= 64)
    {
        m = hi>>(shift-64);
        round = shift == 64 ? lo>>63 : (hi>>(shift-65))&1;
        sticky = lo != 0 && shift > 64 ? 1 : (shift == 64 ? (lo<<1) != 0 : 0);
        if (shift > 65)
            sticky |= (hi&((1ull<<(shift-65))-1)) != 0;
        if (shift == 65)
            sticky |= lo != 0;
    }
    else
    {
        m = (lo>>shift)|(hi<<(64-shift));
        round = (lo>>(shift-1))&1;
        sticky = (lo&((1ull<<(shift-1))-1)) != 0;
    }
    if (round && (sticky || (m&1)))
        m++;
    if (m == (1u<<24))
    {
        m >>= 1;
        shift++;
    }
    f.m = (uint32_t)m;
    f.e = e+shift;
    return f;
}

fix16_t trigLookHoriz(fix16_t q16look)
{
    if (q16look == 0)
        return 0;
    int const nSign = q16look < 0;
    uint32_t nMag = nSign ? 0u-(uint32_t)q16look : (uint32_t)q16look;
    // (float)q16look / 65536
    SOFTFLOAT f = softRound(0, nMag, -16);
    // * fPI (13176795 * 2^-22) / 1024
    f = softRound(0, (uint64_t)f.m*13176795u, f.e-22-10);
    // tanf: x = f.m * 2^f.e, 0 < x < 2
    dassert(f.e >= -61 && f.e <= -23);
    uint64_t const one = 1ull<<62;
    uint64_t x2;
    int nShift = 2*f.e+62;
    if (nShift >= 0)
        x2 = ((uint64_t)f.m*f.m)<<nShift;
    else
        x2 = ((uint64_t)f.m*f.m)>>-nShift;
    uint64_t s = one, c = one;
    for (int k = 12; k >= 1; k--)
    {
        s = one-mulQ62(x2, s)/(uint64_t)((2*k)*(2*k+1));
        c = one-mulQ62(x2, c)/(uint64_t)((2*k-1)*(2*k));
    }
    // r = s / c in 2.62
    uint64_t r = s/c, rem = s%c;
    for (int i = 0; i < 62; i++)
    {
        rem <<= 1;
        r <<= 1;
        if (rem >= c)
        {
            rem -= c;
            r |= 1;
        }
    }
    uint64_t hi, lo;
    mul64(f.m, r, &hi, &lo);
    f = softRound(hi, lo|(rem != 0), f.e-62);
    // 100.f * tan
    f = softRound(0, (uint64_t)f.m*100u, f.e);
    // * 65536, + 0.5 toward the sign, truncate
    int e = f.e+16;
    uint32_t nResult;
    if (e > 0)
    {
        nResult = f.m<<e;
    }
    else if (e == 0)
    {
        nResult = f.m+(f.m&1);
    }
    else if (e < -40)
    {
        nResult = 0;
    }
    else
    {
        SOFTFLOAT t = softRound(0, (uint64_t)f.m+(1ull<<(-1-e)), e);
        nResult = t.e >= 0 ? t.m<<t.e : (t.e > -32 ? t.m>>-t.e : 0);
    }
    return nSign ? -(fix16_t)nResult : (fix16_t)nResult;
}
