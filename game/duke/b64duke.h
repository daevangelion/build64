/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* The engine interface as the Duke Nukem 3D game code is written against
 * it: b64/build.h, b64/eng.h (with b64/snd.h) and b64/game.h, plus the
 * names of the older Build interface and of the libraries the original
 * was linked with. The headers under game/duke/compat/ stand for those
 * libraries and all include this one. Everything declared here and not in
 * b64/ is a wrapper (b64duke.c) or a stub (stubs.c, PORT.md section 3). */
#ifndef DUKE_B64DUKE_H
#define DUKE_B64DUKE_H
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
#include "dukeunit.h"

/* The original's exit() calls end the run with the engine's fatal. */
#define exit(code) sys_error("duke: exit(%d), %s line %d", (int)(code), __FILE__, __LINE__)
#ifdef DUKE_CON_COMPILER
/* The CON compiler's text buffers: the host tool only (tool/con.c). */
#define Bmalloc malloc
#define Bfree free
#endif

/* ---- the audio library's integer names (types.h) ---- */
typedef int32_t int32;
typedef uint32_t uint32;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int8_t int8;
typedef uint8_t uint8;
typedef int32 boolean;
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

/* ---- compile-time maxima the game's own tables are dimensioned with ---- */
/* MAXSPRITES is the game's sprite pool (duke-sim.md 5.2: P = 4,096, a power
 * of two, the collision codes are masked with MAXSPRITES-1); the engine's
 * pool is bound to the same number (game_map_start checks it). */
#define DUKE_POOL 4096
#define MAXSECTORS 1024
#define MAXWALLS 8192
#define MAXSPRITES DUKE_POOL
#define MAXSPRITESONSCREEN 1024
#define MAXPSKYTILES 256
#define MAXVOXELS 512
/* The game's tile numbers: ART 0..5,119 and the five run-time tiles
 * 5,120-5,124 (duke-sim.md 3.3; TILE_VIEWSCR is MAXTILES-5). */
#undef MAXTILES
#define MAXTILES 5125
#define BMAX_PATH 256

/* ---- older forms of engine calls (wrappers, b64duke.c) ---- */
int32_t duke_hitscan(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int32_t vx, int32_t vy, int32_t vz,
    int16_t *hitsect, int16_t *hitwall, int16_t *hitsprite, int32_t *hitx, int32_t *hity, int32_t *hitz,
    uint32_t cliptype);
#define hitscan duke_hitscan
void duke_neartag(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int16_t ange,
    int16_t *neartagsector, int16_t *neartagwall, int16_t *neartagsprite, int32_t *neartaghitdist,
    int32_t neartagrange, uint8_t tagsearch);
#define neartag duke_neartag
void duke_rotatepoint(int32_t xpivot, int32_t ypivot, int32_t x, int32_t y, int16_t daang, int32_t *x2, int32_t *y2);
#define rotatepoint duke_rotatepoint
void duke_dragpoint(int16_t wallnum, int32_t x, int32_t y);
#define dragpoint duke_dragpoint
int32_t duke_setsprite(int16_t spritenum, int32_t x, int32_t y, int32_t z);
#define setsprite duke_setsprite
int32_t duke_clipinsidebox(int32_t x, int32_t y, int16_t wallnum, int32_t walldist);
#define clipinsidebox duke_clipinsidebox
/* The utility library's distance approximations (duke-sim.md 6.1). */
#define FindDistance2D build_dist2d
#define FindDistance3D build_dist3d
/* pragmas.h's fill and copy helpers, plain C (duke-sim.md 6.1). */
void clearbuf(void *d, int32_t c, int32_t a);
void clearbufbyte(void *d, int32_t c, int32_t a);
void copybuf(const void *s, void *d, int32_t c);
void copybufbyte(const void *s, void *d, int32_t c);
static inline int32_t sgn(int32_t a) { return (a > 0) - (a < 0); }
/* The engine's generator (duke-sim.md 3.1) through the port's counter of
 * its draws since map start (DOF 6, global 0; dukehash.c). */
int32_t duke_krand(void);
#define krand duke_krand
extern uint32_t duke_krand_draws;

/* ---- the port's glue (b64game.c) ---- */
/* Inside enterlevel, in place of the original's map file load: the start
 * position of the map the engine bound. */
void duke_load_level(void);

/* ---- view and video state the game writes (stubs.c) ---- */
extern int32_t xdim, ydim, numpages;
extern int32_t windowx1, windowy1, windowx2, windowy2;
extern int32_t parallaxyoffs, parallaxyscale, visibility;
extern int16_t pskyoff[MAXPSKYTILES], pskybits;
extern uint8_t parallaxtype;
extern int32_t yxaspect, xyaspect, viewingrange;
extern spritetype *tsprite;
extern int32_t spritesortcnt;
/* The PC tile cache's address and lock words: only the camera screen's
 * run-time tile (TILE_VIEWSCR) keeps them (view state). */
extern intptr_t duke_viewscr_off;
extern uint8_t duke_viewscr_lock;
extern int32_t qsetmode;
extern int32_t numframes;
extern int32_t editstatus;
extern uint8_t palette[768];
extern uint8_t *palookup[256];
extern int32_t frameplace, bytesperline;
extern int32_t cachesize;
extern int32_t pixelaspect, widescreen;
/* The PC's hardware renderer is never selected. */
#define POLYMOST_RENDERMODE_POLYGL() 0
#define POLYMOST_RENDERMODE_CLASSIC() 1

/* ---- the view (b64view.c, docs/specs/duke-view.md) ----
 * game_view_sprites hands the game's sprite pass (animatesprites) the
 * engine's list as tsprite/spritesortcnt with room for this many entries;
 * outside the pass tsprite is NULL and spritesortcnt 0. */
extern int32_t duke_tsprite_capacity;
/* The picture each sprite was last drawn with, negative: frames to wait
 * before its shadow (duke-view.md 8, 12): view state. The actor record's
 * dispicnum keeps the simulation's value; every simulation write of it
 * also goes here (duke_view_dispic), so a reused slot starts afresh. */
extern int16_t duke_view_dispicnum[MAXSPRITES];
void duke_view_dispic(int32_t sprite, int32_t value);
/* An explosion drawn in the pass: the drawn view's flash (5.2). */
void duke_view_flash(void);
/* The view's own generator (duke-view.md 8, 11.4: screen static flips, the
 * weapons' shake), never the simulation's nor the C library's. */
int32_t duke_view_rand(void);
/* The third-person pull-back per player and its clock (5.3): view state
 * that view() (game.c) moves; the simulation's resets (cameradist,
 * cameraclock) are taken over at the next frame. */
extern int duke_view_camdist[], duke_view_camclock[];
/* After a load (dukesave.c): the next frame takes the simulation's
 * visibility, flash and pull-back over as at a map start. */
void duke_view_loaded(void);
/* The 2D layer: rotatesprite reaches eng_rotatesprite, on this layer
 * (ENG_2D_*), only inside game_draw_2d. */
extern int32_t duke_2d_layer;
/* What a frame's camera gives the engine beyond the drawn camera
 * (duke-view.md 3.2, 5.4, 6.4): the mirror to draw (index into the map's
 * mirror list, -1 none), the field of view (16.16, 1.0 = 90 degrees), the
 * live sky values. Filled by game_view per player. */
typedef struct {
    int32_t mirror, fov_q16, sky_bits, sky_scale;
    int16_t sky_off[8];
} duke_view_extra_t;
void duke_view_extra(int32_t player, duke_view_extra_t *out);
/* The moving clouds' running offsets (6.3, view state); the cloud sectors'
 * ceiling panning is x >> 6, y >> 6. */
void duke_view_clouds(int32_t *x, int32_t *y);

void drawrooms(int32_t x, int32_t y, int32_t z, int16_t ang, int32_t horiz, int16_t sectnum);
void drawmasks(void);
void drawmapview(int32_t x, int32_t y, int32_t zoom, int16_t ang);
void rotatesprite(int32_t sx, int32_t sy, int32_t z, int16_t a, int16_t picnum, int8_t dashade,
    uint8_t dapalnum, uint8_t dastat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2);
void clearallviews(int32_t col);
void clearview(int32_t col);
void nextpage(void);
void flushperms(void);
void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void setaspect(int32_t daxrange, int32_t daaspect);
void setviewtotile(int16_t tilenume, int32_t xsiz, int32_t ysiz);
void setviewback(void);
void squarerotatetile(int16_t tilenume);
intptr_t allocatepermanenttile(int16_t tilenume, int32_t xsiz, int32_t ysiz);
void preparemirror(int32_t dax, int32_t day, int32_t daz, int16_t daang, int32_t dahoriz, int16_t dawall,
    int16_t dasector, int32_t *tposx, int32_t *tposy, int16_t *tang);
void completemirror(void);
void printext256(int32_t xpos, int32_t ypos, int16_t col, int16_t backcol, const char *name, char fontsize);
void drawline256(int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint8_t col);
void makepalookup(int32_t palnum, uint8_t *remapbuf, int8_t r, int8_t g, int8_t b, uint8_t dastat);
void setbrightness(int8_t dabrightness, uint8_t *dapal, char noapply);
void setpalettefade(uint8_t r, uint8_t g, uint8_t b, uint8_t offset);
void invalidatetile(int16_t tilenume, int32_t pal, int32_t how);
void loadtile(int16_t tilenume);
void allocache(void **newhandle, int32_t newbytes, uint8_t *newlockptr);
int32_t getrendermode(void);
int setgamemode(char davidoption, int32_t daxdim, int32_t daydim, int32_t dabpp);
void screencapture(const char *filename, char inverseit);
void setrollangle(int32_t rolla);
void getmousevalues(int32_t *mousx, int32_t *mousy, int32_t *bstatus);
int32_t loadmaphack(const char *filename);

/* ---- files (the original's group-file reader; stubs.c) ---- */
int kopen4load(const char *filename, char searchfirst);
int32_t kread(int handle, void *buffer, int32_t leng);
int32_t klseek(int handle, int32_t offset, int whence);
int32_t kfilelength(int handle);
void kclose(int handle);
int32_t kdfread(void *buffer, size_t dasizeof, size_t count, int fil);
int32_t dfread(void *buffer, size_t dasizeof, size_t count, FILE *fil);
void dfwrite(const void *buffer, size_t dasizeof, size_t count, FILE *fil);

/* ---- utilities of the original's support library (compat.h) ---- */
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
#define Bsprintf sprintf
#define Bmemset memset
#define Bmemcpy memcpy
#define Bmemmove memmove
#define Bstrcpy strcpy
#define Bstrncpy strncpy
#define Bstrcat strcat
#define Bstrcmp strcmp
#define Bstrncmp strncmp
#define Bstrlen strlen
#define Bstrchr strchr
#define Bstrrchr strrchr
#define Bstrtol strtol
#define Bstrtoul strtoul
#define Batoi atoi
#define Batol atol
#define Btoupper toupper
#define Btolower tolower
#define Bisspace isspace
#define Bisdigit isdigit
#define Bisalpha isalpha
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
void buildprintf(const char *fmt, ...);
void buildputs(const char *s);
void initprintf(const char *fmt, ...);
int wm_msgbox(const char *name, const char *fmt, ...);
int wm_ynbox(const char *name, const char *fmt, ...);
void wm_setwindowtitle(const char *name);
extern int32_t quitevent;
int handleevents(void);
extern uint8_t keystatus[256];
extern int32_t networkmode;
void sendpacket(int other, uint8_t *bufptr, int messleng);
int getpacket(int *other, uint8_t *bufptr);
void flushpackets(void);
void sampletimer(void);
uint32_t getticks(void);
void Error(const char *fmt, ...);
void SoftError(const char *fmt, ...);
#endif
