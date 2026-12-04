#ifndef OPENHW_CATACLYSM_SHIPS_H
#define OPENHW_CATACLYSM_SHIPS_H
#include "SpaceObj.h"
#include "ConsMgr.h"
bool32 cataShipIsCoreComponent(ShipType type);
sdword cataShipOriginalID(const Ship *ship);
#define CATA_BULLET_WEAPON_TAG 0xCA70u
#define CATA_INFECTION_WEAPON_CLASS 19
#define CATA_BEAST_MISSILE_TAG 0xCA42u
extern CustShipHeader CataBeastHeader;
const char *cataBeastOwnedDirectory(ShipType type);
void cataBeastConfigure(ShipStaticInfo *info);
void cataBeastConfigureSource(ShipStaticInfo *info);
void cataBeastAutoTarget(Ship *ship, SpaceObjRotImpTarg *target);
void cataBeastLoadTarget(ShipStaticInfo *info, const char *directory, const char *stem);
void cataBeastUpdate(void);
void cataBeastPreloadMission(void);
void cataBeastForget(Ship *ship);
const lodinfo *cataBeastInfectionVisual(const Ship *ship, real32 *progress, bool32 *arcs);
bool32 cataBeastUpdateBeamEffect(Effect *effect, real32 step);
real32 cataShipApplyArmourToBullet(const SpaceObjRotImpTarg *target, const Bullet *bullet);
void cataShipSetGatePartner(Ship *ship,Ship *partner);
Ship *cataShipGatePartner(Ship *ship);
void cataShipConfigureCombat(ShipStaticInfo *info);
bool32 cataShipEmbeddedInNativeHull(Ship *ship);
bool32 cataShipIsAttachedComponent(const Ship *ship);
Ship *cataShipComponentHost(const Ship *ship);
void cataShipUpdateComponentPose(Ship *part, Ship *host);
void cataShipSyncComponents(void);
bool32 cataShipSkipFleetOrders(const Ship *ship);
real32 cataShipSensorRadius(const Ship *ship);
bool32 cataShipUpgradeByDocking(const Ship *ship);
real32 cataShipUpgradeTimeModifier(const Ship *ship);
void cataShipCreateCoreComponents(Ship *host);
void cataShipHostRemoved(Ship *host);
SpaceObjRotImpTarg *cataShipDamageTarget(SpaceObjRotImpTarg *target);
bool32 cataShipAttachComponent(Ship *host,Ship *component);
void cataMission1PreloadFleet(void);
void cataPreloadMissionShipColors(void);
void cataMission1CreateFleet(hvector *startPoint);
void cataShipLoadEconomy(ShipStaticInfo *info,const char *directory,const char *stem);
real32 cataShipAvoidBy(const Ship *ship);
bool32 cataShipCanCreate(ShipType type,shipsinprogress *factory,shipavailable *available);
#endif
