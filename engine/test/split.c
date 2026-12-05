/* SPDX-License-Identifier: MIT */
/* Code unit `split` (engine/render/split.h): a match's start for the play
 * loop (engine/test/trace.c b64_play_match): checked, logged, given to the
 * game; a scene's match block (include/b64/route.h) checked. */
#include "b64/game.h"
#include "b64/route.h"
#include "b64/res.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/render/split.h"
extern void game_new_match(const game_match_t *match) __attribute__((weak));
int split_route(const b64_route_t *r,game_match_t *out)
{
 static const int32_t most[13]={3,GAME_PLAYERS_MAX,255,255,4,2,3,2,2,1,2,0x7fffffff,0x7fffffff};
 int32_t w[13]; uint32_t k,players=r->players,all=(1u<<players)-1u;
 if(!r->match)return -1;
 for(k=0;k<13u;++k) {
  w[k]=(int32_t)b64_be32(r->match+4u*k);
  if(w[k]<0 || w[k]>most[k] || (r->front && w[k]))return -1;
 }
 if((!r->front && !players) || (r->pad_mask&all)!=all || b64_be32(r->match+72)>1u || (r->front && b64_be32(r->match+72)) ||
    b64_be32(r->match+76))return -1;
 for(k=0;k<players;++k)if(r->runs && !r->run_count[k])return -1;
 out->mode=w[0]; out->players=w[1]; out->episode=w[2]; out->level=w[3]; out->skill=w[4];
 out->monsters=w[5]; out->weapons=w[6]; out->items=w[7]; out->respawn=w[8]; out->friendly_fire=w[9]; out->keys=w[10];
 out->frag_limit=w[11]; out->time_limit_ticks=w[12]; out->drop_packs=(int32_t)b64_be32(r->match+72);
 return 0;
}
void split_match(const split_match_t *a)
{
 const game_match_t *m=a->match;
 if(!game_new_match)sys_error("play: this build's game has no game_new_match");
 if(m->players<1 || m->players>GAME_PLAYERS_MAX)sys_error("play: %ld players",(long)m->players);
 game_new_match(m);
 log_printf("play: match mode=%ld players=%ld episode=%ld level=%ld skill=%ld monsters=%ld weapons=%ld items=%ld respawn=%ld "
            "ff=%ld keys=%ld frags=%ld time=%ld%s\n",(long)m->mode,(long)m->players,(long)m->episode,(long)m->level,
            (long)m->skill,(long)m->monsters,(long)m->weapons,(long)m->items,(long)m->respawn,(long)m->friendly_fire,
            (long)m->keys,(long)m->frag_limit,(long)m->time_limit_ticks,m->drop_packs ? " drop_packs=1" : "");
}
