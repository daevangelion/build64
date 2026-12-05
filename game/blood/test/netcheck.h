/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace's checks of the online interface (netcheck.c). */
#ifndef BLOOD_TEST_NETCHECK_H
#define BLOOD_TEST_NETCHECK_H
#include "b64svc.h"

/* The session's input of tick k for every player (gi zeroed first). */
typedef void (*NETINPUT)(int k, game_input_t *gi);

/* --net-records: after a tick. */
void NetRecordsTick(void);
int NetRecordsReport(const char *pzName);
/* --net-thin: after tick nTick, a child per player compares the full game's
 * view, sprites and 2D layer with a thin client's. */
void NetThinSample(int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch);
int NetThinReport(const char *pzName);
/* --net-slots: after tick nTick-1 of a match, in a child. */
int NetSlots(int nTick, int nPlayers, NETINPUT pInput);
/* --net-slots: right after map start, in a child. */
int NetSlotsAtStart(int nPlayers, NETINPUT pInput);
/* --net-reset: right after game_init, before the run's match and map
 * start: a thin map start of pzMap after the client's reset, then the reset
 * to local mode. 1 = pass. */
int NetReset(const char *pzName, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch);
/* --net-reset, after the run's game_map_start: the game's map-row bytes of
 * the thin map start (NetReset) against local play's. 1 = pass. */
int NetResetMapRow(const char *pzName);
/* --net-links: after tick nTick, player connecthead put past each link
 * plane of the map, one prediction on the full game and on a thin client
 * without the link marker sprites (children). 1 = pass. */
int NetLinks(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch);
/* --net-mixed: after tick nTick, a thin client of player connecthead
 * given records whose words are of different ticks (a child). 1 = pass. */
int NetMixed(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch);
/* --net-alive (a match): after map start and every tick, the server's
 * game_net_player_alive and global record; at the end, a thin client given
 * the records in order agrees on every tick (a child), and the run had a
 * death and a respawn. 1 = pass. */
void NetAliveTick(void);
int NetAliveReport(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch);
/* --net-bodies (a match): after tick nTick, thin clients of player
 * connecthead given the next player's body slot with an earlier occupant's
 * content holding the own body's record index (absent, then present), then
 * the body (children). 1 = pass. */
int NetBodies(const char *pzName, int nTick, const char *pzMap, int nPool, int nGrowth, const game_match_t *pMatch);
/* --qw-cmdlog FILE: a server cmdlog's game run again against its state
 * hashes, with NetBodies' clients wherever a body took a slot whose earlier
 * occupant had another body's record index. 1 = pass. */
int NetCmdlog(const char *pzPath, int nPool, int nGrowth);
#endif
