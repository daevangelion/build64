/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/view.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_VIEW_H
#define BLOOD_VIEW_H
#include "common_game.h"
#include "player.h"

typedef enum MESSAGE_PRIORITY {
    MESSAGE_PRIORITY_PICKUP = -10,
    MESSAGE_PRIORITY_NORMAL = 0,
    MESSAGE_PRIORITY_SECRET = 10,
    MESSAGE_PRIORITY_INI = 20,
    MESSAGE_PRIORITY_SYSTEM = 100
} MESSAGE_PRIORITY;

/* The view state the simulation writes. Nothing here is read back by it. */
typedef struct VIEWMAP { int x, y, angle; } VIEWMAP;
extern VIEWMAP gViewMap;
extern int gViewMode;
extern int gScreenTilt;
extern int deliriumTilt, deliriumTurn, deliriumPitch;
extern int gScreenTiltO, deliriumTurnO, deliriumPitchO;

/* defaults: pal = 0, priority = MESSAGE_PRIORITY_NORMAL */
void viewSetMessage(const char *pMessage, const int pal, const MESSAGE_PRIORITY priority);
/* M7: a line for one player's view only (eng_msg_to), or for every view
 * but that player's. */
void viewSetMessageTo(int nPlayer, const char *pMessage, const int pal, const MESSAGE_PRIORITY priority);
void viewSetMessageOthers(int nPlayer, const char *pMessage, const int pal, const MESSAGE_PRIORITY priority);
/* System messages go to the engine log (integer conversions only). */
#define viewSetSystemMessage(...) eng_log(__VA_ARGS__)
void viewUpdateDelirium(void);
/* M7 per-view state: gView and the globals of the delirium roll become
 * player nPlayer's (game_view and the view's later calls); the roll's
 * reset for one player. */
void viewSetView(int nPlayer);
/* The player's body is in the world tables (a status, a sector): always in
 * local play and on the server; a thin client's table can lack it while
 * the move record names it (the server's frames). Without it game_view
 * keeps that player's last camera and game_net_predict does nothing. */
bool viewBodyPresent(const PLAYER *pPlayer);
/* The kept cameras back to none (sector 0): a thin client's map start. */
void viewForgetFrames(void);
void viewSelectDelirium(int nPlayer);
void viewResetDelirium(int nPlayer);
void viewUpdateShake(void);
/* The status bar's tiles as hints at map start (viewhud.c). */
void viewPrecacheTiles(void);
/* Port: the tiles the mini HUD draws (view size 2: status sprites,
 * digits, gauges, keys, pack icons, crosshair) kept resident for the map
 * (eng_tile_keep); map start only, before every hint (viewhud.c). */
void viewKeepTiles(void);
/* game_view's palette and tint rectangle (view.c), from a player's
 * counters; view only. */
int viewBasePalette(PLAYER *pView);
void viewTint(const PLAYER *pView, uint8_t *pR, uint8_t *pG, uint8_t *pB, uint8_t *pA);

/* The frame being drawn (viewDrawScreen's locals), set by game_view and
 * read by the sprite pass (game_view_sprites) and the 2D layer
 * (game_draw_2d) of the same frame. */
typedef struct VIEWFRAME {
    int cX, cY, cZ;         /* camera */
    int cA;                 /* angle, Build units */
    fix16_t q16horiz;       /* without the default horizon */
    int nSectnum;           /* the camera's sector */
    int nDefaultHoriz;      /* 90 (gCenterHoriz off) */
    int swayX, swayY;       /* weapon sway (v4c, v48) */
    int zDelta;             /* weapon height relative to the eye */
    int nSmooth;            /* interpolation fraction, 65536 = this tick */
} VIEWFRAME;
extern VIEWFRAME gViewFrame;
/* The view options of the reference's configuration defaults. */
extern int gViewHBobbing, gViewVBobbing, gSlopeTilting, gAimReticle, gCenterHoriz;

/* The reference interpolates between ticks for display. The cart presents
 * at the tick rate (architecture section 3), so these are named no-ops. */
static inline void viewBackupView(int nPlayer) { (void)nPlayer; }
static inline void viewCorrectViewOffsets(int nPlayer, vec3_t const *oldpos) { (void)nPlayer; (void)oldpos; }
static inline void viewInitializePrediction(void) {}
static inline void viewClearInterpolations(void) {}
static inline void viewResizeView(int size) { (void)size; }
static inline void viewInterpolateSector(int nSector, sectortype *pSector) { (void)nSector; (void)pSector; }
static inline void viewInterpolateWall(int nWall, walltype *pWall) { (void)nWall; (void)pWall; }
static inline void viewInterpolatePanningWall(int nWall, walltype *pWall) { (void)nWall; (void)pWall; }
static inline void viewInterpolatePanningCeiling(int nSector, sectortype *pSector) { (void)nSector; (void)pSector; }
static inline void viewInterpolatePanningFloor(int nSector, sectortype *pSector) { (void)nSector; (void)pSector; }
static inline void viewBackupSpriteLoc(int nSprite, spritetype *pSprite) { (void)nSprite; (void)pSprite; }
static inline void viewCorrectSpriteInterpolateOffsets(int nSprite, spritetype *pSprite, vec3_t const *oldpos) { (void)nSprite; (void)pSprite; (void)oldpos; }
#endif
