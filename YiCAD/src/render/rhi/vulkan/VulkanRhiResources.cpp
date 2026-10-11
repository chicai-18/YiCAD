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

/// @file VulkanRhiResources.cpp
/// @brief RHI 资源的 Vulkan 实现

#include "VulkanRhiResources.h"

#include <unordered_map>

#include "VulkanRhiDevice.h"

// ---------------------------------------------------------------------------
// 共有部分
// ---------------------------------------------------------------------------

VulkanRhiResourceBase::VulkanRhiResourceBase(VulkanRhiDevice& device)
    : m_device(&device)
    , m_id(device.nextObjectId())
{
}

VulkanRhiResourceBase::~VulkanRhiResourceBase()
{
    if (m_device)
    {
        m_device->onResourceDestroyed();
    }
}

// ---------------------------------------------------------------------------
// 缓冲、纹理、采样器
// ---------------------------------------------------------------------------

VulkanRhiBuffer::VulkanRhiBuffer(VulkanRhiDevice& device, const RhiBufferDesc& desc, VkBuffer buffer,
                                 VmaAllocation allocation, void* mapped)
    : RhiBuffer(desc)
    , VulkanRhiResourceBase(device)
    , m_buffer(buffer)
    , m_allocation(allocation)
    , m_mapped(mapped)
{
}

VulkanRhiBuffer::~VulkanRhiBuffer()
{
    if (m_device)
    {
        m_device->dropPendingUploads(this);
        vmaDestroyBuffer(m_device->allocator(), m_buffer, m_allocation);
    }
}

VulkanRhiTexture::VulkanRhiTexture(VulkanRhiDevice& device, const RhiTextureDesc& desc, VkFormat format, VkImage image,
                                   VmaAllocation allocation, VkImageView view)
    : RhiTexture(desc)
    , VulkanRhiResourceBase(device)
    , m_format(format)
    , m_image(image)
    , m_allocation(allocation)
    , m_view(view)
{
}

VulkanRhiTexture::~VulkanRhiTexture()
{
    if (m_device)
    {
        m_device->dropPendingUploads(this);
        m_device->vk().vkDestroyImageView(m_device->device(), m_view, nullptr);
        vmaDestroyImage(m_device->allocator(), m_image, m_allocation);
    }
}

VkImageAspectFlags VulkanRhiTexture::aspect() const
{
    switch (m_format)
    {
    case VK_FORMAT_D24_UNORM_S8_UINT:
    case VK_FORMAT_D32_SFLOAT_S8_UINT:
        return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    case VK_FORMAT_D32_SFLOAT:
        return VK_IMAGE_ASPECT_DEPTH_BIT;
    default:
        break;
    }
    return VK_IMAGE_ASPECT_COLOR_BIT;
}

VkImageLayout VulkanRhiTexture::restingLayout() const
{
    if (rhiAny(desc().usage & RhiTextureUsage::Sampled))
    {
        return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    if (rhiAny(desc().usage & RhiTextureUsage::DepthStencil))
    {
        return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }
    if (rhiAny(desc().usage & RhiTextureUsage::ColorTarget))
    {
        return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
}

VulkanRhiSampler::VulkanRhiSampler(VulkanRhiDevice& device, const RhiSamplerDesc& desc, VkSampler sampler)
    : RhiSampler(desc)
    , VulkanRhiResourceBase(device)
    , m_sampler(sampler)
{
}

VulkanRhiSampler::~VulkanRhiSampler()
{
    if (m_device)
    {
        m_device->vk().vkDestroySampler(m_device->device(), m_sampler, nullptr);
    }
}

// ---------------------------------------------------------------------------
// 着色器与 SPIR-V 反射
// ---------------------------------------------------------------------------

VulkanRhiShader::VulkanRhiShader(VulkanRhiDevice& device, RhiShaderStage stage, VkShaderModule module,
                                 std::vector<VulkanRhiShaderBinding> bindings)
    : RhiShader(stage)
    , VulkanRhiResourceBase(device)
    , m_module(module)
    , m_bindings(std::move(bindings))
{
}

VulkanRhiShader::~VulkanRhiShader()
{
    if (m_device)
    {
        m_device->vk().vkDestroyShaderModule(m_device->device(), m_module, nullptr);
    }
}

bool VulkanRhiShader::reflect(std::span<const std::uint32_t> code, std::vector<VulkanRhiShaderBinding>& bindings,
                              std::string& error)
{
    // SPIR-V 规范第 2.3 节：5 个字的文件头，之后每条指令第一个字的高 16 位是字数、低 16 位是操作码
    constexpr std::uint32_t kMagic = 0x07230203;
    constexpr std::uint32_t kOpTypeImage = 25;
    constexpr std::uint32_t kOpTypeSampledImage = 27;
    constexpr std::uint32_t kOpTypeArray = 28;
    constexpr std::uint32_t kOpTypeRuntimeArray = 29;
    constexpr std::uint32_t kOpTypeStruct = 30;
    constexpr std::uint32_t kOpTypePointer = 32;
    constexpr std::uint32_t kOpVariable = 59;
    constexpr std::uint32_t kOpDecorate = 71;
    constexpr std::uint32_t kDecorationBlock = 2;
    constexpr std::uint32_t kDecorationBufferBlock = 3;
    constexpr std::uint32_t kDecorationBinding = 33;
    constexpr std::uint32_t kDecorationDescriptorSet = 34;
    constexpr std::uint32_t kStorageUniformConstant = 0;
    constexpr std::uint32_t kStorageUniform = 2;
    constexpr std::uint32_t kStorageStorageBuffer = 12;
    constexpr std::uint32_t kDimBuffer = 5;

    if (code.size() < 5 || code[0] != kMagic)
    {
        error = "不是 SPIR-V";
        return false;
    }

    struct Decorations
    {
        std::int64_t set = -1;
        std::int64_t binding = -1;
        bool block = false;
        bool bufferBlock = false;
    };
    struct Pointer
    {
        std::uint32_t storage = 0;
        std::uint32_t type = 0;
    };
    struct Variable
    {
        std::uint32_t id = 0;
        std::uint32_t pointerType = 0;
        std::uint32_t storage = 0;
    };
    std::unordered_map<std::uint32_t, Decorations> decorations;
    std::unordered_map<std::uint32_t, Pointer> pointers;
    std::unordered_map<std::uint32_t, std::uint32_t> imageDims;       // 图像类型 -> Dim
    std::unordered_map<std::uint32_t, std::uint32_t> sampledImages;   // 合一图像类型 -> 图像类型
    std::unordered_map<std::uint32_t, std::uint32_t> arrays;          // 数组类型 -> 元素类型
    std::vector<Variable> variables;

    for (std::size_t i = 5; i < code.size();)
    {
        const std::uint32_t words = code[i] >> 16;
        const std::uint32_t op = code[i] & 0xFFFFu;
        if (words == 0 || i + words > code.size())
        {
            error = "SPIR-V 指令越界";
            return false;
        }
        const std::uint32_t* w = code.data() + i;
        switch (op)
        {
        case kOpDecorate:
            if (words >= 3)
            {
                Decorations& d = decorations[w[1]];
                if (w[2] == kDecorationDescriptorSet && words >= 4)
                {
                    d.set = w[3];
                }
                else if (w[2] == kDecorationBinding && words >= 4)
                {
                    d.binding = w[3];
                }
                else if (w[2] == kDecorationBlock)
                {
                    d.block = true;
                }
                else if (w[2] == kDecorationBufferBlock)
                {
                    d.bufferBlock = true;
                }
            }
            break;
        case kOpTypePointer:
            if (words >= 4)
            {
                pointers[w[1]] = {w[2], w[3]};
            }
            break;
        case kOpTypeImage:
            if (words >= 4)
            {
                imageDims[w[1]] = w[3];
            }
            break;
        case kOpTypeSampledImage:
            if (words >= 3)
            {
                sampledImages[w[1]] = w[2];
            }
            break;
        case kOpTypeArray:
        case kOpTypeRuntimeArray:
            if (words >= 3)
            {
                arrays[w[1]] = w[2];
            }
            break;
        case kOpVariable:
            if (words >= 4)
            {
                variables.push_back({w[2], w[1], w[3]});
            }
            break;
        case kOpTypeStruct:
        default:
            break;
        }
        i += words;
    }

    bindings.clear();
    for (const Variable& v : variables)
    {
        const auto decoration = decorations.find(v.id);
        if (decoration == decorations.end() || decoration->second.set < 0 || decoration->second.binding < 0)
        {
            continue;
        }
        const auto pointer = pointers.find(v.pointerType);
        if (pointer == pointers.end())
        {
            continue;
        }
        std::uint32_t type = pointer->second.type;
        for (auto it = arrays.find(type); it != arrays.end(); it = arrays.find(type))
        {
            type = it->second;
        }
        VulkanRhiShaderBinding binding;
        binding.set = static_cast<std::uint32_t>(decoration->second.set);
        binding.binding = static_cast<std::uint32_t>(decoration->second.binding);
        if (v.storage == kStorageStorageBuffer)
        {
            binding.type = RhiBindingType::StorageBuffer;
        }
        else if (v.storage == kStorageUniform)
        {
            const auto block = decorations.find(type);
            const bool bufferBlock = block != decorations.end() && block->second.bufferBlock;
            binding.type = bufferBlock ? RhiBindingType::StorageBuffer : RhiBindingType::UniformBuffer;
        }
        else if (v.storage == kStorageUniformConstant)
        {
            std::uint32_t image = type;
            const auto sampled = sampledImages.find(type);
            if (sampled != sampledImages.end())
            {
                image = sampled->second;
            }
            const auto dim = imageDims.find(image);
            if (dim == imageDims.end())
            {
                error = "不支持的资源类型（RHI 只有常量块、存储块、纹素缓冲与纹理采样器合一）";
                return false;
            }
            if (dim->second == kDimBuffer)
            {
                binding.type = RhiBindingType::TexelBuffer;
            }
            else if (sampled != sampledImages.end())
            {
                binding.type = RhiBindingType::CombinedTextureSampler;
            }
            else
            {
                error = "不支持分离的纹理与采样器";
                return false;
            }
        }
        else
        {
            continue;  // 输入、输出等不是描述符
        }
        bindings.push_back(binding);
    }
    return true;
}

// ---------------------------------------------------------------------------
// 绑定组布局与绑定组
// ---------------------------------------------------------------------------

VulkanRhiBindGroupLayout::VulkanRhiBindGroupLayout(VulkanRhiDevice& device,
                                                   std::span<const RhiBindGroupLayoutEntry> entries,
                                                   VkDescriptorSetLayout layout)
    : RhiBindGroupLayout(entries)
    , VulkanRhiResourceBase(device)
    , m_layout(layout)
{
}

VulkanRhiBindGroupLayout::~VulkanRhiBindGroupLayout()
{
    if (m_device)
    {
        m_device->vk().vkDestroyDescriptorSetLayout(m_device->device(), m_layout, nullptr);
    }
}

VulkanRhiBindGroup::VulkanRhiBindGroup(VulkanRhiDevice& device, RhiBindGroupDesc desc, VkDescriptorPool pool,
                                       VkDescriptorSet set, std::vector<VkBufferView> views)
    : RhiBindGroup(std::move(desc))
    , VulkanRhiResourceBase(device)
    , m_pool(pool)
    , m_set(set)
    , m_views(std::move(views))
{
}

VulkanRhiBindGroup::~VulkanRhiBindGroup()
{
    if (!m_device)
    {
        return;
    }
    for (VkBufferView view : m_views)
    {
        m_device->vk().vkDestroyBufferView(m_device->device(), view, nullptr);
    }
    m_device->freeDescriptorSet(m_pool, m_set);
}

std::uint32_t VulkanRhiBindGroup::dynamicOffsetCount() const
{
    std::uint32_t count = 0;
    for (const RhiBindGroupLayoutEntry& entry : layout().entries())
    {
        count += entry.hasDynamicOffset ? 1u : 0u;
    }
    return count;
}

// ---------------------------------------------------------------------------
// 管线、渲染目标、查询
// ---------------------------------------------------------------------------

VulkanRhiPipeline::VulkanRhiPipeline(VulkanRhiDevice& device, RhiPipelineDesc desc, VkPipelineLayout layout,
                                     VkPipeline pipeline)
    : RhiPipeline(std::move(desc))
    , VulkanRhiResourceBase(device)
    , m_layout(layout)
    , m_pipeline(pipeline)
{
}

VulkanRhiPipeline::~VulkanRhiPipeline()
{
    if (m_device)
    {
        m_device->vk().vkDestroyPipeline(m_device->device(), m_pipeline, nullptr);
        m_device->vk().vkDestroyPipelineLayout(m_device->device(), m_layout, nullptr);
    }
}

VulkanRhiRenderTarget::VulkanRhiRenderTarget(VulkanRhiDevice& device, RhiRenderTargetDesc desc)
    : RhiRenderTarget(std::move(desc))
    , VulkanRhiResourceBase(device)
{
}

VulkanRhiQuerySet::VulkanRhiQuerySet(VulkanRhiDevice& device, RhiQuerySetDesc desc, VkQueryPool pool)
    : RhiQuerySet(std::move(desc))
    , VulkanRhiResourceBase(device)
    , m_pool(pool)
    , m_written(count(), 0)
{
}

VulkanRhiQuerySet::~VulkanRhiQuerySet()
{
    if (m_device)
    {
        m_device->vk().vkDestroyQueryPool(m_device->device(), m_pool, nullptr);
    }
}
