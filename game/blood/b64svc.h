/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/resource.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * The engine interface the Blood game uses: b64/build.h, b64/eng.h (with
 * b64/snd.h), b64/game.h (docs/architecture.md section 8).
 * game/blood/test/ implements the engine's services on the host. */
#ifndef BLOOD_B64SVC_H
#define BLOOD_B64SVC_H
#include <stdint.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "b64/game.h"
/* Online play: alive and in control (1) or dead (0, from the killing blow
 * until the respawned body is under control). On the server the player's
 * state; on a thin client the last applied global record's alive bit. The
 * game's implementation (net.c) ahead of its declaration in b64/game.h. */
int32_t game_net_player_alive(int32_t player);
#endif
