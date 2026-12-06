/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* What the ported game code still names of the PC program, its engine's
 * renderer and video state, the group-file reader, the sound, input and
 * network libraries and the unported front end (menues.c, rts.c,
 * config.c), each answered as build64 answers it (PORT.md section 3). None
 * of them writes game state. */
#include <stdarg.h>
#include "duke3d.h"

/* ---- 3.1 video state the game writes; the PC renderer's calls ----
 * The cart's view is game_view/game_draw_2d (SpecDuke2's view spec): the
 * PC drawing paths that would call these are fenced (DUKE_PC_FRONTEND). */
int32_t xdim = 320, ydim = 200, numpages = 1, numframes;
int32_t windowx1, windowy1, windowx2 = 319, windowy2 = 199;
int32_t parallaxyoffs, parallaxyscale = 65536;
int16_t pskyoff[MAXPSKYTILES], pskybits;
uint8_t parallaxtype;
int32_t yxaspect = 65536, xyaspect = 65536, viewingrange = 65536;
spritetype *tsprite;
int32_t spritesortcnt;
intptr_t duke_viewscr_off;
uint8_t duke_viewscr_lock;
int32_t qsetmode = 200, editstatus;
uint8_t palette[768];
uint8_t *palookup[256];
int32_t frameplace, bytesperline = 320, cachesize;
int32_t pixelaspect = 65536, widescreen;
uint8_t pow2char[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };

void drawrooms(int32_t x, int32_t y, int32_t z, int16_t ang, int32_t horiz, int16_t sectnum)
{
    (void)x; (void)y; (void)z; (void)ang; (void)horiz; (void)sectnum;
}

void drawmasks(void) { }
void clearallviews(int32_t col) { (void)col; }
void nextpage(void) { }
void flushperms(void) { }
void setviewback(void) { }

void rotatesprite(int32_t sx, int32_t sy, int32_t z, int16_t a, int16_t picnum, int8_t dashade,
    uint8_t dapalnum, uint8_t dastat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2)
{
    (void)sx; (void)sy; (void)z; (void)a; (void)picnum; (void)dashade; (void)dapalnum; (void)dastat;
    (void)cx1; (void)cy1; (void)cx2; (void)cy2;
}

void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    windowx1 = x1, windowy1 = y1, windowx2 = x2, windowy2 = y2;
}

void setviewtotile(int16_t tilenume, int32_t xsiz, int32_t ysiz)
{
    (void)tilenume; (void)xsiz; (void)ysiz;
}

void squarerotatetile(int16_t tilenume) { (void)tilenume; }

/* The run-time camera tile (TILE_VIEWSCR): its size is the screen's, set
 * in the tile table as the original's allocation did (duke-sim.md 3.3). */
intptr_t allocatepermanenttile(int16_t tilenume, int32_t xsiz, int32_t ysiz)
{
    if (tilenume < 0 || tilenume >= numtiles)
        sys_error("duke: run-time tile %d outside the tile table", (int)tilenume);
    tilesiz[tilenume].x = (int16_t)xsiz;
    tilesiz[tilenume].y = (int16_t)ysiz;
    tileUpdatePicSiz(tilenume);
    return 0;
}

void makepalookup(int32_t palnum, uint8_t *remapbuf, int8_t r, int8_t g, int8_t b, uint8_t dastat)
{
    (void)palnum; (void)remapbuf; (void)r; (void)g; (void)b; (void)dastat;
}

void setbrightness(int8_t dabrightness, uint8_t *dapal, char noapply)
{
    (void)dabrightness; (void)dapal; (void)noapply;
}

/* The PC tile cache: a tile the game wants soon is the engine's hint. */
void loadtile(int16_t tilenume)
{
    eng_tile_hint(tilenume);
}

void allocache(void **newhandle, int32_t newbytes, uint8_t *newlockptr)
{
    (void)newlockptr;
    (void)newbytes;
    *newhandle = NULL;
}

/* ---- 3.2 the PC program: events, timer, files, network ---- */
int32_t quitevent;
uint8_t keystatus[256];
int32_t networkmode;
volatile uint8_t KB_KeyDown[256];
volatile uint8_t KB_LastScan;
unsigned char cachedebug;

int handleevents(void) { return 0; }
uint32_t getticks(void) { return 0; }
void flushpackets(void) { }
void sendpacket(int other, uint8_t *bufptr, int messleng) { (void)other; (void)bufptr; (void)messleng; }
int KB_FlushKeyboardQueue() { return 0; }

void buildprintf(const char *fmt, ...)
{
    (void)fmt;
}

/* No file is opened at run time: the CON image, the maps and the sounds
 * reach the game through the engine (eng_res, the map loader, snd.h). */
int kopen4load(const char *filename, char searchfirst)
{
    (void)filename; (void)searchfirst;
    return -1;
}

int32_t kread(int handle, void *buffer, int32_t leng) { (void)handle; (void)buffer; (void)leng; return 0; }
int32_t kfilelength(int handle) { (void)handle; return 0; }
void kclose(int handle) { (void)handle; }

/* ---- 3.3 sound: no PC device (FXDevice, MusicDevice -1) ----
 * The simulation's sound state stays as the oracle's no-device run leaves
 * it (sounds.c returns before playing); playback is the engine's. The
 * sound and music switches are off as in the oracle (DOF 1): the sound
 * switch is simulation state (a sound sprite's second counter holds it,
 * actors.c movefx), so the cart keeps it off and plays through snd.h. */
int32_t FXDevice = -1, MusicDevice = -1, FXVolume = 220, MusicVolume = 200, NumVoices = 8;
int32_t NumChannels = 2, NumBits = 16, MixRate = 22050, ReverseStereo;
int32_t SoundToggle = 0, MusicToggle = 0, VoiceToggle = 1, AmbienceToggle = 1;

int FX_StopSound() { return FX_Ok; }
int FX_StopAllSounds() { return FX_Ok; }
int FX_SetReverb() { return FX_Ok; }
int FX_SetReverbDelay() { return FX_Ok; }
int FX_PlayAuto3D() { return FX_Error; }
int FX_PlayLoopedAuto() { return FX_Error; }
int FX_Pan3D() { return FX_Ok; }
/* The oracle's answer with no device (measured: e1l1's ambient sound
 * sprites set their first counter at tick 1, actors.c movefx). */
int FX_VoiceAvailable() { return 1; }
int FX_PauseSound() { return FX_Ok; }
int MUSIC_SetVolume() { return MUSIC_Ok; }
int MUSIC_Pause() { return MUSIC_Ok; }
int MUSIC_Continue() { return MUSIC_Ok; }
int MUSIC_StopSong() { return MUSIC_Ok; }
int MUSIC_PlaySong() { return MUSIC_Ok; }

/* ---- 3.4 the unported front end (menues.c), RTS (rts.c), demos ---- */
short globalskillsound = -1;
/* No save slot is ever chosen in the game: a single player's death restarts
 * the map (gamedef.c resetplayer), as the oracle's runs (DOF 1). */
short lastsavedpos = -1;
unsigned char lumplockbyte[11];

void cmenu(short cm) { (void)cm; }
int menutext(int x, int y, short s, short p, const char *t) { (void)y; (void)s; (void)p; (void)t; return x; }
void palto(unsigned char r, unsigned char g, unsigned char b, int e) { (void)r; (void)g; (void)b; (void)e; }
void playanm(const char *fn, char t) { (void)fn; (void)t; }
void dobonus(char bonusonly) { (void)bonusonly; }
void opendemowrite(void) { }
void closedemowrite(void) { }
void record(void) { }
void sendscore(char *s) { (void)s; }
void getpackets(void) { }

/* The multiplayer save and load request (packet bit 17) never occurs:
 * the pad leaves it 0 (duke-sim.md 2.2) and no oracle set has it (DOF 3).
 * Saves are the engine's (game_save, SpecDuke2's save spec). */
int loadplayer(signed char spot) { (void)spot; return 1; }
int saveplayer(signed char spot) { (void)spot; return 1; }
