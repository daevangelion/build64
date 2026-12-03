/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/sfx.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "player.h"
#include "sfx.h"

/* The reference's voice bookkeeping (which sprite a voice follows, its
 * channel, its effect) on the engine's sound service (b64/snd.h, agreed with
 * Audio). The engine mixes: Bonkle[i]'s voice is owner kSndOwnerBonkle+i,
 * placed with ENG_SND_3D, and the engine recomputes its volume and pan from
 * the listener every tick (src-sound.md section 3, the reference's
 * Calc3DValues). Left to the engine or out: the ear model (phase, Doppler
 * pitch of the two ears), the left/right voice pair, resource locks, the
 * sector of a positional sound. Nothing here is simulation state and nothing
 * draws from wrand. */

/* Requests the engine has no service for (reverb, M4), counted. */
uint32_t gSndRequests;

BONKLE Bonkle[256];
/* The reference's sfxInit (at boot): BonkleCache[i] = &Bonkle[i]. */
#define BONKLE4(n) &Bonkle[n], &Bonkle[(n)+1], &Bonkle[(n)+2], &Bonkle[(n)+3]
#define BONKLE16(n) BONKLE4(n), BONKLE4((n)+4), BONKLE4((n)+8), BONKLE4((n)+12)
#define BONKLE64(n) BONKLE16(n), BONKLE16((n)+16), BONKLE16((n)+32), BONKLE16((n)+48)
BONKLE *BonkleCache[256] = { BONKLE64(0), BONKLE64(64), BONKLE64(128), BONKLE64(192) };

int nBonkles;

static uint32_t sfxOwner(const BONKLE *pBonkle)
{
    return kSndOwnerBonkle+(uint32_t)(pBonkle-Bonkle);
}

void sfxPlay3DSoundXYZ(int x, int y, int z, int soundId, int nSector)
{
    UNREFERENCED_PARAMETER(nSector);
    if (soundId < 0) return;

    if (eng_snd_sample_bytes(soundId) < 0) return;

    if (nBonkles >= 256)
        return;
    BONKLE *pBonkle = BonkleCache[nBonkles++];
    pBonkle->pSndSpr = NULL;
    pBonkle->sfxId = soundId;
    eng_snd_play(soundId, sfxOwner(pBonkle), x, y, z, 0, 0, ENG_SND_3D);
}

/* sfxPlay3DSound and sfxPlay3DSoundCP: the reference's two copies of one
 * body; pitch_q16 and volume as eng_snd_play takes them. */
static BONKLE *sfxPlay3DSoundBody(spritetype *pSprite, int soundId, int chanId, int nFlags, int pitch_q16, int volume)
{
    BONKLE *pBonkle = NULL;
    if (chanId >= 0)
    {
        int i;
        for (i = 0; i < nBonkles; i++)
        {
            pBonkle = BonkleCache[i];
            if (pBonkle->chanId == chanId && (pBonkle->pSndSpr == pSprite || (nFlags & 1) != 0))
            {
                if ((nFlags & 4) != 0 && pBonkle->chanId == chanId)
                    return NULL;
                if ((nFlags & 2) != 0 && pBonkle->sfxId == soundId)
                    return NULL;
                if (eng_snd_playing(sfxOwner(pBonkle)))
                    eng_snd_stop(sfxOwner(pBonkle));
                break;
            }
        }
        if (i == nBonkles)
        {
            if (nBonkles >= 256)
                return NULL;
            pBonkle = BonkleCache[nBonkles++];
        }
        pBonkle->pSndSpr = !(nFlags & 8) ? pSprite : NULL;
        pBonkle->chanId = chanId;
    }
    else
    {
        if (nBonkles >= 256)
            return NULL;
        pBonkle = BonkleCache[nBonkles++];
        pBonkle->pSndSpr = NULL;
    }
    pBonkle->sfxId = soundId;
    /* The record's loopStart only for a sound on a channel. */
    eng_snd_play(soundId, sfxOwner(pBonkle), pSprite->x, pSprite->y, pSprite->z, volume, pitch_q16,
                 chanId < 0 ? ENG_SND_3D : ENG_SND_3D|ENG_SND_LOOP);
    return pBonkle;
}

void sfxPlay3DSound(spritetype *pSprite, int soundId, int chanId, int nFlags)
{
    if (!pSprite)
        return;
    if (soundId < 0)
        return;
    /* The effect, its RAW, and a RAW size above 0. */
    if (eng_snd_sample_bytes(soundId) <= 0)
        return;
    sfxPlay3DSoundBody(pSprite, soundId, chanId, nFlags, 0, 0);
}

// by NoOne: same as previous, but allows to set custom pitch for sound AND volume.
/* The reference subtracts QRandom(pEffect->pitchRange) (the view-only
 * generator) from a caller's pitch; the engine's effect table has no
 * pitchRange (n64-snd.md section 2), so the spread is not applied. */
void sfxPlay3DSoundCP(spritetype* pSprite, int soundId, int chanId, int nFlags, int pitch, int volume)
{
    if (!pSprite || soundId < 0) return;
    if (eng_snd_sample_bytes(soundId) <= 0) return;

    /* pitch: 16.16 of the record's base rate, 0 = the record's own. */
    if (pitch <= 0) pitch = 0;

    /* volume: 0 = the record's relVol, -1 = silent, else relVol scale. */
    BONKLE *pBonkle = sfxPlay3DSoundBody(pSprite, soundId, chanId, nFlags, pitch, volume == -1 ? 0 : volume);
    if (pBonkle && volume == -1)
        eng_snd_set_volume(sfxOwner(pBonkle), 0);
}

static void sfxKillSoundInternal(int i)
{
    BONKLE *pBonkle = BonkleCache[i];
    if (eng_snd_playing(sfxOwner(pBonkle)))
        eng_snd_stop(sfxOwner(pBonkle));
    BonkleCache[i] = BonkleCache[--nBonkles];
    BonkleCache[nBonkles] = pBonkle;
}

void sfxKill3DSound(spritetype *pSprite, int chanId, int soundId)
{
    if (!pSprite)
        return;
    for (int i = nBonkles - 1; i >= 0; i--)
    {
        BONKLE *pBonkle = BonkleCache[i];
        if (pBonkle->pSndSpr == pSprite && (chanId < 0 || chanId == pBonkle->chanId) && (soundId < 0 || soundId == pBonkle->sfxId))
        {
            sfxKillSoundInternal(i);
            break;
        }
    }
}

UNIT_CODE(gstart) void sfxKillAllSounds(void)
{
    for (int i = nBonkles - 1; i >= 0; i--)
    {
        sfxKillSoundInternal(i);
    }
}

void sfxKillSpriteSounds(spritetype *pSprite)
{
    if (!pSprite)
        return;
    for (int i = nBonkles - 1; i >= 0; i--)
    {
        BONKLE *pBonkle = BonkleCache[i];
        if (pBonkle->pSndSpr == pSprite)
        {
            sfxKillSoundInternal(i);
        }
    }
}

/* The ears' position: the listener (the engine pans by the listener's
 * angle; the ear velocity fed only the Doppler pitch). M7: every local
 * player is a listener (eng_snd_listeners: a voice takes the nearest). */
static void sfxUpdateListenerPos(void)
{
    int32_t xyza[kMaxPlayers][4];
    int nCount = 0;
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
    {
        spritetype *pSprite = gPlayer[i].pSprite;
        if (!pSprite) // not started yet (StartLevel starts the players in turn)
            continue;
        xyza[nCount][0] = pSprite->x;
        xyza[nCount][1] = pSprite->y;
        xyza[nCount][2] = pSprite->z;
        xyza[nCount][3] = pSprite->ang;
        nCount++;
    }
    eng_snd_listeners((const int32_t (*)[4])xyza, nCount);
}

void sfxCorrectListenerPos(void)
{
    sfxUpdateListenerPos();
}

void sfxResetListener(void)
{
    sfxUpdateListenerPos(); // update ear position
}

void sfxUpdate3DSounds(void)
{
    sfxUpdateListenerPos();
    for (int i = nBonkles - 1; i >= 0; i--)
    {
        BONKLE *pBonkle = BonkleCache[i];
        if (eng_snd_playing(sfxOwner(pBonkle)))
        {
            if (pBonkle->pSndSpr)
                eng_snd_move(sfxOwner(pBonkle), pBonkle->pSndSpr->x, pBonkle->pSndSpr->y, pBonkle->pSndSpr->z);
        }
        else
        {
            BonkleCache[i] = BonkleCache[--nBonkles];
            BonkleCache[nBonkles] = pBonkle;
        }
    }
}

/* Reverb: no engine service in M4 (PORT.md section 2); counted. */
void sfxSetReverb(bool toggle)
{
    UNREFERENCED_PARAMETER(toggle);
    gSndRequests++;
}

void sfxSetReverb2(bool toggle)
{
    UNREFERENCED_PARAMETER(toggle);
    gSndRequests++;
}
