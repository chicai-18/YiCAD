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

/// @file VulkanRhiDevice.cpp
/// @brief RHI 的 Vulkan 1.3 实现：设备

#include "VulkanRhiDevice.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "RhiFrameStats.h"
#include "VulkanRhiCommandList.h"
#include "VulkanRhiResources.h"
#include "VulkanRhiSurface.h"
#include "YiCadLog.h"

#define RHI_ERROR YICAD_LOG(yicad::log::render(), yicad::LogLevel::Error) << "RHI（Vulkan）："

namespace
{
/// @brief 暂存环形缓冲里每段的对齐（缓冲复制与缓冲到图像的复制都满足）
constexpr std::size_t kUploadAlignment = 256;
/// @brief 等 fence 时每次的超时（纳秒）
constexpr std::uint64_t kFenceTimeout = 1'000'000'000;
constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

std::size_t alignUp(std::size_t value, std::size_t alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}

std::string versionString(std::uint32_t version)
{
    return std::to_string(VK_API_VERSION_MAJOR(version)) + "." + std::to_string(VK_API_VERSION_MINOR(version)) + "."
           + std::to_string(VK_API_VERSION_PATCH(version));
}

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::uint32_t highestSampleCount(VkSampleCountFlags flags)
{
    for (std::uint32_t samples = 64; samples > 1; samples >>= 1)
    {
        if (flags & samples)
        {
            return samples;
        }
    }
    return 1;
}

bool isTexelBufferFormat(RhiFormat format)
{
    switch (format)
    {
    case RhiFormat::R8Unorm:
    case RhiFormat::RGBA8Unorm:
    case RhiFormat::R32Float:
    case RhiFormat::RG32Float:
    case RhiFormat::RGBA32Float:
    case RhiFormat::R32Uint:
    case RhiFormat::RG32Uint:
    case RhiFormat::RGBA32Uint:
        return true;
    default:
        return false;
    }
}

VkDescriptorType descriptorType(const RhiBindGroupLayoutEntry& entry)
{
    switch (entry.type)
    {
    case RhiBindingType::UniformBuffer:
        return entry.hasDynamicOffset ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    case RhiBindingType::StorageBuffer:
        return entry.hasDynamicOffset ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    case RhiBindingType::TexelBuffer:
        return VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
    case RhiBindingType::CombinedTextureSampler:
        return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
    return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
}

VkFormat vertexFormat(RhiVertexFormat format)
{
    switch (format)
    {
    case RhiVertexFormat::Float: return VK_FORMAT_R32_SFLOAT;
    case RhiVertexFormat::Float2: return VK_FORMAT_R32G32_SFLOAT;
    case RhiVertexFormat::Float3: return VK_FORMAT_R32G32B32_SFLOAT;
    case RhiVertexFormat::Float4: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case RhiVertexFormat::Uint: return VK_FORMAT_R32_UINT;
    case RhiVertexFormat::Uint2: return VK_FORMAT_R32G32_UINT;
    case RhiVertexFormat::Uint4: return VK_FORMAT_R32G32B32A32_UINT;
    case RhiVertexFormat::Sint: return VK_FORMAT_R32_SINT;
    case RhiVertexFormat::UByte4Norm: return VK_FORMAT_R8G8B8A8_UNORM;
    }
    return VK_FORMAT_R32_SFLOAT;
}

VkPrimitiveTopology topology(RhiPrimitiveTopology value)
{
    switch (value)
    {
    case RhiPrimitiveTopology::PointList: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case RhiPrimitiveTopology::LineList: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case RhiPrimitiveTopology::LineStrip: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case RhiPrimitiveTopology::TriangleList: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case RhiPrimitiveTopology::TriangleStrip: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    }
    return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

VkCompareOp compareOp(RhiCompareOp op)
{
    switch (op)
    {
    case RhiCompareOp::Never: return VK_COMPARE_OP_NEVER;
    case RhiCompareOp::Less: return VK_COMPARE_OP_LESS;
    case RhiCompareOp::Equal: return VK_COMPARE_OP_EQUAL;
    case RhiCompareOp::LessOrEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
    case RhiCompareOp::Greater: return VK_COMPARE_OP_GREATER;
    case RhiCompareOp::NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
    case RhiCompareOp::GreaterOrEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
    case RhiCompareOp::Always: return VK_COMPARE_OP_ALWAYS;
    }
    return VK_COMPARE_OP_LESS;
}

VkBlendFactor blendFactor(RhiBlendFactor factor)
{
    switch (factor)
    {
    case RhiBlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
    case RhiBlendFactor::One: return VK_BLEND_FACTOR_ONE;
    case RhiBlendFactor::SrcColor: return VK_BLEND_FACTOR_SRC_COLOR;
    case RhiBlendFactor::OneMinusSrcColor: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case RhiBlendFactor::DstColor: return VK_BLEND_FACTOR_DST_COLOR;
    case RhiBlendFactor::OneMinusDstColor: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case RhiBlendFactor::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
    case RhiBlendFactor::OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case RhiBlendFactor::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
    case RhiBlendFactor::OneMinusDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    }
    return VK_BLEND_FACTOR_ONE;
}

VkBlendOp blendOp(RhiBlendOp op)
{
    switch (op)
    {
    case RhiBlendOp::Add: return VK_BLEND_OP_ADD;
    case RhiBlendOp::Subtract: return VK_BLEND_OP_SUBTRACT;
    case RhiBlendOp::ReverseSubtract: return VK_BLEND_OP_REVERSE_SUBTRACT;
    case RhiBlendOp::Min: return VK_BLEND_OP_MIN;
    case RhiBlendOp::Max: return VK_BLEND_OP_MAX;
    }
    return VK_BLEND_OP_ADD;
}

VkSamplerAddressMode addressMode(RhiAddressMode mode)
{
    switch (mode)
    {
    case RhiAddressMode::Repeat: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case RhiAddressMode::MirroredRepeat: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case RhiAddressMode::ClampToEdge: break;
    }
    return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
}

const char* typeName(RhiBindingType type)
{
    switch (type)
    {
    case RhiBindingType::UniformBuffer: return "常量缓冲";
    case RhiBindingType::StorageBuffer: return "存储缓冲";
    case RhiBindingType::TexelBuffer: return "纹素缓冲";
    case RhiBindingType::CombinedTextureSampler: return "纹理采样器";
    }
    return "?";
}

/// @brief ICD 接口的协商函数（vk_icd.h，不在 Vulkan 头文件里）
using NegotiateIcdVersion = VkResult(VKAPI_PTR*)(std::uint32_t*);
/// @brief Win32 呈现支持的查询（vulkan_win32.h；volk 编译时没有开 Win32 平台，按名字取）
using Win32PresentationSupport = VkBool32(VKAPI_PTR*)(VkPhysicalDevice, std::uint32_t);
}  // namespace

// ---------------------------------------------------------------------------
// 暂存环形缓冲
// ---------------------------------------------------------------------------

/// @brief 上传用的暂存环形缓冲：持久映射，按帧分配区段，区段在用它的帧完成后回收
/// @details 区段标的是"复制它的那一帧"：upload() 发生时复制记在下一次开始的帧里，序号是当前序号加 1。
///          要用的区段还在没完成的帧手里时先等那一帧；连还没开始的那一帧自己的数据都放不下时返回 npos，设备扩容
class VulkanRhiStagingRing
{
public:
    VulkanRhiStagingRing(VulkanRhiDevice& device, std::size_t capacity)
        : m_device(device)
        , m_capacity(capacity)
    {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = capacity;
        info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        VmaAllocationCreateInfo alloc{};
        alloc.usage = VMA_MEMORY_USAGE_AUTO;
        alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo result{};
        if (vmaCreateBuffer(device.allocator(), &info, &alloc, &m_buffer, &m_allocation, &result) == VK_SUCCESS)
        {
            m_mapped = static_cast<std::byte*>(result.pMappedData);
            device.setObjectName(VK_OBJECT_TYPE_BUFFER, reinterpret_cast<std::uint64_t>(m_buffer), "RHI upload ring");
        }
    }

    ~VulkanRhiStagingRing()
    {
        if (m_buffer != VK_NULL_HANDLE)
        {
            vmaDestroyBuffer(m_device.allocator(), m_buffer, m_allocation);
        }
    }

    bool isValid() const { return m_mapped != nullptr; }
    VkBuffer buffer() const { return m_buffer; }
    std::size_t capacity() const { return m_capacity; }

    /// @brief 写入一段数据，返回偏移；放不下时返回 npos
    std::size_t write(std::span<const std::byte> data, std::uint64_t serial)
    {
        std::size_t offset = 0;
        if (!allocate(data.size(), serial, offset))
        {
            return std::numeric_limits<std::size_t>::max();
        }
        std::memcpy(m_mapped + offset, data.data(), data.size());
        vmaFlushAllocation(m_device.allocator(), m_allocation, offset, data.size());
        return offset;
    }

private:
    struct Region
    {
        std::size_t begin = 0;
        std::size_t end = 0;
        std::uint64_t serial = 0;
    };

    bool allocate(std::size_t size, std::uint64_t serial, std::size_t& offset)
    {
        if (size > m_capacity)
        {
            return false;
        }
        for (;;)
        {
            const std::uint64_t completed = m_device.completedSerial();
            while (!m_regions.empty() && m_regions.front().serial <= completed)
            {
                m_regions.pop_front();
            }
            if (m_regions.empty())
            {
                m_head = 0;
            }
            std::size_t position = alignUp(m_head, kUploadAlignment);
            bool fits = false;
            if (m_regions.empty())
            {
                fits = position + size <= m_capacity;
            }
            else
            {
                const std::size_t tail = m_regions.front().begin;
                if (m_head > tail)
                {
                    if (position + size <= m_capacity)
                    {
                        fits = true;
                    }
                    else
                    {
                        position = 0;
                        fits = size <= tail;
                    }
                }
                else
                {
                    fits = position + size <= tail;
                }
            }
            if (fits)
            {
                m_regions.push_back({position, position + size, serial});
                m_head = position + size;
                offset = position;
                return true;
            }
            // 最早的区段属于还没提交的帧（下一帧，或正在录制的这一帧）：等不到，扩容
            const std::uint64_t oldest = m_regions.front().serial;
            if (oldest > m_device.submittedSerial() || m_device.isDeviceLost())
            {
                return false;
            }
            m_device.waitForFrame(oldest);
        }
    }

    VulkanRhiDevice& m_device;
    std::size_t m_capacity = 0;
    VkBuffer m_buffer = VK_NULL_HANDLE;
    VmaAllocation m_allocation = VK_NULL_HANDLE;
    std::byte* m_mapped = nullptr;
    std::size_t m_head = 0;
    std::deque<Region> m_regions;
};

// ---------------------------------------------------------------------------
// 调试输出
// ---------------------------------------------------------------------------

VkBool32 VKAPI_PTR vulkanDebugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                      VkDebugUtilsMessageTypeFlagsEXT /*types*/,
                                      const VkDebugUtilsMessengerCallbackDataEXT* data, void* user)
{
    auto* device = static_cast<VulkanRhiDevice*>(user);
    yicad::LogLevel level = yicad::LogLevel::Debug;
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    {
        ++device->m_debugErrorCount;
        level = yicad::LogLevel::Warning;
    }
    else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        level = yicad::LogLevel::Info;
    }
    YICAD_LOG(yicad::log::render(), level) << "Vulkan 验证层：" << (data && data->pMessage ? data->pMessage : "");
    return VK_FALSE;
}

// ---------------------------------------------------------------------------
// 创建与销毁
// ---------------------------------------------------------------------------

std::unique_ptr<VulkanRhiDevice> VulkanRhiDevice::create(const Options& options, std::string* error)
{
    std::unique_ptr<VulkanRhiDevice> device(new VulkanRhiDevice(options));
    std::string reason;
    if (!device->initialize(reason))
    {
        YICAD_LOG(yicad::log::render(), yicad::LogLevel::Warning) << "建不成 Vulkan 设备：" << reason;
        if (error)
        {
            *error = reason;
        }
        return nullptr;
    }
    return device;
}

VulkanRhiDevice::VulkanRhiDevice(const Options& options)
    : m_options(options)
    , m_link(std::make_shared<Link>())
{
    m_link->device = this;
}

bool VulkanRhiDevice::initialize(std::string& error)
{
    if (!createInstance(error) || !pickPhysicalDevice(error) || !createDevice(error))
    {
        return false;
    }
    queryCaps();

    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo allocatorInfo{};
    allocatorInfo.vulkanApiVersion = VK_API_VERSION_1_3;
    allocatorInfo.physicalDevice = m_physicalDevice;
    allocatorInfo.device = m_device;
    allocatorInfo.instance = m_instance;
    allocatorInfo.pVulkanFunctions = &functions;
    if (vmaCreateAllocator(&allocatorInfo, &m_allocator) != VK_SUCCESS)
    {
        error = "VMA 初始化失败";
        return false;
    }

    for (FrameSlot& slot : m_slots)
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = m_queueFamily;
        VkCommandBufferAllocateInfo allocInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount = 1;
        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (m_vk.vkCreateCommandPool(m_device, &poolInfo, nullptr, &slot.pool) != VK_SUCCESS)
        {
            error = "建不成命令池";
            return false;
        }
        allocInfo.commandPool = slot.pool;
        if (m_vk.vkAllocateCommandBuffers(m_device, &allocInfo, &slot.commands) != VK_SUCCESS
            || m_vk.vkCreateFence(m_device, &fenceInfo, nullptr, &slot.fence) != VK_SUCCESS
            || m_vk.vkCreateSemaphore(m_device, &semaphoreInfo, nullptr, &slot.imageAcquired) != VK_SUCCESS)
        {
            error = "建不成命令缓冲或同步对象";
            return false;
        }
    }

    // 管线里不用的组（例如场景底图贴图程序的第 1、2 组）用空的描述符集布局占位
    VkDescriptorSetLayoutCreateInfo emptyInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    if (m_vk.vkCreateDescriptorSetLayout(m_device, &emptyInfo, nullptr, &m_emptySetLayout) != VK_SUCCESS)
    {
        error = "建不成空的描述符集布局";
        return false;
    }
    loadPipelineCache();
    m_stagingRing = std::make_shared<VulkanRhiStagingRing>(*this, m_options.uploadRingSize);
    if (!m_stagingRing->isValid())
    {
        error = "建不成上传暂存缓冲";
        return false;
    }
    m_commandList = std::make_unique<VulkanRhiCommandList>(*this);
    return true;
}

bool VulkanRhiDevice::createInstance(std::string& error)
{
    if (!m_options.icdLibrary.empty())
    {
#ifdef _WIN32
        // 直接装入驱动（测试的 lavapipe）：它依赖的 DLL 从同一目录找
        const std::wstring path = m_options.icdLibrary.wstring();
        HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!module)
        {
            error = "装不进 Vulkan 驱动（LoadLibraryEx 错误码 " + std::to_string(GetLastError()) + "）";
            return false;
        }
        m_icdModule = module;
        auto negotiate = reinterpret_cast<NegotiateIcdVersion>(
            reinterpret_cast<void*>(GetProcAddress(module, "vk_icdNegotiateLoaderICDInterfaceVersion")));
        if (negotiate)
        {
            std::uint32_t version = 7;
            negotiate(&version);
        }
        auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
            reinterpret_cast<void*>(GetProcAddress(module, "vk_icdGetInstanceProcAddr")));
        if (!getProc)
        {
            error = "驱动没有导出 vk_icdGetInstanceProcAddr";
            return false;
        }
        volkInitializeCustom(getProc);
#else
        error = "直接装入驱动只支持 Windows";
        return false;
#endif
    }
    else if (volkInitialize() != VK_SUCCESS)
    {
        error = "没有 Vulkan 运行时（vulkan-1.dll，随显卡驱动安装）";
        return false;
    }

    const std::uint32_t instanceVersion = volkGetInstanceVersion();
    if (instanceVersion < VK_API_VERSION_1_3)
    {
        error = "Vulkan 运行时版本 " + versionString(instanceVersion) + " 低于 1.3";
        return false;
    }

    std::uint32_t count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> available(count);
    vkEnumerateInstanceExtensionProperties(nullptr, &count, available.data());
    const auto hasExtension = [&](const char* name)
    {
        return std::any_of(available.begin(), available.end(),
                           [name](const VkExtensionProperties& p) { return std::strcmp(p.extensionName, name) == 0; });
    };

    std::vector<const char*> extensions;
    std::vector<const char*> layers;
    if (hasExtension(VK_KHR_SURFACE_EXTENSION_NAME) && hasExtension("VK_KHR_win32_surface"))
    {
        extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
        extensions.push_back("VK_KHR_win32_surface");
    }
    bool debugUtils = false;
    if (m_options.validation && m_icdModule == nullptr)
    {
        std::uint32_t layerCount = 0;
        vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
        std::vector<VkLayerProperties> layerProps(layerCount);
        vkEnumerateInstanceLayerProperties(&layerCount, layerProps.data());
        const bool hasLayer = std::any_of(layerProps.begin(), layerProps.end(), [](const VkLayerProperties& p)
                                          { return std::strcmp(p.layerName, kValidationLayer) == 0; });
        if (hasLayer)
        {
            layers.push_back(kValidationLayer);
            // 验证层自己带 VK_EXT_debug_utils
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            debugUtils = true;
        }
        else
        {
            YICAD_LOG(yicad::log::render(), yicad::LogLevel::Info) << "没有装 Vulkan 验证层，验证不开";
        }
    }

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "YiCAD";
    app.pEngineName = "YiCAD GS";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = static_cast<std::uint32_t>(layers.size());
    info.ppEnabledLayerNames = layers.data();
    const VkResult result = vkCreateInstance(&info, nullptr, &m_instance);
    if (result != VK_SUCCESS)
    {
        error = std::string("vkCreateInstance 失败：") + vulkanResultName(result);
        return false;
    }
    // 实例级函数用 volk 的全局指针；设备级函数另按设备取表（createDevice）
    volkLoadInstanceOnly(m_instance);

    if (debugUtils && vkCreateDebugUtilsMessengerEXT)
    {
        VkDebugUtilsMessengerCreateInfoEXT messenger{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT
                                    | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
                                | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
                                | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        messenger.pfnUserCallback = &vulkanDebugCallback;
        messenger.pUserData = this;
        vkCreateDebugUtilsMessengerEXT(m_instance, &messenger, nullptr, &m_debugMessenger);
    }
    return true;
}

bool VulkanRhiDevice::pickPhysicalDevice(std::string& error)
{
    std::uint32_t count = 0;
    vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(m_instance, &count, devices.data());
    if (devices.empty())
    {
        error = "没有支持 Vulkan 的显卡";
        return false;
    }

    const auto presentationSupport = reinterpret_cast<Win32PresentationSupport>(
        reinterpret_cast<void*>(vkGetInstanceProcAddr(m_instance, "vkGetPhysicalDeviceWin32PresentationSupportKHR")));
    const std::string wantedName = lower(m_options.deviceName);

    std::vector<std::string> rejected;
    int bestScore = -1;
    for (VkPhysicalDevice candidate : devices)
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(candidate, &props);
        const std::string name = props.deviceName;
        const auto reject = [&](const std::string& why) { rejected.push_back(name + "：" + why); };
        if (!wantedName.empty() && lower(name).find(wantedName) == std::string::npos)
        {
            continue;
        }
        if (props.apiVersion < VK_API_VERSION_1_3)
        {
            reject("只支持 Vulkan " + versionString(props.apiVersion));
            continue;
        }

        VkPhysicalDeviceVulkan13Features features13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features.pNext = &features13;
        vkGetPhysicalDeviceFeatures2(candidate, &features);
        if (!features13.dynamicRendering || !features13.synchronization2 || !features13.shaderTerminateInvocation)
        {
            reject("缺少 Vulkan 1.3 的动态渲染或 synchronization2");
            continue;
        }
        if (!features.features.multiDrawIndirect || !features.features.drawIndirectFirstInstance
            || !features.features.sampleRateShading)
        {
            reject("缺少多重间接绘制或按样本着色");
            continue;
        }

        std::uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());
        std::int64_t family = -1;
        for (std::uint32_t i = 0; i < familyCount; ++i)
        {
            if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
            {
                continue;
            }
            if (m_options.requirePresentation && (!presentationSupport || !presentationSupport(candidate, i)))
            {
                continue;
            }
            family = i;
            break;
        }
        if (family < 0)
        {
            reject(m_options.requirePresentation ? "没有能呈现到窗口的图形队列" : "没有图形队列");
            continue;
        }

        const auto formatSupports = [&](VkFormat format, VkFormatFeatureFlags wanted)
        {
            VkFormatProperties formatProps{};
            vkGetPhysicalDeviceFormatProperties(candidate, format, &formatProps);
            return (formatProps.optimalTilingFeatures & wanted) == wanted;
        };
        if (!formatSupports(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT
                                                          | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT
                                                          | VK_FORMAT_FEATURE_BLIT_SRC_BIT))
        {
            reject("RGBA8 不能作渲染目标");
            continue;
        }
        VkFormat depth = VK_FORMAT_UNDEFINED;
        for (VkFormat f : {VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT})
        {
            if (formatSupports(f, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
            {
                depth = f;
                break;
            }
        }
        if (depth == VK_FORMAT_UNDEFINED)
        {
            reject("没有深度模板格式");
            continue;
        }

        int score = 0;
        switch (props.deviceType)
        {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: score = 4; break;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: score = 3; break;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: score = 2; break;
        case VK_PHYSICAL_DEVICE_TYPE_CPU: score = 1; break;
        default: break;
        }
        if (score > bestScore)
        {
            bestScore = score;
            m_physicalDevice = candidate;
            m_properties = props;
            m_queueFamily = static_cast<std::uint32_t>(family);
            m_timestampValidBits = families[static_cast<std::size_t>(family)].timestampValidBits;
            m_depthStencilFormat = depth;
        }
    }
    if (m_physicalDevice == VK_NULL_HANDLE)
    {
        std::ostringstream message;
        message << "没有满足要求的显卡";
        if (!wantedName.empty())
        {
            message << "（指定了 " << m_options.deviceName << "）";
        }
        for (const std::string& r : rejected)
        {
            message << "；" << r;
        }
        error = message.str();
        return false;
    }
    return true;
}

bool VulkanRhiDevice::createDevice(std::string& error)
{
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueFamilyIndex = m_queueFamily;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkPhysicalDeviceVulkan13Features features13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    features13.dynamicRendering = VK_TRUE;
    features13.synchronization2 = VK_TRUE;
    features13.shaderTerminateInvocation = VK_TRUE;
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    features.pNext = &features13;
    features.features.multiDrawIndirect = VK_TRUE;
    features.features.drawIndirectFirstInstance = VK_TRUE;
    features.features.sampleRateShading = VK_TRUE;

    std::vector<const char*> extensions;
    std::uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(m_physicalDevice, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> available(count);
    vkEnumerateDeviceExtensionProperties(m_physicalDevice, nullptr, &count, available.data());
    const bool swapchain = std::any_of(available.begin(), available.end(), [](const VkExtensionProperties& p)
                                       { return std::strcmp(p.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0; });
    if (swapchain)
    {
        extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    else if (m_options.requirePresentation)
    {
        error = std::string(m_properties.deviceName) + " 没有交换链扩展";
        return false;
    }

    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.pNext = &features;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queueInfo;
    info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    const VkResult result = vkCreateDevice(m_physicalDevice, &info, nullptr, &m_device);
    if (result != VK_SUCCESS)
    {
        error = std::string("vkCreateDevice 失败：") + vulkanResultName(result);
        return false;
    }
    volkLoadDeviceTable(&m_vk, m_device);
    m_vk.vkGetDeviceQueue(m_device, m_queueFamily, 0, &m_queue);
    return true;
}

void VulkanRhiDevice::queryCaps()
{
    const VkPhysicalDeviceLimits& limits = m_properties.limits;
    m_caps.backend = "Vulkan";
    m_caps.apiVersion = versionString(m_properties.apiVersion);
    m_caps.renderer = m_properties.deviceName;
    VkPhysicalDeviceVulkan12Properties props12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props.pNext = &props12;
    vkGetPhysicalDeviceProperties2(m_physicalDevice, &props);
    m_caps.vendor = props12.driverName;
    if (props12.driverInfo[0] != '\0')
    {
        m_caps.apiVersion += std::string(" (") + props12.driverInfo + ")";
    }
    m_caps.shaderLanguage = RhiShaderLanguage::SpirV;
    m_caps.maxUniformBufferRange = limits.maxUniformBufferRange;
    m_caps.maxStorageBufferRange = limits.maxStorageBufferRange;
    m_caps.maxTexelBufferElements = limits.maxTexelBufferElements;
    m_caps.uniformBufferOffsetAlignment = std::max<std::size_t>(limits.minUniformBufferOffsetAlignment, 1);
    m_caps.storageBufferOffsetAlignment = std::max<std::size_t>(limits.minStorageBufferOffsetAlignment, 1);
    m_caps.texelBufferOffsetAlignment = std::max<std::size_t>(limits.minTexelBufferOffsetAlignment, 1);
    m_caps.maxTextureSize = limits.maxImageDimension2D;
    m_caps.maxColorSamples = highestSampleCount(limits.framebufferColorSampleCounts);
    m_caps.maxDepthSamples = highestSampleCount(limits.framebufferDepthSampleCounts);
    m_caps.maxVertexAttributes = limits.maxVertexInputAttributes;
    m_caps.maxVertexBuffers = limits.maxVertexInputBindings;
    m_caps.maxVertexUniformBuffers = limits.maxPerStageDescriptorUniformBuffers;
    m_caps.maxFragmentUniformBuffers = limits.maxPerStageDescriptorUniformBuffers;
    m_caps.maxVertexStorageBuffers = limits.maxPerStageDescriptorStorageBuffers;
    m_caps.maxFragmentStorageBuffers = limits.maxPerStageDescriptorStorageBuffers;
    m_caps.maxVertexTextures = limits.maxPerStageDescriptorSampledImages;
    m_caps.maxFragmentTextures = limits.maxPerStageDescriptorSampledImages;
    m_caps.persistentMapping = true;
    m_caps.timestampQueries = limits.timestampComputeAndGraphics && m_timestampValidBits > 0;
    // 与 GL 后端同一行序，见 clipSpaceCorrection()
    m_caps.framebufferOriginBottomLeft = true;
}

void VulkanRhiDevice::loadPipelineCache()
{
    std::vector<char> data;
    if (!m_options.pipelineCacheFile.empty())
    {
        std::ifstream stream(m_options.pipelineCacheFile, std::ios::binary);
        if (stream)
        {
            data.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        }
        // 文件头（VkPipelineCacheHeaderVersionOne）对不上本设备时不用：驱动换了、换了显卡
        VkPipelineCacheHeaderVersionOne header{};
        if (data.size() < sizeof(header))
        {
            data.clear();
        }
        else
        {
            std::memcpy(&header, data.data(), sizeof(header));
            if (header.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE
                || header.vendorID != m_properties.vendorID || header.deviceID != m_properties.deviceID
                || std::memcmp(header.pipelineCacheUUID, m_properties.pipelineCacheUUID, VK_UUID_SIZE) != 0)
            {
                data.clear();
            }
        }
    }
    VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = data.size();
    info.pInitialData = data.empty() ? nullptr : data.data();
    if (m_vk.vkCreatePipelineCache(m_device, &info, nullptr, &m_pipelineCache) != VK_SUCCESS)
    {
        m_pipelineCache = VK_NULL_HANDLE;
    }
}

void VulkanRhiDevice::savePipelineCache()
{
    if (m_pipelineCache == VK_NULL_HANDLE || m_options.pipelineCacheFile.empty() || m_deviceLost)
    {
        return;
    }
    std::size_t size = 0;
    if (m_vk.vkGetPipelineCacheData(m_device, m_pipelineCache, &size, nullptr) != VK_SUCCESS || size == 0)
    {
        return;
    }
    std::vector<char> data(size);
    if (m_vk.vkGetPipelineCacheData(m_device, m_pipelineCache, &size, data.data()) != VK_SUCCESS)
    {
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(m_options.pipelineCacheFile.parent_path(), ec);
    std::ofstream stream(m_options.pipelineCacheFile, std::ios::binary | std::ios::trunc);
    stream.write(data.data(), static_cast<std::streamsize>(size));
}

VulkanRhiDevice::~VulkanRhiDevice()
{
    if (m_inFrame)
    {
        RHI_ERROR << "设备销毁时还有帧没有结束";
    }
    if (m_device != VK_NULL_HANDLE)
    {
        if (!m_deviceLost)
        {
            m_vk.vkDeviceWaitIdle(m_device);
        }
        for (VulkanRhiWindowSurface* surface : std::vector<VulkanRhiWindowSurface*>(m_surfaces))
        {
            surface->releaseSwapchain();
        }
        m_pendingUploads.clear();
        m_completedSerial = std::numeric_limits<std::uint64_t>::max();
        releaseCompleted();
        m_stagingRing.reset();
    }

    // 之后才释放的句柄不再碰 Vulkan
    m_link->device = nullptr;
    if (m_liveResources != 0)
    {
        RHI_ERROR << "设备销毁时还有 " << m_liveResources << " 个资源没有释放";
    }
    m_commandList.reset();

    if (m_device != VK_NULL_HANDLE)
    {
        savePipelineCache();
        if (m_pipelineCache != VK_NULL_HANDLE)
        {
            m_vk.vkDestroyPipelineCache(m_device, m_pipelineCache, nullptr);
        }
        for (VkDescriptorPool pool : m_descriptorPools)
        {
            m_vk.vkDestroyDescriptorPool(m_device, pool, nullptr);
        }
        if (m_emptySetLayout != VK_NULL_HANDLE)
        {
            m_vk.vkDestroyDescriptorSetLayout(m_device, m_emptySetLayout, nullptr);
        }
        for (FrameSlot& slot : m_slots)
        {
            if (slot.fence != VK_NULL_HANDLE)
            {
                m_vk.vkDestroyFence(m_device, slot.fence, nullptr);
            }
            if (slot.imageAcquired != VK_NULL_HANDLE)
            {
                m_vk.vkDestroySemaphore(m_device, slot.imageAcquired, nullptr);
            }
            if (slot.pool != VK_NULL_HANDLE)
            {
                m_vk.vkDestroyCommandPool(m_device, slot.pool, nullptr);
            }
        }
        if (m_allocator != VK_NULL_HANDLE)
        {
            vmaDestroyAllocator(m_allocator);
        }
        m_vk.vkDestroyDevice(m_device, nullptr);
    }
    if (m_debugMessenger != VK_NULL_HANDLE)
    {
        vkDestroyDebugUtilsMessengerEXT(m_instance, m_debugMessenger, nullptr);
    }
    if (m_instance != VK_NULL_HANDLE)
    {
        vkDestroyInstance(m_instance, nullptr);
    }
#ifdef _WIN32
    if (m_icdModule)
    {
        FreeLibrary(static_cast<HMODULE>(m_icdModule));
    }
#endif
}

// ---------------------------------------------------------------------------
// 杂项
// ---------------------------------------------------------------------------

bool VulkanRhiDevice::check(VkResult result, const char* what)
{
    if (result == VK_SUCCESS)
    {
        return true;
    }
    RHI_ERROR << what << " 失败：" << vulkanResultName(result);
    if (result == VK_ERROR_DEVICE_LOST && !m_deviceLost)
    {
        m_deviceLost = true;
        RHI_ERROR << "GPU 设备已丢失，之后什么也画不出来";
        if (m_lostHandler)
        {
            m_lostHandler(std::string(m_properties.deviceName) + "：" + vulkanResultName(result));
        }
    }
    return false;
}

void VulkanRhiDevice::setObjectName(VkObjectType type, std::uint64_t handle, const std::string& name) const
{
    if (m_debugMessenger == VK_NULL_HANDLE || name.empty() || !vkSetDebugUtilsObjectNameEXT)
    {
        return;
    }
    VkDebugUtilsObjectNameInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT};
    info.objectType = type;
    info.objectHandle = handle;
    info.pObjectName = name.c_str();
    vkSetDebugUtilsObjectNameEXT(m_device, &info);
}

VkFormat VulkanRhiDevice::toVkFormat(RhiFormat format) const
{
    return format == RhiFormat::Depth24Stencil8 ? m_depthStencilFormat : vulkanFormat(format);
}

RhiDeviceDiagnostics VulkanRhiDevice::diagnostics() const
{
    RhiDeviceDiagnostics d;
    d.frameSerial = m_frameSerial;
    d.completedFrameSerial = m_completedSerial;
    d.pendingReleaseCount = m_releaseQueue.size();
    d.liveResourceCount = m_liveResources;
    d.debugErrorCount = m_debugErrorCount.load();
    d.uploadRingCapacity = m_stagingRing ? m_stagingRing->capacity() : 0;
    if (m_allocator != VK_NULL_HANDLE)
    {
        VmaTotalStatistics stats{};
        vmaCalculateStatistics(m_allocator, &stats);
        d.deviceMemoryBytes = static_cast<std::size_t>(stats.total.statistics.allocationBytes);
    }
    return d;
}

const glm::mat4& VulkanRhiDevice::clipSpaceCorrection() const
{
    // 只换深度（GL 的 -1..1 到 Vulkan 的 0..1）：z' = 0.5 z + 0.5 w。y 不取反：图像按 GL 的行序存（第 0 行是画面底部，
    // RhiCaps::framebufferOriginBottomLeft），多重采样的采样点相对画面的位置与 GL 后端相同，抗锯齿的边逐像素一致
    // （取反 y 时采样点上下镜像，斜边、圆周上的像素差一个样本）。视口、裁剪矩形与读回照 GL 后端换算，
    // 呈现时复制到交换链图像再上下翻过来
    static const glm::mat4 correction = []()
    {
        glm::mat4 m(1.0f);
        m[2][2] = 0.5f;
        m[3][2] = 0.5f;
        return m;
    }();
    return correction;
}

template <typename T>
std::shared_ptr<T> VulkanRhiDevice::adopt(T* resource)
{
    ++m_liveResources;
    std::shared_ptr<Link> link = m_link;
    return std::shared_ptr<T>(resource, [link](T* object)
    {
        if (link->device)
        {
            link->device->deferRelease(object);
        }
        else
        {
            object->abandon();
            delete object;
        }
    });
}

void VulkanRhiDevice::deferRelease(RhiResource* resource)
{
    m_releaseQueue.push_back({m_frameSerial, std::unique_ptr<RhiResource>(resource), nullptr});
}

void VulkanRhiDevice::dropPendingUploads(const void* target)
{
    std::erase_if(m_pendingUploads, [target](const PendingUpload& upload)
    {
        return upload.buffer == target || upload.texture == target;
    });
}

void VulkanRhiDevice::forgetSurface(VulkanRhiWindowSurface* surface)
{
    std::erase(m_surfaces, surface);
}

bool VulkanRhiDevice::allocateDescriptorSet(VkDescriptorSetLayout layout, VkDescriptorPool& pool, VkDescriptorSet& set)
{
    VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    info.descriptorSetCount = 1;
    info.pSetLayouts = &layout;
    if (!m_descriptorPools.empty())
    {
        info.descriptorPool = m_descriptorPools.back();
        if (m_vk.vkAllocateDescriptorSets(m_device, &info, &set) == VK_SUCCESS)
        {
            pool = info.descriptorPool;
            return true;
        }
        // 最近的池满了（或碎片）：先试别的池，都不行再建新的
        for (VkDescriptorPool candidate : m_descriptorPools)
        {
            info.descriptorPool = candidate;
            if (m_vk.vkAllocateDescriptorSets(m_device, &info, &set) == VK_SUCCESS)
            {
                pool = candidate;
                return true;
            }
        }
    }
    const VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1024},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 256},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 256},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 64},
        {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 4096},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1024},
    };
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 1024;
    poolInfo.poolSizeCount = static_cast<std::uint32_t>(std::size(sizes));
    poolInfo.pPoolSizes = sizes;
    VkDescriptorPool created = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreateDescriptorPool(m_device, &poolInfo, nullptr, &created), "vkCreateDescriptorPool"))
    {
        return false;
    }
    m_descriptorPools.push_back(created);
    info.descriptorPool = created;
    if (!check(m_vk.vkAllocateDescriptorSets(m_device, &info, &set), "vkAllocateDescriptorSets"))
    {
        return false;
    }
    pool = created;
    return true;
}

void VulkanRhiDevice::freeDescriptorSet(VkDescriptorPool pool, VkDescriptorSet set)
{
    m_vk.vkFreeDescriptorSets(m_device, pool, 1, &set);
}

// ---------------------------------------------------------------------------
// 资源
// ---------------------------------------------------------------------------

RhiBufferPtr VulkanRhiDevice::createBuffer(const RhiBufferDesc& desc)
{
    if (desc.size == 0 || desc.usage == RhiBufferUsage::None)
    {
        RHI_ERROR << "缓冲 " << desc.debugName << " 的大小或用途为空";
        return nullptr;
    }
    const bool readback = desc.memory == RhiMemory::Readback;
    VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (!readback)
    {
        // 内容只经复制写入（上传、GPU 上的搬移），都可作复制的源与目标
        usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    }
    if (rhiAny(desc.usage & RhiBufferUsage::Vertex))
    {
        usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    }
    if (rhiAny(desc.usage & RhiBufferUsage::Index))
    {
        usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    }
    if (rhiAny(desc.usage & RhiBufferUsage::Uniform))
    {
        usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    }
    if (rhiAny(desc.usage & RhiBufferUsage::Storage))
    {
        usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    }
    if (rhiAny(desc.usage & RhiBufferUsage::Texel))
    {
        usage |= VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT;
    }
    if (rhiAny(desc.usage & RhiBufferUsage::Indirect))
    {
        usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    }
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = desc.size;
    info.usage = usage;
    VmaAllocationCreateInfo alloc{};
    alloc.usage = readback ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (readback)
    {
        alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    }
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VmaAllocationInfo result{};
    if (!check(vmaCreateBuffer(m_allocator, &info, &alloc, &buffer, &allocation, &result), "vmaCreateBuffer"))
    {
        return nullptr;
    }
    setObjectName(VK_OBJECT_TYPE_BUFFER, reinterpret_cast<std::uint64_t>(buffer), desc.debugName);
    return adopt(new VulkanRhiBuffer(*this, desc, buffer, allocation, readback ? result.pMappedData : nullptr));
}

RhiTexturePtr VulkanRhiDevice::createTexture(const RhiTextureDesc& desc)
{
    const VkFormat format = toVkFormat(desc.format);
    if (desc.width == 0 || desc.height == 0 || desc.width > m_caps.maxTextureSize
        || desc.height > m_caps.maxTextureSize || format == VK_FORMAT_UNDEFINED)
    {
        RHI_ERROR << "纹理 " << desc.debugName << " 的尺寸或格式不对";
        return nullptr;
    }
    const std::uint32_t maxSamples = rhiIsDepthFormat(desc.format) ? m_caps.maxDepthSamples : m_caps.maxColorSamples;
    if (desc.sampleCount == 0 || desc.sampleCount > maxSamples
        || (desc.sampleCount > 1
            && (desc.mipLevels != 1 || rhiAny(desc.usage & (RhiTextureUsage::Sampled | RhiTextureUsage::CopySrc)))))
    {
        RHI_ERROR << "纹理 " << desc.debugName << " 的采样数不对（多重采样纹理只能作附件，经解析后使用）";
        return nullptr;
    }
    VkImageUsageFlags usage = 0;
    if (rhiAny(desc.usage & RhiTextureUsage::Sampled))
    {
        usage |= VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    }
    if (rhiAny(desc.usage & RhiTextureUsage::ColorTarget))
    {
        usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    }
    if (rhiAny(desc.usage & RhiTextureUsage::DepthStencil))
    {
        usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    }
    if (rhiAny(desc.usage & RhiTextureUsage::CopySrc))
    {
        usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    if (usage == 0)
    {
        RHI_ERROR << "纹理 " << desc.debugName << " 没有用途";
        return nullptr;
    }
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {desc.width, desc.height, 1};
    info.mipLevels = std::max(desc.mipLevels, 1u);
    info.arrayLayers = 1;
    info.samples = vulkanSampleCount(desc.sampleCount);
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    if (!check(vmaCreateImage(m_allocator, &info, &alloc, &image, &allocation, nullptr), "vmaCreateImage"))
    {
        return nullptr;
    }
    VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    viewInfo.image = image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = rhiIsDepthFormat(desc.format)
        ? (format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                          : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)
        : VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.levelCount = info.mipLevels;
    viewInfo.subresourceRange.layerCount = 1;
    VkImageView view = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreateImageView(m_device, &viewInfo, nullptr, &view), "vkCreateImageView"))
    {
        vmaDestroyImage(m_allocator, image, allocation);
        return nullptr;
    }
    setObjectName(VK_OBJECT_TYPE_IMAGE, reinterpret_cast<std::uint64_t>(image), desc.debugName);
    return adopt(new VulkanRhiTexture(*this, desc, format, image, allocation, view));
}

RhiSamplerPtr VulkanRhiDevice::createSampler(const RhiSamplerDesc& desc)
{
    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    info.magFilter = desc.magFilter == RhiFilter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.minFilter = desc.minFilter == RhiFilter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.mipmapMode = desc.mipmapMode == RhiMipmapMode::Linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                                                               : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = addressMode(desc.addressU);
    info.addressModeV = addressMode(desc.addressV);
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.minLod = 0.0f;
    // 不用 mipmap 时只取第 0 级（Vulkan 规范建议的写法：maxLod 0.25 配 NEAREST，等同 GL 的非 mipmap 过滤）
    info.maxLod = desc.mipmapMode == RhiMipmapMode::None ? 0.25f : VK_LOD_CLAMP_NONE;
    VkSampler sampler = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreateSampler(m_device, &info, nullptr, &sampler), "vkCreateSampler"))
    {
        return nullptr;
    }
    return adopt(new VulkanRhiSampler(*this, desc, sampler));
}

RhiShaderPtr VulkanRhiDevice::createShader(const RhiShaderDesc& desc)
{
    if ((desc.stage != RhiShaderStage::Vertex && desc.stage != RhiShaderStage::Fragment) || desc.code.size() < 20
        || desc.code.size() % 4 != 0)
    {
        RHI_ERROR << "着色器 " << desc.debugName << "：Vulkan 后端要单个阶段的 SPIR-V";
        return nullptr;
    }
    std::vector<std::uint32_t> words(desc.code.size() / 4);
    std::memcpy(words.data(), desc.code.data(), desc.code.size());
    std::vector<VulkanRhiShaderBinding> bindings;
    std::string error;
    if (!VulkanRhiShader::reflect(words, bindings, error))
    {
        RHI_ERROR << "着色器 " << desc.debugName << "：" << error;
        return nullptr;
    }
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = desc.code.size();
    info.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreateShaderModule(m_device, &info, nullptr, &module), "vkCreateShaderModule"))
    {
        return nullptr;
    }
    setObjectName(VK_OBJECT_TYPE_SHADER_MODULE, reinterpret_cast<std::uint64_t>(module), desc.debugName);
    return adopt(new VulkanRhiShader(*this, desc.stage, module, std::move(bindings)));
}

RhiBindGroupLayoutPtr VulkanRhiDevice::createBindGroupLayout(const RhiBindGroupLayoutDesc& desc)
{
    std::set<std::uint32_t> seen;
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (const RhiBindGroupLayoutEntry& entry : desc.entries)
    {
        if (!seen.insert(entry.binding).second)
        {
            RHI_ERROR << "绑定组布局 " << desc.debugName << " 的绑定号 " << entry.binding << " 重复";
            return nullptr;
        }
        if (entry.hasDynamicOffset && entry.type != RhiBindingType::UniformBuffer
            && entry.type != RhiBindingType::StorageBuffer)
        {
            RHI_ERROR << "绑定组布局 " << desc.debugName << "：只有常量缓冲与存储缓冲可以带动态偏移";
            return nullptr;
        }
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = entry.binding;
        binding.descriptorType = descriptorType(entry);
        binding.descriptorCount = 1;
        binding.stageFlags = vulkanStages(entry.stages);
        bindings.push_back(binding);
    }
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    info.bindingCount = static_cast<std::uint32_t>(bindings.size());
    info.pBindings = bindings.data();
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreateDescriptorSetLayout(m_device, &info, nullptr, &layout), "vkCreateDescriptorSetLayout"))
    {
        return nullptr;
    }
    return adopt(new VulkanRhiBindGroupLayout(*this, desc.entries, layout));
}

RhiBindGroupPtr VulkanRhiDevice::createBindGroup(const RhiBindGroupDesc& desc)
{
    if (!desc.layout)
    {
        RHI_ERROR << "绑定组 " << desc.debugName << " 没有布局";
        return nullptr;
    }
    const std::vector<RhiBindGroupLayoutEntry>& layoutEntries = desc.layout->entries();
    if (desc.entries.size() != layoutEntries.size())
    {
        RHI_ERROR << "绑定组 " << desc.debugName << " 的项数与布局不同";
        return nullptr;
    }

    std::vector<VkBufferView> views;
    const auto fail = [&](const std::string& message) -> RhiBindGroupPtr
    {
        for (VkBufferView view : views)
        {
            m_vk.vkDestroyBufferView(m_device, view, nullptr);
        }
        RHI_ERROR << "绑定组 " << desc.debugName << "：" << message;
        return nullptr;
    };

    // 先全部检查、建好纹素缓冲的视图，再分配描述符集写入
    std::vector<VkDescriptorBufferInfo> bufferInfos(layoutEntries.size());
    std::vector<VkDescriptorImageInfo> imageInfos(layoutEntries.size());
    std::vector<VkBufferView> texelViews(layoutEntries.size(), VK_NULL_HANDLE);
    std::vector<VkWriteDescriptorSet> writes;
    for (std::size_t i = 0; i < layoutEntries.size(); ++i)
    {
        const RhiBindGroupLayoutEntry& layoutEntry = layoutEntries[i];
        const auto it = std::find_if(desc.entries.begin(), desc.entries.end(),
            [&](const RhiBindGroupEntry& entry) { return entry.binding == layoutEntry.binding; });
        const std::string where = "绑定 " + std::to_string(layoutEntry.binding);
        if (it == desc.entries.end())
        {
            return fail(where + " 没有给出");
        }
        const RhiBindGroupEntry& entry = *it;
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstBinding = layoutEntry.binding;
        write.descriptorCount = 1;
        write.descriptorType = descriptorType(layoutEntry);

        if (layoutEntry.type == RhiBindingType::CombinedTextureSampler)
        {
            if (!entry.texture || !entry.sampler)
            {
                return fail(where + " 要纹理与采样器");
            }
            const auto& texture = static_cast<const VulkanRhiTexture&>(*entry.texture);
            if (!rhiAny(texture.desc().usage & RhiTextureUsage::Sampled) || texture.sampleCount() != 1)
            {
                return fail(where + " 的纹理要有 Sampled 用途且是单采样");
            }
            imageInfos[i].imageView = texture.view();
            imageInfos[i].sampler = static_cast<const VulkanRhiSampler&>(*entry.sampler).handle();
            imageInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            write.pImageInfo = &imageInfos[i];
            writes.push_back(write);
            continue;
        }

        if (!entry.buffer)
        {
            return fail(where + " 要缓冲");
        }
        const auto& buffer = static_cast<const VulkanRhiBuffer&>(*entry.buffer);
        const std::size_t size = entry.size != 0 ? entry.size
                                 : (entry.offset < buffer.size() ? buffer.size() - entry.offset : 0);
        if (size == 0 || entry.offset + size > buffer.size())
        {
            return fail(where + " 的范围超出缓冲");
        }
        if (layoutEntry.hasDynamicOffset && entry.size == 0)
        {
            return fail(where + " 带动态偏移，要给出大小");
        }
        std::size_t alignment = 1;
        RhiBufferUsage usage = RhiBufferUsage::None;
        std::size_t maxRange = std::numeric_limits<std::size_t>::max();
        switch (layoutEntry.type)
        {
        case RhiBindingType::UniformBuffer:
            alignment = m_caps.uniformBufferOffsetAlignment;
            usage = RhiBufferUsage::Uniform;
            maxRange = m_caps.maxUniformBufferRange;
            break;
        case RhiBindingType::StorageBuffer:
            alignment = m_caps.storageBufferOffsetAlignment;
            usage = RhiBufferUsage::Storage;
            maxRange = m_caps.maxStorageBufferRange;
            break;
        case RhiBindingType::TexelBuffer:
            alignment = m_caps.texelBufferOffsetAlignment;
            usage = RhiBufferUsage::Texel;
            break;
        case RhiBindingType::CombinedTextureSampler:
            break;
        }
        if (!rhiAny(buffer.desc().usage & usage))
        {
            return fail(where + " 的缓冲没有对应的用途");
        }
        if (entry.offset % alignment != 0)
        {
            return fail(where + " 的偏移没有按 " + std::to_string(alignment) + " 对齐");
        }
        if (size > maxRange)
        {
            return fail(where + " 的大小超过设备上限");
        }

        if (layoutEntry.type == RhiBindingType::TexelBuffer)
        {
            const std::uint32_t texelSize = rhiFormatSize(entry.texelFormat);
            if (!isTexelBufferFormat(entry.texelFormat) || size % texelSize != 0
                || size / texelSize > m_caps.maxTexelBufferElements)
            {
                return fail(where + " 的纹素格式或大小不对");
            }
            VkBufferViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO};
            viewInfo.buffer = buffer.handle();
            viewInfo.format = vulkanFormat(entry.texelFormat);
            viewInfo.offset = entry.offset;
            viewInfo.range = size;
            VkBufferView view = VK_NULL_HANDLE;
            if (!check(m_vk.vkCreateBufferView(m_device, &viewInfo, nullptr, &view), "vkCreateBufferView"))
            {
                return fail(where + " 建不成纹素缓冲视图");
            }
            views.push_back(view);
            texelViews[i] = view;
            write.pTexelBufferView = &texelViews[i];
        }
        else
        {
            bufferInfos[i].buffer = buffer.handle();
            bufferInfos[i].offset = entry.offset;
            bufferInfos[i].range = size;
            write.pBufferInfo = &bufferInfos[i];
        }
        writes.push_back(write);
    }

    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (!allocateDescriptorSet(static_cast<const VulkanRhiBindGroupLayout&>(*desc.layout).handle(), pool, set))
    {
        return fail("分配不了描述符集");
    }
    for (VkWriteDescriptorSet& write : writes)
    {
        write.dstSet = set;
    }
    m_vk.vkUpdateDescriptorSets(m_device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
    return adopt(new VulkanRhiBindGroup(*this, desc, pool, set, std::move(views)));
}

RhiPipelinePtr VulkanRhiDevice::createPipeline(const RhiPipelineDesc& desc)
{
    if (!desc.vertexShader || desc.vertexShader->stage() != RhiShaderStage::Vertex || !desc.fragmentShader
        || desc.fragmentShader->stage() != RhiShaderStage::Fragment)
    {
        RHI_ERROR << "管线 " << desc.debugName << " 要顶点与片段着色器";
        return nullptr;
    }
    if (desc.bindGroupLayouts.size() > 4 || desc.vertexBuffers.size() > 16
        || desc.vertexBuffers.size() > m_caps.maxVertexBuffers || desc.sampleCount == 0)
    {
        RHI_ERROR << "管线 " << desc.debugName << " 的绑定组、顶点缓冲或采样数超出范围";
        return nullptr;
    }
    const auto& vertex = static_cast<const VulkanRhiShader&>(*desc.vertexShader);
    const auto& fragment = static_cast<const VulkanRhiShader&>(*desc.fragmentShader);

    // 着色器用到的每个描述符都要在管线布局里，类型相同、阶段含这个着色器（GL 后端按程序反射做同样的核对）
    const auto verify = [&](const VulkanRhiShader& shader, const char* stageName)
    {
        bool ok = true;
        for (const VulkanRhiShaderBinding& used : shader.bindings())
        {
            const RhiBindGroupLayoutEntry* entry = nullptr;
            if (used.set < desc.bindGroupLayouts.size() && desc.bindGroupLayouts[used.set])
            {
                for (const RhiBindGroupLayoutEntry& e : desc.bindGroupLayouts[used.set]->entries())
                {
                    if (e.binding == used.binding)
                    {
                        entry = &e;
                    }
                }
            }
            if (!entry || entry->type != used.type || !rhiAny(entry->stages & shader.stage()))
            {
                RHI_ERROR << "管线 " << desc.debugName << "：" << stageName << "着色器的第 " << used.set << " 组第 "
                          << used.binding << " 项（" << typeName(used.type)
                          << "）不在管线布局里或类型、阶段不同（着色器与 shaders.json 不一致？）";
                ok = false;
            }
        }
        return ok;
    };
    if (!verify(vertex, "顶点") || !verify(fragment, "片段"))
    {
        return nullptr;
    }

    std::vector<VkDescriptorSetLayout> setLayouts;
    for (const RhiBindGroupLayoutPtr& layout : desc.bindGroupLayouts)
    {
        setLayouts.push_back(layout ? static_cast<const VulkanRhiBindGroupLayout&>(*layout).handle()
                                    : m_emptySetLayout);
    }
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = static_cast<std::uint32_t>(setLayouts.size());
    layoutInfo.pSetLayouts = setLayouts.data();
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreatePipelineLayout(m_device, &layoutInfo, nullptr, &pipelineLayout), "vkCreatePipelineLayout"))
    {
        return nullptr;
    }

    VkPipelineShaderStageCreateInfo stages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
    };
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex.handle();
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment.handle();
    stages[1].pName = "main";

    std::vector<VkVertexInputBindingDescription> vertexBindings;
    std::vector<VkVertexInputAttributeDescription> vertexAttributes;
    for (std::size_t slot = 0; slot < desc.vertexBuffers.size(); ++slot)
    {
        const RhiVertexBufferLayout& layout = desc.vertexBuffers[slot];
        vertexBindings.push_back({static_cast<std::uint32_t>(slot), layout.stride,
                                  layout.stepMode == RhiVertexStepMode::Instance ? VK_VERTEX_INPUT_RATE_INSTANCE
                                                                                 : VK_VERTEX_INPUT_RATE_VERTEX});
        for (const RhiVertexAttribute& attribute : layout.attributes)
        {
            vertexAttributes.push_back({attribute.location, static_cast<std::uint32_t>(slot),
                                        vertexFormat(attribute.format), attribute.offset});
        }
    }
    VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertexInput.vertexBindingDescriptionCount = static_cast<std::uint32_t>(vertexBindings.size());
    vertexInput.pVertexBindingDescriptions = vertexBindings.data();
    vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(vertexAttributes.size());
    vertexInput.pVertexAttributeDescriptions = vertexAttributes.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    inputAssembly.topology = topology(desc.topology);

    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = vulkanSampleCount(desc.sampleCount);

    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    const bool hasDepth = desc.depthStencil.format != RhiFormat::Undefined;
    depth.depthTestEnable = hasDepth && desc.depthStencil.depthTestEnabled ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = hasDepth && desc.depthStencil.depthWriteEnabled ? VK_TRUE : VK_FALSE;
    depth.depthCompareOp = compareOp(desc.depthStencil.depthCompare);
    depth.minDepthBounds = 0.0f;
    depth.maxDepthBounds = 1.0f;

    std::vector<VkPipelineColorBlendAttachmentState> blends;
    std::vector<VkFormat> colorFormats;
    for (const RhiColorTargetState& target : desc.colorTargets)
    {
        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = target.blendEnabled ? VK_TRUE : VK_FALSE;
        blend.srcColorBlendFactor = blendFactor(target.color.srcFactor);
        blend.dstColorBlendFactor = blendFactor(target.color.dstFactor);
        blend.colorBlendOp = blendOp(target.color.op);
        blend.srcAlphaBlendFactor = blendFactor(target.alpha.srcFactor);
        blend.dstAlphaBlendFactor = blendFactor(target.alpha.dstFactor);
        blend.alphaBlendOp = blendOp(target.alpha.op);
        blend.colorWriteMask = static_cast<VkColorComponentFlags>(static_cast<std::uint8_t>(target.writeMask));
        blends.push_back(blend);
        colorFormats.push_back(toVkFormat(target.format));
    }
    VkPipelineColorBlendStateCreateInfo colorBlend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    colorBlend.attachmentCount = static_cast<std::uint32_t>(blends.size());
    colorBlend.pAttachments = blends.data();

    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    // 动态渲染：附件格式在建管线时给出，要与绘制时的渲染通道一致（RhiPipelineDesc 的说明）
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = static_cast<std::uint32_t>(colorFormats.size());
    rendering.pColorAttachmentFormats = colorFormats.data();
    if (hasDepth)
    {
        rendering.depthAttachmentFormat = toVkFormat(desc.depthStencil.format);
        if (desc.depthStencil.format == RhiFormat::Depth24Stencil8)
        {
            rendering.stencilAttachmentFormat = rendering.depthAttachmentFormat;
        }
    }

    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &inputAssembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &colorBlend;
    info.pDynamicState = &dynamic;
    info.layout = pipelineLayout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreateGraphicsPipelines(m_device, m_pipelineCache, 1, &info, nullptr, &pipeline),
               "vkCreateGraphicsPipelines"))
    {
        m_vk.vkDestroyPipelineLayout(m_device, pipelineLayout, nullptr);
        return nullptr;
    }
    setObjectName(VK_OBJECT_TYPE_PIPELINE, reinterpret_cast<std::uint64_t>(pipeline), desc.debugName);
    return adopt(new VulkanRhiPipeline(*this, desc, pipelineLayout, pipeline));
}

RhiRenderTargetPtr VulkanRhiDevice::createRenderTarget(const RhiRenderTargetDesc& desc)
{
    const RhiTexture* first = !desc.colorAttachments.empty() ? desc.colorAttachments.front().get()
                                                             : desc.depthStencil.get();
    if (!first)
    {
        RHI_ERROR << "渲染目标 " << desc.debugName << " 没有附件";
        return nullptr;
    }
    const auto sameShape = [first](const RhiTexture& texture)
    {
        return texture.width() == first->width() && texture.height() == first->height()
               && texture.sampleCount() == first->sampleCount();
    };
    for (const RhiTexturePtr& color : desc.colorAttachments)
    {
        if (!color || !sameShape(*color) || rhiIsDepthFormat(color->format())
            || !rhiAny(color->desc().usage & RhiTextureUsage::ColorTarget))
        {
            RHI_ERROR << "渲染目标 " << desc.debugName << " 的颜色附件不对（尺寸、采样数、格式或用途）";
            return nullptr;
        }
    }
    if (desc.depthStencil
        && (!sameShape(*desc.depthStencil) || !rhiIsDepthFormat(desc.depthStencil->format())
            || !rhiAny(desc.depthStencil->desc().usage & RhiTextureUsage::DepthStencil)))
    {
        RHI_ERROR << "渲染目标 " << desc.debugName << " 的深度附件不对（尺寸、采样数、格式或用途）";
        return nullptr;
    }
    return adopt(new VulkanRhiRenderTarget(*this, desc));
}

RhiQuerySetPtr VulkanRhiDevice::createQuerySet(const RhiQuerySetDesc& desc)
{
    if (desc.count == 0 || !m_caps.timestampQueries)
    {
        RHI_ERROR << "查询组 " << desc.debugName << " 是空的，或设备不支持时间戳";
        return nullptr;
    }
    VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = desc.count;
    VkQueryPool pool = VK_NULL_HANDLE;
    if (!check(m_vk.vkCreateQueryPool(m_device, &info, nullptr, &pool), "vkCreateQueryPool"))
    {
        return nullptr;
    }
    return adopt(new VulkanRhiQuerySet(*this, desc, pool));
}

bool VulkanRhiDevice::readTimestamps(const RhiQuerySet& set, std::uint32_t first, std::span<std::uint64_t> out)
{
    if (first + out.size() > set.count() || out.empty() || m_deviceLost)
    {
        return false;
    }
    const auto& queries = static_cast<const VulkanRhiQuerySet&>(set);
    const std::uint64_t completed = completedSerial();
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const std::uint64_t frame = queries.writtenInFrame(first + static_cast<std::uint32_t>(i));
        if (frame == 0 || frame > completed)
        {
            return false;
        }
    }
    std::vector<std::uint64_t> values(out.size() * 2);
    const VkResult result = m_vk.vkGetQueryPoolResults(
        m_device, queries.handle(), first, static_cast<std::uint32_t>(out.size()), values.size() * sizeof(std::uint64_t),
        values.data(), 2 * sizeof(std::uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
    if (result != VK_SUCCESS && result != VK_NOT_READY)
    {
        check(result, "vkGetQueryPoolResults");
        return false;
    }
    const std::uint64_t mask = m_timestampValidBits >= 64 ? ~0ull : ((1ull << m_timestampValidBits) - 1);
    const double period = m_properties.limits.timestampPeriod;
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        if (values[i * 2 + 1] == 0)
        {
            return false;
        }
        out[i] = static_cast<std::uint64_t>(static_cast<double>(values[i * 2] & mask) * period);
    }
    return true;
}

// ---------------------------------------------------------------------------
// 上传
// ---------------------------------------------------------------------------

void VulkanRhiDevice::upload(RhiBuffer& dst, std::size_t offset, std::span<const std::byte> data)
{
    if (data.empty())
    {
        return;
    }
    if (dst.desc().memory != RhiMemory::Device || offset + data.size() > dst.size())
    {
        RHI_ERROR << "上传到缓冲 " << dst.desc().debugName << " 的范围不对，或缓冲不是 Device 内存";
        return;
    }
    // 复制记在下一次开始的帧里：区段归那一帧
    const std::uint64_t serial = m_frameSerial + 1;
    std::size_t source = m_stagingRing->write(data, serial);
    if (source == std::numeric_limits<std::size_t>::max())
    {
        const std::size_t capacity = std::max(m_stagingRing->capacity() * 2, alignUp(data.size() * 2, kUploadAlignment));
        m_releaseQueue.push_back({serial, nullptr, m_stagingRing});
        m_stagingRing = std::make_shared<VulkanRhiStagingRing>(*this, capacity);
        source = m_stagingRing->write(data, serial);
        if (source == std::numeric_limits<std::size_t>::max())
        {
            RHI_ERROR << "上传暂存缓冲扩容失败";
            return;
        }
    }
    PendingUpload upload;
    upload.ring = m_stagingRing;
    upload.srcOffset = source;
    upload.size = data.size();
    upload.buffer = &static_cast<VulkanRhiBuffer&>(dst);
    upload.dstOffset = offset;
    m_pendingUploads.push_back(std::move(upload));
}

void VulkanRhiDevice::upload(RhiTexture& dst, const RhiTextureRegion& region, std::span<const std::byte> data)
{
    const std::uint32_t levelWidth = std::max(dst.width() >> region.mipLevel, 1u);
    const std::uint32_t levelHeight = std::max(dst.height() >> region.mipLevel, 1u);
    const std::size_t expected = static_cast<std::size_t>(region.width) * region.height * rhiFormatSize(dst.format());
    if (dst.sampleCount() != 1 || rhiIsDepthFormat(dst.format()) || region.mipLevel >= dst.desc().mipLevels
        || region.x + region.width > levelWidth || region.y + region.height > levelHeight || data.size() != expected
        || expected == 0 || !rhiAny(dst.desc().usage & RhiTextureUsage::Sampled))
    {
        RHI_ERROR << "上传到纹理 " << dst.desc().debugName << " 的区域或数据大小不对";
        return;
    }
    const std::uint64_t serial = m_frameSerial + 1;
    std::size_t source = m_stagingRing->write(data, serial);
    if (source == std::numeric_limits<std::size_t>::max())
    {
        const std::size_t capacity = std::max(m_stagingRing->capacity() * 2, alignUp(data.size() * 2, kUploadAlignment));
        m_releaseQueue.push_back({serial, nullptr, m_stagingRing});
        m_stagingRing = std::make_shared<VulkanRhiStagingRing>(*this, capacity);
        source = m_stagingRing->write(data, serial);
        if (source == std::numeric_limits<std::size_t>::max())
        {
            RHI_ERROR << "上传暂存缓冲扩容失败";
            return;
        }
    }
    PendingUpload upload;
    upload.ring = m_stagingRing;
    upload.srcOffset = source;
    upload.size = data.size();
    upload.texture = &static_cast<VulkanRhiTexture&>(dst);
    upload.region = region;
    m_pendingUploads.push_back(std::move(upload));
}

void VulkanRhiDevice::recordPendingUploads(VkCommandBuffer cmd)
{
    if (m_pendingUploads.empty())
    {
        return;
    }
    // 1. 之前的帧对目标的读写完成之后才写（同一队列上，屏障的第一同步范围含之前提交的全部命令）；
    //    纹理转到传输目标布局
    std::vector<const VulkanRhiTexture*> textures;
    for (const PendingUpload& upload : m_pendingUploads)
    {
        if (upload.texture && std::find(textures.begin(), textures.end(), upload.texture) == textures.end())
        {
            textures.push_back(upload.texture);
        }
    }
    VkMemoryBarrier2 before{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    before.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    before.srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    before.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    before.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    std::vector<VkImageMemoryBarrier2> images;
    for (const VulkanRhiTexture* texture : textures)
    {
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.oldLayout = texture->layout();
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = texture->image();
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
        images.push_back(barrier);
        texture->setLayout(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    }
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &before;
    dependency.imageMemoryBarrierCount = static_cast<std::uint32_t>(images.size());
    dependency.pImageMemoryBarriers = images.data();
    m_vk.vkCmdPipelineBarrier2(cmd, &dependency);

    // 2. 复制。RHI 约定后上传的覆盖先上传的（GL 后端按命令的先后执行），而 Vulkan 的复制命令之间没有屏障时
    //    执行的先后不定：一批里两次写到同一目标的重叠范围时，中间插一道传输到传输的屏障
    //    缓冲按目标记下写过的字节范围（起点 -> 终点，互不重叠），一帧几千次的小上传也是对数时间；纹理的上传少，逐个比
    std::unordered_map<const void*, std::map<std::size_t, std::size_t>> bufferWrites;
    std::vector<std::pair<const VulkanRhiTexture*, RhiTextureRegion>> textureWrites;
    const auto overlaps = [&](const PendingUpload& upload)
    {
        if (upload.buffer)
        {
            const auto it = bufferWrites.find(upload.buffer);
            if (it == bufferWrites.end())
            {
                return false;
            }
            const std::map<std::size_t, std::size_t>& ranges = it->second;
            auto next = ranges.lower_bound(upload.dstOffset);
            if (next != ranges.end() && next->first < upload.dstOffset + upload.size)
            {
                return true;
            }
            return next != ranges.begin() && std::prev(next)->second > upload.dstOffset;
        }
        const RhiTextureRegion& r = upload.region;
        return std::any_of(textureWrites.begin(), textureWrites.end(), [&](const auto& w)
        {
            const RhiTextureRegion& o = w.second;
            return w.first == upload.texture && o.mipLevel == r.mipLevel && r.x < o.x + o.width && o.x < r.x + r.width
                   && r.y < o.y + o.height && o.y < r.y + r.height;
        });
    };
    for (const PendingUpload& upload : m_pendingUploads)
    {
        RhiFrameStats::addUploadBytes(static_cast<long long>(upload.size));
        if (overlaps(upload))
        {
            VkMemoryBarrier2 order{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            order.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            order.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            order.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            order.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            VkDependencyInfo between{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            between.memoryBarrierCount = 1;
            between.pMemoryBarriers = &order;
            m_vk.vkCmdPipelineBarrier2(cmd, &between);
            bufferWrites.clear();
            textureWrites.clear();
        }
        if (upload.buffer)
        {
            bufferWrites[upload.buffer].emplace(upload.dstOffset, upload.dstOffset + upload.size);
        }
        else
        {
            textureWrites.emplace_back(upload.texture, upload.region);
        }
        if (upload.buffer)
        {
            const VkBufferCopy copy{upload.srcOffset, upload.dstOffset, upload.size};
            m_vk.vkCmdCopyBuffer(cmd, upload.ring->buffer(), upload.buffer->handle(), 1, &copy);
        }
        else
        {
            const RhiTextureRegion& r = upload.region;
            VkBufferImageCopy copy{};
            copy.bufferOffset = upload.srcOffset;
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, r.mipLevel, 0, 1};
            copy.imageOffset = {static_cast<std::int32_t>(r.x), static_cast<std::int32_t>(r.y), 0};
            copy.imageExtent = {r.width, r.height, 1};
            m_vk.vkCmdCopyBufferToImage(cmd, upload.ring->buffer(), upload.texture->image(),
                                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        }
    }

    // 3. 写入对之后的全部命令可见；纹理回到可采样的布局
    VkMemoryBarrier2 after{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    after.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    after.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    after.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    after.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    for (VkImageMemoryBarrier2& barrier : images)
    {
        const auto* texture = textures[static_cast<std::size_t>(&barrier - images.data())];
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = texture->restingLayout();
        texture->setLayout(barrier.newLayout);
    }
    dependency.pMemoryBarriers = &after;
    m_vk.vkCmdPipelineBarrier2(cmd, &dependency);
    m_pendingUploads.clear();
}

// ---------------------------------------------------------------------------
// 帧
// ---------------------------------------------------------------------------

RhiCommandList& VulkanRhiDevice::beginFrame(RhiSurface& surface)
{
    auto& vulkanSurface = static_cast<VulkanRhiWindowSurface&>(surface);
    if (std::find(m_surfaces.begin(), m_surfaces.end(), &vulkanSurface) == m_surfaces.end())
    {
        m_surfaces.push_back(&vulkanSurface);
    }
    return startFrame(&vulkanSurface);
}

RhiCommandList& VulkanRhiDevice::beginOffscreenFrame()
{
    return startFrame(nullptr);
}

RhiCommandList& VulkanRhiDevice::startFrame(VulkanRhiWindowSurface* surface)
{
    if (m_inFrame)
    {
        RHI_ERROR << "上一帧没有调用 endFrame";
    }
    ++m_frameSerial;
    m_inFrame = true;
    m_frameSurface = surface;
    FrameSlot& slot = m_slots[m_frameSerial % kFramesInFlight];

    if (m_deviceLost)
    {
        m_commandList->begin(VK_NULL_HANDLE, nullptr, m_frameSerial);
        return *m_commandList;
    }
    // 这个槽上一次的帧要先完成，它的命令缓冲才能重录
    if (slot.serial != 0)
    {
        waitForFrame(slot.serial);
        m_vk.vkResetFences(m_device, 1, &slot.fence);
    }
    pollCompletedFrames();
    releaseCompleted();

    m_vk.vkResetCommandPool(m_device, slot.pool, 0);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (!check(m_vk.vkBeginCommandBuffer(slot.commands, &begin), "vkBeginCommandBuffer"))
    {
        m_commandList->begin(VK_NULL_HANDLE, nullptr, m_frameSerial);
        return *m_commandList;
    }
    recordPendingUploads(slot.commands);
    if (surface)
    {
        surface->beginFrame(slot.imageAcquired);
    }
    m_commandList->begin(slot.commands, surface, m_frameSerial);
    return *m_commandList;
}

void VulkanRhiDevice::endFrame()
{
    if (!m_inFrame)
    {
        RHI_ERROR << "endFrame 之前没有开始帧";
        return;
    }
    m_commandList->end();
    m_inFrame = false;
    VulkanRhiWindowSurface* surface = std::exchange(m_frameSurface, nullptr);
    FrameSlot& slot = m_slots[m_frameSerial % kFramesInFlight];
    if (m_deviceLost)
    {
        return;
    }
    if (surface)
    {
        surface->recordPresentCopy(slot.commands);
    }
    if (!check(m_vk.vkEndCommandBuffer(slot.commands), "vkEndCommandBuffer"))
    {
        return;
    }

    VkCommandBufferSubmitInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    commands.commandBuffer = slot.commands;
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    const bool presenting = surface && surface->presenting();
    if (presenting)
    {
        wait.semaphore = slot.imageAcquired;
        wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        signal.semaphore = surface->renderFinished();
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &wait;
        submit.signalSemaphoreInfoCount = 1;
        submit.pSignalSemaphoreInfos = &signal;
    }
    if (!check(m_vk.vkQueueSubmit2(m_queue, 1, &submit, slot.fence), "vkQueueSubmit2"))
    {
        return;
    }
    slot.serial = m_frameSerial;
    m_submittedSerial = m_frameSerial;
    if (presenting)
    {
        surface->present();
    }
    pollCompletedFrames();
    releaseCompleted();
}

void VulkanRhiDevice::pollCompletedFrames()
{
    if (m_deviceLost)
    {
        return;
    }
    for (const FrameSlot& slot : m_slots)
    {
        if (slot.serial > m_completedSerial && m_vk.vkGetFenceStatus(m_device, slot.fence) == VK_SUCCESS)
        {
            // 同一队列上 fence 按提交的先后发信号：这一帧完成时之前的帧都已完成
            m_completedSerial = slot.serial;
        }
    }
}

std::uint64_t VulkanRhiDevice::completedSerial()
{
    pollCompletedFrames();
    return m_completedSerial;
}

void VulkanRhiDevice::waitForFrame(std::uint64_t serial)
{
    if (serial <= m_completedSerial || m_deviceLost)
    {
        return;
    }
    // 等序号不小于它的最早提交的那一帧
    const FrameSlot* target = nullptr;
    for (const FrameSlot& slot : m_slots)
    {
        if (slot.serial >= serial && slot.serial > m_completedSerial && (!target || slot.serial < target->serial))
        {
            target = &slot;
        }
    }
    if (!target)
    {
        RHI_ERROR << "要等的第 " << serial << " 帧还没有提交";
        return;
    }
    VkResult result = VK_TIMEOUT;
    while (result == VK_TIMEOUT)
    {
        result = m_vk.vkWaitForFences(m_device, 1, &target->fence, VK_TRUE, kFenceTimeout);
    }
    if (check(result, "vkWaitForFences"))
    {
        m_completedSerial = std::max(m_completedSerial, target->serial);
    }
}

void VulkanRhiDevice::releaseCompleted()
{
    while (!m_releaseQueue.empty() && m_releaseQueue.front().serial <= m_completedSerial)
    {
        // 先出队再销毁：销毁绑定组时它放掉的缓冲会再进队列
        PendingRelease item = std::move(m_releaseQueue.front());
        m_releaseQueue.pop_front();
        item.resource.reset();
        item.ring.reset();
    }
}

void VulkanRhiDevice::waitIdle()
{
    if (m_inFrame)
    {
        RHI_ERROR << "帧内不能 waitIdle";
        return;
    }
    if (!m_deviceLost)
    {
        check(m_vk.vkQueueWaitIdle(m_queue), "vkQueueWaitIdle");
    }
    // 提交过的都完成了；排在下一帧的上传（序号是当前加 1）照样留着
    m_completedSerial = std::max(m_completedSerial, m_frameSerial);
    releaseCompleted();
}

bool VulkanRhiDevice::readBuffer(const RhiBuffer& buffer, std::size_t offset, std::span<std::byte> out)
{
    if (m_inFrame)
    {
        RHI_ERROR << "帧内不能读回";
        return false;
    }
    if (buffer.desc().memory != RhiMemory::Readback || offset + out.size() > buffer.size())
    {
        RHI_ERROR << "读回缓冲 " << buffer.desc().debugName << " 的范围不对，或缓冲不是 Readback 内存";
        return false;
    }
    if (m_deviceLost)
    {
        return false;
    }
    waitForFrame(m_frameSerial);
    const auto& vulkanBuffer = static_cast<const VulkanRhiBuffer&>(buffer);
    vmaInvalidateAllocation(m_allocator, vulkanBuffer.allocation(), offset, out.size());
    std::memcpy(out.data(), static_cast<const std::byte*>(vulkanBuffer.mapped()) + offset, out.size());
    return true;
}
