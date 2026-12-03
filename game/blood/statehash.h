/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/loadsave.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_STATEHASH_H
#define BLOOD_STATEHASH_H
#include "common_game.h"
#include "eventq.h"

/* What the state hash reads from the modules that keep their state static. */
int seqActiveCount(void);
uint32_t evQueueCount(void);
/* The i-th pending event in leaving order (0 = next). Sorts the queue in
 * place; the order of equal-priority events is kept. */
void evQueueItem(uint32_t i, uint32_t *pTime, EVENT *pEvent);
#endif
