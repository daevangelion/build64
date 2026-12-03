/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from NBlood source/blood/src/ai.cpp at 497385d6; see game/blood/LICENSE. */
/* Copyright (C) 2010-2019 EDuke32 developers and contributors
 * Copyright (C) 2019 Nuke.YKT */
#include "common_game.h"
#include "aiunit.h"
#include "db.h"
#include "levels.h"

uint32_t gAiFamilies;

#define F(f) (1u << kAiFamily_##f)

static const char *const familyName[kAiFamilyCount] = {
#define X(f) #f,
    AI_FAMILIES(X)
#undef X
};

/* Families grouped into units (docs/architecture.md section 6: at most 16
 * units in all). The groups follow which families the 69 maps need
 * together (blood-trace --units): worst map E6M5, 21 frames of 4 KiB at
 * the cart's -Os sizes; every family in one unit would be 22. */
static const struct { const char *pzUnit; uint32_t nFamilies; } aiUnits[] = {
    { "ai_cult", F(cult) | F(burn) | F(zomba) | F(zombf) | F(innoc) },
    { "ai_garg", F(garg) },
    { "ai_ghost", F(ghost) },
    { "ai_beast", F(beast) | F(caleb) | F(pod) },
    { "ai_boss", F(cerber) | F(tchern) },
    { "ai_water", F(boneel) | F(gilbst) },
    { "ai_spid", F(spid) | F(hand) | F(hound) },
    { "ai_small", F(bat) | F(rat) },
};

const char *aiFamilyName(int nFamily)
{
    return nFamily >= 0 && nFamily < kAiFamilyCount ? familyName[nFamily] : "?";
}

const char *aiFamilyUnit(int nFamily)
{
    for (int i = 0; i < ARRAY_SSIZE(aiUnits); i++)
        if (aiUnits[i].nFamilies & (1u << nFamily))
            return aiUnits[i].pzUnit;
    return "?";
}

/* The families whose code a sprite of dude type nType can run, and the
 * types it can turn into or spawn (ai.c, actor.c, actormove.c, aibeast.c,
 * aigarg.c, aispid.c, aizomba.c, player.c: the type changes and
 * actSpawnDude calls). When in doubt a family is included. */
static uint32_t TypeFamilies(int nType, int *pNext, int *pNextCount)
{
    *pNextCount = 0;
#define NEXT(t) (pNext[(*pNextCount)++] = (t))
    switch (nType)
    {
    case kDudeCultistTommy:
    case kDudeCultistShotgun:
    case kDudeCultistTommyProne:
    case kDudeCultistShotgunProne:
    case kDudeCultistTesla:
    case kDudeCultistTNT:
        NEXT(kDudeBurningCultist); NEXT(kDudeCultistTommy); NEXT(kDudeCultistShotgun);
        return F(cult) | F(burn);
    case kDudeCultistBeast:
        NEXT(kDudeBurningCultist); NEXT(kDudeBeast);
        return F(cult) | F(burn) | F(beast);
    case kDudeBurningCultist:
        NEXT(kDudeCultistTommy); NEXT(kDudeCultistShotgun);
        return F(burn) | F(cult);
    case kDudeZombieAxeNormal:
    case kDudeZombieAxeBuried:
    case kDudeZombieAxeLaying:
        NEXT(kDudeZombieAxeNormal); NEXT(kDudeBurningZombieAxe);
        return F(zomba) | F(burn);
    case kDudeBurningZombieAxe:
        return F(zomba) | F(burn);
    case kDudeZombieButcher:
        NEXT(kDudeBurningZombieButcher);
        return F(zombf) | F(burn);
    case kDudeBurningZombieButcher:
        return F(zombf) | F(burn);
    case kDudeInnocent:
        NEXT(kDudeBurningInnocent);
        return F(innoc) | F(burn);
    case kDudeBurningInnocent:
        return F(innoc) | F(burn);
    case kDudeTinyCaleb:
        NEXT(kDudeBurningTinyCaleb);
        return F(caleb) | F(burn);
    case kDudeBurningTinyCaleb:
        return F(caleb) | F(burn);
    case kDudeBeast:
        NEXT(kDudeBurningBeast);
        return F(beast) | F(burn);
    case kDudeBurningBeast:
        return F(beast) | F(burn);
    case kDudeGargoyleFlesh:
    case kDudeGargoyleStone:
    case kDudeGargoyleStatueFlesh:
    case kDudeGargoyleStatueStone:
        return F(garg);
    case kDudePhantasm:
        return F(ghost);
    case kDudeHellHound:
        return F(hound);
    case kDudeHand:
        return F(hand);
    case kDudeSpiderBrown:
    case kDudeSpiderRed:
    case kDudeSpiderBlack:
    case kDudeSpiderMother:
        return F(spid);
    case kDudeGillBeast:
        return F(gilbst);
    case kDudeBoneEel:
        return F(boneel);
    case kDudeBat:
        return F(bat);
    case kDudeRat:
        return F(rat);
    case kDudePodGreen:
    case kDudeTentacleGreen:
    case kDudePodFire:
    case kDudeTentacleFire:
    case kDudePodMother:
    case kDudeTentacleMother:
        return F(pod);
    case kDudeCerberusTwoHead:
        NEXT(kDudeCerberusOneHead);
        return F(cerber);
    case kDudeCerberusOneHead:
        return F(cerber);
    case kDudeTchernobog:
        return F(tchern);
    default:
        return 0;
    }
#undef NEXT
}

uint32_t aiMapFamilies(void)
{
    /* Seed: every dude sprite and every type a spawn marker names. */
    bool seen[kDudeMax-kDudeBase];
    int stack[kDudeMax-kDudeBase];
    int nStack = 0;
    memset(seen, 0, sizeof(seen));
    for (int i = 0; i < kMaxSprites; i++)
    {
        spritetype *pSprite = &sprite[i];
        if (pSprite->statnum >= kMaxStatus)
            continue;
        int nType = pSprite->type;
        if (pSprite->type == kMarkerDudeSpawn && pSprite->extra > 0)
            nType = xsprite[pSprite->extra].data1;
        if (nType >= kDudeBase && nType < kDudeMax && !seen[nType-kDudeBase])
        {
            seen[nType-kDudeBase] = true;
            stack[nStack++] = nType;
        }
    }
    uint32_t nFamilies = 0;
    while (nStack > 0)
    {
        int next[8], nNext;
        nFamilies |= TypeFamilies(stack[--nStack], next, &nNext);
        for (int i = 0; i < nNext; i++)
        {
            if (!seen[next[i]-kDudeBase])
            {
                seen[next[i]-kDudeBase] = true;
                stack[nStack++] = next[i];
            }
        }
    }
    return nFamilies;
}

void aiUnitsMapStart(void)
{
    gAiFamilies = aiMapFamilies();
    const char *names[ARRAY_SIZE(aiUnits)+1];
    uint32_t nUnits = 0;
    for (int i = 0; i < ARRAY_SSIZE(aiUnits); i++)
        if (aiUnits[i].nFamilies & gAiFamilies)
            names[nUnits++] = aiUnits[i].pzUnit;
    /* M7: a match's own code (viewmp.c), not an enemy family. */
    if (gGameOptions.nGameType != kGameTypeSinglePlayer)
        names[nUnits++] = "mp";
    eng_code_units(names, nUnits);
}
