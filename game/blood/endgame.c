/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/endgame.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "endgame.h"
#include "levels.h"
#include "loadsave.h"
#include "view.h"

CKillMgr gKillMgr;
CSecretMgr gSecretMgr;

bool gKillMgr_AllowedType(spritetype *pSprite)
{
    if (!pSprite)
        return false;
    if (pSprite->statnum != kStatDude)
        return false;
    if (pSprite->type == kDudeGargoyleStatueFlesh || pSprite->type == kDudeGargoyleStatueStone) // if statue gargoyle, do not count as enemy until they activate
        return false;
    return pSprite->type != kDudeBat && pSprite->type != kDudeRat && pSprite->type != kDudeInnocent && pSprite->type != kDudeBurningInnocent;
}

UNIT_CODE(gstart) void gKillMgr_SetCount(int nCount)
{
    gKillMgr.at0 = nCount;
}

void gKillMgr_AddCount(int nCount)
{
    gKillMgr.at0 += nCount;
}

void gKillMgr_AddCountSprite(spritetype* pSprite)
{
    dassert(pSprite != NULL);
    if (gKillMgr_AllowedType(pSprite))// check type before adding to enemy count
        gKillMgr.at0++;
}

void gKillMgr_AddKill(spritetype* pSprite)
{
    dassert(pSprite != NULL);
    if (gKillMgr_AllowedType(pSprite)) // check type before adding to enemy kills
        gKillMgr.at4++;
}

void gKillMgr_RemoveKill(spritetype* pSprite)
{
    if (gKillMgr.at4 <= 0)
        return;
    dassert(pSprite != NULL);
    if (gKillMgr_AllowedType(pSprite)) // check type before removing from enemy kills
        gKillMgr.at4--;
}

UNIT_CODE(gstart) void gKillMgr_CountTotalKills(void)
{
    gKillMgr.at0 = 0;
    for (int nSprite = headspritestat[kStatDude]; nSprite >= 0; nSprite = nextspritestat[nSprite])
    {
        spritetype* pSprite = &sprite[nSprite];
        if (pSprite->type < kDudeBase || pSprite->type >= kDudeMax)
            ThrowError("Non-enemy sprite (%d) in the enemy sprite list.", nSprite);
        if (gKillMgr_AllowedType(pSprite))
            gKillMgr_AddCount(1);
    }
}

UNIT_CODE(gstart) void gKillMgr_Clear(void)
{
    gKillMgr.at0 = gKillMgr.at4 = 0;
}

void gSecretMgr_SetCount(int nCount)
{
    gSecretMgr.nAllSecrets = nCount;
}

void gSecretMgr_Found(int nType)
{
    if (nType == 0) gSecretMgr.nNormalSecretsFound++;
    else if (nType < 0) {
        viewSetSystemMessage("Invalid secret type %d triggered.", nType);
        return;
    } else gSecretMgr.nSuperSecretsFound++;

    if (gGameOptions.nGameType == kGameTypeSinglePlayer) {
        switch (Random(2)) {
            case 0:
                viewSetMessage("A secret is revealed.", 0, MESSAGE_PRIORITY_SECRET);
                break;
            case 1:
                viewSetMessage("You found a secret.", 0, MESSAGE_PRIORITY_SECRET);
                break;
        }
    }
}

void gSecretMgr_Clear(void)
{
    gSecretMgr.nAllSecrets = gSecretMgr.nNormalSecretsFound = gSecretMgr.nSuperSecretsFound = 0;
}

/* The numbers of CKillMgr::Draw ("KILLS: at4 OF at0") and CSecretMgr::Draw
 * ("SECRETS: found OF max(found, all)", the super secret line), with the
 * level's time. */
void game_level_stats(game_level_stats_t *out)
{
    out->kills = gKillMgr.at4;
    out->total_kills = gKillMgr.at0;
    out->secrets = gSecretMgr.nNormalSecretsFound;
    out->total_secrets = ClipLow(gSecretMgr.nAllSecrets, gSecretMgr.nNormalSecretsFound);
    out->super_secrets = gSecretMgr.nSuperSecretsFound;
    out->time_ticks = gLevelTime;
    out->par_ticks = -1;
}

/* The end screen's multiplayer branch (CKillMgr::Draw: name and frags per
 * player) with each player's fragInfo (the who-killed-whom table) and the
 * team scores. Deaths: kills by the other players plus suicides (playerFrag
 * takes one frag of the victim's own entry for each, except in co-op,
 * where frags are not counted). */
void game_match_stats(game_match_stats_t *out)
{
    memset(out, 0, sizeof(*out));
    out->players = numplayers;
    out->mode = gGameOptions.nGameType;
    for (int i = connecthead; i >= 0; i = connectpoint2[i])
    {
        out->frags[i] = gPlayer[i].fragCount;
        for (int j = 0; j < kMaxPlayers; j++)
        {
            out->frag_info[i][j] = gPlayer[i].fragInfo[j];
            out->deaths[j] += i == j ? -gPlayer[i].fragInfo[j] : gPlayer[i].fragInfo[j];
        }
    }
    out->team_score[0] = gPlayerScores[0];
    out->team_score[1] = gPlayerScores[1];
    out->time_ticks = gLevelTime;
    out->kills = gKillMgr.at4;
}

UNIT_CODE(gsave) void EndGameLoadSave_Load(void)
{
    LoadSave_Read(&gSecretMgr.nAllSecrets, 4);
    LoadSave_Read(&gSecretMgr.nNormalSecretsFound, 4);
    LoadSave_Read(&gSecretMgr.nSuperSecretsFound, 4);
    LoadSave_Read(&gKillMgr.at0, 4);
    LoadSave_Read(&gKillMgr.at4, 4);
}

UNIT_CODE(gsave) void EndGameLoadSave_Save(void)
{
    LoadSave_Write(&gSecretMgr.nAllSecrets, 4);
    LoadSave_Write(&gSecretMgr.nNormalSecretsFound, 4);
    LoadSave_Write(&gSecretMgr.nSuperSecretsFound, 4);
    LoadSave_Write(&gKillMgr.at0, 4);
    LoadSave_Write(&gKillMgr.at4, 4);
}
