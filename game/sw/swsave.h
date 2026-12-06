/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/save.c at befcdd0; see game/sw/LICENSE. */
/* Saved games (swsave.c, docs/specs/sw-save.md). */
#ifndef SW_SWSAVE_H
#define SW_SWSAVE_H
#include <stdint.h>

/* The record slots of the stream (5.2): the sprite records a save holds at
 * most (the oracle's measurement stream's 1,280; the measured peak is
 * 1,106, sw-save.md 6.3). More live records stop the save naming the
 * count. */
#define SW_SAVE_SLOTS 1280

/* Each sprite's record slot (-1 none): MAXSPRITES entries in the game
 * state row (swmem.c). */
extern int16_t *SwSpriteSlot;

/* After the map start (game_map_start): the record slots from the map's
 * records, the sector objects the map set up. */
void SwSaveMapStart(void);

/* The game's records of the running level freed (sprite and sector
 * records with their parts, the players' weapon pictures, and with
 * `tracks` the track points): a level's end and a load's base. Touches no
 * world table. */
void SwRecordsFree(int tracks);

#endif
