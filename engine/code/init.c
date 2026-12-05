/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054; the boot operations are build64's. */
/* Code unit `init` (engine/code/boot.h): the boot code, run by its resident
 * entry points during boot only. Operation 0 is code_boot's signature check. */
#include <stdint.h>
#include "b64/pack.h"
#include "engine/core/sys.h"
#include "engine/code/boot.h"
uint32_t b64_unit_init(uint32_t op);
uint32_t b64_unit_init(uint32_t op)
{
 static const char message[]="build64 M0 boot-only initialization";
 uint32_t hash=0; unsigned i;
 switch(op) {
 case INIT_OP_SIGNATURE:
  for(i=0;i<sizeof(message)-1;++i)hash=hash*33u+(uint8_t)message[i];
  return hash;
 case INIT_OP_PACK_MOUNT: init_pack_mount(); return 0;
 case INIT_OP_TABLES_BIND: init_tables_bind(); return 0;
 case INIT_OP_TILES_BOOT: init_tiles_boot(); return 0;
 case INIT_OP_RES_BOOT: init_res_boot(); return 0;
 case INIT_OP_GAME_BOOT:
  /* Mount the pack (fatal without one), bind the math tables, boot the tile
   * cache, read the game resources (engine/res/glue.h b64_game_boot). */
  init_pack_mount();
  if(!b64_pack_present())sys_error("game: a game needs a pack and this ROM has none");
  init_tables_bind(); init_tiles_boot(); init_res_boot();
  return 0;
 case INIT_OP_ROUTE_OPEN: return (uint32_t)init_route_open();
 case INIT_OP_SND_BOOT: init_snd_boot(); return 0;
 case INIT_OP_PLAY_CHECK: init_play_check(); return 0;
 case INIT_OP_FRONT_TABLES: init_front_tables(); return 0;
 case INIT_OP_MSG_BEGIN: init_msg_begin(); return 0;
 default: sys_error("init: operation %lu",(unsigned long)op);
 }
}
