/* SPDX-License-Identifier: MIT */
/* The QuakeWorld-model layer's shared part (docs/design/net-qw.md): bit
 * streams, the networked fields of the world tables, the coding of every
 * message, the sector reference boxes, the join image and the world hash.
 * Client (unit `net` on the cart) and server (host) use exactly this code,
 * so what one writes the other reads. engine/net/qw_bits.c,
 * engine/net/qw_wire.c, engine/net/qw_world.c.
 *
 * Decisions this layer fixes beyond net-qw.md (documented in its section
 * 14, "As built"):
 * - picnum and overpicnum are escape-coded (w 15, F 16), not u(15), so a
 *   negative tile number survives.
 * - The client's own player sprite: frames write it into the client's
 *   shadow of the server's sprite (qw_client), not into the table, which
 *   holds the prediction; the world hash uses the shadow.
 * - The world hash covers geometry fields of every sector and wall
 *   (display and tag fields never: the client does not know the server's
 *   visible set) and every networked field (natural width, little endian)
 *   of every present reserved slot with its slot index and entry key. The
 *   server sends it only on a frame that carried every dirty field, so the
 *   client's tables then equal the server's world in those fields.
 * - FRAME carries the move and HUD records of the client's own player.
 * - CMD has a flags field: bit 0 frame ack valid, bit 1 refresh request,
 *   bits 2..3 the rate (0: 1 a tick, 1: 2 a tick, 2: 15 Hz). */
#ifndef B64_NET_QW_H
#define B64_NET_QW_H
#include <stdint.h>
#include "b64/net.h"
#include "b64/build.h"
#include "b64/game.h"

/* ---------------- bit streams (net-qw.md 2) ---------------- */
/* LSB first. A writer past its capacity sets `over` and writes nothing
 * more; a reader past its end sets `bad` and reads zeros. */
typedef struct { uint8_t *p; uint32_t cap, at; int over; } qw_bw_t;     /* cap, at: bits */
typedef struct { const uint8_t *p; uint32_t end, at; int bad; } qw_br_t; /* end, at: bits */
void qw_bw_init(qw_bw_t *w, uint8_t *buf, uint32_t bytes);
void qw_br_init(qw_br_t *r, const uint8_t *buf, uint32_t bytes);
uint32_t qw_bw_bytes(const qw_bw_t *w);           /* bytes used, rounded up */
void qw_put(qw_bw_t *w, uint32_t v, unsigned n);  /* u(n), n 0..32 */
void qw_puts(qw_bw_t *w, int32_t v, unsigned n);  /* s(n) */
void qw_putv(qw_bw_t *w, uint32_t v);             /* v: 4-bit groups + continue bit */
void qw_putzv(qw_bw_t *w, int32_t v);             /* zigzag, then v */
/* Escape coding: (v - base) in 0..2^w-1 as bit 0 + u(w), else bit 1 + s(f). */
void qw_putesc(qw_bw_t *w, int32_t v, int32_t base, unsigned width, unsigned f);
uint32_t qw_get(qw_br_t *r, unsigned n);
int32_t qw_gets(qw_br_t *r, unsigned n);
uint32_t qw_getv(qw_br_t *r);
int32_t qw_getzv(qw_br_t *r);
int32_t qw_getesc(qw_br_t *r, int32_t base, unsigned width, unsigned f);
/* Bits qw_putv / qw_putzv would write. */
unsigned qw_bits_v(uint32_t v);
unsigned qw_bits_zv(int32_t v);
/* Little-endian fixed fields of message headers. */
static inline void qw_le16(uint8_t *p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static inline void qw_le32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
static inline uint32_t qw_rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1]<<8; }
static inline uint32_t qw_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24; }

/* ---------------- networked fields (net-qw.md 4.2.1, 4.3) ----------------
 * Field ids are wire order; the groups are the 4.3 groups. A field mask
 * has bit f for field f. Extras are a separate byte mask. */
enum {
 /* geometry */
 QW_S_CEILINGZ, QW_S_FLOORZ, QW_S_CEILINGSTAT, QW_S_FLOORSTAT, QW_S_CEILINGHEINUM, QW_S_FLOORHEINUM,
 /* floor display */
 QW_S_FLOORPICNUM, QW_S_FLOORSHADE, QW_S_FLOORPAL, QW_S_FLOORXPAN, QW_S_FLOORYPAN,
 /* ceiling display */
 QW_S_CEILINGPICNUM, QW_S_CEILINGSHADE, QW_S_CEILINGPAL, QW_S_CEILINGXPAN, QW_S_CEILINGYPAN,
 /* other display */
 QW_S_VISIBILITY, QW_S_FOGPAL,
 /* tags */
 QW_S_LOTAG, QW_S_HITAG, QW_S_EXTRA,
 QW_S_COUNT
};
enum { QW_SG_GEOM, QW_SG_FLOOR, QW_SG_CEILING, QW_SG_OTHER, QW_SG_TAGS, QW_SG_EXTRAS, QW_SG_COUNT };
enum {
 QW_W_X, QW_W_Y,                                                   /* points */
 QW_W_CSTAT,                                                       /* cstat */
 QW_W_PICNUM, QW_W_OVERPICNUM, QW_W_SHADE, QW_W_PAL, QW_W_XREPEAT, QW_W_YREPEAT, QW_W_XPAN, QW_W_YPAN, /* display */
 QW_W_LOTAG, QW_W_HITAG, QW_W_EXTRA,                               /* tags */
 QW_W_COUNT
};
enum { QW_WG_POINTS, QW_WG_CSTAT, QW_WG_DISPLAY, QW_WG_TAGS, QW_WG_EXTRAS, QW_WG_COUNT };
enum {
 QW_P_X, QW_P_Y, QW_P_Z,                                           /* position */
 QW_P_ANG,                                                         /* angle */
 QW_P_SECTNUM, QW_P_STATNUM,                                       /* sector and status (key) */
 QW_P_PICNUM, QW_P_CSTAT, QW_P_SHADE, QW_P_PAL, QW_P_BLEND,        /* picture */
 QW_P_CLIPDIST, QW_P_XREPEAT, QW_P_YREPEAT, QW_P_XOFFSET, QW_P_YOFFSET, /* shape */
 QW_P_OWNER, QW_P_XVEL, QW_P_YVEL, QW_P_ZVEL, QW_P_LOTAG, QW_P_HITAG, QW_P_EXTRA, /* game fields */
 QW_P_COUNT
};
enum { QW_PG_POS, QW_PG_ANG, QW_PG_SECT, QW_PG_PIC, QW_PG_SHAPE, QW_PG_GAME, QW_PG_EXTRAS, QW_PG_COUNT };
/* Masks of the classes. Geometry goes to every client; display and tags
 * only in the visible set (tags only when the layout's `tags`). */
#define QW_S_GEOM_MASK   0x3fu
#define QW_S_DISPLAY_MASK (0x3ffu << 6 | 3u << 16)
#define QW_S_TAG_MASK    (7u << 18)
#define QW_W_GEOM_MASK   7u        /* points and cstat */
#define QW_W_DISPLAY_MASK (0xffu << 3)
#define QW_W_TAG_MASK    (7u << 11)
#define QW_S_ALL ((1u << QW_S_COUNT) - 1u)
#define QW_W_ALL ((1u << QW_W_COUNT) - 1u)
#define QW_P_ALL ((1u << QW_P_COUNT) - 1u)
/* The layout's excl_sprite (bit n = the n-th spritetype member in
 * declaration order, b64/game.h) as a QW_P_ mask. Every user of a sprite
 * field mask removes these: never sent, never hashed. */
uint32_t qw_excl_fields(uint32_t excl_sprite);
int32_t qw_sector_field(const sectortype *s, unsigned f);
void qw_sector_set(sectortype *s, unsigned f, int32_t v);
int32_t qw_wall_field(const walltype *w, unsigned f);
void qw_wall_set(walltype *w, unsigned f, int32_t v);
int32_t qw_sprite_field(const spritetype *s, unsigned f);
void qw_sprite_set(spritetype *s, unsigned f, int32_t v);
/* Natural width in bytes of each field (the hash and the join image). */
extern const uint8_t qw_sector_width[QW_S_COUNT], qw_wall_width[QW_W_COUNT], qw_sprite_width[QW_P_COUNT];

/* ---------------- sector reference boxes (net-qw.md 4.3) ----------------
 * From the bound tables at map load (B0), before any game code, on both
 * sides: the box of each sector's wall points and its floor and ceiling,
 * widened by 1,024 in x and y and 16,384 in z; the coded width is the
 * bits of the box's extent. A wall's sector is found by a binary search
 * of the sectors' wallptr (Build stores walls sector by sector; a map
 * that does not falls back to a scan). */
typedef struct { int32_t x0, y0, z0; uint8_t wx, wy, wz, pad; } qw_box_t;  /* 16 B */
typedef struct {
 qw_box_t *box;          /* [numsectors] */
 int32_t sectors, walls, sorted;
} qw_boxes_t;
/* Bytes of storage for a map of these counts (16-byte multiple). */
uint32_t qw_boxes_bytes(int32_t sectors);
void qw_boxes_build(qw_boxes_t *b, void *storage);
/* The box of `sect`; out of range: a box that escapes every value. */
const qw_box_t *qw_box(const qw_boxes_t *b, int32_t sect);
int32_t qw_wall_sector(const qw_boxes_t *b, int32_t wall);

/* ---------------- items (net-qw.md 4.3) ----------------
 * One decoded item. `fields` names the carried fields, `v` their values by
 * field id, `xmask` the carried extra bytes, `x` their values. Sprite
 * items: op QW_OP_UPDATE or QW_OP_PLACE (a place carries every field but
 * the layout's excluded ones, and every extra byte); `key` when
 * QW_P_SECTNUM is carried or op is PLACE. */
enum { QW_OP_UPDATE = 0, QW_OP_PLACE = 1 };
#define QW_EXTRA_MAX 16
typedef struct {
 int32_t index;
 uint32_t op, fields, xmask, key;
 int32_t v[24];                 /* >= QW_P_COUNT, QW_S_COUNT, QW_W_COUNT */
 uint8_t x[QW_EXTRA_MAX];
} qw_item_t;
/* What both sides agree on for coding a frame: the boxes, the layout,
 * and for decoding the client's current sprite sectnums (a sprite item's
 * position is coded against the box of its sectnum after the item: the
 * carried one, else the receiver's). */
typedef struct {
 const qw_boxes_t *boxes;
 const game_net_layout_t *layout;
} qw_ctx_t;

/* ---------------- messages (net-qw.md 2, 3.2, 4.3, 8.1) ---------------- */
/* FRAME header: kind, frame u16 LE, server tick u32 LE (7 bytes), then the
 * bit stream: zv(tick - cmd tick), substituted u(1), slack s(6),
 * reliable-up ack u(8), flags u(4), key base v, then the sections, each a
 * present bit and its items: sectors, walls, removes, sprites, records,
 * events, reliable; then the hash u(32) when flagged. */
enum { QW_FF_HASH = 1, QW_FF_GLOBAL = 2, QW_FF_MOVE = 4, QW_FF_HUD = 8 };
enum { QW_SEC_SECTORS, QW_SEC_WALLS, QW_SEC_REMOVES, QW_SEC_SPRITES, QW_SEC_RECORDS, QW_SEC_EVENTS,
       QW_SEC_RELIABLE, QW_SEC_COUNT };
typedef struct {
 uint32_t frame, tick, cmd_tick, substituted;
 int32_t slack;
 uint32_t rel_up_ack, flags, key_base;
 uint32_t hash;
} qw_frame_t;
#define QW_FRAME_FIXED 7u
/* Writer: header, then per section begin / items / end in section order
 * (a section with no items may be skipped: its present bit is 0), then
 * qw_frame_finish. Items of a section in ascending index. The writer
 * tracks the previous index for the gap coding. */
typedef struct {
 qw_bw_t bw;
 uint8_t *buf;
 const qw_ctx_t *ctx;
 int32_t prev, section;
 uint32_t seq_prev, seq_any;
 uint32_t key_base;
} qw_fw_t;
void qw_frame_begin(qw_fw_t *f, uint8_t *buf, uint32_t bytes, const qw_ctx_t *ctx, const qw_frame_t *h);
/* Sections are written in QW_SEC order; each begins with its present bit.
 * qw_section(f, s) closes the open section (an end marker) and opens s. */
void qw_section(qw_fw_t *f, unsigned section);
/* Exact bits an item would take after the previous index `prev`. */
uint32_t qw_sector_bits(const qw_ctx_t *c, int32_t prev, const qw_item_t *it);
uint32_t qw_wall_bits(const qw_ctx_t *c, int32_t prev, const qw_item_t *it);
uint32_t qw_sprite_bits(const qw_ctx_t *c, int32_t prev, const qw_item_t *it, int32_t sectnum, uint32_t key_base);
void qw_put_sector(qw_fw_t *f, const qw_item_t *it);
void qw_put_wall(qw_fw_t *f, const qw_item_t *it);
void qw_put_remove(qw_fw_t *f, int32_t index);
/* `sectnum`: the sprite's sector the receiver will have after the item
 * (the carried one, else the server's current, which is clean then). */
void qw_put_sprite(qw_fw_t *f, const qw_item_t *it, int32_t sectnum);
/* Records section: which records follow is the header's flags; each is
 * a word mask and the masked words (little-endian 32-bit words). */
void qw_put_record(qw_fw_t *f, const uint8_t *bytes, uint32_t nbytes, const uint32_t *wordmask);
/* Events section (transient, 4.6). */
enum { QW_EV_SND = 1, QW_EV_SNDMOVE = 2 };
typedef struct {
 uint32_t seq, type;
 int32_t sfx; uint32_t owner;
 int32_t x, y, z;              /* already quantised: x >> 4, y >> 4, z >> 8 */
 int32_t vol, pitch; uint32_t flags;
} qw_event_t;
void qw_put_event(qw_fw_t *f, const qw_event_t *e);
/* Reliable section: messages in sequence order (4.6). */
enum { QW_REL_MSG = 1, QW_REL_SNDCTL, QW_REL_AMBIENT, QW_REL_AMBIENT_CLEAR, QW_REL_SNDMUSIC, QW_REL_MUSIC,
       QW_REL_NAME, QW_REL_MAPCHANGE, QW_REL_MATCHEND };
#define QW_REL_BYTES_MAX 240u
typedef struct { uint32_t seq, type, bytes; uint8_t data[QW_REL_BYTES_MAX]; } qw_rel_t;
void qw_put_reliable(qw_fw_t *f, const qw_rel_t *r);
/* Close the last section, write h->hash when h->flags has QW_FF_HASH (the
 * same flags as at begin): the message's bytes, 0 when it did not fit. */
uint32_t qw_frame_finish(qw_fw_t *f, const qw_frame_t *h);
uint32_t qw_fw_bits(const qw_fw_t *f);

/* Reader: qw_frame_read checks the kind and reads the header; then
 * qw_next_section gives each present section in order (QW_SEC_COUNT at
 * the end, after which h->hash is valid); within a section qw_next_item
 * reads one item into *it (0 at the section's end). Sprite items need the
 * receiver's current sectnum of the slot for the position box:
 * `sectnum_of`. Records: qw_get_record patches `bytes` in place (the words
 * not carried keep their value) and returns the carried words; called for
 * each flagged record in order (global, move, HUD), `last` 1 on the last. */
typedef struct {
 qw_br_t br;
 const qw_ctx_t *ctx;
 qw_frame_t h;
 int32_t prev, section, done;
 uint32_t seq_prev, seq_any;
 int32_t (*sectnum_of)(int32_t sprite, void *arg);
 void *arg;
} qw_fr_t;
int qw_frame_read(qw_fr_t *r, const uint8_t *msg, uint32_t bytes, const qw_ctx_t *ctx,
                  int32_t (*sectnum_of)(int32_t, void *), void *arg); /* 0 ok, -1 malformed */
unsigned qw_next_section(qw_fr_t *r);
int qw_next_item(qw_fr_t *r, qw_item_t *it);     /* sectors, walls, removes (it->index), sprites */
uint32_t qw_get_record(qw_fr_t *r, uint8_t *bytes, uint32_t nbytes, int last);
int qw_next_event(qw_fr_t *r, qw_event_t *e);
int qw_next_reliable(qw_fr_t *r, qw_rel_t *rel);
/* After the reliable section (or QW_SEC_COUNT): h.hash. Malformed: br.bad. */

/* CMD (3.2). The usercmds newest first; `angle` per usercmd: 16.16 mod
 * 2^27. */
typedef struct {
 uint32_t ack, ack_bits, flags;          /* flags: QW_CF_* */
 uint32_t rel_present, rel_seq, rel_type, rel_bytes;
 uint8_t rel[64];
 uint32_t tick, count;                    /* tick of cmd[0], count 1..4 */
 game_input_t cmd[B64_QW_CMDS_PER_MSG];
 uint32_t angle[B64_QW_CMDS_PER_MSG];
} qw_cmd_t;
enum { QW_CF_ACK = 1, QW_CF_REFRESH = 2, QW_CF_RATE_SHIFT = 2, QW_CF_RATE_MASK = 12 };
enum { QW_RUP_NAME = 1, QW_RUP_CHAT = 2 };
uint32_t qw_cmd_write(uint8_t *buf, uint32_t bytes, const qw_cmd_t *c);   /* bytes, 0 overflow */
int qw_cmd_read(const uint8_t *msg, uint32_t bytes, qw_cmd_t *c);         /* 0 ok */

/* SERVERINFO (8.1), byte layout, little endian. */
typedef struct {
 uint32_t protocol, content, slot, rate, tick, b0_crc, b1_crc;
 int32_t spritepool;                       /* P */
 game_match_t match;
 char map[16];
 game_net_layout_t layout;
} qw_info_t;
uint32_t qw_info_write(uint8_t *buf, uint32_t bytes, const qw_info_t *i);
int qw_info_read(const uint8_t *msg, uint32_t bytes, qw_info_t *i);
/* JOIN, READY, JOIN_ACK, JOIN_DATA, DROP and the one-byte kinds: their
 * layouts are qw_wire.c's; these fill and parse them. */
/* reach: the client's R_v (b64_qw_join_t.reach; 0 = B64_QW_REACH_N64). The server picks T_j. */
typedef struct { uint32_t base, base_crc, reach; } qw_join_t;
uint32_t qw_join_write(uint8_t *buf, const qw_join_t *j);
int qw_join_read(const uint8_t *msg, uint32_t bytes, qw_join_t *j);
typedef struct { uint32_t id, offset, total, crc, bytes; const uint8_t *data; } qw_jdata_t;
#define QW_JDATA_HEADER 17u
uint32_t qw_jdata_write(uint8_t *buf, const qw_jdata_t *d);              /* header + data */
int qw_jdata_read(const uint8_t *msg, uint32_t bytes, qw_jdata_t *d);
#define QW_JACK_BITS 128u
typedef struct { uint32_t id, first; uint8_t bits[QW_JACK_BITS / 8u]; } qw_jack_t; /* bit k: fragment first + k */
uint32_t qw_jack_write(uint8_t *buf, const qw_jack_t *a);
int qw_jack_read(const uint8_t *msg, uint32_t bytes, qw_jack_t *a);
uint32_t qw_ready_write(uint8_t *buf, uint32_t id);
int qw_ready_read(const uint8_t *msg, uint32_t bytes, uint32_t *id);
uint32_t qw_drop_write(uint8_t *buf, uint32_t reason, const char *text);
int qw_drop_read(const uint8_t *msg, uint32_t bytes, uint32_t *reason, char text[64]);

/* ---------------- the join image (net-qw.md 8.1) ----------------
 * Byte layout, member-wise little endian at natural widths:
 *   sectors   numsectors x every sectortype member (40 B)
 *   walls     numwalls x every walltype member (32 B)
 *   sprites   P x every spritetype member (44 B)
 *   present   bitmap_size(P)
 *   keys      P x u32
 *   extras    numsectors x E_sec, P x E_s, numwalls x E_w
 *   engine    the ambient table and the music (qw_engine_t)
 * B0 is this image of the tables as the map load binds them: present =
 * statnum != MAXSTATUS, key = slot, extras and engine state zero. */
#define QW_AMBIENTS 64u
typedef struct {
 uint32_t ambients;
 int32_t ambient[QW_AMBIENTS][7];   /* sfx, x, y, z, near, far, vol */
 int32_t snd_track, snd_loop, music_episode, music_level;
} qw_engine_t;
typedef struct {
 sectortype *sectors; walltype *walls; spritetype *sprites;
 int32_t numsectors, numwalls, spritepool;
 uint8_t *present; uint32_t *keys;
 uint8_t *sector_extra, *sprite_extra, *wall_extra;   /* NULL: zero */
 uint32_t e_sec, e_spr, e_wall;
 qw_engine_t *engine;                                 /* NULL: zero */
} qw_image_t;
uint32_t qw_image_bytes(const qw_image_t *im);
/* out[i] ^= the image's byte i (out zeroed first gives the image). */
void qw_image_xor(uint8_t *out, const qw_image_t *im);
/* The image's bytes into the tables and arrays named (pointers NULL are
 * skipped). Sprite list links are not touched (build_net_relink). */
void qw_image_load(const uint8_t *in, const qw_image_t *im);

/* ---------------- world hash (4.7) ----------------
 * Slots 0..P-1: present (bit per slot), keys[P]; `own`: the client's own
 * slot, hashed from `own_sprite` (the shadow) instead of the table (-1:
 * none). excl_fields: qw_excl_fields of the layout. */
uint32_t qw_world_hash(int32_t spritepool, const uint8_t *present, const uint32_t *keys, uint32_t excl_fields,
                       int32_t own, const spritetype *own_sprite);
#endif
