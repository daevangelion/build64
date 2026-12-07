/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Duke Nukem 3D src at 55c5f95 (the port's own glue); see game/duke/LICENSE. */
/* The sound, music, input, console and script libraries the original was
 * linked with, as far as the ported game code calls them. Stubs (stubs.c,
 * PORT.md section 3): sound goes to b64/snd.h through sounds.c, input
 * arrives as game_input_t, the front end and console are the engine's.
 * Declared without prototypes where only the call sites define the
 * arguments. */
#ifndef DUKE_DUKELIB_H
#define DUKE_DUKELIB_H
#include <stdint.h>

enum { FX_Warning = -2, FX_Error = -1, FX_Ok = 0 };
enum { MUSIC_Warning = -2, MUSIC_Error = -1, MUSIC_Ok = 0 };
enum { MUSIC_PlayOnce = 0, MUSIC_LoopSong = 1 };
/* The configuration's devices and volumes (config.c): no PC device. */
extern int32_t FXDevice, MusicDevice, FXVolume, MusicVolume, NumVoices, NumChannels, NumBits, MixRate;
extern int32_t SoundToggle, MusicToggle, VoiceToggle, AmbienceToggle, ReverseStereo;
#define strlwr Bstrlwr
enum { NumSoundCards = 0, SoundBlaster = 1 };
#define FX_MUSIC_PRIORITY 0x7fffffff
int FX_StopSound();
int FX_StopAllSounds();
int FX_SetReverb();
int FX_SetReverbDelay();
int FX_PlayAuto3D();
int FX_PlayLoopedAuto();
int FX_PlayAuto();
int FX_Pan3D();
int FX_SoundActive();
int FX_VoiceAvailable();
int FX_PauseSound();
int FX_SetVolume();
int FX_SetReverseStereo();
int FX_Init();
int FX_Shutdown();
int FX_SetCallBack();
const char *FX_ErrorString();
int MUSIC_Init();
int MUSIC_Shutdown();
int MUSIC_SetVolume();
int MUSIC_Pause();
int MUSIC_Continue();
int MUSIC_StopSong();
int MUSIC_PlaySong();
const char *MUSIC_ErrorString();
int MUSIC_RegisterTimbreBank();
/* The sound layer (sounds.c, docs/specs/duke-audio.md 1.4): once per tick
 * at the end of game_tick; it reads the simulation and writes none of it. */
void duke_snd_tick(void);

/* Input (control.h, keyboard.h, mouse.h): no PC input on build64. */
typedef struct { int32_t dx, dy, dz, dyaw, dpitch, droll; } ControlInfo;
typedef struct { int32_t dir, button0, button1; } UserInput;
extern int32_t CONTROL_ButtonState, CONTROL_ButtonHeldState;
#define BUTTON(x) 0
#define BUTTONHELD(x) 0
int CONTROL_ClearButton();
int CONTROL_GetInput();
int CONTROL_GetUserInput();
int CONTROL_ClearUserInput();
int CONTROL_DefineFlag();
extern volatile uint8_t KB_KeyDown[256];
extern volatile uint8_t KB_LastScan;
/* The scan codes the ported code still names (keyboard.h); no key is ever
 * down on build64. */
enum { sc_Escape = 0x01, sc_Space = 0x39, sc_Pause = 0x59 };
#define KB_KeyPressed(scan) (KB_KeyDown[(scan)] != 0)
#define KB_ClearKeyDown(scan) (KB_KeyDown[(scan)] = 0)
int KB_ClearKeysDown();
int KB_FlushKeyboardQueue();
int KB_FlushKeyBoardQueue();
int KB_KeyWaiting();
int KB_Getch();
int KB_ClearLastScanCode();
int KB_GetLastScanCode();
int OSD_Printf();
int OSD_DispatchQueued();
#endif
