/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/trig.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_TRIG_H
#define BLOOD_TRIG_H
#include "common_game.h"

extern int *costable; /* [2048], pool table */

int GetOctant(int x, int y);
void RotateVector(int *dx, int *dy, int nAngle);
void RotatePoint(int *x, int *y, int nAngle, int ox, int oy);
void trigInit(void);
/* The reference's one single-precision statement of the simulation,
 * fix16_from_float(100.f*tanf(fix16_to_float(q16look)*fPI/1024.f)), in
 * integer arithmetic (PORT.md section 5). */
fix16_t trigLookHoriz(fix16_t q16look);

static inline int Sin(int ang)
{
    return costable[(ang - 512) & 2047];
}

static inline int Cos(int ang)
{
    return costable[ang & 2047];
}
#endif
