/* SPDX-License-Identifier: MIT */
/* The QW server's private header (docs/design/net-qw.md 1, 3, 4, 5, 8,
 * 11.1; host build only, never linked into the cart's units). Files:
 * qws_main.c (sessions, join, usercmds, the tick, map change, cmdlog and
 * replay), qws_frame.c (world tracking, visibility, per-client field
 * tracking, frame building), qws_event.c (the capture of the engine's
 * services, transient and reliable events), qws_vclient.c (in-process test
 * clients that decode frames into their own copy of the tables).
 *
 * The transport is plat/host/server.c's (the UDP link of docs/design/
 * net.md 4.2): it hands every message of link client k to qws_link_message
 * and sends through the hook qws_link_send. Link client k plays slot k.
 *
 * Memory: allocated once in b64_qw_server_start, sized by the slots and
 * the world maxima (QWS_*_MAX); nothing after. */
#ifndef B64_NET_QWS_H
#define B64_NET_QWS_H
#include <stdint.h>
#include <stdio.h>
#include "engine/net/qw.h"
#include "engine/net/custom.h"
#include "b64/route.h"

#define QWS_SECT_MAX 4096
#define QWS_WALL_MAX 16384
#define QWS_SPR_MAX BUILD_MAXINDEX
#define QWS_SX 16                 /* sector extra bytes at most (game.h) */
#define QWS_WX 4
#define QWS_PX 8
#define QWS_REC_WORDS 128         /* a record of at most 512 bytes */
#define QWS_EV_RING 256
#define QWS_REL_RING 512
#define QWS_OWNERS 256
#define QWS_MOVES 256
#define QWS_LINKS 16              /* far ends of links the region follows */
enum { QWS_REC_GLOBAL, QWS_REC_MOVE, QWS_REC_HUD, QWS_RECS };
/* Client states: FREE (no link), INFO (SERVERINFO until JOIN), JOINING
 * (JOIN_DATA until READY), PLAYING. */
enum { QWS_FREE, QWS_INFO, QWS_JOINING, QWS_PLAYING };
/* Server modes: RUN, MAPWAIT (MAPCHANGE going out, then the load),
 * MATCHWAIT (the 10 s after MATCH_END). */
enum { QWS_RUN, QWS_MAPWAIT, QWS_MATCHWAIT };

/* Per client, per networked field: the value the last carrying frame
 * carried and that frame (net-qw.md 4.1). */
typedef struct {
 int32_t *sv; uint16_t *sf;   /* sectors [QWS_SECT_MAX * QW_S_COUNT] */
 uint8_t *sxv; uint16_t *sxf; /* sector extras [QWS_SECT_MAX * QWS_SX] */
 int32_t *wv; uint16_t *wf;
 uint8_t *wxv; uint16_t *wxf;
 int32_t *pv; uint16_t *pf;   /* sprites [QWS_SPR_MAX * QW_P_COUNT] */
 uint8_t *pxv; uint16_t *pxf;
 uint32_t *pkey;              /* the key the last frame carrying sectnum carried */
 uint8_t *pres; uint16_t *presf; /* model present (placed) or absent (removed), and its frame */
 uint8_t *schk, *wchk, *pchk;    /* items to look at: changed or not known clean */
 uint16_t *sdef, *wdef, *pdef;   /* ticks an item has been deferred */
 uint32_t *srun, *wrun, *prun;   /* statistics: class << 24 | ticks deferred in a row in that class */
 uint32_t rv[QWS_RECS][QWS_REC_WORDS]; uint16_t rf[QWS_RECS][QWS_REC_WORDS];
 uint16_t rdef[QWS_RECS];
 uint8_t applied[8192];       /* frames known applied, bit per frame number */
} qws_track_t;

typedef struct { qw_event_t e; uint32_t tick; uint16_t fr; uint8_t sent, pad; int32_t loud; } qws_ev_t;
/* tick: the game tick it was made in; sent: written into a frame (it may
 * have been applied, so it is never changed after). */
typedef struct { qw_rel_t r; uint32_t tick; uint8_t sent; } qws_rel_t;

typedef struct {
 int state, loading, link, ever, drop_pending;
 int bot;                          /* a bot plays the slot (qws_bot.c); state stays FREE */
 uint32_t last_msg, last_cmd;      /* service steps */
 char name[16];
 int32_t reach, rate;              /* R_v; rate 0: 1 a tick, 1: 2 a tick, 2: 15 Hz */
 /* join (8.1) */
 uint32_t join_id, join_tick, join_t0, payload_bytes, frags, frags_acked, frag_next, join_resent, join_sent;
 uint8_t *image, *payload, *frag_acked; uint32_t *frag_at;
 /* usercmds (3.3, 3.4) */
 game_input_t q[32]; uint32_t qtick[32], qangle[32]; uint8_t qhas[32];
 uint32_t subst_tick[32];          /* ticks substituted, for late arrivals */
 game_input_t last; int have_last; uint32_t subst_run;
 uint32_t newest_cmd; int any_cmd;
 uint32_t used_tick; int used_subst;
 /* frames (4.1) */
 uint16_t frame, init_frame, ack_newest; uint32_t frame_tick[256];
 uint32_t frame_rel_hi[256];       /* the newest reliable seq a frame carried in an unbroken run */
 int16_t frame_body[256];          /* the body a frame's move record named; -2: no move record */
 uint16_t move_acked_frame; int move_acked_any; int32_t body_acked; /* the newest applied move record's frame and body */
 uint32_t since_hash, hash_next; int hash_due; uint32_t refresh_step; int refreshed;
 uint32_t rtt_ticks;
 /* reliable up */
 uint32_t rup_seq; int rup_any;
 /* reliable down (4.6) */
 qws_rel_t *rel; uint32_t rel_seq, rel_head, rel_count, rel_bytes, rel_acked;
 /* transient */
 qws_ev_t ev[QWS_EV_RING]; uint32_t ev_seq, ev_head, ev_count;
 struct { uint32_t owner, tick; } owners[QWS_OWNERS]; uint32_t owner_next;
 qws_track_t t;
 /* statistics */
 b64_qw_server_stats_t st;
 uint32_t *hist; uint64_t bytes_sum, us_sum[3]; uint32_t join_us, join_bytes, join_frags, essential_over, essential_cut, backlog_prev;
} qws_client_t;

typedef struct {
 b64_qw_server_cfg_t cfg;
 game_net_layout_t layout;
 qw_ctx_t ctx; qw_boxes_t boxes; void *box_store;
 uint32_t excl;                     /* qw_excl_fields of the layout */
 char map[16], first_map[16];
 uint32_t map_crc;                  /* the loaded map file's CRC-32 (game_map_t.crc) */
 game_match_t match;
 int mode; uint32_t wait_until; game_stop_t stop;
 uint32_t tick, gtick, step;        /* map tick T, game ticks in all, service steps */
 uint32_t content, b0_crc, image_bytes;
 int replay;
 /* the world after the last tick */
 uint8_t *present;                  /* bit per slot */
 uint32_t *keys, key_next, key_base;
 uint8_t *sec_x, *wall_x, *spr_x;   /* the game's extras now */
 sectortype *prev_sec; walltype *prev_wall; spritetype *prev_spr; uint32_t *prev_keys;
 uint8_t *prev_sec_x, *prev_wall_x, *prev_spr_x;
 int32_t (*sbox)[4];                /* sectors' current x0, y0, x1, y1 */
 uint8_t *b0;                       /* the B0 image */
 uint8_t *scratch_image, *work;     /* join image building, codec work */
 /* the engine state of the join (8.1) */
 qw_engine_t engine;
 /* SNDMOVE of this tick, last per owner */
 struct { uint32_t owner; int32_t x, y, z; } moves[QWS_MOVES]; uint32_t move_count;
 qws_client_t *c[GAME_NET_PLAYERS_MAX];
 int32_t slots;
 FILE *cmdlog;
 uint32_t exit_at; char exit_map[16];
 uint64_t tick_us_sum; uint32_t tick_us_max, tick_us_n;
 uint8_t alive_was[GAME_NET_PLAYERS_MAX];   /* the last logged game_net_player_alive + 1 (0: none yet) */
 int game_hash;                     /* log game_state_hash per tick (cmdlog) */
 uint32_t seed, join_ids, refreshes;
 char next_map[16]; int32_t next_reason;
 /* tests (--selftest): the records and bodies of the last 64 map ticks,
  * which an applied record must equal whole (blood-net.md 8); test_break:
  * negative controls, bit 0 the old record rule, bit 1 no body rule */
 uint32_t map_gen, test_break; int32_t vcount;
 struct qws_tickrec { uint32_t gen, tick; int32_t body[GAME_NET_PLAYERS_MAX]; uint8_t rec[QWS_RECS][GAME_NET_PLAYERS_MAX][512]; } *ring;
} qws_t;
extern qws_t qws;

/* The game's calls, weak: a host build without a game links. */
extern void game_init(void) __attribute__((weak));
extern void game_new_match(const game_match_t *match) __attribute__((weak));
extern void game_map_start(const game_map_t *map) __attribute__((weak));
extern void game_tick(const game_input_t *input, int32_t count) __attribute__((weak));
extern uint64_t game_state_hash(void) __attribute__((weak));
extern void game_stop_info(game_stop_t *out) __attribute__((weak));
extern void game_net_layout(game_net_layout_t *out) __attribute__((weak));
extern uint32_t game_net_move_record(int32_t player, uint8_t *out) __attribute__((weak));
extern uint32_t game_net_hud_record(int32_t player, uint8_t *out) __attribute__((weak));
extern uint32_t game_net_global_record(uint8_t *out) __attribute__((weak));
extern void game_net_sprite_extra(int32_t sprite, uint8_t *out) __attribute__((weak));
extern void game_net_sector_extra(int32_t sector, uint8_t *out) __attribute__((weak));
extern void game_net_wall_extra(int32_t wall, uint8_t *out) __attribute__((weak));
extern int32_t game_net_player_sprite(int32_t player) __attribute__((weak));
extern int32_t game_net_player_angle(int32_t player) __attribute__((weak));
extern int32_t game_net_player_alive(int32_t player) __attribute__((weak));
extern void game_net_player_slot(int32_t player, int32_t active, const char *name) __attribute__((weak));

/* engine/snd/snd.c: an effect's relVol, -1 for an unknown id. */
int32_t b64_snd_relvol(int32_t sfx);

/* ---- transport (plat/host/server.c) ---- */
extern void (*qws_link_send)(int32_t client, const void *msg, uint32_t bytes);
/* A link client arrived or resumed (a new session either way: 8.3, the
 * client model is reset and the join starts over). */
void qws_link_join(int32_t client);
void qws_link_message(int32_t client, const uint8_t *msg, uint32_t bytes);
/* The link is gone (BYE datagram or link silence). */
void qws_link_leave(int32_t client);
/* One service step (30 Hz): virtual clients, timeouts, joins; `run`: the
 * game clock runs, so a game tick and frames. */
void qws_step(int run);
int32_t qws_playing(void);
/* DROP shutdown to every client, the end lines. */
void qws_end(void);
/* --replay: 0 every hash equal. */
int qws_replay(const char *path, uint32_t seed);
/* Where the cfg's game comes from: a route's match block (or defaults). */
void qws_match_of_route(const b64_route_t *route, int32_t slots, b64_qw_server_cfg_t *cfg);
void qws_send(qws_client_t *c, const void *msg, uint32_t bytes);
/* A custom map (engine/net/qws_custom.c, docs/specs/net-custommaps.md):
 * set once before the first client; MAPINFO beside SERVERINFO; MAPREQ and
 * MAPACK of a joining client; its chunks once a step; a slot's reset. */
void qws_custom_set(const b64_mapinfo_t *mi, const uint8_t *map, const uint8_t *art);
void qws_custom_info(qws_client_t *c);
void qws_custom_message(qws_client_t *c, int32_t client, const uint8_t *msg, uint32_t bytes);
void qws_custom_send(qws_client_t *c, int32_t client);
void qws_custom_reset(int32_t client);
int qws_applied(const qws_client_t *c, uint16_t frame);
uint32_t qws_drop(qws_client_t *c, uint32_t reason, const char *text, const char *log_reason);
/* game_net_player_slot with the capture on, logged for the replay. */
void qws_player_slot(int32_t k, int32_t active, const char *name);

/* ---- qws_frame.c ---- */
void qws_world_alloc(void);
void qws_track_alloc(qws_client_t *c);
/* After the map load bound the tables, before game_map_start: boxes, B0. */
void qws_world_bind(void);
/* After every game tick (and after the map start): keys, extras, changes. */
void qws_world_after(void);
/* The join image at the current tick into c->image (raw) and payload. */
uint32_t qws_join_build(qws_client_t *c);
/* At READY: the model is the join image, every field clean. */
void qws_model_init(qws_client_t *c);
void qws_model_refresh(qws_client_t *c);
void qws_frame_send(qws_client_t *c, int32_t slot);
void qws_record_now(int32_t slot);   /* the records of this tick into the frame's buffers */

/* ---- qws_event.c ---- */
extern const b64_qw_capture_t qws_capture;
void qws_events_tick(void);          /* SNDMOVE coalesced, stale transients */
void qws_rel_push(qws_client_t *c, uint32_t type, const void *data, uint32_t bytes);
void qws_rel_all(uint32_t type, const void *data, uint32_t bytes, int min_state);
void qws_events_reset(qws_client_t *c);
void qws_name_event(uint8_t out[18], int32_t slot, const char *name);
void qws_snd_log_init(void);         /* B64_QW_SNDLOG */

/* ---- qws_vclient.c ---- */
void qws_vclient_start(int32_t count, uint32_t loss_pct, uint32_t delay, const b64_route_t *route);
void qws_vclient_step(void);
int qws_vclient_owns(int32_t client);
void qws_vclient_deliver(int32_t client, const void *msg, uint32_t bytes);
void qws_vclient_report(void);
int qws_vclient_failed(void);

/* ---- qws_bot.c (docs/specs/blood-bots.md 7) ---- */
/* --bots N, --bot-skill(s), --bot-seed, the graph cache directory (NULL:
 * none); statue: n > 0 makes the n-th bot play no input (fairness test). */
void qws_bot_options(int32_t count, const int32_t *skills, int32_t nskills, uint32_t seed, const char *cache, int32_t statue);
void qws_bot_start(void);
void qws_bot_map(void);
void qws_bot_fill(void);
void qws_bot_leave(int32_t k);
int qws_bot_is(int32_t k);
int32_t qws_bot_newest(void);
int qws_bot_input(int32_t k, game_input_t *in);
void qws_bot_hear(int32_t x, int32_t y, int32_t z, int32_t rel);
void qws_bot_after_tick(void);
void qws_bot_report(void);
int qws_bot_check(void);
#endif
