#ifndef HW_MESH_PERSISTENT_RASTER_H
#define HW_MESH_PERSISTENT_RASTER_H

#include "Mesh.h"
#include "PersistentMeshSource.h"

static inline HWPersistentMeshSource meshPersistentRasterSource(const polygonobject *object)
{
    HWPersistentMeshSource source = {0};
    source.identity = object->pPolygonList;
    source.vertices = object->pVertexList;
    source.normals = object->pNormalList;
    source.polygons = object->pPolygonList;
    source.vertexCount = object->nVertices;
    source.normalCount = object->nFaceNormals + object->nVertexNormals;
    source.polygonCount = object->nPolygons;
    source.vertexStride = sizeof(vertexentry);
    source.normalStride = sizeof(normalentry);
    source.polygonStride = sizeof(polyentry);
    source.normalIndexOffset = offsetof(vertexentry, iVertexNormal);
    source.faceNormalOffset = offsetof(polyentry, iFaceNormal);
    source.materialOffset = offsetof(polyentry, iMaterial);
    source.indexOffset[0] = offsetof(polyentry, iV0);
    source.indexOffset[1] = offsetof(polyentry, iV1);
    source.indexOffset[2] = offsetof(polyentry, iV2);
    source.uvOffset[0] = offsetof(polyentry, s0);
    source.uvOffset[1] = offsetof(polyentry, s1);
    source.uvOffset[2] = offsetof(polyentry, s2);
    return source;
}

#endif
