/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/blood.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_BLOOD_H
#define BLOOD_BLOOD_H
#include "common_game.h"
#include "levels.h"
#include "db.h"

extern int gNetPlayers;
extern bool gRestartGame;
extern bool gPaused;
extern bool gQuitGame;
/* Ticks whose level exit GAME_SESSION_NOEXIT kept from game_stop_info. */
extern int gSessionExitTicks;
/* M7 (D23): a BloodBath or teams match's frag limit (0 none), time limit
 * (ticks, 0 none), and whether one was reached; matchCheckEnd (viewmp.c,
 * code unit mp) sets gMatchEnd after a tick. */
extern int gMatchFragLimit, gMatchTimeLimit;
extern bool gMatchEnd;
void matchCheckEnd(void);

void PreloadCache(void);
void StartLevel(GAMEOPTIONS *gameOptions, const game_map_t *pMap);
/* An online client's map start (thin mode; code unit gstart). */
void StartLevelThin(const game_map_t *pMap);
/* An online client's game_new_match (thin mode): the options, the connect
 * list and the profiles of the match, no tables touched. */
void MatchStartThin(const game_match_t *match);
void ProcessFrame(void);
/* The connect list of players 0..nPlayers-1, player 0 local (gMe). */
void SetPlayers(int nPlayers);
/* game_tick's conversion of a pad's input (also game_net_predict's). */
struct GINPUT;
void ToGINPUT(const game_input_t *input, struct GINPUT *pInput);
#endif
