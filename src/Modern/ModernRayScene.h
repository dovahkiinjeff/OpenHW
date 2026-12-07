#pragma once
#include "ModernGraphics.h"
#include "ResolvedSceneLighting.h"
#include <array>
#include <vector>

namespace hwmodern {
// Frozen CPU scene shared by native backends. Every pointer remains owned by
// the scene cache and is valid until the next scene/material mutation.
struct RaySceneGeometry {
    const void *identity=nullptr,*variantIdentity=nullptr;
    const float *positions=nullptr;
    const unsigned *indices=nullptr;
    const void *surfaces=nullptr;
    unsigned vertexCount=0,indexCount=0,surfaceCount=0;
    float transform[12]={};
    std::array<unsigned char,76> motion{};
    unsigned mask=3;
    bool opaque=false;
};
struct RayMaterialMip {
    unsigned width=0,height=0,layer=0,level=0;
    std::vector<unsigned char> bytes;
};
struct RayMaterialImage {
    unsigned width=0,height=0,levels=0;
    unsigned materialIndex=~0u;
    std::vector<RayMaterialMip> mips;
};
struct RaySceneSnapshot {
    alignas(16) std::array<unsigned char,224> constants{};
    std::vector<RaySceneGeometry> instances;
    std::vector<ResolvedSceneLight> lights;
    std::vector<unsigned> materialIndices;
    bool historyReset=true;
    unsigned long long sceneHash=0;
    unsigned long long cacheGeneration=0;
};
void raySceneUseNativeBackend(bool enabled);
bool raySceneSnapshot(RaySceneSnapshot &result,const HWModernMapLightEmitter *map,unsigned mapCount,
    const HWModernDynamicLightEmitter *dynamic,unsigned dynamicCount);
bool raySceneReadMaterial(unsigned index,RayMaterialImage &result);
bool raySceneReadRasterMaterial(const void *identity,RayMaterialImage &result);
void raySceneCommitSnapshot(const RaySceneSnapshot &result);
}
