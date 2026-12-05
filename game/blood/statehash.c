/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/loadsave.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "sectorfx.h"
#include "actor.h"
#include "ai.h"
#include "blood.h"
#include "config.h"
#include "db.h"
#include "dude.h"
#include "endgame.h"
#include "eventq.h"
#include "gameutil.h"
#include "droppack.h"
#include "globals.h"
#include "levels.h"
#include "player.h"
#include "seq.h"
#include "statehash.h"
#include "triggers.h"
#include "warp.h"

/* game_state_hash: FNV-1a 64 over the state the save stream holds, member
 * by member, every value as the little-endian bytes of its width, so that
 * host and cart (different byte order, different bit-field allocation)
 * give the same number. References are hashed as indices; an AI state as
 * its four numbers. The world tables and the two engine generators are the
 * engine's to add (b64svc.h). */
static uint64_t nHash;

static void H8(int v) { nHash = (nHash^(uint8_t)v)*1099511628211ull; }
static void H16(int v) { H8(v); H8(v>>8); }
static void H32(int v) { H8(v); H8(v>>8); H8(v>>16); H8(v>>24); }

static void HashAIState(const AISTATE *s)
{
    if (!s) { H32(-1); return; }
    H32(aiStateNumber(s));
    H32(s->stateType); H32(s->seqId); H32(s->funcId); H32(s->stateTicks);
}

static void HashXSprite(const XSPRITE *x)
{
    H32(x->targetX); H32(x->targetY); H32(x->targetZ); H32(x->reference); H32(x->data1);
    H32(x->data2); H32(x->data3); H32(x->data4); H32(x->target); H32(x->burnTime);
    H32(x->burnSource); H32(x->height); H32(x->stateTimer); H32(x->busy); H32(x->txID);
    H32(x->rxID); H32(x->command); H32(x->state); H32(x->triggerOn); H32(x->triggerOff);
    H32(x->busyTime); H32(x->waitTime); H32(x->restState); H32(x->Interrutable);
    H32(x->respawnPending); H32(x->dropMsg); H32(x->Decoupled); H32(x->triggerOnce);
    H32(x->isTriggered); H32(x->key); H32(x->wave); H32(x->Push); H32(x->Vector); H32(x->Impact);
    H32(x->Pickup); H32(x->Touch); H32(x->Sight); H32(x->Proximity); H32(x->lSkill); H32(x->lS);
    H32(x->lB); H32(x->lT); H32(x->lC); H32(x->DudeLockout); H32(x->locked); H32(x->medium);
    H32(x->respawn); H32(x->lockMsg); H32(x->health); H32(x->dudeDeaf); H32(x->dudeAmbush);
    H32(x->dudeGuard); H32(x->dudeFlag4); H32(x->goalAng); H32(x->dodgeDir);
    HashAIState(x->aiState);
}

static void HashXSector(const XSECTOR *x)
{
    H32(x->offCeilZ); H32(x->onCeilZ); H32(x->offFloorZ); H32(x->onFloorZ); H32(x->reference);
    H32(x->state); H32(x->busy); H32(x->data); H32(x->txID); H32(x->rxID); H32(x->busyWaveA);
    H32(x->busyWaveB); H32(x->command); H32(x->triggerOn); H32(x->triggerOff); H32(x->busyTimeA);
    H32(x->waitTimeA); H32(x->restState); H32(x->interruptable); H32(x->reTriggerA);
    H32(x->reTriggerB); H32(x->amplitude); H32(x->freq); H32(x->phase); H32(x->wave);
    H32(x->shadeAlways); H32(x->shadeFloor); H32(x->shadeCeiling); H32(x->shadeWalls);
    H32(x->shade); H32(x->panAlways); H32(x->panFloor); H32(x->panCeiling); H32(x->Drag);
    H32(x->panVel); H32(x->panAngle); H32(x->Underwater); H32(x->Depth); H32(x->decoupled);
    H32(x->triggerOnce); H32(x->isTriggered); H32(x->Key); H32(x->Push); H32(x->Vector);
    H32(x->Reserved); H32(x->Enter); H32(x->Exit); H32(x->Wallpush); H32(x->color);
    H32(x->busyTimeB); H32(x->waitTimeB); H32(x->stopOn); H32(x->stopOff); H32(x->ceilpal);
    H32(x->marker0); H32(x->marker1); H32(x->Crush); H32(x->ceilXPanFrac); H32(x->ceilYPanFrac);
    H32(x->floorXPanFrac); H32(x->damageType); H32(x->floorpal); H32(x->floorYPanFrac);
    H32(x->locked); H32(x->windVel); H32(x->windAng); H32(x->windAlways); H32(x->dudeLockout);
    H32(x->bobTheta); H32(x->bobZRange); H32(x->bobSpeed); H32(x->bobAlways); H32(x->bobFloor);
    H32(x->bobCeiling); H32(x->bobRotate);
}

static void HashXWall(const XWALL *x)
{
    H32(x->reference); H32(x->state); H32(x->busy); H32(x->data); H32(x->txID); H32(x->rxID);
    H32(x->command); H32(x->triggerOn); H32(x->triggerOff); H32(x->busyTime); H32(x->waitTime);
    H32(x->restState); H32(x->interruptable); H32(x->panAlways); H32(x->panXVel); H32(x->panYVel);
    H32(x->decoupled); H32(x->triggerOnce); H32(x->isTriggered); H32(x->key); H32(x->triggerPush);
    H32(x->triggerVector); H32(x->triggerTouch); H32(x->xpanFrac); H32(x->ypanFrac); H32(x->locked);
    H32(x->dudeLockout);
}

static void HashEvent(const EVENT *e)
{
    H32(e->index); H32(e->type); H32(e->cmd); H32(e->funcID); H32(e->causer);
}

static void HashInput(const GINPUT *g)
{
    /* flag by flag: the whole-value members depend on the target's
     * bit-field order */
    const SYNCFLAGS *s = &g->syncFlags;
    const BUTTONFLAGS *b = &g->buttonFlags;
    const KEYFLAGS *k = &g->keyFlags;
    const USEFLAGS *u = &g->useFlags;
    H8(s->buttonChange); H8(s->keyChange); H8(s->useChange); H8(s->weaponChange); H8(s->mlookChange); H8(s->run);
    H16(g->forward); H32(g->q16turn); H16(g->strafe);
    H8(b->jump); H8(b->crouch); H8(b->shoot); H8(b->shoot2); H8(b->lookUp); H8(b->lookDown);
    H8(k->action); H8(k->jab); H8(k->prevItem); H8(k->nextItem); H8(k->useItem); H8(k->prevWeapon);
    H8(k->nextWeapon); H8(k->holsterWeapon); H8(k->lookCenter); H8(k->lookLeft); H8(k->lookRight);
    H8(k->spin180); H8(k->pause); H8(k->quit); H8(k->restart); H8(k->lastWeapon);
    H8(u->useBeastVision); H8(u->useCrystalBall); H8(u->useJumpBoots); H8(u->useMedKit);
    H8(g->newWeapon); H32(g->q16mlook);
}

static void HashPosture(const POSTURE *s)
{
    H32(s->frontAccel); H32(s->sideAccel); H32(s->backAccel); H32(s->pace[0]); H32(s->pace[1]);
    H32(s->bobV); H32(s->bobH); H32(s->swayV); H32(s->swayH); H32(s->eyeAboveZ); H32(s->weaponAboveZ);
    H32(s->xOffset); H32(s->zOffset); H32(s->normalJumpZ); H32(s->pwupJumpZ);
}

static void HashPlayer(const PLAYER *p)
{
    H32(p->pSprite ? (int)(p->pSprite-sprite) : -1);
    H32(p->pXSprite ? (int)(p->pXSprite-xsprite) : -1);
    H32(p->pDudeInfo >= dudeInfo && p->pDudeInfo < dudeInfo+kDudeMax-kDudeBase ? (int)(p->pDudeInfo-dudeInfo) : p->pDudeInfo ? -2 : -1);
    HashInput(&p->input);
    H32(p->used1);
    H32(p->weaponQav);
    H32(p->qavCallback);
    H8(p->isRunning);
    H32(p->posture);
    H32(p->sceneQav);
    H32(p->bobPhase);
    H32(p->bobAmp);
    H32(p->bobHeight);
    H32(p->bobWidth);
    H32(p->swayPhase);
    H32(p->swayAmp);
    H32(p->swayHeight);
    H32(p->swayWidth);
    H32(p->nPlayer);
    H32(p->nSprite);
    H32(p->lifeMode);
    H32(p->bloodlust);
    H32(p->zView);
    H32(p->zViewVel);
    H32(p->zWeapon);
    H32(p->zWeaponVel);
    H32(p->q16look);
    H32(p->q16horiz);
    H32(p->q16slopehoriz);
    H32(p->slope);
    H8(p->isUnderwater);
    for (int i = 0; i < 8; i++) H8(p->hasKey[i]);
    H8(p->hasFlag);
    for (int i = 0; i < 8; i++) H16(p->used2[i]);
    for (int i = 0; i < kDamageMax; i++) H32(p->damageControl[i]);
    H8(p->curWeapon);
    H8(p->nextWeapon);
    H32(p->weaponTimer);
    H32(p->weaponState);
    H32(p->weaponAmmo);
    for (int i = 0; i < kWeaponMax; i++) H8(p->hasWeapon[i]);
    for (int i = 0; i < kWeaponMax; i++) H32(p->weaponMode[i]);
    for (int i = 0; i < 2; i++) for (int j = 0; j < kWeaponMax; j++) H32(p->weaponOrder[i][j]);
    for (int i = 0; i < 12; i++) H32(p->ammoCount[i]);
    H8(p->qavLoop);
    H32(p->fuseTime);
    H32(p->throwTime);
    H32(p->throwPower);
    H32(p->aim.dx); H32(p->aim.dy); H32(p->aim.dz);
    H32(p->relAim.dx); H32(p->relAim.dy); H32(p->relAim.dz);
    H32(p->aimTarget);
    H32(p->aimTargetsCount);
    for (int i = 0; i < 16; i++) H16(p->aimTargets[i]);
    H32(p->deathTime);
    for (int i = 0; i < kMaxPowerUps; i++) H32(p->pwUpTime[i]);
    H32(p->fragCount);
    for (int i = 0; i < kMaxPlayers; i++) H32(p->fragInfo[i]);
    H32(p->teamId);
    H32(p->fraggerId);
    H32(p->underwaterTime);
    H32(p->bloodTime);
    H32(p->gooTime);
    H32(p->wetTime);
    H32(p->bubbleTime);
    H32(p->lastWeapon);
    H32(p->restTime);
    H32(p->kickPower);
    H32(p->laughCount);
    H32(p->spin);
    H8(p->godMode);
    H8(p->fallScream);
    H8(p->cantJump);
    H32(p->packItemTime);
    H32(p->packItemId);
    for (int i = 0; i < kPackMax; i++) { H8(p->packSlots[i].isActive); H32(p->packSlots[i].curAmount); }
    for (int i = 0; i < 3; i++) H32(p->armor[i]);
    H32(p->voodooTarget);
    H32(p->voodooTargets);
    H32(p->voodooVar1);
    H32(p->vodooVar2);
    H32(p->flickerEffect);
    H32(p->tiltEffect);
    H32(p->visibility);
    H32(p->painEffect);
    H32(p->blindEffect);
    H32(p->chokeEffect);
    H32(p->handTime);
    H8(p->hand);
    H32(p->pickupEffect);
    H8(p->flashEffect);
    H32(p->quakeEffect);
    H32(p->q16ang);
    H32(p->angold);
    H32(p->player_par);
    H32(p->nWaterPal);
    for (int i = 0; i < kModeMax; i++) for (int j = 0; j < kPostureMax; j++) HashPosture(&p->pPosture[i][j]);
}

static void HashOptions(const GAMEOPTIONS *o)
{
    H8(o->nGameType); H8(o->nDifficulty); H8(o->nDifficultyQuantity); H8(o->nDifficultyHealth);
    H32(o->nEpisode); H32(o->nLevel);
    for (int i = 0; i < (int)sizeof(o->zLevelName); i++) H8(o->zLevelName[i]);
    H32(o->nTrackNumber); H32(o->uMapCRC); H8(o->nMonsterSettings); H32(o->uGameFlags); H32(o->uNetGameFlags);
    H8(o->nWeaponSettings); H8(o->nItemSettings); H8(o->nRespawnSettings); H8(o->nTeamSettings);
    H32(o->nMonsterRespawnTime); H32(o->nWeaponRespawnTime); H32(o->nItemRespawnTime); H32(o->nSpecialRespawnTime);
    H32(o->weaponsV10x); H8(o->bFriendlyFire); H32(o->bPlayerKeys);
}

static void HashSeqInst(const SEQINST *s, int nCount)
{
    for (int i = 0; i < nCount; i++, s++)
    {
        H8(s->pSequence != NULL); H32(s->nSeq); H16(s->nCallbackID); H16(s->timeCount); H8(s->frameIndex); H8(s->isPlaying);
    }
}

uint64_t game_state_hash(void)
{
    SectorLightingUndo();
    nHash = 14695981039346656037ull;
    /* What a free record holds is not state: a saved game need not keep it
     * (build-world.md "Free slots and saved games"). Of a free sprite slot
     * (statnum MAXSTATUS) only sectnum and statnum are hashed, its xvel,
     * yvel and zvel not; of an extension record on the free list neither
     * the record nor its hit record (gXSpriteFree). */
    dbXSpriteFreeMap();
    /* the world tables, their lists and the engine's generators (saved by
     * MyLoadSave, loadsave.c) */
    H16(numsectors); H16(numwalls); H32(Numsprites); H32(build_spritepool);
    H32(randomseed); H32((int)build_wrandstate);
    for (int i = 0; i < numsectors; i++)
    {
        const sectortype *s = &sector[i];
        H16(s->wallptr); H16(s->wallnum); H32(s->ceilingz); H32(s->floorz);
        H16(s->ceilingstat); H16(s->floorstat); H16(s->ceilingpicnum); H16(s->ceilingheinum);
        H8(s->ceilingshade); H8(s->ceilingpal); H8(s->ceilingxpanning); H8(s->ceilingypanning);
        H16(s->floorpicnum); H16(s->floorheinum); H8(s->floorshade); H8(s->floorpal);
        H8(s->floorxpanning); H8(s->floorypanning); H8(s->visibility); H8(s->filler);
        H16(s->lotag); H16(s->hitag); H16(s->extra);
    }
    for (int i = 0; i < numwalls; i++)
    {
        const walltype *w = &wall[i];
        H32(w->x); H32(w->y); H16(w->point2); H16(w->nextwall); H16(w->nextsector); H16(w->cstat);
        H16(w->picnum); H16(w->overpicnum); H8(w->shade); H8(w->pal); H8(w->xrepeat); H8(w->yrepeat);
        H8(w->xpanning); H8(w->ypanning); H16(w->lotag); H16(w->hitag); H16(w->extra);
    }
    for (int i = 0; i < build_spritepool; i++)
    {
        const spritetype *p = &sprite[i];
        if (p->statnum == MAXSTATUS)
        {
            H16(p->sectnum); H16(p->statnum);
        }
        else
        {
            H32(p->x); H32(p->y); H32(p->z); H16(p->cstat); H16(p->picnum); H8(p->shade); H8(p->pal);
            H8(p->clipdist); H8(p->filler); H8(p->xrepeat); H8(p->yrepeat); H8(p->xoffset); H8(p->yoffset);
            H16(p->sectnum); H16(p->statnum); H16(p->ang); H16(p->owner); H16(p->xvel); H16(p->yvel);
            H16(p->zvel); H16(p->lotag); H16(p->hitag); H16(p->extra);
        }
        H16(prevspritesect[i]); H16(nextspritesect[i]); H16(prevspritestat[i]); H16(nextspritestat[i]);
    }
    for (int i = 0; i <= numsectors; i++) H16(headspritesect[i]);
    for (int i = 0; i <= MAXSTATUS; i++) H16(headspritestat[i]);
    /* the database (loadsave.c MyLoadSave) */
    HashOptions(&gGameOptions);
    for (int i = 0; i < numsectors; i++) H8(qsector_filler[i]);
    for (int i = 0; i < kMaxSprites; i++) H8(qsprite_filler[i]);
    H32(gVisibility); H32(gFrameClock); H32(gFrameTicks); H32(gFrame); H32(gLevelTime); H8(gPaused); H32(gbAdultContent);
    for (int i = 0; i < gBaseWallCount; i++) { H32(baseWall[i].x); H32(baseWall[i].y); }
    for (int i = 0; i < kMaxSprites; i++) { H32(baseSprite[i].x); H32(baseSprite[i].y); H32(baseSprite[i].z); }
    for (int i = 0; i < kMaxXSectors; i++) { H32(baseFloor[i]); H32(baseCeil[i]); }
    for (int i = 0; i < numsectors; i++) { H32(velFloor[i]); H32(velCeil[i]); }
    H16(gHitInfo.hitsect); H16(gHitInfo.hitwall); H16(gHitInfo.hitsprite); H32(gHitInfo.hitx); H32(gHitInfo.hity); H32(gHitInfo.hitz);
    H8(byte_1A76C6); H8(byte_1A76C8); H8(byte_1A76C7);
    for (int i = 0; i <= kMaxStatus; i++) H16(gStatCount[i]);
    for (int i = 0; i < kMaxXSprites; i++) H16(nextXSprite[i]);
    for (int i = 0; i < kMaxXWalls; i++) H16(nextXWall[i]);
    for (int i = 0; i < kMaxXSectors; i++) H16(nextXSector[i]);
    for (int i = 0; i < kMaxSprites; i++)
        if (sprite[i].statnum < kMaxStatus && sprite[i].extra > 0)
            HashXSprite(&xsprite[sprite[i].extra]);
    for (int i = 0; i < numwalls; i++)
        if (wall[i].extra > 0)
            HashXWall(&xwall[wall[i].extra]);
    for (int i = 0; i < numsectors; i++)
        if (sector[i].extra > 0)
            HashXSector(&xsector[sector[i].extra]);
    for (int i = 0; i < kMaxSprites; i++)
        if (sprite[i].statnum != MAXSTATUS) { H32(xvel[i]); H32(yvel[i]); H32(zvel[i]); }
    H32(gMapRev); H32(gSongId); H32(gSkyCount);
    /* sequences */
    HashSeqInst(siWall, kMaxXWalls);
    HashSeqInst(siMasked, kMaxXWalls);
    HashSeqInst(siCeiling, kMaxXSectors);
    HashSeqInst(siFloor, kMaxXSectors);
    HashSeqInst(siSprite, kMaxXSprites);
    int const nActive = seqActiveCount();
    H32(nActive);
    for (int i = 0; i < nActive; i++) { H8(activeList[i].type); H16(activeList[i].xindex); }
    /* actors */
    for (int i = 0; i < kMaxXSprites; i++)
        if (!dbXSpriteIsFree(i)) { H32(gSpriteHit[i].hit); H32(gSpriteHit[i].ceilhit); H32(gSpriteHit[i].florhit); }
    for (int i = 0; i < kMaxSectors+1; i++) H16(gAffectedSectors[i]);
    for (int i = 0; i < kMaxXWalls; i++) H16(gAffectedXWalls[i]);
    H32(gPostCount);
    for (int i = 0; i < kMaxSprites; i++) { H16(gPost[i].nSprite); H16(gPost[i].nStatus); }
    /* AI */
    for (int i = 0; i < kMaxXSprites; i++)
    {
        H32(cumulDamage[i]); H32(gDudeSlope[i]);
        H32(gDudeExtra[i].clock); H32(gDudeExtra[i].stats.thinkTime); H8(gDudeExtra[i].stats.active);
        H8(gDudeExtra[i].teslaHit); H8(gDudeExtra[i].sfx_priority);
    }
    /* counters */
    H32(gSecretMgr.nAllSecrets); H32(gSecretMgr.nNormalSecretsFound); H32(gSecretMgr.nSuperSecretsFound);
    H32(gKillMgr.at0); H32(gKillMgr.at4);
    /* events, in leaving order */
    uint32_t nEvents = evQueueCount();
    H32(nEvents);
    for (uint32_t i = 0; i < nEvents; i++)
    {
        uint32_t nTime;
        EVENT event;
        evQueueItem(i, &nTime, &event);
        H32(nTime);
        HashEvent(&event);
    }
    for (int i = 0; i < gRxBucketMax; i++) { H32(rxBucket[i].index); H32(rxBucket[i].type); }
    for (int i = 0; i <= 1024; i++) H16(bucketHead[i]);
    /* levels */
    H32(gNextLevel);
    /* players */
    for (int i = 0; i < kMaxPlayers; i++) H32(gPlayerScores[i]);
    H32(gNetPlayers);
    for (int i = 0; i < kMaxPlayers; i++)
    {
        H32(gProfile[i].nAutoAim); H32(gProfile[i].nWeaponSwitch); H32(gProfile[i].skill);
        for (int j = 0; j < MAXPLAYERNAME; j++) H8(gProfile[i].name[j]);
        HashPlayer(&gPlayer[i]);
    }
    /* triggers */
    H32(gBusyCount);
    for (int i = 0; i < kMaxBusyCount; i++) { H32(gBusy[i].at0); H32(gBusy[i].at4); H32(gBusy[i].at8); H32(gBusy[i].atc); }
    for (int i = 0; i < kMaxXSectors; i++) H32(basePath[i]);
    /* warp */
    for (int i = 0; i < kMaxPlayers; i++)
    {
        H32(gStartZone[i].x); H32(gStartZone[i].y); H32(gStartZone[i].z); H16(gStartZone[i].sectnum); H16(gStartZone[i].ang);
    }
    for (int i = 0; i < kMaxSectors; i++) { H16(gUpperLink[i]); H16(gLowerLink[i]); }
    /* drop packs (droppack.h), only while the option is on: off, the hash
     * is the one before the option existed */
    if (dropPacksOn())
    {
        H32(gDropPacks->bOn);
        for (int i = 0; i < kDropPackMax; i++)
        {
            const DROPPACK *p = &gDropPacks->pack[i];
            H16(p->nSprite); H16(p->nTicks); H16(p->weapons);
            for (int j = 0; j < kDropPackAmmo; j++) H16(p->ammo[j]);
            for (int j = 0; j < kPackMax; j++) { H16(p->packAmount[j]); H32(p->packTime[j]); }
        }
    }
    return nHash;
}
