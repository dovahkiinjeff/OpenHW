/* Typed Cataclysm command/fire imports: owned executable 00421c30
   (attackSimple), 005b0260 (shoot-all-guns), 005bf3a0 (Processor command),
   005bbc50 (Mothership command). Engine ABI adapters, no ship-header aliases. */
#include "CataclysmShips.h"
#include "../Modern/CataclysmData.h"

real32 cataShipApplyArmourToBullet(const SpaceObjRotImpTarg *target, const Bullet *bullet)
{
    const Ship *ship;
    unsigned armour, weapon;
    real32 base, reduced;

    if (target->objtype != OBJ_ShipType)
        return bullet->damage;
    ship = (const Ship *)target;
    armour = ship->cataArmourLevel;
    if (armour == 0 || armour > 2)
        return bullet->damage;

    weapon = (unsigned)bullet->cataWeaponTag - CATA_BULLET_WEAPON_TAG;
    if (weapon >= 20)
    {
        /* Older campaign saves may contain projectiles with the live gun
           still attached. New ones keep the row even after the shooter dies. */
        const GunStatic *gun = bullet->gunowner ? bullet->gunowner->gunstatic : NULL;
        if (!gun || !gun->cataDefinition)
            return bullet->damage;
        weapon = (unsigned)gun->cataWeaponClass;
    }
    base = hwCataWeaponDamage(weapon, 0);
    reduced = hwCataWeaponDamage(weapon, armour);
    /* 00546a20 selects the armour column and applies the shot multiplier.
       Our bullet keeps the same multiplier baked into its column-zero damage. */
    return base > 0.0f && reduced >= 0.0f ? bullet->damage * (reduced / base) : bullet->damage;
}
#include "AIShip.h"
#include "Attack.h"
#include "Gun.h"
#include "FastMath.h"
#include "ShipSelect.h"
#include "Collision.h"
#include "P1MissileCorvette.h"
#include "Universe.h"
extern CustShipHeader *shipHeaders[TOTAL_NUM_SHIPS];
static void cataAttackSimple(Ship *ship,SpaceObjRotImpTarg *target)
{
    vector trajectory;real32 distance,range;
    if(!target || bitTest(ship->specialFlags,SPECIAL_Hyperspacing))return;
    if(ship->attackvars.multipleAttackTargets){gunShootGunsAtMultipleTargets(ship);return;}
    aishipGetTrajectory(ship,target,&trajectory);
    distance=fsqrt(vecMagnitudeSquared(trajectory));
    if(distance>0)vecMultiplyByScalar(trajectory,1.0f/distance);
    range=RangeToTargetGivenDist(ship,target,distance);
    gunShootGunsAtTarget(ship,target,range,&trajectory);
}
static void cataShootAllGunsAtTarget(Ship *ship,SpaceObjRotImpTarg *target)
{
    sdword index;Gun *gun;
    if(!ship->gunInfo)return;
    for(index=0;index<ship->gunInfo->numGuns;index++){
        gun=&ship->gunInfo->guns[index];if(!gunCanShoot(ship,gun))continue;
        switch(gun->gunstatic->guntype){
        case GUN_Fixed:case GUN_Gimble:case GUN_NewGimble:gunShoot(ship,gun,target);break;
        case GUN_MissileLauncher:case GUN_MineLauncher:
            if(gunHasMissiles(gun))missileShoot(ship,gun,target);break;
        }
    }
}
static void cataShipAttackSimpleNoRotate(Ship *ship,Ship *target,bool32 rotate)
{(void)rotate;cataAttackSimple(ship,(SpaceObjRotImpTarg*)target);}
static void cataProcessorAttackCommand(Ship *ship,SpaceObjRotImpTarg *target,real32 maxdist)
{
    (void)maxdist;
    /* Original close range is 3000. The shared straight-forward routine was
       checked against 00421cf0: its Cata module gate is inapplicable here. */
    attackStraightForward(ship,target,ship->staticinfo->bulletRange[ship->tacticstype],3000.0f);
}
static void cataMothershipAttackCommand(Ship *ship,SpaceObjRotImpTarg *target,real32 maxdist)
{
    (void)maxdist;
    /* Retail first cancels a later Siege Cannon charge, unavailable in M1. */
    cataAttackSimple(ship,target);
}
void cataShipConfigureCombat(ShipStaticInfo *info)
{
    if(info->shiptype!=CataProcessor && info->shiptype!=CataBeastProcessor && info->shiptype!=CataMothership)return;
    info->custshipheader.CustShipAttack=info->shiptype!=CataMothership?
        cataProcessorAttackCommand:cataMothershipAttackCommand;
    info->custshipheader.CustShipAttackPassive=cataShipAttackSimpleNoRotate;
    info->custshipheader.CustShipFire=cataShootAllGunsAtTarget;
}

/* Owned bIonArrayFrigate and the Raider frigate share the original
   attack header. Use the firing ranges from each Beast hull's own SHP. */
static void cataBeastIonAttack(Ship *ship, SpaceObjRotImpTarg *target, real32 maxdist)
{
    const ShipStaticInfo *info = ship->staticinfo;
    (void)maxdist;
    attackStraightForward(ship, target, info->bulletRange[ship->tacticstype],
                          info->minBulletRange[ship->tacticstype] * 0.9f);
}

static void cataBeastCapitalAttack(Ship *ship, SpaceObjRotImpTarg *target, real32 maxdist)
{
    (void)maxdist;
    cataBeastAutoTarget(ship, target);
    cataAttackSimple(ship, target);
}

static void cataBeastCapitalPassive(Ship *ship, Ship *target, bool32 rotate)
{
    (void)rotate;
    cataBeastCapitalAttack(ship, (SpaceObjRotImpTarg *)target, 0.0f);
}

void cataBeastConfigure(ShipStaticInfo *info)
{
    ShipType shared = DefaultShip;
    CustShipHeader *header = &info->custshipheader;
    /* The original table at 008b1938 shares these behavior records with
       the corresponding Cataclysm actors already loaded by the campaign. */
    switch (info->shiptype)
    {
        case CataBeastAcolyte: shared = CataAcolyte; break;
        case CataBeastRecon:
        case CataBeastInterceptor: shared = CataScout; break;
        case CataBeastACV: shared = CataACV; break;
        case CataBeastRammingFrigate: shared = CataRammingFrigate; break;
        case CataBeastMissileCorvette: /* shares 008c58d8 with p1MissileCorvette */
            *header = P1MissileCorvetteHeader;
            break;
        case CataGeneticsModule:
        case CataBeastHeavyCruiser:
            header->CustShipFire = cataShootAllGunsAtTarget;
            header->CustShipAttackPassive = cataBeastCapitalPassive;
            if (info->shiptype == CataBeastHeavyCruiser)
                header->CustShipAttack = cataBeastCapitalAttack;
            cataBeastConfigureSource(info);
            break;
        case CataBeastIonArray:
            header->CustShipFire = cataShootAllGunsAtTarget;
            header->CustShipAttack = cataBeastIonAttack;
            header->CustShipAttackPassive = cataShipAttackSimpleNoRotate;
            break;
        default: break;
    }
    if (shared != DefaultShip) *header = *shipHeaders[shared];
    header->shiptype = info->shiptype;
}
