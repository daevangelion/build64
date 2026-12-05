/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace --predict (predict.c): the G1 prototype of game/blood/NET.md,
 * one tick of each player's movement alone against the full tick. */
#ifndef BLOOD_TEST_PREDICT_H
#define BLOOD_TEST_PREDICT_H
#include "b64svc.h"

/* Before game_tick(input, nCount): predict every player's tick from the
 * live state, then load the state back; probes on. */
void PredictBefore(const game_input_t *input, int nCount);
/* After it: compare and put each mismatch down to its cause. */
void PredictAfter(void);
/* The session's summary lines; 0 when game_net_predict differed from the
 * prototype (--predict-api). */
int PredictReport(const char *pzName);
/* --predict-api: the prediction through game_net_predict (net.c), and the
 * prototype's alongside: equal per player tick. */
extern int bPredictApi;
#endif
