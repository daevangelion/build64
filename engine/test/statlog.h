/* SPDX-License-Identifier: MIT */
/* Host-only change logger of the world's render inputs (statlog.c). */
#ifndef B64_STATLOG_H
#define B64_STATLOG_H
#ifdef B64_HOST
/* The map's tables as loaded, before the game's map start. */
void b64_statlog_load(const char *map);
/* Compare the tables with the last check; tick: after a game tick. */
void b64_statlog_check(int tick);
#endif
#endif
