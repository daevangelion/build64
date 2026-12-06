/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* The sound, music, input, console and script libraries the original was
 * linked with, as far as the game calls them. All stubs (stubs.c, PORT.md
 * section 3): sound goes to b64/snd.h, input arrives as game_input_t, the
 * front end and console are the engine's. Declared without prototypes
 * where only the call sites define the arguments. */
#ifndef SW_SWLIB_H
#define SW_SWLIB_H
#include <stdint.h>

enum { FX_Warning = -2, FX_Error = -1, FX_Ok = 0 };
enum { MUSIC_Warning = -2, MUSIC_Error = -1, MUSIC_Ok = 0 };
enum { CD_Ok = 0 };
enum { ASS_NoSound = 0, ASS_AutoDetect = -2 };
enum { MUSIC_PlayOnce = 0, MUSIC_LoopSong = 1 };
#define FX_MUSIC_PRIORITY 0x7fffffff
extern int MUSIC_ErrorCode;
/* The sound set-up of the original's configuration. */
extern int NumVoices, NumChannels, NumBits, MixRate, MusicDevice, FXDevice;
extern void *MusicParams;
int FX_SoundActive();
int FX_StopSound();
int FX_StopAllSounds();
int FX_SetVolume();
int FX_GetVolume();
int FX_SetPan();
int FX_SetPitch();
int FX_SetReverb();
int FX_SetReverseStereo();
int FX_GetReverseStereo();
int FX_Pan3D();
int FX_PlayAuto();
int FX_PlayAuto3D();
int FX_PlayLoopedAuto();
int FX_PlayVOC();
int FX_SetCallBack();
int FX_SoundsPlaying();
int FX_PauseSound();
int FX_Init();
int FX_Shutdown();
const char *FX_ErrorString();
const char *FX_GetCurrentDriverName();
int MUSIC_Init();
int MUSIC_Shutdown();
int MUSIC_PlaySong();
int MUSIC_StopSong();
int MUSIC_SetVolume();
int MUSIC_Pause();
int MUSIC_Continue();
int MUSIC_SongPlaying();
int MUSIC_RegisterTimbreBank();
const char *MUSIC_ErrorString();
const char *MUSIC_GetCurrentDriverName();
int CD_Init();
int CD_Shutdown();
int CD_Play();
int CD_Stop();
int CD_Pause();
int CD_SetVolume();
int CD_IsPlaying();
int CD_GetCurrentDriver();
const char *CD_ErrorString();

/* Input (control.h, keyboard.h). */
typedef struct { int32_t dx, dy, dz, dyaw, dpitch, droll; } ControlInfo;
extern int32_t CONTROL_ButtonState1, CONTROL_ButtonState2, CONTROL_ButtonHeldState1, CONTROL_ButtonHeldState2;
#define BUTTON(x) 0
#define BUTTONHELD(x) 0
int CONTROL_ClearButton();
int CONTROL_GetInput();
int CONTROL_GetUserInput();
int CONTROL_ClearUserInput();
int CONTROL_MapKey();
int CONTROL_MapButton();
int CONTROL_DefineFlag();
extern volatile uint8_t KB_KeyDown[256];
extern volatile uint8_t KB_LastScan;
#define KB_KeyPressed(scan) (KB_KeyDown[(scan)] != 0)
#define KB_ClearKeyDown(scan) (KB_KeyDown[(scan)] = 0)
int KB_ClearKeysDown();
int KB_FlushKeyboardQueue();
int KB_KeyWaiting();
int KB_Getch();
int KB_ClearLastScanCode();
int KB_GetLastScanCode();

/* Console and scripts. */
int OSD_Printf();
int OSD_DispatchQueued();
int OSD_RegisterFunction();
typedef struct scriptfile scriptfile;
scriptfile *scriptfile_fromfile();
int scriptfile_gettoken();
int scriptfile_getstring();
int scriptfile_getnumber();
int scriptfile_getbraces();
int scriptfile_getsymbol();
int scriptfile_getlinum();
int scriptfile_addsymbolvalue();
int scriptfile_clearsymbols();
int scriptfile_close();

/* Checksums (crc32.h). */
uint32_t crc32once(const uint8_t *data, uint32_t length);
#endif
