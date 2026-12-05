/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/eventq.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"

#include "callback.h"
#include "db.h"
#include "eventq.h"
#include "globals.h"
#include "levels.h"
#include "loadsave.h"
#include "triggers.h"
#include "view.h"
#include "statehash.h"

/* The reference's non-vanilla queue is a std::multiset ordered by priority:
 * an element goes in after the elements of equal priority, the lowest
 * priority leaves first, and a kill erases the matching elements and leaves
 * the order of the others. Here: a binary heap ordered by (priority,
 * insertion number), which gives the same order, in a fixed table of
 * kPQueueSize items. The vanilla queue is not ported (PORT.md section 4).
 * (priority, insertion number) is unique, so the leaving order does not
 * depend on where the items sit in the table: anything that keeps the heap
 * property gives the same results (the hash and the save read the queue in
 * leaving order). */
static uint32_t fNodeCount;
static uint32_t nInsertCount;

/* An item is four words; a structure copy is a memcpy call at -Os. */
typedef char QueueItemIsFourWords[sizeof(QUEUEITEM) == 16 ? 1 : -1];
static inline void ItemCopy(QUEUEITEM *pDst, const QUEUEITEM *pSrc)
{
    uint32_t *d = (uint32_t *)pDst;
    const uint32_t *s = (const uint32_t *)pSrc;
    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
}

static bool ItemBefore(const QUEUEITEM *a, const QUEUEITEM *b)
{
    if (a->at0 != b->at0)
        return a->at0 < b->at0;
    return a->nOrder < b->nOrder;
}

static void Downheap(uint32_t n)
{
    QUEUEITEM item;
    ItemCopy(&item, &queueItems[n]);
    for (;;)
    {
        uint32_t t = n*2+1;
        if (t >= fNodeCount)
            break;
        if (t+1 < fNodeCount && ItemBefore(&queueItems[t+1], &queueItems[t]))
            t++;
        if (!ItemBefore(&queueItems[t], &item))
            break;
        ItemCopy(&queueItems[n], &queueItems[t]);
        n = t;
    }
    ItemCopy(&queueItems[n], &item);
}

/* Move the item at n up to its place. */
static void Upheap(uint32_t n)
{
    QUEUEITEM item;
    ItemCopy(&item, &queueItems[n]);
    while (n > 0 && ItemBefore(&item, &queueItems[(n-1)>>1]))
    {
        ItemCopy(&queueItems[n], &queueItems[(n-1)>>1]);
        n = (n-1)>>1;
    }
    ItemCopy(&queueItems[n], &item);
}

static void PQueueClear(void)
{
    fNodeCount = 0;
    nInsertCount = 0;
    memset(queueSpriteCount, 0, kSpritePoolCap*sizeof(queueSpriteCount[0]));
}

/* The number of queued events of a sprite (type 3), kept so that a kill
 * of a sprite with none skips the scan and a kill stops when its sprite
 * has none left; NULL for other objects. Derived from the queue: not
 * hashed, not saved (a loaded queue is inserted again). */
static inline unsigned short *SpriteEvents(unsigned int nIndex, unsigned int nType)
{
    return nType == 3 && nIndex < kSpritePoolCap ? &queueSpriteCount[nIndex] : NULL;
}

static void PQueueInsert(uint32_t nPriority, EVENT data)
{
    /* Port: a full queue drops the event (a custom map's triggers can
     * post more; no stock run fills it). */
    if (fNodeCount >= kPQueueSize)
    {
        consoleSysMsg("Event queue full (%d events): event dropped", kPQueueSize);
        return;
    }
    unsigned short *pCount = SpriteEvents(data.index, data.type);
    if (pCount)
        ++*pCount;
    QUEUEITEM *pItem = &queueItems[fNodeCount];
    pItem->at0 = nPriority;
    pItem->nOrder = nInsertCount++;
    pItem->at4 = data;
    Upheap(fNodeCount++);
}

static EVENT PQueueRemove(void)
{
    dassert(fNodeCount > 0);
    EVENT data = queueItems[0].at4;
    unsigned short *pCount = SpriteEvents(data.index, data.type);
    if (pCount)
        --*pCount;
    ItemCopy(&queueItems[0], &queueItems[--fNodeCount]);
    if (fNodeCount > 0)
        Downheap(0);
    return data;
}

/* The kill predicates: index and type, and with nFunc >= 0 also a callback
 * event of that function. */
static inline bool EventMatch(const EVENT *pItem, unsigned int nIndex, unsigned int nType, int nFunc)
{
    return pItem->index == nIndex && pItem->type == nType
        && (nFunc < 0 || (pItem->cmd == kCmdCallback && pItem->funcID == (unsigned int)nFunc));
}

/* Erase the items that match. Each match is replaced by the last item that
 * does not match, which then moves up or down; the slot is examined again
 * (an item moved down into it has not been seen). Items before the slot
 * never match: they were seen, or are the replacement moved up. */
static void PQueueKill(int a1, int a2, int nFunc)
{
    unsigned int nIndex = (unsigned int)a1, nType = (unsigned int)a2;
    unsigned short *pCount = SpriteEvents(nIndex, nType);
    if (pCount && !*pCount)
        return;
    uint32_t i = 0;
    while (i < fNodeCount)
    {
        if (!EventMatch(&queueItems[i].at4, nIndex, nType, nFunc))
        {
            i++;
            continue;
        }
        do
        {
            fNodeCount--;
            if (pCount)
                --*pCount;
        }
        while (fNodeCount > i && EventMatch(&queueItems[fNodeCount].at4, nIndex, nType, nFunc));
        if (fNodeCount == i)
            break;
        ItemCopy(&queueItems[i], &queueItems[fNodeCount]);
        if (i > 0 && ItemBefore(&queueItems[i], &queueItems[(i-1)>>1]))
            Upheap(i);
        else
            Downheap(i);
        if (pCount && !*pCount)
            break;
    }
}

/* Put the items in leaving order (an ascending table is a valid heap). */
static void PQueueSort(void)
{
    for (uint32_t nGap = fNodeCount/2; nGap > 0; nGap /= 2)
    {
        for (uint32_t i = nGap; i < fNodeCount; i++)
        {
            QUEUEITEM item;
            ItemCopy(&item, &queueItems[i]);
            uint32_t j = i;
            for (; j >= nGap && ItemBefore(&item, &queueItems[j-nGap]); j -= nGap)
                ItemCopy(&queueItems[j], &queueItems[j-nGap]);
            ItemCopy(&queueItems[j], &item);
        }
    }
}

static bool EventQIsNotEmpty(unsigned int nTime)
{
    return fNodeCount > 0 && nTime >= queueItems[0].at0;
}

static UNIT_CODE(gstart) int GetBucketChannel(const RXBUCKET *pRX)
{
    switch (pRX->type) {
        case 6: {
            int nIndex = pRX->index;
            int nXIndex = sector[nIndex].extra;
            dassert(nXIndex > 0);
            return xsector[nXIndex].rxID;
        }
        case 0: {
            int nIndex = pRX->index;
            int nXIndex = wall[nIndex].extra;
            dassert(nXIndex > 0);
            return xwall[nXIndex].rxID;
        }
        case 3: {
            int nIndex = pRX->index;
            int nXIndex = sprite[nIndex].extra;
            dassert(nXIndex > 0);
            return xsprite[nXIndex].rxID;
        }
    }
    return 0;
}

static UNIT_CODE(gstart) int CompareChannels(RXBUCKET *a, RXBUCKET *b)
{
    return GetBucketChannel(a) - GetBucketChannel(b);
}

static UNIT_CODE(gstart) RXBUCKET *SortGetMiddle(RXBUCKET *a1, RXBUCKET *a2, RXBUCKET *a3)
{
    if (CompareChannels(a1, a2) > 0)
    {
        if (CompareChannels(a1, a3) > 0)
        {
            if (CompareChannels(a2, a3) > 0)
                return a2;
            return a3;
        }
        return a1;
    }
    else
    {
        if (CompareChannels(a1, a3) < 0)
        {
            if (CompareChannels(a2, a3) > 0)
                return a3;
            return a2;
        }
        return a1;
    }
}

static UNIT_CODE(gstart) void SortSwap(RXBUCKET *a, RXBUCKET *b)
{
    RXBUCKET t = *a;
    *a = *b;
    *b = t;
}

static UNIT_CODE(gstart) void SortRXBucket(int nCount)
{
    RXBUCKET *v144[32];
    int vc4[32];
    int v14 = 0;
    RXBUCKET *pArray = rxBucket;
    while (true)
    {
        while (nCount > 1)
        {
            if (nCount < 16)
            {
                for (int nDist = 3; nDist > 0; nDist -= 2)
                {
                    for (RXBUCKET *pI = pArray+nDist; pI < pArray+nCount; pI += nDist)
                    {
                        for (RXBUCKET *pJ = pI; pJ > pArray && CompareChannels(pJ-nDist, pJ) > 0; pJ -= nDist)
                        {
                            SortSwap(pJ, pJ-nDist);
                        }
                    }
                }
                break;
            }
            RXBUCKET *v30, *vdi, *vsi;
            vdi = pArray + nCount / 2;
            if (nCount > 29)
            {
                v30 = pArray;
                vsi = pArray + nCount-1;
                if (nCount > 42)
                {
                    int v20 = nCount / 8;
                    v30 = SortGetMiddle(v30, v30+v20, v30+v20*2);
                    vdi = SortGetMiddle(vdi-v20, vdi, vdi+v20);
                    vsi = SortGetMiddle(vsi-v20*2, vsi-v20, vsi);
                }
                vdi = SortGetMiddle(v30, vdi, vsi);
            }
            RXBUCKET v44 = *vdi;
            RXBUCKET *vc = pArray;
            RXBUCKET *v8 = pArray+nCount-1;
            RXBUCKET *vbx = vc;
            RXBUCKET *v4 = v8;
            while (true)
            {
                while (vbx <= v4)
                {
                    int nCmp = CompareChannels(vbx, &v44);
                    if (nCmp > 0)
                        break;
                    if (nCmp == 0)
                    {
                        SortSwap(vbx, vc);
                        vc++;
                    }
                    vbx++;
                }
                while (vbx <= v4)
                {
                    int nCmp = CompareChannels(v4, &v44);
                    if (nCmp < 0)
                        break;
                    if (nCmp == 0)
                    {
                        SortSwap(v4, v8);
                        v8--;
                    }
                    v4--;
                }
                if (vbx > v4)
                    break;
                SortSwap(vbx, v4);
                v4--;
                vbx++;
            }
            RXBUCKET *v2c = pArray+nCount;
            int vt = ClipHigh(vbx-vc, vc-pArray);
            for (int i = 0; i < vt; i++)
            {
                SortSwap(&vbx[i-vt], &pArray[i]);
            }
            vt = ClipHigh(v8-v4, v2c-v8-1);
            for (int i = 0; i < vt; i++)
            {
                SortSwap(&v2c[i-vt], &vbx[i]);
            }
            int vvsi = v8-v4;
            int vvdi = vbx-vc;
            if (vvsi >= vvdi)
            {
                vc4[v14] = vvsi;
                v144[v14] = v2c-vvsi;
                nCount = vvdi;
                v14++;
            }
            else
            {
                vc4[v14] = vvdi;
                v144[v14] = pArray;
                nCount = vvsi;
                pArray = v2c - vvsi;
                v14++;
            }
        }
        if (v14 == 0)
            return;
        v14--;
        pArray = v144[v14];
        nCount = vc4[v14];
    }
}

/* bucketHead: a pool table (gamemem.c). */

UNIT_CODE(gstart) void evInit(void)
{
    PQueueClear();
    int nCount = 0;
    for (int i = 0; i < numsectors; i++)
    {
        int nXSector = sector[i].extra;
        if (nXSector >= kMaxXSectors)
            ThrowError("Invalid xsector reference in sector %d", i);
        if (nXSector > 0 && xsector[nXSector].rxID > 0)
        {
            dassert(nCount < gRxBucketMax);
            rxBucket[nCount].type = 6;
            rxBucket[nCount].index = i;
            nCount++;
        }
    }
    for (int i = 0; i < numwalls; i++)
    {
        int nXWall = wall[i].extra;
        if (nXWall >= kMaxXWalls)
            ThrowError("Invalid xwall reference in wall %d", i);
        if (nXWall > 0 && xwall[nXWall].rxID > 0)
        {
            dassert(nCount < gRxBucketMax);
            rxBucket[nCount].type = 0;
            rxBucket[nCount].index = i;
            nCount++;
        }
    }
    for (int i = 0; i < kMaxSprites; i++)
    {
        if (sprite[i].statnum < kMaxStatus)
        {
            int nXSprite = sprite[i].extra;
            if (nXSprite >= kMaxXSprites)
                ThrowError("Invalid xsprite reference in sprite %d", i);
            if (nXSprite > 0 && xsprite[nXSprite].rxID > 0)
            {
                dassert(nCount < gRxBucketMax);
                rxBucket[nCount].type = 3;
                rxBucket[nCount].index = i;
                nCount++;
            }
        }
    }
    SortRXBucket(nCount);
    int i, j = 0;
    for (i = 0; i < 1024; i++)
    {
        bucketHead[i] = j;
        while(j < nCount && GetBucketChannel(&rxBucket[j]) == i)
            j++;
    }
    bucketHead[i] = j;
}

char evGetSourceState(int nType, int nIndex)
{
    switch (nType)
    {
    case 6:
    {
        int nXIndex = sector[nIndex].extra;
        dassert(nXIndex > 0 && nXIndex < kMaxXSectors);
        return xsector[nXIndex].state;
    }
    case 0:
    {
        int nXIndex = wall[nIndex].extra;
        dassert(nXIndex > 0 && nXIndex < kMaxXWalls);
        return xwall[nXIndex].state;
    }
    case 3:
    {
        int nXIndex = sprite[nIndex].extra;
        dassert(nXIndex > 0 && nXIndex < kMaxXSprites);
        return xsprite[nXIndex].state;
    }
    }
    return 0;
}

void evSend(int nIndex, int nType, int rxId, COMMAND_ID command, int causerID)
{
    UNREFERENCED_PARAMETER(causerID);
    switch (command) {
        case kCmdState:
            command = evGetSourceState(nType, nIndex) ? kCmdOn : kCmdOff;
            break;
        case kCmdNotState:
            command = evGetSourceState(nType, nIndex) ? kCmdOff : kCmdOn;
            break;
        default:
            break;
    }

    EVENT event;
    memset(&event, 0, sizeof(event));
    event.index = nIndex;
    event.type = nType;
    event.cmd = command;
    event.causer = kCauserGame;

    switch (rxId) {
    case kChannelTextOver:
        if (command >= kCmdNumberic) trTextOver(command - kCmdNumberic);
        else viewSetSystemMessage("Invalid TextOver command by xobject #%d (object type %d)", nIndex, nType);
        return;
    case kChannelLevelExitNormal:
        levelEndLevel(kLevelExitNormal);
        return;
    case kChannelLevelExitSecret:
        levelEndLevel(kLevelExitSecret);
        return;
    case kChannelSetTotalSecrets:
        if (command >= kCmdNumberic) levelSetupSecret(command - kCmdNumberic);
        else viewSetSystemMessage("Invalid Total-Secrets command by xobject #%d (object type %d)", nIndex, nType);
        break;
    case kChannelSecretFound:
        if (command >= kCmdNumberic) levelTriggerSecret(command - kCmdNumberic);
        else viewSetSystemMessage("Invalid Trigger-Secret command by xobject #%d (object type %d)", nIndex, nType);
        break;
    case kChannelRemoteBomb0:
    case kChannelRemoteBomb1:
    case kChannelRemoteBomb2:
    case kChannelRemoteBomb3:
    case kChannelRemoteBomb4:
    case kChannelRemoteBomb5:
    case kChannelRemoteBomb6:
    case kChannelRemoteBomb7:
        for (int nSprite = headspritestat[kStatThing]; nSprite >= 0; nSprite = nextspritestat[nSprite])
        {
            spritetype* pSprite = &sprite[nSprite];
            if (pSprite->flags & 32)
                continue;
            int nXSprite = pSprite->extra;
            if (nXSprite > 0)
            {
                XSPRITE* pXSprite = &xsprite[nXSprite];
                if (pXSprite->rxID == (unsigned int)rxId)
                    trMessageSprite(nSprite, event);
            }
        }
        return;
    case kChannelTeamAFlagCaptured:
    case kChannelTeamBFlagCaptured:
        for (int nSprite = headspritestat[kStatItem]; nSprite >= 0; nSprite = nextspritestat[nSprite])
        {
            spritetype* pSprite = &sprite[nSprite];
            if (pSprite->flags & 32)
                continue;
            int nXSprite = pSprite->extra;
            if (nXSprite > 0)
            {
                XSPRITE* pXSprite = &xsprite[nXSprite];
                if (pXSprite->rxID == (unsigned int)rxId)
                    trMessageSprite(nSprite, event);
            }
        }
        return;
    default:
        break;
    }


    for (int i = bucketHead[rxId]; i < bucketHead[rxId+1]; i++) {
        if (event.type != rxBucket[i].type || event.index != rxBucket[i].index) {
            switch (rxBucket[i].type) {
                case 6:
                    trMessageSector(rxBucket[i].index, event);
                    break;
                case 0:
                    trMessageWall(rxBucket[i].index, event);
                    break;
                case 3:
                {
                    int nSprite = rxBucket[i].index;
                    spritetype *pSprite = &sprite[nSprite];
                    if (pSprite->flags&32)
                        continue;
                    int nXSprite = pSprite->extra;
                    if (nXSprite > 0)
                    {
                        XSPRITE *pXSprite = &xsprite[nXSprite];
                        if (pXSprite->rxID > 0)
                            trMessageSprite(nSprite, event);
                    }
                    break;
                }
            }
        }
    }
}

void evPost(int nIndex, int nType, unsigned int nDelta, COMMAND_ID command, int causerID) {
    UNREFERENCED_PARAMETER(causerID);
    dassert(command != kCmdCallback);
    if (command == kCmdState) command = evGetSourceState(nType, nIndex) ? kCmdOn : kCmdOff;
    else if (command == kCmdNotState) command = evGetSourceState(nType, nIndex) ? kCmdOff : kCmdOn;
    EVENT evn;
    memset(&evn, 0, sizeof(evn));
    evn.index = nIndex;
    evn.type = nType;
    evn.cmd = command;
    evn.causer = kCauserGame;

    PQueueInsert((int)gFrameClock+nDelta, evn);
}

void evPostCallback(int nIndex, int nType, unsigned int nDelta, CALLBACK_ID callback) {
    EVENT evn;
    memset(&evn, 0, sizeof(evn));
    evn.index = nIndex;
    evn.type = nType;
    evn.cmd = kCmdCallback;
    evn.funcID = callback;
    evn.causer = kCauserGame;
    PQueueInsert((int)gFrameClock+nDelta, evn);
}

void evProcess(unsigned int nTime)
{
    while(EventQIsNotEmpty(nTime))
    {
        EVENT event = PQueueRemove();
        if (event.cmd == kCmdCallback)
        {
            dassert(event.funcID < kCallbackMax);
            dassert(gCallback[event.funcID] != NULL);
            gCallback[event.funcID](event.index);
        }
        else
        {
            switch (event.type)
            {
            case 6:
                trMessageSector(event.index, event);
                break;
            case 0:
                trMessageWall(event.index, event);
                break;
            case 3:
                trMessageSprite(event.index, event);
                break;
            }
        }
    }
}

void evKill(int a1, int a2)
{
    PQueueKill(a1, a2, -1);
}

void evKillCauser(int idx, int type, int causer)
{
    UNREFERENCED_PARAMETER(causer);
    PQueueKill(idx, type, -1);
}

void evKillCallback(int a1, int a2, CALLBACK_ID a3)
{
    PQueueKill(a1, a2, (int)a3);
}

uint32_t evQueueCount(void)
{
    return fNodeCount;
}

void evQueueItem(uint32_t i, uint32_t *pTime, EVENT *pEvent)
{
    if (i == 0)
        PQueueSort();
    dassert(i < fNodeCount);
    *pTime = queueItems[i].at0;
    *pEvent = queueItems[i].at4;
}

/* The reference writes the queue object (a pointer), then the events in
 * leaving order, then the bucket tables. Here the bucket tables stay in the
 * reference's place and the events, the one part of the stream whose
 * length depends on the state, are its last part (loadsave.c). */
UNIT_CODE(gsave) void EventQLoadSave_Load(void)
{
    LoadSave_Read(rxBucket, gRxBucketMax*sizeof(rxBucket[0]));
    LoadSave_Read(bucketHead, (1024+1)*sizeof(bucketHead[0]));
}

UNIT_CODE(gsave) void EventQLoadSave_Save(void)
{
    LoadSave_Write(rxBucket, gRxBucketMax*sizeof(rxBucket[0]));
    LoadSave_Write(bucketHead, (1024+1)*sizeof(bucketHead[0]));
}

/* port: an event's bit-field words in the stream's layout (loadsave.h). */
static const uint8_t kEvent0[] = { 14, 3, 8, 0 };
static const uint8_t kEvent1[] = { 8, 14, 0 };
static const uint8_t *const kEventBits[] = { kEvent0, kEvent1 };
typedef char EventIsTwoWords[sizeof(EVENT) == 8 ? 1 : -1];

UNIT_CODE(gsave) void EventQLoadSave_LoadQueue(void)
{
    PQueueClear();
    int nEvents;
    LoadSave_Read(&nEvents, sizeof(nEvents));
    for (int i = 0; i < nEvents; i++)
    {
        EVENT event;
        unsigned int eventtime;
        LoadSave_Read(&eventtime, sizeof(eventtime));
        LoadSave_Read(&event, sizeof(event));
        LoadSave_BitsIn(&event, 0, kEventBits, 2);
        PQueueInsert(eventtime, event);
    }
}

UNIT_CODE(gsave) void EventQLoadSave_SaveQueue(void)
{
    uint32_t nEvents = fNodeCount;
    PQueueSort();
    LoadSave_Write(&nEvents, sizeof(nEvents));
    for (uint32_t i = 0; i < nEvents; i++)
    {
        EVENT event = queueItems[i].at4;
        LoadSave_BitsOut(&event, 0, kEventBits, 2);
        LoadSave_Write(&queueItems[i].at0, sizeof(queueItems[i].at0));
        LoadSave_Write(&event, sizeof(event));
    }
}
