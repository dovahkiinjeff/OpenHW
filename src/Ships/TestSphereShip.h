#ifndef OPENHW_TEST_SPHERE_SHIP_H
#define OPENHW_TEST_SPHERE_SHIP_H

#include "SpaceObj.h"

#define TEST_SPHERE_BEAM_RADIUS 180.0f

extern CustShipHeader TestSphereShipHeader;
bool32 testSphereBeamIsLive(const Bullet *bullet);
bool32 testSphereIsFiring(const Ship *ship);
void testSphereUpdateBeamPose(Bullet *bullet);
void testSphereApplyBeamArea(Bullet *bullet);
real32 testSphereChargeFraction(const Ship *ship);
real32 testSphereShutdownFraction(const Ship *ship);

#endif
