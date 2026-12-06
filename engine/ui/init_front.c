/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): b64_front_begin's tables
 * (engine/ui/ui.c), run once at boot: the game's episodes, level counts and
 * skills into b64_ui, and the episodes the pack's map directory lacks. The
 * game's front-end services are weak, as in ui.c (b64_front_begin has
 * checked them). */
#include <string.h>
#include "b64/ui.h"
#include "b64/game.h"
#include "b64/pack.h"
#include "b64/res.h"
#include "b64/tiles.h"
#include "engine/core/sys.h"
#include "engine/code/boot.h"
extern int32_t game_episode_count(void) __attribute__((weak));
extern const char *game_episode_title(int32_t e) __attribute__((weak));
extern int32_t game_level_count(int32_t e) __attribute__((weak));
extern const char *game_level_map(int32_t e, int32_t l) __attribute__((weak));
extern int32_t game_skill_count(void) __attribute__((weak));
extern const char *game_skill_name(int32_t s) __attribute__((weak));
static void copy_name(char *dst,const char *src)
{ uint32_t i=0; if(src)for(;i<B64_UI_NAME-1u && src[i];++i)dst[i]=src[i]; dst[i]=0; }
/* Case-blind: map names as the game's level table writes them (DM1) and
 * as the pack's directory holds them (lower case, 12 bytes, NUL padded). */
static int map_listed(const uint8_t *dir,uint32_t count,const char *name)
{
 uint32_t i,k;
 if(!name)return 0;
 for(i=0;i<count;++i) {
  const uint8_t *e=dir+16u+16u*i;
  for(k=0;k<12u && name[k] && (e[k]|32)==((uint8_t)name[k]|32);++k) { }
  if(!name[k] && (k==12u || !e[k]))return 1;
 }
 return 0;
}
/* b64_ui.absent: the episodes with levels none of whose maps the pack's
 * directory lists (a cart of the two-cart set); fatal when only some are
 * (the cook packs whole episodes). The directory is read into the tile
 * arena, lent for the moment (nothing is resident yet). */
static void episode_presence(void)
{
 b64_file_t file; uint32_t bytes,count,e,l,have; uint8_t *dir;
 b64_pack_find(B64_ID_MAPS,&file);
 dir=b64_tiles_borrow(&bytes);
 if(bytes<file.room)sys_error("ui: map directory of %lu bytes, arena %lu",(unsigned long)file.room,(unsigned long)bytes);
 b64_pack_load(B64_ID_MAPS,dir,bytes);
 count=b64_be32(dir+8);
 if(memcmp(dir,"B64D",4) || file.size!=16u+16u*count)sys_error("ui: map directory");
 for(e=0;e<b64_ui.episodes;++e) {
  for(have=0,l=0;l<b64_ui.levels[e];++l)have+=(uint32_t)map_listed(dir,count,game_level_map((int32_t)e,(int32_t)l));
  if(have && have!=b64_ui.levels[e])
   sys_error("ui: episode %lu has %lu of its %u maps in the pack",(unsigned long)e,(unsigned long)have,b64_ui.levels[e]);
  if(b64_ui.levels[e] && !have)b64_ui.absent|=(uint8_t)(1u<<e);
 }
 b64_tiles_return();
}
void init_front_tables(void)
{
 int32_t e,n;
 /* The game's level table. */
 n=game_episode_count(); if(n>(int32_t)B64_UI_EPISODES)n=(int32_t)B64_UI_EPISODES;
 b64_ui.episodes=(uint8_t)(n>0 ? n : 0);
 for(e=0;e<n;++e) {
  int32_t levels=game_level_count(e);
  const char *t=b64_ui_name(0u,(unsigned)e,NULL,NULL,NULL);   /* the section's (n64-ui.md 6.3), else the game's */
  copy_name(b64_ui.episode[e],t ? t : game_episode_title(e));
  b64_ui.levels[e]=(uint8_t)(levels<0 ? 0 : levels>255 ? 255 : levels);
 }
 n=game_skill_count(); if(n>(int32_t)B64_UI_SKILLS)n=(int32_t)B64_UI_SKILLS;
 b64_ui.skills=(uint8_t)(n>0 ? n : 0);
 for(e=0;e<n;++e)copy_name(b64_ui.skill[e],game_skill_name(e));
 b64_ui.skill_default=(uint8_t)(b64_ui.skills/2u);
 episode_presence();
}
