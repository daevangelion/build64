/* SPDX-License-Identifier: MIT */
#ifndef B64_CODE_BOOT_H
#define B64_CODE_BOOT_H
#include <stdint.h>
/* Code unit `init` (engine/code/init.c): the boot code. Its resident entry
 * points run it (code_run("init", op)) during boot only (include/b64/code.h);
 * inside the unit its parts call each other directly. Operation 0 is
 * code_boot's signature check. */
enum { INIT_OP_SIGNATURE = 0, INIT_OP_PACK_MOUNT, INIT_OP_TABLES_BIND, INIT_OP_TILES_BOOT, INIT_OP_RES_BOOT,
       INIT_OP_GAME_BOOT };
/* The parts (engine/res/init_*.c). */
void init_pack_mount(void);
void init_tables_bind(void);
void init_tiles_boot(void);
void init_res_boot(void);
#endif
