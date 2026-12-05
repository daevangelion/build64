/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6 (the pick-up rules a pack follows); see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Drop packs (droppack.h, docs/specs/blood-droppack.md). Code unit mp. */
#include <string.h>
#include "common_game.h"
#include "actor.h"
#include "db.h"
#include "droppack.h"
#include "globals.h"
#include "levels.h"
#include "player.h"
#include "sfx.h"
#include "weapon.h"

/* The pickup item of each inventory slot (its picture when the pack holds
 * nothing else). */
static const short packSlotItem[kPackMax] = {
    kItemHealthDoctorBag, kItemDivingSuit, kItemCrystalBall, kItemBeastVision, kItemJumpBoots
};

/* The slot's charge as power-up time: the time itself, or (a charge with
 * no time, never left by a pick-up) its percentage of the full time. */
static int SlotTime(const PLAYER *pPlayer, int nPack)
{
    int nPowerUp = packItemToPowerup(nPack);
    if (nPowerUp < 0 || pPlayer->packSlots[nPack].curAmount <= 0)
        return 0;
    if (pPlayer->pwUpTime[nPowerUp] > 0)
        return pPlayer->pwUpTime[nPowerUp];
    return pPlayer->packSlots[nPack].curAmount*gPowerUpInfo[nPowerUp].bonusTime/100;
}

/* The pickup picture of weapon nWeapon: its weapon item, else the ammo item
 * that gives it (spray can, TNT, the bombs). 0 if none. */
static bool WeaponPicture(int nWeapon, spritetype *pSprite)
{
    for (int i = 1; i < kItemWeaponMax-kItemWeaponBase; i++)
    {
        const WEAPONITEMDATA *p = &gWeaponItemData[i];
        if (p->type == nWeapon && p->picnum > 0)
        {
            pSprite->picnum = p->picnum; pSprite->shade = p->shade;
            pSprite->xrepeat = p->xrepeat; pSprite->yrepeat = p->yrepeat;
            return 1;
        }
    }
    for (int i = 0; i < kItemAmmoMax-kItemAmmoBase; i++)
    {
        const AMMOITEMDATA *p = &gAmmoItemData[i];
        if (p->weaponType == nWeapon && p->picnum > 0)
        {
            pSprite->picnum = p->picnum; pSprite->shade = p->shade;
            pSprite->xrepeat = p->xrepeat; pSprite->yrepeat = p->yrepeat;
            return 1;
        }
    }
    return 0;
}

/* The pack's picture: the dead player's weapon; with the pitchfork (or
 * none, or the beast's claws) the last weapon the pack holds in the game's
 * weapon order; with no weapon the first ammo's item, else the first
 * inventory item's. */
static void PackPicture(const DROPPACK *pPack, int nWeapon, spritetype *pSprite)
{
    if (nWeapon > kWeaponPitchfork && nWeapon < kWeaponBeast && (pPack->weapons & (1u<<nWeapon))
        && WeaponPicture(nWeapon, pSprite))
        return;
    for (int w = kWeaponRemoteTNT; w > kWeaponPitchfork; w--)
        if ((pPack->weapons & (1u<<w)) && WeaponPicture(w, pSprite))
            return;
    for (int a = 0; a < kDropPackAmmo; a++)
    {
        if (pPack->ammo[a] <= 0)
            continue;
        for (int i = 0; i < kItemAmmoMax-kItemAmmoBase; i++)
        {
            const AMMOITEMDATA *p = &gAmmoItemData[i];
            if (p->type == a && p->picnum > 0)
            {
                pSprite->picnum = p->picnum; pSprite->shade = p->shade;
                pSprite->xrepeat = p->xrepeat; pSprite->yrepeat = p->yrepeat;
                return;
            }
        }
    }
    for (int s = 0; s < kPackMax; s++)
    {
        if (pPack->packAmount[s] <= 0)
            continue;
        const ITEMDATA *p = &gItemData[packSlotItem[s]-kItemBase];
        pSprite->picnum = p->picnum; pSprite->shade = p->shade;
        pSprite->xrepeat = p->xrepeat; pSprite->yrepeat = p->yrepeat;
        return;
    }
}

static void PackFree(DROPPACK *pPack)
{
    memset(pPack, 0, sizeof(*pPack));
}

void dropPackSpawn(PLAYER *pPlayer)
{
    DROPPACK pack;
    memset(&pack, 0, sizeof(pack));
    bool bAny = 0;
    for (int w = kWeaponFlare; w <= kWeaponRemoteTNT; w++)
    {
        if (pPlayer->hasWeapon[w])
        {
            pack.weapons |= 1u<<w;
            bAny = 1;
        }
    }
    for (int a = 0; a < kDropPackAmmo; a++)
    {
        int n = ClipHigh(pPlayer->ammoCount[a], gAmmoInfo[a].max);
        if (n > 0)
        {
            pack.ammo[a] = (short)n;
            bAny = 1;
        }
    }
    for (int s = 0; s < kPackMax; s++)
    {
        if (pPlayer->packSlots[s].curAmount > 0)
        {
            pack.packAmount[s] = (short)ClipHigh(pPlayer->packSlots[s].curAmount, 100);
            pack.packTime[s] = SlotTime(pPlayer, s);
            bAny = 1;
        }
    }
    if (!bAny)
        return;
    /* An entry: the first free one, else the oldest pack's. */
    DROPPACK *pEntry = NULL;
    for (int i = 0; i < kDropPackMax && !pEntry; i++)
        if (!gDropPacks->pack[i].nTicks)
            pEntry = &gDropPacks->pack[i];
    if (!pEntry)
    {
        pEntry = &gDropPacks->pack[0];
        for (int i = 1; i < kDropPackMax; i++)
            if (gDropPacks->pack[i].nTicks < pEntry->nTicks)
                pEntry = &gDropPacks->pack[i];
        if (sprite[pEntry->nSprite].statnum == kStatItem && !(sprite[pEntry->nSprite].flags&32))
            actPostSprite(pEntry->nSprite, kStatFree);
        PackFree(pEntry);
    }
    spritetype *pSprite = actSpawnFloor(pPlayer->pSprite);
    if (!pSprite)
        return;
    pSprite->type = kItemDropPack;
    PackPicture(&pack, pPlayer->curWeapon, pSprite);
    /* actDropObject's lift of a dropped item onto the floor */
    int top, bottom;
    GetSpriteExtents(pSprite, &top, &bottom);
    if (bottom >= pSprite->z)
        pSprite->z -= bottom - pSprite->z;
    pack.nSprite = pSprite->index;
    pack.nTicks = kDropPackTicks;
    *pEntry = pack;
    eng_log("game: pack drop player=%d sprite=%d tick=%d\n", pPlayer->nPlayer, pack.nSprite, gFrame);
}

DROPPACK *dropPackOf(int nSprite)
{
    if (nSprite < 0 || nSprite >= kMaxSprites)
        return NULL;
    for (int i = 0; i < kDropPackMax; i++)
        if (gDropPacks->pack[i].nTicks && gDropPacks->pack[i].nSprite == nSprite)
            return &gDropPacks->pack[i];
    return NULL;
}

char dropPackTake(PLAYER *pPlayer, spritetype *pSprite)
{
    DROPPACK *pPack = dropPackOf(pSprite->index);
    if (!pPack)
        return 0;
    bool bFit = 0;
    for (int w = kWeaponFlare; w <= kWeaponRemoteTNT; w++)
    {
        if (!(pPack->weapons & (1u<<w)) || pPlayer->hasWeapon[w])
            continue;
        /* PickupWeapon: one life leech per player in BloodBath and teams */
        if (w == kWeaponLifeLeech && gGameOptions.nGameType >= kGameTypeBloodBath && findDroppedLeech(pPlayer, NULL))
            continue;
        pPlayer->hasWeapon[w] = 1;
        bFit = 1;
        int nNewWeapon = WeaponUpgrade(pPlayer, (char)w);
        if (nNewWeapon != pPlayer->curWeapon)
        {
            pPlayer->weaponState = 0;
            pPlayer->nextWeapon = nNewWeapon;
        }
    }
    for (int a = 0; a < kDropPackAmmo; a++)
    {
        if (pPack->ammo[a] <= 0 || pPlayer->ammoCount[a] >= gAmmoInfo[a].max)
            continue;
        pPlayer->ammoCount[a] = ClipHigh(pPlayer->ammoCount[a]+pPack->ammo[a], gAmmoInfo[a].max);
        bFit = 1;
    }
    for (int s = 0; s < kPackMax; s++)
    {
        PACKINFO *pSlot = &pPlayer->packSlots[s];
        if (pPack->packAmount[s] <= 0 || pSlot->curAmount >= 100)
            continue;
        int nPowerUp = packItemToPowerup(s);
        if (nPowerUp < 0)
            pSlot->curAmount = ClipHigh(pSlot->curAmount+pPack->packAmount[s], 100);
        else
        {
            /* the charges add as power-up time, up to a full item */
            int nFull = gPowerUpInfo[nPowerUp].bonusTime;
            int nTime = ClipHigh(SlotTime(pPlayer, s)+pPack->packTime[s], nFull);
            pPlayer->pwUpTime[nPowerUp] = nTime;
            pSlot->curAmount = nTime >= nFull ? 100 : 100*nTime/nFull;
        }
        /* packAddItem's selection */
        if (pPlayer->packItemId == -1)
            pPlayer->packItemId = s;
        if (!pPlayer->packSlots[pPlayer->packItemId].curAmount)
            pPlayer->packItemId = s;
        bFit = 1;
    }
    if (!bFit)
        return 0;
    eng_log("game: pack taken player=%d sprite=%d tick=%d\n", pPlayer->nPlayer, pSprite->index, gFrame);
    PackFree(pPack);
    actPostSprite(pSprite->index, kStatFree);
    sfxPlay3DSound(pPlayer->pSprite, 775, -1, 0);
    return 1;
}

void dropPackProcess(void)
{
    for (int i = 0; i < kDropPackMax; i++)
    {
        DROPPACK *pPack = &gDropPacks->pack[i];
        if (!pPack->nTicks)
            continue;
        spritetype *pSprite = &sprite[pPack->nSprite];
        /* gone some other way (nothing in the game removes an item sprite
         * it did not make, but the entry must not outlive it) */
        if (pSprite->statnum != kStatItem || pSprite->type != kItemDropPack || (pSprite->flags&32))
        {
            PackFree(pPack);
            continue;
        }
        if (--pPack->nTicks == 0)
        {
            eng_log("game: pack expired sprite=%d tick=%d\n", pPack->nSprite, gFrame);
            actPostSprite(pPack->nSprite, kStatFree);
            PackFree(pPack);
        }
    }
}

bool dropPackIsLive(int nSprite)
{
    return dropPackOf(nSprite) != NULL;
}

int dropPackValue(int nSprite)
{
    const DROPPACK *pPack = dropPackOf(nSprite);
    if (!pPack)
        return 0;
    int nValue = 0;
    for (int w = kWeaponFlare; w <= kWeaponRemoteTNT; w++)
        if (pPack->weapons & (1u<<w))
            nValue += 25;
    for (int a = 0; a < kDropPackAmmo; a++)
        if (pPack->ammo[a] > 0 && gAmmoInfo[a].max > 0)
            nValue += 100*pPack->ammo[a]/gAmmoInfo[a].max/4;
    nValue += pPack->packAmount[kPackMedKit];
    for (int s = kPackMedKit+1; s < kPackMax; s++)
        nValue += pPack->packAmount[s]/4;
    return nValue;
}
