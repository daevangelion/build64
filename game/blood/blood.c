/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/blood.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "actor.h"
#include "ai.h"
#include "aiunit.h"
#include "asound.h"
#include "blood.h"
#include "bot.h"
#include "config.h"
#include "controls.h"
#include "db.h"
#include "droppack.h"
#include "dude.h"
#include "endgame.h"
#include "eventq.h"
#include "fx.h"
#include "gib.h"
#include "gamemem.h"
#include "globals.h"
#include "levels.h"
#include "player.h"
#include "sectorfx.h"
#include "seq.h"
#include "sfx.h"
#include "sound.h"
#include "tile.h"
#include "trig.h"
#include "triggers.h"
#include "view.h"
#include "warp.h"
#include "weapon.h"

int gNetPlayers;
bool gPaused;
bool gQuitGame;
bool gRestartGame = false;

GINPUT gInput[kMaxPlayers];

/* M7 local match (D23): the frag and time limits are the front end's
 * rules, not the reference's (its network menu has neither); the end they
 * cause (matchCheckEnd, viewmp.c) is reported by game_stop_info. Not
 * simulation state: not saved (no saves in a match) and not hashed. */
int gMatchFragLimit, gMatchTimeLimit;
bool gMatchEnd;

static UNIT_CODE(gstart) void PrecacheDude(spritetype *pSprite)
{
    DUDEINFO *pDudeInfo = getDudeInfo(pSprite->type);
    seqPrecacheId(pDudeInfo->seqStartID);
    seqPrecacheId(pDudeInfo->seqStartID+5);
    seqPrecacheId(pDudeInfo->seqStartID+1);
    seqPrecacheId(pDudeInfo->seqStartID+2);
    switch (pSprite->type)
    {
    case kDudeCultistTommy:
    case kDudeCultistTommyProne:
    case kDudeCultistShotgun:
    case kDudeCultistShotgunProne:
    case kDudeCultistTesla:
    case kDudeCultistTNT:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        seqPrecacheId(pDudeInfo->seqStartID+9);
        seqPrecacheId(pDudeInfo->seqStartID+13);
        seqPrecacheId(pDudeInfo->seqStartID+14);
        seqPrecacheId(pDudeInfo->seqStartID+15);
        break;
    case kDudeZombieButcher:
    case kDudeGillBeast:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        seqPrecacheId(pDudeInfo->seqStartID+9);
        seqPrecacheId(pDudeInfo->seqStartID+10);
        seqPrecacheId(pDudeInfo->seqStartID+11);
        break;
    case kDudeGargoyleStatueFlesh:
    case kDudeGargoyleStatueStone:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+6);
        fallthrough__; /* fall through */
    case kDudeGargoyleFlesh:
    case kDudeGargoyleStone:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        seqPrecacheId(pDudeInfo->seqStartID+9);
        break;
    case kDudePhantasm:
    case kDudeHellHound:
    case kDudeSpiderBrown:
    case kDudeSpiderRed:
    case kDudeSpiderBlack:
    case kDudeTchernobog:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        break;
    case kDudeSpiderMother:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        pDudeInfo = getDudeInfo(kDudeSpiderBrown);
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        pDudeInfo = getDudeInfo(kDudeSpiderRed);
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        break;
    case kDudeCerberusTwoHead:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        fallthrough__; /* fall through */
    case kDudeHand:
    case kDudeBoneEel:
    case kDudeBat:
    case kDudeRat:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        break;
    case kDudeCultistBeast:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        break;
    case kDudeZombieAxeBuried:
        seqPrecacheId(pDudeInfo->seqStartID+12);
        seqPrecacheId(pDudeInfo->seqStartID+9);
        fallthrough__; /* fall through */
    case kDudeZombieAxeLaying:
        seqPrecacheId(pDudeInfo->seqStartID+10);
        fallthrough__; /* fall through */
    case kDudeZombieAxeNormal:
        seqPrecacheId(pDudeInfo->seqStartID+6);
        seqPrecacheId(pDudeInfo->seqStartID+7);
        seqPrecacheId(pDudeInfo->seqStartID+8);
        seqPrecacheId(pDudeInfo->seqStartID+11);
        seqPrecacheId(pDudeInfo->seqStartID+13);
        seqPrecacheId(pDudeInfo->seqStartID+14);
        break;
    }
}

static UNIT_CODE(gstart) void PrecacheThing(spritetype *pSprite) {
    switch (pSprite->type) {
        case kThingGlassWindow: // worthless...
        case kThingFluorescent:
            seqPrecacheId(12);
            break;
        case kThingSpiderWeb:
            seqPrecacheId(15);
            break;
        case kThingMetalGrate:
            seqPrecacheId(21);
            break;
        case kThingFlammableTree:
            seqPrecacheId(25);
            seqPrecacheId(26);
            break;
        case kTrapMachinegun:
            seqPrecacheId(38);
            seqPrecacheId(40);
            seqPrecacheId(28);
            break;
        case kThingObjectGib:
        //case kThingObjectExplode: weird that only gib object is precached and this one is not
            break;
    }
    tilePrecacheTile(pSprite->picnum, 1);
}

/* The reference's PreloadTiles: here every call ends as a tile hint to the
 * engine (eng_tile_hint), the weapon and status-bar tiles included. The
 * mini HUD's tiles are kept resident first (viewKeepTiles, port: the map's
 * hints overfill the tile cache, and a hinted digit not drawn for a while
 * is evicted), then the status bar's hints (viewPrecacheTiles) come first,
 * not after WeaponPrecache as in the reference: the cache refuses hints
 * that no longer fit. Hints are not simulation state. */
UNIT_CODE(gstart) void PreloadCache(void)
{
    int skyTile = -1;
    viewKeepTiles();
    viewPrecacheTiles();
    for (int i = 0; i < numsectors; i++)
    {
        tilePrecacheTile(sector[i].floorpicnum, 0);
        tilePrecacheTile(sector[i].ceilingpicnum, 0);
        if ((sector[i].ceilingstat&1) != 0 && skyTile == -1)
            skyTile = sector[i].ceilingpicnum;
    }
    for (int i = 0; i < numwalls; i++)
    {
        tilePrecacheTile(wall[i].picnum, 0);
        if (wall[i].overpicnum >= 0)
            tilePrecacheTile(wall[i].overpicnum, 0);
    }
    for (int i = 0; i < kMaxSprites; i++)
    {
        if (sprite[i].statnum < kMaxStatus)
        {
            spritetype *pSprite = &sprite[i];
            switch (pSprite->statnum)
            {
            case kStatDude:
                PrecacheDude(pSprite);
                break;
            case kStatThing:
                PrecacheThing(pSprite);
                break;
            default:
                tilePrecacheTile(pSprite->picnum, 1);
                break;
            }
        }
    }

    // Precache common SEQs
    for (int i = 0; i < 100; i++)
    {
        seqPrecacheId(i);
    }

    tilePrecacheTile(1147, 1); // water drip
    tilePrecacheTile(1160, 1); // blood drip

    // Player SEQs
    seqPrecacheId(dudeInfo[31].seqStartID+6);
    seqPrecacheId(dudeInfo[31].seqStartID+7);
    seqPrecacheId(dudeInfo[31].seqStartID+8);
    seqPrecacheId(dudeInfo[31].seqStartID+9);
    seqPrecacheId(dudeInfo[31].seqStartID+10);
    seqPrecacheId(dudeInfo[31].seqStartID+14);
    seqPrecacheId(dudeInfo[31].seqStartID+15);
    seqPrecacheId(dudeInfo[31].seqStartID+12);
    seqPrecacheId(dudeInfo[31].seqStartID+16);
    seqPrecacheId(dudeInfo[31].seqStartID+17);
    seqPrecacheId(dudeInfo[31].seqStartID+18);

    if (skyTile > -1 && skyTile < kMaxTiles)
    {
        for (int i = 1; i < gSkyCount; i++)
            tilePrecacheTile(skyTile+i, 0);
    }

    WeaponPrecache();
    fxPrecache();
    gibPrecache();
}

/* gPlayerTemp: a pool table (gamemem.c). */
int gHealthTemp[kMaxPlayers];
int gChokeCounter[kMaxPlayers];

vec3_t startpos;
int16_t startang, startsectnum;

/* The reference's StartLevel with its EndLevel. The map is loaded and its
 * world tables are bound when this runs; the previous map's tables are
 * gone with the map pool, so the player statistics an episode carries to
 * the next level were set aside when the level ended (ProcessFrame). The
 * engine picks the map: a new start finds its episode and level by the
 * map's name (the reference's menu or map command); a start after a level
 * end is the end screen's Finish (CEndGameMgr::Finish), the episode's
 * gNextLevel, whose file the engine loaded (game_stop_info).
 * Port: the reference's body is code unit gstart's (gameunit.h), in two
 * halves around the families' closure, which only resident code may ask
 * for: the map's records and options (kGStartLoad), then everything that
 * may run a family's code (kGStartPlay). */
static GAMEOPTIONS *pStartOptions;
static const game_map_t *pStartMap;

static UNIT_CODE(gstart) int StartLevelLoad(GAMEOPTIONS *pOpt, const game_map_t *pMap)
{
    sndKillAllSounds();
    sfxKillAllSounds();
    ambKillAll();
    gameMemMapStart(pMap);
    /* Packs go with the map (docs/specs/blood-droppack.md 1). */
    if (gDropPacks)
        memset(gDropPacks->pack, 0, sizeof(gDropPacks->pack));
    seqKillAll();
    memset(gInput, 0, sizeof(gInput));
    /* Every mode: the reference's multiplayer start takes the episode and
     * level from the start-game record, here the map the engine loaded
     * (game_new_match). The start record's weaponsV10x is the menu's. */
    if (!(pOpt->uGameFlags&kGameFlagContinuing))
    {
        levelSelectMap(pMap->name);
        levelSetupOptions(pOpt->nEpisode, pOpt->nLevel);
    }
    else
        levelSetupOptions(pOpt->nEpisode, gNextLevel);

    ///////
    pOpt->weaponsV10x = gWeaponsV10x;
    ///////
    if (pOpt->nGameType != kGameTypeSinglePlayer)
    {
        gBlueFlagDropped = false;
        gRedFlagDropped = false;
        gView = gMe;
    }
    int nStartX, nStartY, nStartZ;
    if (dbLoadMap(pMap,&nStartX,&nStartY,&nStartZ,&startang,&startsectnum,&pOpt->uMapCRC))
        return 1;
    startpos.x = nStartX;
    startpos.y = nStartY;
    startpos.z = nStartZ;
    return 0;
}

static UNIT_CODE(gstart) void StartLevelPlay(GAMEOPTIONS *pOpt)
{
    wsrand(pOpt->uMapCRC);
    gKillMgr_Clear();
    gSecretMgr_Clear();
    gLevelTime = 0;
    automapping = 1;

    for (int i = 0; i < kMaxSprites; i++)
    {
        spritetype *pSprite = &sprite[i];
        if (pSprite->statnum < kMaxStatus && pSprite->extra > 0) {

            XSPRITE *pXSprite = &xsprite[pSprite->extra];
            if ((pXSprite->lSkill & (1 << pOpt->nDifficultyQuantity)) || (pXSprite->lS && pOpt->nGameType == kGameTypeSinglePlayer)
                || (pXSprite->lB && pOpt->nGameType == kGameTypeBloodBath) || (pXSprite->lT && pOpt->nGameType == kGameTypeTeams)
                || (pXSprite->lC && pOpt->nGameType == kGameTypeCoop)) {

                DeleteSprite(i);
                continue;
            }
        }
    }

    startpos.z = getflorzofslope(startsectnum,startpos.x,startpos.y);
    for (int i = 0; i < kMaxPlayers; i++) {
        gStartZone[i].x = startpos.x;
        gStartZone[i].y = startpos.y;
        gStartZone[i].z = startpos.z;
        gStartZone[i].sectnum = startsectnum;
        gStartZone[i].ang = startang;
    }
    InitSectorFX();
    warpInit();
    actInit(false);
    evInit();
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
    {
        if (!(pOpt->uGameFlags&kGameFlagContinuing)) // if new game
        {
            if (numplayers == 1)
            {
                gProfile[i].skill = gSkill;
                gProfile[i].nAutoAim = gAutoAim;
                gProfile[i].nWeaponSwitch = gWeaponSwitch;
            }
            playerInit(i,0);
        }
        else if (pOpt->nGameType == kGameTypeTeams) // if ctf mode and went to next level, reset scores
            playerResetScores(i);
        playerStart(i, 1);
        gChokeCounter[i] = 0;
    }
    if (pOpt->uGameFlags&kGameFlagContinuing) // if episode is in progress, restore player stats
    {
        for (int i = connecthead; i >= 0; i = connectpoint2[i])
        {
            PLAYER *pPlayer = &gPlayer[i];
            if (gHealthTemp[i] == 0) // if player is dead, reset player between levels
            {
                playerReset(pPlayer); // reset ammo, weapons, etc
                if (pPlayer->pDudeInfo != NULL) // if dude info is available, reset health
                    pPlayer->pXSprite->health = pPlayer->pDudeInfo->startHealth<<4;
                continue;
            }
            pPlayer->pXSprite->health &= 0xf000;
            pPlayer->pXSprite->health |= gHealthTemp[i];
            pPlayer->weaponQav = gPlayerTemp[i].weaponQav;
            pPlayer->curWeapon = gPlayerTemp[i].curWeapon;
            pPlayer->weaponState = gPlayerTemp[i].weaponState;
            pPlayer->weaponAmmo = gPlayerTemp[i].weaponAmmo;
            pPlayer->qavCallback = gPlayerTemp[i].qavCallback;
            pPlayer->qavLoop = gPlayerTemp[i].qavLoop;
            pPlayer->weaponTimer = gPlayerTemp[i].weaponTimer;
            pPlayer->nextWeapon = gPlayerTemp[i].nextWeapon;
            pPlayer->lastWeapon = gPlayerTemp[i].lastWeapon;
        }
    }
    pOpt->uGameFlags &= ~(kGameFlagContinuing|kGameFlagEnding);
    PreloadCache();
    gFrameClock = 0;
    trInit();
    if (!packItemActive(gMe, kPackDivingSuit)) // if diving suit is not active, turn off reverb sound effect
        sfxSetReverb(0);
    ambInit();
    gFrame = 0;
    levelTryPlayMusicOrNothing(pOpt->nEpisode, pOpt->nLevel);
    viewSetMessage("", 0, MESSAGE_PRIORITY_NORMAL);
    viewClearInterpolations();
    totalclock = 0;
    gPaused = 0;
    gGameStarted = 1;
}

/* An online client's map start (thin mode, D26, net.c): the per-map tables
 * and the map's records, the view's per-map tables (sector effects, link
 * tables, the level's title) and the tile hints; no simulation. */
static UNIT_CODE(gstart) void StartLevelThinUnit(const game_map_t *pMap)
{
    gameMemMapStart(pMap);
    seqKillAll();
    dbLoadMapThin(pMap);
    levelSelectMap(pMap->name);
    levelSetupOptions(gGameOptions.nEpisode, gGameOptions.nLevel);
    InitSectorFXThin();
    warpInitThin();
    viewForgetFrames();
    PreloadCache();
    gFrameClock = 0;
    gFrame = 0;
    gLevelTime = 0;
    totalclock = 0;
    gPaused = 0;
}

UNIT_CODE(gstart) uint32_t b64_unit_gstart(uint32_t nOp)
{
    if (nOp == kGStartLoad)
        return (uint32_t)StartLevelLoad(pStartOptions, pStartMap);
    if (nOp == kGStartThin)
    {
        StartLevelThinUnit(pStartMap);
        return 0;
    }
    StartLevelPlay(pStartOptions);
    return 0;
}

void StartLevelThin(const game_map_t *pMap)
{
    pStartMap = pMap;
    eng_code_run("gstart", kGStartThin);
}

void StartLevel(GAMEOPTIONS *pOpt, const game_map_t *pMap)
{
    pStartOptions = pOpt;
    pStartMap = pMap;
    if (eng_code_run("gstart", kGStartLoad))
    {
        gQuitGame = true;
        return;
    }
    aiUnitsMapStart(); /* the enemy families' code units (aiunit.h) */
    eng_code_run("gstart", kGStartPlay);
}

/* The reference takes the tick's input from its network queue; here it is
 * gInput[player], set by game_tick. */
void ProcessFrame(void)
{
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
        playerLatchInput(&gPlayer[i], &gInput[i]);
    /* The reference computes the network checksum here every eighth frame,
     * also in single player; its first word is a draw from wrand. The
     * checksum is not ported, the draw is (it moves every later draw). */
    if (!(gFrame&7))
    {
        wrand();
    }
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
    {
        if (gPlayer[i].input.keyFlags.restart)
        {
            gPlayer[i].input.keyFlags.restart = 0;
            levelRestart();
            return;
        }
        if (gPlayer[i].input.keyFlags.pause)
        {
            gPlayer[i].input.keyFlags.pause = 0;
            gPaused = !gPaused;
        }
    }
    viewClearInterpolations();
    if (gPaused)
        return;
    /* Drop packs' lifetimes, before anything this tick may make or take
     * one: a pack made in tick T is still there after tick T+899 and gone
     * after tick T+900. */
    if (dropPacksOn())
        dropPackProcess(); /* code unit mp: loaded in a match */
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
    {
        PLAYER *pPlayer = &gPlayer[i];
        viewBackupView(i);
        playerProcess(pPlayer);
        if (pPlayer->hand == 1)
        {
            gChokeCounter[i] += (kTicsPerFrame<<1);
            while (gChokeCounter[i] >= kTicsPerSec)
            {
                playerHandChoke(pPlayer);
                gChokeCounter[i] -= kTicsPerSec;
            }
        }
    }
    trProcessBusy();
    evProcess((int)gFrameClock);
    seqProcess(kTicsPerFrame);
    DoSectorPanning();
    actProcessSprites();
    actPostProcess();
    sndProcess();
    ambProcess();
    viewUpdateDelirium();
    viewUpdateShake();
    sfxUpdate3DSounds();
    gLevelTime++;
    gFrame++;
    gFrameClock += kTicsPerFrame;
    if (gGameOptions.uGameFlags&kGameFlagContinuing)
    {
        for (int i = connecthead; i >= 0; i = connectpoint2[i])
        {
            memcpy(&gPlayerTemp[i],&gPlayer[i],sizeof(PLAYER));
            gHealthTemp[i] = xsprite[gPlayer[i].pSprite->extra].health;
        }
        sndFadeSong(4000);
        seqKillAll();
        if (gGameOptions.uGameFlags&kGameFlagEnding)
        {
            gGameOptions.uGameFlags &= ~(kGameFlagContinuing|kGameFlagEnding);
            gRestartGame = 1;
            gQuitGame = 1;
        }
    }
}

/* ---- the entry points the engine calls (b64svc.h) ---- */

/* The connect list of a local match: players 0..n-1, player 0 the local
 * one of the reference (gMe: the oracle's sessions run on player 0's
 * machine, so the simulation's gMe branches keep player 0). */
void SetPlayers(int nPlayers)
{
    connecthead = 0;
    for (int i = 0; i < nPlayers; i++)
        connectpoint2[i] = i+1 < nPlayers ? i+1 : -1;
    myconnectindex = 0;
    numplayers = nPlayers;
    gNetPlayers = nPlayers;
    gMe = gView = &gPlayer[myconnectindex];
}

/* Port: the body is code unit ginit's (gameunit.h). */
UNIT_CODE(ginit) uint32_t b64_unit_ginit(uint32_t nOp)
{
    if (nOp == kGInitThin)
        gameMemThinBoot();
    else
        gameMemBoot();
    build_set_spritelists(BUILD_LISTS_TAIL);
    /* Effects (status 1) never carry the blocking bits (cstat 1, 256): they
     * enter only through gFX_fxSpawn (InsertSprite's cstat 128, the effect
     * table's 0/80/514/610, flips in bits 4 and 8; the other way in, a full
     * pool reusing a status-9 sprite, finds none: no game code and no map
     * makes one), and the 224 frames of the 28 effect sequences set
     * neither bit (measured on every campaign run and long session). */
    build_sprite_passive_status(kStatFX);
    /* Sector markers (status 10, types 3, 4, 5, 8) and ambient sounds
     * (status 12, type 710) never carry them either. Only the map puts a
     * sprite on these statuses: no InsertSprite, ChangeSpriteStat or
     * posted change names them, and a respawn returns a sprite to the
     * status it had when actCheckRespawn took it (a dude's, a thing's or an
     * item's). No map sets either bit on them, nor the extension's Vector
     * flag, trInit's way to add CSTAT_SPRITE_BLOCK_HITSCAN (every sprite
     * of the 69 retail and 8 shareware maps); no code sets either bit on
     * their types, and no sequence plays on them. Items (status 3) are not
     * declared: the maps' spray cans, TNT bundles and boxes and the flag
     * bases carry CSTAT_SPRITE_BLOCK_HITSCAN, which hitscan's CLIPMASK1
     * tests. */
    build_sprite_passive_status(kStatMarker);
    build_sprite_passive_status(kStatAmbience);
    SetPlayers(1);
    memcpy(&gGameOptions, &gSingleGameOptions, sizeof(GAMEOPTIONS));
    tileInit();
    powerupInit();
    trigInit();
    WeaponInit();
    levelLoadDefaults();
    return 0;
}

void game_init(void)
{
    eng_code_run("ginit", kGInitBoot);
}

/* game_session (b64/game.h): the oracle's play sessions (test/oracle,
 * play.py) give the reference's cheats (god mode, every weapon, full
 * ammunition and armour) at map start and every 1,800 ticks, and ignore
 * level exits. */
static uint32_t nSessionFlags;
static int nSessionTick;
int gSessionExitTicks;

static void SessionGive(PLAYER *pPlayer)
{
    playerSetGodMode(pPlayer, 1);
    for (int i = 0; i < kWeaponMax; i++)
        pPlayer->hasWeapon[i] = 1;
    for (int i = 0; i < 12; i++)
        pPlayer->ammoCount[i] = gAmmoInfo[i].max;
    for (int i = 0; i < 3; i++)
        pPlayer->armor[i] = 3200;
}

/* The skill as the reference's -s option sets it (blood.cpp:1575-1578). */
void game_session(int32_t skill, uint32_t flags)
{
    int nSkill = ClipRange(skill, 0, 4);
    gSkill = nSkill;
    gGameOptions.nDifficulty = gGameOptions.nDifficultyQuantity = gGameOptions.nDifficultyHealth = nSkill;
    nSessionFlags = flags;
    gSessionExitTicks = 0;
}

/* The reference's main loop: back at RESTART after an episode's end
 * (gRestartGame) the quit and restart requests are cleared before the
 * next game starts. */
void game_map_start(const game_map_t *map)
{
    SectorLightingForget();
    gQuitGame = false;
    gRestartGame = false;
    gMatchEnd = false;
    StartLevel(&gGameOptions, map);
    nSessionTick = 0;
    if (nSessionFlags & GAME_SESSION_GOD)
        SessionGive(&gPlayer[myconnectindex]);
    BOT_MAP_START();
}

/* The episode menu (gGameOptions.nEpisode) and the difficulty menu's
 * SetDifficultyAndStart: the three difficulties and gSkill, level 1, no
 * game flags, then StartLevel's new-game branch. Also nothing of an
 * earlier game: single-player options (gSingleGameOptions, as game_init),
 * the per-boot tables as at boot (gameMemNewGame: the carried player
 * gPlayerTemp, and what the reference's tables keep of the last level
 * where the new one does not write), no carried health, no next level, no
 * pending restart, no hit record (gHitInfo: the last hit scan's result,
 * the player's or an enemy's, which the reference keeps until the next one
 * and the save stream and the state hash hold; left over, the new game's
 * map start and its save base differ from a boot's after any game with a
 * hit scan).
 * The oracle's runs start from a boot: after game_new a map starts as
 * after a boot. View-only state is left as the last game left it (the
 * view generator qrand, the delirium roll's decay): the save runs game_new
 * in the middle of a game too and must not change what is drawn after it. */
/* bTables: the per-boot tables back to their boot state (an online client
 * in thin mode has only some of them, all set up by its map start). */
static void NewGame(int32_t episode, int32_t skill, bool bTables)
{
    int nSkill = ClipRange(skill, 0, 4);
    SetPlayers(1);
    gMatchFragLimit = gMatchTimeLimit = 0;
    memset(gProfile, 0, sizeof(gProfile));
    memcpy(&gGameOptions, &gSingleGameOptions, sizeof(GAMEOPTIONS));
    levelFrontSelect(episode);
    gGameOptions.nDifficulty = nSkill;
    gGameOptions.nDifficultyQuantity = nSkill;
    gGameOptions.nDifficultyHealth = nSkill;
    gSkill = nSkill;
    gGameOptions.nLevel = 0;
    gGameOptions.uGameFlags = kGameFlagNone;
    gNextLevel = 0;
    if (bTables)
        gameMemNewGame();
    memset(gHealthTemp, 0, sizeof(gHealthTemp));
    memset(&gHitInfo, 0, sizeof(gHitInfo));
    levelRestartRequested();
    gQuitGame = false;
    gRestartGame = false;
}

/* The network start menu's options (the start-game record) and every
 * player's profile (the reference's player setup menu sends each player's
 * own: here the match's skill, the configuration's aiming and weapon
 * switching, and "Player n"), on top of a new game (game_new). Mode 0 is a
 * new single-player game. The limits end a BloodBath or teams match (D23,
 * not the reference's). */
static void MatchSetOptions(const game_match_t *match);

void game_new_match(const game_match_t *match)
{
    game_new(match->episode, match->skill);
    MatchSetOptions(match);
}

void game_new(int32_t episode, int32_t skill)
{
    NewGame(episode, skill, true);
}

void MatchStartThin(const game_match_t *match)
{
    NewGame(match->episode, match->skill, false);
    MatchSetOptions(match);
}

static void MatchSetOptions(const game_match_t *match)
{
    /* Online matches have up to GAME_NET_PLAYERS_MAX players (D26: the
     * game's tables hold 8); a split-screen match has one pad each, at most
     * GAME_PLAYERS_MAX, which the front end gives. */
    int nPlayers = ClipRange(match->players, 1, GAME_NET_PLAYERS_MAX);
    int nMode = ClipRange(match->mode, kGameTypeSinglePlayer, kGameTypeTeams);
    gGameOptions.nLevel = ClipLow(match->level, 0);
    if (nMode == kGameTypeSinglePlayer)
        return;
    SetPlayers(nPlayers);
    gGameOptions.nGameType = nMode;
    gGameOptions.nMonsterSettings = ClipRange(match->monsters, 0, 2);
    gGameOptions.nWeaponSettings = ClipRange(match->weapons, 0, 3);
    gGameOptions.nItemSettings = ClipRange(match->items, 0, 2);
    gGameOptions.nRespawnSettings = ClipRange(match->respawn, 0, 2);
    gGameOptions.bFriendlyFire = match->friendly_fire != 0;
    gGameOptions.bPlayerKeys = ClipRange(match->keys, 0, 2);
    if (gDropPacks) /* NULL on a thin client */
        gDropPacks->bOn = match->drop_packs != 0;
    for (int i = 0; i < nPlayers; i++)
    {
        PROFILE *pProfile = &gProfile[i];
        memset(pProfile, 0, sizeof(*pProfile));
        pProfile->skill = gSkill;
        pProfile->nAutoAim = gAutoAim;
        pProfile->nWeaponSwitch = gWeaponSwitch;
        memcpy(pProfile->name, "Player ", 7);
        pProfile->name[7] = (char)('1'+i);
    }
    if (nMode >= kGameTypeBloodBath)
    {
        gMatchFragLimit = ClipLow(match->frag_limit, 0);
        gMatchTimeLimit = ClipLow(match->time_limit_ticks, 0);
    }
}

void ToGINPUT(const game_input_t *input, GINPUT *pInput)
{
    memset(pInput, 0, sizeof(*pInput));
    pInput->forward = input->forward;
    pInput->strafe = input->strafe;
    pInput->q16turn = input->turn;
    pInput->q16mlook = input->look;
    pInput->buttonFlags.jump = (input->buttons&GAME_IN_JUMP) != 0;
    pInput->buttonFlags.crouch = (input->buttons&GAME_IN_CROUCH) != 0;
    pInput->buttonFlags.shoot = (input->buttons&GAME_IN_FIRE) != 0;
    pInput->buttonFlags.shoot2 = (input->buttons&GAME_IN_ALTFIRE) != 0;
    pInput->buttonFlags.lookUp = (input->buttons&GAME_IN_LOOKUP) != 0;
    pInput->buttonFlags.lookDown = (input->buttons&GAME_IN_LOOKDOWN) != 0;
    pInput->keyFlags.action = (input->buttons&GAME_IN_USE) != 0;
    pInput->keyFlags.prevItem = (input->buttons&GAME_IN_PREVITEM) != 0;
    pInput->keyFlags.nextItem = (input->buttons&GAME_IN_NEXTITEM) != 0;
    pInput->keyFlags.useItem = (input->buttons&GAME_IN_USEITEM) != 0;
    pInput->keyFlags.prevWeapon = (input->buttons&GAME_IN_PREVWEAPON) != 0;
    pInput->keyFlags.nextWeapon = (input->buttons&GAME_IN_NEXTWEAPON) != 0;
    pInput->keyFlags.holsterWeapon = (input->buttons&GAME_IN_HOLSTER) != 0;
    pInput->keyFlags.lookCenter = (input->buttons&GAME_IN_LOOKCENTER) != 0;
    pInput->keyFlags.spin180 = (input->buttons&GAME_IN_SPIN180) != 0;
    pInput->keyFlags.pause = (input->buttons&GAME_IN_PAUSE) != 0;
    pInput->keyFlags.restart = (input->buttons&GAME_IN_RESTART) != 0;
    pInput->keyFlags.lastWeapon = (input->buttons&GAME_IN_LASTWEAPON) != 0;
    pInput->useFlags.useBeastVision = (input->buttons&GAME_IN_BEASTVISION) != 0;
    pInput->useFlags.useCrystalBall = (input->buttons&GAME_IN_CRYSTALBALL) != 0;
    pInput->useFlags.useJumpBoots = (input->buttons&GAME_IN_JUMPBOOTS) != 0;
    pInput->useFlags.useMedKit = (input->buttons&GAME_IN_MEDKIT) != 0;
    pInput->syncFlags.run = (input->buttons&GAME_IN_RUN) != 0;
    pInput->newWeapon = input->weapon;
}

/* input[i] is player i's; players past `count` (no pad) get a zero input. */
void game_tick(const game_input_t *input, int32_t count)
{
    SectorLightingUndo();
    /* The simulation's view is the reference's local player's (gView =
     * gMe); game_view moved it to the last drawn view's player. */
    viewSetView(myconnectindex);
    nSessionTick++;
    if ((nSessionFlags & (GAME_SESSION_GOD|GAME_SESSION_GIVE1800)) == (GAME_SESSION_GOD|GAME_SESSION_GIVE1800)
        && nSessionTick > 1 && nSessionTick % 1800 == 1)
        SessionGive(&gPlayer[myconnectindex]);
    memset(gInput, 0, sizeof(gInput));
    for (int i = 0; i < count && i < numplayers; i++)
        ToGINPUT(&input[i], &gInput[i]);
    /* The real-time clock the simulation reads is the tick clock (D14). */
    totalclock = gFrameClock;
    ProcessFrame();
    if (gGameOptions.nGameType >= kGameTypeBloodBath)
        matchCheckEnd(); /* code unit mp: loaded in a match */
}

void game_stop_info(game_stop_t *out)
{
    memset(out, 0, sizeof(*out));
    out->reason = GAME_STOP_NONE;
    out->next_episode = gGameOptions.nEpisode;
    out->next_level = gGameOptions.nLevel;
    if (levelRestartRequested())
        out->reason = GAME_STOP_RESTART;
    else if (gMatchEnd)
    {
        /* No map rotation (D23): the match's map again. */
        out->reason = GAME_STOP_MATCH_END;
        for (int i = 0; i < (int)sizeof(out->next_map)-1 && gGameOptions.zLevelName[i]; i++)
            out->next_map[i] = gGameOptions.zLevelName[i];
    }
    else if (gQuitGame)
    {
        /* After the credits the reference sets up episode 1 level 1
         * (levelSetupOptions(0,0)) and shows the menu; the engine goes
         * back to the scene's first map. */
        out->reason = GAME_STOP_EPISODE_END;
        out->next_episode = 0;
        out->next_level = 0;
    }
    else if (gGameOptions.uGameFlags&kGameFlagContinuing)
    {
        /* The end screen's Finish goes on to gNextLevel of the episode. */
        out->reason = levelExitType() == kLevelExitSecret ? GAME_STOP_EXIT_SECRET : GAME_STOP_EXIT_NORMAL;
        out->next_level = gNextLevel;
        const char *pzMap = levelGetFilename(gGameOptions.nEpisode, gNextLevel);
        for (int i = 0; i < (int)sizeof(out->next_map)-1 && pzMap[i]; i++)
            out->next_map[i] = pzMap[i];
    }
    if ((nSessionFlags & GAME_SESSION_NOEXIT) && out->reason != GAME_STOP_NONE && out->reason != GAME_STOP_RESTART)
    {
        gSessionExitTicks++;
        memset(out, 0, sizeof(*out));
        out->reason = GAME_STOP_NONE;
        out->next_episode = gGameOptions.nEpisode;
        out->next_level = gGameOptions.nLevel;
    }
}
