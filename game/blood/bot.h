/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/player.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Server bots, the game side (docs/specs/blood-bots.md section 6; the
 * interface is include/b64/game.h's, server builds only): bot.c (body,
 * probe, movers, items, self, spawns) and botbrain.c (weapons, item worth,
 * facts, actions, goals, scores); BOTS.md. This header holds what the rest
 * of the game sees of them. */
#ifndef BLOOD_BOT_H
#define BLOOD_BOT_H
#include <stdint.h>
#include "b64/game.h"

/* Set while game_bot_probe runs (with gNetPredict): the damage the
 * movement would do is added to gBotProbeDamage (health << 4, after the
 * body's damage table) instead of being dealt (player.c, actormove.c). */
extern int gBotProbe, gBotProbeDamage;
void botProbeDamage(const spritetype *pSprite, int nDamageType, int nDamage);
/* game_map_start's end (blood.c): the map's item spawns and the movers'
 * start states, before anything is picked up or moved. */
void botMapStart(void);
/* At a site that deals movement damage unless gNetPredict, and at map
 * start: nothing outside the server build (bot.c is not linked there). */
#if defined(B64_HOST) && !defined(B64_PC)
#define BOT_PROBE_DAMAGE(pSprite, nType, nDamage) do { if (gBotProbe) botProbeDamage((pSprite), (nType), (nDamage)); } while (0)
#define BOT_MAP_START() botMapStart()

/* bot.c's record of an item spawn (botMapStart); botbrain.c describes it. */
typedef struct
{
    int16_t nSprite, nType, nSector;
    int32_t x, y, z;
    int32_t nRespawn; /* 30 Hz ticks, 0 none (actGetRespawnTime at map start) */
} BOTITEM;
extern BOTITEM *gBotItems;
extern int gBotItemCount;
/* game_bot_items' record of item nItem: the spawns (gBotItemCount), then
 * the live dropped packs in item-list order (botbrain.c). */
void botItemDescribe(int nItem, game_bot_item_t *pOut);
/* The best weapon player nPlayer owns and can fire, by rating; 0 none. */
int botBestWeapon(int nPlayer);
#else
#define BOT_PROBE_DAMAGE(pSprite, nType, nDamage) ((void)0)
#define BOT_MAP_START() ((void)0)
#endif
#endif
