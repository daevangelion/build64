/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/loadsave.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The save's free records (savecheck.h). */
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "host.h"
#include "common_game.h"
#include "db.h"
#include "loadsave.h"
#include "savecheck.h"

enum { kTables = 6 };
static int nXCountStates, nXCountBad;

static int XCountByReference(void)
{
    int n = 0;
    for (int i = 1; i < kMaxXSprites; i++)
        if (xsprite[i].reference >= 0)
            n++;
    return n;
}

int SaveCheckXCount(const char *pzName, int nTick)
{
    int nList = kMaxXSprites-1-dbXSpriteFreeMap(), nRef = XCountByReference();
    nXCountStates++;
    if (nList == nRef && nList == gXSpriteLive)
        return 1;
    if (!nXCountBad++)
        printf("%s: tick %d: extension records in use: free list %d, reference %d, live counter %d\n", pzName, nTick, nList,
            nRef, gXSpriteLive);
    return 0;
}

int SaveCheckXCountReport(const char *pzName)
{
    printf("%s: extension records in use, free list = reference = live counter: %d states, %d differ: %s\n", pzName,
        nXCountStates, nXCountBad, nXCountBad ? "FAIL" : "PASS");
    return !nXCountBad;
}

/* The bytes of an extension record the stream holds as in memory: up to
 * the AI state, and from the reference to the bit-field words. */
static int XSpriteBytesEqual(const uint8_t *pStream, const XSPRITE *pLive)
{
    const uint8_t *p = (const uint8_t *)pLive;
    size_t nAi = offsetof(XSPRITE, aiState), nRef = offsetof(XSPRITE, reference);
    size_t nBits = offsetof(XSPRITE, stateTimer)+sizeof(pLive->stateTimer);
    return !memcmp(pStream, p, nAi) && !memcmp(pStream+nRef, p+nRef, nBits-nRef);
}

int SaveCheckTables(const char *pzName, int nTick, const uint8_t *pStream, uint32_t nBytes)
{
    game_save_table_t t[kTables+2];
    int n = game_save_tables(t, kTables+2);
    const uint32_t stride[kTables] = { sizeof(spritetype), sizeof(XSPRITE), 4, 4, 4, sizeof(SPRITEHIT) };
    const uint32_t count[kTables] = { (uint32_t)build_spritepool, (uint32_t)kMaxXSprites, (uint32_t)build_spritepool,
        (uint32_t)build_spritepool, (uint32_t)build_spritepool, (uint32_t)kMaxXSprites };
    int bShape = n == kTables;
    for (int i = 0; bShape && i < kTables; i++)
    {
        uint32_t nEnd = t[i].offset+t[i].record_bytes*t[i].count;
        bShape = t[i].record_bytes == stride[i] && t[i].count == count[i] && t[i].nkeep == (i == 0 ? 2 : 0)
            && nEnd <= (i+1 < kTables ? t[i+1].offset : gSaveTailOffset) && nEnd <= nBytes;
    }
    bShape = bShape && t[0].keep[0].off == offsetof(spritetype, sectnum) && t[0].keep[0].len == 2
        && t[0].keep[1].off == offsetof(spritetype, statnum) && t[0].keep[1].len == 2;
    /* max is honoured and the first entries do not depend on it */
    game_save_table_t two[2];
    bShape = bShape && game_save_tables(two, 2) == 2 && !memcmp(two, t, sizeof(two));
    if (!bShape)
    {
        printf("%s: tick %d: game_save_tables gave %d tables of the wrong shape: FAIL\n", pzName, nTick, n);
        return 0;
    }
    int bBytes = 1;
    for (int r = 0; r < build_spritepool; r++)
    {
        bBytes &= !memcmp(pStream+t[0].offset+r*t[0].record_bytes, &sprite[r], sizeof(spritetype));
        bBytes &= !memcmp(pStream+t[2].offset+r*4, &xvel[r], 4);
        bBytes &= !memcmp(pStream+t[3].offset+r*4, &yvel[r], 4);
        bBytes &= !memcmp(pStream+t[4].offset+r*4, &zvel[r], 4);
    }
    for (int r = 0; r < kMaxXSprites; r++)
    {
        bBytes &= XSpriteBytesEqual(pStream+t[1].offset+r*t[1].record_bytes, &xsprite[r]);
        bBytes &= !memcmp(pStream+t[5].offset+r*t[5].record_bytes, &gSpriteHit[r], sizeof(SPRITEHIT));
    }
    int nFree[kTables];
    for (int i = 0; i < kTables; i++)
    {
        nFree[i] = 0;
        for (uint32_t r = 0; r < t[i].count; r++)
            nFree[i] += game_save_free(i, (int32_t)r) != 0;
    }
    /* independent counts: the engine's list of free sprite slots, and the
     * extension records with no reference (slot 0 is the list's head) */
    int nStatFree = 0;
    for (int i = headspritestat[MAXSTATUS]; i >= 0 && nStatFree <= build_spritepool; i = nextspritestat[i])
        nStatFree++;
    int nNoRef = kMaxXSprites-1-XCountByReference();
    int bFree = nFree[0] == nStatFree && nFree[2] == nStatFree && nFree[3] == nStatFree && nFree[4] == nStatFree
        && nFree[1] == nNoRef && nFree[5] == nNoRef
        && !game_save_free(1, 0) && !game_save_free(5, 0) && !game_save_free(0, -1)
        && !game_save_free(0, build_spritepool) && !game_save_free(1, kMaxXSprites) && !game_save_free(kTables, 0);
    printf("%s: tick %d: save tables (offset, stride x count, free):", pzName, nTick);
    static const char *const names[kTables] = { "sprite", "xsprite", "xvel", "yvel", "zvel", "hit" };
    for (int i = 0; i < kTables; i++)
        printf(" %s %u %ux%u %d;", names[i], (unsigned)t[i].offset, (unsigned)t[i].record_bytes, (unsigned)t[i].count, nFree[i]);
    printf(" stream = live records: %s; free = sprite list %d, unreferenced %d: %s\n", bBytes ? "PASS" : "FAIL", nStatFree,
        nNoRef, bFree ? "PASS" : "FAIL");
    return bBytes && bFree;
}

static uint8_t zeroed[1u<<20];
int bSaveCheckZeroLive;

int SaveCheckZeroLoad(const uint8_t *pStream, uint32_t nBytes, uint64_t h0, uint64_t (*pRun)(void *), void *pCtx,
    uint64_t *pAfter)
{
    if (nBytes > sizeof(zeroed))
        return 0;
    memcpy(zeroed, pStream, nBytes);
    game_save_table_t t[kTables];
    int n = game_save_tables(t, kTables);
    for (int i = 0; i < n; i++)
    {
        for (uint32_t r = 0; r < t[i].count; r++)
        {
            if (!game_save_free(i, (int32_t)r))
                continue;
            uint8_t *p = zeroed+t[i].offset+r*t[i].record_bytes;
            uint8_t keep[16];
            for (int k = 0; k < t[i].nkeep; k++)
                memcpy(keep+4*k, p+t[i].keep[k].off, t[i].keep[k].len);
            memset(p, 0, t[i].record_bytes);
            for (int k = 0; k < t[i].nkeep; k++)
                memcpy(p+t[i].keep[k].off, keep+4*k, t[i].keep[k].len);
        }
    }
    if (bSaveCheckZeroLive && n == kTables)
    {
        int nLive = build_spritepool-1;
        while (nLive >= 0 && sprite[nLive].statnum == MAXSTATUS)
            nLive--;
        for (int i = 2; i <= 4 && nLive >= 0; i++)
            memset(zeroed+t[i].offset+nLive*t[i].record_bytes, 0x5a, t[i].record_bytes);
    }
    int fd[2];
    if (pipe(fd) != 0)
        return 0;
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0)
    {
        close(fd[0]);
        uint64_t result[2] = { 0, 0 };
        int nLoad = game_load(zeroed, nBytes);
        result[0] = nLoad == 0 && game_state_hash() == h0 && gXSpriteLive == kMaxXSprites-1-dbXSpriteFreeMap();
        if (result[0] && pRun)
            result[1] = pRun(pCtx);
        ssize_t nWritten = write(fd[1], result, sizeof(result));
        fflush(stdout);
        _exit(nWritten == (ssize_t)sizeof(result) ? 0 : 1);
    }
    close(fd[1]);
    uint64_t result[2] = { 0, 0 };
    ssize_t nRead = read(fd[0], result, sizeof(result));
    close(fd[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (pAfter)
        *pAfter = result[1];
    return nRead == (ssize_t)sizeof(result) && WIFEXITED(status) && WEXITSTATUS(status) == 0 && result[0] == 1;
}
