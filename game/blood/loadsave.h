/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/loadsave.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_LOADSAVE_H
#define BLOOD_LOADSAVE_H
#include "common_game.h"

/* The reference registers one LoadSave object per module, each with a
 * Save() and a Load() that stream the module's state through Write() and
 * Read(). The port keeps the two streaming functions (LoadSave_Write,
 * LoadSave_Read) and turns each object into a pair of functions
 * `<Class>_Save(void)` / `<Class>_Load(void)`, called by loadsave.c in the
 * reference's registration order (the stream's layout: loadsave.c).
 * game_state_hash (statehash.c) hashes the same state member by member. */
void LoadSave_Read(void *, int);
void LoadSave_Write(void const *, int);
/* port: the stream holds a record's bit-field words with the fields from
 * bit 0 up in declaration order (as little-endian targets allocate them;
 * big-endian ones start at bit 31), so the stream's values do not depend
 * on the target. A word is listed by its field widths, 0 ending the list;
 * the words lie one after the other from byte nOffset of the record.
 * BitsOut turns a copy into the stream's layout, BitsIn back. */
void LoadSave_BitsOut(void *pRecord, int nOffset, const uint8_t *const *ppWords, int nWords);
void LoadSave_BitsIn(void *pRecord, int nOffset, const uint8_t *const *ppWords, int nWords);
/* The offset of the stream's variable tail (the event queue) in the last
 * stream written; everything before it is at offsets fixed by the map. */
extern uint32_t gSaveTailOffset;
#endif
