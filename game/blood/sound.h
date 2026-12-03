/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/sound.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_SOUND_H
#define BLOOD_SOUND_H
#include "common_game.h"

/* Non-positional samples and music (sound.c). The reference's by-name
 * sndStartSample(const char *, ...) has no callers in the port and no
 * engine service (effects are played by id). */
void sndFadeSong(int nTime);
void sndStopSong(void);
/* defaults: nChannel = -1, bLoop = false */
void sndStartSample(unsigned int nSound, int nVolume, int nChannel, bool bLoop);
void sndKillAllSounds(void);
void sndProcess(void);
#endif
