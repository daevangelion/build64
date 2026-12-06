/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/sound.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "sfx.h"
#include "sound.h"

/* The reference's sample channels on the engine's sound service (b64/snd.h):
 * Channel[i]'s voice is owner kSndOwnerChannel+i, non-positional; the engine
 * applies the reference's volume rule (relVol scale, times 80, clamped to
 * 255) and the record's rate and loop. The device, song files and resource
 * locks are the engine's. */
#define kChannelMax 32

/* hVoice is the engine's voice of the channel's owner tag; at4 (loop and
 * disk-file flags) is not needed: eng_snd_stop ends a loop too. */
typedef struct SAMPLE2D
{
    bool at5; // a sample is attached
} SAMPLE2D;

static SAMPLE2D Channel[kChannelMax];

static uint32_t sndOwner(const SAMPLE2D *pChannel)
{
    return kSndOwnerChannel+(uint32_t)(pChannel-Channel);
}

static SAMPLE2D * FindChannel(void)
{
    for (int i = kChannelMax - 1; i >= 0; i--)
        if (Channel[i].at5 == 0) return &Channel[i];
    eng_log("No free channel available for sample");
    return NULL;
}

/* Music: the level's CD track or song (levelTryPlayMusic); track 0 stops
 * either. */
void sndFadeSong(int nTime)
{
    UNREFERENCED_PARAMETER(nTime);
    eng_snd_music(0, 0);
}

void sndStopSong(void)
{
    eng_snd_music(0, 0);
}

static void sndKillSound(SAMPLE2D *pChannel)
{
    eng_snd_stop(sndOwner(pChannel));
}

void sndStartSample(unsigned int nSound, int nVolume, int nChannel, bool bLoop)
{
    dassert(nChannel >= -1 && nChannel < kChannelMax);
    /* The effect and its RAW (the reference looks the RAW up after taking
     * the channel). */
    int nSize = eng_snd_sample_bytes((int32_t)nSound);
    if (nSize < 0)
        return;
    SAMPLE2D *pChannel;
    if (nChannel == -1)
        pChannel = FindChannel();
    else
        pChannel = &Channel[nChannel];
    /* The reference uses the NULL channel; a full table drops the sample. */
    if (!pChannel)
        return;
    if (eng_snd_playing(sndOwner(pChannel)))
        sndKillSound(pChannel);
    pChannel->at5 = true;
    if (nSize <= 0)
        return;
    if (nChannel < 0)
        bLoop = false;
    /* nVolume < 0: the record's relVol (eng_snd_play volume 0). */
    eng_snd_play((int32_t)nSound, sndOwner(pChannel), 0, 0, 0, nVolume < 0 ? 0 : nVolume, 0, bLoop ? ENG_SND_LOOP : 0);
    if (nVolume == 0)
        eng_snd_set_volume(sndOwner(pChannel), 0);
}

void sndKillAllSounds(void)
{
    for (int i = 0; i < kChannelMax; i++)
    {
        SAMPLE2D *pChannel = &Channel[i];
        if (eng_snd_playing(sndOwner(pChannel)))
            sndKillSound(pChannel);
        pChannel->at5 = false;
    }
}

void sndProcess(void)
{
    for (int i = 0; i < kChannelMax; i++)
    {
        if (Channel[i].at5 && !eng_snd_playing(sndOwner(&Channel[i])))
            Channel[i].at5 = false;
    }
}
