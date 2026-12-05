/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc). */
#ifndef B64_ENGINE_H
#define B64_ENGINE_H
#include <stdint.h>
#include "b64/route.h"
/* What the platform layers drive. Diagnostic route state, not game logic.
 * Hash encoding excludes pointers and native padding: four big-endian
 * words, including the packed pad. */
typedef struct {
 uint32_t tick, seed, input_crc;
 b64_input_t input;
} b64_state_t;
uint32_t b64_random(uint32_t *state);
void b64_eng_boot(void);
void b64_eng_start(uint32_t seed);
void b64_eng_tick(b64_input_t input);
uint32_t b64_state_hash(const b64_state_t *state);
const b64_state_t *b64_eng_state(void);
void b64_boot_card(uint16_t *pixels);
/* The boot card's 3x5 font (engine/test/card.c): digits, A-Z, - / : and
 * space; any other glyph is fatal. */
void b64_card_text(uint16_t *fb,int x,int y,const char *s,int scale,uint16_t color);
#endif
