/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* The game state row: static tables and the game's allocator (swmem.h).
 *
 * Blocks are 8-byte aligned with an 8-byte header: the block's bytes
 * (header and rounding included) and, while it is live, the bytes asked
 * with SW_MEM_LIVE set; while it is free, the offset of the next free
 * block of its list. A freed block goes to the list of its exact size (one
 * list per 8 bytes up to SW_MEM_SMALL: the records the game frees and
 * spawns all through play have a few fixed sizes) or, larger, to one list
 * searched first fit (map start's track buffers). An allocation takes the
 * head of its size's list, else a large block (split when the rest is
 * worth a block), else the region's top. When the last live block is freed
 * the region starts over. Every step is a function of the calls alone, so
 * the host and the cart hand out the same blocks. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "interp.h"
#include "swmem.h"
#include "swsave.h"
#include "swunit.h"

#define SW_MEM_SMALL 1024u
#define SW_MEM_LIVE 0x80000000u
#define SW_MEM_END 0xFFFFFFFFu
#define SW_MEM_CLASSES (SW_MEM_SMALL / 8u + 1u)

typedef struct { uint32_t size, word; } sw_block_t;

static uint8_t *region;
static uint32_t capacity = SW_MEM_DYNAMIC;
static uint32_t classes[SW_MEM_CLASSES]; /* head offsets, SW_MEM_END for none */
static uint32_t large;
static sw_mem_stats_t st;

static sw_block_t *Block(uint32_t offset) { return (sw_block_t *)(region + offset); }

#ifdef SW_MEM_PROFILE
/* Measurement build only: the live bytes (blocks, headers included) of
 * each allocation site (AllocMem's caller, sw_mem_site), and at the used
 * peak a copy of them plus the live USER records by actor ID. */
#include <stdio.h>
#include <stdlib.h>
void *sw_mem_site;
enum { PROF_SITES = 1024, PROF_IDS = 16384, PROF_PIC = 8192 };
static void *siteKey[PROF_SITES];
static uint32_t siteBytes[PROF_SITES], siteCount[PROF_SITES];
static uint32_t peakBytes[PROF_SITES], peakCount[PROF_SITES], peakIds[PROF_IDS], peakUsers;
static uint16_t *blockSite;

static int SiteIndex(void *key)
{
    unsigned h = (unsigned)(((uintptr_t)key >> 2) * 2654435761u) % PROF_SITES;

    while (siteKey[h] && siteKey[h] != key)
        h = (h + 1) % PROF_SITES;
    siteKey[h] = key;
    return (int)h;
}

static void ProfilePeak(void)
{
    int i;

    memcpy(peakBytes, siteBytes, sizeof(peakBytes));
    memcpy(peakCount, siteCount, sizeof(peakCount));
    memset(peakIds, 0, sizeof(peakIds));
    peakUsers = 0;
    for (i = 0; i < MAXSPRITES; i++)
        if (User[i])
        {
            // a USER without an actor ID counts under its sprite's picture
            peakIds[User[i]->ID ? (uint16_t)User[i]->ID % PROF_PIC : PROF_PIC + sprite[i].picnum % PROF_PIC]++;
            peakUsers++;
        }
}

static void ProfilePrint(void)
{
    int i, k, best;
    uint8_t done[PROF_SITES] = {0}, doneId[PROF_IDS] = {0};

    printf("sw-heap-sites: peak used %lu, base %p:", (unsigned long)st.used_peak, (void *)sw_mem_boot);
    for (k = 0; k < 12; k++)
    {
        for (best = -1, i = 0; i < PROF_SITES; i++)
            if (!done[i] && peakBytes[i] && (best < 0 || peakBytes[i] > peakBytes[best]))
                best = i;
        if (best < 0)
            break;
        done[best] = 1;
        printf(" %lx=%lu/%lu", (unsigned long)((uintptr_t)siteKey[best] - (uintptr_t)sw_mem_boot),
            (unsigned long)peakBytes[best], (unsigned long)peakCount[best]);
    }
    printf("\nsw-heap-ids: users %lu:", (unsigned long)peakUsers);
    for (k = 0; k < 12; k++)
    {
        for (best = -1, i = 0; i < PROF_IDS; i++)
            if (!doneId[i] && peakIds[i] && (best < 0 || peakIds[i] > peakIds[best]))
                best = i;
        if (best < 0)
            break;
        doneId[best] = 1;
        printf(" %d=%lu", best, (unsigned long)peakIds[best]);
    }
    printf("\n");
}
#endif

static void Restart(void)
{
    uint32_t i;

    for (i = 0; i < SW_MEM_CLASSES; i++)
        classes[i] = SW_MEM_END;
    large = SW_MEM_END;
    st.top = 0;
}

/* The game's static tables in the row: pointer, element, count. */
#define SW_STATICS(X) \
    X(Player, PLAYER, SW_PLAYER_SLOTS) \
    X(SectorObject, SECTOR_OBJECT, MAX_SECTOR_OBJECTS) \
    X(User, USERp, MAXSPRITES) \
    X(SectUser, SECT_USERp, MAXSECTORS) \
    X(Anim, ANIM, MAXANIM) \
    X(SineWall, SINE_WALL[MAX_SINE_WALL_POINTS], MAX_SINE_WALL) \
    X(SineWaveFloor, SINE_WAVE_FLOOR[21], MAX_SINE_WAVE) \
    X(oldipos, int, MAXINTERPOLATIONS) \
    X(bakipos, int, MAXINTERPOLATIONS) \
    X(curipos, int *, MAXINTERPOLATIONS) \
    X(short_oldipos, short, SHORT_MAXINTERPOLATIONS) \
    X(short_bakipos, short, SHORT_MAXINTERPOLATIONS) \
    X(short_curipos, short *, SHORT_MAXINTERPOLATIONS) \
    X(SwSpriteSlot, int16_t, MAXSPRITES)

UNIT_CODE(gstart) void sw_mem_boot(void)
{
    memset(&st, 0, sizeof(st));
#define X(name, type, count) \
    name = eng_game_state_alloc((uint32_t)sizeof(type) * (count)); \
    memset(name, 0, sizeof(type) * (count)); \
    st.statics += (uint32_t)sizeof(type) * (count);
    SW_STATICS(X)
#undef X
    region = eng_game_state_alloc(SW_MEM_DYNAMIC);
    capacity = SW_MEM_DYNAMIC;
    memset(region, 0, SW_MEM_DYNAMIC);
#ifdef SW_MEM_PROFILE
    blockSite = calloc(SW_MEM_DYNAMIC / 8u, sizeof(*blockSite));
    atexit(ProfilePrint);
#endif
    Restart();
}

static void Overflow(uint32_t bytes)
{
    sys_error("pool sw game state: %lu bytes asked, %lu live in %lu blocks, %lu of %lu used, peak %lu",
        (unsigned long)bytes, (unsigned long)st.live, (unsigned long)st.blocks, (unsigned long)st.used,
        (unsigned long)capacity, (unsigned long)st.used_peak);
}

static void Push(uint32_t offset)
{
    sw_block_t *b = Block(offset);
    uint32_t *head = b->size <= SW_MEM_SMALL ? &classes[b->size / 8u] : &large;

    b->word = *head;
    *head = offset;
}

static uint32_t Take(uint32_t need)
{
    uint32_t offset, *link;

    if (need <= SW_MEM_SMALL && classes[need / 8u] != SW_MEM_END)
    {
        offset = classes[need / 8u];
        classes[need / 8u] = Block(offset)->word;
        return offset;
    }
    for (link = &large; *link != SW_MEM_END; link = &Block(*link)->word)
    {
        sw_block_t *b = Block(*link);

        if (b->size < need)
            continue;
        offset = *link;
        *link = b->word;
        if (b->size - need >= 64u)
        {
            Block(offset + need)->size = b->size - need;
            Push(offset + need);
            b->size = need;
        }
        return offset;
    }
    if (need > capacity - st.top)
        return SW_MEM_END;
    offset = st.top;
    Block(offset)->size = need;
    st.top += need;
    if (st.top > st.top_peak)
        st.top_peak = st.top;
    return offset;
}

void *sw_mem_alloc(uint32_t bytes)
{
    uint32_t need, offset;
    sw_block_t *b;

    if (bytes > capacity)
        Overflow(bytes);
    need = (bytes + SW_MEM_HEADER + 7u) & ~7u;
    offset = Take(need);
    if (offset == SW_MEM_END)
        Overflow(bytes);
    b = Block(offset);
    b->word = bytes | SW_MEM_LIVE;
    st.live += bytes;
    st.used += b->size;
    st.blocks++;
    st.calls++;
#ifdef SW_MEM_PROFILE
    {
        int s = SiteIndex(sw_mem_site);

        blockSite[offset / 8u] = (uint16_t)s;
        siteBytes[s] += b->size;
        siteCount[s]++;
    }
#endif
    if (st.live > st.live_peak)
        st.live_peak = st.live;
    if (st.used > st.used_peak)
    {
        st.used_peak = st.used;
#ifdef SW_MEM_PROFILE
        ProfilePeak();
#endif
    }
    if (st.blocks > st.blocks_peak)
        st.blocks_peak = st.blocks;
    return b + 1;
}

void *sw_mem_calloc(uint32_t bytes)
{
    void *p = sw_mem_alloc(bytes);

    memset(p, 0, bytes);
    return p;
}

static sw_block_t *Live(void *block)
{
    sw_block_t *b = (sw_block_t *)block - 1;

    if ((uint8_t *)b < region || (uint8_t *)b >= region + st.top || !(b->word & SW_MEM_LIVE))
        sys_error("pool sw game state: free of %p, not a live block", block);
    return b;
}

void sw_mem_free(void *block)
{
    sw_block_t *b;

    if (!block)
        return;
    b = Live(block);
#ifdef SW_MEM_PROFILE
    {
        int s = blockSite[((uint8_t *)b - region) / 8u];

        siteBytes[s] -= b->size;
        siteCount[s]--;
    }
#endif
    st.live -= b->word & ~SW_MEM_LIVE;
    st.used -= b->size;
    st.blocks--;
    Push((uint32_t)((uint8_t *)b - region));
    if (!st.blocks)
        Restart();
}

void *sw_mem_realloc(void *block, uint32_t bytes)
{
    sw_block_t *b;
    uint32_t had;
    void *p;

    if (!block)
        return sw_mem_alloc(bytes);
    b = Live(block);
    had = b->word & ~SW_MEM_LIVE;
    if (bytes + SW_MEM_HEADER <= b->size)
    {
        st.live = st.live - had + bytes;
        if (st.live > st.live_peak)
            st.live_peak = st.live;
        b->word = bytes | SW_MEM_LIVE;
        return block;
    }
    p = sw_mem_alloc(bytes);
    memcpy(p, block, had);
    sw_mem_free(block);
    return p;
}

void sw_mem_stats(sw_mem_stats_t *out)
{
    *out = st;
}

void sw_mem_reset_peaks(void)
{
    st.live_peak = st.live;
    st.used_peak = st.used;
    st.blocks_peak = st.blocks;
    st.top_peak = st.top;
}

void sw_mem_level_end(void)
{
    if (st.blocks)
        sys_error("pool sw game state: %lu blocks (%lu bytes) still live at a level's end",
            (unsigned long)st.blocks, (unsigned long)st.live);
    memset(region, 0, st.top_peak);
    Restart();
}

#ifdef B64_HOST
void sw_mem_cap(uint32_t bytes)
{
    if (bytes < st.top || bytes > SW_MEM_DYNAMIC)
        sys_error("pool sw game state: cap %lu outside %lu..%lu", (unsigned long)bytes, (unsigned long)st.top,
            (unsigned long)SW_MEM_DYNAMIC);
    capacity = bytes;
}
#endif
