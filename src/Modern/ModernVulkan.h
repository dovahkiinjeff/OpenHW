#pragma once
#include "ModernGraphics.h"
#include "ModernRayScene.h"
#include "ModernCompositeScene.h"

// The native Vulkan replay consumes the same recorder as DirectX. It owns its
// device, WSI, allocations and SPIR-V pipelines; no DirectX translation DLLs.
namespace hwvulkan {
#if defined(HW_ENABLE_VULKAN)
bool active();
bool initialize(void *window, unsigned width, unsigned height);
void shutdown();
void beginFrame(unsigned width, unsigned height);
bool frameOpen();
bool present();
bool requestFrameCapture(HWModernFrameCapture callback,void *user);
bool raytracingSupported();
bool rayReconstructionSupported();
bool rayFrameSubmitted();
bool queryCapabilities(HWModernGraphicsCapabilities &capabilities);
bool reconstructionActive();
const char *reconstructionName();
int frameGenerationStatus(int requested);
const char *frameGenerationReason(int requested);
unsigned long long presentedFrames();
using ReadRayMaterial=bool(*)(unsigned,hwmodern::RayMaterialImage&);
using ReadRasterMaterial=bool(*)(const void*,hwmodern::RayMaterialImage&);
void setRasterMaterialReader(ReadRasterMaterial reader);
const char *lastError();
void setRayScene(const hwmodern::RaySceneSnapshot *scene,ReadRayMaterial read);
void setCompositeScene(const hwmodern::CompositeSceneSnapshot *scene);
void setRasterLighting(const std::vector<hwmodern::ResolvedSceneLight>& lights,
    float exposure,float strength,float receiverBias,float normalBias,float reflectivity,float environment);
void setVSync(int mode);
void beginScene(const float *view);
void endScene();
void setSun(bool valid,const float *direction,const float *color,const float *ambient,
    float sunStrength,float ambientStrength);
void setFrameLighting(const HWModernMapLightEmitter *,unsigned,
    const HWModernMissionLightEmitter *,unsigned,const HWModernDynamicLightEmitter *,unsigned,
    bool,float,float,float,float,float,float,float);
void registerMaterial(const void *,const char *,unsigned,unsigned,const unsigned *,const unsigned *,const unsigned *,const unsigned *);
bool aliasMaterial(const void *,const char *);
void unregisterMaterial(const void *);
#else
inline bool active(){return false;}
inline void shutdown(){}
#endif
}
