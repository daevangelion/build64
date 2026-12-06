/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/levels.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "blood.h"
#include "db.h"
#include "endgame.h"
#include "inifile.h"
#include "levels.h"
#include "loadsave.h"
#include "sound.h"

/* The reference's initialiser, without the path strings. */
GAMEOPTIONS gSingleGameOptions = {
    0, 2, 2, 2, 0, 0, "", 2, 0, 1, 0, 0, 0, 0, 0, 2, 3600, 1800, 1800, 7200,
    0, 0, LOSTONDEATH,
};

GAMEOPTIONS gGameOptions;

/* The reference has one more episode for the menu's special songs
 * (MUS_INTRO): no menu music here. */
EPISODEINFO gEpisodeInfo[kMaxEpisodes];

int gSkill = 2;
int gEpisodeCount;
int gNextLevel;
bool gGameStarted;

int gLevelTime;

/* The reference's BloodIniFile and pINISelected are file names; here the
 * INI is an ENG_RES_INI id, its text resident in the engine, and BloodINI
 * the lookups over it (inifile.h, 524 bytes). */
static const char *const pzIniName[kIniCount] = { "BLOOD.INI", "CRYPTIC.INI" };
int nINISelected = kIniBlood;
static IniFile gBloodIni;
IniFile *BloodINI;
/* levelAddUserMap's INI: the map's .DEF file, which the cart does not
 * have; the empty INI gives every key its default. */
static IniFile gUserIni;

/* The current level's title, song and messages: levelLoadMapInfo's keys
 * that only the current level needs, read when the level is set up and
 * again whenever the current level is another (2,108 bytes). */
static struct
{
    int nIni, nEpisode, nLevel;
    char Title[32];
    char Song[16];
    char Messages[kMaxMessages][64];
} gLevelText = { -1, -1, -1, "", "", { "" } };

static int gLevelExitType;
static bool gStartNewGame;

/* Bstrcasecmp(a, b) == 0 */
static bool NameEqual(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
    {
        char ca = *a >= 'a' && *a <= 'z' ? *a-32 : *a, cb = *b >= 'a' && *b <= 'z' ? *b-32 : *b;
        if (ca != cb)
            return false;
    }
    return *a == *b;
}

/* sprintf(pBuffer, "%s%d", pzPrefix, n) for 0 <= n < 100 */
static void NameNumber(char *pBuffer, const char *pzPrefix, int n)
{
    int i = 0;
    while (*pzPrefix)
        pBuffer[i++] = *pzPrefix++;
    if (n >= 10)
        pBuffer[i++] = (char)('0'+n/10);
    pBuffer[i++] = (char)('0'+n%10);
    pBuffer[i] = 0;
}

/* strcpy */
static void CopyName(char *pOut, const char *pzName)
{
    int i = 0;
    do
        pOut[i] = pzName[i];
    while (pzName[i++]);
}

/* strncpy(pOut, pValue, nOut-1) of a value of nValue characters into a
 * zeroed name buffer of nOut bytes. The cart's map names fit in 15
 * characters (game_stop_t.next_map); a longer one stops here. */
static void CopyMapName(char *pOut, int nOut, const char *pValue, int nValue, const char *pzWhere)
{
    if (nValue >= nOut)
        ThrowError("%s: a map name longer than %d characters in %s", pzWhere, nOut-1, pzIniName[nINISelected]);
    for (int i = 0; i < nOut; i++)
        pOut[i] = i < nValue ? pValue[i] : 0;
}

void levelInitINI(int nIni)
{
    uint32_t nBytes = 0;
    const char *pText = (const char *)eng_res(ENG_RES_INI, nIni, &nBytes);
    if (!pText)
        ThrowError("Initialization: %s does not exist", pzIniName[nIni]);
    IniFile_Init(&gBloodIni, pText, (int)nBytes);
    BloodINI = &gBloodIni;
}

void levelClearSecrets(void)
{
    gSecretMgr_Clear();
}

void levelSetupSecret(int nCount)
{
    gSecretMgr_SetCount(nCount);
}

void levelTriggerSecret(int nSecret)
{
    gSecretMgr_Found(nSecret);
}

void CheckSectionAbend(const char *pzSection)
{
    if (!pzSection || !IniFile_SectionExists(BloodINI, pzSection, -1))
        ThrowError("Section [%s] expected in BLOOD.INI", pzSection ? pzSection : "");
}

LEVELINFO * levelGetInfoPtr(int nEpisode, int nLevel)
{
    dassert(nEpisode >= 0 && nEpisode < gEpisodeCount);
    EPISODEINFO *pEpisodeInfo = &gEpisodeInfo[nEpisode];
    dassert(nLevel >= 0 && nLevel < pEpisodeInfo->nLevels);
    return &pEpisodeInfo->levelsInfo[nLevel];
}

char * levelGetFilename(int nEpisode, int nLevel)
{
    dassert(nEpisode >= 0 && nEpisode < gEpisodeCount);
    EPISODEINFO *pEpisodeInfo = &gEpisodeInfo[nEpisode];
    dassert(nLevel >= 0 && nLevel < pEpisodeInfo->nLevels);
    return pEpisodeInfo->levelsInfo[nLevel].Filename;
}

/* levelLoadMapInfo's Title and MessageN keys of one level (strncpy 31 and
 * 63 into zeroed buffers, as the reference). */
static void levelLoadText(int nEpisode, int nLevel)
{
    dassert(nEpisode >= 0 && nEpisode < kMaxEpisodes && nLevel >= 0 && nLevel < kMaxLevels);
    EPISODEINFO *pEpisodeInfo = &gEpisodeInfo[nEpisode];
    LEVELINFO *pLevelInfo = &pEpisodeInfo->levelsInfo[nLevel];
    IniFile *pIni = BloodINI;
    const char *pzSection = pLevelInfo->Filename;
    if (pEpisodeInfo->nUserMaps & (1u<<nLevel))
    {
        pIni = &gUserIni;
        pzSection = NULL;
    }
    gLevelText.nIni = nINISelected;
    gLevelText.nEpisode = nEpisode;
    gLevelText.nLevel = nLevel;
    IniFile_CopyKeyString(pIni, pzSection, -1, "Title", pLevelInfo->Filename, gLevelText.Title, 31);
    gLevelText.Title[31] = 0;
    IniFile_CopyKeyString(pIni, pzSection, -1, "Song", "", gLevelText.Song, 15);
    gLevelText.Song[15] = 0;
    for (int i = 0; i < kMaxMessages; i++)
    {
        char buffer[16];
        NameNumber(buffer, "Message", i+1);
        IniFile_CopyKeyString(pIni, pzSection, -1, buffer, "", gLevelText.Messages[i], 63);
        gLevelText.Messages[i][63] = 0;
    }
}

static void levelCurrentText(int nEpisode, int nLevel)
{
    if (gLevelText.nIni != nINISelected || gLevelText.nEpisode != nEpisode || gLevelText.nLevel != nLevel)
        levelLoadText(nEpisode, nLevel);
}

char * levelGetMessage(int nMessage)
{
    int nEpisode = gGameOptions.nEpisode;
    int nLevel = gGameOptions.nLevel;
    /* Port: a message number from the map (a trigger command 64 + n, a
     * lock message) outside the level's 32 is no message. */
    if ((unsigned int)nMessage >= kMaxMessages)
        return NULL;
    levelCurrentText(nEpisode, nLevel);
    char *pMessage = gLevelText.Messages[nMessage];
    if (*pMessage == 0)
        return NULL;
    return pMessage;
}

/* The title after its last path separator. */
static char * levelTitleTail(char *pTitle)
{
    int nLength = 0;
    while (pTitle[nLength])
        nLength++;
    for (int i = nLength-1; i > 0; i--)
    {
        if ((pTitle[i] == '/') || (pTitle[i] == '\\'))
            return &pTitle[i+1];
    }
    return pTitle;
}

char * levelGetTitle(void)
{
    int nEpisode = gGameOptions.nEpisode;
    int nLevel = gGameOptions.nLevel;
    levelCurrentText(nEpisode, nLevel);
    char *pTitle = gLevelText.Title;
    if (*pTitle == 0)
        return NULL;
    return levelTitleTail(pTitle);
}

/* uMapCRC: dbReadMapCRC is not ported (dbLoadMap sets it from the map
 * pack); zLevelSong: no song files. The current level's text is read here,
 * at every level set-up. */
void levelSetupOptions(int nEpisode, int nLevel)
{
    gGameOptions.nEpisode = nEpisode;
    gGameOptions.nLevel = nLevel;
    CopyName(gGameOptions.zLevelName, gEpisodeInfo[nEpisode].levelsInfo[nLevel].Filename);
    gGameOptions.nTrackNumber = gEpisodeInfo[nEpisode].levelsInfo[nLevel].SongId;
    levelCurrentText(nEpisode, nLevel);
}

/* The keys of every level; the title and the messages are read for the
 * current level (levelLoadText), the author, song file, fog and weather
 * have no reader here. */
void levelLoadMapInfo(IniFile *pIni, LEVELINFO *pLevelInfo, const char *pzSection)
{
    pLevelInfo->SongId = IniFile_GetKeyInt(pIni, pzSection, -1, "Track", -1);
    pLevelInfo->EndingA = IniFile_GetKeyInt(pIni, pzSection, -1, "EndingA", -1);
    pLevelInfo->EndingB = IniFile_GetKeyInt(pIni, pzSection, -1, "EndingB", -1);
}

/* The episodes' titles are read when the front end asks
 * (game_episode_title); cut scenes, CutSceneALevel and BloodBathOnly are
 * the menus' and the cut scenes' (not ported); CutSceneB is kept as the
 * flag levelEndLevel sets kGameFlagPlayOutro from. */
void levelLoadDefaults(void)
{
    char buffer[16];
    char buffer2[16];
    levelInitINI(nINISelected);
    memset(gEpisodeInfo, 0, sizeof(gEpisodeInfo));
    gLevelText.nIni = -1;
    int i;
    for (i = 0; i < kMaxEpisodes; i++)
    {
        NameNumber(buffer, "Episode", i+1);
        if (!IniFile_SectionExists(BloodINI, buffer, -1))
            break;
        EPISODEINFO *pEpisodeInfo = &gEpisodeInfo[i];
        const char *pValue;
        pEpisodeInfo->bCutsceneB = IniFile_GetKeyString(BloodINI, buffer, -1, "CutSceneB", "", &pValue) > 0;
        int j;
        for (j = 0; j < kMaxLevels; j++)
        {
            LEVELINFO *pLevelInfo = &pEpisodeInfo->levelsInfo[j];
            NameNumber(buffer2, "Map", j+1);
            if (!IniFile_KeyExists(BloodINI, buffer, -1, buffer2))
                break;
            const char *pMap;
            int nMap = IniFile_GetKeyString(BloodINI, buffer, -1, buffer2, NULL, &pMap);
            CopyMapName(pLevelInfo->Filename, (int)sizeof(pLevelInfo->Filename), pMap, nMap, buffer);
            CheckSectionAbend(pLevelInfo->Filename);
            levelLoadMapInfo(BloodINI, pLevelInfo, pLevelInfo->Filename);
        }
        pEpisodeInfo->nLevels = j;
    }
    gEpisodeCount = i;
}

/* The map's .DEF file is the empty user INI (gUserIni): episode 1, the
 * episode's next level, no track, no endings. The episode's title is the
 * menu's. */
UNIT_CODE(gstart) void levelAddUserMap(const char *pzMap)
{
    int nEpisode = ClipRange(IniFile_GetKeyInt(&gUserIni, NULL, -1, "Episode", 0), 0, 5);
    EPISODEINFO *pEpisodeInfo = &gEpisodeInfo[nEpisode];
    int nLevel = ClipRange(IniFile_GetKeyInt(&gUserIni, NULL, -1, "Level", pEpisodeInfo->nLevels), 0, 15);
    if (nLevel >= pEpisodeInfo->nLevels)
    {
        if (pEpisodeInfo->nLevels == 0)
            gEpisodeCount++;
        nLevel = pEpisodeInfo->nLevels++;
    }
    LEVELINFO *pLevelInfo = &pEpisodeInfo->levelsInfo[nLevel];
    int nMap = 0;
    while (pzMap[nMap])
        nMap++;
    CopyMapName(pLevelInfo->Filename, (int)sizeof(pLevelInfo->Filename), pzMap, nMap, "user map");
    levelLoadMapInfo(&gUserIni, pLevelInfo, NULL);
    pEpisodeInfo->nUserMaps |= (uint16_t)(1u<<nLevel);
    gLevelText.nIni = -1;
    gGameOptions.nEpisode = nEpisode;
    gGameOptions.nLevel = nLevel;
    CopyName(gGameOptions.zLevelName, pLevelInfo->Filename);
}

/* osdcmd_map's search: the last level of the table with that file name. */
static UNIT_CODE(gstart) bool levelFindMap(const char *pzName)
{
    bool bFound = false;
    for (int i = 0; i < gEpisodeCount; i++)
    {
        EPISODEINFO *pEpisodeInfo = &gEpisodeInfo[i];
        for (int j = 0; j < pEpisodeInfo->nLevels; j++)
        {
            LEVELINFO *pLevelInfo = &pEpisodeInfo->levelsInfo[j];
            if (NameEqual(pLevelInfo->Filename, pzName))
            {
                gGameOptions.nEpisode = i;
                gGameOptions.nLevel = j;
                bFound = true;
            }
        }
    }
    return bFound;
}

UNIT_CODE(gstart) void levelSelectMap(const char *pzName)
{
    if (levelFindMap(pzName))
        return;
    int nOther = nINISelected == kIniBlood ? kIniCryptic : kIniBlood;
    uint32_t nBytes;
    if (eng_res(ENG_RES_INI, nOther, &nBytes))
    {
        nINISelected = nOther;
        levelLoadDefaults();
        if (levelFindMap(pzName))
            return;
    }
    if (nINISelected != kIniBlood)
    {
        nINISelected = kIniBlood;
        levelLoadDefaults();
    }
    levelAddUserMap(pzName);
}

void levelGetNextLevels(int nEpisode, int nLevel, int *pnEndingA, int *pnEndingB)
{
    dassert(pnEndingA != NULL && pnEndingB != NULL);
    LEVELINFO *pLevelInfo = &gEpisodeInfo[nEpisode].levelsInfo[nLevel];
    int nEndingA = pLevelInfo->EndingA;
    if (nEndingA >= 0)
        nEndingA--;
    int nEndingB = pLevelInfo->EndingB;
    if (nEndingB >= 0)
        nEndingB--;
    *pnEndingA = nEndingA;
    *pnEndingB = nEndingB;
}

void levelEndLevel(int nExitType)
{
    int nEndingA, nEndingB;
    EPISODEINFO *pEpisodeInfo = &gEpisodeInfo[gGameOptions.nEpisode];
    gLevelExitType = nExitType;
    gGameOptions.uGameFlags |= kGameFlagContinuing;
    levelGetNextLevels(gGameOptions.nEpisode, gGameOptions.nLevel, &nEndingA, &nEndingB);
    switch (nExitType)
    {
    case kLevelExitNormal:
        if (nEndingA == -1) // no more levels (reached end of episode), trigger credits
        {
            if (pEpisodeInfo->bCutsceneB) // if ending cutscene file present, set to play movie
                gGameOptions.uGameFlags |= kGameFlagPlayOutro;
            gGameOptions.nLevel = 0;
            gGameOptions.uGameFlags |= kGameFlagEnding;
        }
        else
            gNextLevel = nEndingA;
        break;
    case kLevelExitSecret:
        if (nEndingB == -1) // no more levels (reached end of episode), trigger credits
        {
            if (gGameOptions.nEpisode + 1 < gEpisodeCount)
            {
                if (pEpisodeInfo->bCutsceneB) // if ending cutscene file present, set to play movie
                    gGameOptions.uGameFlags |= kGameFlagPlayOutro;
                gGameOptions.nLevel = 0;
                gGameOptions.uGameFlags |= kGameFlagEnding;
            }
            else
            {
                gGameOptions.nLevel = 0;
                gGameOptions.uGameFlags |= kGameFlagContinuing;
            }
        }
        else
            gNextLevel = nEndingB;
        break;
    }
}

int levelExitType(void)
{
    return gLevelExitType;
}

void levelRestart(void)
{
    levelSetupOptions(gGameOptions.nEpisode, gGameOptions.nLevel);
    gStartNewGame = true;
}

bool levelRestartRequested(void)
{
    bool bRequested = gStartNewGame;
    gStartNewGame = false;
    return bRequested;
}

/* CD audio is on (the reference's CDAudioToggle) when the cart has CD
 * tracks: a level with a Track plays that track, looped. Otherwise (the
 * shareware's cart, or a level without a Track) the level's Song plays,
 * looped, from the cart's songs; a level without a Song, or a song the
 * cart does not have, is the reference's failed sndPlaySong. True on
 * failure, as the reference's. bSetLevelSong sets zLevelSong, a file name
 * the cart's options do not keep. */
UNIT_CODE(gstart) bool levelTryPlayMusic(int nEpisode, int nLevel, bool bSetLevelSong)
{
    UNREFERENCED_PARAMETER(bSetLevelSong);
    int nTrack = gEpisodeInfo[nEpisode].levelsInfo[nLevel].SongId;
    if (nTrack > 0 && eng_snd_music_tracks() > 0)
    {
        eng_snd_music(nTrack, 1);
        return false;
    }
    levelCurrentText(nEpisode, nLevel);
    if (gLevelText.Song[0] == 0)
        return true;
    return eng_snd_song(gLevelText.Song, ENG_SND_MUSIC_LOOP) != 0;
}

UNIT_CODE(gstart) void levelTryPlayMusicOrNothing(int nEpisode, int nLevel)
{
    if (levelTryPlayMusic(nEpisode, nLevel, true))
        sndStopSong();
}

UNIT_CODE(gsave) void LevelsLoadSave_Load(void)
{
    LoadSave_Read(&gNextLevel, sizeof(gNextLevel));
    LoadSave_Read(&gGameOptions, sizeof(gGameOptions));
}

UNIT_CODE(gsave) void LevelsLoadSave_Save(void)
{
    LoadSave_Write(&gNextLevel, sizeof(gNextLevel));
    LoadSave_Write(&gGameOptions, sizeof(gGameOptions));
}

/* ---- the front end's level table (b64/game.h) ---- */

/* The front end lists the episodes of every INI the engine has, BLOOD.INI's
 * first, then CRYPTIC.INI's (Cryptic Passage, Cryptic BloodBath): episode
 * numbers run on across them. The reference picks the add-on's INI at
 * start-up instead; here a new game picks it (game_new) and a map start
 * finds the INI by the map's name (levelSelectMap). The table is read from
 * the INI text, not from gEpisodeInfo, which is the running game's. */
static IniFile gFrontIni;       /* the INI that is not selected */
static int nFrontIni = -1;

static const IniFile * levelFrontIni(int nIni)
{
    if (nIni == nINISelected)
        return BloodINI;
    if (nFrontIni != nIni)
    {
        uint32_t nBytes = 0;
        const char *pText = (const char *)eng_res(ENG_RES_INI, nIni, &nBytes);
        if (!pText)
            return NULL;
        IniFile_Init(&gFrontIni, pText, (int)nBytes);
        nFrontIni = nIni;
    }
    return &gFrontIni;
}

/* levelLoadDefaults' counts: Episode1.. sections, Map1.. keys. */
static int levelFrontEpisodes(const IniFile *pIni)
{
    char buffer[16];
    int i;
    for (i = 0; i < kMaxEpisodes; i++)
    {
        NameNumber(buffer, "Episode", i+1);
        if (!IniFile_SectionExists(pIni, buffer, -1))
            break;
    }
    return i;
}

static int levelFrontLevels(const IniFile *pIni, int nEpisode)
{
    char buffer[16], buffer2[16];
    NameNumber(buffer, "Episode", nEpisode+1);
    int j;
    for (j = 0; j < kMaxLevels; j++)
    {
        NameNumber(buffer2, "Map", j+1);
        if (!IniFile_KeyExists(pIni, buffer, -1, buffer2))
            break;
    }
    return j;
}

/* The INI and its own episode number of front-end episode `episode`. */
static const IniFile * levelFrontEpisode(int32_t episode, int *pIni, int *pEpisode)
{
    if (episode < 0)
        return NULL;
    for (int nIni = 0; nIni < kIniCount; nIni++)
    {
        const IniFile *pIniFile = levelFrontIni(nIni);
        if (!pIniFile)
            continue;
        int nEpisodes = levelFrontEpisodes(pIniFile);
        if (episode < nEpisodes)
        {
            *pIni = nIni;
            *pEpisode = episode;
            return pIniFile;
        }
        episode -= nEpisodes;
    }
    return NULL;
}

void levelFrontSelect(int32_t episode)
{
    int nIni, nEpisode;
    if (!levelFrontEpisode(episode, &nIni, &nEpisode))
        nIni = kIniBlood, nEpisode = 0;
    if (nIni != nINISelected)
    {
        nINISelected = nIni;
        levelLoadDefaults();
    }
    gGameOptions.nEpisode = ClipRange(nEpisode, 0, gEpisodeCount > 0 ? gEpisodeCount-1 : 0);
}

/* The difficulty menu's items (menu.cpp itemDifficulty1..5). */
static const char *const zSkillNames[] = {
    "STILL KICKING", "PINK ON THE INSIDE", "LIGHTLY BROILED", "WELL DONE", "EXTRA CRISPY"
};

static char zFrontEpisodeTitle[32], zFrontLevelTitle[32], zFrontMap[16];

/* The MapN value of the level, copied as levelLoadDefaults copies it, in
 * zFrontMap; NULL outside the table. */
static const char * levelFrontMap(int32_t episode, int32_t level, const IniFile **ppIni)
{
    int nIni, nEpisode;
    const IniFile *pIni = levelFrontEpisode(episode, &nIni, &nEpisode);
    if (!pIni || level < 0 || level >= levelFrontLevels(pIni, nEpisode))
        return NULL;
    char buffer[16], buffer2[16];
    NameNumber(buffer, "Episode", nEpisode+1);
    NameNumber(buffer2, "Map", level+1);
    const char *pMap;
    int nMap = IniFile_GetKeyString(pIni, buffer, -1, buffer2, NULL, &pMap);
    CopyMapName(zFrontMap, (int)sizeof(zFrontMap), pMap, nMap, buffer);
    if (ppIni)
        *ppIni = pIni;
    return zFrontMap;
}

int32_t game_episode_count(void)
{
    int nCount = 0;
    for (int nIni = 0; nIni < kIniCount; nIni++)
    {
        const IniFile *pIni = levelFrontIni(nIni);
        if (pIni)
            nCount += levelFrontEpisodes(pIni);
    }
    return nCount;
}

/* levelLoadDefaults' episode title: strncpy(title, GetKeyString(EpisodeN,
 * "Title", "EpisodeN"), 31). */
const char *game_episode_title(int32_t episode)
{
    int nIni, nEpisode;
    const IniFile *pIni = levelFrontEpisode(episode, &nIni, &nEpisode);
    if (!pIni)
        return NULL;
    char buffer[16];
    NameNumber(buffer, "Episode", nEpisode+1);
    IniFile_CopyKeyString(pIni, buffer, -1, "Title", buffer, zFrontEpisodeTitle, 31);
    zFrontEpisodeTitle[31] = 0;
    return zFrontEpisodeTitle;
}

const char *game_episode_first_map(int32_t episode)
{
    return levelFrontMap(episode, 0, NULL);
}

/* The episode's BloodBathOnly key (levels.cpp levelLoadDefaults: the
 * episode menus offer such an episode for BloodBath and teams only). */
int32_t game_episode_flags(int32_t episode)
{
    int nIni, nEpisode;
    const IniFile *pIni = levelFrontEpisode(episode, &nIni, &nEpisode);
    if (!pIni)
        return 0;
    char buffer[16];
    NameNumber(buffer, "Episode", nEpisode+1);
    return IniFile_GetKeyInt(pIni, buffer, -1, "BloodBathOnly", 0) ? (int32_t)GAME_EP_BLOODBATH_ONLY : 0;
}

int32_t game_level_count(int32_t episode)
{
    int nIni, nEpisode;
    const IniFile *pIni = levelFrontEpisode(episode, &nIni, &nEpisode);
    return pIni ? levelFrontLevels(pIni, nEpisode) : 0;
}

const char *game_level_map(int32_t episode, int32_t level)
{
    return levelFrontMap(episode, level, NULL);
}

/* The level's Title key as levelLoadText reads it, after its last path
 * separator as levelGetTitle returns it. */
const char *game_level_title(int32_t episode, int32_t level)
{
    const IniFile *pIni;
    const char *pzMap = levelFrontMap(episode, level, &pIni);
    if (!pzMap)
        return NULL;
    IniFile_CopyKeyString(pIni, pzMap, -1, "Title", pzMap, zFrontLevelTitle, 31);
    zFrontLevelTitle[31] = 0;
    return levelTitleTail(zFrontLevelTitle);
}

int32_t game_skill_count(void)
{
    return (int32_t)(sizeof(zSkillNames)/sizeof(zSkillNames[0]));
}

const char *game_skill_name(int32_t skill)
{
    if (skill < 0 || skill >= game_skill_count())
        return NULL;
    return zSkillNames[skill];
}
