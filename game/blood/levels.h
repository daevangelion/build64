/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/levels.h at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#ifndef BLOOD_LEVELS_H
#define BLOOD_LEVELS_H
#include "common_game.h"
#include "inifile.h"

#define kMaxMessages 32
#define kMaxEpisodes 7
#define kMaxLevels 16

/* The reference's option record without its path strings (save names, user
 * map, song file): the cart has no file names. zLevelName is the map's name
 * in the cart's file table. */
typedef struct GAMEOPTIONS {
    char nGameType;
    char nDifficulty;
    char nDifficultyQuantity;
    char nDifficultyHealth;
    int nEpisode;
    int nLevel;
    char zLevelName[16];
    int nTrackNumber; //at12a;
    unsigned int uMapCRC;
    char nMonsterSettings;
    int uGameFlags;
    int uNetGameFlags;
    char nWeaponSettings;
    char nItemSettings;
    char nRespawnSettings;
    char nTeamSettings;
    int nMonsterRespawnTime;
    int nWeaponRespawnTime;
    int nItemRespawnTime;
    int nSpecialRespawnTime;
    int weaponsV10x;
    bool bFriendlyFire;
    int bPlayerKeys;
} GAMEOPTIONS;

typedef enum PLAYERKEYSMODE {
    LOSTONDEATH = 0,
    KEPTONRESPAWN,
    SHARED,
} PLAYERKEYSMODE;

enum {
    kLevelExitNormal = 0,
    kLevelExitSecret
};

/* The level table of the selected INI (levelLoadDefaults): what the level
 * flow needs of every level. The reference keeps every key of every level
 * (title, author, song file, 32 messages of 64 characters, fog, weather,
 * cut scenes: about 200 KB); the title and the messages are read for the
 * current level only (levelGetMessage, levelGetTitle). 28 bytes a level,
 * 7 x 16 levels: 3,192 bytes with the episodes' counts. */
typedef struct LEVELINFO
{
    char Filename[16]; /* the reference's BMAX_PATH; the cart's map names have 1..12 characters */
    int SongId;
    int EndingA;
    int EndingB;
} LEVELINFO;

typedef struct EPISODEINFO
{
    int nLevels;
    bool bCutsceneB; /* the reference's cutsceneBSmkPath[0] != 0 */
    uint16_t nUserMaps; /* bit per level: added by levelAddUserMap (its keys are the empty user INI's) */
    LEVELINFO levelsInfo[kMaxLevels];
} EPISODEINFO;

/* The INIs (eng_res ENG_RES_INI ids): the reference's pINISelected. */
enum {
    kIniBlood = 0,   /* BLOOD.INI */
    kIniCryptic = 1, /* CRYPTIC.INI, Cryptic Passage */
    kIniCount
};

extern EPISODEINFO gEpisodeInfo[];
extern GAMEOPTIONS gSingleGameOptions;
extern GAMEOPTIONS gGameOptions;
extern int gSkill;
extern int nINISelected;
extern IniFile *BloodINI;
extern int gEpisodeCount;
extern int gNextLevel;
extern bool gGameStarted;
extern int gLevelTime;

void levelInitINI(int nIni);
void levelClearSecrets(void);
void levelSetupSecret(int nCount);
void levelTriggerSecret(int nSecret);
void CheckSectionAbend(const char *pzSection);
LEVELINFO * levelGetInfoPtr(int nEpisode, int nLevel);
char * levelGetFilename(int nEpisode, int nLevel);
char * levelGetMessage(int nMessage);
char * levelGetTitle(void);
void levelSetupOptions(int nEpisode, int nLevel);
void levelLoadMapInfo(IniFile *pIni, LEVELINFO *pLevelInfo, const char *pzSection);
void levelLoadDefaults(void);
void levelAddUserMap(const char *pzMap);
/* The episode and level of the map the engine loaded (game_map_t.name),
 * found as the reference's map command finds it (osdcmd.cpp osdcmd_map):
 * in the selected INI's table, else in the other INI's (which becomes the
 * selected one: Cryptic Passage's maps are CRYPTIC.INI's), else BLOOD.INI
 * with the map added as a user map. Sets gGameOptions.nEpisode/nLevel. */
void levelSelectMap(const char *pzName);
// EndingA is normal ending, EndingB is secret level
void levelGetNextLevels(int nEpisode, int nLevel, int *pnEndingA, int *pnEndingB);
// arg: 0 is normal exit, 1 is secret level
void levelEndLevel(int nExitType);
/* The nExitType of the last levelEndLevel (the engine's stop reason). */
int levelExitType(void);
void levelRestart(void);
/* True once after levelRestart (the reference's gStartNewGame). */
bool levelRestartRequested(void);
/* bSetLevelSong: default false */
bool levelTryPlayMusic(int nEpisode, int nLevel, bool bSetLevelSong);
void levelTryPlayMusicOrNothing(int nEpisode, int nLevel);
/* game_new's episode: the front end numbers the episodes of BLOOD.INI, then
 * those of CRYPTIC.INI (game_episode_count). Selects that episode's INI
 * (its level table loaded) and sets gGameOptions.nEpisode to the INI's own
 * episode number; an episode outside the list is BLOOD.INI's first. */
void levelFrontSelect(int32_t episode);
#endif
