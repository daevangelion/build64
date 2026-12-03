/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_PACKINT_H
#define B64_RES_PACKINT_H
#include <stdint.h>
#include "b64/res.h"
/* engine/res/pack.c's state as the pack's mount (code unit `init`,
 * engine/res/init_pack.c) sees it. */
b64_filetable_t *pack_table(void);
void pack_set_mounted(void);
/* One synchronous cart read with engine I/O otherwise idle. */
void pack_read_sync(void *dst, uint32_t offset, uint32_t bytes);
#endif
