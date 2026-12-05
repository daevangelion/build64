/* SPDX-License-Identifier: MIT */
/* The online link's resident part (include/b64/net.h, docs/design/net.md):
 * the flags the unit sets and the three entry points resident code calls.
 * Everything else is code unit `net`, the QW client too: its resident
 * entry points below pass their arguments in b64_qw_call
 * (engine/net/qw_client.h) and code_call the unit. */
#include <stdint.h>
#include "b64/net.h"
#include "b64/code.h"
#include "engine/net/link.h"
#include "engine/net/qw_client.h"
#include "engine/save/call.h"
#include "engine/core/sys.h"
#include "b64/mem.h"
uint8_t b64_net_on;
/* The QW layer's resident flags (b64/net.h): online play, the server's
 * capture of the engine's services, eng_net_origin's origin. */
uint8_t b64_qw_online;
const b64_qw_capture_t *b64_qw_capture;
int32_t b64_qw_origin_player=-1;
uint32_t b64_qw_origin_flags;
void b64_net_pump(void)
{ if(b64_net_on)(void)code_call("net",(uint32_t)B64_NET_OP_PUMP<<24); }

/* ---- the QW client (unit `net`, engine/net/qw_client.c) ---- */
b64_qw_call_t b64_qw_call;
static uint32_t qw(uint32_t op,void *ptr) { b64_qw_call.ptr=ptr; return code_call("net",op<<24); }
/* game_set_mode and game_net_thin_map_start are the game's net.o (unit
 * net), called here through the pointers the unit handed out at its start:
 * outside any code_call, so the game may code_run its own units inside
 * them, and only while unit net is loaded (the pointers are into it; they
 * are cleared when the unit is unloaded below). */
static void live(void)
{ if(!code_is_loaded("net") || !b64_qw_call.set_mode || !b64_qw_call.thin_start)sys_error("qw: game call without unit net"); }
static void game_mode(int32_t mode) { live(); b64_qw_call.set_mode(mode); }
int b64_qw_client_start(const b64_qw_join_t *join)
{
 /* The local game's unit closure (its map's AI families, D18) goes: the
  * start discards the local game, and a thin map start loads no families,
  * so they would hold the frames the thin map start's units need (a JOIN
  * after a local game: `gstart` did not fit). */
 code_loading_begin();
 code_closure(NULL,0,0);
 if(!code_is_loaded("net"))code_load("net");
 code_loading_end();
 return (int)qw(QWC_OP_START,(void *)join);
}
/* The join image's decode is unit `save`'s, a custom map's slot check unit
 * `mapload`'s (engine/res/overlay.h): between two unit calls. */
void b64_qw_client_receive(void)
{
 uint32_t r;
 while(b64_qw_call.on && (r=qw(QWC_OP_RECEIVE,NULL))!=QWC_REQ_NONE) {
  if(r==QWC_REQ_DECODE)(void)code_run("save",SAVE_OP_DECODE);
  else (void)b64_overlay_mount(b64_qw_call.overlay);
 }
}
void b64_qw_client_cmd(const game_input_t *in) { if(b64_qw_call.on)(void)qw(QWC_OP_CMD,(void *)in); }
int32_t b64_qw_client_player(void) { return b64_qw_call.on ? b64_qw_call.player : -1; }
void b64_qw_client_view(game_view_t *view) { (void)qw(QWC_OP_VIEW,view); }
void b64_qw_present_begin(int32_t frac_q16) { b64_qw_call.value=frac_q16; (void)qw(QWC_OP_PRESENT_BEGIN,NULL); }
void b64_qw_present_end(void) { (void)qw(QWC_OP_PRESENT_END,NULL); }
void b64_qw_view_sprites(spritetype *tsprite,int32_t count) { b64_qw_call.value=count; (void)qw(QWC_OP_VIEW_SPRITES,tsprite); }
int b64_qw_client_state(void) { return b64_qw_call.state; }
const char *b64_qw_client_drop_reason(void) { return b64_qw_call.drop; }
void b64_qw_client_stop(void) { if(b64_qw_call.on)(void)qw(QWC_OP_STOP,NULL); }
void b64_qw_client_list_request(void) { if(b64_qw_call.on)(void)qw(QWC_OP_LIST,NULL); }
const b64_net_list_t *b64_qw_client_list(void) { return b64_qw_call.on ? b64_qw_call.list : NULL; }
void b64_qw_client_connect(uint32_t index) { b64_qw_call.value=(int32_t)index; if(b64_qw_call.on)(void)qw(QWC_OP_CONNECT,NULL); }
typedef char b64_net_server_64[sizeof(b64_net_server_t)==64u ? 1 : -1];
void b64_qw_client_stats(b64_qw_client_stats_t *out) { (void)qw(QWC_OP_STATS,out); }
void b64_qw_client_report(void) { (void)qw(QWC_OP_REPORT,NULL); }
/* The thin map start (net-qw.md 8.1 step 2) inside b64_game_map_start's
 * loading scope: the net part of the row (unit), the game's mode and thin
 * state (resident calls into the loaded unit, see game_mode), JOIN (unit). */
void b64_qw_thin_start(const game_map_t *map)
{
 if(!qw(QWC_OP_MAPPED,(void *)map))return;
 game_mode(GAME_RUN_THIN);
 live();
 b64_qw_call.thin_start(map,b64_qw_call.match,b64_qw_call.player);
 (void)qw(QWC_OP_JOIN,NULL);
}
/* Before a local map load: the row back to the game's full state (9.5). */
void b64_qw_local(void)
{
 b64_overlay_unmount();   /* a custom map's overlay: local play has the pack's maps only */
 if(!b64_qw_call.thin)return;
 (void)qw(QWC_OP_LOCAL,NULL);
 /* local mode's full state needs the whole row: the unit reset it (the
  * engine block and the thin state freed) */
 { b64_mem_stats_t s; b64_mem_stats(B64_MEM_state,&s); if(s.used)sys_error("qw: state row not empty for local mode"); }
 game_mode(GAME_RUN_LOCAL);   /* before net is unloaded: the pointer is into it */
 code_loading_begin(); code_unload("net"); code_loading_end();
 b64_qw_call.set_mode=NULL; b64_qw_call.thin_start=NULL;
}
