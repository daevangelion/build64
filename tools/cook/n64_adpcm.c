/* SPDX-License-Identifier: MIT */
/*
 * Cook-time ADPCM helper for the M4 sound formats (contract: the cook's
 * m4 sound-format note; tools/cook/n64_snd.py builds this file with
 * `cc -O2 -std=c99 -shared -fPIC` into the cache and calls it via ctypes).
 *
 * codec 2, B64A: our own fixed-filter ADPCM. Frame = 16 samples: one byte
 * filter << 4 | shift, then 16 residuals packed MSB-first (4 bits: 8 bytes,
 * 3 bits: 6 bytes). Filters (k0, k1) = (0,0) (60,0) (115,-52) (98,-55)
 * (122,-60); x = ((r << T) >> shift) + ((h1*k0 + h2*k1 + 32) >> 6) with
 * T = 12 for 4-bit and 13 for 3-bit residuals, clamped to int16; history
 * starts at 0. The encoder tries every (filter, shift) per frame with the
 * decoder in the loop and keeps the least squared error. The decoder is the
 * host's check of the same rule.
 *
 * Signed right shifts are written as floor division (asr) so the result does
 * not depend on the compiler's choice for negative operands.
 */
#include <stddef.h>
#include <stdint.h>

#define FRAME 16

static const int32_t filters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};

static int64_t asr(int64_t x, int s)
{
    return x >= 0 ? x >> s : ~((~x) >> s);
}

static int32_t clamp16(int64_t x)
{
    return x < -32768 ? -32768 : x > 32767 ? 32767 : (int32_t)x;
}

static int residual(const uint8_t *payload, int i, int bits)
{
    int v = 0, b;
    for (b = 0; b < bits; b++) {
        int bit = i * bits + b;
        v = (v << 1) | ((payload[bit >> 3] >> (7 - (bit & 7))) & 1);
    }
    return v >= (1 << (bits - 1)) ? v - (1 << bits) : v;
}

static void put_residual(uint8_t *payload, int i, int bits, int r)
{
    int b;
    for (b = 0; b < bits; b++) {
        int bit = i * bits + b;
        if ((r >> (bits - 1 - b)) & 1)
            payload[bit >> 3] |= (uint8_t)(1u << (7 - (bit & 7)));
    }
}

int adpcm_frame_bytes(int bits)
{
    return bits == 3 || bits == 4 ? 1 + 2 * bits : -1;
}

/* B64A: n samples -> ceil(n / 16) frames in out. Samples past n in the last
 * frame repeat the last sample and do not count in the error. Returns the
 * bytes written, or -1 for bad arguments. */
long b64a_encode(const int16_t *pcm, long n, int bits, uint8_t *out)
{
    const int top = bits == 4 ? 12 : 13, rmin = -(1 << (bits - 1)), rmax = (1 << (bits - 1)) - 1;
    const int fb = adpcm_frame_bytes(bits);
    long frames, f;
    int32_t h1 = 0, h2 = 0;
    if (fb < 0 || n < 0)
        return -1;
    frames = (n + FRAME - 1) / FRAME;
    for (f = 0; f < frames; f++) {
        int32_t x[FRAME], q[FRAME], bestq[FRAME];
        int m = n - f * FRAME < FRAME ? (int)(n - f * FRAME) : FRAME;
        int filter, shift, i, best_filter = 0, best_shift = 0;
        int32_t best_h1 = 0, best_h2 = 0;
        uint64_t best = UINT64_MAX;
        uint8_t *frame = out + f * fb;
        for (i = 0; i < FRAME; i++)
            x[i] = pcm[f * FRAME + (i < m ? i : m - 1)];
        for (filter = 0; filter < 5; filter++) {
            const int32_t k0 = filters[filter][0], k1 = filters[filter][1];
            for (shift = 0; shift <= top; shift++) {
                const int32_t step = (int32_t)1 << (top - shift);
                int32_t a1 = h1, a2 = h2;
                uint64_t err = 0;
                for (i = 0; i < FRAME; i++) {
                    int32_t p = (int32_t)asr((int64_t)a1 * k0 + (int64_t)a2 * k1 + 32, 6);
                    int32_t e = x[i] - p, r, y;
                    r = e >= 0 ? (e + step / 2) / step : -((-e + step / 2) / step);
                    r = r < rmin ? rmin : r > rmax ? rmax : r;
                    y = clamp16((int64_t)p + asr((int64_t)r * ((int64_t)1 << top), shift));
                    if (i < m) {
                        int64_t d = (int64_t)x[i] - y;
                        err += (uint64_t)(d * d);
                        if (err >= best)
                            break;
                    }
                    q[i] = r;
                    a2 = a1;
                    a1 = y;
                }
                if (i == FRAME && err < best) {
                    best = err;
                    best_filter = filter;
                    best_shift = shift;
                    best_h1 = a1;
                    best_h2 = a2;
                    for (i = 0; i < FRAME; i++)
                        bestq[i] = q[i];
                }
            }
        }
        for (i = 0; i < fb; i++)
            frame[i] = 0;
        frame[0] = (uint8_t)(best_filter << 4 | best_shift);
        for (i = 0; i < FRAME; i++)
            put_residual(frame + 1, i, bits, bestq[i]);
        h1 = best_h1;
        h2 = best_h2;
    }
    return frames * fb;
}

/* B64A: frames -> frames * 16 samples. Returns the samples written, or
 * -1 - f when frame f has a filter or shift outside the format. */
long b64a_decode(const uint8_t *in, long frames, int bits, int16_t *out)
{
    const int top = bits == 4 ? 12 : 13, fb = adpcm_frame_bytes(bits);
    long f;
    int32_t h1 = 0, h2 = 0;
    if (fb < 0 || frames < 0)
        return -1;
    for (f = 0; f < frames; f++) {
        const uint8_t *frame = in + f * fb;
        int filter = frame[0] >> 4, shift = frame[0] & 15, i;
        if (filter > 4 || shift > top)
            return -1 - f;
        for (i = 0; i < FRAME; i++) {
            int64_t p = asr((int64_t)h1 * filters[filter][0] + (int64_t)h2 * filters[filter][1] + 32, 6);
            int32_t y = clamp16(p + asr((int64_t)residual(frame + 1, i, bits) * ((int64_t)1 << top), shift));
            out[f * FRAME + i] = (int16_t)y;
            h2 = h1;
            h1 = y;
        }
    }
    return frames * FRAME;
}
