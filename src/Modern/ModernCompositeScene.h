#pragma once
#include <array>
#include <vector>
#include "TemporalGuideCamera.h"

namespace hwmodern {
// Backend-neutral frozen compositor inputs. Packed records have the exact
// production HLSL ABI: 244-byte constants, 176/64/48-byte dust/light/wake data.
struct CompositeSceneSnapshot {
    alignas(16) std::array<unsigned char,244> constants{};
    std::vector<unsigned char> volumes,lights,wakes;
    std::vector<unsigned> tileMasks;
    unsigned width=0,height=0;
    int antiAliasing=0,frameGeneration=0;
    float jitterX=0,jitterY=0;
    float shadowMaximumDistance=500000;
    FGEffectGuideCamera guideCamera;
    bool guideCameraValid=false;
    bool worldCache=false,rayReconstruction=true;
};
}
