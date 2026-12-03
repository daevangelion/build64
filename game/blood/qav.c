/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/qav.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "qav.h"
#include "sfx.h"
#include "sound.h"
#include "tile.h"
#include "viewhud.h"

static int qavLE32(const uint8_t *p) { return (int)((uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24)); }

/* The simulation part of a QAV resource: the 36-byte source header (frame
 * count at 8, ticks per frame at 12, duration at 16), then 12 bytes per
 * frame (PORT.md section 2). */
bool qavLoad(QAV *pQAV, int id)
{
    uint32_t nSize;
    const uint8_t *pData = eng_res(ENG_RES_QAVSIM, id, &nSize);
    if (!pData)
        return false;
    pQAV->nFrames = qavLE32(pData+8);
    pQAV->ticksPerFrame = qavLE32(pData+12);
    pQAV->at10 = qavLE32(pData+16);
    pQAV->nSprite = -1;
    pQAV->id = id;
    pQAV->frames = pData+36;
    if (pQAV->nFrames < 0 || nSize != 36u+12u*(uint32_t)pQAV->nFrames)
        ThrowError("Invalid QAV %d", id);
    return true;
}

typedef struct SOUNDINFO
{
    int sound;
    unsigned char priority;
    unsigned char sndFlags; // (by NoOne) Various sound flags
    unsigned char sndRange; // (by NoOne) Random sound range
} SOUNDINFO;

static SOUNDINFO qavSound(const QAV *pQAV, int nFrame)
{
    const uint8_t *p = pQAV->frames+12*nFrame;
    SOUNDINFO sound;
    sound.sound = qavLE32(p+4);
    sound.priority = p[8];
    sound.sndFlags = p[9];
    sound.sndRange = p[10];
    return sound;
}

/* A frame's tile layer, decoded from the full source file: frames start at
 * byte 36, 204 bytes each (12 bytes of callback and sound, then 8 layers of
 * 24 bytes: i32 picnum, x, y, z, stat, i8 shade, u8 palnum, u16 angle;
 * little-endian). */
typedef struct TILE_FRAME
{
    int picnum;
    int x;
    int y;
    int z;
    int stat;
    signed char shade;
    char palnum;
    unsigned short angle;
} TILE_FRAME;

/* Reads the 8 layers of frame nFrame into pTiles. */
static void qavReadTiles(const QAV *pQAV, int nFrame, TILE_FRAME *pTiles)
{
    uint8_t buf[8*24];
    if (eng_res_read(ENG_RES_QAV, pQAV->id, 36u+204u*(uint32_t)nFrame+12u, buf, sizeof(buf)) != sizeof(buf))
        ThrowError("Invalid QAV %d", pQAV->id);
    for (int i = 0; i < 8; i++)
    {
        const uint8_t *p = buf+24*i;
        pTiles[i].picnum = qavLE32(p);
        pTiles[i].x = qavLE32(p+4);
        pTiles[i].y = qavLE32(p+8);
        pTiles[i].z = qavLE32(p+12);
        pTiles[i].stat = qavLE32(p+16);
        pTiles[i].shade = (signed char)p[20];
        pTiles[i].palnum = (char)p[21];
        pTiles[i].angle = (unsigned short)(p[22]|(p[23]<<8));
    }
}

/* The reference's guniqhudid bookkeeping (RS_LERP: the hardware renderer's
 * interpolation of HUD tiles) is not kept. The clip rectangle is the 3D
 * view window (windowxy1, windowxy2 = gViewX0, gViewY0, gViewX1, gViewY1). */
static void DrawFrame(int x, int y, TILE_FRAME *pTile, int stat, int shade, int palnum)
{
    stat |= pTile->stat;
    int angle = pTile->angle;
    if (stat & 0x100)
    {
        angle = (angle+1024)&2047;
        stat &= ~0x100;
        stat ^= 0x4;
    }

    if (stat & kQavOrientationLeft)
        stat |= 256;

    if (!(stat & kQavOrientationQ16))
    {
        x <<= 16;
        y <<= 16;
    }

    stat &= ~(kQavOrientationLeft | kQavOrientationQ16);
    if (palnum <= 0)
        palnum = pTile->palnum;
    viewRotateSprite(ENG_2D_VIEW, x + (pTile->x << 16), y + (pTile->y << 16), pTile->z, angle,
                     pTile->picnum, ClipRange(pTile->shade + shade, -128, 127), palnum, stat,
                     gViewX0, gViewY0, gViewX1, gViewY1, false);
}

void qavDraw(QAV *pQAV, int ticks, int stat, int shade, int palnum)
{
    TILE_FRAME tiles[8];
    dassert(pQAV->ticksPerFrame > 0);
    int nFrame = ticks / pQAV->ticksPerFrame;
    dassert(nFrame >= 0 && nFrame < pQAV->nFrames);
    qavReadTiles(pQAV, nFrame, tiles);
    for (int i = 0; i < 8; i++)
    {
        if (tiles[i].picnum > 0)
            DrawFrame(pQAV->x, pQAV->y, &tiles[i], stat, shade, palnum);
    }
}

void qavPlay(QAV *pQAV, int start, int end, int nCallback, void *pData)
{
    int const ticksPerFrame = pQAV->ticksPerFrame, nFrames = pQAV->nFrames, nSprite = pQAV->nSprite;
    dassert(ticksPerFrame > 0);
    int frame;
    int ticks;
    if (start < 0)
        frame = (start + 1) / ticksPerFrame;
    else
        frame = start / ticksPerFrame + 1;

    for (ticks = ticksPerFrame * frame; ticks <= end; frame++, ticks += ticksPerFrame)
    {
        if (frame >= 0 && frame < nFrames)
        {
            int const nCallbackId = qavLE32(pQAV->frames+12*frame);
            SOUNDINFO sound1 = qavSound(pQAV, frame);
            SOUNDINFO *pSound = &sound1;

            // by NoOne: handle Sound kill flags
            if (pSound->sndFlags > 0 && pSound->sndFlags <= kFlagSoundKillAll) {
                for (int i = 0; i < nFrames; i++) {
                    SOUNDINFO sound2 = qavSound(pQAV, i);
                    SOUNDINFO* pSound2 = &sound2;
                    if (pSound2->sound != 0) {
                        if (pSound->sndFlags != kFlagSoundKillAll && pSound2->priority != pSound->priority) continue;
                        else if (nSprite >= 0) {
                            // We need stop all sounds in a range
                            for (int a = 0; a <= pSound2->sndRange; a++)
                                sfxKill3DSound(&sprite[nSprite], -1, pSound2->sound + a);
                        } else {
                            sndKillAllSounds();
                        }
                    }
                }
            }

            if (pSound->sound > 0) {
                int sound = pSound->sound;

                // by NoOne: add random rage sound feature
                if (pSound->sndRange > 0)
                    sound += Random((pSound->sndRange == 1) ? 2 : pSound->sndRange);

                if (nSprite == -1) sndStartSample(sound, -1, -1, false);
                else sfxPlay3DSound(&sprite[nSprite], sound, 16+pSound->priority, 6);
            }

            if (nCallbackId > 0 && nCallback != -1) {
                qavClientCallback[nCallback](nCallbackId, pData);
            }
        }
    }
}

/* QAV::Preload (tilePreloadTile at every StartQAV) is not ported: the
 * engine takes tile hints at map start only. */
UNIT_CODE(gstart) void qavPrecache(QAV *pQAV)
{
    TILE_FRAME tiles[8];
    for (int i = 0; i < pQAV->nFrames; i++)
    {
        qavReadTiles(pQAV, i, tiles);
        for (int j = 0; j < 8; j++)
        {
            if (tiles[j].picnum >= 0)
                tilePrecacheTile(tiles[j].picnum, 0);
        }
    }
}
