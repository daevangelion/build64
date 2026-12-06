/* SPDX-License-Identifier: MIT */
/* The front end's cutscenes (engine/ui/ui.c; test/scenes/front-cut-test.route):
 * the synthetic test game (engine/test/testgame.c, B64_GAME=test) with the
 * front-end services of b64/game.h that it lacks, one episode of its two
 * maps, and game_cutscene. Linked as a scene-test source:
 *   B64_SCENE_TEST_SOURCES=engine/ui/scene-frontcut.c
 * game_cutscene starts animations 0 (the intro, at boot) and 1 (the level
 * end: the test game's exit names cutscene 1) of the pack's B64V section
 * with docs/specs/sw-audio.md 7.3's holds and 7.4's cart skip buttons, no
 * cues; any other animation is none. Each frame's decode is logged
 * (`frontcut: frame`), in order, with the scene tick; game_cutscene_end
 * must come once for the animation playing, after its frames. */
#include <string.h>
#include "b64/game.h"
#include "b64/snd.h"
#include "b64/in.h"
#include "b64/engine.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define FRAMES 160
static uint16_t hold[FRAMES];
static int32_t playing=-1,next;
static void cue(int32_t k,void *ctx)
{
 (void)ctx;
 if(k!=next)sys_error("frontcut: anim %ld frame %ld decoded, %ld due",(long)playing,(long)k,(long)next);
 ++next;
 log_printf("frontcut: frame anim=%ld k=%ld scene_tick=%lu\n",(long)playing,(long)k,(unsigned long)b64_eng_state()->tick);
 log_flush();
}
int32_t game_cutscene(int32_t anim)
{
 /* first, middle and last holds (1/120 s) and the skip buttons */
 static const struct { uint16_t first, mid, last; uint32_t skip; } s[2]={
  {360,8,120,0xffffu},                       /* intro: any button */
  {16,16,136,B64_PAD_START|B64_PAD_B}};       /* serpent: START or B */
 int32_t f=eng_cut_frames(anim),k;
 log_printf("frontcut: game_cutscene(%ld) frames=%ld scene_tick=%lu\n",(long)anim,(long)f,
            (unsigned long)b64_eng_state()->tick);
 log_flush();
 if(anim<0 || anim>1 || f<=0)return -1;
 if(f>FRAMES)sys_error("frontcut: anim %ld has %ld frames",(long)anim,(long)f);
 for(k=0;k<f;++k)hold[k]=k==f-1 ? s[anim].last : k ? s[anim].mid : s[anim].first;
 playing=anim; next=0;
 return eng_cut_start(anim,hold,s[anim].skip,NULL,cue,NULL);
}
void game_cutscene_end(int32_t anim)
{
 if(anim!=playing || next<=0)sys_error("frontcut: end of anim %ld, %ld playing",(long)anim,(long)playing);
 log_printf("frontcut: game_cutscene_end(%ld) frames=%ld scene_tick=%lu\n",(long)anim,(long)next,
            (unsigned long)b64_eng_state()->tick);
 log_flush();
 playing=-1;
}
/* ---- the front end's services: one episode of the test game's maps ---- */
uint32_t game_save_sink(void (*sink)(const uint8_t *bytes,uint32_t count,void *ctx),void *ctx)
{
 uint8_t b[64]; uint32_t n=game_save(b,sizeof(b));
 if(n>sizeof(b))sys_error("frontcut: save of %lu bytes",(unsigned long)n);
 sink(b,n,ctx);
 return n;
}
void game_new(int32_t episode,int32_t skill)
{ log_printf("frontcut: new game episode=%ld skill=%ld\n",(long)episode,(long)skill); }
int32_t game_episode_count(void) { return 1; }
const char *game_episode_title(int32_t e) { return e ? NULL : "TEST"; }
const char *game_episode_first_map(int32_t e) { return e ? NULL : "e1m1"; }
int32_t game_level_count(int32_t e) { return e ? 0 : 2; }
const char *game_level_map(int32_t e,int32_t l) { return e || l<0 || l>1 ? NULL : l ? "e1m2" : "e1m1"; }
const char *game_level_title(int32_t e,int32_t l) { return e || l<0 || l>1 ? NULL : l ? "TEST TWO" : "TEST ONE"; }
int32_t game_skill_count(void) { return 1; }
const char *game_skill_name(int32_t s) { return s ? NULL : "NORMAL"; }
void game_level_stats(game_level_stats_t *out) { memset(out,0,sizeof(*out)); }
