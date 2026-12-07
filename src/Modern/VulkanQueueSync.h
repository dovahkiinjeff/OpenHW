#pragma once
#include "VulkanDispatch.h"
#include <mutex>

// The AMD pacing thread and game share device-idle operations. A timeline
// semaphore completing does not imply its host vkQueuePresentKHR call returned.
// Synchronize all host queue operations in both the renderer and WSI library.
inline std::recursive_mutex &hwVulkanQueueMutex() {static std::recursive_mutex mutex;return mutex;}
inline VkResult hwVulkanQueueSubmit(VkQueue queue,uint32_t count,const VkSubmitInfo *submits,VkFence fence) {
    std::lock_guard<std::recursive_mutex> lock(hwVulkanQueueMutex());return vkQueueSubmit(queue,count,submits,fence);
}
inline VkResult hwVulkanQueuePresentKHR(VkQueue queue,const VkPresentInfoKHR *info) {
    std::lock_guard<std::recursive_mutex> lock(hwVulkanQueueMutex());return vkQueuePresentKHR(queue,info);
}
inline VkResult hwVulkanQueueWaitIdle(VkQueue queue) {
    std::lock_guard<std::recursive_mutex> lock(hwVulkanQueueMutex());return vkQueueWaitIdle(queue);
}
inline VkResult hwVulkanDeviceWaitIdle(VkDevice device) {
    std::lock_guard<std::recursive_mutex> lock(hwVulkanQueueMutex());return vkDeviceWaitIdle(device);
}
#undef vkQueueSubmit
#undef vkQueuePresentKHR
#undef vkQueueWaitIdle
#undef vkDeviceWaitIdle
#define vkQueueSubmit hwVulkanQueueSubmit
#define vkQueuePresentKHR hwVulkanQueuePresentKHR
#define vkQueueWaitIdle hwVulkanQueueWaitIdle
#define vkDeviceWaitIdle hwVulkanDeviceWaitIdle
