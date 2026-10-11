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

/// @file VulkanRhiResources.h
/// @brief RHI 资源的 Vulkan 实现

#ifndef VULKANRHIRESOURCES_H
#define VULKANRHIRESOURCES_H

#include <vector>

#include "RhiResources.h"
#include "VulkanRhiCommon.h"

class VulkanRhiDevice;

/// @brief Vulkan 资源共有的部分：所属设备与序号
/// @details 析构时销毁 Vulkan 对象；调用方（设备的延迟释放）保证 GPU 已不再使用它。
///          设备先于句柄销毁时句柄的删除器先调 abandon()，析构不再碰 Vulkan
class VulkanRhiResourceBase
{
public:
    void abandon() { m_device = nullptr; }
    std::uint64_t id() const { return m_id; }

protected:
    explicit VulkanRhiResourceBase(VulkanRhiDevice& device);
    ~VulkanRhiResourceBase();

    VulkanRhiDevice* m_device;
    std::uint64_t m_id;
};

class VulkanRhiBuffer final : public RhiBuffer, public VulkanRhiResourceBase
{
public:
    VulkanRhiBuffer(VulkanRhiDevice& device, const RhiBufferDesc& desc, VkBuffer buffer, VmaAllocation allocation,
                    void* mapped);
    ~VulkanRhiBuffer() override;

    VkBuffer handle() const { return m_buffer; }
    VmaAllocation allocation() const { return m_allocation; }
    /// @brief Readback 内存的映射地址（持久映射）；Device 内存为空
    void* mapped() const { return m_mapped; }

private:
    VkBuffer m_buffer;
    VmaAllocation m_allocation;
    void* m_mapped;
};

/// @brief 纹理：图像与覆盖整个图像的视图
/// @details layout() 是录制到当前位置时图像所处的布局：命令按录制的先后在同一个队列上执行，
///          在 CPU 上跟踪就够了（第 4.7.1 节"单线程录制"）
class VulkanRhiTexture final : public RhiTexture, public VulkanRhiResourceBase
{
public:
    VulkanRhiTexture(VulkanRhiDevice& device, const RhiTextureDesc& desc, VkFormat format, VkImage image,
                     VmaAllocation allocation, VkImageView view);
    ~VulkanRhiTexture() override;

    VkImage image() const { return m_image; }
    VkImageView view() const { return m_view; }
    VkFormat vkFormat() const { return m_format; }
    VkImageAspectFlags aspect() const;
    VkImageLayout layout() const { return m_layout; }
    void setLayout(VkImageLayout layout) const { m_layout = layout; }
    /// @brief 不用于附件、复制时停留的布局：可采样的为着色器只读，否则为附件布局
    VkImageLayout restingLayout() const;

private:
    VkFormat m_format;
    VkImage m_image;
    VmaAllocation m_allocation;
    VkImageView m_view;
    mutable VkImageLayout m_layout = VK_IMAGE_LAYOUT_UNDEFINED;
};

class VulkanRhiSampler final : public RhiSampler, public VulkanRhiResourceBase
{
public:
    VulkanRhiSampler(VulkanRhiDevice& device, const RhiSamplerDesc& desc, VkSampler sampler);
    ~VulkanRhiSampler() override;
    VkSampler handle() const { return m_sampler; }

private:
    VkSampler m_sampler;
};

/// @brief 着色器用到的一个资源（从 SPIR-V 读出）
struct VulkanRhiShaderBinding
{
    std::uint32_t set = 0;
    std::uint32_t binding = 0;
    RhiBindingType type = RhiBindingType::UniformBuffer;
};

class VulkanRhiShader final : public RhiShader, public VulkanRhiResourceBase
{
public:
    VulkanRhiShader(VulkanRhiDevice& device, RhiShaderStage stage, VkShaderModule module,
                    std::vector<VulkanRhiShaderBinding> bindings);
    ~VulkanRhiShader() override;

    VkShaderModule handle() const { return m_module; }
    /// @brief 着色器里用到的描述符（组、绑定、类型），建管线时与布局核对
    const std::vector<VulkanRhiShaderBinding>& bindings() const { return m_bindings; }

    /// @brief 从 SPIR-V 读出用到的描述符；格式不对时返回 false
    static bool reflect(std::span<const std::uint32_t> code, std::vector<VulkanRhiShaderBinding>& bindings,
                        std::string& error);

private:
    VkShaderModule m_module;
    std::vector<VulkanRhiShaderBinding> m_bindings;
};

class VulkanRhiBindGroupLayout final : public RhiBindGroupLayout, public VulkanRhiResourceBase
{
public:
    VulkanRhiBindGroupLayout(VulkanRhiDevice& device, std::span<const RhiBindGroupLayoutEntry> entries,
                             VkDescriptorSetLayout layout);
    ~VulkanRhiBindGroupLayout() override;
    VkDescriptorSetLayout handle() const { return m_layout; }

private:
    VkDescriptorSetLayout m_layout;
};

/// @brief 绑定组：一个描述符集，纹素缓冲另有本绑定组自己建的缓冲视图
class VulkanRhiBindGroup final : public RhiBindGroup, public VulkanRhiResourceBase
{
public:
    VulkanRhiBindGroup(VulkanRhiDevice& device, RhiBindGroupDesc desc, VkDescriptorPool pool, VkDescriptorSet set,
                       std::vector<VkBufferView> views);
    ~VulkanRhiBindGroup() override;

    VkDescriptorSet handle() const { return m_set; }
    /// @brief 带动态偏移的项数
    std::uint32_t dynamicOffsetCount() const;

private:
    VkDescriptorPool m_pool;
    VkDescriptorSet m_set;
    std::vector<VkBufferView> m_views;
};

/// @brief 管线：图形管线与它的管线布局
class VulkanRhiPipeline final : public RhiPipeline, public VulkanRhiResourceBase
{
public:
    VulkanRhiPipeline(VulkanRhiDevice& device, RhiPipelineDesc desc, VkPipelineLayout layout, VkPipeline pipeline);
    ~VulkanRhiPipeline() override;

    VkPipeline handle() const { return m_pipeline; }
    VkPipelineLayout layout() const { return m_layout; }

private:
    VkPipelineLayout m_layout;
    VkPipeline m_pipeline;
};

/// @brief 离屏渲染目标：Vulkan 用动态渲染，没有帧缓冲对象，只记下附件
class VulkanRhiRenderTarget final : public RhiRenderTarget, public VulkanRhiResourceBase
{
public:
    VulkanRhiRenderTarget(VulkanRhiDevice& device, RhiRenderTargetDesc desc);
};

/// @brief 一组时间戳查询
class VulkanRhiQuerySet final : public RhiQuerySet, public VulkanRhiResourceBase
{
public:
    VulkanRhiQuerySet(VulkanRhiDevice& device, RhiQuerySetDesc desc, VkQueryPool pool);
    ~VulkanRhiQuerySet() override;

    VkQueryPool handle() const { return m_pool; }
    /// @brief 第 index 项写在第几帧（0 为还没写过）；结果在这一帧完成之后才可读
    std::uint64_t writtenInFrame(std::uint32_t index) const { return m_written[index]; }
    void markWritten(std::uint32_t index, std::uint64_t frame) const { m_written[index] = frame; }

private:
    VkQueryPool m_pool;
    mutable std::vector<std::uint64_t> m_written;
};

#endif // VULKANRHIRESOURCES_H
