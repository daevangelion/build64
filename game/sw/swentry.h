/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's code units); see game/sw/LICENSE. */
/* The functions of the closure units (swunit.h) that resident code, the
 * map start's units and other units call or keep the address of: through
 * this resident table only (docs/architecture.md section 6, D18), so no
 * code outside a unit refers to the unit and no unit to another. A call is
 * made only while the unit is loaded: the families a map can need and
 * sobj are its closure (SwMapClosure), mp is loaded in any match. Include
 * after game.h. */
#ifndef SW_SWENTRY_H
#define SW_SWENTRY_H

#define SW_ENTRY(name) (swEntry.name)

typedef struct
    {
    /* the families (ActorSpawn, DoDamage, ActorChooseDeath, SpawnItemsMatch,
     * DoTeleRipper, the serpent's skull ring) */
    int (*SetupBunny)(short), (*BunnyHatch2)(short), (*DoBunnyRipHeart)(short);
    int (*SetupCoolg)(short), (*SetupCoolie)(short), (*SetupEel)(short), (*SetupGirlNinja)(short);
    int (*SetupGoro)(short), (*SetupHornet)(short), (*SetupLava)(short), (*SetupNinja)(short);
    int (*SetupToiletGirl)(short), (*SetupWashGirl)(short), (*SetupCarGirl)(short);
    int (*SetupMechanicGirl)(short), (*SetupSailorGirl)(short), (*SetupPruneGirl)(short);
    int (*SetupTrashCan)(short), (*SetupPachinkoLight)(short), (*SetupPachinko1)(short);
    int (*SetupPachinko2)(short), (*SetupPachinko3)(short), (*SetupPachinko4)(short);
    int (*SetupRipper)(short), (*DoRipperRipHeart)(short);
    int (*SetupRipper2)(short), (*DoRipper2RipHeart)(short);
    void (*Ripper2Hatch)(short);
    int (*SetupSerp)(short), (*SetupSkel)(short), (*SetupSumo)(short), (*SetupZilla)(short);
    int (*SetupSkull)(short), (*SetupBetty)(short), (*DoSkullBeginDeath)(short), (*DoBettyBeginDeath)(short);
    /* sobj: sector objects */
    int (*AddSpriteToSectorObject)(short, SECTOR_OBJECTp);
    SECTOR_OBJECTp (*DetectSectorObject)(SECTORp);
    SECTOR_OBJECTp (*DetectSectorObjectByWall)(WALLp);
    VOID (*RefreshPoints)(SECTOR_OBJECTp, int, int, BOOL);
    VOID (*DoPlayerBeginOperate)(PLAYERp);
    VOID (*DoPlayerBeginRemoteOperate)(PLAYERp, SECTOR_OBJECTp);
    VOID (*MoveSectorObjects)(SECTOR_OBJECTp, short);
    BOOL (*TestKillSectorObject)(SECTOR_OBJECTp);
    VOID (*VehicleSetSmoke)(SECTOR_OBJECTp, ANIMATORp);
    int (*InitSobjGun)(PLAYERp);
    ANIMATORp SpawnVehicleSmoke;
    soANIMATORp ScaleSectorObject, MorphFloor, MorphTornado, DoTornadoObject, DoAutoTurretObject;
    /* mp: a match's own code */
    char *(*KilledPlayerMessage)(PLAYERp, PLAYERp);
    int (*SearchSpawnPosition)(PLAYERp);
    VOID (*DisplayFragNumbers)(PLAYERp);
    void (*PauseMultiPlay)(void);
    } SW_UNIT_ENTRIES;
extern const SW_UNIT_ENTRIES swEntry;
#endif
