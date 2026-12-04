#include "TestSphereShip.h"
#include "TestSphereShipFx.h"

#include "Alliance.h"
#include "Blobs.h"
#include "Collision.h"
#include "Color.h"
#include "Gun.h"
#include "UnivUpdate.h"
#include "Universe.h"
#include "texreg.h"
#include <math.h>
#include <stdio.h>

#define SPHERE_CHARGE_TIME 0.36f
#define SPHERE_SHUTDOWN_TIME 0.18f
#define SPHERE_TURN_RATE 46.0f

typedef struct
{
    ShipID target;
    bool32 hasTarget;
    bool32 firing;
    real32 chargeStarted;
    real32 powerDownUntil;
    vector lastTurnAxis;
} TestSphereSpec;

static bool32 isHostileTarget(const Ship *ship, Ship *target)
{
    return target && target != ship && target->playerowner &&
           target->playerowner != ship->playerowner && !allianceIsShipAlly(target, ship->playerowner) &&
           target->health > 0.0f && (target->flags & SOF_Targetable) &&
           !(target->flags & (SOF_Dead | SOF_Hide | SOF_Cloaked | SOF_NISShip));
}

static bool32 canEngage(Ship *ship, Ship *target, real32 rangeSquared,
                        real32 muzzle, vector *heading, real32 *distanceSquared)
{
    vector origin;
    if (!isHostileTarget(ship, target)) return FALSE;

    vecSub(*heading, target->collInfo.collPosition, ship->posinfo.position);
    *distanceSquared = vecMagnitudeSquared(*heading);
    if (*distanceSquared <= muzzle * muzzle || *distanceSquared > rangeSquared)
        return FALSE;
    vecMultiplyByScalar(*heading, 1.0f / sqrtf(*distanceSquared));
    vecScalarMultiply(origin, *heading, muzzle);
    vecAddTo(origin, ship->posinfo.position);
    return ship->collMyBlob && ship->collMyBlob->blobShips && collCheckLineOfSight(ship, target, &origin, heading);
}

static Ship *findTarget(Ship *ship, const GunStatic *gun, vector *heading)
{
    TestSphereSpec *spec = (TestSphereSpec *)ship->ShipSpecifics;
    real32 reach = gun->bulletlength + gun->offset.x;
    real32 bestDistance = reach * reach;
    real32 distance;
    Ship *best = spec->hasTarget ? ShipIDtoShip(spec->target, FALSE) : NULL;
    Node *node;
    if (canEngage(ship, best, bestDistance, gun->offset.x, heading, &distance))
        return best;

    best = NULL;
    for (node = universe.ShipList.head; node; node = node->next)
    {
        Ship *candidate = listGetStructOfNode(node);
        vector candidateHeading;
        if (canEngage(ship, candidate, bestDistance, gun->offset.x, &candidateHeading, &distance))
        {
            best = candidate;
            bestDistance = distance;
            *heading = candidateHeading;
        }
    }
    return best;
}

static vector rotateVector(vector value, vector axis, real32 sine, real32 cosine)
{
    vector tangent;
    real32 axial = vecDotProduct(axis, value) * (1.0f - cosine);
    vecCrossProduct(tangent, axis, value);
    return (vector){value.x * cosine + tangent.x * sine + axis.x * axial,
                    value.y * cosine + tangent.y * sine + axis.y * axial,
                    value.z * cosine + tangent.z * sine + axis.z * axial};
}

/* Transport the current ring orientation along its shortest arc to the aim.
   An opposite target has two equally short routes. Continue the last turn
   when possible. There are no fixed yaw/pitch axes, stops or angle wraps. */
static bool32 turnRing(Gun *gun, vector goal, vector *lastAxis)
{
    matrix *pose = &gun->curgunorientation;
    vector forward, up, side, axis;
    real32 sine, cosine, angle, step;
    matGetVectFromMatrixCol1(forward, *pose);
    matGetVectFromMatrixCol2(up, *pose);
    vecCrossProduct(axis, forward, goal);
    sine = sqrtf(vecMagnitudeSquared(axis));
    cosine = vecDotProduct(forward, goal);
    angle = atan2f(sine, cosine);
    step = min(angle, SPHERE_TURN_RATE * universe.phystimeelapsed);
    if (sine > 0.00001f)
    {
        vecMultiplyByScalar(axis, 1.0f / sine);
        *lastAxis = axis;
    }
    else if (cosine < 0.0f)
    {
        real32 projection = vecDotProduct(*lastAxis, forward);
        vecScalarMultiply(axis, forward, projection);
        vecSub(axis, *lastAxis, axis);
        if (vecMagnitudeSquared(axis) < 0.00001f)
            axis = up;
        vecNormalize(&axis);
    }
    else
    {
        return TRUE;
    }

    sine = sinf(step);
    cosine = cosf(step);
    forward = step >= angle ? goal : rotateVector(forward, axis, sine, cosine);
    up = rotateVector(up, axis, sine, cosine);
    vecCrossProduct(side, forward, up);
    vecNormalize(&side);
    vecCrossProduct(up, side, forward);
    matPutVectIntoMatrixCol1(forward, *pose);
    matPutVectIntoMatrixCol2(up, *pose);
    matPutVectIntoMatrixCol3(side, *pose);
    gun->gunheading = forward;
    return step >= angle;
}

static Bullet *liveBeam(const Ship *ship)
{
    Node *node;
    for (node = universe.BulletList.head; node; node = node->next)
    {
        Bullet *bullet = listGetStructOfNode(node);
        if (bullet->owner == ship && bullet->bulletType == BULLET_Beam)
            return bullet;
    }
    return NULL;
}

static void stowRing(Gun *gun, vector *lastAxis)
{
    vector neutral = {1.0f, 0.0f, 0.0f};
    vector up, side;
    real32 roll, step;
    if (!turnRing(gun, neutral, lastAxis)) return;
    matGetVectFromMatrixCol2(up, gun->curgunorientation);
    roll = atan2f(up.z, up.y);
    step = SPHERE_TURN_RATE * universe.phystimeelapsed;
    if (fabsf(roll) <= step)
        gun->curgunorientation = IdentityMatrix;
    else
    {
        roll -= copysignf(step, roll);
        up = (vector){0.0f, cosf(roll), sinf(roll)};
        vecCrossProduct(side, neutral, up);
        matPutVectIntoMatrixCol1(neutral, gun->curgunorientation);
        matPutVectIntoMatrixCol2(up, gun->curgunorientation);
        matPutVectIntoMatrixCol3(side, gun->curgunorientation);
    }
    gun->gunheading = neutral;
}

bool32 testSphereBeamIsLive(const Bullet *bullet)
{
    const Ship *ship = bullet->owner;
    return ship && ship->shiptype == TestSphereShip && !(ship->flags & SOF_Dead) &&
           testSphereIsFiring(ship);
}

bool32 testSphereIsFiring(const Ship *ship)
{
    return ((const TestSphereSpec *)ship->ShipSpecifics)->firing;
}

void testSphereUpdateBeamPose(Bullet *beam)
{
    const Ship *ship = beam->owner;
    const Gun *gun = beam->gunowner;
    matrix ring, local = gun->curgunorientation, hull = ship->rotinfo.coordsys;
    vector origin, up, side;
    matMultiplyMatByMat(&ring, &hull, &local);
    matGetVectFromMatrixCol1(beam->bulletheading, ring);
    matGetVectFromMatrixCol2(up, ring);
    matGetVectFromMatrixCol3(side, ring);
    /* The ring has +X forward and the beam has +Z forward. Keep the rest
       of the ring basis, including when the beam points at either pole. */
    matPutVectIntoMatrixCol1(up, beam->rotinfo.coordsys);
    matPutVectIntoMatrixCol2(side, beam->rotinfo.coordsys);
    matPutVectIntoMatrixCol3(beam->bulletheading, beam->rotinfo.coordsys);
    vecScalarMultiply(origin, beam->bulletheading, gun->gunstatic->offset.x);
    vecAdd(beam->posinfo.position, ship->posinfo.position, origin);
    beam->lengthmag = beam->traveldist = gun->gunstatic->bulletlength;
    vecScalarMultiply(beam->lengthvec, beam->bulletheading, beam->beamtraveldist);
    beam->bulletColor = colRGB(53, 156, 255);
}

/* Intersect the ship's collision sphere with a finite cylinder. The
   renderer draws the same radius, including the cap at the locked target. */
static bool32 overlapsBeam(const Bullet *beam, const Ship *ship, real32 *contact)
{
    vector offset;
    real32 along, radialSquared, gapAlong, gapAcross;
    real32 radius = ship->staticinfo->staticheader.staticCollInfo.collspheresize;
    vecSub(offset, ship->collInfo.collPosition, beam->posinfo.position);
    along = vecDotProduct(offset, beam->bulletheading);
    if (along < -radius || along > beam->beamtraveldist + radius) return FALSE;
    radialSquared = max(0.0f, vecMagnitudeSquared(offset) - along * along);
    real32 reach = TEST_SPHERE_BEAM_RADIUS + radius;
    if (radialSquared > reach * reach) return FALSE;
    gapAlong = max(0.0f, max(-along, along - beam->beamtraveldist));
    gapAcross = max(0.0f, sqrtf(radialSquared) - TEST_SPHERE_BEAM_RADIUS);
    if (gapAlong * gapAlong + gapAcross * gapAcross > radius * radius) return FALSE;
    *contact = max(0.0f, min(along - sqrtf(max(0.0f, radius * radius - gapAcross * gapAcross)),
                              beam->beamtraveldist));
    return TRUE;
}

void testSphereApplyBeamArea(Bullet *beam)
{
    const Ship *ship = beam->owner;
    Ship *locked = (Ship *)beam->target;
    vector delta;
    real32 centerDistance, directContact;
    sdword directSide = -1;
    if (!testSphereBeamIsLive(beam) || !locked || locked->objtype != OBJ_ShipType ||
        !isHostileTarget(ship, locked)) return;

    vecSub(delta, locked->collInfo.collPosition, beam->posinfo.position);
    centerDistance = sqrtf(vecMagnitudeSquared(delta));
    directContact = collCheckRectLine((SpaceObjRotImp *)locked, &beam->posinfo.position,
                                    &beam->bulletheading, beam->lengthmag, &directSide);
    beam->beamtraveldist = directContact > 0.0f ? directContact : min(centerDistance, beam->lengthmag);
    vecScalarMultiply(beam->lengthvec, beam->bulletheading, beam->beamtraveldist);
    if (universe.univUpdateCounter % UNIVERSE_UPDATE_RATE_FACTOR != 0) return;

    for (Node *node = universe.ShipList.head; node; )
    {
        Ship *target = listGetStructOfNode(node);
        real32 contact;
        sdword side = -1;
        node = node->next;
        if (!isHostileTarget(ship, target)) continue;
        if (target == locked && directContact > 0.0f)
        {
            contact = directContact;
            side = directSide;
        }
        else if (!overlapsBeam(beam, target, &contact)) continue;
        univBulletCollidedWithTarget((SpaceObjRotImpTarg *)target, &target->staticinfo->staticheader,
                                    beam, contact, side);
    }
}

real32 testSphereChargeFraction(const Ship *ship)
{
    const TestSphereSpec *spec = (const TestSphereSpec *)ship->ShipSpecifics;
    return spec->hasTarget && !spec->firing ?
        min(1.0f, (universe.totaltimeelapsed - spec->chargeStarted) / SPHERE_CHARGE_TIME) : 0.0f;
}

real32 testSphereShutdownFraction(const Ship *ship)
{
    const TestSphereSpec *spec = (const TestSphereSpec *)ship->ShipSpecifics;
    return max(0.0f, (spec->powerDownUntil - universe.totaltimeelapsed) / SPHERE_SHUTDOWN_TIME);
}

static void housekeeping(Ship *ship)
{
    TestSphereSpec *spec = (TestSphereSpec *)ship->ShipSpecifics;
    Gun *gun = &ship->gunInfo->guns[0];
    Bullet *beam = spec->firing ? liveBeam(ship) : NULL;
    vector heading, localHeading;
    Ship *target = (ship->flags & (SOF_Dead | SOF_Hide | SOF_NISShip)) ||
        (ship->specialFlags2 & SPECIAL_2_ShipInGravwell) ? NULL : findTarget(ship, gun->gunstatic, &heading);

    if (!target)
    {
        if (beam)
        {
            beam->target = NULL;
            beam->totallifetime = 0.0f;
            spec->powerDownUntil = universe.totaltimeelapsed + SPHERE_SHUTDOWN_TIME;
        }
        spec->firing = spec->hasTarget = FALSE;
        if (universe.totaltimeelapsed >= spec->powerDownUntil)
            stowRing(gun, &spec->lastTurnAxis);
        return;
    }

    if (!spec->hasTarget)
        spec->chargeStarted = universe.totaltimeelapsed;
    spec->hasTarget = TRUE;
    spec->target = target->shipID;
    spec->powerDownUntil = 0.0f;
    matMultiplyVecByMat(&localHeading, &heading, &ship->rotinfo.coordsys);
    vecNormalize(&localHeading);
    if (beam)
    {
        turnRing(gun, localHeading, &spec->lastTurnAxis);
        beam->target = (SpaceObjRotImpTarg *)target;
        testSphereUpdateBeamPose(beam);
        /* Also restores the loop after a save or entering camera audibility. */
        ship->soundevent.burstfiring = TRUE;
        testSphereFxEmitVentSmoke(ship);
    }
    else if (turnRing(gun, localHeading, &spec->lastTurnAxis) &&
             universe.totaltimeelapsed - spec->chargeStarted >= SPHERE_CHARGE_TIME)
    {
        gunShoot(ship, gun, (SpaceObjRotImpTarg *)target);
        beam = liveBeam(ship);
        spec->firing = beam != NULL;
        if (beam) testSphereUpdateBeamPose(beam);
    }
}

static void attack(Ship *ship, SpaceObjRotImpTarg *target, real32 maxdist)
{
    /* The turret owns firing. An attack order must not turn the hull. */
    (void)ship;
    (void)target;
    (void)maxdist;
}

static void passiveAttack(Ship *ship, Ship *target, bool32 rotate)
{
    attack(ship, (SpaceObjRotImpTarg *)target, (real32)rotate);
}

static void init(Ship *ship)
{
    Gun *gun = &ship->gunInfo->guns[0];
    gun->curgunorientation = IdentityMatrix;
    gun->gunheading = (vector){1.0f, 0.0f, 0.0f};
}

bool32 gameConsoleSpawnTestSphere(char *reply, size_t capacity)
{
    Player *player = universe.curPlayerPtr;
    Ship *anchor = player->PlayerMothership;
    vector position = {0.0f, 0.0f, 0.0f};
    real32 clearance = 1500.0f;
    Ship *ship;
    bool32 texturesNeeded = GetShipStaticInfoSafe(TestSphereShip, R1) == NULL;
    if (!universeLoadTestSphereStatic())
    {
        snprintf(reply, capacity, "Test Sphere Ship requires the local HW1 campaign and its prototype assets.");
        return FALSE;
    }
    if (texturesNeeded) trRegistryRefresh();
    if (anchor)
    {
        position = anchor->posinfo.position;
        clearance += anchor->staticinfo->staticheader.staticCollInfo.collspheresize;
    }
    /* Place repeated console spawns clear of the existing fleet. */
    for (Node *node = universe.ShipList.head; node; node = node->next)
    {
        Ship *other = listGetStructOfNode(node);
        if (other->playerowner == player && !(other->flags & SOF_Dead))
            clearance = max(clearance, other->posinfo.position.x - position.x +
                other->staticinfo->staticheader.staticCollInfo.collspheresize + 750.0f);
    }
    position.x += clearance;
    ship = univAddShip(TestSphereShip, R1, &position, player, FALSE);
    unitCapCreateShip(ship, player);
    snprintf(reply, capacity, "Spawned Test Sphere Ship (ship %u).", (unsigned)ship->shipID.shipNumber);
    return TRUE;
}

CustShipHeader TestSphereShipHeader = {
    .shiptype = TestSphereShip,
    .sizeofShipSpecifics = sizeof(TestSphereSpec),
    .CustShipInit = init,
    .CustShipAttack = attack,
    .CustShipAttackPassive = passiveAttack,
    .CustShipHousekeep = housekeeping,
};
