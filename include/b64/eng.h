/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (the state block and the fatal path). */
#ifndef B64_ENG_H
#define B64_ENG_H
#include <stdint.h>
#include "b64/snd.h"
/* Engine services the game calls (docs/architecture.md section 8). With
 * b64/build.h and b64/game.h this is the only engine header a game tree
 * includes; sound is engine/snd's b64/snd.h, included above. 2D drawing,
 * view setup and the save medium come in later milestones. */
/* The game's whole state lives in the game state pool. 16-byte aligned; the
 * allocator fails closed, naming the pool, when the row is exceeded. */
void *eng_game_state_alloc(uint32_t bytes);
/* Map storage for the loaded map's lifetime, released by the next map
 * load: 16-byte aligned, contents undefined (the game clears what it
 * needs), fatal naming the pool when the `map` row is exceeded. Only
 * between b64_map_load and the next load (in game_map_start and after). */
void *eng_map_alloc(uint32_t bytes);
/* Resident game resources (docs/formats/n64-game.md): loaded once at boot
 * before game_init, read in place, never copied. The bytes are the source
 * files' (little endian as stored). NULL, and *bytes = 0, when the pack
 * has no such resource. `bytes` may be NULL. */
enum {
 ENG_RES_SEQ,     /* a sequence file by its resource id */
 ENG_RES_QAVSIM,  /* a weapon animation by its resource id: the 36-byte
                     header, then bytes 0..11 of each 204-byte frame */
 ENG_RES_COSINE,  /* id 0: the 2,048-byte cosine table */
 ENG_RES_SURFACE, /* id 0: one surface byte per tile */
 ENG_RES_QAV,     /* a weapon animation's whole source file by resource id;
                     not resident: eng_res gives NULL, read it with eng_res_read */
 ENG_RES_INI,     /* id 0: blood.ini, id 1: cryptic/CRYPTIC.INI, the text as stored */
 /* 6 and 7 are no game resource types (their section ids 38 and 39 hold
  * the UI section and the cutscenes, docs/formats/n64-pack.md 2). */
 ENG_RES_PALETTE = 8, /* id 0: the 768-byte base palette (6-bit R, G, B per index) as stored */
 ENG_RES_PLOCK,   /* id 0: the parental-lock tile pairs (u16 tile, u16 replacement), big endian */
 ENG_RES_EDITION, /* id 0: the edition word eng_edition gives (u32 big endian) */
 ENG_RES_CON,     /* id 0: Duke Nukem 3D's compiled CON scripts, the game's
                     image as its tool wrote it (docs/specs/duke-cook.md 4;
                     words in the cart's byte order), read in place */
 ENG_RES_COUNT
};
const void *eng_res(uint32_t type, int32_t id, uint32_t *bytes);
/* The edition the pack was cooked for (its ENG_RES_EDITION word): 0 for a
 * single-edition game; Shadow Warrior 0 Shadow Warrior, 1 Twin Dragon,
 * 2 Wanton Destruction, 3 Shadow Warrior shareware. From game_init on. */
int32_t eng_edition(void);
/* Inside game_view, game_view_sprites and game_draw_2d: the drawn frame's
 * fraction of a game tick past the last game tick run, 16.16, 0..65535
 * (docs/specs/sw-sim.md 1.4). After engine tick n of the frame loop's
 * clock: floor(65536 x (tick_hz x n mod 30) / 30); 0 at 30 Hz and in a
 * scene that draws after every game tick. */
int32_t eng_view_frac(void);
/* Bytes [offset, offset + bytes) of a resource into dst (any alignment):
 * a copy for a resident type, one synchronous cart read for ENG_RES_QAV
 * (allowed during play; keep it to a few hundred bytes per frame).
 * Returns the bytes copied: 0 when the resource is absent or offset is past
 * its end, fewer than asked at its end. */
uint32_t eng_res_read(uint32_t type, int32_t id, uint32_t offset, void *dst, uint32_t bytes);
/* The game will draw this tile soon: a request to the tile cache. It never
 * reads the cart synchronously during play. */
void eng_tile_hint(int32_t tile);
/* Map start only (fatal elsewhere): read this tile now and keep it resident
 * for the whole map, also after a save or load: the 2D layer's tiles that
 * must not miss their first frame (status bar, digits, icons, fonts).
 * Call before eng_tile_hint, whose preloads may fill the arena. At most
 * 65,536 bytes and 256 tiles a map (the engine's message font among
 * them); a refusal is counted on the map-start log line (`keeps=
 * keep_refused= keep_bytes=`) and the tile is then read on its first draw
 * like any other. */
void eng_tile_keep(int32_t tile);
/* The voxel model the data's tile-to-model table (voxel.dat) gives this
 * tile, -1 for none or when the pack holds no models. A list entry the
 * game marks CSTAT_SPRITE_ALIGNMENT_SLAB with this number in `picnum` is
 * drawn as the model (docs/specs/build-render.md 6.7). */
int32_t eng_tile_model(int32_t tile);
/* Code units (libdragon tlbcode, docs/architecture.md section 6 and D18).
 * A game names its units in game/NAME/units.def (rows `name *object.o`),
 * added by its module.mk as B64_CODE_UNIT_FRAGMENTS under its B64_GAME.
 * The SDK takes B64_UNITS_MAX (32) units; the engine's base units
 * (engine/code/units.def, B64_UNITS_ENGINE in the generated units.h) come
 * first and a fragment may not name them; the build fails above the
 * limit. Each unit is 1..62 pages of 4 KiB; the code pool has 32 frames of
 * 4 KiB, of which ENG_CODE_FRAMES_FREE stay free while a map is loaded.
 * Only inside game_map_start: make the loaded game units exactly `names`
 * (load each named unit not loaded, unload each loaded one not named).
 * Fatal, naming the unit, outside game_map_start, for an unknown or engine
 * unit, or when the closure needs a kept-free frame or a TLB entry too
 * many. A pointer into a unit stays valid while the unit stays loaded,
 * including across map starts that name it again. Call it from resident
 * code only: the engine refuses it during code_call, but cannot see a call
 * made through a resident pointer into a unit, and a closure that drops
 * that unit would return into unmapped code. */
#define ENG_CODE_FRAMES_FREE 8u
void eng_code_units(const char *const *names, uint32_t count);
/* A transient game unit: call game unit `unit`'s entry
 * b64_unit_UNIT(arg). A loaded unit (a closure's) is just called; any other
 * is loaded into free frames, called and unloaded after it returns (never
 * part of the closure). From resident game code in game_init, game_map_start
 * (before and after eng_code_units), game_new, game_save, game_save_sink and
 * game_load; never in game_tick or drawing, never from unit code. Free
 * frames there: 8 in game_init and game_map_start, 4 in game_new,
 * game_save, game_save_sink and game_load (the front end's `save` unit may
 * be loaded). Fatal, naming the unit, for an engine unit, while a unit
 * executes, or when frames or TLB entries run out. */
uint32_t eng_code_run(const char *unit, uint32_t arg);
/* Music (M4; these two only log their call). */
void eng_music_play(int32_t episode, int32_t level);
void eng_music_stop(void);
/* An on-screen message line (docs/specs/blood-view.md 5.7, the default
 * behaviour; engine/ui/msg.c): text (at most 80 characters kept), the
 * lookup it is drawn with, its priority (larger is more important). The
 * engine keeps the last 32, shows the live ones the cooked UI section's
 * layout allows and clears them at every map start and loaded game. Any
 * time after boot (also inside game_tick). */
void eng_msg(const char *text, int32_t pal, int32_t priority);
/* The same line for one player's view only (`player` 0..GAME_PLAYERS_MAX-1;
 * online 0..GAME_NET_PLAYERS_MAX-1, sent to that player's client), or for
 * every view (-1, = eng_msg). Each view shows its own live lines inside its
 * viewport. */
void eng_msg_to(int32_t player, const char *text, int32_t pal, int32_t priority);
/* The 2D layer (docs/specs/blood-view.md 5.1, 5.6). Only inside
 * game_draw_2d. Blood's rotatesprite on the 320x200 virtual screen: sx, sy
 * 16.16, zoom 65536 = 1, angle in Build units, stat bits as 5.1 (1
 * translucent, 32 the other level, 4 y-flip, 16 corner origin, 64 no mask;
 * 2, 8, 128, 256, 512, 1024 change nothing on the full-size view), clip
 * rectangle cx1..cx2, cy1..cy2 inclusive in 320x200 pixels. The layer maps
 * it to the 320x240 screen (5.6): ENG_2D_VIEW keeps x and multiplies y and
 * the vertical size by 1.2; ENG_2D_HUD_TOP is 1:1; ENG_2D_HUD_BOTTOM moves
 * down by 40, ENG_2D_HUD_CENTRE by 20. Drawn in call order over the 3D
 * view; the tile's pieces are asked from the tile cache, a piece that is
 * not yet resident is left out of this frame.
 * In a split view (game_view_t.layout, b64/game.h) the virtual screen is
 * the viewport's own at the same pixel scale: HALF 320x100, QUARTER
 * 160x100, origin at the viewport's top left; ENG_2D_VIEW multiplies y by
 * 1.2 from the viewport's top, ENG_2D_HUD_TOP is 1:1 from its top,
 * ENG_2D_HUD_BOTTOM moves down by 20 (the virtual bottom on the
 * viewport's), ENG_2D_HUD_CENTRE by 10. The clip rectangle is in the same
 * space and nothing is drawn outside the viewport.
 * On the Expansion Pak's 640x400 screen (architecture D27) the virtual
 * screen is drawn at exactly 2x by every layer, 1:1 (a split view's 320x100
 * or 160x100 likewise): no 1.2 rows, no moves.
 * ENG_2D_BLEND50 or'd into `layer`: this one picture is drawn half over
 * what is behind it (out = (picture + behind) / 2, an alpha blend of the
 * back end, no lookup table), in place of stat bits 1 and 32; everything
 * else as without it, in every screen mode and split view. */
enum { ENG_2D_VIEW, ENG_2D_HUD_TOP, ENG_2D_HUD_BOTTOM, ENG_2D_HUD_CENTRE };
#define ENG_2D_BLEND50 0x200
void eng_rotatesprite(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle,
                      int32_t picnum, int32_t shade, int32_t pal, int32_t stat,
                      int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2);
/* The front end's CROSSHAIR option (docs/specs/sw-view.md 11): 1 on, 0
 * off. The game draws its own crosshair while it is 1 (through
 * ENG_2D_BLEND50). It starts as the settings record holds it, or the
 * game's game_decl_t.crosshair; without the front end (a play scene, the
 * server) always the game's default. Any time; it may change while the
 * game is paused. */
int32_t eng_crosshair(void);
/* Diagnostic line to the engine log (integer conversions only; a floating
 * conversion is a fatal error). */
void eng_log(const char *fmt, ...) __attribute__((format(printf,1,2)));
/* The fatal path used by the rest of the engine: message, registers and a
 * backtrace on screen and in the log; never returns. */
void sys_error(const char *fmt, ...) __attribute__((noreturn,format(printf,1,2)));
/* Online play (docs/design/net-qw.md 4.6). The origin of the service calls
 * that follow (sounds, messages) until eng_net_origin(-1, 0). flags 0: they
 * belong to `player`'s own movement, which that player's client predicts
 * and voices itself, so the server does not send them to that client.
 * ENG_NET_ONLY: they are sent to that player's client only (sounds meant for
 * one player). The server records the origin with each event; in local
 * play and on a client the call changes nothing. Not nested. */
#define ENG_NET_ONLY 1u
void eng_net_origin(int32_t player, uint32_t flags);
#endif
