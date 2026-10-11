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

/// @file VulkanRhiCommandList.h
/// @brief RHI 命令列表的 Vulkan 实现

#ifndef VULKANRHICOMMANDLIST_H
#define VULKANRHICOMMANDLIST_H

#include <array>
#include <vector>

#include "RhiCommandList.h"
#include "VulkanRhiCommon.h"

class VulkanRhiDevice;
class VulkanRhiBindGroup;
class VulkanRhiPipeline;
class VulkanRhiTexture;
class VulkanRhiWindowSurface;

/// @brief 把录制转成一个 Vulkan 命令缓冲
/// @details 渲染通道用动态渲染（vkCmdBeginRendering）。绑定组、顶点缓冲在绘制时按当前管线一并绑定（同 GL 后端），
///          所以 setBindGroup 可以在 setPipeline 之前。附件在通道开始时转到附件布局，结束时可采样的转回着色器只读布局。
///          设备丢失后录制的命令全部丢弃
class VulkanRhiCommandList final : public RhiCommandList
{
public:
    explicit VulkanRhiCommandList(VulkanRhiDevice& device);

    /// @brief 开始录制一帧；commands 为空时（设备丢失）丢弃全部命令
    void begin(VkCommandBuffer commands, VulkanRhiWindowSurface* surface, std::uint64_t frameSerial);
    /// @brief 结束录制（不结束命令缓冲）
    void end();

    // ---- RhiCommandList ----
    void beginRenderPass(const RhiRenderPassDesc& desc) override;
    void endRenderPass() override;
    void setPipeline(const RhiPipeline& pipeline) override;
    void setBindGroup(std::uint32_t index, const RhiBindGroup& group,
                      std::span<const std::uint32_t> dynamicOffsets) override;
    void setVertexBuffers(std::uint32_t first, std::span<const RhiVertexBufferBinding> bindings) override;
    void setIndexBuffer(const RhiBuffer& buffer, std::size_t offset, RhiIndexFormat format) override;
    void setViewport(const RhiViewport& viewport) override;
    void setScissor(const RhiRect& rect) override;
    void draw(std::uint32_t vertexCount, std::uint32_t instanceCount, std::uint32_t firstVertex,
              std::uint32_t firstInstance) override;
    void drawIndexed(std::uint32_t indexCount, std::uint32_t instanceCount, std::uint32_t firstIndex,
                     std::int32_t vertexOffset, std::uint32_t firstInstance) override;
    void drawIndirect(const RhiBuffer& args, std::size_t offset, std::uint32_t drawCount,
                      std::uint32_t stride) override;
    void drawIndexedIndirect(const RhiBuffer& args, std::size_t offset, std::uint32_t drawCount,
                             std::uint32_t stride) override;
    void copyBuffer(const RhiBuffer& src, std::size_t srcOffset, const RhiBuffer& dst, std::size_t dstOffset,
                    std::size_t size) override;
    void copyTextureToBuffer(const RhiTexture& src, const RhiBuffer& dst, std::size_t dstOffset) override;
    void writeTimestamp(const RhiQuerySet& set, std::uint32_t index) override;

    /// @brief 把纹理转到给定布局（渲染通道外）
    /// @param discard 不要原来的内容（从未定义布局转过去）
    static void transition(const VolkDeviceTable& vk, VkCommandBuffer commands, const VulkanRhiTexture& texture,
                           VkImageLayout layout, bool discard = false);
    /// @brief 全局的内存屏障：之前的全部写入对之后的全部命令可见
    static void fullBarrier(const VolkDeviceTable& vk, VkCommandBuffer commands);

private:
    bool flushDrawState();
    bool recording() const { return m_commands != VK_NULL_HANDLE; }

    static constexpr std::size_t kMaxBindGroups = 4;
    static constexpr std::size_t kMaxVertexBuffers = 16;

    struct BoundGroup
    {
        const VulkanRhiBindGroup* group = nullptr;
        std::vector<std::uint32_t> dynamicOffsets;
    };

    VulkanRhiDevice& m_device;
    VkCommandBuffer m_commands = VK_NULL_HANDLE;
    VulkanRhiWindowSurface* m_surface = nullptr;
    std::uint64_t m_frameSerial = 0;
    bool m_inPass = false;
    std::uint32_t m_passWidth = 0;
    std::uint32_t m_passHeight = 0;
    /// @brief 本通道的附件与解析目标：结束时可采样的转回着色器只读布局
    std::vector<const VulkanRhiTexture*> m_passTextures;
    const VulkanRhiPipeline* m_pipeline = nullptr;
    std::array<BoundGroup, kMaxBindGroups> m_groups;
    std::array<RhiVertexBufferBinding, kMaxVertexBuffers> m_vertexBuffers{};
    const RhiBuffer* m_indexBuffer = nullptr;
    std::size_t m_indexOffset = 0;
    RhiIndexFormat m_indexFormat = RhiIndexFormat::Uint32;
    bool m_pipelineDirty = true;
    bool m_bindingsDirty = true;
    bool m_vertexBuffersDirty = true;
};

#endif // VULKANRHICOMMANDLIST_H
