/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_PLAYER_H
#define BLOOD_PLAYER_H
#include "actor.h"
#include "blood.h"
#include "common_game.h"
#include "config.h"
#include "controls.h"
#include "db.h"
#include "dude.h"
#include "levels.h"
#include "qav.h"

// life modes of the player
enum
{
    kModeHuman       = 0,
    kModeBeast       = 1,
    kModeHumanShrink = 2,
    kModeHumanGrown  = 3,
    kModeMax         = 4,
};

// postures
enum
{
    kPostureStand  = 0,
    kPostureSwim   = 1,
    kPostureCrouch = 2,
    kPostureMax    = 3,
};

// inventory pack
enum
{
    kPackBase        = 0,
    kPackMedKit      = kPackBase,
    kPackDivingSuit  = 1,
    kPackCrystalBall = 2,
    kPackBeastVision = 3,
    kPackJumpBoots   = 4,
    kPackMax         = 5,
};

// screen effects
enum
{
    kPlayerEffectPickup             = 0,
    kPlayerEffectPain,
    kPlayerEffectChoke,
    kPlayerEffectBlind,
    kPlayerEffectTilt,
    kPlayerEffectQuake,
    kPlayerEffectBright,
    kPlayerEffectDelirium,
    kPlayerEffectFlicker,
    kPlayerEffectFlash,
    kPlayerEffectMax,
};

typedef struct PACKINFO
{
    bool isActive;       // is active (0/1)
    int  curAmount;      // remaining percent
} PACKINFO;

typedef struct POSTURE
{
    int frontAccel;
    int sideAccel;
    int backAccel;
    int pace[2];
    int bobV;
    int bobH;
    int swayV;
    int swayH;
    int eyeAboveZ;
    int weaponAboveZ;
    int xOffset;
    int zOffset;
    int normalJumpZ;
    int pwupJumpZ;
} POSTURE;

extern POSTURE gPostureDefaults[kModeMax][kPostureMax];

enum
{
    kWeaponNone         = 0,
    kWeaponPitchfork    = 1,
    kWeaponFlare        = 2,
    kWeaponShotgun      = 3,
    kWeaponTommy        = 4,
    kWeaponNapalm       = 5,
    kWeaponTNT          = 6,
    kWeaponSprayCan     = 7,
    kWeaponTesla        = 8,
    kWeaponLifeLeech    = 9,
    kWeaponVoodoo       = 10,
    kWeaponProxyTNT     = 11,
    kWeaponRemoteTNT    = 12,
    kWeaponBeast        = 13,
    kWeaponMax          = 14,
};

typedef struct PLAYER
{
    spritetype*         pSprite;
    XSPRITE*            pXSprite;
    DUDEINFO*           pDudeInfo;
    GINPUT              input;
    int                 used1;  // something related to game checksum
    int                 weaponQav;
    int                 qavCallback;
    bool                isRunning;
    int                 posture;   // stand, crouch, swim
    int                 sceneQav;  // by NoOne: used to keep qav id
    int                 bobPhase;
    int                 bobAmp;
    int                 bobHeight;
    int                 bobWidth;
    int                 swayPhase;
    int                 swayAmp;
    int                 swayHeight;
    int                 swayWidth;
    int                 nPlayer;  // Connect id
    int                 nSprite;
    int                 lifeMode;
    int                 bloodlust;  // ---> useless
    int                 zView;
    int                 zViewVel;
    int                 zWeapon;
    int                 zWeaponVel;
    fix16_t             q16look;
    fix16_t             q16horiz;       // horiz
    fix16_t             q16slopehoriz;  // horizoff
    int                 slope;
    bool                isUnderwater;
    bool                hasKey[8];
    char                hasFlag;
    short               used2[8];  // ??
    int                 damageControl[kDamageMax];
    char                curWeapon;
    char                nextWeapon;
    int                 weaponTimer;
    int                 weaponState;
    int                 weaponAmmo;  //rename
    bool                hasWeapon[kWeaponMax];
    int                 weaponMode[kWeaponMax];
    int                 weaponOrder[2][kWeaponMax];
    int                 ammoCount[12];
    bool                qavLoop;
    int                 fuseTime;
    int                 throwTime;
    int                 throwPower;
    Aim                 aim;  // world
    Aim                 relAim;  // relative
    int                 aimTarget;  // aim target sprite
    int                 aimTargetsCount;
    short               aimTargets[16];
    int                 deathTime;
    int                 pwUpTime[kMaxPowerUps];
    int                 fragCount;
    int                 fragInfo[kMaxPlayers];
    int                 teamId;
    int                 fraggerId;
    int                 underwaterTime;
    int                 bloodTime;  // --> useless
    int                 gooTime;    // --> useless
    int                 wetTime;    // --> useless
    int                 bubbleTime;
    int                 lastWeapon; // at306;
    int                 restTime;
    int                 kickPower;
    int                 laughCount;
    int                 spin;  // turning around
    bool                godMode;
    bool                fallScream;
    bool                cantJump;
    int                 packItemTime;  // pack timer
    int                 packItemId;    // pack id 1: diving suit, 2: crystal ball, 3: beast vision 4: jump boots
    PACKINFO            packSlots[kPackMax];
    int                 armor[3];      // armor
    int                 voodooTarget;
    int                 voodooTargets;  // --> useless
    int                 voodooVar1;     // --> useless
    int                 vodooVar2;      // --> useless
    int                 flickerEffect;
    int                 tiltEffect;
    int                 visibility;
    int                 painEffect;
    int                 blindEffect;
    int                 chokeEffect;
    int                 handTime;
    bool                hand;  // if true, there is hand start choking the player
    int                 pickupEffect;
    bool                flashEffect;  // if true, reduce pPlayer->visibility counter; originally 32-bit
    int                 quakeEffect;
    fix16_t             q16ang;
    int                 angold;
    int                 player_par;
    int                 nWaterPal;
    POSTURE             pPosture[kModeMax][kPostureMax];
} PLAYER;

#define MAXPLAYERNAME 16
typedef struct PROFILE
{
    int  nAutoAim;
    int  nWeaponSwitch;
    int  skill;
    char name[MAXPLAYERNAME];
} PROFILE;

typedef struct AMMOINFO
{
    int         max;
    signed char vectorType;
} AMMOINFO;

typedef struct POWERUPINFO
{
    short picnum;
    bool  pickupOnce;
    int   bonusTime;
    int   maxTime;
} POWERUPINFO;

void playerResetPosture(PLAYER* pPlayer);

/* [kMaxPlayers] each, game state pool (gamemem.c): the resident image has
 * no room for them in bss. gPlayerTemp keeps the players' state between
 * levels (blood.c). */
extern PLAYER *gPlayer;
extern PLAYER *gPlayerTemp;
extern PLAYER *gMe, *gView;

extern PROFILE gProfile[kMaxPlayers];

extern bool gBlueFlagDropped;
extern bool gRedFlagDropped;

extern int         gPlayerScores[kMaxPlayers];
extern ClockTicks  gPlayerScoreTicks[kMaxPlayers];
extern AMMOINFO    gAmmoInfo[];
/* What an armour item gives (player.c; read by the server bots too): per
 * kind 0, 1, 2 the amount added and the cap (<<4): at0/at4, at8/atc,
 * at10/at14 for kinds 0, 1, 2 as PickupItem applies them. */
typedef struct ARMORDATA {
    int at0;
    int at4;
    int at8;
    int atc;
    int at10;
    int at14;
} ARMORDATA;
extern ARMORDATA armorData[5];
extern POWERUPINFO gPowerUpInfo[kMaxPowerUps];

/* The reference overloads IsTargetTeammate:
 *   IsTargetTeammate(PLAYER *, spritetype *)     -> IsTargetTeammatePlayer
 *   IsTargetTeammate(spritetype *, spritetype *) -> IsTargetTeammate */
static inline bool IsTargetTeammatePlayer(PLAYER *pSourcePlayer, spritetype *pTargetSprite)
{
    if (pSourcePlayer == NULL)
        return false;
    if (!IsPlayerSprite(pTargetSprite))
        return false;
    if (gGameOptions.nGameType == kGameTypeCoop || gGameOptions.nGameType == kGameTypeTeams)
    {
        PLAYER *pTargetPlayer = &gPlayer[pTargetSprite->type - kDudePlayer1];
        if (pSourcePlayer != pTargetPlayer)
        {
            if (gGameOptions.nGameType == kGameTypeCoop)
                return true;
            if (gGameOptions.nGameType == kGameTypeTeams && (pSourcePlayer->teamId & 3) == (pTargetPlayer->teamId & 3))
                return true;
        }
    }

    return false;
}

static inline bool IsTargetTeammate(spritetype *pSourceSprite, spritetype *pTargetSprite)
{
    if (!IsPlayerSprite(pSourceSprite))
        return false;
    PLAYER *pSourcePlayer = &gPlayer[pSourceSprite->type - kDudePlayer1];
    return IsTargetTeammatePlayer(pSourcePlayer, pTargetSprite);
}

int         powerupCheck(PLAYER *pPlayer, int nPowerUp);
char        powerupActivate(PLAYER *pPlayer, int nPowerUp);
void        powerupDeactivate(PLAYER *pPlayer, int nPowerUp);
void        powerupSetState(PLAYER *pPlayer, int nPowerUp, char bState);
void        powerupProcess(PLAYER *pPlayer);
void        powerupClear(PLAYER *pPlayer);
void        powerupInit(void);
int         packItemToPowerup(int nPack);
int         powerupToPackItem(int nPowerUp);
char        packAddItem(PLAYER *pPlayer, unsigned int nPack);
int         packCheckItem(PLAYER *pPlayer, int nPack);
char        packItemActive(PLAYER *pPlayer, int nPack);
void        packUseItem(PLAYER *pPlayer, int nPack);
void        packPrevItem(PLAYER *pPlayer);
void        packNextItem(PLAYER *pPlayer);
char        playerSeqPlaying(PLAYER *pPlayer, int nSeq);
void        playerSetRace(PLAYER *pPlayer, int nLifeMode);
void        playerSetGodMode(PLAYER *pPlayer, char bGodMode);
void        playerResetInertia(PLAYER *pPlayer);
void        playerCorrectInertia(PLAYER *pPlayer, vec3_t const *oldpos);
/* default: bNewLevel = 0 */
void        playerStart(int nPlayer, int bNewLevel);
void        playerResetScores(int nPlayer);
void        playerReset(PLAYER *pPlayer);
void        playerInit(int nPlayer, unsigned int a2);
char        findDroppedLeech(PLAYER *a1, spritetype *a2);
char        PickupItem(PLAYER *pPlayer, spritetype *pItem);
char        PickupAmmo(PLAYER *pPlayer, spritetype *pAmmo);
char        PickupWeapon(PLAYER *pPlayer, spritetype *pWeapon);
void        PickUp(PLAYER *pPlayer, spritetype *pSprite);
void        CheckPickUp(PLAYER *pPlayer);
int         ActionScan(PLAYER *pPlayer, int *a2, int *a3);
void        ProcessInput(PLAYER *pPlayer);
void        playerProcess(PLAYER *pPlayer);
/* Online play (player.c): set while game_net_predict runs the player's own
 * movement; the usercmd's first prediction (movement sounds). */
extern int gNetPredict, gNetPredictFirst;
void        playerLatchInput(PLAYER *pPlayer, const GINPUT *pInput);
void        playerMoveSound(PLAYER *pPlayer, int nSound, int a3, int a4);
/* Whether slot nPlayer is in the match (the connect list). */
bool        playerSlotActive(int nPlayer);
spritetype *playerFireMissile(PLAYER *pPlayer, int a2, int a3, int a4, int a5, int a6);
spritetype *playerFireThing(PLAYER *pPlayer, int a2, int a3, int thingType, int a5);
void        playerFrag(PLAYER *pKiller, PLAYER *pVictim);
void        FragPlayer(PLAYER *pPlayer, int nSprite);
int         playerDamageArmor(PLAYER *pPlayer, DAMAGE_TYPE nType, int nDamage);
spritetype *playerDropFlag(PLAYER *pPlayer, int a2);
int         playerDamageSprite(int nSource, PLAYER *pPlayer, DAMAGE_TYPE nDamageType, int nDamage);
int         UseAmmo(PLAYER *pPlayer, int nAmmoType, int nDec);
void        voodooTarget(PLAYER *pPlayer);
int         playerEffectGet(PLAYER* pPlayer, int nEffect);
void        playerEffectSet(PLAYER* pPlayer, int nEffect, int nTime);
void        playerLandingSound(PLAYER *pPlayer);
void        playerHandChoke(PLAYER *pPlayer);
#endif
