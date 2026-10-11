/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file VulkanRhiLoader.cpp
/// @brief volk 与 VMA 的实现，以及 Vulkan 后端共用的小工具
/// @details volk 按头文件方式用：Conan 包里的 volk.lib 不链接，实现在这里编一份。本文件不包含 windows.h
///          （volk.c 自己声明 LoadLibraryA 等几个函数）

#define VOLK_IMPLEMENTATION
#define VMA_IMPLEMENTATION

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4100 4127 4189 4244 4267 4324 4505)
#endif
#include "VulkanRhiCommon.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

const char* vulkanResultName(VkResult result)
{
    switch (result)
    {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_INCOMPLETE: return "VK_INCOMPLETE";
    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
    case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
    case VK_ERROR_OUT_OF_POOL_MEMORY: return "VK_ERROR_OUT_OF_POOL_MEMORY";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    default: break;
    }
    return "VkResult(其他)";
}

VkFormat vulkanFormat(RhiFormat format)
{
    switch (format)
    {
    case RhiFormat::R8Unorm: return VK_FORMAT_R8_UNORM;
    case RhiFormat::RGBA8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
    case RhiFormat::R32Float: return VK_FORMAT_R32_SFLOAT;
    case RhiFormat::RG32Float: return VK_FORMAT_R32G32_SFLOAT;
    case RhiFormat::RGBA32Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case RhiFormat::R32Uint: return VK_FORMAT_R32_UINT;
    case RhiFormat::RG32Uint: return VK_FORMAT_R32G32_UINT;
    case RhiFormat::RGBA32Uint: return VK_FORMAT_R32G32B32A32_UINT;
    case RhiFormat::Depth24Stencil8: return VK_FORMAT_D24_UNORM_S8_UINT;
    case RhiFormat::Depth32Float: return VK_FORMAT_D32_SFLOAT;
    case RhiFormat::Undefined: break;
    }
    return VK_FORMAT_UNDEFINED;
}

bool vulkanIsIntegerFormat(RhiFormat format)
{
    return format == RhiFormat::R32Uint || format == RhiFormat::RG32Uint || format == RhiFormat::RGBA32Uint;
}

VkSampleCountFlagBits vulkanSampleCount(std::uint32_t samples)
{
    switch (samples)
    {
    case 2: return VK_SAMPLE_COUNT_2_BIT;
    case 4: return VK_SAMPLE_COUNT_4_BIT;
    case 8: return VK_SAMPLE_COUNT_8_BIT;
    case 16: return VK_SAMPLE_COUNT_16_BIT;
    default: break;
    }
    return VK_SAMPLE_COUNT_1_BIT;
}

VkShaderStageFlags vulkanStages(RhiShaderStage stages)
{
    VkShaderStageFlags flags = 0;
    if (rhiAny(stages & RhiShaderStage::Vertex))
    {
        flags |= VK_SHADER_STAGE_VERTEX_BIT;
    }
    if (rhiAny(stages & RhiShaderStage::Fragment))
    {
        flags |= VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    return flags;
}
