/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/levels.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The level-flow modes of blood-trace (route.c). Each returns the
 * process's exit code. */
#ifndef BLOOD_TEST_ROUTE_H
#define BLOOD_TEST_ROUTE_H
int RunMapInfo(const char *pzData, const char *pzMap, int nPool, int nGrowth);
int RunRoute(const char *pzData, const char *pzRoute, int nEvery, const char *pzExpect, int nPool, int nGrowth);
int RunPilot(const char *pzData, const char *pzPlan, int nPool, int nGrowth);
int RunExitCheck(const char *pzData, int nPool, int nGrowth);
int RunRestartCheck(const char *pzData, int nPool, int nGrowth);
/* blood-trace --view (viewcheck.c): game_view's palette, tint and tilt,
 * the 2D layer and the messages in scripted situations. */
int RunViewCheck(const char *pzData, int nPool, int nGrowth);
/* blood-trace --reset (reset.c): a new game after any game starts as on a
 * fresh boot, and a save loads back after another game. */
int RunResetCheck(const char *pzData, int nPool, int nGrowth);
/* blood-trace --mp-rules (mp.c): the local match's rules (D23). */
int RunMpRules(const char *pzData, int nPool, int nGrowth);
/* blood-trace --drop-packs (droppack.c): the drop packs' rule
 * (docs/specs/blood-droppack.md 3 item 1). */
int RunDropPacks(const char *pzData, int nPool, int nGrowth);
/* blood-trace --skill (skill.c): the menu's skill on every path from the
 * menu (new game, save, load, next level), with the damage tables and a
 * known hit. */
int RunSkillCheck(const char *pzData, int nPool, int nGrowth);
/* blood-trace --hostile (hostile.c): crafted bad maps, each refused through
 * the fatal path or played on with the excess dropped. */
int RunHostileCheck(const char *pzData, int nPool, int nGrowth);
#endif
