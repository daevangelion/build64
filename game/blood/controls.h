/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/controls.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_CONTROLS_H
#define BLOOD_CONTROLS_H
#include "common_game.h"

/* The flag unions keep their whole-value member (byte / word) for the
 * clear, test and merge statements of the reference; it is never used to
 * read a single flag, so the bit order inside it does not matter. */
typedef union BUTTONFLAGS
{
    int8_t byte;
    __extension__ struct
    {
        unsigned int jump : 1;
        unsigned int crouch : 1;
        unsigned int shoot : 1;
        unsigned int shoot2 : 1;
        unsigned int lookUp : 1;
        unsigned int lookDown : 1;
    };
} BUTTONFLAGS;

typedef union KEYFLAGS
{
    int16_t word;
    __extension__ struct
    {
        unsigned int action : 1;
        unsigned int jab : 1;
        unsigned int prevItem : 1;
        unsigned int nextItem : 1;
        unsigned int useItem : 1;
        unsigned int prevWeapon : 1;
        unsigned int nextWeapon : 1;
        unsigned int holsterWeapon : 1;
        unsigned int lookCenter : 1;
        unsigned int lookLeft : 1;
        unsigned int lookRight : 1;
        unsigned int spin180 : 1;
        unsigned int pause : 1;
        unsigned int quit : 1;
        unsigned int restart : 1;
        unsigned int lastWeapon : 1; // new to nblood
    };
} KEYFLAGS;

typedef union USEFLAGS
{
    uint8_t byte;
    __extension__ struct
    {
        unsigned int useBeastVision : 1;
        unsigned int useCrystalBall : 1;
        unsigned int useJumpBoots : 1;
        unsigned int useMedKit : 1;
    };
} USEFLAGS;

typedef union SYNCFLAGS
{
    uint8_t byte;
    __extension__ struct
    {
        unsigned int buttonChange : 1;
        unsigned int keyChange : 1;
        unsigned int useChange : 1;
        unsigned int weaponChange : 1;
        unsigned int mlookChange : 1;
        unsigned int run : 1;
    };
} SYNCFLAGS;

typedef struct GINPUT
{
    SYNCFLAGS syncFlags;
    int16_t forward;
    fix16_t q16turn;
    int16_t strafe;
    BUTTONFLAGS buttonFlags;
    KEYFLAGS keyFlags;
    USEFLAGS useFlags;
    uint8_t newWeapon;
    fix16_t q16mlook;
} GINPUT;

/* One per player (M7, D23): the reference's network queue delivers each
 * player's own input; here game_tick fills player i's from its pad. */
extern GINPUT gInput[kMaxPlayers];

/* No rumble service yet: a named no-op. */
static inline void ctrlJoystickRumble(int nTime) { (void)nTime; }
#endif
