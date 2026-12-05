/* SPDX-License-Identifier: MIT */
/* The QW client (docs/design/net-qw.md 6-9): code unit `net` on the cart
 * (engine/net/qw_client.c, qw_client_apply.c), reached from resident code
 * only through engine/net/net.c, which passes pointer arguments in one
 * resident call block (code_call carries the operation only). */
#ifndef B64_NET_QW_CLIENT_H
#define B64_NET_QW_CLIENT_H
#include <stdint.h>
#include "b64/net.h"
#include "engine/net/qw.h"
#include "engine/net/custom.h"
#include "engine/res/overlay.h"
/* Operations: code_call("net", op << 24). */
enum {
 QWC_OP_START = 0x10, QWC_OP_RECEIVE, QWC_OP_CMD, QWC_OP_VIEW, QWC_OP_PRESENT_BEGIN, QWC_OP_PRESENT_END,
 QWC_OP_VIEW_SPRITES, QWC_OP_STOP, QWC_OP_STATS, QWC_OP_REPORT, QWC_OP_MAPPED, QWC_OP_JOIN, QWC_OP_LOCAL,
 QWC_OP_LIST, QWC_OP_CONNECT   /* the server browser: LIST_REQ; CONNECT to entry `value` */
};
/* QWC_OP_RECEIVE's answer: the resident caller decodes the join image
 * (code_run("save", SAVE_OP_DECODE) on the save call block the unit
 * filled) and receives again. */
/* QWC_REQ_OVERLAY: the resident caller checks and mounts the custom map's
 * slot (b64_overlay_mount on b64_qw_call.overlay, unit `mapload`) and
 * receives again. */
enum { QWC_REQ_NONE, QWC_REQ_DECODE, QWC_REQ_OVERLAY };
/* Resident (engine/net/net.c). The unit mirrors its state, player and drop
 * reason here after every call, so resident readers need no unit call;
 * `load` asks the online loop (engine/test/trace.c) to load map[]. */
typedef struct {
 void *ptr;
 int32_t value;
 int32_t state, player;
 uint8_t on;     /* a client was started: the unit owns the game state row */
 uint8_t thin;   /* the game is in thin mode (GAME_RUN_THIN) */
 uint8_t load;   /* the unit wants map[] loaded (b64_play_online_receive) */
 char map[16];
 char drop[48];
 /* The game's mode switch and thin map start (the game's net.o, unit
  * `net`), handed out by the unit: resident code calls them through these
  * pointers outside any code_call, with unit net loaded, so the game may
  * code_run its own units inside them (docs/design/net.md 8). */
 void (*set_mode)(int32_t mode);
 void (*thin_start)(const game_map_t *map, const game_match_t *match, int32_t player);
 const game_match_t *match;
 /* The server list (the unit's, in the state row) once asked for. */
 const b64_net_list_t *list;
 /* Test clients only (NULL in play): the usercmd for stamp `tick` (the
  * server tick it is meant for) replaces the pad sample, so a scripted
  * session replays the same whatever the join timing; with it set, a
  * merged tick emits nothing. Resident code; called from the unit. */
 void (*cmd_input)(uint32_t tick, game_input_t *in);
 /* A custom map (docs/specs/net-custommaps.md): its slot for the mount
  * (in the client, the game state row), and the bridge's progress for
  * the front's LOADING screen (phase B64_MAP_PHASE_*, 0 none; bytes done
  * of total). */
 b64_overlay_call_t *overlay;
 uint8_t dl_phase;
 uint32_t dl_done, dl_total;
} b64_qw_call_t;
extern b64_qw_call_t b64_qw_call;
/* Resident: the thin map start (b64_game_map_start's `start`), and the
 * switch back to local mode before a local map load (trace.c b64_play_load). */
void b64_qw_thin_start(const game_map_t *map);
void b64_qw_local(void);

/* ---- inside the unit ---- */
/* The game's online calls are weak (as engine/test/trace.c's): a build
 * without a game links, and a client start there fails closed. */
#define QWC_WEAK __attribute__((weak))
extern void game_set_mode(int32_t) QWC_WEAK;
extern void game_net_layout(game_net_layout_t *) QWC_WEAK;
extern uint32_t game_net_move_record(int32_t, uint8_t *) QWC_WEAK;
extern uint32_t game_net_hud_record(int32_t, uint8_t *) QWC_WEAK;
extern uint32_t game_net_global_record(uint8_t *) QWC_WEAK;
extern void game_net_sprite_extra(int32_t, uint8_t *) QWC_WEAK;
extern void game_net_sector_extra(int32_t, uint8_t *) QWC_WEAK;
extern void game_net_wall_extra(int32_t, uint8_t *) QWC_WEAK;
extern void game_net_set_move_record(int32_t, const uint8_t *) QWC_WEAK;
extern void game_net_set_hud_record(int32_t, const uint8_t *) QWC_WEAK;
extern void game_net_set_global_record(const uint8_t *) QWC_WEAK;
extern void game_net_set_sprite_extra(int32_t, const uint8_t *) QWC_WEAK;
extern void game_net_set_sector_extra(int32_t, const uint8_t *) QWC_WEAK;
extern void game_net_set_wall_extra(int32_t, const uint8_t *) QWC_WEAK;
extern int32_t game_net_player_sprite(int32_t) QWC_WEAK;
extern int32_t game_net_player_angle(int32_t) QWC_WEAK;
extern int32_t game_net_player_alive(int32_t) QWC_WEAK;
extern void game_net_thin_map_start(const game_map_t *, const game_match_t *, int32_t) QWC_WEAK;
extern void game_net_predict(int32_t, const game_input_t *, int32_t) QWC_WEAK;
extern void game_net_unview(void) QWC_WEAK;
extern void game_net_event(const void *, uint32_t) QWC_WEAK;
extern void game_net_client_tick(uint32_t) QWC_WEAK;
extern void game_view(int32_t, int32_t, game_view_t *) QWC_WEAK;
#define QWC_RING B64_QW_CMD_RING
#define QWC_SPR 192u      /* interpolated sprites (7.2) */
#define QWC_SEC 64u       /* interpolated sectors */
#define QWC_WALL 128u     /* interpolated walls */
#define QWC_NOSAMPLE 0xffu
typedef struct { uint32_t tick; int32_t x, y, z; int16_t ang; uint8_t pad[2]; } qwc_ssamp_t;
typedef struct { int16_t index; uint8_t n, pad; qwc_ssamp_t s[3]; } qwc_sent_t;
typedef struct { uint32_t tick; int32_t cz, fz; int16_t ch, fh; } qwc_csamp_t;
typedef struct { int16_t index; uint8_t n, drawn; qwc_csamp_t s[3]; } qwc_cent_t;
typedef struct { uint32_t tick; int32_t x, y; } qwc_wsamp_t;
typedef struct { int16_t index; uint8_t n, drawn; qwc_wsamp_t s[3]; } qwc_went_t;
typedef struct {
 uint32_t tick;                /* usercmd tick */
 uint8_t valid, predicted, held, pad;   /* held: not predicted, prediction held (8.3) */
 game_input_t in;
 uint32_t angle;               /* game_net_player_angle before its prediction */
 int32_t ang_after;            /* after it */
 uint32_t est;                 /* the estimated server tick when it was made (3.3) */
 spritetype spr;               /* the own sprite after it */
 int32_t fz, cz;               /* that sector's floor and ceiling in the world it was predicted against */
} qwc_ring_t;
/* The map's part of the row, after the client (net-qw.md 9.5). */
typedef struct {
 int32_t pool;                 /* P: reserved slots */
 uint32_t *keys;               /* [P] entry keys */
 uint8_t *present;             /* bitmap_size(P) */
 uint8_t *sprmap;              /* [P] sprite -> interpolation entry */
 uint8_t *move, *hud, *global; /* the server's records */
 uint8_t *ring_move;           /* [QWC_RING][move_bytes] */
 qw_boxes_t boxes;
 qw_ctx_t ctx;
 qwc_ring_t ring[QWC_RING];
 qwc_sent_t spr[QWC_SPR];
 qwc_cent_t sec[QWC_SEC];
 qwc_went_t wall[QWC_WALL];
 uint32_t spr_cursor, sec_cursor, wall_cursor;
 spritetype shadow;            /* the server's own player sprite (the table holds the prediction) */
 int32_t own;                  /* its slot, -1 none */
 uint8_t tx[256];
} qwc_map_t;
/* The client: first in the row, at the same address after every reset. */
typedef struct {
 uint8_t arena[B64_NET_ARENA] __attribute__((aligned(16)));   /* the link's, when the client opened it */
 /* the link's: a LINK message came (the bridge heard this link's HELLO);
  * a LIST_REQ waits for it (a HELLO frame drops the staged messages) */
 uint8_t link_heard, list_want;
 uint8_t rx[B64_NET_MSG_MAX] __attribute__((aligned(4)));    /* one received message */
 uint8_t own_link, mapped, mapchange, ready, decoding, cmds_on, merge_pending, refresh;
 uint8_t name_acked, pred_any;
 uint32_t pred_u;              /* newest usercmd tick counted by the prediction statistics */
 int32_t slot;
 b64_qw_join_t join;
 qw_info_t info;
 game_net_layout_t layout;
 uint32_t content, excl;
 uint32_t ticks;               /* client ticks (b64_qw_client_cmd) */
 uint32_t t_heard, t_info, t_join, t_jack, t_ready, t_loading, t_frame, t_msg;
 /* join (8.1) */
 uint8_t *jbuf;
 uint32_t jcap, jid, jtotal, jcrc, jfrags, jgot, jresent, jimage;
 uint8_t jbits[64];
 /* frames (4.1) */
 uint8_t have_frame, rel_init, ev_init, prev_subst;
 uint8_t run_dead;             /* the own player not alive at a substituted frame of the current run */
 uint32_t newest, ack_bits, frame_tick, since_frame, last_u;
 uint32_t held;                /* usercmds made while prediction held (8.3) */
 int32_t slack, slack_cool, slack_high;
 uint8_t lead_extra, lead_merge;   /* usercmds still to add, pad samples still to merge (3.3) */
 uint32_t loss_hold;           /* client ticks left of the wide usercmd redundancy (3.3) */
 uint32_t wide_ticks;          /* client ticks that sent the wide redundancy */
 uint32_t rel_next, ev_top;
 uint32_t ev_bits[2];
 int32_t jit[64]; uint32_t jit_n, jit_base_us, jit_base_tick;
 int32_t delay;                /* D, ticks */
 /* usercmds (3.3, 6) */
 uint32_t next_cmd, newest_cmd;
 uint32_t cmds_made;           /* usercmds made (the link check, test/run/net.sh) */
 uint32_t acked_newest;        /* the newest frame U that was this client's own usercmd (not substituted) */
 uint32_t rtt;                 /* round trip in ticks: a frame's tick minus the estimate its newest usercmd was made at (3.3) */
 game_input_t merged;
 int32_t off[3];               /* display offset (6.4) */
 uint32_t own_reset;           /* a frame wrote the own body's table (placed, switched) since the last reconciliation */
 uint32_t replays_skipped;     /* usercmds not replayed: their frame's U equalled the prediction (6.3 step 2) */
 uint32_t tr_tick, tr_frac;    /* render time of the frame being drawn (7.1) */
 int32_t frac;
 /* faults (11.2) */
 int32_t fault_world, fault_predict;
 uint32_t fault_tick; uint8_t fault_on;   /* the usercmd the predict fault hit: replays repeat it */
 uint32_t err_hist[64];
 uint32_t us_sum[4], us_n[4];  /* receive, apply, reconcile, interpolation: sums and counts for the means */
 uint32_t pass_t, pass_max, pass_max_all, pass_slow, passes, t_status, status_seq;  /* main-loop passes (net.md 3.7) */
 b64_qw_client_stats_t st;
 b64_net_list_t list;          /* the server browser's (docs/specs/net-master.md 3) */
 qwc_map_t *m;
 /* a custom map (net-custommaps.md): the server's MAPINFO, the bridge's
  * slot, the overlay mounted from it */
 b64_mapinfo_t mi;
 uint8_t mi_have, custom_wait, overlay_pending, slot_have, mounted;
 uint32_t slot_rom, slot_bytes;
 uint8_t mounted_sha[64];
 b64_overlay_call_t ovl;
#ifdef B64_HOST
 /* B64_QW_SNDLOG: what the sounds started now come from (QWC_SND_*), the
  * tick it belongs to and the event's sequence number */
 uint8_t snd_log, snd_path;
 uint32_t snd_tick, snd_seq;
#endif
} qwc_t;
extern qwc_t *qwc;
enum { QWC_SND_OTHER, QWC_SND_SERVER, QWC_SND_RELIABLE, QWC_SND_PREDICT, QWC_SND_REPLAY, QWC_SND_TICK, QWC_SND_JOIN };
#ifdef B64_HOST
#define QWC_SND_PATH(p,t,s) (qwc->snd_path=(uint8_t)(p),qwc->snd_tick=(t),qwc->snd_seq=(s))
#else
#define QWC_SND_PATH(p,t,s) ((void)0)
#endif
/* qw_client_apply.c */
void qwc_frame(const uint8_t *msg, uint32_t bytes);
void qwc_view(game_view_t *view);
void qwc_present_begin(int32_t frac_q16);
void qwc_present_end(void);
void qwc_view_sprites(spritetype *tsprite, int32_t count);
void qwc_decay(void);
/* qw_client.c */
void qwc_set_state(int32_t state);
void qwc_drop(const char *why);
void qwc_send(const void *msg, uint32_t bytes);
#endif
