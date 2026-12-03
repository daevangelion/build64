/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/eventq.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_EVENTQ_H
#define BLOOD_EVENTQ_H
#include "common_game.h"
#include "callback.h"
enum {
kChannelZero                        = 0,
kChannelSetTotalSecrets             = 1,
kChannelSecretFound                 = 2,
kChannelTextOver                    = 3,
kChannelLevelExitNormal             = 4,
kChannelLevelExitSecret             = 5,
kChannelModernEndLevelCustom        = 6, // custom level number end (gModernMap)
kChannelLevelStart                  = 7,
kChannelLevelStartMatch             = 8, // DM and TEAMS
kChannelLevelStartCoop              = 9,
kChannelLevelStartTeamsOnly         = 10,
kChannelPlayerDeathTeamA            = 15,
kChannelPlayerDeathTeamB            = 16,
/////////////////////////////
// level start channels for specific ports
kChannelLevelStartNBLOOD            = 17, // *NBlood only* must trigger it at level start (gModernMap)
kChannelLevelStartRAZE              = 18, // *Raze only* must trigger it at level start (gModernMap)
// channels of players to send commands on
kChannelAllPlayers                  = 29,
kChannelPlayer0                     = 30,
kChannelPlayer1,
kChannelPlayer2,
kChannelPlayer3,
kChannelPlayer4,
kChannelPlayer5,
kChannelPlayer6,
kChannelPlayer7,
// channel of event causer
kChannelEventCauser                 = 50,
// map requires modern features to work properly
kChannelMapModernRev1                = 60,
kChannelMapModernRev2                = 61,
/////////////////////////////
kChannelTeamAFlagCaptured           = 80,
kChannelTeamBFlagCaptured,
kChannelRemoteBomb0                 = 90,
kChannelRemoteBomb1,
kChannelRemoteBomb2,
kChannelRemoteBomb3,
kChannelRemoteBomb4,
kChannelRemoteBomb5,
kChannelRemoteBomb6,
kChannelRemoteBomb7,
kChannelUser                        = 100,
kChannelUserMax                     = 1024,
kChannelMax                         = 4096,
};

typedef struct RXBUCKET
{
    unsigned int index : 14;
    unsigned int type : 3;
} RXBUCKET;
extern RXBUCKET *rxBucket;      /* pool table, [gRxBucketMax] */
extern int gRxBucketMax;        /* objects with an extension record, plus one */
extern unsigned short *bucketHead; /* [1024+1], game state pool (gamemem.c) */

typedef enum COMMAND_ID {
kCmdOff                     = 0,
kCmdOn                      = 1,
kCmdState                   = 2,
kCmdToggle                  = 3,
kCmdNotState                = 4,
kCmdLink                    = 5,
kCmdLock                    = 6,
kCmdUnlock                  = 7,
kCmdToggleLock              = 8,
kCmdStopOff                 = 9,
kCmdStopOn                  = 10,
kCmdStopNext                = 11,
kCmdCounterSector           = 12,
kCmdCallback                = 20,
kCmdRepeat                  = 21,


kCmdSpritePush              = 30,
kCmdSpriteImpact            = 31,
kCmdSpritePickup            = 32,
kCmdSpriteTouch             = 33,
kCmdSpriteSight             = 34,
kCmdSpriteProximity         = 35,
kCmdSpriteExplode           = 36,

kCmdSectorPush              = 40,
kCmdSectorImpact            = 41,
kCmdSectorEnter             = 42,
kCmdSectorExit              = 43,

kCmdWallPush                = 50,
kCmdWallImpact              = 51,
kCmdWallTouch               = 52,

kCmdNumberic                = 64, // 64: 0, 65: 1 and so on up to 255
kCmdModernFeaturesEnable    = 100, // must be in object with kChannelMapModernize RX / TX
kCmdNumbericMax             = 255,
} COMMAND_ID;

static inline bool playerRXRngIsFine(int rx) {
    return (rx >= kChannelPlayer0 && rx < kChannelPlayer7);
}

static inline bool channelRangeIsFine(int channel) {
    return (channel >= kChannelUser && channel < kChannelUserMax);
}

typedef struct EVENT {
    unsigned int index:     14; // index
    unsigned int type:      3; // type
    unsigned int cmd:       8; // cmd
    unsigned int funcID:    8; // callback
    unsigned int causer:    14; // spritenum of object which initiated this event (kCauserGame == initiated by the game)
} EVENT;

/* The event queue holds at most this many pending events (the reference's
 * non-vanilla queue is unbounded; its vanilla queue holds 1024). */
#define kPQueueSize 1024
typedef struct QUEUEITEM {
    uint32_t at0; // priority
    uint32_t nOrder; /* insertion number: equal priorities leave in insertion order */
    EVENT at4; // data
} QUEUEITEM;
extern QUEUEITEM *queueItems; /* pool table, [kPQueueSize] */
extern unsigned short *queueSpriteCount; /* pool table, [kSpritePoolCap]: queued events per sprite */

void evInit(void);
char evGetSourceState(int nType, int nIndex);
void evSend(int nIndex, int nType, int rxId, COMMAND_ID command, int causerID);
/* The reference overloads evPost and evKill:
 *   evPost(index, type, delta, COMMAND_ID, causer) -> evPost
 *   evPost(index, type, delta, CALLBACK_ID)        -> evPostCallback
 *   evKill(index, type)                            -> evKill
 *   evKill(index, type, causer)                    -> evKillCauser
 *   evKill(index, type, CALLBACK_ID)               -> evKillCallback */
void evPost(int nIndex, int nType, unsigned int nDelta, COMMAND_ID command, int causerID);
void evPostCallback(int nIndex, int nType, unsigned int nDelta, CALLBACK_ID callback);
void evProcess(unsigned int nTime);
void evKill(int a1, int a2);
void evKillCauser(int idx, int type, int causer);
void evKillCallback(int a1, int a2, CALLBACK_ID a3);
#endif
