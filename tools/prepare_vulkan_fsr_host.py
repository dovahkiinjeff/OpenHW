"""Prepare the pinned MIT FidelityFX 2.4 Vulkan WSI host with lifecycle fixes.

The signed SR/FG GPU providers remain untouched. Generated source stays in the
build directory; fail if SDK changes invalidate any of the reviewed patches.
"""
import pathlib
import sys

sdk, output = map(pathlib.Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
host = sdk / "framegeneration/fsr3/vk"


def replace_once(source, before, after):
    if source.count(before) != 1:
        raise RuntimeError(f"FidelityFX host patch no longer matches: {before!r}")
    return source.replace(before, after)


def function_range(source, signature):
    start = source.index(signature)
    begin = source.index("{", start)
    depth, end = 1, begin + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return start, end


for name in ("FrameInterpolationSwapchainVK", "FrameInterpolationSwapchainVK_Helpers",
             "FrameInterpolationSwapchainVK_UiComposition", "FrameInterpolationSwapchainVK_DebugPacing"):
    source = (host / (name + ".cpp")).read_text(encoding="utf-8-sig")
    if name == "FrameInterpolationSwapchainVK":
        # WSI never uses provider/backend creation. Avoid pulling the DLL's
        # private provider registry into the standalone host compilation.
        source = replace_once(source, '#include "../../../api/internal/ffx_backends.h"',
            'void releaseUiBlitGpuResources(const VkAllocationCallbacks*);\n'
            'void releaseDebugPacingGpuResources(const VkAllocationCallbacks*);')
        # The provider-only preallocation estimator depends on the private GPU
        # backend. Runtime memory accounting uses the host's virtual method.
        for signature in ("static FfxErrorCode addVkSwapchainImageUsage(",
                          "FfxErrorCode ffxFrameInterpolationSwapchainGetGpuMemoryUsageVKV2("):
            start, end = function_range(source, signature)
            source = source[:start] + source[end:]
        source = replace_once(source,
            '        res = createSemaphoreFormat(presentInfo.frameRenderedSemaphores[i], "AMD swapchain image semaphore %d", i);',
            '        vkDestroySemaphore(presentInfo.device, presentInfo.frameRenderedSemaphores[i], pAllocator);\n'
            '        res = createSemaphoreFormat(presentInfo.frameRenderedSemaphores[i], "AMD swapchain image semaphore %d", i);')
        source = replace_once(source, "    destroyImage(uiReplacementBuffer, pAllocator);\n}",
            "    destroyImage(uiReplacementBuffer, pAllocator);\n"
            "    releaseUiBlitGpuResources(pAllocator);\n"
            "    releaseDebugPacingGpuResources(pAllocator);\n}")
        # Present runs on the SDK pacing thread; statistics are read by the
        # game thread. Use the existing swapchain lock for both accesses.
        source = replace_once(source,
            "    LeaveCriticalSection(&pPresenter->swapchainCriticalSection);\n\n    ++(pPresenter->realPresentCount);",
            "    if (res == VK_SUCCESS || res == VK_SUBOPTIMAL_KHR) ++(pPresenter->realPresentCount);\n"
            "    LeaveCriticalSection(&pPresenter->swapchainCriticalSection);")
        source = replace_once(source, "    return presentInfo.realPresentCount;",
            "    EnterCriticalSection(&presentInfo.swapchainCriticalSection);\n"
            "    const uint64_t count = presentInfo.realPresentCount;\n"
            "    LeaveCriticalSection(&presentInfo.swapchainCriticalSection);\n"
            "    return count;")
    for label, release in (("uiComposition", "releaseUiBlitGpuResources"),
                           ("debugPacing", "releaseDebugPacingGpuResources")):
        if name.endswith("_UiComposition" if label == "uiComposition" else "_DebugPacing"):
            device = f"s_{label}Device"
            source = replace_once(source, f"void {release}(const VkAllocationCallbacks* pAllocator)\n{{",
                f"void {release}(const VkAllocationCallbacks* pAllocator)\n{{\n    if (!{device}) return;")
            source = replace_once(source,
                f"        else\n        {{\n            {device} = device;\n        }}",
                f"        {device} = device;")
            # Reset device ownership after releasing every cached object.
            start = source.index(f"void {release}(")
            end = source.index("\n}\n", start)
            source = source[:end] + f"\n    {device} = VK_NULL_HANDLE;" + source[end:]
            if label == "debugPacing":
                source = replace_once(source,
                    "    vkFreeMemory(s_debugPacingDevice, s_debugPacingUniformBufferMemory, pAllocator);",
                    "    vkFreeMemory(s_debugPacingDevice, s_debugPacingUniformBufferMemory, pAllocator);\n"
                    "    s_debugPacingUniformBuffer = VK_NULL_HANDLE;\n"
                    "    s_debugPacingUniformBufferMemory = VK_NULL_HANDLE;")
    (output / (name + ".cpp")).write_text(source, encoding="utf-8")

# Keep the SDK's exact public handle and format conversions, without compiling
# the unrelated shader backend or binding its GPU entry points into the game.
backend = (sdk / "backend/vk/ffx_vk.cpp").read_text(encoding="utf-8-sig")
functions = []
for signature in ("FfxCommandList ffxGetCommandListVK(", "FfxApiResource ffxGetResourceVK(",
                  "VkFormat ffxGetVkFormatFromSurfaceFormat(", "FfxApiSurfaceFormat ffxGetSurfaceFormatVK(",
                  "VkAccessFlags getVKAccessFlagsFromResourceState(",
                  "VkImageLayout getVKImageLayoutFromResourceState(",
                  "VkPipelineStageFlags getVKPipelineStageFlagsFromResourceState("):
    start, end = function_range(backend, signature)
    functions.append(backend[start:end])
license_header = backend[:backend.index("#include")]
(output / "FidelityFXHostConversions.cpp").write_text(
    license_header + '#include "ffx_vk.h"\n#include "ffx_assert.h"\n' + "\n\n".join(functions), encoding="utf-8")
