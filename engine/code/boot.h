/* SPDX-License-Identifier: MIT */
#ifndef B64_CODE_BOOT_H
#define B64_CODE_BOOT_H
#include <stdint.h>
#include "b64/route.h"
/* Code unit `init` (engine/code/init.c): the boot code. Its resident entry
 * points run it (code_run("init", op)) during boot only (include/b64/code.h);
 * inside the unit its parts call each other directly. Operation 0 is
 * code_boot's signature check. ROUTE_OPEN, SND_BOOT, PLAY_CHECK,
 * FRONT_TABLES and MSG_BEGIN are the work of b64_route_open, b64_snd_boot,
 * b64_play_boot (its checks of the build's game), b64_front_begin (the
 * game's level table and the pack's episodes) and b64_msg_begin. */
enum { INIT_OP_SIGNATURE = 0, INIT_OP_PACK_MOUNT, INIT_OP_TABLES_BIND, INIT_OP_TILES_BOOT, INIT_OP_RES_BOOT,
       INIT_OP_GAME_BOOT, INIT_OP_ROUTE_OPEN, INIT_OP_SND_BOOT, INIT_OP_PLAY_CHECK, INIT_OP_FRONT_TABLES,
       INIT_OP_MSG_BEGIN };
/* The call block of ROUTE_OPEN (out, data, have) and PLAY_CHECK (route),
 * resident (engine/test/route.c). */
typedef struct { b64_route_t *out; const b64_route_t *route; const uint8_t *data; uint32_t have; } init_route_call_t;
extern init_route_call_t init_route_call;
/* The parts (engine/res/init_*.c, engine/test/init_route.c and init_play.c,
 * engine/snd/init_snd.c, engine/ui/init_front.c and init_msg.c). */
void init_pack_mount(void);
void init_tables_bind(void);
void init_tiles_boot(void);
void init_res_boot(void);
int init_route_open(void);
void init_snd_boot(void);
void init_play_check(void);
void init_front_tables(void);
void init_msg_begin(void);
#endif
