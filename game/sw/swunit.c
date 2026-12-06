/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's code units); see game/sw/LICENSE. */
/* The game's code units (swunit.h): the entry table, the map's closure
 * and the units' entry points. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "swentry.h"
#include "tags.h"
#include "net.h"
#include "trigger.h"
#include "swmem.h"

uint32_t swUnitFamilies;
int swUnitSobj, swUnitMp;

int SetupBunny(short), BunnyHatch2(short), DoBunnyRipHeart(short), SetupCoolg(short), SetupCoolie(short);
int SetupEel(short), SetupGirlNinja(short), SetupGoro(short), SetupHornet(short), SetupLava(short), SetupNinja(short);
int SetupToiletGirl(short), SetupWashGirl(short), SetupCarGirl(short), SetupMechanicGirl(short), SetupSailorGirl(short);
int SetupPruneGirl(short), SetupTrashCan(short), SetupPachinkoLight(short), SetupPachinko1(short);
int SetupPachinko2(short), SetupPachinko3(short), SetupPachinko4(short), SetupRipper(short), DoRipperRipHeart(short);
int SetupRipper2(short), DoRipper2RipHeart(short), SetupSerp(short), SetupSkel(short), SetupSumo(short);
int SetupZilla(short), SetupSkull(short), SetupBetty(short), DoSkullBeginDeath(short), DoBettyBeginDeath(short);
void Ripper2Hatch(short);
int AddSpriteToSectorObject(short, SECTOR_OBJECTp);
SECTOR_OBJECTp DetectSectorObject(SECTORp);
SECTOR_OBJECTp DetectSectorObjectByWall(WALLp);
VOID RefreshPoints(SECTOR_OBJECTp, int, int, BOOL);
VOID DoPlayerBeginOperate(PLAYERp);
VOID DoPlayerBeginRemoteOperate(PLAYERp, SECTOR_OBJECTp);
VOID MoveSectorObjects(SECTOR_OBJECTp, short);
BOOL TestKillSectorObject(SECTOR_OBJECTp);
VOID VehicleSetSmoke(SECTOR_OBJECTp, ANIMATORp);
int InitSobjGun(PLAYERp);
ANIMATOR SpawnVehicleSmoke;
soANIMATOR ScaleSectorObject, MorphFloor, MorphTornado, DoTornadoObject, DoAutoTurretObject;
char *KilledPlayerMessage(PLAYERp, PLAYERp);
int SearchSpawnPosition(PLAYERp);
VOID DisplayFragNumbers(PLAYERp);
void PauseMultiPlay(void);

const SW_UNIT_ENTRIES swEntry =
    {
    SetupBunny, BunnyHatch2, DoBunnyRipHeart,
    SetupCoolg, SetupCoolie, SetupEel, SetupGirlNinja,
    SetupGoro, SetupHornet, SetupLava, SetupNinja,
    SetupToiletGirl, SetupWashGirl, SetupCarGirl,
    SetupMechanicGirl, SetupSailorGirl, SetupPruneGirl,
    SetupTrashCan, SetupPachinkoLight, SetupPachinko1,
    SetupPachinko2, SetupPachinko3, SetupPachinko4,
    SetupRipper, DoRipperRipHeart,
    SetupRipper2, DoRipper2RipHeart,
    Ripper2Hatch,
    SetupSerp, SetupSkel, SetupSumo, SetupZilla,
    SetupSkull, SetupBetty, DoSkullBeginDeath, DoBettyBeginDeath,
    AddSpriteToSectorObject, DetectSectorObject, DetectSectorObjectByWall, RefreshPoints,
    DoPlayerBeginOperate, DoPlayerBeginRemoteOperate, MoveSectorObjects, TestKillSectorObject,
    VehicleSetSmoke, InitSobjGun, SpawnVehicleSmoke,
    ScaleSectorObject, MorphFloor, MorphTornado, DoTornadoObject, DoAutoTurretObject,
    KilledPlayerMessage, SearchSpawnPosition, DisplayFragNumbers, PauseMultiPlay
    };

static const char *const familyName[SW_FAM_COUNT] = {
#define X(f, u) #f,
    SW_FAMILIES(X)
#undef X
};
static const char *const familyUnit[SW_FAM_COUNT] = {
#define X(f, u) #u,
    SW_FAMILIES(X)
#undef X
};

const char *SwFamilyName(int family)
{
    return family >= 0 && family < SW_FAM_COUNT ? familyName[family] : "?";
}

const char *SwFamilyUnit(int family)
{
    return family >= 0 && family < SW_FAM_COUNT ? familyUnit[family] : "?";
}

#define F(f) (1u << SW_FAM_##f)

/* The spawn and transformation paths between families (the reference's
 * calls that make a sprite of another family): a coolie's death makes a
 * coolg (SpawnCoolg); the serpent's skull ring and the sumo's skull attack
 * make skulls (InitSerpRing, InitSumoSkull); the serpent's palette-25
 * meteor ends in a teleport effect that hatches a ripper2 (SpawnMeteorExp,
 * DoTeleRipper, Ripper2Hatch). The player's heart spawns zombies, which
 * are resident. */
UNIT_CODE(gstart) uint32_t SwFamilySpawns(int family)
{
    switch (family)
    {
    case SW_FAM_coolie: return F(coolg);
    case SW_FAM_serp: return F(skull) | F(ripper2);
    case SW_FAM_sumo: return F(skull);
    default: return 0;
    }
}

/* The family whose Setup ActorSpawn (sprite.c) runs for a sprite of this
 * picnum, -1 for none: the same cases. */
UNIT_CODE(gstart) static int PicFamily(short picnum)
{
    switch (picnum)
    {
    case COOLIE_RUN_R0: return SW_FAM_coolie;
    case NINJA_RUN_R0: case NINJA_CRAWL_R0: return SW_FAM_ninja;
    case GORO_RUN_R0: return SW_FAM_goro;
    case 1441: case COOLG_RUN_R0: return SW_FAM_coolg;
    case EEL_RUN_R0: return SW_FAM_eel;
    case SUMO_RUN_R0: return SW_FAM_sumo;
    case ZILLA_RUN_R0: return SW_FAM_zilla;
    case TOILETGIRL_R0: case WASHGIRL_R0: case CARGIRL_R0: case MECHANICGIRL_R0: case SAILORGIRL_R0:
    case PRUNEGIRL_R0: case TRASHCAN: case 623: case PACHINKO1: case PACHINKO2: case PACHINKO3: case PACHINKO4:
        return SW_FAM_misc;
    case BUNNY_RUN_R0: return SW_FAM_bunny;
    case RIPPER_RUN_R0: return SW_FAM_ripper;
    case RIPPER2_RUN_R0: return SW_FAM_ripper2;
    case SERP_RUN_R0: return SW_FAM_serp;
    case LAVA_RUN_R0: return SW_FAM_lava;
    case SKEL_RUN_R0: return SW_FAM_skel;
    case HORNET_RUN_R0: return SW_FAM_hornet;
    case SKULL_R0: case BETTY_R0: return SW_FAM_skull;
    case GIRLNINJA_RUN_R0: return SW_FAM_girlninj;
    default: return -1;
    }
}

/* The map's closure from the raw map, before SpriteSetup: every sprite's
 * family by picnum at any skill (actors placed, waiting for a spawn
 * trigger or a respawn), the spawn items that hatch a bunny (tag 3 90-92,
 * SpawnItemsMatch; any sprite carrying the tag counts), then the spawn
 * paths. sobj when the map has a sector object: a sector tagged
 * TAG_OBJECT_CENTER..+99 (SectorSetup), an object's bounding sprites, an
 * operational sector (DoPlayerBeginOperate), a remote-control trigger
 * (DoPlayerBeginRemoteOperate) or a wall already marked as an object's
 * (DetectSectorObjectByWall). mp in any match. When in doubt a unit is
 * included. */
UNIT_CODE(gstart) static void SwMapClosure(void)
{
    uint32_t fams = 0, more;
    int i, f, sobj = 0;

    for (i = 0; i < build_spritepool; i++) // the pool (3,072) is below MAXSPRITES
    {
        SPRITEp sp = &sprite[i];

        if (sp->statnum >= MAXSTATUS)
            continue;
        f = PicFamily(sp->picnum);
        if (f >= 0)
            fams |= 1u << f;
        if (SP_TAG3(sp) >= 90 && SP_TAG3(sp) <= 92)
            fams |= F(bunny);
        if (sp->picnum == ST1)
        {
            if (sp->hitag == 1 || (sp->hitag >= 500 && sp->hitag < 600) || sp->hitag == SECT_SO_CENTER ||
                (sp->hitag == TRIGGER_SECTOR && SP_TAG5(sp) == TRIGGER_TYPE_REMOTE_SO))
                sobj = 1;
        }
    }
    for (i = 0; i < numsectors; i++)
        if (LOW_TAG(i) >= TAG_OBJECT_CENTER && LOW_TAG(i) < TAG_OBJECT_CENTER + 100)
            sobj = 1;
    for (i = 0; i < numwalls; i++)
        if (TEST(wall[i].extra, WALLFX_SECTOR_OBJECT))
            sobj = 1;
    do
    {
        more = fams;
        for (f = 0; f < SW_FAM_COUNT; f++)
            if (fams & (1u << f))
                more |= SwFamilySpawns(f);
        if (more == fams)
            break;
        fams = more;
    } while (1);
    swUnitFamilies = fams;
    swUnitSobj = sobj;
    swUnitMp = CommPlayers > 1 || gNet.MultiGameType != MULTI_GAME_NONE;
}

int SwClosureUnits(const char **names)
{
    static const char *const units[] = {
#define X(u) #u,
        SW_FAMILY_UNITS(X)
#undef X
    };
    int n = 0, u, f;

    for (u = 0; u < (int)(sizeof(units) / sizeof(units[0])); u++)
        for (f = 0; f < SW_FAM_COUNT; f++)
            if ((swUnitFamilies & (1u << f)) && !strcmp(familyUnit[f], units[u]))
            {
                names[n++] = units[u];
                break;
            }
    if (swUnitSobj)
        names[n++] = "sobj";
    if (swUnitMp)
        names[n++] = "mp";
    return n;
}

void SwUnitsMapStart(void)
{
    const char *names[SW_UNITS_MAX];

    eng_code_units(names, (uint32_t)SwClosureUnits(names));
}

BOOL InitLevelStart(VOID);
VOID InitLevelSpawn(VOID);
VOID SortBreakInfo(VOID);
void sw_levels_init(void);

UNIT_CODE(gstart) uint32_t b64_unit_gstart(uint32_t op)
{
    if (op == SW_GSTART_BOOT)
    {
        /* game_init's one-time part: the tile count, the game state row,
         * the edition's tables, the sound table's samples by file name,
         * the break tables in the oracle's order */
        sw_tiles_bound();
        sw_mem_boot();
        sw_levels_init();
        SwVocResolve();
        SortBreakInfo();
        return 1;
    }
    if (!InitLevelStart())
        return 0;
    SwMapClosure();
    return 1;
}

UNIT_CODE(gspawn) uint32_t b64_unit_gspawn(uint32_t op)
{
    (void)op;
    InitLevelSpawn();
    return 0;
}

/* The closure units' entries in the engine's dispatch table (never
 * called: resident code reaches them through swEntry). */
#define UNIT_ENTRY(u) \
    UNIT_CODE(u) uint32_t b64_unit_##u(uint32_t op); \
    UNIT_CODE(u) uint32_t b64_unit_##u(uint32_t op) { return op; }
SW_FAMILY_UNITS(UNIT_ENTRY)
UNIT_ENTRY(sobj)
UNIT_ENTRY(mp)
