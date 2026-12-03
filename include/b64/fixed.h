/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
/* Ported from MIT ac3n64 04134cc. */
#ifndef B64_FIXED_H
#define B64_FIXED_H
#include <stdint.h>
#include <limits.h>
/* Saturating Q16.16. Integer division truncates toward zero on both targets. */
typedef int32_t b64_fixed_t;
static inline b64_fixed_t b64_fixed_clamp(int64_t value)
{ return value > INT32_MAX ? INT32_MAX : value < INT32_MIN ? INT32_MIN : (int32_t)value; }
static inline b64_fixed_t b64_fixed_mul(b64_fixed_t a, b64_fixed_t b)
{ return b64_fixed_clamp((int64_t)a*b/65536); }
static inline b64_fixed_t b64_fixed_add(b64_fixed_t a, b64_fixed_t b)
{ return b64_fixed_clamp((int64_t)a+b); }
#endif
