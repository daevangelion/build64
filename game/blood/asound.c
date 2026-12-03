/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/asound.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "actor.h"
#include "asound.h"
#include "db.h"
#include "player.h"
#include "sfx.h"
#include "view.h"

#define kMaxAmbChannel 64

/* The reference's channel holds a voice handle (at0) and the locked sample;
 * the voice is the engine's, owner kSndOwnerAmbient+channel, non-positional:
 * ENG_SND_RAWVOL (the reference hands at4 to the mixer as the final gain),
 * ENG_SND_LOOPALL (the reference loops the whole sample, 0..size-1). */
typedef struct AMB_CHANNEL
{
    int at4;  // volume this tick
    int at8;  // sound id
    int at14; // sample bytes
    char bActive;
} AMB_CHANNEL;

static AMB_CHANNEL ambChannels[kMaxAmbChannel];
static int nAmbChannels = 0;

void ambProcess(void)
{
    for (int nSprite = headspritestat[kStatAmbience]; nSprite >= 0; nSprite = nextspritestat[nSprite])
    {
        spritetype *pSprite = &sprite[nSprite];
        if (pSprite->owner < 0 || pSprite->owner >= kMaxAmbChannel)
            continue;
        int nXSprite = pSprite->extra;
        if (nXSprite > 0 && nXSprite < kMaxXSprites)
        {
            XSPRITE *pXSprite = &xsprite[nXSprite];
            if (pXSprite->state)
            {
                /* M7: the loudest over the local players (the reference's
                 * one listener, gMe). With the outer radius beyond the inner
                 * one (data2 > data1) the volume does not rise with the
                 * distance: vs >= 0 (data4 and busy are unsigned), so
                 * -vs*(nDist-data1) falls as nDist grows, a truncating
                 * division by a positive divisor keeps that order and
                 * ClipRange is monotone; ksqrt does not fall as its unsigned
                 * argument grows (build-math.md#ksqrt: T rises within a band
                 * of k and T(4095) >> (10-k) <= T(1024) >> (9-k) across one).
                 * So the loudest is the nearest player's: the smallest
                 * unsigned sum of squares, one root and one division per
                 * generator (vs = 0: silent). Otherwise every player's
                 * volume as before. */
                int vs = ClipHigh(mulscale16(pXSprite->data4, pXSprite->busy), 127);
                int t = 0;
                if (pXSprite->data2 > pXSprite->data1)
                {
                    if (vs > 0)
                    {
                        uint32_t nNear = UINT32_MAX;
                        for (int p = connecthead; p >= 0; p = connectpoint2[p])
                        {
                            spritetype *pEar = gPlayer[p].pSprite;
                            int dx = (pSprite->x-pEar->x)>>4;
                            int dy = (pSprite->y-pEar->y)>>4;
                            int dz = (pSprite->z-pEar->z)>>8;
                            uint32_t nSum = (uint32_t)(dx*dx+dy*dy+dz*dz);
                            if (nSum < nNear)
                                nNear = nSum;
                        }
                        t = ClipRange(scale5(ksqrt(nNear), pXSprite->data1, pXSprite->data2, vs, 0), 0, vs);
                    }
                }
                else
                    for (int p = connecthead; p >= 0; p = connectpoint2[p])
                    {
                        spritetype *pEar = gPlayer[p].pSprite;
                        int dx = pSprite->x-pEar->x;
                        int dy = pSprite->y-pEar->y;
                        int dz = pSprite->z-pEar->z;
                        dx >>= 4;
                        dy >>= 4;
                        dz >>= 8;
                        int nDist = ksqrt(dx*dx+dy*dy+dz*dz);
                        int tp = ClipRange(scale5(nDist, pXSprite->data1, pXSprite->data1+NonZeroDivisor(pXSprite->data2-pXSprite->data1, "ambient radii"), vs, 0), 0, vs);
                        if (p == connecthead || tp > t)
                            t = tp;
                    }
                ambChannels[pSprite->owner].at4 += t;
                ambChannels[pSprite->owner].bActive |= !!t;
            }
        }
    }
    AMB_CHANNEL *pChannel = ambChannels;
    for (int i = 0; i < nAmbChannels; i++, pChannel++)
    {
        if (!pChannel->bActive)
            continue;
        uint32_t nOwner = kSndOwnerAmbient+(uint32_t)i;
        if (eng_snd_playing(nOwner))
            eng_snd_set_volume(nOwner, pChannel->at4);
        /* Started when audible (the reference also starts one at volume 0,
         * which would hold an engine voice in silence). */
        else if (pChannel->at4 > 0)
            eng_snd_play(pChannel->at8, nOwner, 0, 0, 0, pChannel->at4, 0, ENG_SND_LOOPALL|ENG_SND_RAWVOL);
        pChannel->at4 = 0;
    }
}

UNIT_CODE(gstart) void ambKillAll(void)
{
    for (int i = 0; i < nAmbChannels; i++)
    {
        uint32_t nOwner = kSndOwnerAmbient+(uint32_t)i;
        if (eng_snd_playing(nOwner))
            eng_snd_stop(nOwner);
    }
    nAmbChannels = 0;
}

UNIT_CODE(gstart) void ambInit(void)
{
    ambKillAll();
    memset(ambChannels, 0, sizeof(ambChannels));
    for (int nSprite = headspritestat[kStatAmbience]; nSprite >= 0; nSprite = nextspritestat[nSprite]) {
        if (sprite[nSprite].extra <= 0 || sprite[nSprite].extra >= kMaxXSprites) continue;

        XSPRITE *pXSprite = &xsprite[sprite[nSprite].extra];
        if (pXSprite->data1 >= pXSprite->data2) continue;

        int i; AMB_CHANNEL *pChannel = ambChannels;
        for (i = 0; i < nAmbChannels; i++, pChannel++)
            if (pXSprite->data3 == pChannel->at8) break;

        if (i == nAmbChannels) {

            if (i >= kMaxAmbChannel) {
                sprite[nSprite].owner = -1;
                continue;
            }

            int nSFX = pXSprite->data3;
            /* The reference looks up the effect, then its sample, and
             * gives up on the generator when either is missing. */
            int nBytes = eng_snd_sample_bytes(nSFX);
            if (nBytes < 0) {
                viewSetSystemMessage("Missing sound #%d used in ambient sound generator #%d\n", nSFX, nSprite);
                actPostSprite(nSprite, kStatDecoration);
                continue;
            }

            if (nBytes > 0) {
                pChannel->at14 = nBytes;
                pChannel->at8 = nSFX;
                nAmbChannels++;
            }

        }

        sprite[nSprite].owner = i;
    }
}
