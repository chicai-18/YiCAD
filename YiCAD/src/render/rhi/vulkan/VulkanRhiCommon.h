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

/// @file VulkanRhiCommon.h
/// @brief Vulkan 后端共用的包含与小工具（RENDER_PLAN.md 第 4.7.5 节）
/// @details 函数经 volk 装入（VK_NO_PROTOTYPES），链接期不依赖 vulkan-1.dll；内存由 VMA 分配，
///          VMA 的 Vulkan 函数经 vkGetInstanceProcAddr/vkGetDeviceProcAddr 动态取得。
///          volk 与 VMA 的实现都编在 VulkanRhiLoader.cpp 里

#ifndef VULKANRHICOMMON_H
#define VULKANRHICOMMON_H

#include <volk.h>

#ifndef VMA_STATIC_VULKAN_FUNCTIONS
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#endif
#ifndef VMA_DYNAMIC_VULKAN_FUNCTIONS
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#endif
#include <vk_mem_alloc.h>

#include <string>

#include "RhiTypes.h"

/// @brief Vulkan 结果码的名字（日志用）
const char* vulkanResultName(VkResult result);

/// @brief RHI 格式到 Vulkan 格式；深度模板格式按设备支持另行换算（VulkanRhiDevice::depthFormat）
VkFormat vulkanFormat(RhiFormat format);

/// @brief 格式是否整数格式（清除值按整数给出，解析按第 0 个样本）
bool vulkanIsIntegerFormat(RhiFormat format);

/// @brief 采样数到 Vulkan 的位
VkSampleCountFlagBits vulkanSampleCount(std::uint32_t samples);

/// @brief 着色器阶段到 Vulkan 的位
VkShaderStageFlags vulkanStages(RhiShaderStage stages);

#endif // VULKANRHICOMMON_H
