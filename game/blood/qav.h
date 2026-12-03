/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/qav.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_QAV_H
#define BLOOD_QAV_H
#include "common_game.h"

#define kQavOrientationLeft 16384
#define kQavOrientationQ16 32768

// by NoOne: add sound flags
enum
{
    kFlagSoundKill = 0x01, // mute QAV sounds of same priority
    kFlagSoundKillAll = 0x02, //  mute all QAV sounds

};

/* The simulation's view of a weapon animation: the reference's QAV header
 * members it reads, and the frame records (ENG_RES_QAVSIM: 12 source bytes
 * per frame: i32 callback id, i32 sound, u8 priority, u8 sound flags, u8
 * sound range, u8 reserved; little-endian). The tile layers are the 2D
 * side's: qavDraw reads them from the full source file (ENG_RES_QAV,
 * resource `id`) per drawn frame. */
typedef struct QAV
{
    int nFrames; // 8
    int ticksPerFrame; // C
    int at10; // 10
    int x; // 14
    int y; // 18
    int nSprite; // 1c
    int id; /* resource id (the source has none) */
    const uint8_t *frames;
} QAV;

/* Fills *pQAV from resource `id`; false when there is none. */
bool qavLoad(QAV *pQAV, int id);
/* The reference's QAV::Draw (its uniqid argument only fed the hardware
 * renderer's interpolation and is not kept). */
void qavDraw(QAV *pQAV, int ticks, int stat, int shade, int palnum);
/* The reference's QAV::Play. */
void qavPlay(QAV *pQAV, int start, int end, int nCallback, void *pData);
/* The reference's QAV::Precache: a tile hint for every layer's tile. */
void qavPrecache(QAV *pQAV);
/* The reference's qavRegisterClient list, fixed at build time (weapon.c). */
extern void (*const qavClientCallback[])(int, void *);
#endif
