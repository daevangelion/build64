/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src/save.c at befcdd0; see game/sw/LICENSE. */
/* Saved games (docs/specs/sw-save.md, S17): game_save, game_save_sink,
 * game_load, game_save_tables and game_save_free on the engine's save path
 * (Blood's scheme: the stream S, XORed with the base the cart rebuilds after
 * game_new and the map start, free records cleared, coded).
 *
 * One stream, three uses: count (the layout, game_save_tables), write (a
 * sink) and read (game_load). A save is for the build that wrote it: records
 * are their in-memory bytes, every pointer member replaced in place by a
 * 4-byte token naming its target (section 3):
 *   engine records, sector objects, players: index + 1 (0 = NULL);
 *   a weapon picture: its position + 1 in its player's list (the list head
 *     0xFFFFFFFF);
 *   functions: the registry's (module << 16 | entry), modules counted from 1;
 *   constant data: (module << 22 | entry << 12 | element), the element in
 *     units of the pointer member's own type;
 *   a member of a record (a sector animation's target, an interpolated
 *     position): (kind << 29 | record << 13 | member), the member in units
 *     of the pointed-to type (TokMember).
 * The registry's fingerprint (its counts per module, saveable.c) heads the
 * stream; a load of another registry is refused.
 *
 * Layout. The fixed parts first, sized by the map (numsectors, numwalls,
 * the sprite pool, the sector objects the map sets up) and by constants:
 *   header (8 words: magic, fingerprint, numsectors, numwalls, pool, record
 *   slots, players, sector objects); the globals (timing state as saved,
 *   section 2's rule: no reset on load; the two level globals of section 4;
 *   the counters, flags and options the simulation reads); the mirror and
 *   camera table, the six sprite queues, the floor-wave, wall-wave and
 *   spring-board tables, the sector animations (MAXANIM records, those past
 *   AnimCnt zero), the track table; sectors, walls; the sprite table (pool
 *   records, game_save_tables' table 0: a free slot keeps sectnum, statnum
 *   and filler, 4.1), Numsprites and the six list arrays; the 2D map's
 *   seen bits; the sector records (a present byte per sector, then a record
 *   per sector); the player records; the sector objects; per sprite its
 *   record slot (-1 none); the SW_SAVE_SLOTS record slots (table 1: a free
 *   slot keeps nothing).
 * Then the parts whose length follows play: per player the weapon pictures
 * in list order (count, records); per record slot in use its per-wall
 * shade array and its rotation record with the two original-position
 * arrays; the track points; the interpolation lists.
 *
 * Record slots (5.2): a sprite's record keeps its slot while it lives. The
 * slots are reconciled at the map start and at every save: a sprite whose
 * record is gone frees its slot, a sprite with a new record takes the
 * lowest free one (sprites in index order). The slot table is the save's,
 * never the simulation's. */
#include "build.h"
#include "names2.h"
#include "panel.h"
#include "game.h"
#include "tags.h"
#include "lists.h"
#include "interp.h"
#include "net.h"
#include "jsector.h"
#include "weapon.h"
#include "track.h"
#include "ai.h"
#include "light.h"
#include "sounds.h"
#include "saveable.h"
#include "swunit.h"
#include "swsave.h"
#include "b64/game.h"

typedef char SwSavePointersAre4Bytes[sizeof(void *) == 4 ? 1 : -1];

extern GAME_SET gs;
extern short Level, Skill;
extern int krandcount;
extern uint32_t sw_ticks, sw_draws_base;
extern int totalsynctics, PlayClock, movefifoplc, ChopTics, GodMode;
extern unsigned int MoveThingsCount;
extern short wait_active_check_offset, LevelSecrets, TotalKillable, Bunny_Count, NormalVisibility;
extern short BossSpriteNum[3];
extern BOOL left_foot, serpwasseen, sumowasseen, zillawasseen, FinishedLevel;
extern char PlayerGravity;
extern TRACK Track[MAX_TRACKS];

#define SW_SAVE_MAGIC 0x53575331u /* "SWS1" */

enum { kCount, kWrite, kRead };
static int nMode;
static const uint8_t *pIn;
static uint32_t nPos, nSize;
static void (*pSink)(const uint8_t *, uint32_t, void *);
static void *pSinkCtx;
static int bBad; /* a read token named nothing */

/* The record slots: each sprite's slot (-1 none), MAXSPRITES entries in
 * the game state row (swmem.c); the slots in use (a bitmap); while a save
 * is written or read, the sprite of each slot (-1 free) on the unit's
 * stack. */
int16_t *SwSpriteSlot;
#define spriteSlot SwSpriteSlot
static uint8_t slotUsed[(SW_SAVE_SLOTS + 7) / 8];
static int16_t *slotOwner;
#define SlotIsUsed(k) (slotUsed[(k) >> 3] >> ((k) & 7) & 1)
/* The sector objects the map set up (the highest in use at map start + 1). */
static int16_t soCount;

enum { kTableSprite, kTableSlot, kTables };
static uint32_t layout[kTables];

static UNIT_CODE(gsave) void Io(void *p, uint32_t n)
{
    if (nMode == kWrite && n)
        pSink((const uint8_t *)p, n, pSinkCtx);
    else if (nMode == kRead)
    {
        if (nPos + n > nSize)
        {
            bBad = 1;
            memset(p, 0, n);
            nPos = nSize;
            return;
        }
        memcpy(p, pIn + nPos, n);
    }
    nPos += n;
}

/* The stream reached table t: in count mode its offset is recorded, when
 * writing it must be where the count put it. */
static UNIT_CODE(gsave) void Mark(int t)
{
    if (nMode == kCount)
        layout[t] = nPos;
    else if (nMode == kWrite && nPos != layout[t])
        sys_error("sw save: table %d at %lu, not %lu", t, (unsigned long)nPos, (unsigned long)layout[t]);
}

/* ---- tokens: save side ---- */

static UNIT_CODE(gsave) void Fail(const char *what, const void *p)
{
    sys_error("sw save: no token for %s %p", what, p);
}

static UNIT_CODE(gsave) uint32_t TokIndex(const void *p, const void *base, uint32_t size, uint32_t count, const char *what)
{
    uintptr_t d;

    if (!p)
        return 0;
    if (p == (const void *)-1)
        return 0xFFFFFFFFu; /* the map start's fill (memset -1) of unused entries */
    d = (uintptr_t)p - (uintptr_t)base;
    if ((uintptr_t)p < (uintptr_t)base || d % size || d / size >= count)
        Fail(what, p);
    return (uint32_t)(d / size) + 1u;
}

#define TokSprite(p) TokIndex((p), sprite, sizeof(spritetype), (uint32_t)build_spritepool, "sprite")
#define TokSector(p) TokIndex((p), sector, sizeof(sectortype), (uint32_t)numsectors, "sector")
#define TokWall(p) TokIndex((p), wall, sizeof(walltype), (uint32_t)numwalls, "wall")
#define TokSO(p) TokIndex((p), SectorObject, sizeof(SECTOR_OBJECT), MAX_SECTOR_OBJECTS, "sector object")
#define TokPlayer(p) TokIndex((p), Player, sizeof(PLAYER), SW_PLAYER_SLOTS, "player")

static UNIT_CODE(gsave) uint32_t TokCode(void *p)
{
    savedcodesym sym;

    if (!p)
        return 0;
    if (Saveable_FindCodeSym((saveable_code)p, &sym) || sym.module > 0xFFFFu || sym.index > 0xFFFFu)
        Fail("function", p);
    return sym.module << 16 | sym.index;
}

static UNIT_CODE(gsave) uint32_t TokData(void *p, uint32_t elem)
{
    saveddatasym sym;

    if (!p)
        return 0;
    if (Saveable_FindDataSym(p, &sym) || sym.offset % elem || sym.module > 63u || sym.index > 1023u ||
        sym.offset / elem > 4095u)
        Fail("data", p);
    return sym.module << 22 | sym.index << 12 | sym.offset / elem;
}

/* A member of a record: sector, wall, sprite, sector object, sprite record
 * (by its sprite), sector record (by its sector). */
enum { kMemSector = 1, kMemWall, kMemSprite, kMemSO, kMemUser, kMemSectUser };

static UNIT_CODE(gsave) uint32_t Member(uint32_t kind, uint32_t index, uintptr_t off, uint32_t unit, const void *p)
{
    if (off % unit || off / unit > 8191u || index > 0xFFFFu)
        Fail("member", p);
    return kind << 29 | index << 13 | (uint32_t)(off / unit);
}

static UNIT_CODE(gsave) uint32_t TokMember(void *p, uint32_t unit)
{
    uintptr_t a = (uintptr_t)p, d;
    int i;

    if (!p)
        return 0;
#define IN_TABLE(kind, base, type, count) \
    d = a - (uintptr_t)(base); \
    if (a >= (uintptr_t)(base) && d < sizeof(type) * (uintptr_t)(count)) \
        return Member(kind, (uint32_t)(d / sizeof(type)), d % sizeof(type), unit, p);
    IN_TABLE(kMemSector, sector, sectortype, numsectors)
    IN_TABLE(kMemWall, wall, walltype, numwalls)
    IN_TABLE(kMemSprite, sprite, spritetype, build_spritepool)
    IN_TABLE(kMemSO, SectorObject, SECTOR_OBJECT, MAX_SECTOR_OBJECTS)
#undef IN_TABLE
    for (i = 0; i < MAXSPRITES; i++)
        if (User[i] && a >= (uintptr_t)User[i] && a - (uintptr_t)User[i] < sizeof(USER))
            return Member(kMemUser, (uint32_t)i, a - (uintptr_t)User[i], unit, p);
    for (i = 0; i < numsectors; i++)
        if (SectUser[i] && a >= (uintptr_t)SectUser[i] && a - (uintptr_t)SectUser[i] < sizeof(SECT_USER))
            return Member(kMemSectUser, (uint32_t)i, a - (uintptr_t)SectUser[i], unit, p);
    Fail("member", p);
    return 0;
}

static UNIT_CODE(gsave) uint32_t TokPanel(PLAYERp pp, PANEL_SPRITEp psp)
{
    PANEL_SPRITEp cur, next;
    uint32_t n = 0;

    if (!psp)
        return 0;
    if ((LIST)psp == (LIST)&pp->PanelSpriteList)
        return 0xFFFFFFFFu;
    TRAVERSE(&pp->PanelSpriteList, cur, next)
        {
        n++;
        if (cur == psp)
            return n;
        }
    Fail("panel", psp);
    return 0;
}

/* ---- tokens: load side ---- */

static UNIT_CODE(gsave) uint32_t Tok(const void *field)
{
    uint32_t t;

    memcpy(&t, field, 4);
    return t;
}

static UNIT_CODE(gsave) void *UnIndex(uint32_t t, void *base, uint32_t size, uint32_t count)
{
    if (!t)
        return NULL;
    if (t == 0xFFFFFFFFu)
        return (void *)-1;
    if (t > count)
    {
        bBad = 1;
        return NULL;
    }
    return (uint8_t *)base + (t - 1u) * size;
}

static UNIT_CODE(gsave) void *UnCode(uint32_t t)
{
    savedcodesym sym;
    saveable_code p;

    sym.module = t >> 16;
    sym.index = t & 0xFFFFu;
    if (Saveable_RestoreCodeSym(&sym, &p))
    {
        bBad = 1;
        return NULL;
    }
    return (void *)p;
}

static UNIT_CODE(gsave) void *UnData(uint32_t t, uint32_t elem)
{
    saveddatasym sym;
    void *p;

    sym.module = t >> 22;
    sym.index = t >> 12 & 1023u;
    sym.offset = (t & 4095u) * elem;
    if (Saveable_RestoreDataSym(&sym, &p))
    {
        bBad = 1;
        return NULL;
    }
    return p;
}

static UNIT_CODE(gsave) void *UnMember(uint32_t t, uint32_t unit)
{
    uint32_t kind = t >> 29, index = t >> 13 & 0xFFFFu, off = (t & 8191u) * unit;
    uint8_t *rec = NULL;
    uint32_t size = 0;

    if (!t)
        return NULL;
    switch (kind)
    {
    case kMemSector: if ((int)index < numsectors) rec = (uint8_t *)&sector[index], size = sizeof(sectortype); break;
    case kMemWall: if ((int)index < numwalls) rec = (uint8_t *)&wall[index], size = sizeof(walltype); break;
    case kMemSprite: if ((int32_t)index < build_spritepool) rec = (uint8_t *)&sprite[index], size = sizeof(spritetype); break;
    case kMemSO: if (index < MAX_SECTOR_OBJECTS) rec = (uint8_t *)&SectorObject[index], size = sizeof(SECTOR_OBJECT); break;
    case kMemUser: if (index < MAXSPRITES) rec = (uint8_t *)User[index], size = sizeof(USER); break;
    case kMemSectUser: if ((int)index < numsectors) rec = (uint8_t *)SectUser[index], size = sizeof(SECT_USER); break;
    }
    if (!rec || off + unit > size)
    {
        bBad = 1;
        return NULL;
    }
    return rec + off;
}

static UNIT_CODE(gsave) PANEL_SPRITEp UnPanel(PLAYERp pp, uint32_t t)
{
    PANEL_SPRITEp cur, next;
    uint32_t n = 0;

    if (!t)
        return NULL;
    if (t == 0xFFFFFFFFu)
        return (PANEL_SPRITEp)&pp->PanelSpriteList;
    TRAVERSE(&pp->PanelSpriteList, cur, next)
        if (++n == t)
            return cur;
    bBad = 1;
    return NULL;
}

/* ---- record slots ---- */

/* Whether sprite i has a record: a USER, or a light's record (light.h),
 * saved as the USER the original held for it. */
static int SlotRecord(int i)
{
    return User[i] != NULL || LightRec((short)i) != NULL;
}

/* Free the slots of sprites without a record; give each sprite with a
 * record and no slot the lowest free one. Resident: the map start runs it
 * too. */
static void SlotsReconcile(void)
{
    int i, low = 0;

    memset(slotUsed, 0, sizeof(slotUsed));
    for (i = 0; i < build_spritepool; i++)
        if (spriteSlot[i] >= 0)
        {
            if (!SlotRecord(i))
                spriteSlot[i] = -1;
            else
                slotUsed[spriteSlot[i] >> 3] |= (uint8_t)(1u << (spriteSlot[i] & 7));
        }
    for (i = 0; i < build_spritepool; i++)
    {
        if (!SlotRecord(i) || spriteSlot[i] >= 0)
            continue;
        while (low < SW_SAVE_SLOTS && SlotIsUsed(low))
            low++;
        if (low == SW_SAVE_SLOTS)
            sys_error("sw save: more than %d sprite records", SW_SAVE_SLOTS);
        slotUsed[low >> 3] |= (uint8_t)(1u << (low & 7));
        spriteSlot[i] = (int16_t)low;
    }
}

/* The sprite of each slot, from the sprites' slots. */
static UNIT_CODE(gsave) void SlotOwners(int16_t *owner)
{
    int i;

    for (i = 0; i < SW_SAVE_SLOTS; i++)
        owner[i] = -1;
    for (i = 0; i < build_spritepool; i++)
        if (spriteSlot[i] >= 0)
            owner[spriteSlot[i]] = (int16_t)i;
}

void SwSaveMapStart(void)
{
    int i;

    for (i = 0; i < MAXSPRITES; i++)
        spriteSlot[i] = -1;
    for (soCount = MAX_SECTOR_OBJECTS; soCount > 0 && SectorObject[soCount - 1].xmid == MAXLONG; soCount--)
        ;
    SlotsReconcile();
}

/* ---- records: pointer members by table ---- */

/* Sprite i's record as a USER: its own, or a light's (in `tmp`). */
static UNIT_CODE(gsave) USERp RecordView(int i, USER *tmp)
{
    if (User[i])
        return User[i];
    sw_light_user((short)i, tmp);
    return tmp;
}

/* The WallShade member's token: 0 none, 1 the record's own array, 2 a
 * light's (no USER), 3 a light's array under a USER (light.h LightUser). */
enum { kShadeNone, kShadeOwn, kShadeLight, kShadeLightUser };

static UNIT_CODE(gsave) uint32_t ShadeKind(int i, USERp u)
{
    if (!u->WallShade)
        return kShadeNone;
    if (!LightRec((short)i))
        return kShadeOwn;
    return User[i] ? kShadeLightUser : kShadeLight;
}

/* The kinds of pointer member. FLAG and SHADE leave their token (0/1, the
 * shade kind) for the variable part; ZERO (list links) is written 0 and
 * left as it is on reading; PANEL waits for the player's list. */
enum { K_ZERO, K_FLAG, K_SHADE, K_SPRITE, K_SECTOR, K_WALL, K_SO, K_PLAYER, K_CODE, K_PANEL, K_MEMBER,
       K_STATE, K_STATEP, K_AAS, K_PERS, K_ATTR, K_PSTATE };
static const uint16_t kElem[] UNIT_RODATA(gsave) = {
    sizeof(STATE), sizeof(STATEp), sizeof(ACTOR_ACTION_SET), sizeof(PERSONALITY), sizeof(ATTRIBUTE),
    sizeof(PANEL_STATE) };
/* A run of `n` pointer members of one kind from byte `off` on. */
typedef struct { uint16_t off; uint8_t kind, n; } PtrRun;
#define RUN(type, member, kind, n) { offsetof(type, member), kind, n }

static const PtrRun kUserPtrs[] UNIT_RODATA(gsave) = {
    RUN(USER, rotator, K_FLAG, 1), RUN(USER, WallShade, K_SHADE, 1), RUN(USER, WallP, K_WALL, 1),
    RUN(USER, State, K_STATE, 1), RUN(USER, Rot, K_STATEP, 1), RUN(USER, StateStart, K_STATE, 2),
    RUN(USER, StateFallOverride, K_STATEP, 1), RUN(USER, ActorActionFunc, K_CODE, 1),
    RUN(USER, ActorActionSet, K_AAS, 1), RUN(USER, Personality, K_PERS, 1), RUN(USER, Attrib, K_ATTR, 1),
    RUN(USER, sop_parent, K_SO, 1), RUN(USER, hi_sectp, K_SECTOR, 2), RUN(USER, hi_sp, K_SPRITE, 2),
    RUN(USER, SpriteP, K_SPRITE, 1), RUN(USER, PlayerP, K_PLAYER, 1), RUN(USER, tgt_sp, K_SPRITE, 1) };
static const PtrRun kPlayerPtrs[] UNIT_RODATA(gsave) = {
    RUN(PLAYER, remote_sprite, K_SPRITE, 1), RUN(PLAYER, remote.sop_control, K_SO, 1),
    RUN(PLAYER, sop_remote, K_SO, 2), RUN(PLAYER, hi_sectp, K_SECTOR, 2), RUN(PLAYER, hi_sp, K_SPRITE, 3),
    RUN(PLAYER, SpriteP, K_SPRITE, 2), RUN(PLAYER, DoPlayerAction, K_CODE, 1), RUN(PLAYER, sop_control, K_SO, 2),
    RUN(PLAYER, PanelSpriteList, K_ZERO, 2), RUN(PLAYER, CurWpn, K_PANEL, 1 + MAX_WEAPONS + 1),
    RUN(PLAYER, InventorySprite, K_PANEL, MAX_INVENTORY + 3 + 3 + 3) };
static const PtrRun kPanelPtrs[] UNIT_RODATA(gsave) = {
    RUN(PANEL_SPRITE, Next, K_ZERO, 2), RUN(PANEL_SPRITE, sibling, K_PANEL, 1),
    RUN(PANEL_SPRITE, State, K_PSTATE, 5), RUN(PANEL_SPRITE, PlayerP, K_PLAYER, 1),
#define OVER(k) RUN(PANEL_SPRITE, over[k].State, K_PSTATE, 1)
    OVER(0), OVER(1), OVER(2), OVER(3), OVER(4), OVER(5), OVER(6), OVER(7),
#undef OVER
    RUN(PANEL_SPRITE, PanelSpriteFunc, K_CODE, 1) };
/* A sector object's pointer members are its first bytes (sectp, the three
 * animators, controller, sp_child): those through the table, the rest as is. */
#define SO_HEAD offsetof(SECTOR_OBJECT, xmid)
static const PtrRun kSOPtrs[] UNIT_RODATA(gsave) = {
    RUN(SECTOR_OBJECT, sectp, K_SECTOR, 40), RUN(SECTOR_OBJECT, PreMoveAnimator, K_CODE, 3),
    RUN(SECTOR_OBJECT, controller, K_SPRITE, 2) };
static const PtrRun kAnimPtrs[] UNIT_RODATA(gsave) = {
    RUN(ANIM, ptr, K_MEMBER, 1), RUN(ANIM, callback, K_CODE, 1), RUN(ANIM, callbackdata, K_SO, 1) };
static const PtrRun kTrackPtrs[] UNIT_RODATA(gsave) = { RUN(TRACK, TrackPoint, K_FLAG, 1) };
static const PtrRun kRotatorPtrs[] UNIT_RODATA(gsave) = { RUN(ROTATOR, origx, K_FLAG, 2) };
#undef RUN
/* The runs must be where the records hold them, pointers 4 bytes apart. */
typedef char RunsCover[offsetof(USER, StateEnd) == offsetof(USER, StateStart) + 4 &&
    offsetof(USER, lo_sectp) == offsetof(USER, hi_sectp) + 4 && offsetof(USER, lo_sp) == offsetof(USER, hi_sp) + 4 &&
    offsetof(PLAYER, sop) == offsetof(PLAYER, sop_remote) + 4 &&
    offsetof(PLAYER, last_camera_sp) == offsetof(PLAYER, hi_sp) + 8 &&
    offsetof(PLAYER, UnderSpriteP) == offsetof(PLAYER, SpriteP) + 4 &&
    offsetof(PLAYER, sop_riding) == offsetof(PLAYER, sop_control) + 4 &&
    offsetof(PLAYER, Chops) == offsetof(PLAYER, CurWpn) + 4 * (1 + MAX_WEAPONS) &&
    offsetof(PLAYER, MiniBarAmmoDigit) + sizeof(((PLAYER *)0)->MiniBarAmmoDigit) ==
        offsetof(PLAYER, InventorySprite) + 4 * (MAX_INVENTORY + 3 + 3 + 3) &&
    offsetof(PANEL_SPRITE, RestState) == offsetof(PANEL_SPRITE, State) + 16 &&
    offsetof(SECTOR_OBJECT, Animator) == offsetof(SECTOR_OBJECT, PreMoveAnimator) + 8 &&
    offsetof(SECTOR_OBJECT, sp_child) + 4 == SO_HEAD ? 1 : -1];
#define RUNS(t) t, (int)(sizeof(t) / sizeof(t[0]))

static UNIT_CODE(gsave) uint32_t TokOf(int kind, void *p, PLAYERp pp, uint32_t shade)
{
    switch (kind)
    {
    case K_ZERO: return 0;
    case K_FLAG: return p != NULL;
    case K_SHADE: return shade;
    case K_SPRITE: return TokSprite(p);
    case K_SECTOR: return TokSector(p);
    case K_WALL: return TokWall(p);
    case K_SO: return TokSO(p);
    case K_PLAYER: return TokPlayer(p);
    case K_CODE: return TokCode(p);
    case K_PANEL: return TokPanel(pp, p);
    case K_MEMBER: return TokMember(p, sizeof(int));
    }
    return TokData(p, kElem[kind - K_STATE]);
}

static UNIT_CODE(gsave) void *PtrOf(int kind, uint32_t t, PLAYERp pp)
{
    switch (kind)
    {
    case K_SPRITE: return UnIndex(t, sprite, sizeof(spritetype), (uint32_t)build_spritepool);
    case K_SECTOR: return UnIndex(t, sector, sizeof(sectortype), (uint32_t)numsectors);
    case K_WALL: return UnIndex(t, wall, sizeof(walltype), (uint32_t)numwalls);
    case K_SO: return UnIndex(t, SectorObject, sizeof(SECTOR_OBJECT), MAX_SECTOR_OBJECTS);
    case K_PLAYER: return UnIndex(t, Player, sizeof(PLAYER), SW_PLAYER_SLOTS);
    case K_CODE: return t ? UnCode(t) : NULL;
    case K_PANEL: return UnPanel(pp, t);
    case K_MEMBER: return UnMember(t, sizeof(int));
    }
    return t ? UnData(t, kElem[kind - K_STATE]) : NULL;
}

/* Write `bytes` of record `src` with its pointer members as tokens. */
static UNIT_CODE(gsave) void RecOut(const void *src, uint32_t bytes, const PtrRun *r, int n, PLAYERp pp, uint32_t shade)
{
    uint8_t copy[sizeof(PLAYER)];
    int k, j;

    if (nMode == kCount)
    {
        nPos += bytes;
        return;
    }
    memcpy(copy, src, bytes);
    for (k = 0; k < n; k++)
        for (j = 0; j < r[k].n; j++)
        {
            void *p;
            uint32_t t;

            memcpy(&p, copy + r[k].off + 4 * j, 4);
            t = TokOf(r[k].kind, p, pp, shade);
            memcpy(copy + r[k].off + 4 * j, &t, 4);
        }
    Io(copy, bytes);
}

/* Decode a record read in place: its weapon-picture members (PANEL) only
 * when `panels` is 1, all but them when 0, all when 2. */
static UNIT_CODE(gsave) void RecIn(void *rec, const PtrRun *r, int n, PLAYERp pp, int panels)
{
    uint8_t *b = rec;
    int k, j;

    for (k = 0; k < n; k++)
    {
        int kind = r[k].kind;

        if (kind <= K_SHADE || (panels == 0 && kind == K_PANEL) || (panels == 1 && kind != K_PANEL))
            continue;
        for (j = 0; j < r[k].n; j++)
        {
            uint32_t t;
            void *p;

            memcpy(&t, b + r[k].off + 4 * j, 4);
            p = PtrOf(kind, t, pp);
            memcpy(b + r[k].off + 4 * j, &p, 4);
        }
    }
}

/* ---- the stream ---- */

/* The generator's draws since the map start (the state hash's count,
 * swhash.c): saved as a difference, so the base's absolute count (which
 * follows whatever ran before) stays out of the stream. */
static UNIT_CODE(gsave) void Draws(void)
{
    int d = krandcount - (int)sw_draws_base;

    Io(&d, sizeof(d));
    if (nMode == kRead)
        krandcount = (int)sw_draws_base + d;
}

/* The globals the simulation reads (section 4, the timing state of 2). */
#define G(v) { &(v), sizeof(v) }
static const struct __attribute__((packed)) { void *p; uint16_t n; } kGlobals[] UNIT_RODATA(gsave) = {
    G(Level), G(Skill), G(randomseed), G(sw_ticks),
    G(totalclock), G(ototalclock), G(totalsynctics), G(PlayClock),
    G(MoveSkip2), G(MoveSkip4), G(MoveSkip8), G(MoveThingsCount), G(movefifoplc),
    G(wait_active_check_offset), G(left_foot), G(ChopTics), G(PlayerGravity), G(FinishedLevel),
    G(TotalKillable), G(LevelSecrets), G(Bunny_Count), G(GodMode),
    G(serpwasseen), G(sumowasseen), G(zillawasseen), G(BossSpriteNum),
    G(NormalVisibility), G(visibility),
    G(x_min_bound), G(y_min_bound), G(x_max_bound), G(y_max_bound),
    G(AnimCnt), G(mirrorcnt), G(mirrorinview), G(mirror),
    G(StarQueueHead), G(StarQueue), G(HoleQueueHead), G(HoleQueue),
    G(WallBloodQueueHead), G(WallBloodQueue), G(FloorBloodQueueHead), G(FloorBloodQueue),
    G(GenericQueueHead), G(GenericQueue), G(LoWangsQueueHead), G(LoWangsQueue),
    G(gNet), G(SpringBoard) };
#undef G

static UNIT_CODE(gsave) void Globals(void)
{
    uint32_t k;

    for (k = 0; k < sizeof(kGlobals) / sizeof(kGlobals[0]); k++)
        Io(kGlobals[k].p, kGlobals[k].n);
    Draws();
}

/* The world tables and their sprite lists, the 2D map's bits. */
static UNIT_CODE(gsave) void World(void)
{
    Io(sector, sizeof(sectortype) * (uint32_t)numsectors);
    Io(wall, sizeof(walltype) * (uint32_t)numwalls);
    Mark(kTableSprite);
    Io(sprite, sizeof(spritetype) * (uint32_t)build_spritepool);
    Io(&Numsprites, sizeof(Numsprites));
    Io(headspritesect, sizeof(headspritesect[0]) * (uint32_t)(numsectors + 1));
    Io(headspritestat, sizeof(headspritestat[0]) * (MAXSTATUS + 1));
    Io(prevspritesect, sizeof(prevspritesect[0]) * (uint32_t)build_spritepool);
    Io(nextspritesect, sizeof(nextspritesect[0]) * (uint32_t)build_spritepool);
    Io(prevspritestat, sizeof(prevspritestat[0]) * (uint32_t)build_spritepool);
    Io(nextspritestat, sizeof(nextspritestat[0]) * (uint32_t)build_spritepool);
    Io(show2dsector, bitmap_size(numsectors));
    Io(show2dwall, bitmap_size(numwalls));
    Io(show2dsprite, bitmap_size(build_spritepool));
}

/* The game settings: the saved ones but the sound options, as the
 * reference's load. */
static UNIT_CODE(gsave) void Settings(void)
{
    GAME_SET keep;

    if (nMode != kRead)
    {
        Io(&gs, sizeof(gs));
        return;
    }
    keep = gs;
    Io(&gs, sizeof(gs));
    gs.MusicVolume = keep.MusicVolume;
    gs.SoundVolume = keep.SoundVolume;
    gs.FxOn = keep.FxOn;
    gs.MusicOn = keep.MusicOn;
    gs.Ambient = keep.Ambient;
    gs.FlipStereo = keep.FlipStereo;
    memcpy(gs.OggTrackName, keep.OggTrackName, sizeof(gs.OggTrackName));
}

static UNIT_CODE(gsave) void Header(uint32_t *h)
{
    h[0] = SW_SAVE_MAGIC;
    h[1] = Saveable_Fingerprint();
    h[2] = (uint32_t)numsectors;
    h[3] = (uint32_t)numwalls;
    h[4] = (uint32_t)build_spritepool;
    h[5] = SW_SAVE_SLOTS;
    h[6] = (uint32_t)numplayers;
    h[7] = (uint32_t)soCount;
}

/* The fixed parts, in count and write modes. */
static UNIT_CODE(gsave) void FixedOut(void)
{
    uint32_t h[8];
    int i, k;

    Header(h);
    Io(h, sizeof(h));
    Globals();
    Settings();
    Io(SineWaveFloor, sizeof(SineWaveFloor[0]) * MAX_SINE_WAVE);
    Io(SineWall, sizeof(SineWall[0]) * MAX_SINE_WALL);
    for (i = 0; i < MAXANIM; i++)
    {
        if (nMode == kCount || i >= AnimCnt)
        {
            ANIM zero;

            memset(&zero, 0, sizeof(zero));
            Io(&zero, sizeof(zero));
        }
        else
            RecOut(&Anim[i], sizeof(ANIM), RUNS(kAnimPtrs), NULL, 0);
    }
    for (i = 0; i < MAX_TRACKS; i++)
        RecOut(&Track[i], sizeof(TRACK), RUNS(kTrackPtrs), NULL, 0);
    World();
    for (i = 0; i < numsectors; i++)
    {
        uint8_t present = SectUser[i] != NULL;

        Io(&present, 1);
    }
    for (i = 0; i < numsectors; i++)
    {
        SECT_USER zero;

        memset(&zero, 0, sizeof(zero));
        Io(nMode == kWrite && SectUser[i] ? (void *)SectUser[i] : (void *)&zero, sizeof(SECT_USER));
    }
    for (i = 0; i < numplayers; i++)
        RecOut(&Player[i], sizeof(PLAYER), RUNS(kPlayerPtrs), &Player[i], 0);
    for (i = 0; i < soCount; i++)
    {
        RecOut(&SectorObject[i], SO_HEAD, RUNS(kSOPtrs), NULL, 0);
        Io((uint8_t *)&SectorObject[i] + SO_HEAD, sizeof(SECTOR_OBJECT) - SO_HEAD);
    }
    Io(spriteSlot, sizeof(spriteSlot[0]) * (uint32_t)build_spritepool);
    Mark(kTableSlot);
    for (k = 0; k < SW_SAVE_SLOTS; k++)
    {
        if (nMode == kCount || slotOwner[k] < 0)
        {
            USER zero;

            memset(&zero, 0, sizeof(zero));
            Io(&zero, sizeof(zero));
        }
        else
        {
            USER tmp;
            USERp u = RecordView(slotOwner[k], &tmp);

            RecOut(u, sizeof(USER), RUNS(kUserPtrs), NULL, ShadeKind(slotOwner[k], u));
        }
    }
}

/* One interpolation list: its count (`count_bytes` wide) and start, the
 * positions before the last tick, the targets as member tokens. */
static UNIT_CODE(gsave) void InterpList(void *count, uint32_t count_bytes, void *start, void *old, void **cur,
    uint32_t unit, int max)
{
    int i, n;

    Io(count, count_bytes);
    Io(start, count_bytes);
    n = count_bytes == 4 ? *(int *)count : *(short *)count;
    if (n < 0 || n > max)
    {
        bBad = 1;
        n = 0;
        memset(count, 0, count_bytes);
    }
    Io(old, unit * (uint32_t)n);
    for (i = 0; i < n; i++)
    {
        uint32_t t = nMode == kWrite ? TokMember(cur[i], unit) : 0;

        Io(&t, 4);
        if (nMode == kRead)
            cur[i] = UnMember(t, unit);
    }
}

static UNIT_CODE(gsave) void Interpolations(void)
{
    InterpList(&numinterpolations, sizeof(numinterpolations), &startofdynamicinterpolations, oldipos,
        (void **)curipos, sizeof(int), MAXINTERPOLATIONS);
    InterpList(&short_numinterpolations, sizeof(short_numinterpolations), &short_startofdynamicinterpolations,
        short_oldipos, (void **)short_curipos, sizeof(short), SHORT_MAXINTERPOLATIONS);
}

static UNIT_CODE(gsave) void VariableOut(void)
{
    PANEL_SPRITEp cur, next;
    int i, k;

    for (i = 0; i < numplayers; i++)
    {
        uint32_t n = 0;

        TRAVERSE(&Player[i].PanelSpriteList, cur, next)
            n++;
        Io(&n, 4);
        TRAVERSE(&Player[i].PanelSpriteList, cur, next)
            RecOut(cur, sizeof(PANEL_SPRITE), RUNS(kPanelPtrs), &Player[i], 0);
    }
    for (k = 0; k < SW_SAVE_SLOTS; k++)
    {
        USER tmp;
        USERp u;

        if (slotOwner[k] < 0)
            continue;
        u = RecordView(slotOwner[k], &tmp);
        if (u->WallShade)
            Io(u->WallShade, sizeof(*u->WallShade) * (uint32_t)u->WallCount);
        if (u->rotator)
        {
            RecOut(u->rotator, sizeof(ROTATOR), RUNS(kRotatorPtrs), NULL, 0);
            if (u->rotator->origx)
                Io(u->rotator->origx, sizeof(int) * (uint32_t)u->rotator->num_walls);
            if (u->rotator->origy)
                Io(u->rotator->origy, sizeof(int) * (uint32_t)u->rotator->num_walls);
        }
    }
    for (i = 0; i < MAX_TRACKS; i++)
        if (Track[i].TrackPoint)
            Io(Track[i].TrackPoint, sizeof(TRACK_POINT) * (uint32_t)(Track[i].NumPoints > 0 ? Track[i].NumPoints : 1));
    Interpolations();
}

static UNIT_CODE(gsave) uint32_t SaveAll(void)
{
    nMode = kCount;
    nPos = 0;
    FixedOut();
    nMode = kWrite;
    nPos = 0;
    FixedOut();
    VariableOut();
    return nPos;
}

/* ---- load ---- */

static void FreeUser(int i, USERp u)
{
    LIGHT_RECp lr = LightRec((short)i);

    if (u->rotator)
    {
        FreeMem(u->rotator->origx);
        FreeMem(u->rotator->origy);
        FreeMem(u->rotator);
    }
    if (!lr || u->WallShade != lr->WallShade) // a light's shades are its record's
        FreeMem(u->WallShade);
    FreeMem(u);
}

void SwRecordsFree(int tracks)
{
    PANEL_SPRITEp cur, next;
    int i;

    for (i = 0; i < MAXSPRITES; i++)
        if (User[i])
        {
            FreeUser(i, User[i]);
            User[i] = NULL;
        }
    for (i = 0; i < MAXSPRITES; i++)
        KillLight((short)i);
    for (i = 0; i < MAXSECTORS; i++)
        if (SectUser[i])
        {
            FreeMem(SectUser[i]);
            SectUser[i] = NULL;
        }
    for (i = 0; i < SW_PLAYER_SLOTS; i++)
    {
        TRAVERSE(&Player[i].PanelSpriteList, cur, next)
            FreeMem(cur);
        INITLIST(&Player[i].PanelSpriteList);
    }
    if (tracks)
    {
        for (i = 0; i < MAX_TRACKS; i++)
            FreeMem(Track[i].TrackPoint);
        memset(Track, 0, sizeof(Track));
    }
}

/* A pointer member whose token says a block follows in the variable part:
 * the block (`bytes` read, `extra` zero bytes after) allocated and read;
 * otherwise NULL. Whether there was one. */
static UNIT_CODE(gsave) int AllocRead(void **slot, uint32_t bytes, uint32_t extra)
{
    if (!Tok(slot))
    {
        *slot = NULL;
        return 0;
    }
    *slot = CallocMem((int)(bytes + extra), 1);
    Io(*slot, bytes);
    return 1;
}

static UNIT_CODE(gsave) int LoadAll(void)
{
    uint32_t h[8], want[8];
    PANEL_SPRITEp cur, next;
    uint8_t present[MAXSECTORS];
    int i, k;

    Io(h, sizeof(h));
    Header(want);
    if (memcmp(h, want, sizeof(h)))
        return -1;
    SwRecordsFree(1); // the base's records go; the stream's take their place
    Globals();
    Settings();
    Io(SineWaveFloor, sizeof(SineWaveFloor[0]) * MAX_SINE_WAVE);
    Io(SineWall, sizeof(SineWall[0]) * MAX_SINE_WALL);
    Io(Anim, sizeof(ANIM) * MAXANIM); /* decoded once the records exist */
    Io(Track, sizeof(TRACK) * MAX_TRACKS);
    World();
    Io(present, (uint32_t)numsectors);
    for (i = 0; i < numsectors; i++)
    {
        SECT_USER rec;

        Io(&rec, sizeof(rec));
        if (present[i])
        {
            SectUser[i] = (SECT_USERp)AllocMem(sizeof(SECT_USER));
            *SectUser[i] = rec;
        }
    }
    for (i = 0; i < numplayers; i++)
    {
        /* its weapon-picture members keep their tokens until the list is read */
        Io(&Player[i], sizeof(PLAYER));
        RecIn(&Player[i], RUNS(kPlayerPtrs), &Player[i], 0);
        INITLIST(&Player[i].PanelSpriteList);
    }
    for (i = 0; i < soCount; i++)
    {
        Io(&SectorObject[i], sizeof(SECTOR_OBJECT));
        RecIn(&SectorObject[i], RUNS(kSOPtrs), NULL, 0);
    }
    Io(spriteSlot, sizeof(spriteSlot[0]) * (uint32_t)build_spritepool);
    for (k = 0; k < SW_SAVE_SLOTS; k++)
        slotOwner[k] = -1;
    memset(slotUsed, 0, sizeof(slotUsed));
    for (i = 0; i < build_spritepool; i++)
    {
        k = spriteSlot[i];
        if (k < -1 || k >= SW_SAVE_SLOTS || (k >= 0 && slotOwner[k] >= 0))
            return -1;
        if (k >= 0)
        {
            slotOwner[k] = (int16_t)i;
            slotUsed[k >> 3] |= (uint8_t)(1u << (k & 7));
        }
    }
    /* sprite records first (the animations and interpolations may name
     * their members), then their tokens */
    for (k = 0; k < SW_SAVE_SLOTS; k++)
    {
        if (slotOwner[k] < 0)
        {
            nPos += sizeof(USER);
            continue;
        }
        User[slotOwner[k]] = (USERp)AllocMem(sizeof(USER));
        /* rotator and WallShade keep their tokens until the variable part */
        Io(User[slotOwner[k]], sizeof(USER));
        RecIn(User[slotOwner[k]], RUNS(kUserPtrs), NULL, 0);
    }
    if (nPos > nSize)
        return -1;
    for (i = 0; i < AnimCnt && i < MAXANIM; i++)
        RecIn(&Anim[i], RUNS(kAnimPtrs), NULL, 0);
    /* the variable parts */
    for (i = 0; i < numplayers; i++)
    {
        uint32_t n;

        Io(&n, 4);
        if (n > 1024u)
            return -1;
        while (n--)
        {
            PANEL_SPRITEp psp = (PANEL_SPRITEp)AllocMem(sizeof(PANEL_SPRITE));

            Io(psp, sizeof(*psp));
            INSERT_TAIL(&Player[i].PanelSpriteList, psp);
        }
    }
    for (i = 0; i < numplayers; i++)
    {
        PLAYERp pp = &Player[i];

        RecIn(pp, RUNS(kPlayerPtrs), pp, 1);
        TRAVERSE(&pp->PanelSpriteList, cur, next)
            RecIn(cur, RUNS(kPanelPtrs), pp, 2);
    }
    for (k = 0; k < SW_SAVE_SLOTS; k++)
    {
        USERp u;
        uint32_t shade;
        int s = slotOwner[k];

        if (s < 0)
            continue;
        u = User[s];
        shade = Tok(&u->WallShade);
        if (shade != kShadeNone && (u->WallCount <= 0 || u->WallCount > MAXWALLS))
            return -1;
        if (shade == kShadeOwn)
            AllocRead((void **)&u->WallShade, sizeof(*u->WallShade) * (uint32_t)u->WallCount, 0);
        else if (shade == kShadeLight || shade == kShadeLightUser)
        {
            /* a light's record from the USER it was saved as and its
             * shades, read in place (light.h) */
            if (nPos + (uint32_t)u->WallCount > nSize)
                return -1;
            sw_light_load((short)s, u, (const CHAR *)(pIn + nPos));
            nPos += (uint32_t)u->WallCount;
            u->WallShade = LightRec((short)s)->WallShade;
        }
        else if (shade == kShadeNone)
            u->WallShade = NULL;
        else
            return -1;
        if (AllocRead((void **)&u->rotator, sizeof(ROTATOR), 0))
        {
            ROTATORp r = u->rotator;

            if (r->num_walls < 0 || r->num_walls > MAXWALLS)
                return -1;
            AllocRead((void **)&r->origx, sizeof(int) * (uint32_t)r->num_walls, 0);
            AllocRead((void **)&r->origy, sizeof(int) * (uint32_t)r->num_walls, 0);
        }
        if (shade == kShadeLight)
        {
            /* a light without a USER keeps none */
            if (u->rotator)
                return -1;
            FreeMem(u);
            User[s] = NULL;
        }
    }
    for (i = 0; i < MAX_TRACKS; i++)
    {
        if (Track[i].NumPoints < 0 || Track[i].NumPoints > 32767)
            return -1;
        /* one point more than saved, zero, as the map start's (TrackSetup) */
        AllocRead((void **)&Track[i].TrackPoint,
            sizeof(TRACK_POINT) * (uint32_t)(Track[i].NumPoints > 0 ? Track[i].NumPoints : 1), sizeof(TRACK_POINT));
    }
    Interpolations();
    /* the world tables were read back (b64/build.h) */
    build_walls_moved();
    build_sprites_restored();
    if (bBad || nPos != nSize)
        return -1;
    return 0;
}

UNIT_CODE(gsave) uint32_t b64_unit_gsave(uint32_t op)
{
    int16_t owner[SW_SAVE_SLOTS];

    slotOwner = owner;
    if (op == SW_GSAVE_SINK)
    {
        SlotsReconcile();
        SlotOwners(owner);
        return SaveAll();
    }
    return (uint32_t)LoadAll();
}

/* ---- b64/game.h ---- */

uint32_t game_save_sink(void (*sink)(const uint8_t *bytes, uint32_t count, void *ctx), void *ctx)
{
    sw_view_end(); // the tables the drawn view interpolated, back to the simulation's
    pSink = sink;
    pSinkCtx = ctx;
    return eng_code_run("gsave", SW_GSAVE_SINK);
}

typedef struct { uint8_t *buffer; uint32_t capacity, at; } save_buffer_t;

static void BufferSink(const uint8_t *bytes, uint32_t count, void *ctx)
{
    save_buffer_t *b = ctx;

    if (b->at < b->capacity)
        memcpy(b->buffer + b->at, bytes, count < b->capacity - b->at ? count : b->capacity - b->at);
    b->at += count;
}

uint32_t game_save(uint8_t *buffer, uint32_t capacity)
{
    save_buffer_t b;

    /* the reference saves matches too; the cart offers saves in single
     * player only (sw-save.md 5.5) */
    if (numplayers > 1)
        return 0xFFFFFFFFu;
    b.buffer = buffer;
    b.capacity = capacity;
    b.at = 0;
    return game_save_sink(BufferSink, &b);
}

int game_load(const uint8_t *buffer, uint32_t bytes)
{
    int r;

    sw_view_end();
    nMode = kRead;
    pIn = buffer;
    nPos = 0;
    nSize = bytes;
    bBad = 0;
    r = (int)eng_code_run("gsave", SW_GSAVE_LOAD);
    if (r == 0)
        SwSoundLoaded(); // the level's track kept, ambient sounds again (sounds.c)
    return r;
}

/* The two tables whose free records a save need not keep (5.3), at the
 * offsets the last save's count pass found (they follow from the map's
 * counts alone); none before a save. Resident, no unit: the engine asks
 * from its own save unit. */
int32_t game_save_tables(game_save_table_t *out, int32_t max)
{
    int32_t n;

    if (!layout[kTableSlot])
        return 0;
    for (n = 0; n < kTables && n < max; n++)
    {
        game_save_table_t *t = &out[n];

        memset(t, 0, sizeof(*t));
        t->offset = layout[n];
        if (n == kTableSprite)
        {
            t->record_bytes = sizeof(spritetype);
            t->count = (uint32_t)build_spritepool;
            t->nkeep = 3;
            t->keep[0].off = offsetof(spritetype, sectnum);
            t->keep[0].len = sizeof(sprite[0].sectnum);
            t->keep[1].off = offsetof(spritetype, statnum);
            t->keep[1].len = sizeof(sprite[0].statnum);
            t->keep[2].off = offsetof(spritetype, filler);
            t->keep[2].len = sizeof(sprite[0].filler);
        }
        else
        {
            t->record_bytes = sizeof(USER);
            t->count = SW_SAVE_SLOTS;
        }
    }
    return n;
}

int32_t game_save_free(int32_t table, int32_t record)
{
    if (table == kTableSprite)
        return record >= 0 && record < build_spritepool && sprite[record].statnum == MAXSTATUS;
    if (table == kTableSlot)
        return record >= 0 && record < SW_SAVE_SLOTS && !SlotIsUsed(record);
    return 0;
}
