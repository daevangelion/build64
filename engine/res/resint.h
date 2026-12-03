/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_RESINT_H
#define B64_RES_RESINT_H
#include <stdint.h>
#include "b64/res.h"
/* The game resource sections (docs/formats/n64-game.md): engine/res/resources.c's
 * state as their boot (code unit `init`, engine/res/init_res.c) sees it. */
#define RES_ID 32u
#define RES_VERSION 1u
#define RES_HEADER 16u
#define RES_ENTRY 12u
#define RES_BOUNCE 1024u /* bytes of one cart read of eng_res_read, a multiple of 16 */
int res_booted(void);
void res_set_booted(void);
/* Type `type`'s section as loaded (its directory at least), its entry count and file. */
void res_bind(uint32_t type, const uint8_t *section, uint32_t count, const b64_file_t *file);
void res_set_bounce(uint8_t *bounce);
#endif
