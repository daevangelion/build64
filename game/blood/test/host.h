/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/resource.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT
 *
 * Host stand-in for the engine services of b64svc.h, for the trace harness:
 * it reads the player's data extract at run time (the resource archive, the
 * source map, the art files) and keeps the two pools at the cart's sizes. */
#ifndef BLOOD_TEST_HOST_H
#define BLOOD_TEST_HOST_H
#include <stdio.h>
#include "b64svc.h"

/* Rows of docs/architecture.md section 4.1. */
#define HOST_GAME_STATE_BYTES (256u * 1024u)
#define HOST_MAP_BYTES (600u * 1024u)

/* Open the data extract: resource archive, math tables, art, surface kinds,
 * the INIs (ENG_RES_INI). */
void host_open(const char *pzDataDir);
/* Load a map of the resource archive: binds the world (sprite pool
 * nPool) and fills *pMap for game_map_start (its name in lower case).
 * Resets the map pool. */
void host_load_map(const char *pzName, int nPool, int nXSpriteGrowth, game_map_t *pMap);
/* The names of every map: BLOOD.RFF's, then cryptic/'s files (without
 * .MAP). Returns the count. */
int host_map_names(char (*names)[16], int nMax);
uint32_t host_game_state_used(void);
void host_game_state_reset(void);
/* eng_net_origin calls so far: origin (flags 0), ENG_NET_ONLY, end. */
extern uint32_t host_net_origin_calls[3];
uint32_t host_map_used(void);       /* world tables included */
uint32_t host_map_world_bytes(void);
uint32_t host_request_count(void);  /* sound, music and message requests so far */
extern int host_verbose;            /* 1: log lines go to stderr */
/* Unit guard (guard.c): stop on an entry into a family outside the map's
 * closure while active; families entered since the last reset. */
extern int host_guard_active;
extern uint32_t host_guard_entered;
/* The code unit `mp` (viewmp.c) is in the game's last eng_code_units list;
 * the guard stops on any entry into its code otherwise, in every mode. */
extern int host_unit_mp;
/* The transient unit (gameunit.h) eng_code_run is running: its index in
 * GAME_UNITS, -1 none; the guard stops on an entry into any other's code.
 * host_drop_unit: eng_code_run of that unit runs it without loading it
 * (negative control: the guard must stop it). */
extern int host_unit_running;
extern const char *host_drop_unit;
/* Called on every entry into and exit from an instrumented game function
 * when set (guard.c; blood-trace --predict's probes). */
extern void (*host_probe_enter)(void *pFunction);
extern void (*host_probe_exit)(void *pFunction);
/* Sound requests (b64/snd.h) so far; 2D calls so far and their log. */
extern uint32_t host_snd_requests;
/* Listeners at the last eng_snd_listeners. */
extern int32_t host_snd_listeners;
/* The last eng_snd_music track (-1: none yet). */
extern int32_t host_music_track;
/* The playing song (eng_snd_song), "" none. */
extern char host_music_song[16];
extern uint32_t host_2d_calls;
extern FILE *host_2d_log;
/* Called for every 2D call when set (blood-trace --view). */
extern void (*host_2d_hook)(int32_t layer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle,
    int32_t picnum, int32_t shade, int32_t pal, int32_t stat);
/* eng_crosshair's answer (the front end's CROSSHAIR option): 0, Blood's
 * default, unless a check sets it. */
extern int32_t host_crosshair;
/* The last eng_msg call and the count of calls. */
extern char host_msg_text[128];
extern int32_t host_msg_pal, host_msg_priority;
extern uint32_t host_msg_count;
/* The last eng_msg_to line of each player's view, and their counts. */
extern char host_msg_to_text[GAME_NET_PLAYERS_MAX][128];
extern uint32_t host_msg_to_count[GAME_NET_PLAYERS_MAX];
#endif
