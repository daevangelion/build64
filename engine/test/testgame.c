/* SPDX-License-Identifier: MIT */
/* The engine's synthetic test game (make B64_TEST=1 B64_GAME=test). It is
 * no game: a trivial implementation of include/b64/game.h that takes every
 * path of the cart link a real game takes (game state and map storage, the
 * resident resources, the map's records, the Build API's tables and sector
 * queries, world tables in the hash, code units by closure per map start
 * with a resident pointer kept across them), so that a trace scene shows
 * host and cart running the same engine path tick by tick. Level flow:
 * after tick EXIT_TICK of its first map it exits to E1M2 (named from the
 * resident blood.ini), after tick RESTART_TICK of that map it restarts it:
 * in a play scene right after E1M2's first frame, whose tile reads are then
 * still in flight on the cart;
 * the second and later map starts name another closure ({a, b}, then
 * {b, c}). A match (game_new_match) adds players 1..3, walkers that start
 * beside the first and move by their own input; hashed only in a match. */
#include <string.h>
#include "b64/game.h"
#include "b64/eng.h"
#include "b64/build.h"
#include "b64/io.h"
#include "b64/gpu.h"
#include "b64/render.h"
#include "build_id.h"
#if !B64_TEST
#error "the test game is linked only in B64_TEST builds"
#endif
#define FNV_BASIS 14695981039346656037ull
#define FNV_PRIME 1099511628211ull
#define SAVE_WORDS 13u
#define EXIT_TICK 200u
#define RESTART_TICK 1u
/* With its restart request the test game leaves a cart read in flight, more
 * than a frame's read budget (as a sound stream or the tile cache may), so
 * the map load must wait it out: its bytes are checked at the next start. */
#define LATE_READ 36864u
static uint8_t late_bytes[LATE_READ] __attribute__((aligned(16)));
static b64_io_req_t late;
/* engine/test/units.def */
extern uint32_t b64_unit_tgame_a(uint32_t);
extern uint32_t b64_unit_tgame_b(uint32_t);
extern uint32_t b64_unit_tgame_c(uint32_t);
typedef struct {
 uint32_t tick, mix, resources, records, slots, weapon;
 int32_t x, y, z, ang_q16, look_q16, sect;
 int32_t players, px[GAME_PLAYERS_MAX], py[GAME_PLAYERS_MAX], pang[GAME_PLAYERS_MAX], psect[GAME_PLAYERS_MAX];
} testgame_t;
static testgame_t *st;
static uint8_t *xsprites; /* the map's xsprite records and the growth slots, in map storage */
static uint32_t starts, stop;
static int32_t visibility;
static uint32_t (*kept)(uint32_t); /* resident pointer into unit tgame_b (D18) */
/* The view effects' test (test/scenes/viewfx-test-e1m1.route): each press
 * of GAME_IN_USEITEM (D-pad down) moves to the next step. Drawing state
 * only: not in the hash or the save. */
enum { FX_NONE, FX_MESSAGES, FX_WATER, FX_SEWER, FX_BEAST, FX_TINT, FX_TILT, FX_ALL, FX_AFTER };
static uint32_t fx;
static uint64_t fnv(uint64_t h,const uint8_t *p,uint32_t n)
{
 while(n--) { h^=*p++; h*=FNV_PRIME; }
 return h;
}
static uint64_t fnv32(uint64_t h,uint32_t v)
{
 uint8_t b[4];
 b[0]=(uint8_t)v; b[1]=(uint8_t)(v>>8); b[2]=(uint8_t)(v>>16); b[3]=(uint8_t)(v>>24);
 return fnv(h,b,4);
}
static uint32_t fold(uint64_t h) { return (uint32_t)(h^(h>>32)); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24; }
static void words(uint32_t *w)
{
 w[0]=st->tick; w[1]=st->mix; w[2]=st->resources; w[3]=st->records; w[4]=st->slots; w[5]=st->weapon;
 w[6]=(uint32_t)st->x; w[7]=(uint32_t)st->y; w[8]=(uint32_t)st->z; w[9]=(uint32_t)st->ang_q16;
 w[10]=(uint32_t)st->look_q16; w[11]=(uint32_t)st->sect; w[12]=(uint32_t)Numsprites;
}
#if defined(B64_TEST_RATE) || defined(B64_TEST_XHAIR)
/* make B64_TEST_RATE=40: the test game declares that rate, so a scene shows
 * the engine's rate schedule (docs/specs/sw-sim.md 1.2) on the same path.
 * make B64_TEST_XHAIR=1: CROSSHAIR on by default (game_draw_2d). */
void game_declare(game_decl_t *out)
{
#ifdef B64_TEST_RATE
 out->tick_hz=B64_TEST_RATE; out->pad_layout=GAME_PAD_BLOOD; out->packet_bytes=0; out->tile_numbers=0;
#endif
#ifdef B64_TEST_XHAIR
 out->crosshair=1;
#endif
}
#endif
void game_init(void)
{
 const uint8_t *cosine,*surface,*seq,*qav; uint32_t n_cos,n_surf,n_seq,n_qav,absent; uint64_t h=FNV_BASIS;
 st=eng_game_state_alloc(sizeof(*st));
 memset(st,0,sizeof(*st));
 st->players=1;
 build_set_spritelists(BUILD_LISTS_HEAD);
 cosine=eng_res(ENG_RES_COSINE,0,&n_cos); surface=eng_res(ENG_RES_SURFACE,0,&n_surf);
 seq=eng_res(ENG_RES_SEQ,0,&n_seq); qav=eng_res(ENG_RES_QAVSIM,0,&n_qav);
 if(!cosine || n_cos!=2048u || !surface || n_surf!=4096u || !seq || n_seq<4u || !qav || n_qav<36u)
  sys_error("testgame: a game resource is missing");
 /* COSINE entry 0 is 2^30 (docs/formats/src-tables.md 4); the files keep their signatures. */
 if(le32(cosine)!=1073741824u || memcmp(seq,"SEQ\x1a",4) || memcmp(qav,"QAV\x1a",4))
  sys_error("testgame: a game resource has the wrong bytes");
 if(eng_res(ENG_RES_SEQ,-1,&absent) || absent || eng_res(ENG_RES_COUNT,0,NULL))sys_error("testgame: eng_res found an absent resource");
 {
  /* The non-resident QAV of the simulation part's first entry: its header
   * and frame 0's first 12 bytes equal the resident part (an unaligned
   * destination, across a 16-byte boundary of the cart). */
  uint8_t whole[1+36+12];
  if(eng_res(ENG_RES_QAV,0,&absent) || absent || eng_res_read(ENG_RES_QAV,0,0,whole+1,36+12)!=48u ||
     memcmp(whole+1,qav,36) || memcmp(whole+37,qav+36,12) || eng_res_read(ENG_RES_QAV,-1,0,whole,1) ||
     eng_res_read(ENG_RES_SURFACE,0,4090,whole,16)!=6u || memcmp(whole,surface+4090,6))
   sys_error("testgame: eng_res_read differs from the resident resources");
  h=fnv(h,whole+1,48);
 }
 h=fnv(h,cosine,n_cos); h=fnv(h,surface,n_surf); h=fnv(h,seq,n_seq); h=fnv(h,qav,n_qav);
 {
  /* The level table's text: the first episode names its second map (in
   * lower case there; the exit names it in upper case, as GameLead's does). */
  uint32_t n_ini,i; const uint8_t *ini=eng_res(ENG_RES_INI,0,&n_ini);
  for(i=0;ini && i+4<=n_ini && memcmp(ini+i,"e1m2",4);++i) { }
  if(!ini || i+4>n_ini)sys_error("testgame: blood.ini without e1m2");
  h=fnv(h,ini,n_ini);
 }
 st->resources=fold(h);
 eng_log("testgame: init resources=%08lx seq0=%lu qavsim0=%lu\n",(unsigned long)st->resources,(unsigned long)n_seq,
         (unsigned long)n_qav);
}
void game_map_start(const game_map_t *m)
{
 static const char *const first[]={"tgame_a","tgame_b"},*const second[]={"tgame_b","tgame_c"};
 uint64_t h=FNV_BASIS; uint32_t own=56u*m->xsprite_count;
 if(m->version!=0x0603u && m->version!=0x0700u)sys_error("testgame: map version %04lx",(unsigned long)m->version);
 /* The first start is the route's e1m1, the later ones its exit e1m2. */
 if(strcmp(m->name,starts ? "e1m2" : "e1m1"))sys_error("testgame: map start %lu on map \"%.15s\"",(unsigned long)starts,m->name);
 eng_code_units(starts ? second : first,2);
 if(!starts)kept=b64_unit_tgame_b;
 ++starts; stop=GAME_STOP_NONE;
 if(late.size) {
  /* Every N64 ROM image starts with this word (PI bus configuration). */
  if(late.state!=B64_IO_DONE || late.done!=LATE_READ || late_bytes[0]!=0x80 || late_bytes[1]!=0x37 ||
     late_bytes[2]!=0x12 || late_bytes[3]!=0x40)
   sys_error("testgame: the read in flight at the restart did not land (state %d, %lu bytes)",late.state,
             (unsigned long)late.done);
  memset(&late,0,sizeof(late));
 }
 visibility=m->visibility;
 h=fnv32(h,m->version); h=fnv32(h,m->mark); h=fnv32(h,(uint32_t)m->revision); h=fnv32(h,m->crc);
 h=fnv(h,m->xsector,60u*m->xsector_count); h=fnv(h,m->xwall,24u*m->xwall_count); h=fnv(h,m->xsprite,own);
 st->records=fold(h);
 st->slots=m->xsprite_count+m->xsprite_growth;
 xsprites=eng_map_alloc(56u*st->slots);
 memcpy(xsprites,m->xsprite,own); memset(xsprites+own,0,56u*m->xsprite_growth);
 st->x=m->startx; st->y=m->starty; st->z=m->startz; st->sect=m->startsect;
 st->ang_q16=((int32_t)m->startang&2047)<<16; st->look_q16=0; st->tick=0;
 {
  /* players 1..3: 256 units apart along x, turned a quarter each */
  int32_t k;
  for(k=1;k<st->players;++k) {
   int16_t s=(int16_t)m->startsect;
   st->px[k]=m->startx+256*k; st->py[k]=m->starty; st->pang[k]=(((int32_t)m->startang+512*k)&2047)<<16;
   updatesector(st->px[k],st->py[k],&s); st->psect[k]=s>=0 ? s : m->startsect;
  }
 }
 if(st->sect>=0 && st->sect<numsectors)eng_tile_hint(sector[st->sect].floorpicnum);
 eng_log("testgame: map start source=%04lx xsector=%lu xwall=%lu xsprite=%lu growth=%lu records=%08lx\n",
         (unsigned long)m->version,(unsigned long)m->xsector_count,(unsigned long)m->xwall_count,
         (unsigned long)m->xsprite_count,(unsigned long)m->xsprite_growth,(unsigned long)st->records);
}
void game_tick(const game_input_t *in,int32_t count)
{
 int32_t a,c,s,k; int16_t sect=(int16_t)st->sect;
 if(count!=st->players)sys_error("testgame: tick for %ld players, the match has %ld",(long)count,(long)st->players);
 for(k=1;k<count;++k) {
  int16_t ps=(int16_t)st->psect[k];
  st->pang[k]=(int32_t)(((uint32_t)st->pang[k]+(uint32_t)in[k].turn)&0x7FFFFFFu);
  a=(st->pang[k]>>16)&2047; c=sintable[(a+512)&2047]; s=sintable[a];
  st->px[k]+=(in[k].forward*c+in[k].strafe*s)/1048576;
  st->py[k]+=(in[k].forward*s-in[k].strafe*c)/1048576;
  updatesector(st->px[k],st->py[k],&ps); st->psect[k]=ps;
  st->mix=st->mix*31u+in[k].buttons;
 }
 ++st->tick;
 st->ang_q16=(int32_t)(((uint32_t)st->ang_q16+(uint32_t)in->turn)&0x7FFFFFFu);
 st->look_q16+=in->look;
 a=(st->ang_q16>>16)&2047; c=sintable[(a+512)&2047]; s=sintable[a];
 /* 32 map units per tick at full speed. */
 st->x+=(in->forward*c+in->strafe*s)/1048576;
 st->y+=(in->forward*s-in->strafe*c)/1048576;
 updatesector(st->x,st->y,&sect); st->sect=sect;
 if((in->buttons&GAME_IN_JUMP) && sect>=0)sector[sect].floorz-=64;
 if(in->weapon)st->weapon=in->weapon;
 if((in->buttons&GAME_IN_USEITEM) && fx<FX_AFTER && ++fx==FX_MESSAGES) {
  /* blood-view.md 5.7: five live at once, four shown; the pickup (lowest
   * priority) is the one hidden; pal 7 and 8 are the system and level
   * text colours. */
  eng_msg("Picked up a pickup (hidden)",0,-10);
  eng_msg("Normal message two",0,0);
  eng_msg("A secret is revealed.",0,10);
  eng_msg("System message four",7,0);
  eng_msg("Level text five",8,20);
 }
 st->mix=st->mix*31u+in->buttons+((uint32_t)in->weapon<<24);
 st->mix+=kept(st->tick)+(starts==1 ? b64_unit_tgame_a(st->tick) : b64_unit_tgame_c(st->tick));
 {
  /* The simulation's texel query (build_texel_transparent) on the map's
   * own pictures: 8 sprite and 8 masked-wall texels per tick, one of them
   * just outside its tile. */
  uint32_t k,seed=st->tick*2654435761u,hits=0;
  for(k=0;k<16u;++k) {
   int32_t tile,x,y;
   seed=seed*1103515245u+12345u;
   tile=k<8u ? (Numsprites ? sprite[(seed>>8)%(uint32_t)Numsprites].picnum : 0) : wall[(seed>>8)%(uint32_t)numwalls].overpicnum;
   if(tile<0 || tile>=numtiles || tilesiz[tile].x<=0 || tilesiz[tile].y<=0)continue;
   x=(int32_t)((seed>>4)%(uint32_t)tilesiz[tile].x); y=(int32_t)((seed>>16)%(uint32_t)tilesiz[tile].y);
   if(k==15u)x=tilesiz[tile].x;
   hits=hits<<1|(uint32_t)build_texel_transparent(tile,x,y);
  }
  st->mix^=hits*40503u;
 }
 if(starts==1 && st->tick==EXIT_TICK)stop=GAME_STOP_EXIT_NORMAL;
 else if(starts==2 && st->tick==RESTART_TICK) {
  stop=GAME_STOP_RESTART;
  memset(&late,0,sizeof(late)); late.dst=late_bytes; late.size=LATE_READ;
  if(b64_io_submit(&late))sys_error("testgame: read rejected");
 }
 if(st->slots)xsprites[56u*(st->tick%st->slots)]^=(uint8_t)in->buttons;
}
uint64_t game_state_hash(void)
{
 uint64_t h=FNV_BASIS; uint32_t w[SAVE_WORDS],i;
 words(w);
 for(i=0;i<SAVE_WORDS;++i)h=fnv32(h,w[i]);
 h=fnv(h,xsprites,56u*st->slots);
 for(i=0;i<(uint32_t)numsectors;++i) { h=fnv32(h,(uint32_t)sector[i].ceilingz); h=fnv32(h,(uint32_t)sector[i].floorz); }
 for(i=0;i<(uint32_t)numwalls;++i) { h=fnv32(h,(uint32_t)wall[i].x); h=fnv32(h,(uint32_t)wall[i].y); }
 for(i=1;i<(uint32_t)st->players;++i) {
  h=fnv32(h,(uint32_t)st->px[i]); h=fnv32(h,(uint32_t)st->py[i]); h=fnv32(h,(uint32_t)st->pang[i]); h=fnv32(h,(uint32_t)st->psect[i]);
 }
 return h;
}
void game_new_match(const game_match_t *m)
{
 if(m->players<1 || m->players>GAME_PLAYERS_MAX)sys_error("testgame: %ld players",(long)m->players);
 st->players=m->players;
 eng_log("testgame: match mode=%ld players=%ld\n",(long)m->mode,(long)m->players);
}
uint32_t game_save(uint8_t *buffer,uint32_t capacity)
{
 uint32_t w[SAVE_WORDS],i;
 if(capacity>=4u*SAVE_WORDS) {
  words(w);
  for(i=0;i<SAVE_WORDS;++i) { buffer[4u*i]=(uint8_t)w[i]; buffer[4u*i+1u]=(uint8_t)(w[i]>>8);
                              buffer[4u*i+2u]=(uint8_t)(w[i]>>16); buffer[4u*i+3u]=(uint8_t)(w[i]>>24); }
 }
 return 4u*SAVE_WORDS;
}
int game_load(const uint8_t *buffer,uint32_t bytes)
{
 if(bytes!=4u*SAVE_WORDS || le32(buffer+16)!=st->slots)return -1;
 st->tick=le32(buffer); st->mix=le32(buffer+4); st->resources=le32(buffer+8); st->records=le32(buffer+12);
 st->slots=le32(buffer+16); st->weapon=le32(buffer+20); st->x=(int32_t)le32(buffer+24); st->y=(int32_t)le32(buffer+28);
 st->z=(int32_t)le32(buffer+32); st->ang_q16=(int32_t)le32(buffer+36); st->look_q16=(int32_t)le32(buffer+40);
 st->sect=(int32_t)le32(buffer+44);
 return 0;
}
void game_stop_info(game_stop_t *out)
{
 memset(out,0,sizeof(*out));
 out->reason=(int32_t)stop;
 /* The exit names cutscene 1: a front-end scene's level-end fade and
  * cutscene (engine/ui/scene-frontcut.c); a trace scene ignores it. */
 if(stop==GAME_STOP_EXIT_NORMAL) { out->next_episode=0; out->next_level=1; memcpy(out->next_map,"E1M2",5); out->cutscene=1; }
}
/* The view: the walker's position at eye level, level horizon. Nothing here
 * changes the game state. */
extern void b64_test_crosshair(const game_view_t *view,uint32_t tick) __attribute__((weak));
void game_view(int32_t player,int32_t layout,game_view_t *out)
{
 memset(out,0,sizeof(*out));
 out->player=player; out->layout=layout;
 out->x=st->x; out->y=st->y; out->ang_q16=st->ang_q16; out->horiz_q16=100<<16;
 out->z=st->sect>=0 ? getflorzofslope((int16_t)st->sect,st->x,st->y)-10240 : st->z;
 out->sect=st->sect; out->visibility=visibility; out->clock=(int32_t)st->tick*4;
 if(player>0 && player<st->players) {
  out->x=st->px[player]; out->y=st->py[player]; out->ang_q16=st->pang[player]; out->sect=st->psect[player];
  out->z=out->sect>=0 ? getflorzofslope((int16_t)out->sect,out->x,out->y)-10240 : st->z;
  /* each player's own look: player 2 underwater, player 3 under a red tint */
  if(player==2)out->palette=1;
  if(player==3 && !b64_test_crosshair) { out->tint_r=255; out->tint_a=80; }
  return;
 }
 switch(fx) {
 case FX_WATER: out->palette=1; break;
 case FX_SEWER: out->palette=3; break;
 case FX_BEAST: out->palette=2; break;
 case FX_TINT: out->tint_r=255; out->tint_a=120; break;               /* pain q = 20 (blood-view.md 4.4) */
 case FX_TILT: out->tilt=170; break;                                  /* delirium's largest roll (1.5) */
 case FX_ALL: out->palette=1; out->tilt=-170; out->tint_r=out->tint_g=255; out->tint_a=60; break;   /* pickup 30 */
 default: break;
 }
}
/* The sprite pass: copies of every fifth sprite drawn with lookup 2. */
int32_t game_view_sprites(spritetype *tsprite,int32_t count,int32_t capacity,const game_view_t *view)
{
 int32_t i;
 (void)capacity; (void)view;
 for(i=0;i<count;++i)if(!(tsprite[i].owner%5))tsprite[i].pal=2;
 return count;
}
/* The 2D layer of every layer kind: the pitchfork at the weapon's rest
 * origin (5.4 worked example), the crosshair, the mini HUD's left panel and
 * the tick's last three digits, one tile turned a quarter, and a line of
 * the small font at 1:1 (glyph tiles from 4384 by character code - 32;
 * point sampled, so a texel edge on the cart shows as a smeared glyph).
 * With CROSSHAIR on (eng_crosshair) the crosshair is drawn half-blended
 * (ENG_2D_BLEND50), and in the full view also over a white and a black
 * square (engine pixels 16..47 and 56..87 by 120..151, b64_gpu_tint): the
 * blend's two extremes, where a mark pixel must lie between its own colour
 * and the square's (docs/design/render.md 6.3: no wrap). */
void game_draw_2d(const game_view_t *view)
{
 static const char text[]="Blood SMALL font abcxyz";
 uint32_t n=st->tick%1000u,i; int32_t x=4;
 /* A split view's 2D space (b64/eng.h): HALF 320x100, QUARTER 160x100;
  * the bottom items move up by 100, a quarter's right ones by 160. */
 int32_t up=view->layout==GAME_LAYOUT_FULL ? 0 : 100,w=view->layout==GAME_LAYOUT_QUARTER ? 160 : 320;
 if(b64_test_crosshair) { b64_test_crosshair(view,st->tick); return; }
 eng_rotatesprite(ENG_2D_VIEW,(w/2-1)<<16,(184-up)<<16,65536,0,3222,0,0,2,0,0,w-1,199-up);
 if(!eng_crosshair())eng_rotatesprite(ENG_2D_VIEW,(w/2)<<16,(90-up/2)<<16,65536,0,2319,0,0,2,0,0,w-1,199-up);
 else {
  eng_rotatesprite(ENG_2D_VIEW|ENG_2D_BLEND50,(w/2)<<16,(90-up/2)<<16,65536,0,2319,0,0,2,0,0,w-1,199-up);
  if(view->layout==GAME_LAYOUT_FULL) {
   static const uint8_t white[4]={255,255,255,255},black[4]={0,0,0,255};
   b64_draw2d_flush();
   b64_gpu_tint(white,16,120,48,152); b64_gpu_tint(black,56,120,88,152);
   /* the squares' centres (32, 136) and (72, 136): the view layer's rows
    * are 1.2 engine rows (virtual 113.33) */
   eng_rotatesprite(ENG_2D_VIEW|ENG_2D_BLEND50,32<<16,7427413,65536,0,2319,0,0,2,0,0,319,199);
   eng_rotatesprite(ENG_2D_VIEW|ENG_2D_BLEND50,72<<16,7427413,65536,0,2319,0,0,2,0,0,319,199);
  }
 }
 eng_rotatesprite(ENG_2D_HUD_BOTTOM,34<<16,(187-up)<<16,65536,0,2201,16,0,74,0,0,w-1,199-up);
 for(i=0;i<3;++i)eng_rotatesprite(ENG_2D_HUD_BOTTOM,(8+9*(int32_t)i)<<16,(183-up)<<16,65536,0,
                                 2190+(int32_t)(i==0 ? n/100u : i==1 ? n/10u%10u : n%10u),0,0,10,0,0,w-1,199-up);
 eng_rotatesprite(ENG_2D_HUD_TOP,(w-20)<<16,20<<16,65536,512,2319,0,0,1|2,0,0,w-1,199-up);
 /* Not from the view effects' messages step on: the message lines are there. */
 for(i=0;fx<FX_MESSAGES && text[i];++i) {
  int32_t tile=4384+text[i]-32;
  if(text[i]!=' ')eng_rotatesprite(ENG_2D_HUD_TOP,x<<16,4<<16,65536,0,tile,0,0,16,0,0,319,199);
  x+=text[i]==' ' ? 4 : tilesiz[tile].x+1;
 }
}
