#ifndef HW_PERSISTENT_MESH_SOURCE_H
#define HW_PERSISTENT_MESH_SOURCE_H
#include <stddef.h>

/* Borrowed immutable model data. No packed/cast dependency on the game's C
   structures: offsets/strides are supplied with offsetof at registration. */
typedef struct HWPersistentMeshSource {
    const void *identity;
    const void *vertices;
    const void *normals;
    const void *polygons;
    unsigned int vertexCount, normalCount, polygonCount;
    unsigned int vertexStride, normalStride, polygonStride;
    unsigned int normalIndexOffset, faceNormalOffset, materialOffset;
    unsigned int indexOffset[3], uvOffset[3];
} HWPersistentMeshSource;

/* Exact inputs of Shader.c::shColourSet0 after shUpdateLighting. Directions
   are already in object space; positions/normals/UVs need not change per ship. */
typedef struct HWLegacyShadeState {
    float base[4];
    float direction[2][4];
    float diffuse[2][4];
    float dock[4]; /* RGB tint, factor */
    float parameters[4]; /* enabled, number of lights, reserved */
} HWLegacyShadeState;

/* Borrowed by one hull part while its material runs are recorded in order. */
typedef struct HWShipHullRecording {
    void *mesh;
    unsigned int nextRun;
    float modelViewRows[16];
    float mvpRows[16];
} HWShipHullRecording;

#ifdef __cplusplus
extern "C" {
#endif
void hwglRegisterImmutableMesh(const HWPersistentMeshSource *source);
void hwglForgetImmutableMesh(const void *identity);
int hwglCanDrawImmutableMesh(const void *identity);
int hwglSetShipHullDraw(int enable);
int hwglShipHullDrawActive(void);
int hwglPrepareShipHullGeometry(const HWPersistentMeshSource *source);
int hwglBeginShipHullRecording(const HWPersistentMeshSource *source, HWShipHullRecording *recording);
unsigned int hwglRecordShipHullRun(HWShipHullRecording *recording, unsigned int firstPolygon,
    unsigned int mode, const HWLegacyShadeState *shade);
/* Returns polygons consumed, or zero for the unchanged immediate fallback. */
unsigned int hwglDrawImmutableMesh(const void *identity, unsigned int firstPolygon,
    unsigned int mode, const HWLegacyShadeState *shade);
#ifdef __cplusplus
}
#endif
#endif
