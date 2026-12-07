/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src/gamedef.c at 55c5f95 (the compiler's result as a resource); see game/duke/LICENSE. */
/* The compiled CON image (dukecon.c, duke-cook.md 4). */
#ifndef DUKE_DUKECON_H
#define DUKE_DUKECON_H
#include <stdint.h>

#define DUKE_CON_VERSION 2
#define DUKE_CON_HEADER 120

#ifdef DUKE_CON_TOOL
/* The image of the compiler's result (the tool, after loadefs): the bytes
 * needed; nothing usable is written when they exceed `capacity`. */
uint32_t duke_con_write(uint8_t *out, uint32_t capacity, const uint8_t sha[3][32]);
#else
/* game_init: the script, the per-tile entries and the compiler's tables
 * from the resource; a missing or unknown image is fatal. */
void duke_con_load(void);
/* CRC-32 of the compiled script's words, each little endian (the saves'
 * fingerprint, duke-save.md 3: 1,738,266,956 for the Atomic scripts). */
extern uint32_t duke_script_crc;
#endif
#endif
