/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* Stubs: what the game references and the bring-up does not provide yet.
 * Every group is a row of PORT.md section 3 with the engine service or
 * game file that replaces it. None of these is called in a way that
 * changes the simulation, except where PORT.md says so. */
#include "build.h"
#include "names2.h"
#include "lists.h"
#include "panel.h"
#include "game.h"
#include "demo.h"
#include "parent.h"
#include "sounds.h"

/* ---- 3.1 Renderer and video state (engine: game_view, game_view_sprites,
 * game_draw_2d; S5-S9) ---- */
int32_t xdim = 320, ydim = 200, xdimen = 320, ydimen = 200, bpp = 8, fullscreen, vidoption, numpages = 1;
int32_t windowx1, windowy1, windowx2 = 319, windowy2 = 199;
intptr_t frameplace;
int16_t pskyoff[MAXPSKYTILES], pskybits;
int32_t parallaxyoffs, parallaxyscale, visibility, parallaxvisibility;
uint8_t parallaxtype;
int16_t startumost[MAXXDIM], startdmost[MAXXDIM];
int32_t widescreen, pixelaspect;
spritetype tsprite[MAXSPRITESONSCREEN];
int32_t spritesortcnt;
uint8_t palette[768];
uint8_t *palookup[256];
int16_t numpalookups;
intptr_t waloff[MAXTILES];
uint8_t walock[MAXTILES];
int32 ScreenHeight = 200, ScreenWidth = 320, ScreenMode, ScreenDisplay, ScreenBPP = 8;
unsigned char palette_data[256][3];
ParentalStruct aVoxelArray[MAXTILES];

void drawrooms(int32_t x, int32_t y, int32_t z, int16_t ang, int32_t horiz, int16_t sectnum)
{ (void)x; (void)y; (void)z; (void)ang; (void)horiz; (void)sectnum; }
void drawmasks(void) { }
void drawmapview(int32_t x, int32_t y, int32_t zoom, int16_t ang) { (void)x; (void)y; (void)zoom; (void)ang; }
void rotatesprite(int32_t sx, int32_t sy, int32_t z, int16_t a, int16_t picnum, int8_t dashade,
    uint8_t dapalnum, uint8_t dastat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2)
{
    (void)sx; (void)sy; (void)z; (void)a; (void)picnum; (void)dashade; (void)dapalnum; (void)dastat;
    (void)cx1; (void)cy1; (void)cx2; (void)cy2;
}
void nextpage(void) { }
void flushperms(void) { }
void clearview(int32_t col) { (void)col; }
void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{ windowx1 = x1; windowy1 = y1; windowx2 = x2; windowy2 = y2; }
void setviewtotile(int16_t tilenume, int32_t xsiz, int32_t ysiz) { (void)tilenume; (void)xsiz; (void)ysiz; }
void setviewback(void) { }
void squarerotatetile(int16_t tilenume) { (void)tilenume; }
void preparemirror(int32_t dax, int32_t day, int32_t daz, int16_t daang, int32_t dahoriz, int16_t dawall,
    int16_t dasector, int32_t *tposx, int32_t *tposy, int16_t *tang)
{
    (void)daz; (void)dahoriz; (void)dawall; (void)dasector;
    *tposx = dax; *tposy = day; *tang = daang;
}
void completemirror(void) { }
void printext256(int32_t xpos, int32_t ypos, int16_t col, int16_t backcol, const char *name, char fontsize)
{ (void)xpos; (void)ypos; (void)col; (void)backcol; (void)name; (void)fontsize; }
void makepalookup(int32_t palnum, uint8_t *remapbuf, int8_t r, int8_t g, int8_t b, uint8_t dastat)
{ (void)palnum; (void)remapbuf; (void)r; (void)g; (void)b; (void)dastat; }
void setbrightness(int8_t dabrightness, uint8_t *dapal, char noapply) { (void)dabrightness; (void)dapal; (void)noapply; }
void COVERsetbrightness(int bright, unsigned char *pal) { (void)bright; (void)pal; }
void SetFadeAmt(PLAYERp pp, short damage, unsigned char startcolor) { (void)pp; (void)damage; (void)startcolor; }
void DoPaletteFlash(PLAYERp pp) { (void)pp; }
void loadtile(int16_t tilenume) { (void)tilenume; }
void allocache(void **newhandle, int32_t newbytes, uint8_t *newlockptr) { (void)newbytes; (void)newlockptr; *newhandle = NULL; }
int setgamemode(char davidoption, int32_t daxdim, int32_t daydim, int32_t dabpp)
{ (void)davidoption; (void)daxdim; (void)daydim; (void)dabpp; return 0; }
void screencapture(const char *filename, char inverseit) { (void)filename; (void)inverseit; }
void clearbufbyte(void *d, int32_t c, int32_t a)
{
    uint8_t *p = d;
    int32_t i;

    for (i = 0; i < c; i++)
        p[i] = (uint8_t)(a >> ((i & 3) * 8));
}
void VideoRestart(void) { }
void drawoverheadmap(int cposx, int cposy, int czoom, short cang) { (void)cposx; (void)cposy; (void)czoom; (void)cang; }

/* ---- 3.2 Front end, menus, messages (engine/ui, eng_msg; S14) ---- */
BOOL UsingMenus, MenuInputMode, ForceMenus, SpriteInfo;
short QuickLoadNum = -1;
short TimeLimitTable[9];
char CommPlayerName[32];
void MNU_DrawMenu(void) { }
void MNU_DrawSmallString(short x, short y, const char *string, short shade, short pal)
{ (void)x; (void)y; (void)string; (void)shade; (void)pal; }
void MNU_MeasureSmallString(const char *string, short *w, short *h) { (void)string; *w = 0; *h = 0; }
void MNU_MeasureString(const char *string, short *w, short *h) { (void)string; *w = 0; *h = 0; }
VOID ResetMenuInput(VOID) { }
VOID StatScreen(PLAYERp mpp) { (void)mpp; }
void TerminateGame(void) { sys_error("sw: TerminateGame"); }
void CON_Message(const char *message, ...) { (void)message; }
void CON_ConMessage(const char *message, ...) { (void)message; }
VOID InitRunLevel(VOID) { }
VOID RunLevel(VOID) { }
VOID MenuLevel(VOID) { }

/* ---- 3.3 Demos and the PC sync check (not ported) ---- */
BOOL DemoMode, DemoDone, DemoEdit, DemoInitOnce, DemoPlaying, DemoRecording, DemoDebugMode;
char DemoFileName[16], DemoLevelName[16];
SW_PACKET DemoBuffer[DEMO_BUFFER_MAX];
int DemoRecCnt;
short DemoDebugBufferMax;
void DemoDebugWrite(void) { }
void DemoPlayBack(void) { }
void DemoPlaySetup(void) { }
void DemoTerm(void) { }
void DemoWriteBuffer(void) { }
short NumSyncBytes = 1;
CHAR sync_first[MAXSYNCBYTES][60];
int sync_found, syncstate;
void getsyncstat(void) { }
void SyncStatMessage(void) { }
void GetSyncInfoFromPacket(BYTEp packbuf, int packbufleng, int *j, int otherconnectindex)
{ (void)packbuf; (void)packbufleng; (void)j; (void)otherconnectindex; }

/* ---- 3.4 Input (game_input_t, b64game.c; S12) ---- */
volatile uint8_t KB_KeyDown[256];
volatile uint8_t KB_LastScan;
int32_t CONTROL_ButtonState1, CONTROL_ButtonState2, CONTROL_ButtonHeldState1, CONTROL_ButtonHeldState2;
void getinput(SW_PACKET *loc) { memset(loc, 0, sizeof(*loc)); }
int CONTROL_GetInput(void) { return 0; }
int32_t quitevent;
int handleevents(void) { return 0; }

/* ---- 3.5 Sound, music, RTS (b64/snd.h; S10, S11) ---- */
int MUSIC_ErrorCode;
int NumVoices = 8, NumChannels = 2, NumBits = 16, MixRate = 22050, MusicDevice, FXDevice;
void *MusicParams;
unsigned char lumplockbyte[1];
char cachedebug;
int FX_SoundActive(void) { return 0; }
int FX_StopSound(void) { return 0; }
int FX_StopAllSounds(void) { return 0; }
int FX_SetVolume(void) { return 0; }
int FX_GetVolume(void) { return 0; }
int FX_SetPan(void) { return 0; }
int FX_SetPitch(void) { return 0; }
int FX_SetReverb(void) { return 0; }
int FX_SetReverseStereo(void) { return 0; }
int FX_GetReverseStereo(void) { return 0; }
int FX_Pan3D(void) { return 0; }
int FX_PlayAuto(void) { return -1; }
int FX_PlayAuto3D(void) { return -1; }
int FX_PlayLoopedAuto(void) { return -1; }
int FX_PlayVOC(void) { return -1; }
int FX_SetCallBack(void) { return 0; }
int FX_SoundsPlaying(void) { return 0; }
int FX_PauseSound(void) { return 0; }
int FX_Init(void) { return FX_Error; }
int FX_Shutdown(void) { return 0; }
const char *FX_ErrorString(void) { return "no sound"; }
const char *FX_GetCurrentDriverName(void) { return "none"; }
int MUSIC_Init(void) { return MUSIC_Error; }
int MUSIC_Shutdown(void) { return 0; }
int MUSIC_PlaySong(void) { return MUSIC_Error; }
int MUSIC_StopSong(void) { return 0; }
int MUSIC_SetVolume(void) { return 0; }
int MUSIC_Pause(void) { return 0; }
int MUSIC_Continue(void) { return 0; }
int MUSIC_SongPlaying(void) { return 0; }
int MUSIC_RegisterTimbreBank(void) { return 0; }
const char *MUSIC_ErrorString(void) { return "no music"; }
const char *MUSIC_GetCurrentDriverName(void) { return "none"; }
int CD_Init(void) { return -1; }
int CD_Shutdown(void) { return 0; }
int CD_Play(void) { return -1; }
int CD_Stop(void) { return 0; }
int CD_Pause(void) { return 0; }
int CD_SetVolume(void) { return 0; }
int CD_IsPlaying(void) { return 0; }
int CD_GetCurrentDriver(void) { return 0; }
const char *CD_ErrorString(void) { return "no cd"; }
void *RTS_GetSound(int32 lump) { (void)lump; return NULL; }
int32 RTS_NumSounds(void) { return 0; }
int32 RTS_SoundLength(int32 lump) { (void)lump; return 0; }

/* ---- 3.6 Files (eng_res; S13) ---- */
int kopen4load(const char *filename, char searchfirst) { (void)filename; (void)searchfirst; return -1; }
int32_t kread(int handle, void *buffer, int32_t leng) { (void)handle; (void)buffer; (void)leng; return 0; }
int32_t klseek(int handle, int32_t offset, int whence) { (void)handle; (void)offset; (void)whence; return -1; }
int32_t kfilelength(int handle) { (void)handle; return 0; }
void kclose(int handle) { (void)handle; }

/* ---- 3.7 Network transport and logging (engine/net; S15) ---- */
int32_t netsuccess, networkmode;
void sendpacket(int other, uint8_t *bufptr, int messleng) { (void)other; (void)bufptr; (void)messleng; }
int getpacket(int *other, uint8_t *bufptr) { (void)other; (void)bufptr; return 0; }
void flushpackets(void) { }
void sampletimer(void) { }
void buildprintf(const char *fmt, ...) { (void)fmt; }
void buildputs(const char *s) { (void)s; }
void debugprintf(const char *fmt, ...) { (void)fmt; }
