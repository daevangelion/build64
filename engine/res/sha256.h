/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_SHA256_H
#define B64_RES_SHA256_H
#include <stdint.h>
/* SHA-256 (FIPS 180-4): custom maps' downloads and slot images
 * (docs/formats/n64-custom.md). Code unit `mapload` on the cart. */
typedef struct { uint32_t h[8]; uint64_t bytes; uint8_t block[64]; uint32_t used; } b64_sha256_t;
void b64_sha256_init(b64_sha256_t *s);
void b64_sha256_update(b64_sha256_t *s, const uint8_t *p, uint32_t n);
void b64_sha256_final(b64_sha256_t *s, uint8_t out[32]);
#endif
