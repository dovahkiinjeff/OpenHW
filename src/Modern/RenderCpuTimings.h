#ifndef HW_RENDER_CPU_TIMINGS_H
#define HW_RENDER_CPU_TIMINGS_H

#include "DiagnosticPolicy.h"

#if HW_ENABLE_DIAGNOSTICS && defined(_WIN32) && defined(HW_ENABLE_D3D12_BACKEND)
#define HW_RENDER_CPU_PHASES(X) \
    X(FrameSetup) \
    X(LegacyFrame) \
    X(Regions) \
    X(WorldSetup) \
    X(WorldObjects) \
    X(ShipSetup) \
    X(ShipPose) \
    X(ShipHulls) \
    X(ShipEffects) \
    X(ProjectileEffects) \
    X(MeshDxr) \
    X(ShadowMeshDxr) \
    X(OffscreenShadowScan) \
    X(WorldFinish) \
    X(D3D12Setup) \
    X(RasterReplay) \
    X(RayWorkerWait) \
    X(AudioWorkerWait) \
    X(PostWorkerWait) \
    X(SubmitSetup)

typedef enum HWRenderCpuPhase
{
#define HW_RENDER_CPU_ENUM(name) HWRenderCpu##name,
    HW_RENDER_CPU_PHASES(HW_RENDER_CPU_ENUM)
#undef HW_RENDER_CPU_ENUM
    HWRenderCpuPhaseCount
} HWRenderCpuPhase;

#ifdef __cplusplus
extern "C" {
#endif
HWRenderCpuPhase hwRenderCpuSwitch(HWRenderCpuPhase next);
#ifdef __cplusplus
}
#endif

#define HW_RENDER_CPU_SET(phase) ((void)hwRenderCpuSwitch(phase))
#define HW_RENDER_CPU_BEGIN(saved, phase) const HWRenderCpuPhase saved = hwRenderCpuSwitch(phase)
#define HW_RENDER_CPU_END(saved) ((void)hwRenderCpuSwitch(saved))
#else
#define HW_RENDER_CPU_SET(phase) ((void)0)
#define HW_RENDER_CPU_BEGIN(saved, phase) ((void)0)
#define HW_RENDER_CPU_END(saved) ((void)0)
#endif

#endif
