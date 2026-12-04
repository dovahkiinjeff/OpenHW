#include "TestSphereShipFx.h"

#include "TestSphereShip.h"
#include "ETG.h"
#include "File.h"
#include "Memory.h"
#include "Universe.h"
#include "glinc.h"
#include <math.h>
#include <string.h>

enum { BeamCoreFrames = 7, BeamGlow = 7, MuzzleFlare = 8, Smoke = 9, TextureCount = 10, TextureSize = 128 };
enum { BoreCount = 8, VentCount = 12, ParticleCount = 768 };
typedef struct
{
    char magic[8];
    real32 beamOrigin;
    vector bores[BoreCount];
    vector vents[VentCount];
    ubyte smoke[TextureSize * TextureSize * 4];
} MoundFx;
typedef struct
{
    vector position, velocity;
    real32 born, lifetime, size;
} VentParticle;

static const char asset[] = "Data\\Ships\\TestSphereShip\\beam.fxrgba";
static const char moundAsset[] = "Data\\Ships\\TestSphereShip\\mound.fxdata";
static GLuint textures[TextureCount];
static unsigned char *pixels;
static bool32 attempted;
static MoundFx *mound;
static VentParticle particles[ParticleCount];
static unsigned nextParticle, activeSlots;

static bool32 validMarker(const vector *p)
{
    return isfinite(p->x) && isfinite(p->y) && isfinite(p->z) && vecMagnitudeSquared(*p) < 1000000.0f;
}

static void loadMound(void)
{
    bool32 valid;
    if (!fileExists((char *)moundAsset, FF_IgnoreBIG) ||
        fileSizeGet((char *)moundAsset, FF_IgnoreBIG) != (sdword)sizeof(*mound)) return;
    if (fileLoadAlloc((char *)moundAsset, (void **)&mound, FF_IgnoreBIG | FF_ReturnNULLOnFail) != (sdword)sizeof(*mound))
    {
        if (mound) memFree(mound);
        mound = NULL;
    }
    if (!mound) return;
    valid = memcmp(mound->magic, "SPHMZ01\0", 8) == 0 &&
        mound->beamOrigin >= 605.0f && mound->beamOrigin <= 800.0f;
    for (unsigned i = 0; valid && i < BoreCount; ++i) valid = validMarker(&mound->bores[i]);
    for (unsigned i = 0; valid && i < VentCount; ++i) valid = validMarker(&mound->vents[i]);
    if (!valid)
    {
        memFree(mound);
        mound = NULL;
    }
}

bool32 testSphereFxAvailable(void)
{
    const sdword size = 8 + Smoke * TextureSize * TextureSize * 4;
    if (!attempted)
    {
        attempted = TRUE;
        loadMound();
        if (fileExists((char *)asset, FF_IgnoreBIG) && fileSizeGet((char *)asset, FF_IgnoreBIG) == size)
        {
            fileLoadAlloc((char *)asset, (void **)&pixels, FF_IgnoreBIG | FF_ReturnNULLOnFail);
            if (pixels && memcmp(pixels, "SPHFX01\0", 8) != 0)
            {
                memFree(pixels);
                pixels = NULL;
            }
            /* Preserve the Super Beam sprite shape while moving its warm
               source pixels to a neutral mask for the ion-blue tint. */
            if (pixels)
                for (sdword i = 8; i < size; i += 4)
                    pixels[i] = pixels[i+1] = pixels[i+2] = max(pixels[i], max(pixels[i+1], pixels[i+2]));
        }
    }
    return pixels != NULL;
}

static void begin(void)
{
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_FOG);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    if (!textures[0])
    {
        glGenTextures(TextureCount, textures);
        for (unsigned i = 0; i < TextureCount; ++i)
        {
            const ubyte *texels = i < Smoke ? pixels + 8 + i * TextureSize * TextureSize * 4 :
                (mound ? mound->smoke : NULL);
            if (!texels) continue;
            glBindTexture(GL_TEXTURE_2D, textures[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, i >= MuzzleFlare ? GL_CLAMP_TO_EDGE : GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TextureSize, TextureSize, 0,
                GL_RGBA, GL_UNSIGNED_BYTE, texels);
        }
    }
}

static void quad(vector origin, vector u, vector v, real32 start, real32 end)
{
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i < 4; ++i)
    {
        real32 x = (i & 1) ? 1.0f : 0.0f, y = (i & 2) ? 1.0f : -1.0f;
        glTexCoord2f(x ? end : start, (y + 1.0f) * 0.5f);
        glVertex3f(origin.x + u.x*x + v.x*y, origin.y + u.y*x + v.y*y, origin.z + u.z*x + v.z*y);
    }
    glEnd();
}

static bool32 cameraPlane(const Camera *camera, vector *right, vector *up)
{
    vector forward;
    vecSub(forward, camera->lookatpoint, camera->eyeposition);
    vecCrossProduct(*right, forward, camera->upvector);
    if (vecMagnitudeSquared(*right) < 0.00001f) return FALSE;
    vecNormalize(right);
    vecNormalize(&forward);
    vecCrossProduct(*up, *right, forward);
    return TRUE;
}

static void billboard(vector center, vector right, vector up, real32 radius)
{
    vector width, height;
    vecScalarMultiply(width, right, radius * 2.0f);
    vecScalarMultiply(height, up, radius);
    center.x -= right.x * radius;
    center.y -= right.y * radius;
    center.z -= right.z * radius;
    quad(center, width, height, 0.0f, 1.0f);
}

static matrix muzzleFrame(const Ship *ship, const Gun *gun)
{
    matrix hull = ship->rotinfo.coordsys, ring = gun->curgunorientation, world;
    matMultiplyMatByMat(&world, &hull, &ring);
    return world;
}

static vector boreWorldPosition(vector shipPosition, matrix *frame, unsigned index)
{
    static const real32 fallbackRows[] = {-123.0f, -41.0f, 41.0f, 123.0f};
    vector marker = mound ? mound->bores[index] :
        (vector){585.0f, (index & 1) ? 23.0f : -23.0f, fallbackRows[index/2]};
    vector from;
    matMultiplyMatByVec(&from, frame, &marker);
    vecAddTo(from, shipPosition);
    return from;
}

typedef struct
{
    vector from, to, side;
    real32 length;
} BeamStrand;

static unsigned buildBeamStrands(const Bullet *beam, const Camera *camera, vector end, BeamStrand *strands)
{
    const Ship *ship = beam->owner;
    matrix frame = muzzleFrame(ship, beam->gunowner);
    unsigned count = 0;
    for (unsigned i = 0; i < BoreCount; ++i)
    {
        BeamStrand *strand = &strands[count];
        vector direction, view;
        strand->from = boreWorldPosition(ship->posinfo.position, &frame, i);
        strand->to = end;
        vecSub(direction, end, strand->from);
        strand->length = sqrtf(vecMagnitudeSquared(direction));
        if (strand->length <= 0.0f) continue;
        vecSub(view, camera->eyeposition, strand->from);
        vecCrossProduct(strand->side, direction, view);
        if (vecMagnitudeSquared(strand->side) < 0.00001f)
            vecCrossProduct(strand->side, direction, camera->upvector);
        if (vecMagnitudeSquared(strand->side) < 0.00001f) continue;
        vecNormalize(&strand->side);
        ++count;
    }
    return count;
}

static void drawBeamStrands(const BeamStrand *strands, unsigned count, real32 radius,
                            real32 tileLength, real32 phase)
{
    static const unsigned corners[] = {0, 1, 2, 2, 1, 3};
    glBegin(GL_TRIANGLES);
    for (unsigned i = 0; i < count; ++i)
    {
        const BeamStrand *strand = &strands[i];
        vector width;
        vecScalarMultiply(width, strand->side, radius);
        for (unsigned j = 0; j < 6; ++j)
        {
            bool32 tip = corners[j] & 1;
            real32 sign = (corners[j] & 2) ? 1.0f : -1.0f;
            vector position = tip ? strand->to : strand->from;
            glTexCoord2f(phase + (tip ? strand->length / tileLength : 0.0f), (sign + 1.0f) * 0.5f);
            glVertex3f(position.x + sign * width.x, position.y + sign * width.y, position.z + sign * width.z);
        }
    }
    glEnd();
}

bool32 testSphereFxDrawBeam(Bullet *beam, Camera *camera)
{
    BeamStrand strands[BoreCount];
    vector end, right, up;
    real32 travel = beam->beamtraveldist;
    unsigned count;
    if (!testSphereFxAvailable()) return FALSE;
    if (travel <= 0.0f || !beam->gunowner || !testSphereBeamIsLive(beam)) return TRUE;
    vecScalarMultiply(end, beam->bulletheading, travel);
    vecAddTo(end, beam->posinfo.position);
    count = buildBeamStrands(beam, camera, end, strands);
    if (!count) return TRUE;

    begin();
    /* The eight strands share one collision volume and one damage budget.
       Split the original visual power between thin emitter cores. */
    glBindTexture(GL_TEXTURE_2D, textures[BeamGlow]);
    glColor4f(0.17f, 0.55f, 1.0f, 0.28f);
    drawBeamStrands(strands, count, 33.0f, 1550.0f, 0.0f);
    glBindTexture(GL_TEXTURE_2D, textures[BeamCoreFrames-1]);
    glColor4f(0.42f, 0.81f, 1.0f, 0.74f);
    drawBeamStrands(strands, count, 16.5f, 580.0f, fmodf(beam->timelived * 7.0f, 1.0f));
    if (etgHitEffectsEnabled && travel < beam->lengthmag && cameraPlane(camera, &right, &up))
    {
        vector offset;
        vecScalarMultiply(offset, beam->bulletheading, min(5.0f, travel));
        vecSub(end, end, offset);
        glBindTexture(GL_TEXTURE_2D, textures[MuzzleFlare]);
        glColor4f(0.23f, 0.64f, 1.0f, 0.88f);
        billboard(end, right, up, 84.0f);
    }
    glPopAttrib();
    return TRUE;
}

void testSphereFxEmitVentSmoke(const Ship *ship)
{
    const unsigned cadence = max(1, UNIVERSE_UPDATE_RATE / 7);
    const unsigned clock = universe.univUpdateCounter;
    matrix rotation = ship->rotinfo.coordsys;
    if (!etgFireEffectsEnabled || !testSphereFxAvailable() || !mound) return;
    for (unsigned i = 0; i < VentCount; ++i)
    {
        unsigned seed;
        real32 variation;
        vector outlet, localDirection = mound->vents[i];
        VentParticle *p;
        if ((clock + (unsigned)ship->shipID.shipNumber * 3 + i * 5) % cadence != 0) continue;
        seed = (clock + i * 491u + ship->shipID.shipNumber * 179u) * 2654435761u;
        variation = (real32)(seed >> 24) / 255.0f;
        localDirection.z += 38.0f * (variation-0.5f);
        vecNormalize(&localDirection);
        vecMultiplyByScalar(localDirection, 125.0f + 55.0f * variation);
        matMultiplyMatByVec(&outlet, &rotation, &mound->vents[i]);
        p = &particles[nextParticle];
        nextParticle = (nextParticle + 1) % ParticleCount;
        activeSlots = min(ParticleCount, activeSlots + 1);
        vecAdd(p->position, ship->posinfo.position, outlet);
        matMultiplyMatByVec(&p->velocity, &rotation, &localDirection);
        vecAddTo(p->velocity, ship->posinfo.velocity);
        p->born = universe.totaltimeelapsed;
        p->lifetime = 0.96f + 0.38f * variation;
        p->size = 17.0f + 10.0f * variation;
    }
}

static void drawVentSmoke(vector right, vector up)
{
    bool32 drawing = FALSE;
    while (activeSlots)
    {
        unsigned oldest = (nextParticle + ParticleCount - activeSlots) % ParticleCount;
        real32 age = universe.totaltimeelapsed - particles[oldest].born;
        if (age < particles[oldest].lifetime) break;
        --activeSlots;
    }
    for (unsigned i = 0; i < activeSlots; ++i)
    {
        unsigned index = (nextParticle + ParticleCount - activeSlots + i) % ParticleCount;
        const VentParticle *p = &particles[index];
        real32 age = universe.totaltimeelapsed - p->born;
        if (age < 0.0f || age >= p->lifetime) continue;
        if (!drawing)
        {
            begin();
            drawing = TRUE;
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glBindTexture(GL_TEXTURE_2D, textures[Smoke]);
        }
        real32 life = age / p->lifetime;
        vector center;
        vecScalarMultiply(center, p->velocity, age);
        vecAddTo(center, p->position);
        glColor4f(0.70f, 0.89f, 1.0f, 0.70f * (1.0f-life) * min(1.0f, age * 19.0f));
        billboard(center, right, up, p->size + 58.0f * life);
    }
    if (drawing) glPopAttrib();
}

void testSphereFxDrawMuzzles(Camera *camera)
{
    vector right, up;
    bool32 drawing = FALSE;
    if (!GetShipStaticInfoSafe(TestSphereShip, R1)) return;
    if (!cameraPlane(camera, &right, &up)) return;
    drawVentSmoke(right, up);
    for (Node *node = universe.ShipList.head; node; node = node->next)
    {
        const Ship *ship = listGetStructOfNode(node);
        if (ship->shiptype != TestSphereShip || (ship->flags & (SOF_Dead|SOF_Hide))) continue;
        real32 intensity = max(testSphereChargeFraction(ship), testSphereShutdownFraction(ship));
        if (testSphereIsFiring(ship)) intensity = 0.67f + 0.11f*sinf(universe.totaltimeelapsed * 23.0f);
        if (intensity <= 0.0f) continue;
        if (!drawing)
        {
            if (!testSphereFxAvailable()) return;
            begin();
            drawing = TRUE;
            glBindTexture(GL_TEXTURE_2D, textures[MuzzleFlare]);
        }
        matrix frame = muzzleFrame(ship, &ship->gunInfo->guns[0]);
        real32 radius = 7.0f + 32.0f*intensity;
        glColor4f(0.26f, 0.71f, 1.0f, intensity);
        for (unsigned i = 0; i < BoreCount; ++i)
            billboard(boreWorldPosition(ship->posinfo.position, &frame, i), right, up, radius);
    }
    if (drawing) glPopAttrib();
}

void testSphereFxReset(void)
{
    nextParticle = activeSlots = 0;
}

void testSphereFxShutdown(void)
{
    if (textures[0]) glDeleteTextures(TextureCount, textures);
    if (pixels) memFree(pixels);
    if (mound) memFree(mound);
    memset(textures, 0, sizeof(textures));
    pixels = NULL;
    mound = NULL;
    attempted = FALSE;
}
