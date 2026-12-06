/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/view.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_VIEWHUD_H
#define BLOOD_VIEWHUD_H
#include "common_game.h"
#include "player.h"

/* The 3D view window on the 2D layer's 320x200 screen (viewResizeView at
 * the default view size: the whole screen); the clip rectangle of the view
 * layer (weapon, crosshair, overlays). */
extern const int gViewX0, gViewY0, gViewX1, gViewY1;
/* M7: eng_rotatesprite in the drawn view's layout (game_draw_2d). The
 * game draws on the full 320x200 screen; a split view (b64/eng.h: HALF
 * 320x100, QUARTER 160x100) gets ENG_2D_VIEW at half scale (the 3D view's
 * own: QUARTER is the full view at half scale, HALF the full view's
 * middle rows), the HUD layers at full scale. With bAnchor, stat bits 256
 * and 512 (the reference's left and right alignment) keep a sprite at the
 * left or right edge, otherwise it is centred; the HUD layers keep their
 * top, bottom or centre. A full view is passed through unchanged. nLayer
 * may carry ENG_2D_BLEND50 (the crosshair). */
void viewRotateSprite(int nLayer, int32_t sx, int32_t sy, int32_t zoom, int32_t angle, int32_t picnum, int32_t shade,
    int32_t pal, int32_t stat, int32_t cx1, int32_t cy1, int32_t cx2, int32_t cy2, bool bAnchor);

/* The status bar's helpers (viewhud.c), shared with the match's HUD
 * (viewmp.c): the engine layer they draw on, the drawn view's layout
 * (GAME_LAYOUT_*), sprites, numbers ("%d", "%<width>d") and text. */
extern int nStatLayer;
extern int n2DLayout;
void DrawStatSprite(int nTile, int x, int y, int nShade, int nPalette, unsigned int nStat, int nScale);
void DrawStatMaskedSprite(int nTile, int x, int y, int nShade, int nPalette, unsigned int nStat, int nScale);
size_t FormatNumber(char *pBuf, const char *pFormat, int nNumber);
void DrawStatNumber(const char *pFormat, int nNumber, int nTile, int x, int y, int nShade, int nPalette, unsigned int nStat, int nScale);
void viewDrawText(int nLayer, int nFont, const char *pString, int x, int y, int nShade, int nPalette, int position, char shadow, unsigned int nStat, uint8_t alpha);

/* viewmp.c, in the code unit `mp` (only while a match runs): the
 * multiplayer HUD (the reference's frag bar, flag bar and capture-the-flag
 * HUD; a quarter view's one line) and a quarter view's keys (co-op). */
void viewDrawMultiplayerHud(void);
void viewDrawQuarterKeys(PLAYER *pPlayer);
/* viewRotateSprite's mapping in a split view (n2DLayout HALF or QUARTER):
 * the position, zoom and clip rectangle in the view's own 2D space; false
 * when nothing of the clip rectangle is left. */
bool viewMapSplit(int nLayer, int32_t *pX, int32_t *pY, int32_t *pZoom, int32_t nStat,
    int32_t *pCX1, int32_t *pCY1, int32_t *pCX2, int32_t *pCY2, bool bAnchor);
#endif
