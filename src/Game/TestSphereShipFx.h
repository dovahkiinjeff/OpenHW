#ifndef OPENHW_TEST_SPHERE_SHIP_FX_H
#define OPENHW_TEST_SPHERE_SHIP_FX_H

#include "Camera.h"
#include "SpaceObj.h"

bool32 testSphereFxAvailable(void);
bool32 testSphereFxDrawBeam(Bullet *beam, Camera *camera);
void testSphereFxEmitVentSmoke(const Ship *ship);
void testSphereFxDrawMuzzles(Camera *camera);
void testSphereFxReset(void);
void testSphereFxShutdown(void);

#endif
