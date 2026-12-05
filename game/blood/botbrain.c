/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Server bots, the game side's tables (docs/specs/blood-bots.md 6.3-6.4,
 * BOTS.md 4 and 9): the weapon table, what an item is worth to a player
 * (the pickup rules of PickupWeapon, PickupAmmo, PickupItem, player.c), the
 * facts, the action and goal tables and the goal scores. Pure functions of
 * the game state and the engine's view: no game random number, no write.
 * Server builds only (module.mk). */
#if !defined(B64_HOST) || defined(B64_PC)
#error "game/blood/botbrain.c is for the server build only"
#endif
#include "common_game.h"
#include "actor.h"
#include "db.h"
#include "droppack.h"
#include "levels.h"
#include "player.h"
#include "bot.h"

char BannedUnderwater(int nWeapon); /* weapon.c */

/* ---- weapons (BOTS.md 4: measured on BB1 at 1,024, no armour) ----
 * range, speed (units a tick), splash: xy units; refire: ticks; damage:
 * health a shot; rating: damage a second held at 1,024 (the 150-tick hold
 * / 5), lowered for the pitchfork (tine range 1,152) and raised for
 * nothing else. The ammunition type is weaponModes[w].at4 (weapon.c),
 * which is w - 1 for every weapon but the pitchfork (none). */
typedef struct
{
    uint8_t valid, hitscan, thrown, detonate, self_splash;
    int range, speed, splash, refire, damage, rating;
} WEAPONROW;
static const WEAPONROW aWeapon[13][2] = {
    /*      valid hit thr det self  range  speed splash refire dmg rating */
    [1] = { { 1, 1, 0, 0, 0,  1152,    0,    0, 12,  51,  40 }, { 1, 1, 0, 0, 0,  1152,    0,    0, 12,  51,  40 } },
    [2] = { { 1, 0, 0, 0, 0, 16384,  768,    0, 15,  45,  30 }, { 1, 0, 0, 0, 1, 16384,  597, 1920, 15,  58,  40 } },
    [3] = { { 1, 1, 0, 0, 0,  4096,    0,    0, 17,  64, 115 }, { 1, 1, 0, 0, 0,  3072,    0,    0, 26, 192, 100 } },
    [4] = { { 1, 1, 0, 0, 0,  8192,    0,    0,  2,  12, 180 }, { 1, 1, 0, 0, 0,  6144,    0,    0,  2,  20, 200 } },
    [5] = { { 1, 0, 0, 0, 1, 16384,  597, 2400, 15, 447, 160 }, { 1, 0, 1, 0, 1,  4096,  208, 2400, 15,  77, 100 } },
    [6] = { { 1, 0, 1, 0, 1,  4096,  170, 2400, 30, 337, 100 }, { 0, 0, 0, 0, 0,     0,    0,    0,  0,   0,   0 } },
    [7] = { { 1, 0, 0, 0, 0,   640,  273,    0,  1,   3,  27 }, { 1, 0, 1, 0, 1,  4096,  170, 2880, 18,  55,  60 } },
    [8] = { { 1, 0, 0, 0, 0, 16384,  682,    0,  3,  21, 217 }, { 1, 0, 0, 0, 0, 16384,  682,    0, 41, 176, 106 } },
    [9] = { { 1, 0, 0, 0, 0, 16384,  682,    0,  4,  13,  70 }, { 1, 0, 1, 0, 0,  1024,   26,    0, 26, 500,  60 } },
    [10] = { { 1, 1, 0, 0, 0, 8192,    0,    0, 14,  30,  28 }, { 1, 1, 0, 0, 0,  8192,    0,    0, 26, 197,  45 } },
    [11] = { { 1, 0, 1, 0, 1, 4096,  170, 2400, 24, 100,  40 }, { 1, 0, 0, 0, 1,     0,    0, 2400, 10, 100,  30 } },
    [12] = { { 1, 0, 1, 1, 1, 4096,  170, 2400, 16, 250,  50 }, { 1, 0, 0, 1, 1,     0,    0, 2400, 12, 250,  40 } },
};

static int WeaponAmmo(int nWeapon)
{
    return nWeapon >= 2 && nWeapon <= 12 ? nWeapon-1 : -1;
}

void game_bot_weapon(int32_t weapon, int32_t alt, game_bot_weapon_t *out)
{
    memset(out, 0, sizeof(*out));
    if (weapon < 1 || weapon > 12 || alt < 0 || alt > 1)
        return;
    const WEAPONROW *r = &aWeapon[weapon][alt];
    out->valid = r->valid;
    out->ammo_type = (uint8_t)ClipLow(WeaponAmmo(weapon), 0);
    out->hitscan = r->hitscan;
    out->alt = (uint8_t)alt;
    out->thrown = r->thrown;
    out->detonate = r->detonate;
    out->self_splash = r->self_splash;
    out->range = r->range;
    out->speed = r->speed;
    out->splash = r->splash;
    out->refire_ticks = r->refire;
    out->damage = r->damage;
    out->rating = r->rating;
}

/* CheckWeaponAmmo's test (weapon.c), and the underwater ban of WeaponIsEquipable. */
static int WeaponLoaded(PLAYER *p, int nWeapon)
{
    if (nWeapon < 1 || nWeapon > 12 || !p->hasWeapon[nWeapon])
        return 0;
    if (p->isUnderwater && BannedUnderwater(nWeapon))
        return 0;
    int nAmmo = WeaponAmmo(nWeapon);
    return nAmmo < 0 || p->ammoCount[nAmmo] > 0;
}

int botBestWeapon(int nPlayer)
{
    PLAYER *p = &gPlayer[nPlayer];
    int nBest = 0;
    for (int w = 1; w <= 12; w++)
        if (WeaponLoaded(p, w) && (!nBest || aWeapon[w][0].rating > aWeapon[nBest][0].rating))
            nBest = w;
    return nBest;
}

/* ---- items ---- */

static int ItemClass(int nType, int *pId, int *pAmount)
{
    *pId = 0;
    *pAmount = 0;
    if (nType >= kItemWeaponBase && nType < kItemWeaponMax)
    {
        WEAPONITEMDATA *d = &gWeaponItemData[nType-kItemWeaponBase];
        *pId = d->type;
        *pAmount = d->count;
        return GAME_BOT_ITEM_WEAPON;
    }
    if (nType >= kItemAmmoBase && nType < kItemAmmoMax)
    {
        AMMOITEMDATA *d = &gAmmoItemData[nType-kItemAmmoBase];
        *pId = d->type;
        *pAmount = d->count;
        return GAME_BOT_ITEM_AMMO;
    }
    int n = nType-kItemBase;
    switch (nType)
    {
    case kItemKeySkull: case kItemKeyEye: case kItemKeyFire: case kItemKeyDagger:
    case kItemKeySpider: case kItemKeyMoon: case kItemKeyKey7:
        *pId = nType-99; /* hasKey index */
        *pAmount = 1;
        return GAME_BOT_ITEM_KEY;
    case kItemHealthMedPouch: case kItemHealthLifeEssense: case kItemHealthLifeSeed: case kItemHealthRedPotion:
        *pId = n;
        *pAmount = gPowerUpInfo[n].bonusTime;
        return GAME_BOT_ITEM_HEALTH;
    case kItemHealthDoctorBag: case kItemJumpBoots: case kItemDivingSuit: case kItemCrystalBall: case kItemBeastVision:
        *pId = gItemData[n].packSlot;
        *pAmount = 100;
        return GAME_BOT_ITEM_INVENTORY;
    case kItemArmorBasic: case kItemArmorBody: case kItemArmorFire: case kItemArmorSpirit: case kItemArmorSuper:
    {
        ARMORDATA *a = &armorData[nType-kItemArmorBasic];
        *pId = nType-kItemArmorBasic;
        *pAmount = (a->at0+a->at8+a->at10)>>4;
        return GAME_BOT_ITEM_ARMOR;
    }
    case kItemFlagABase: case kItemFlagBBase: case kItemFlagA: case kItemFlagB:
        *pId = nType-kItemFlagABase;
        *pAmount = 1;
        return GAME_BOT_ITEM_FLAG;
    default:
        /* power-up kind = power-up index - 12 (game_bot_self_t.powerups) */
        *pId = ClipLow(n-12, 0);
        *pAmount = gPowerUpInfo[n].bonusTime/kTicsPerFrame;
        return GAME_BOT_ITEM_POWERUP;
    }
}

/* The live dropped packs (droppack.h; code unit mp, loaded in a match),
 * in item-list order: the sprite of the k-th, -1 past the last; their
 * count when k < 0. */
static int LivePack(int k)
{
    if (!dropPacksOn())
        return k < 0 ? 0 : -1;
    int n = 0;
    for (int i = headspritestat[kStatItem]; i >= 0; i = nextspritestat[i])
    {
        if (sprite[i].type != kItemDropPack || !dropPackIsLive(i))
            continue;
        if (n == k)
            return i;
        n++;
    }
    return k < 0 ? n : -1;
}

int32_t game_bot_items(game_bot_item_t *out, int32_t max)
{
    int nCount = gBotItemCount+LivePack(-1);
    if (!out)
        return nCount;
    int n = ClipHigh(nCount, max);
    for (int i = 0; i < n; i++)
        botItemDescribe(i, &out[i]);
    return n;
}

void botItemDescribe(int nItem, game_bot_item_t *o)
{
    memset(o, 0, sizeof(*o));
    if (nItem >= gBotItemCount)
    {
        int nSprite = LivePack(nItem-gBotItemCount);
        o->sprite = o->sector = -1;
        if (nSprite < 0)
            return;
        spritetype *s = &sprite[nSprite];
        o->sprite = (int16_t)nSprite;
        o->sector = s->sectnum;
        o->x = s->x;
        o->y = s->y;
        o->z = s->z;
        o->cls = GAME_BOT_ITEM_PACK;
        o->amount = (int16_t)ClipHigh(dropPackValue(nSprite), 32767);
        o->present = 1;
        return;
    }
    if (nItem < 0)
    {
        o->sprite = o->sector = -1;
        return;
    }
    const BOTITEM *b = &gBotItems[nItem];
    const spritetype *s = &sprite[b->nSprite];
    int nId, nAmount;
    o->sprite = b->nSprite;
    o->sector = b->nSector;
    o->x = b->x;
    o->y = b->y;
    o->z = b->z;
    o->cls = (uint8_t)ItemClass(b->nType, &nId, &nAmount);
    o->id = (uint8_t)nId;
    o->amount = (int16_t)ClipHigh(nAmount, 32767);
    o->respawn_ticks = b->nRespawn;
    /* taken items wait in kStatRespawn (or are freed, their slot reused) */
    o->present = s->statnum == kStatItem && s->type == b->nType && s->x == b->x && s->y == b->y;
}

/* Powers a bot should not seek: delirium (28), the unused ones. */
static int PowerupWorth(int nPowerUp)
{
    switch (nPowerUp+kItemBase)
    {
    case kItemDeathMask: return 120;
    case kItemShadowCloak: case kItemTwoGuns: case kItemReflectShots: return 80;
    case kItemFeatherFall: case kItemGasMask: return 15;
    case kItemShroomDelirium: return 0;
    default: return nPowerUp+kItemBase == kItemArmorAsbest ? 30 : 0;
    }
}

/* A pack's worth to one player: dropPackValue's scale (25 a weapon, a
 * quarter of the percent of an ammunition type's maximum, the medkit's
 * charge, a quarter of another item's), counting only what dropPackTake
 * would give this player (droppack.c): weapons he lacks (one life leech in
 * BloodBath), ammunition below its maximum, pack slots not full. 0: the
 * pack would stay where it lies. */
static int PackWorth(PLAYER *p, int nSprite)
{
    const DROPPACK *pPack = dropPackOf(nSprite);
    if (!pPack)
        return 0;
    int nWorth = 0;
    for (int w = kWeaponFlare; w <= kWeaponRemoteTNT; w++)
    {
        if (!(pPack->weapons & (1u<<w)) || p->hasWeapon[w])
            continue;
        if (w == kWeaponLifeLeech && gGameOptions.nGameType >= kGameTypeBloodBath && findDroppedLeech(p, NULL))
            continue;
        nWorth += 25;
    }
    for (int a = 0; a < kDropPackAmmo; a++)
    {
        int nRoom = gAmmoInfo[a].max-p->ammoCount[a];
        if (pPack->ammo[a] > 0 && nRoom > 0)
            nWorth += ClipLow(100*ClipHigh(pPack->ammo[a], nRoom)/gAmmoInfo[a].max/4, 1);
    }
    for (int s = 0; s < kPackMax; s++)
    {
        int nRoom = 100-p->packSlots[s].curAmount;
        if (pPack->packAmount[s] > 0 && nRoom > 0)
            nWorth += s == kPackMedKit ? ClipHigh(pPack->packAmount[s], nRoom) : ClipLow(ClipHigh(pPack->packAmount[s], nRoom)/4, 1);
    }
    return nWorth;
}

/* What item nItem is worth to the player now, in health points (a weapon:
 * its rating's share; ammunition: what it adds for a weapon owned). */
int32_t game_bot_item_value(int32_t player, int32_t item)
{
    if (player < 0 || player >= kMaxPlayers)
        return 0;
    PLAYER *p = &gPlayer[player];
    if (!p->pSprite || !p->pXSprite || p->pXSprite->health <= 0)
        return 0;
    game_bot_item_t it;
    botItemDescribe(item, &it);
    if (!it.present)
        return 0;
    if (it.cls == GAME_BOT_ITEM_PACK)
        return PackWorth(p, it.sprite);
    const BOTITEM *b = &gBotItems[item];
    int n = b->nType-kItemBase;
    switch (it.cls)
    {
    case GAME_BOT_ITEM_WEAPON:
    {
        int w = it.id, nAmmo = WeaponAmmo(w);
        if (!p->hasWeapon[w])
            return 20+aWeapon[w][0].rating/2;
        /* PickupWeapon: an owned one only refills, and not under option 1 */
        if (gGameOptions.nWeaponSettings != 2 && gGameOptions.nWeaponSettings != 3 && !it.respawn_ticks)
            return 0;
        if (nAmmo < 0 || p->ammoCount[nAmmo] >= gAmmoInfo[nAmmo].max)
            return 0;
        return 5+scale(15, ClipHigh(it.amount, gAmmoInfo[nAmmo].max-p->ammoCount[nAmmo]), gAmmoInfo[nAmmo].max);
    }
    case GAME_BOT_ITEM_AMMO:
    {
        AMMOITEMDATA *d = &gAmmoItemData[b->nType-kItemAmmoBase];
        int a = it.id;
        if (p->ammoCount[a] >= gAmmoInfo[a].max)
            return 0;
        int bOwned = 0;
        for (int w = 2; w <= 12; w++)
            bOwned |= p->hasWeapon[w] && WeaponAmmo(w) == a;
        if (d->weaponType && !p->hasWeapon[d->weaponType])
            return 15+aWeapon[d->weaponType][0].rating/4; /* it gives the weapon too */
        if (!bOwned)
            return 0;
        return 5+scale(25, ClipHigh(it.amount, gAmmoInfo[a].max-p->ammoCount[a]), gAmmoInfo[a].max)
            + (p->ammoCount[a] == 0 ? 15 : 0);
    }
    case GAME_BOT_ITEM_HEALTH:
    {
        /* actHealDude: up to the item's maximum */
        int nHealth = p->pXSprite->health>>4, nMax = gPowerUpInfo[n].maxTime;
        if (nHealth >= nMax)
            return 0;
        return ClipHigh(gPowerUpInfo[n].bonusTime, nMax-nHealth);
    }
    case GAME_BOT_ITEM_ARMOR:
    {
        ARMORDATA *a = &armorData[it.id];
        int v = ClipLow(ClipHigh(a->at0, a->at4-p->armor[0]), 0)+ClipLow(ClipHigh(a->at8, a->atc-p->armor[1]), 0)
            + ClipLow(ClipHigh(a->at10, a->at14-p->armor[2]), 0);
        return (v>>4)/2;
    }
    case GAME_BOT_ITEM_POWERUP:
        if (gPowerUpInfo[n].pickupOnce && powerupCheck(p, n) > 0)
            return 0;
        return PowerupWorth(n);
    case GAME_BOT_ITEM_INVENTORY:
        /* packAddItem: only when the slot is not full; the crystal ball
         * not in single player */
        if (p->packSlots[it.id].curAmount >= 100)
            return 0;
        return it.id == kPackMedKit ? 40 : it.id == kPackJumpBoots ? 15 : 10;
    case GAME_BOT_ITEM_KEY:
        return p->hasKey[it.id] ? 0 : 10;
    case GAME_BOT_ITEM_FLAG:
        /* the other team's flag (teams only); its own base when carrying one */
        if (gGameOptions.nGameType != kGameTypeTeams)
            return 0;
        if ((b->nType == kItemFlagABase && p->teamId == 1) || (b->nType == kItemFlagBBase && p->teamId == 0))
            return 50;
        if ((b->nType == kItemFlagABase && p->teamId == 0 && (p->hasFlag & 2))
            || (b->nType == kItemFlagBBase && p->teamId == 1 && (p->hasFlag & 1)))
            return 100;
        return 0;
    default:
        return 0;
    }
}

/* ---- facts, actions, goals ---- */

enum
{
    F_ALIVE, F_DEAD, F_ENEMY_KNOWN, F_ENEMY_VISIBLE, F_ENEMY_NEAR, F_ENEMY_DOWN, F_ARMED, F_BEST_WEAPON,
    F_GOOD_WEAPON, F_AMMO_LOW, F_HEALTH_LOW, F_HURT, F_ARMOR_LOW, F_POWERED, F_KNOW_WEAPON, F_KNOW_AMMO,
    F_KNOW_HEALTH, F_KNOW_ARMOR, F_KNOW_POWERUP, F_KNOW_INVENTORY, F_KNOW_PACK, F_HAS_MEDKIT, F_UNDER_FIRE,
    F_SAFE, F_ROAMED, F_LOOTED, F_STOCKED,
};
#define B(f) (1ull << (f))

enum { G_RESPAWN, G_FRAG, G_WEAPON, G_AMMO, G_HEAL, G_ARMOR, G_POWERUP, G_FLEE, G_ROAM, G_PACK, G_INVENTORY, G_COUNT };

static const game_bot_goal_t aGoals[G_COUNT] = {
    [G_RESPAWN] = { "respawn", B(F_ALIVE), 0 },
    [G_FRAG] = { "frag", B(F_ENEMY_DOWN), 0 },
    [G_WEAPON] = { "weapon", B(F_GOOD_WEAPON), 0 },
    [G_AMMO] = { "ammo", 0, B(F_AMMO_LOW) },
    [G_HEAL] = { "heal", 0, B(F_HURT) },
    [G_ARMOR] = { "armour", 0, B(F_ARMOR_LOW) },
    [G_POWERUP] = { "power-up", B(F_POWERED), 0 },
    [G_FLEE] = { "flee", B(F_SAFE), 0 },
    [G_ROAM] = { "roam", B(F_ROAMED), 0 },
    [G_PACK] = { "get pack", B(F_LOOTED), 0 },
    [G_INVENTORY] = { "inventory", B(F_STOCKED), 0 },
};

#define ALIVE B(F_ALIVE)
static const game_bot_action_t aActions[] = {
    /* name, pre_set, pre_clear, eff_set, eff_clear, cost, exec, arg */
    { "respawn", B(F_DEAD), 0, ALIVE, B(F_DEAD), 1, GAME_BOT_EXEC_RESPAWN, 0 },
    { "select best", ALIVE, B(F_BEST_WEAPON), B(F_BEST_WEAPON)|B(F_ARMED), 0, 5, GAME_BOT_EXEC_SELECT, 0 },
    { "find enemy", ALIVE|B(F_ENEMY_KNOWN), B(F_ENEMY_VISIBLE), B(F_ENEMY_VISIBLE), 0, 20, GAME_BOT_EXEC_GOTO_ENEMY, 0 },
    { "attack", ALIVE|B(F_ENEMY_VISIBLE)|B(F_ARMED), 0, B(F_ENEMY_DOWN), 0, 20, GAME_BOT_EXEC_ATTACK, 0 },
    { "attack unarmed", ALIVE|B(F_ENEMY_VISIBLE), 0, B(F_ENEMY_DOWN), 0, 80, GAME_BOT_EXEC_ATTACK, 0 },
    { "get weapon", ALIVE|B(F_KNOW_WEAPON), 0, B(F_GOOD_WEAPON), B(F_AMMO_LOW), 10, GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_ITEM_WEAPON },
    { "get ammo", ALIVE|B(F_KNOW_AMMO), 0, 0, B(F_AMMO_LOW), 10, GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_ITEM_AMMO },
    { "get health", ALIVE|B(F_KNOW_HEALTH), 0, 0, B(F_HURT)|B(F_HEALTH_LOW), 10, GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_ITEM_HEALTH },
    { "use medkit", ALIVE|B(F_HAS_MEDKIT)|B(F_HURT), 0, 0, B(F_HURT)|B(F_HEALTH_LOW)|B(F_HAS_MEDKIT), 3, GAME_BOT_EXEC_INVENTORY, kPackMedKit },
    { "get armour", ALIVE|B(F_KNOW_ARMOR), 0, 0, B(F_ARMOR_LOW), 10, GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_ITEM_ARMOR },
    { "get power-up", ALIVE|B(F_KNOW_POWERUP), 0, B(F_POWERED), 0, 10, GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_ITEM_POWERUP },
    { "get inventory", ALIVE|B(F_KNOW_INVENTORY), 0, B(F_HAS_MEDKIT)|B(F_STOCKED), 0, 12, GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_ITEM_INVENTORY },
    { "get pack", ALIVE|B(F_KNOW_PACK), 0, B(F_GOOD_WEAPON)|B(F_LOOTED), B(F_AMMO_LOW)|B(F_HURT)|B(F_HEALTH_LOW), 15, GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_ITEM_PACK },
    { "flee", ALIVE, 0, B(F_SAFE), 0, 10, GAME_BOT_EXEC_FLEE, 0 },
    { "roam", ALIVE, 0, B(F_ROAMED), 0, 10, GAME_BOT_EXEC_ROAM, 0 },
};

const game_bot_action_t *game_bot_actions(int32_t *count)
{
    *count = (int32_t)(sizeof(aActions)/sizeof(aActions[0]));
    return aActions;
}

const game_bot_goal_t *game_bot_goals(int32_t *count)
{
    *count = G_COUNT;
    return aGoals;
}

/* A good weapon: one that does at least the shotgun's 100 a second. */
enum { kGoodRating = 100, kNear = 2048 };

/* The best known item of each class: worth, and its path ticks. */
typedef struct { int nWorth, nCost; } BEST;

static void BestItems(int32_t player, const game_bot_view_t *view, BEST *pBest)
{
    memset(pBest, 0, sizeof(BEST)*(GAME_BOT_ITEM_PACK+1));
    int nItems = view ? ClipRange(view->items, 0, 64) : 0;
    for (int i = 0; i < nItems; i++)
    {
        int nItem = view->item_index[i];
        if (nItem < 0)
            continue;
        int nWorth = game_bot_item_value(player, nItem);
        if (nWorth <= 0)
            continue;
        game_bot_item_t it;
        botItemDescribe(nItem, &it);
        BEST *b = &pBest[it.cls];
        int nCost = ClipLow(view->item_cost[i], 0);
        /* worth per path tick, compared without division */
        if (!b->nWorth || (int64_t)nWorth*(b->nCost+30) > (int64_t)b->nWorth*(nCost+30))
        {
            b->nWorth = nWorth;
            b->nCost = nCost;
        }
    }
}

uint64_t game_bot_facts(int32_t player, const game_bot_view_t *view)
{
    if (player < 0 || player >= kMaxPlayers)
        return 0;
    PLAYER *p = &gPlayer[player];
    game_bot_self_t self;
    game_bot_self(player, &self);
    if (!self.alive)
        return B(F_DEAD);
    uint64_t f = ALIVE;
    int nEnemies = view ? ClipRange(view->enemies, 0, GAME_NET_PLAYERS_MAX) : 0;
    if (nEnemies)
        f |= B(F_ENEMY_KNOWN);
    for (int i = 0; i < nEnemies; i++)
    {
        if (view->enemy_visible[i])
            f |= B(F_ENEMY_VISIBLE);
        if (view->enemy_dist[i] < kNear)
            f |= B(F_ENEMY_NEAR);
    }
    if (!(f & B(F_ENEMY_VISIBLE)))
        f |= B(F_SAFE);
    int nBest = botBestWeapon(player);
    if (p->curWeapon > kWeaponPitchfork && WeaponLoaded(p, p->curWeapon))
        f |= B(F_ARMED);
    if (nBest && p->curWeapon == nBest)
        f |= B(F_BEST_WEAPON);
    if (nBest && aWeapon[nBest][0].rating >= kGoodRating)
        f |= B(F_GOOD_WEAPON);
    int nAmmo = WeaponAmmo(nBest);
    if (nBest <= kWeaponPitchfork || (nAmmo >= 0 && p->ammoCount[nAmmo]*4 < gAmmoInfo[nAmmo].max))
        f |= B(F_AMMO_LOW);
    if (self.health < 50)
        f |= B(F_HEALTH_LOW);
    if (self.health < self.health_max)
        f |= B(F_HURT);
    if (self.armor[0]+self.armor[1]+self.armor[2] < 50)
        f |= B(F_ARMOR_LOW);
    if (self.powerups)
        f |= B(F_POWERED);
    if (self.inv[kPackMedKit] > 0)
        f |= B(F_HAS_MEDKIT);
    if (view && view->damage_recent > 0)
        f |= B(F_UNDER_FIRE);
    BEST best[GAME_BOT_ITEM_PACK+1];
    BestItems(player, view, best);
    static const int aKnow[GAME_BOT_ITEM_PACK+1] = {
        [GAME_BOT_ITEM_WEAPON] = F_KNOW_WEAPON, [GAME_BOT_ITEM_AMMO] = F_KNOW_AMMO, [GAME_BOT_ITEM_HEALTH] = F_KNOW_HEALTH,
        [GAME_BOT_ITEM_ARMOR] = F_KNOW_ARMOR, [GAME_BOT_ITEM_POWERUP] = F_KNOW_POWERUP,
        [GAME_BOT_ITEM_INVENTORY] = F_KNOW_INVENTORY, [GAME_BOT_ITEM_KEY] = -1, [GAME_BOT_ITEM_FLAG] = -1,
        [GAME_BOT_ITEM_PACK] = F_KNOW_PACK,
    };
    for (int c = 0; c <= GAME_BOT_ITEM_PACK; c++)
        if (best[c].nWorth > 0 && aKnow[c] >= 0)
            f |= B(aKnow[c]);
    return f;
}

/* A class's score less what the way costs (a tick a point, at most half). */
static int Near(int nScore, const BEST *b)
{
    return nScore-ClipHigh(b->nCost, nScore/2);
}

void game_bot_scores(int32_t player, const game_bot_view_t *view, uint64_t facts, int32_t *scores)
{
    for (int g = 0; g < G_COUNT; g++)
        scores[g] = 0;
    if (facts & B(F_DEAD))
    {
        scores[G_RESPAWN] = 10000;
        return;
    }
    if (!(facts & ALIVE) || player < 0 || player >= kMaxPlayers)
        return;
    game_bot_self_t self;
    game_bot_self(player, &self);
    BEST best[GAME_BOT_ITEM_PACK+1];
    BestItems(player, view, best);
    int bLow = (facts & B(F_HEALTH_LOW)) != 0, bGood = (facts & B(F_GOOD_WEAPON)) != 0;
    if (facts & B(F_ENEMY_KNOWN))
    {
        int s = 400;
        if (facts & B(F_ENEMY_VISIBLE)) s += 200;
        if (facts & B(F_ENEMY_NEAR)) s += 100;
        if (bLow && !bGood) s /= 2;
        else if (!bGood) s = s*3/4;
        scores[G_FRAG] = s;
    }
    if (!bGood)
    {
        if (best[GAME_BOT_ITEM_WEAPON].nWorth)
            scores[G_WEAPON] = Near(600, &best[GAME_BOT_ITEM_WEAPON]);
        else if (best[GAME_BOT_ITEM_PACK].nWorth)
            scores[G_WEAPON] = Near(500, &best[GAME_BOT_ITEM_PACK]);
    }
    if (facts & B(F_AMMO_LOW))
    {
        const BEST *b = best[GAME_BOT_ITEM_AMMO].nWorth ? &best[GAME_BOT_ITEM_AMMO]
            : best[GAME_BOT_ITEM_PACK].nWorth ? &best[GAME_BOT_ITEM_PACK] : &best[GAME_BOT_ITEM_WEAPON];
        if (b->nWorth)
            scores[G_AMMO] = Near(450, b);
    }
    if (facts & B(F_HURT))
    {
        int nMissing = self.health_max-self.health;
        if (facts & B(F_HAS_MEDKIT))
            scores[G_HEAL] = bLow ? 800 : 0;
        const BEST *b = best[GAME_BOT_ITEM_HEALTH].nWorth ? &best[GAME_BOT_ITEM_HEALTH] : &best[GAME_BOT_ITEM_PACK];
        if (b->nWorth)
            scores[G_HEAL] = max(scores[G_HEAL], Near(bLow ? 700 : 100+nMissing*3, b));
    }
    if ((facts & B(F_ARMOR_LOW)) && best[GAME_BOT_ITEM_ARMOR].nWorth)
        scores[G_ARMOR] = Near(250, &best[GAME_BOT_ITEM_ARMOR]);
    if (!(facts & B(F_POWERED)) && best[GAME_BOT_ITEM_POWERUP].nWorth)
        scores[G_POWERUP] = Near(250+best[GAME_BOT_ITEM_POWERUP].nWorth, &best[GAME_BOT_ITEM_POWERUP]);
    if (bLow && (facts & B(F_ENEMY_VISIBLE)) && (facts & B(F_UNDER_FIRE)))
        scores[G_FLEE] = ClipHigh(650+view->damage_recent*2, 900);
    /* a pack for what it holds that this player lacks: worth 25 a missing
     * weapon, so two of them beat the armour goal */
    if (best[GAME_BOT_ITEM_PACK].nWorth)
        scores[G_PACK] = Near(ClipHigh(200+2*best[GAME_BOT_ITEM_PACK].nWorth, 650), &best[GAME_BOT_ITEM_PACK]);
    /* an inventory item for its worth (the medkit 360, jump boots 260, the
     * others 240 before the way): above roaming and, for the medkit, the
     * armour and the lesser power-ups; below a known enemy */
    if (best[GAME_BOT_ITEM_INVENTORY].nWorth)
        scores[G_INVENTORY] = Near(200+4*best[GAME_BOT_ITEM_INVENTORY].nWorth, &best[GAME_BOT_ITEM_INVENTORY]);
    scores[G_ROAM] = 100;
}
