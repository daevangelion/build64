/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/sfx.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_SFX_H
#define BLOOD_SFX_H
#include "common_game.h"

/* A positional voice: the sprite it follows (NULL: none), its channel, its
 * effect. The engine holds the rest (position, volume, pitch). */
typedef struct BONKLE
{
    spritetype* pSndSpr;
    int sfxId;
    int chanId;
} BONKLE;

extern BONKLE Bonkle[256];
extern BONKLE* BonkleCache[256];
extern int nBonkles;

/* Engine voice owner tags (b64/snd.h): Bonkle[i] -> kSndOwnerBonkle+i,
 * sound.c's Channel[i] -> kSndOwnerChannel+i, asound.c's ambChannels[i] ->
 * kSndOwnerAmbient+i. */
enum { kSndOwnerBonkle = 1, kSndOwnerChannel = kSndOwnerBonkle+256, kSndOwnerAmbient = kSndOwnerChannel+32 };

/* The reference overloads sfxPlay3DSound:
 *   sfxPlay3DSound(x, y, z, soundId, nSector)           -> sfxPlay3DSoundXYZ
 *   sfxPlay3DSound(pSprite, soundId, chanId, nFlags)    -> sfxPlay3DSound */
void sfxPlay3DSoundXYZ(int x, int y, int z, int soundId, int nSector);
/* defaults: chanId = -1, nFlags = 0 */
void sfxPlay3DSound(spritetype *pSprite, int soundId, int chanId, int nFlags);
/* defaults: chanId = -1, nFlags = 0, pitch = 0, volume = 0 */
void sfxPlay3DSoundCP(spritetype* pSprite, int soundId, int chanId, int nFlags, int pitch, int volume);
/* defaults: chanId = -1, soundId = -1 */
void sfxKill3DSound(spritetype *pSprite, int chanId, int soundId);
void sfxKillAllSounds(void);
void sfxKillSpriteSounds(spritetype *pSprite);
void sfxCorrectListenerPos(void);
void sfxResetListener(void);
/* Once per tick, at the end of ProcessFrame (listener, attached voices). */
void sfxUpdate3DSounds(void);
void sfxSetReverb(bool toggle);
void sfxSetReverb2(bool toggle);
/* Sound requests the engine has no service for (reverb); not game state. */
extern uint32_t gSndRequests;
#endif
