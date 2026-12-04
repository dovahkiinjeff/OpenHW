#include "CataclysmShips.h"
#include "WeaponSandbox.h"
#include "CataclysmLinking.h"
#include "CataclysmCampaign.h"
#include "AIVar.h"
#include "AIShip.h"
#include "Collision.h"
#include "CommandLayer.h"
#include "CommandWrap.h"
#include "Select.h"
#include "ShipSelect.h"
#include "ETG.h"
#include "SoundEvent.h"
#include "FastMath.h"
#include "Gun.h"
#include "LevelLoad.h"
#include "SinglePlayer.h"
#include "UnivUpdate.h"
#include "Universe.h"
#include "../Modern/CataclysmData.h"
#include "../Modern/DiagnosticPolicy.h"
#include <stdio.h>
#include <string.h>

/* 0042a550 chooses a target, 0042a900 fires and propagates a cascade,
   and 00543860 replaces the hull when 004298f0's timer expires. Saved
   mission variables keep infection records independent of the Ship ABI. */
typedef struct BeastSource
{
    udword target; /* Ship ID + 1, so zero also represents no target. */
} BeastSource;

enum { BeastHits, BeastExpires, BeastConvert, BeastOwner, BeastCascadeAt, BeastPoints, BeastSourceId, BeastFields };
static const char beastFields[BeastFields] = {'H', 'E', 'T', 'O', 'C', 'P', 'S'};
static CataBeastWeapon beastWeapon;

static CataBeastTarget infectionTargets[NUM_RACES][TOTAL_NUM_SHIPS];
static sdword infectionOwners[NUM_RACES][TOTAL_NUM_SHIPS];

const char *cataBeastOwnedDirectory(ShipType type)
{
    switch (type)
    {
#define CATA_BEAST_SHIP(id, source, name, retailId, beastRace) \
        case id: return beastRace ? "Cataclysm\\RACE_BEAST" : "Cataclysm\\RACE_DERELICT";
#include "CataclysmBeastShips.def"
#undef CATA_BEAST_SHIP
        default: return NULL;
    }
}

void cataBeastLoadTarget(ShipStaticInfo *info, const char *directory, const char *stem)
{
    CataBeastTarget *target = &infectionTargets[info->shiprace][info->shiptype];
    char path[180];
    snprintf(path, sizeof(path), "%s%s.shp", directory, stem);
    memset(target, 0, sizeof(*target));
    infectionOwners[info->shiprace][info->shiptype] = -1;
    if (hwCataBeastTarget(path, target) && target->attacksRequired > 0)
        infectionOwners[info->shiprace][info->shiptype] = (sdword)StrToShipType(target->convertTo);
    if (info->shiptype == CataGeneticsModule)
        hwCataBeastWeapon(&beastWeapon);
}

void cataBeastPreloadMission(void)
{
    ShipType type;
    if (spGetCurrentMission() != MISSION_CATA_4_TEL_SECTOR) return;
    SetInfoNeededForShipAndRelatedStaticInfo(CataEcclesiamInfected, R1, TRUE);
    /* The infection and KAS callbacks switch Beast hulls to paint 1 after
       the level has registered textures for its preplaced ships. */
    for (type = CATA_BEAST_FIRST; type <= CATA_BEAST_LAST; ++type)
        GetShipStaticInfo(type, R1)->teamColor[1] = TRUE;
}

static sdword beastClock(void)
{
    return (sdword)(universe.totaltimeelapsed * 1000.0f);
}

static AIVar *beastVariable(const Ship *ship, unsigned field, bool32 create)
{
    char label[24];
    AIVar *variable;
    snprintf(label, sizeof(label), "Beast%c%u", beastFields[field], (unsigned)ship->shipID.shipNumber);
    variable = aivarFind(label);
    if (!variable && create) variable = aivarCreate(label);
    return variable;
}

static sdword beastValue(const Ship *ship, unsigned field)
{
    AIVar *variable = beastVariable(ship, field, FALSE);
    return variable ? aivarValueGet(variable) : 0;
}

static real32 beastConversionDuration(const Ship *ship)
{
    return beastWeapon.conversionTime * (ship->shiptype == CataEcclesiam ? 2.0f : 1.0f);
}

const lodinfo *cataBeastInfectionVisual(const Ship *ship, real32 *progress, bool32 *arcs)
{
    sdword deadline, replacement;
    real32 duration, remaining;
    const ShipStaticInfo *infected;

    if (!(ship->specialFlags2 & SPECIAL_2_CataInfectionActive)) return NULL;
    deadline = beastValue(ship, BeastConvert);
    duration = beastConversionDuration(ship);
    replacement = infectionOwners[ship->shiprace][ship->shiptype];
    if (deadline <= 0 || duration <= 0.0f || replacement < 0) return NULL;
    infected = GetShipStaticInfoSafe(replacement, R1);
    if (!infected || !infected->staticheader.LOD) return NULL;

    /* Retail 00575f40 blends throughout the stun timer. The electrical
       discharge is enabled one second after impact by 004298f0. */
    remaining = (real32)(deadline - beastClock()) * 0.001f;
    *progress = min(max(1.0f - remaining / duration, 0.0f), 1.0f);
    *arcs = remaining > 0.0f && duration - remaining >= 1.0f;
    return infected->staticheader.LOD;
}

static void beastSet(Ship *ship, unsigned field, sdword value)
{
    aivarValueSet(beastVariable(ship, field, TRUE), value);
}

void cataBeastForget(Ship *ship)
{
    unsigned field;
    if (!(ship->specialFlags2 & SPECIAL_2_CataInfectionActive)) return;
    for (field = 0; field < BeastFields; ++field)
    {
        AIVar *variable = beastVariable(ship, field, FALSE);
        if (variable) aivarDestroy(variable);
    }
    bitClear(ship->specialFlags2, SPECIAL_2_CataInfectionActive);
}

static Ship *beastById(udword id)
{
    ShipID shipId;
    if (!id) return NULL;
    shipId.shipNumber = (uword)(id - 1);
    return ShipIDtoShip(shipId, FALSE);
}

static udword beastId(const Ship *ship)
{
    return (udword)ship->shipID.shipNumber + 1;
}

/* Host parameters added to the owned eboltCascade effect. */
enum { BeastFxDamage, BeastFxVelocity, BeastFxLength, BeastFxDuration,
       BeastFxTarget, BeastFxGun, BeastFxParameters };

static real32 beastBeamPlacement(Ship *source, const Gun *gun, Ship *target,
                                 vector *muzzle, vector *direction)
{
    real32 depth, length;
    sdword side;

    *muzzle = source->posinfo.position;
    if (gun)
    {
        vector offset;
        matMultiplyMatByVec(&offset, &source->rotinfo.coordsys, &gun->gunstatic->position);
        vecAddTo(*muzzle, offset);
    }
    vecSub(*direction, target->collInfo.collPosition, *muzzle);
    length = fsqrt(vecMagnitudeSquared(*direction));
    if (length <= 0.0001f) return 0.0f;
    vecMultiplyByScalar(*direction, 1.0f / length);
    depth = collCheckRectLine((SpaceObjRotImp *)target, muzzle, direction, length, &side);
    return depth > 0.0f ? depth : length;
}

bool32 cataBeastUpdateBeamEffect(Effect *effect, real32 step)
{
    memsize *parameters = (memsize *)effect->variable;
    real32 *values = (real32 *)effect->variable;
    const sdword gunIndex = (sdword)parameters[BeastFxGun];
    Ship *source = effect->owner;
    Ship *target = beastById((udword)parameters[BeastFxTarget]);
    const Gun *gun = NULL;
    vector direction;
    real32 length;

    if (!source || !target || ((source->flags | target->flags) & (SOF_Dead | SOF_Hyperspace | SOF_Hide)) ||
        effect->timeElapsed + step >= values[SCALESHIFT(BeastFxDuration)])
        return TRUE;
    if (gunIndex >= 0 && source->gunInfo && gunIndex < source->gunInfo->numGuns)
        gun = &source->gunInfo->guns[gunIndex];
    length = beastBeamPlacement(source, gun, target, &effect->posinfo.position, &direction);
    if (length <= 0.0f) return TRUE;
    matCreateCoordSysFromHeading(&effect->rotinfo.coordsys, &direction);
    values[SCALESHIFT(BeastFxLength)] = length;
    return FALSE;
}

static void beastPresentHit(Ship *source, Gun *gun, sdword gunIndex, Ship *target,
                           vector *muzzle, vector *direction, real32 length)
{
    etgeffectstatic *beam = etgEffectStaticFind("Cata_eboltcascade.ebg", FALSE);
    etgeffectstatic *hit = etgEffectStaticFind("Cata_hitbeast.ebg", FALSE);
    vector stopped = {0};
    matrix orientation;
    const real32 lifetime = gun && gun->gunstatic->bulletlifetime > 0.0f ?
        gun->gunstatic->bulletlifetime : beastWeapon.cascadeDelay;

    if (gun) soundEventPlay(source, Gun_WeaponShot, gun);
    matCreateCoordSysFromHeading(&orientation, direction);

    if (beam && etgBulletEffectsEnabled)
        etgEffectCreate(beam, source, muzzle, &stopped, &orientation, 1.0f, 0,
            BeastFxParameters, SCALECAST(Real32ToUdword(10.0f)), SCALECAST(0),
            SCALECAST(Real32ToUdword(length)), SCALECAST(Real32ToUdword(lifetime)),
            SCALECAST(beastId(target)), SCALECAST(gunIndex));
    if (hit && etgHitEffectsEnabled && !etgFrequencyExceeded(hit))
    {
        vector impact;
        vecScalarMultiply(impact, *direction, length);
        vecAddTo(impact, *muzzle);
        etgEffectCreate(hit, NULL, &impact, &stopped, &orientation, 1.0f, 0, 1,
                        SCALECAST(Real32ToUdword(10.0f)));
    }
}

static bool32 beastCanHit(const Ship *ship)
{
    const sdword original = cataShipOriginalID(ship);
    return original != 3 && original != 9 && original != 43 &&
        !(ship->flags & (SOF_Dead | SOF_Hide | SOF_Hyperspace)) &&
        (!(ship->specialFlags2 & SPECIAL_2_CataInfectionActive) || !beastValue(ship, BeastConvert));
}

void cataBeastAutoTarget(Ship *ship, SpaceObjRotImpTarg *target)
{
    BeastSource *state = (BeastSource *)ship->ShipSpecifics;
    if (!state->target && target && target->objtype == OBJ_ShipType &&
        !(ship->specialFlags2 & SPECIAL_2_CataBeastAutoFireDisabled) &&
        ((Ship *)target)->playerowner != ship->playerowner && beastCanHit((Ship *)target))
        state->target = beastId((Ship *)target);
}

static real32 beastDistanceSquared(const Ship *source, const Ship *target)
{
    vector delta;
    vecSub(delta, target->posinfo.position, source->posinfo.position);
    return vecMagnitudeSquared(delta);
}

static bool32 beastSpecialTarget(Ship *ship, void *custom)
{
    const SelectAnyCommand *targets = custom;
    BeastSource *state = (BeastSource *)ship->ShipSpecifics;
    Ship *closest = NULL;
    real32 best = REALlyBig;
    sdword index;
    if (!targets || !targets->numTargets) return TRUE;
    for (index = 0; index < targets->numTargets; ++index)
    {
        Ship *candidate;
        real32 distance;
        if (targets->TargetPtr[index]->objtype != OBJ_ShipType) continue;
        candidate = (Ship *)targets->TargetPtr[index];
        if (candidate == ship || !beastCanHit(candidate)) continue;
        distance = beastDistanceSquared(ship, candidate);
        if (distance < best)
        {
            best = distance;
            closest = candidate;
        }
    }
    if (closest) state->target = beastId(closest);
    return !state->target;
}

static void beastApply(Ship *target, Ship *source, sdword owner, real32 points)
{
    const CataBeastTarget *definition = &infectionTargets[target->shiprace][target->shiptype];
    const sdword replacement = infectionOwners[target->shiprace][target->shiptype];
    const sdword now = beastClock();
    sdword hits;
    const bool32 hadRecord = (target->specialFlags2 & SPECIAL_2_CataInfectionActive) != 0;
    if (definition->attacksRequired <= 0 || replacement < 0 ||
        !GetShipStaticInfoSafe(replacement, R1))
    {
        if (target->shiptype == CataEcclesiam)
            HW_DIAG_FPRINTF(stderr, "[CataBeast] Clee-San conversion unavailable (hit count %d, hull %d).\n",
                definition->attacksRequired, replacement);
        /* 0042af40: infection-resistant targets take 20% current hull,
           or drop to one hit point when that damage would be below 2000. */
        const real32 damage = target->health * 0.2f;
        ApplyDamageToTarget((SpaceObjRotImpTarg *)target,
                            damage < 2000.0f ? max(0.0f, target->health - 1.0f) : damage,
                            GS_Laser, DEATH_Killed_By_Player, owner);
        return;
    }
    hits = hadRecord && beastValue(target, BeastExpires) >= now &&
        beastValue(target, BeastOwner) == owner ? beastValue(target, BeastHits) : 0;
    bitSet(target->specialFlags2, SPECIAL_2_CataInfectionActive);
    beastSet(target, BeastOwner, owner);
    beastSet(target, BeastHits, ++hits);
    beastSet(target, BeastExpires, now + (sdword)(beastWeapon.attackWindow * 1000.0f));
    beastSet(target, BeastSourceId, (sdword)beastId(source));
    beastSet(target, BeastPoints, (sdword)(points * 1000.0f));
    beastSet(target, BeastCascadeAt, points > 0.0f ?
             now + (sdword)(beastWeapon.cascadeDelay * 1000.0f) : 0);
    if (hits >= definition->attacksRequired)
    {
        const real32 duration = beastConversionDuration(target);
        const sdword convertsAt = now + (sdword)(duration * 1000.0f);
        beastSet(target, BeastConvert, convertsAt);
        if (!weaponSandboxActive() && source->shiptype == CataGeneticsModule && target->shiptype == CataEcclesiam)
            cataCampaignCameraBeginCleeSanAttack(source, target, convertsAt);
        bitSet(target->flags, SOF_Disabled | SOF_NotBumpable);
        bitClear(target->flags, SOF_Selectable);
        SelectCommand selection = {0};
        selection.numShips = 1;
        selection.ShipPtr[0] = target;
        RemoveShipsFromDoingStuff(&universe.mainCommandLayer, &selection);
        clRemoveShipFromSelection((SelectCommand *)&selSelected, target);
        HW_DIAG_FPRINTF(stderr, "[CataBeast] %s infected, conversion in %.1f seconds.\n",
            ShipTypeToStr(target->shiptype), duration);
        target->autostabilizeship = FALSE;
        target->rotinfo.rotspeed.x += beastWeapon.spinRate * 0.5f * target->staticinfo->staticheader.oneOverMomentOfInertiaX;
        target->rotinfo.rotspeed.y += beastWeapon.spinRate / 3.0f * target->staticinfo->staticheader.oneOverMomentOfInertiaY;
        target->rotinfo.rotspeed.z += beastWeapon.spinRate * 0.25f * target->staticinfo->staticheader.oneOverMomentOfInertiaZ;
    }
}

static void beastHousekeep(Ship *ship)
{
    BeastSource *state = (BeastSource *)ship->ShipSpecifics;
    Ship *target;
    sdword index;
    real32 distance;
    if (!state->target || !ship->gunInfo || (ship->flags & (SOF_Dead | SOF_Disabled))) return;
    target = beastById(state->target);
    if (!target || !beastCanHit(target))
    {
        state->target = 0;
        return;
    }
    distance = beastDistanceSquared(ship, target);
    for (index = 0; index < ship->gunInfo->numGuns; ++index)
    {
        Gun *gun = &ship->gunInfo->guns[index];
        const GunStatic *definition = gun->gunstatic;
        vector muzzle, direction;
        real32 length;
        if (definition->cataWeaponClass != CATA_INFECTION_WEAPON_CLASS ||
            distance >= definition->bulletrange * definition->bulletrange ||
            universe.totaltimeelapsed - gun->lasttimefired < definition->firetime)
            continue;
        length = beastBeamPlacement(ship, gun, target, &muzzle, &direction);
        if (length <= 0.0f || (ship->collMyBlob &&
            !collCheckLineOfSight(ship, target, &muzzle, &direction)))
            continue;
        beastPresentHit(ship, gun, index, target, &muzzle, &direction, length);
        gun->lasttimefired = universe.totaltimeelapsed;
        beastApply(target, ship, ship->playerowner->playerIndex, beastWeapon.cascadePoints);
        HW_DIAG_FPRINTF(stderr, "[CataBeast] %s fired at %s (%u).\n",
            ShipTypeToStr(ship->shiptype), ShipTypeToStr(target->shiptype), (unsigned)target->shipID.shipNumber);
        state->target = 0;
        return;
    }
    aishipFlyToPointAvoidingObjs(ship, &target->posinfo.position, AISHIP_PointInDirectionFlying, 0.0f);
}

static void beastCascade(Ship *parent)
{
    const sdword owner = beastValue(parent, BeastOwner);
    const real32 points = (real32)beastValue(parent, BeastPoints) / 1000.0f;
    Ship *source = beastById((udword)beastValue(parent, BeastSourceId));
    Ship *closest = NULL;
    real32 cost = 0.0f;
    real32 best = beastWeapon.cascadeDistance * beastWeapon.cascadeDistance;
    Node *node;
    beastSet(parent, BeastCascadeAt, 0);
    if (!source) return;
    for (node = universe.ShipList.head; node; node = node->next)
    {
        Ship *candidate = listGetStructOfNode(node);
        const CataBeastTarget *definition = &infectionTargets[candidate->shiprace][candidate->shiptype];
        const real32 distance = beastDistanceSquared(parent, candidate);
        if (candidate == parent || candidate->playerowner != parent->playerowner ||
            candidate == source || !beastCanHit(candidate) || distance >= best ||
            (candidate->specialFlags2 & SPECIAL_2_CataInfectionActive) ||
            (definition->cascadeCost >= points && !(source->specialFlags2 & SPECIAL_2_CataUnlimitedInfection)))
            continue;
        best = distance;
        cost = definition->cascadeCost;
        closest = candidate;
    }
    if (closest)
    {
        vector muzzle, direction;
        real32 length = beastBeamPlacement(parent, NULL, closest, &muzzle, &direction);
        if (length > 0.0f)
            beastPresentHit(parent, NULL, -1, closest, &muzzle, &direction, length);
        beastApply(closest, source, owner, points - cost);
    }
}

static void beastConvert(Ship *old)
{
    const sdword replacement = infectionOwners[old->shiprace][old->shiptype];
    const sdword owner = beastValue(old, BeastOwner);
    Ship *converted;
    if (owner < 0 || owner >= universe.numPlayers || replacement < 0 ||
        !GetShipStaticInfoSafe(replacement, R1))
    {
        cataBeastForget(old);
        bitClear(old->flags, SOF_Disabled | SOF_NotBumpable);
        old->autostabilizeship = TRUE;
        return;
    }
    converted = univAddShip(replacement, R1, &old->posinfo.position, &universe.players[owner], 0);
    converted->rotinfo.coordsys = old->rotinfo.coordsys;
    converted->rotinfo.rotspeed = old->rotinfo.rotspeed;
    converted->posinfo.velocity = old->posinfo.velocity;
    converted->health = min(old->health, converted->staticinfo->maxhealth);
    converted->fuel = min(old->fuel, converted->staticinfo->maxfuel);
    converted->colorScheme = weaponSandboxActive() ? (ubyte)owner : 1;
    if (!weaponSandboxActive() && old->shiptype == CataEcclesiam)
        cataCampaignCameraShowCleeSanConversion(converted);
    bitSet(converted->specialFlags2, SPECIAL_2_CataRecentlyConverted);
    HW_DIAG_FPRINTF(stderr, "[CataBeast] Converted %s to %s for player %d.\n",
        ShipTypeToStr(old->shiptype), ShipTypeToStr(converted->shiptype), owner);
    gameStatsAddShip(converted, owner);
    unitCapCreateShip(converted, converted->playerowner);
    cataBeastForget(old);
    univReallyRemoveShipForTransformation(old);
    universe.collUpdateAllBlobs = TRUE;
}

void cataBeastUpdate(void)
{
    Node *node;
    const sdword now = beastClock();
    GrowSelection conversions = {0};
    if (!weaponSandboxCataclysm() && (!singlePlayerGame || spGetCurrentMission() != MISSION_CATA_4_TEL_SECTOR)) return;
    for (node = universe.ShipList.head; node; node = node->next)
    {
        Ship *ship = listGetStructOfNode(node);
        sdword cascade, conversion;
        if (!(ship->specialFlags2 & SPECIAL_2_CataInfectionActive) || (ship->flags & SOF_Dead))
            continue;
        cascade = beastValue(ship, BeastCascadeAt);
        conversion = beastValue(ship, BeastConvert);
        if (cascade && now >= cascade) beastCascade(ship);
        if (conversion && now >= conversion)
        {
            if (!conversions.selection) growSelectInit(&conversions);
            growSelectAddShip(&conversions, ship);
        }
        else if (!conversion && now >= beastValue(ship, BeastExpires))
            cataBeastForget(ship);
    }
    if (conversions.selection)
    {
        while (conversions.selection->numShips)
            beastConvert(conversions.selection->ShipPtr[--conversions.selection->numShips]);
        growSelectClose(&conversions);
    }
}

static void beastInit(Ship *ship)
{
    ((BeastSource *)ship->ShipSpecifics)->target = 0;
}

static void beastRemoveReference(Ship *ship, Ship *removed)
{
    BeastSource *state = (BeastSource *)ship->ShipSpecifics;
    if (state->target == beastId(removed)) state->target = 0;
}

void cataBeastConfigureSource(ShipStaticInfo *info)
{
    CustShipHeader *header = &info->custshipheader;
    header->sizeofShipSpecifics = sizeof(BeastSource);
    header->CustShipInit = beastInit;
    header->CustShipSpecialTarget = beastSpecialTarget;
    header->CustShipHousekeep = beastHousekeep;
    header->CustShipRemoveShipReferences = beastRemoveReference;
}

CustShipHeader CataBeastHeader = {-1};
