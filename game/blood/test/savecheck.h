/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/loadsave.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Checks of the save's free records (savecheck.c): game_save_tables and
 * game_save_free against the stream and the live state, a load of the
 * stream with its free records zeroed, and the count of extension records
 * in use. */
#ifndef BLOOD_TEST_SAVECHECK_H
#define BLOOD_TEST_SAVECHECK_H
#include <stdint.h>

/* The extension records in use counted three ways: from the free list
 * (dbCountXSprites' way since the save leaves free records out), by the
 * records whose reference is set (the reference's way) and the live
 * counter db.c keeps. Counts the states checked; prints the first
 * disagreement. Returns 1 when all three agree. */
int SaveCheckXCount(const char *pzName, int nTick);
/* One line: the states checked and the verdict. Returns 1 for PASS. */
int SaveCheckXCountReport(const char *pzName);
/* game_save_tables against pStream (nBytes, game_save's stream of the
 * live state): six tables in stream order with the expected strides and
 * counts, inside the stream's fixed part, every record's bytes the live
 * record's; game_save_free's counts against the free sprite list and the
 * extension records with no reference. Prints one line; returns 1 for
 * PASS. */
int SaveCheckTables(const char *pzName, int nTick, const uint8_t *pStream, uint32_t nBytes);
/* In a child process: game_load of pStream with every free record's bytes
 * but its keep ranges zeroed must give the state hash h0 and the live count
 * of the free list; then pRun (if not NULL) plays on and its returned state
 * hash comes back in *pAfter. Returns 1 when the load passed. The parent's
 * state is not touched. */
int SaveCheckZeroLoad(const uint8_t *pStream, uint32_t nBytes, uint64_t h0, uint64_t (*pRun)(void *), void *pCtx,
    uint64_t *pAfter);
/* Negative control (blood-trace --zero-live): SaveCheckZeroLoad also
 * overwrites the velocities of the last sprite in use (0x5a bytes), which it
 * must catch. */
extern int bSaveCheckZeroLive;
#endif
