/* SPDX-License-Identifier: MIT */
/* The online link (docs/design/net.md, architecture D26): unreliable
 * messages between this client and the server, through the bridge on the PC
 * (cart: SummerCart64 USB, plat/n64/net.c; host: a local socket to the same
 * bridge, plat/host/net.c). One message is one UDP datagram's payload at the
 * server; delivery is neither guaranteed nor ordered past the bridge.
 *
 * Residency: the link is code unit `net` (engine/code/units.def), with the
 * layers above it. Code inside the unit calls these functions directly;
 * resident code reaches the unit only through b64_net_pump and code_call
 * ("net", B64_NET_OP_* << 24 | argument). */
#ifndef B64_NET_H
#define B64_NET_H
#include <stdint.h>
/* Largest message (the server's UDP payload, its 12-byte header apart). */
#define B64_NET_MSG_MAX 1200u
/* Largest USB frame, its 8-byte header and 4-byte CRC included: one SC64
 * `U` packet in a 4 KiB half of the 8 KiB buffer, and with the 12-byte
 * `CMD` header one atomic pipe write to ares (PIPE_BUF 4096). */
#define B64_NET_FRAME_MAX 4080u
#define B64_NET_FRAME_HEADER 8u
/* Every frame ends in the CRC-32 (IEEE, b64_crc32) of its header and
 * payload, big endian: checked by the receiver, cart and bridge both ways. */
#define B64_NET_FRAME_CRC 4u
/* Largest frame the client sends: one message and its length word. */
#define B64_NET_UP_MAX (B64_NET_FRAME_HEADER + 2u + B64_NET_MSG_MAX + B64_NET_FRAME_CRC)
/* Bytes b64_net_open takes from its caller: the link's state (at most
 * 128), receive frame, send frame, the messages waiting for the next send
 * frame (each rounded up to 16). */
#define B64_NET_ARENA (128u + B64_NET_FRAME_MAX + 2u * ((B64_NET_UP_MAX + 15u) & ~15u))
/* SC64 USB datatype of a link frame (the deployer owns 0x01-0x05). */
#define B64_NET_USB_TYPE 0x40u
/* The UDP datagrams' protocol version (bridge <-> server). */
#define B64_NET_VERSION 1u
/* The USB link frames' version (header byte 0): 2 since the CRC. */
#define B64_NET_FRAME_VERSION 2u
/* Frame kinds (header byte 1). */
enum { B64_NET_FRAME_HELLO = 1, B64_NET_FRAME_DATA = 2 };
/* Message kinds (message byte 0). docs/design/net-qw.md section 2 owns
 * 0x01-0x6f and 0x80-0xef; 0x00, 0x70-0x7f and 0xf0-0xff are the link's
 * and its tests'. PAD and STATE are the milestone-1 test messages, in
 * place of net-qw.md's usercmd and snapshot. */
enum {
 B64_NET_MSG_PAD = 0x70,    /* client tick BE32, buttons BE16, stick x, stick y */
 /* Server browser (docs/specs/net-master.md 3): the client asks its bridge,
  * the bridge does the master, LAN and status work. */
 B64_NET_MSG_LIST_REQ = 0x71, /* client -> bridge: none; the bridge answers LIST_ENTRY x n, LIST_END */
 B64_NET_MSG_CONNECT = 0x72,  /* client -> bridge: entry index u8, IPv4 BE32, port BE16; the bridge joins there */
 /* 0x73: reserved (custom maps, client -> bridge). */
 B64_NET_MSG_LINK = 0xf0,   /* bridge -> client: state u8 (B64_NET_LINK_*), client id BE16, token BE32 */
 B64_NET_MSG_STATE = 0xf1,  /* server tick BE32, newest client tick BE32, ack bits BE32,
                             * state hash BE64, flags u8 (1: input substituted) */
 B64_NET_MSG_LIST_ENTRY = 0xf2, /* bridge -> client: one server-list entry (B64_NET_LIST_ENTRY_FIXED) */
 B64_NET_MSG_LIST_END = 0xf3,   /* bridge -> client: entries u8 */
 B64_NET_MSG_MAPREADY = 0xf4,   /* bridge -> client: custom maps (docs/specs/net-custommaps.md) */
 B64_NET_MSG_MAPREFUSE = 0xf5   /* bridge -> client: custom maps, refusal text */
};
enum { B64_NET_LINK_NONE = 0, B64_NET_LINK_CONNECTING = 1, B64_NET_LINK_JOINED = 2 };
/* UDP datagram types (header byte 1; docs/design/net.md 4.2). 1-4 are the
 * session's; STATUS asks a server for its status from any address (also as
 * a LAN broadcast): client id 0xFFFF, seq = the asker's nonce, no payload.
 * STATUS_REPLY echoes the nonce in seq; its payload is B64_NET_STATUS_*. */
enum { B64_NET_UDP_STATUS = 5, B64_NET_UDP_STATUS_REPLY = 6 };
/* STATUS_REPLY payload, big endian: protocol BE16 (B64_QW_PROTOCOL), game
 * port BE16, players u8, bots u8, slots u8, flags u8, mode u8
 * (game_match_t.mode), name length u8 (<= 32), map length u8 (<= 15), then
 * the name and map bytes (ASCII, no terminators), then the server id BE64:
 * a random number a server draws when it starts (never 0), the same in its
 * heartbeats, so a browser that reaches one server at two addresses
 * (localhost and the LAN, the LAN and the master's public one) lists it
 * once. The id is sent only to a query of B64_NET_STATUS_QUERY_BYTES; a
 * query of B64_NET_STATUS_QUERY_MIN (browsers before 2026-12-05) gets the
 * reply without it, and a reply without it reads as id 0 (none). */
#define B64_NET_STATUS_FIXED 11u
#define B64_NET_STATUS_NAME_MAX 32u
#define B64_NET_STATUS_MAP_MAX 15u
#define B64_NET_STATUS_ID_BYTES 8u
#define B64_NET_STATUS_CUSTOM 0x01u   /* flags: the map is a custom map */
#define B64_NET_STATUS_PC_ONLY 0x02u  /* flags: the custom map does not fit the N64 */
/* LIST_ENTRY message (after its kind byte): index u8, state u8
 * (B64_NET_LIST_*), ping ms BE16, IPv4 BE32, port BE16, players u8, bots
 * u8, slots u8, flags u8 (B64_NET_STATUS_*), name length u8, map length
 * u8, name, map. At most B64_NET_LIST_MAX entries. */
#define B64_NET_LIST_MAX 32u
#define B64_NET_LIST_ENTRY_FIXED 16u   /* bytes after the kind byte, before the name */
enum { B64_NET_LIST_OK = 0, B64_NET_LIST_UNREACHABLE = 1, B64_NET_LIST_PROTOCOL = 2 };
/* One server of the list (64 bytes: the list's 32 entries are 2 KiB). */
typedef struct {
 uint32_t ip;              /* IPv4, host order */
 uint16_t port, ping_ms;
 uint8_t state, players, bots, slots, flags;   /* B64_NET_LIST_*, counts, B64_NET_STATUS_* */
 char name[B64_NET_STATUS_NAME_MAX + 1u];
 char map[B64_NET_STATUS_MAP_MAX + 1u];
 uint8_t pad[2];
} b64_net_server_t;
typedef struct {
 uint8_t count, done;      /* entries received; LIST_END came */
 uint8_t pad[2];
 b64_net_server_t e[B64_NET_LIST_MAX];
} b64_net_list_t;
/* The server's default game port, and the ports a LAN browse asks
 * (B64_NET_LAN_PORTS of them from the default: a host's servers). */
#define B64_NET_PORT 27464u
#define B64_NET_LAN_PORTS 4u
/* A STATUS query datagram is padded to this many bytes, header included:
 * never shorter than the reply (no amplification by a forged source). */
#define B64_NET_STATUS_QUERY_MIN (12u + B64_NET_STATUS_FIXED + B64_NET_STATUS_NAME_MAX + B64_NET_STATUS_MAP_MAX)
#define B64_NET_STATUS_QUERY_BYTES (B64_NET_STATUS_QUERY_MIN + B64_NET_STATUS_ID_BYTES)
typedef struct {
 uint32_t frames_out, frames_in, msgs_out, msgs_in, dropped_out, dropped_in, dup_in, bad_in;
 uint32_t crc_bad_in, crc_fixed_in;   /* received frames failing the CRC (or shape) check; of those, whole on a second copy */
 uint32_t cmds, cmd_errors, cmd_waits, cmd_us_min, cmd_us_max, cmd_us_sum; /* transport commands */
 uint32_t step_us_max, step_us_sum, steps, skipped_pi;                     /* transport step cost */
 uint32_t read_us_max;   /* cart: `m` issued to the SC64 reporting the read done (`u` DATA0 bit 31 clear) */
} b64_net_stats_t;
/* Operations of code_call("net", op << 24 | argument). */
enum { B64_NET_OP_PUMP = 0 };
/* Resident: one transport step if the link is open (the main loop, beside
 * b64_io_pump: it never waits on a command and leaves the PI idle). */
void b64_net_pump(void);
/* Unit `net`. Open the link on `bytes` >= B64_NET_ARENA of the caller's
 * memory (kept until the link closes): 0 the transport is present (the
 * SC64 answered, or the host socket connected), -1 none. */
int b64_net_open(void *arena, uint32_t bytes);
/* Once per tick: arm the transport's one status poll of the tick. */
void b64_net_tick(void);
/* Queue one message for the next frame: 0 queued, -1 not open, too large
 * or no room (the caller retries next tick). */
int b64_net_send(const void *msg, uint32_t bytes);
/* The next received message: its length (copied, at most `capacity`), or 0. */
uint32_t b64_net_recv(void *out, uint32_t capacity);
const b64_net_stats_t *b64_net_stats(void);
void b64_net_report(void);

/* ======== The QuakeWorld-model layer (docs/design/net-qw.md, D26) ========
 * engine/net/qw_*.c. The wire, the world image and the hash
 * (engine/net/qw.h) are shared; the client is code unit `net` on the cart;
 * the server is host-only (never linked on the cart). */
#include "b64/build.h"
#include "b64/game.h"
/* Message kinds (net-qw.md 2). */
enum {
 B64_QW_CMD = 0x01, B64_QW_JOIN = 0x02, B64_QW_LOADING = 0x03, B64_QW_READY = 0x04, B64_QW_BYE = 0x05,
 B64_QW_JOIN_ACK = 0x06,
 B64_QW_MAPREQ = 0x07, B64_QW_MAPACK = 0x08,   /* custom maps (docs/specs/net-custommaps.md); 0x09 reserved */
 B64_QW_FRAME = 0x81, B64_QW_SERVERINFO = 0x82, B64_QW_JOIN_DATA = 0x83, B64_QW_DROP = 0x84,
 B64_QW_MAPCHUNK = 0x85,                         /* custom maps */
 B64_QW_MAPINFO = 0x86                           /* custom maps, with SERVERINFO until JOIN */
};
#define B64_QW_PROTOCOL 2           /* 2: CMD count u(4) + 1 (adaptive redundancy, 3.3) */
#define B64_QW_CMDS_PER_MSG 12      /* usercmds in a CMD while the client sees loss (3.3) */
#define B64_QW_CMDS_NORMAL 4        /* usercmds in a CMD otherwise (3.3) */
#define B64_QW_LOSS_HOLD 300        /* client ticks the wide redundancy holds after the last loss seen (3.3) */
#define B64_QW_CMD_AHEAD_MAX 16     /* the server keeps usercmds this many ticks ahead */
#define B64_QW_CMD_RING 32          /* client usercmd and prediction ring (6.3) */
#define B64_QW_ACK_BITS 32          /* applied-frame bits behind the frame ack (4.1) */
#define B64_QW_EVENT_MAX_AGE 4      /* ticks a transient event is resent (4.6) */
#define B64_QW_RELIABLE_MAX 4096    /* unacked reliable bytes before DROP (4.6) */
#define B64_QW_JOIN_FRAG 1180       /* payload bytes per JOIN_DATA (8.1) */
#define B64_QW_HASH_EVERY 30        /* frames between world hashes (4.7) */
#define B64_QW_REACH_N64 22000
#define B64_QW_REACH_PC 44000
/* DROP reasons (8.3). */
enum { B64_QW_DROP_FULL = 1, B64_QW_DROP_DATA, B64_QW_DROP_TIMEOUT, B64_QW_DROP_RELIABLE, B64_QW_DROP_PROTOCOL,
       B64_QW_DROP_SHUTDOWN };
/* 1 while this process plays online (server or client): eng_msg_to takes
 * players 0..GAME_NET_PLAYERS_MAX-1 then (split screen keeps 4). */
extern uint8_t b64_qw_online;

/* What the client knows when it starts a join; the rest comes in SERVERINFO. */
typedef struct {
 int32_t rate;            /* frames per server tick: 1 (30 Hz), 2 (two a tick, PC), -2 (15 Hz) */
 int32_t reach;           /* R_v (net-qw.md 5): B64_QW_REACH_N64 or B64_QW_REACH_PC */
 char name[16];           /* player name (reliable-up) */
} b64_qw_join_t;
/* BROWSING: the server list was asked for (b64_qw_client_list_request) and
 * no server chosen yet; the client ignores everything but the list. */
enum { B64_QW_IDLE, B64_QW_LOADING_MAP, B64_QW_JOINING, B64_QW_PLAYING, B64_QW_INTERRUPTED, B64_QW_DROPPED,
       B64_QW_BROWSING };

/* ---- client (N64, PC, host test client) ----
 * Resident entry points (engine/net/qw_stub.c) that reach unit `net` on the
 * cart; direct calls on the host and the PC. */
/* Opens the link if needed and begins a join: SERVERINFO -> map load (row
 * reset, net part, thin map start) -> JOIN -> JOIN_DATA -> install ->
 * READY (8.1). Returns at once; the join advances in b64_qw_client_receive.
 * 0 started, -1 no link. */
int b64_qw_client_start(const b64_qw_join_t *join);
/* Once per loop after b64_net_pump: read every datagram, apply frames
 * newer than the newest applied (9.3), advance a join. Never inside a draw
 * or a game call. */
void b64_qw_client_receive(void);
/* Once per client tick while PLAYING: stamp, predict (game_net_predict,
 * first 1), ring, send CMD; then game_net_client_tick. While joining or
 * interrupted: keeps the session alive (LOADING / JOIN_ACK / CMD). */
void b64_qw_client_cmd(const game_input_t *in);
/* The local player (the server's slot), -1 before SERVERINFO. */
int32_t b64_qw_client_player(void);
/* After game_view for the local player: add the display offset (6.4). */
void b64_qw_client_view(game_view_t *view);
/* Around the frame's drawing: interpolated sector heights and wall points
 * in, exact values back (7.2). frac_q16: the PC's fraction of a tick past
 * the client tick (0 on the N64). */
void b64_qw_present_begin(int32_t frac_q16);
void b64_qw_present_end(void);
/* The renderer's copies before game_view_sprites: interpolated positions
 * and angles (7.2); the local body gets the prediction plus the offset. */
void b64_qw_view_sprites(spritetype *tsprite, int32_t count);
int b64_qw_client_state(void);
const char *b64_qw_client_drop_reason(void);
void b64_qw_client_stop(void); /* BYE x3, back to idle */
/* The server browser (docs/specs/net-master.md 3), after
 * b64_qw_client_start: list_request asks the bridge for the server list
 * (LIST_REQ; the bridge leaves any server) and puts the client in
 * BROWSING; the list (unit memory, NULL before the first request) fills
 * from LIST_ENTRY until LIST_END. connect sends CONNECT for entry `index`:
 * the bridge joins that server, the client waits for SERVERINFO (IDLE) and
 * the join proceeds as from b64_qw_client_start. */
void b64_qw_client_list_request(void);
const b64_net_list_t *b64_qw_client_list(void);
void b64_qw_client_connect(uint32_t index);
typedef struct {
 uint32_t frames_applied, frames_late, frames_lost;
 uint32_t bytes_down, bytes_up, bytes_down_max;           /* totals and the largest frame */
 uint32_t hash_checks, hash_mismatches, refreshes;
 uint32_t pred_ticks, pred_exact, pred_substituted, pred_snaps, replays;
 uint32_t pred_err_p50, pred_err_p95, pred_err_max;       /* units, xy, at reconciliation */
 uint32_t events, events_stale, reliable_applied, reliable_peak;
 int32_t slack_min, slack_max, render_delay_q16;
 uint32_t join_bytes, join_resent, join_us;
 uint32_t us_receive, us_apply, us_reconcile, us_interp;  /* worst per tick */
 uint32_t row_peak, row_engine, row_game;                  /* game state row in thin mode */
} b64_qw_client_stats_t;
void b64_qw_client_stats(b64_qw_client_stats_t *out);
/* One `qw-client:` log line of the stats (key=value, the names above). */
void b64_qw_client_report(void);

/* ---- server (host build only) ---- */
typedef struct {
 int32_t slots;            /* player slots = match.players, 1..GAME_NET_PLAYERS_MAX */
 game_match_t match;       /* match.players = slots */
 char map[16];             /* first map */
 uint32_t frame_bytes;     /* per-frame budget, <= B64_NET_MSG_MAX */
 int32_t timeout_ticks, timeout_loading_ticks, zombie_ticks; /* 600, 1800, 60 (8.3) */
} b64_qw_server_cfg_t;
void b64_qw_server_start(const b64_qw_server_cfg_t *cfg);
void b64_qw_server_tick(void);
typedef struct {
 uint32_t frames, bytes_down_mean, bytes_down_p95, bytes_down_max, frames_cut;
 uint32_t deferred_max_ticks[7];  /* per priority class of 4.4 */
 uint32_t cmds, cmds_substituted, cmds_late, cmds_dropped;
 uint32_t cmds_recovered;         /* substituted, a copy came later only because its first carriers were lost (3.3) */
 uint32_t events_stale, reliable_peak, hashes;
 uint32_t us_visibility, us_tracking, us_encode;  /* worst per tick */
} b64_qw_server_stats_t;
void b64_qw_server_stats(int32_t client, b64_qw_server_stats_t *out);
void b64_qw_server_cmdlog(const char *path);

/* Server only: the engine's own services report their calls here while it
 * is set (net-qw.md 4.6); NULL everywhere else. The services still run
 * their local model (the voice table answers eng_snd_playing). */
enum { B64_QW_SNDCTL_VOLUME, B64_QW_SNDCTL_STOP, B64_QW_SNDCTL_END_LOOP, B64_QW_SNDCTL_STOP_ALL };
typedef struct {
 void (*snd_play)(int32_t sfx, uint32_t owner, int32_t x, int32_t y, int32_t z, int32_t vol, int32_t pitch, uint32_t flags);
 void (*snd_move)(uint32_t owner, int32_t x, int32_t y, int32_t z);
 void (*snd_ctl)(int32_t op, uint32_t owner, int32_t value);
 void (*snd_ambient)(int32_t sfx, int32_t x, int32_t y, int32_t z, int32_t near, int32_t far, int32_t vol);
 void (*snd_ambient_clear)(void);
 void (*snd_music)(int32_t track, int32_t loop);
 void (*music)(int32_t episode, int32_t level);   /* eng_music_play; eng_music_stop: (-1, -1) */
 void (*msg)(int32_t player, const char *text, int32_t pal, int32_t priority);
} b64_qw_capture_t;
extern const b64_qw_capture_t *b64_qw_capture;
/* eng_net_origin's current origin (engine/core/eng.c): player -1 none. */
extern int32_t b64_qw_origin_player;
extern uint32_t b64_qw_origin_flags;
#endif
