/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* The engine interface as the Shadow Warrior game code is written against
 * it: b64/build.h, b64/eng.h (with b64/snd.h) and b64/game.h, plus the
 * names of the older Build interface the game uses. The headers under
 * game/sw/compat/ stand for the libraries the original was linked with and
 * all include this one. Everything declared here and not in b64/ is either
 * a wrapper (b64sw.c) or a stub (stubs.c, recorded in PORT.md section 3). */
#ifndef SW_B64SW_H
#define SW_B64SW_H
#include <ctype.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "b64/game.h"
#include "swunit.h"

/* The original's exit() calls (a map it cannot run, a bad sound or player
 * number) end the run with the engine's fatal (PORT.md 4): the C library's
 * exit is not linked on the cart. */
#define exit(code) sys_error("sw: exit(%d), %s line %d", (int)(code), __FILE__, __LINE__)

/* ---- compile-time maxima the game's own tables are dimensioned with ---- */
#define MAXSECTORS 1024
#define MAXWALLS 8192
#define MAXSPRITES 4096
#define MAXPLAYERS 16
#define MAXSPRITESONSCREEN 1024
#define MAXPSKYTILES 256
#define MAXVOXELS 512
/* The game's tile arrays; the engine's tile count is numtiles. */
#undef MAXTILES
#define MAXTILES 6144
#define BMAX_PATH 256

/* ---- tile metadata under the older names ---- */
/* The game reads and writes the engine's tilesiz[] directly (PORT.md 4);
 * sw_tiles_bound() (b64sw.c) checks at game_init that the bound tables
 * cover every tile number the game uses, 0..MAXTILES-1. */
void sw_tiles_bound(void);
/* picanm as the game reads it: frame count, animation type, offsets. */
#define SW_PICANM_NUM(t) (picanm[(t)].num)
#define SW_PICANM_TYPE(t) (picanm[(t)].sf & PICANM_ANIMTYPE_MASK)
#define SW_PICANM_CLEAR_TYPE(t) (picanm[(t)].sf &= (uint8_t)~PICANM_ANIMTYPE_MASK)

/* ---- older forms of engine calls (wrappers, b64sw.c) ---- */
int32_t sw_hitscan(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int32_t vx, int32_t vy, int32_t vz,
    int16_t *hitsect, int16_t *hitwall, int16_t *hitsprite, int32_t *hitx, int32_t *hity, int32_t *hitz,
    uint32_t cliptype);
#define hitscan sw_hitscan
void sw_neartag(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int16_t ange,
    int16_t *neartagsector, int16_t *neartagwall, int16_t *neartagsprite, int32_t *neartaghitdist,
    int32_t neartagrange, uint8_t tagsearch);
#define neartag sw_neartag
void sw_rotatepoint(int32_t xpivot, int32_t ypivot, int32_t x, int32_t y, int16_t daang, int32_t *x2, int32_t *y2);
#define rotatepoint sw_rotatepoint
void sw_dragpoint(int16_t wallnum, int32_t x, int32_t y);
#define dragpoint sw_dragpoint
int32_t sw_setsprite(int16_t spritenum, int32_t x, int32_t y, int32_t z);
#define setsprite sw_setsprite
int32_t FindDistance2D(int32_t x, int32_t y);
int32_t FindDistance3D(int32_t x, int32_t y, int32_t z);

/* ---- view and video state the game writes (stubs.c) ---- */
extern int32_t xdim, ydim, numpages;
extern int32_t windowx1, windowy1, windowx2, windowy2;
extern int32_t parallaxyoffs, parallaxyscale, visibility;
extern uint8_t parallaxtype;
#define MAXXDIM 1600
extern int16_t startumost[MAXXDIM], startdmost[MAXXDIM];
extern int32_t widescreen, pixelaspect;
/* The sprite pass's list: the engine's copies during game_view_sprites
 * (b64view.c), spritesortcnt of them, room for tsprite_capacity. */
extern spritetype *tsprite;
extern int32_t spritesortcnt, tsprite_capacity;
extern int16_t mirrorsector, mirrorwall;
extern intptr_t waloff[MAXTILES];
extern int32_t qsetmode;
extern ClockTicks ototalclock_engine;
extern int32_t numframes;
extern int32_t editstatus;
void VideoRestart(void);

/* ---- the port's glue (b64game.c) ---- */
/* Inside InitLevel, in place of the original's map file load: the start
 * position and globals of the map the engine bound. */
void SwLoadLevel(void);
void debugprintf(const char *fmt, ...);

/* ---- the view (b64view.c, docs/specs/sw-view.md) ---- */
/* The drawn view's player, its eye before the third-person move (the
 * original's pp->six/siy/siz/siang, kept out of the player record) and
 * whether the overlap view is being served (OverlapDraw). */
extern int16_t sw_view_player;
extern int32_t sw_view_six, sw_view_siy, sw_view_siz;
extern int16_t sw_view_siang;
extern int sw_view_overlap_pass;
/* The third-person camera's distance per player (BackView; the original
 * keeps it in the player record). */
extern int32_t sw_view_camera_dist[];
/* A copy of list entry tsp into the sector across an opening (the
 * original's ConnectCopySprite, sw-view.md 3.5), kept for the frame's own
 * view. */
void sw_view_copy_across(const spritetype *tsp);
/* The parental-lock replacement of a tile (the cook's ENG_RES_PLOCK,
 * sw-cook.md 8), -1 for none. */
int32_t sw_plock(int32_t tile);
/* 2D layer of the view (game_draw_2d): rotatesprite reaches
 * eng_rotatesprite only while it runs, on layer sw_2d_layer. */
extern int sw_2d_active;
extern int32_t sw_2d_layer;
/* Panel sprites drawn at once instead of spawned (panel.c, game_draw_2d). */
extern int sw_panel_direct;
void sw_panel_flush(void);
/* The world tables back to the simulation's after a drawn frame's
 * interpolation (b64view.c); idempotent. Before every game tick. */
void sw_view_end(void);

void drawrooms(int32_t x, int32_t y, int32_t z, int16_t ang, int32_t horiz, int16_t sectnum);
void drawmasks(void);
void drawmapview(int32_t x, int32_t y, int32_t zoom, int16_t ang);
void rotatesprite(int32_t sx, int32_t sy, int32_t z, int16_t a, int16_t picnum, int8_t dashade,
    uint8_t dapalnum, uint8_t dastat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2);
void clearallviews(int32_t col);
void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void setviewtotile(int16_t tilenume, int32_t xsiz, int32_t ysiz);
void setviewback(void);
void squarerotatetile(int16_t tilenume);
void preparemirror(int32_t dax, int32_t day, int32_t daz, int16_t daang, int32_t dahoriz, int16_t dawall,
    int16_t dasector, int32_t *tposx, int32_t *tposy, int16_t *tang);
void completemirror(void);
void printext256(int32_t xpos, int32_t ypos, int16_t col, int16_t backcol, const char *name, char fontsize);
void makepalookup(int32_t palnum, uint8_t *remapbuf, int8_t r, int8_t g, int8_t b, uint8_t dastat);
void setbrightness(int8_t dabrightness, uint8_t *dapal, char noapply);
void setpalettefade(uint8_t r, uint8_t g, uint8_t b, uint8_t offset);
void invalidatetile(int16_t tilenume, int32_t pal, int32_t how);
void loadtile(int16_t tilenume);
void allocache(void **newhandle, int32_t newbytes, uint8_t *newlockptr);
int32_t getrendermode(void);
int setgamemode(char davidoption, int32_t daxdim, int32_t daydim, int32_t dabpp);
void setvlinebpl(int32_t dabpl);
void screencapture(const char *filename, char inverseit);
int32_t md_tilehasmodel(int32_t tilenume);
int32_t qloadkvx(int32_t voxindex, const char *filename);
void initfastcolorlookup(int32_t rscale, int32_t gscale, int32_t bscale);
void copybuf(void *s, void *d, int32_t c);
void clearbufbyte(void *d, int32_t c, int32_t a);

/* ---- files (the original's group-file reader; stubs.c) ---- */
int kopen4load(const char *filename, char searchfirst);
int32_t kread(int handle, void *buffer, int32_t leng);
int32_t klseek(int handle, int32_t offset, int whence);
int32_t kfilelength(int handle);
void kclose(int handle);

/* ---- utilities of the original's support library ---- */
#define PRINTF_FORMAT(a, b) __attribute__((format(printf, a, b)))
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
#define Bstrcasecmp strcasecmp
#define Bstrncasecmp strncasecmp
#define Bsnprintf snprintf
#define Bvsnprintf vsnprintf
#define Bmemset memset
#define Bmemcpy memcpy
#define Bstrcpy strcpy
#define Bstrlen strlen
int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);
char *Bstrlwr(char *s);
char *Bstrupr(char *s);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define B_LITTLE_ENDIAN 1
#define B_BIG_ENDIAN 0
#define B_LITTLE16(x) (x)
#define B_LITTLE32(x) (x)
#else
#define B_LITTLE_ENDIAN 0
#define B_BIG_ENDIAN 1
#define B_LITTLE16(x) ((int16_t)__builtin_bswap16((uint16_t)(x)))
#define B_LITTLE32(x) ((int32_t)__builtin_bswap32((uint32_t)(x)))
#endif
#define IntelLong(x) B_LITTLE32(x)
void buildprintf(const char *fmt, ...);
void buildputs(const char *s);
void initprintf(const char *fmt, ...);
int wm_msgbox(const char *name, const char *fmt, ...);
void wm_setwindowtitle(const char *name);
extern int32_t quitevent;
int handleevents(void);
extern uint8_t keystatus[256];
extern int32_t netsuccess, networkmode;
#define MMULTI_MODE_P2P 1
void sendpacket(int other, uint8_t *bufptr, int messleng);
int getpacket(int *other, uint8_t *bufptr);
void flushpackets(void);
void sampletimer(void);
#endif
