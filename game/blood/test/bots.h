/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * blood-trace's checks of the server bots' game side (bots.c). */
#ifndef BLOOD_TEST_BOTS_H
#define BLOOD_TEST_BOTS_H
/* --bot-probe MAP [--probes N]: game_bot_probe's proof; 0 pass, 1 fail. */
int RunBotProbe(const char *pzData, const char *pzMap, int nProbes, int nPool, int nGrowth);
/* --bot-movers MAP: the map's moving sectors and their triggers. */
int RunBotMovers(const char *pzData, const char *pzMap, int nPool, int nGrowth);
/* --bot-swim MAP: the probe's swimming up, down and out of the water. */
int RunBotSwim(const char *pzData, const char *pzMap, int nPool, int nGrowth);
/* --bot-weapons MAP: every weapon and fire mode measured in a match. */
int RunBotWeapons(const char *pzData, const char *pzMap, int nPool, int nGrowth);
/* --bot-api MAP: body, spawns, items, self, weapons, the brain's tables,
 * an item taken and respawned, a death and respawn. */
int RunBotApi(const char *pzData, const char *pzMap, int nPool, int nGrowth);
#endif
