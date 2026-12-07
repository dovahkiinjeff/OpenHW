#pragma once
// Streamline's import library exports Vulkan function symbols. Keep volk's
// function-pointer variables distinct so the linker cannot bind a data load
// to one of those function thunks when both native backends share an EXE.
#include "VulkanDispatchSymbols.h"
#include <volk.h>
