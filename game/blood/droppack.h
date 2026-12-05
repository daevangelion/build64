/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.cpp at 497385d6 (the pick-up rules a pack follows); see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Drop packs (docs/specs/blood-droppack.md, not the reference's): a match
 * option (game_match_t.drop_packs, gDropPacks). A player who dies drops one
 * pack at the body with every weapon he carried but the pitchfork, all his
 * ammo and his inventory items with their charges (never armour, power-ups
 * or keys). Anyone may take it and gets what fits; it vanishes 900 ticks
 * after the death tick, and with the map. The pack is an ordinary item
 * sprite (kStatItem, type kItemDropPack, the pickup picture of the dead
 * player's weapon); its contents are an entry of gDropPacks->pack, saved
 * with a match's stream (loadsave.c) and hashed while the option is on
 * (statehash.c).
 *
 * The code is in the match's code unit mp (units.def, viewmp.c): resident
 * code calls in only while gDropPacks is set, which only a match sets. */
#ifndef BLOOD_DROPPACK_H
#define BLOOD_DROPPACK_H
#include "common_game.h"
#include "player.h"

enum
{
    kItemDropPack   = 59,   /* sprite type of a pack: free between the weapon and the ammo items */
    kDropPackMax    = 32,   /* live packs; a death with all in use replaces the oldest */
    kDropPackTicks  = 900,  /* lifetime in ticks after the death tick */
    kDropPackAmmo   = 12,   /* PLAYER.ammoCount */
};

typedef struct DROPPACK
{
    short nSprite;
    short nTicks;                   /* ticks left; 0: the entry is free */
    unsigned short weapons;         /* bit w: weapon w (kWeaponFlare..kWeaponRemoteTNT) */
    short ammo[kDropPackAmmo];      /* ammoCount */
    short packAmount[kPackMax];     /* packSlots[].curAmount */
    int packTime[kPackMax];         /* the slot's power-up time (pwUpTime), 0 for the medkit */
} DROPPACK;

/* The option and the packs, in the game state pool (gamemem.c). NULL on an
 * online client in thin mode: the server runs the packs, the client sees
 * sprites. The pointer is kept out of the small data (.sbss): the image's
 * hot layout (plat/n64/hot.ld) pins the start of .bss with no slack, and
 * one more small variable moves it by a whole 8 KiB step. */
typedef struct DROPPACKS
{
    int bOn;                        /* the match's option; 0 in single player */
    DROPPACK pack[kDropPackMax];
} DROPPACKS;
extern DROPPACKS *gDropPacks __attribute__((section(".bss.gDropPacks")));

static inline bool dropPacksOn(void)
{
    return gDropPacks && gDropPacks->bOn;
}

/* At the player's death (playerDamageSprite, his health just reached 0,
 * before his weapon is put away): his pack, unless he holds only the
 * pitchfork, no ammo and no item. */
void dropPackSpawn(PLAYER *pPlayer);
/* PickUp of a pack sprite: what fits goes to the player, the pack is
 * removed, one pickup sound. 0 if nothing fits (the pack stays) or the
 * sprite is not a live pack. */
char dropPackTake(PLAYER *pPlayer, spritetype *pSprite);
/* Once per tick before the players move (ProcessFrame): a pack whose time
 * is out is removed. */
void dropPackProcess(void);
/* The live pack of sprite nSprite, or NULL. */
DROPPACK *dropPackOf(int nSprite);
/* For the bots (game_bot_items, docs/specs/blood-bots.md): 1 if nSprite
 * is a live pack; its value, 0 if not a pack: 25 per weapon, each ammo
 * type's count as a quarter of the percent of its limit, the medkit's
 * charge, 25 per other item at its full charge (pro rata). */
bool dropPackIsLive(int nSprite);
int dropPackValue(int nSprite);
#endif
